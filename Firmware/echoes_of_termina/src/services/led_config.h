#if !defined(SERVICE_LED_CONFIG)
#define SERVICE_LED_CONFIG

//? ------------------------------------------------------------------------------------------
//*! LED strip configuration — runtime LED count, the brightness ceiling and the
//*!  user brightness level.
//*!
//*  Both used to be compile-time assumptions (MAJORA_LEDS 28). They are settings
//*  now, because the same firmware drives either the 28-LED Majora mask or a strip
//*  of 28..200 LEDs, and the strip's safe brightness depends on how many LEDs it
//*  has.
//*!
//*  WHY THE CEILING DEPENDS ON THE COUNT
//*  A WS2812 draws ~60 mA at full white, and that is PER LED — a per-LED brightness
//*  cap does not shrink the strip total as the count grows. At 64/255 (25%) a
//*  144-LED strip is still ~2.16 A and a 200-LED strip ~3.0 A, both past the 2 A
//*  the battery can deliver in pulses. So the ceiling is a step table keyed on the
//*  LED count, chosen to hold the strip near a constant 1.3-1.7 A:
//*      <=28   255 (100%)   the Majora mask — unscaled, exactly as it behaves today
//*      <=56   127  (50%)
//*      <=96    63  (25%)
//*      <=144   38  (15.2%)
//*      <=200   31  (12.5%)
//*  The 200 step is the one that keeps the top of the range under budget: flat 15%
//*  would be 1.83 A at 200 LEDs, leaving ~170 mA for the ESP32, the amplifier and
//*  the SD card, which is not safe.
//*!
//*  BRIGHTNESS IS A SEPARATE SETTING, NOT A CEILING
//*  The ceiling is the safety maximum for the attached strip. The persisted
//*  brightness level (0..100) is scaled INTO that ceiling, so 100% means "as bright
//*  as this strip length allows" and 50% means half of that. This is what the
//*  console's brightness slider controls, and it is deliberately independent of
//*  the audio volume: the two are different quantities and must not share a widget.
//*  It also means the slider can never exceed the current budget — the safety model
//*  is unchanged, only the point below the ceiling became adjustable.
//*!
//*  The step table is the intent; _led_ceiling_clamp() is a derived safety net so
//*  the table cannot be edited into an unsafe state later. With the steps above the
//*  clamp never binds (it would allow 35 at 200 LEDs where the table gives 31).
//*!
//*  setBrightness() semantics, which are easy to get backwards: the library stores
//*  b+1 and deliberately rolls it over, so setBrightness(255) means NO scaling
//*  (colour values interpreted literally) and setBrightness(0) means OFF — not
//*  "full". Scaling happens in 8-bit space inside setPixelColor()
//*  (Adafruit_NeoPixel.cpp:3389), and updateLength() does not disturb it.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

#define LED_NVS_NAMESPACE "leds"
#define LED_NVS_KEY_COUNT "count"
#define LED_NVS_KEY_BRIGHT "bright"
#define LED_BRIGHTNESS_DEFAULT 100 // percent of the per-count ceiling

// The lightshow engine walks the wildcard through a uint8_t index, so the array
// bound must stay inside that type. Raising MAJORA_MAX_LEDS past 255 needs that
// counter widened first.
static_assert(MAJORA_MAX_LEDS <= 255, "MAJORA_MAX_LEDS must fit the uint8_t wildcard index");

//*  THE CURRENT BUDGET, AND WHAT IT MEANS
//*  The number the console sets is the STRIP's worst-case white current — the same
//*  model as Lightpack-C3 (`power_budget_ma`, 60 mA per LED at full white). It is
//*  deliberately not a device total: the board's own draw (ESP32, amplifier, card)
//*  is a separate quantity, and folding it in here would make the same number mean
//*  different strip currents on different boards.
//*
//*  What that reserves, per product:
//*      V1     the LEDs hang off Q1 and could take 3 A sustained. The SS14 caps the
//*             USB path at ~1 A for the speakers, independently.
//*      V2/V3  one LM66200 feeds LEDs AND speakers, 2 A total. The 1000 mA default
//*             is what leaves ~1 A for the speakers; 2000 is the part's limit and
//*             therefore the top of the range, at the user's risk.
//*
//*  This replaced a step table keyed on the LED count (<=28 : 255, <=56 : 127,
//*  <=96 : 63, <=144 : 38, else 31), which answered "how bright may this strip be"
//*  with a curve nobody could defend once the budget became a number on the console
//*  — and which quietly ran a 28-LED mask unscaled at a 1.7 A worst case while a
//*  144-LED strip was pinned to 15%. The ceiling is now derived:
//*
//*      ceiling = budget / (60 mA * LEDs)   in 0..255, then -1
//*
//*  so at the 1000 mA default: 12 LEDs ~255/255, 28 ~151/255, 144 ~28/255. The
//*  144-LED strip is dimmer than the old 38/255 at the same default, which is the
//*  honest consequence of one budget instead of five hand-tuned rows; 1700 mA puts
//*  it back at 38 and 2000 takes the 28-LED mask to full.
//*
//*  NOT YET IMPLEMENTED HERE: Lightpack-C3 pairs the budget with a 10 Hz rail-feedback
//*  guard (services/power_guard.h) that trims the frame when V_REG sags and never
//*  writes the stored brightness. The old comment in this file said a raised budget
//*  needs exactly that. The 2000 mA top of this range is where it matters, so the
//*  guard is the next step, not an optional one.
#define POWER_DRAIN_MAX_MA 4000UL // PMOS: hard device limit, battery side
#define LED_PER_LED_MA 60 // WS2812 worst case at full white, all three channels

// Persisted strip current budget, 300..2000 mA (owner's range, 2026-12-02).
// `led_suggested_budget_ma()` suggests a value from the measured rail; nothing
// applies a suggestion silently.
#define LED_NVS_KEY_BUDGET "budget"
#define LED_BUDGET_DEFAULT_MA 1000
#define LED_BUDGET_MIN_MA 300
#define LED_BUDGET_MAX_MA 2000
static uint16_t led_budget_ma = LED_BUDGET_DEFAULT_MA;

static uint16_t _led_budget_clamp(int ma)
{
    if (ma < (int)LED_BUDGET_MIN_MA)
        ma = (int)LED_BUDGET_MIN_MA;
    if (ma > (int)LED_BUDGET_MAX_MA)
        ma = (int)LED_BUDGET_MAX_MA;
    return (uint16_t)ma;
}

// Last measured open-circuit rail and source resistance, persisted by the stress
// test so the console can suggest a safe budget without re-running anything. 0 =
// never measured. The probe is 20 LEDs at a known brightness: one delta, one
// division, stored — not a regression over a ramp (Lightpack-C3 stress_test.h does
// the same, and for the same reason: a ramp's later points are the ones a sagging
// rail corrupts).
#define LED_NVS_KEY_RAIL_OFF "rail_off"
#define LED_NVS_KEY_RAIL_MOHM "rail_mohm"
static uint16_t led_rail_off_mv = 0;
static uint16_t led_rail_mohm = 0;
static bool led_rail_loaded = false;

static void _led_rail_load()
{
    if (led_rail_loaded)
        return;
    led_rail_loaded = true;
    internal_storage.begin(LED_NVS_NAMESPACE, true);
    led_rail_off_mv = internal_storage.getUShort(LED_NVS_KEY_RAIL_OFF, 0);
    led_rail_mohm = internal_storage.getUShort(LED_NVS_KEY_RAIL_MOHM, 0);
    internal_storage.end();
}

// Called by the stress test after a probe. Persisted immediately: the number is
// only useful if it survives the brown-out that provoked measuring it.
void led_note_rail_measurement(uint16_t v_off_mv, uint16_t r_mohm)
{
    led_rail_off_mv = v_off_mv;
    led_rail_mohm = r_mohm;
    led_rail_loaded = true;
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    internal_storage.putUShort(LED_NVS_KEY_RAIL_OFF, v_off_mv);
    internal_storage.putUShort(LED_NVS_KEY_RAIL_MOHM, r_mohm);
    internal_storage.end();
}

uint16_t led_rail_resistance_mohm()
{
    _led_rail_load();
    return led_rail_mohm;
}

// The strip current budget that the measured rail implies, clamped to the console's
// range. Advisory only — the console shows it, nothing applies it silently, because
// a measurement taken on USB or on a warm cell can overstate what the pack can do.
//
// The floor is 3500 mV on a recovered cell (owner, 2026-12-02): the sag allowance is
// measured from the open-circuit rail down to 3500, which is above the 3300 mV
// cut-off and just above the 3.39-3.46 V where this board has actually browned out
// — 3800 was too high and made every low cell suggest "nothing allowed". Not the
// 3100 mV battery warning: that answers a different question and would suggest a
// budget three times what the rail can carry. Same formula and same reasoning as
// Lightpack-C3's power_suggestion_ma(), with this board's floor.
#define LED_RAIL_FLOOR_MV 3500
uint16_t led_suggested_budget_ma()
{
    _led_rail_load();
    if (led_rail_mohm == 0)
        return LED_BUDGET_DEFAULT_MA; // never measured: the safe default
    // A rail already at or under the floor has no sag allowance left: suggest the
    // minimum rather than the default, which would be advice to brown out.
    if (led_rail_off_mv <= LED_RAIL_FLOOR_MV)
        return LED_BUDGET_MIN_MA;
    uint32_t ma = ((uint32_t)(led_rail_off_mv - LED_RAIL_FLOOR_MV) * 1000UL) / led_rail_mohm;
    return _led_budget_clamp((int)ma);
}

static uint8_t led_brightness_pct = LED_BRIGHTNESS_DEFAULT;

// The largest setBrightness value that keeps the strip inside its share of the
// budget. setBrightness(b) scales by (b+1)/256, so the constraint is
// n * 60 mA * (b+1)/256 <= allowance. Returns 0 when the budget leaves the strip
// nothing, which setBrightness(0) renders as "off" rather than as a dim guess.
static uint8_t _led_ceiling_clamp(uint16_t n)
{
    if (n == 0)
        return 0;
    uint32_t allowance = led_budget_ma;
    if (allowance == 0)
        return 0;
    uint32_t stored = allowance * 256UL / ((uint32_t)LED_PER_LED_MA * n);
    if (stored > 256)
        stored = 256;
    if (stored == 0)
        return 0;
    return (uint8_t)(stored - 1);
}

static uint8_t _led_ceiling_for(uint16_t n)
{
    return _led_ceiling_clamp(n);
}

// The value actually handed to setBrightness(): the user's level scaled into the
// per-count ceiling. 100% is the safe maximum for this strip length, not 255.
static uint8_t _led_effective_brightness()
{
    uint8_t ceiling = _led_ceiling_for(majora_led_count);
    if (ceiling == 0 || led_brightness_pct == 0)
        return 0;
    return (uint8_t)(((uint32_t)ceiling * led_brightness_pct + 50) / 100);
}

// ---------------------------------------------------------------------------
// Session-only "lights off" override — the gesture layer's fourth lights state
// ---------------------------------------------------------------------------
//
// Deliberately NOT persisted. The fourth double-tap (docs/gesture-map-v3.md
// §4.3) switches the strip off, and `leds/bright` must keep meaning "how bright
// this mask is", not "was it switched off last night": a mask already mounted on
// a wall has no touch path back to a lit strip if its next boot comes up at 0.
// So the saved level is left alone and only the value handed to setBrightness()
// is overridden for this session.
static bool led_off_override = false;

// Rough worst-case strip current at the given setBrightness value, for the log
// line and the console. Only a diagnostic: it assumes every LED at full white on
// all three channels.
static uint16_t _led_estimate_ma(uint16_t n, uint8_t level)
{
    if (level == 0)
        return 0; // setBrightness(0) scales every 8-bit channel to zero
    return (uint16_t)((uint32_t)LED_PER_LED_MA * n * (uint32_t)(level + 1) / 256UL);
}

// ---------------------------------------------------------------------------
// NVS persistence — mirrors the volume slider's pattern in wifi_portal.h, which
// is the established way settings survive a reboot.
// ---------------------------------------------------------------------------

static uint16_t _led_clamp_count(uint16_t n)
{
    if (n < 1)
        n = 1;
    if (n > MAJORA_MAX_LEDS)
        n = MAJORA_MAX_LEDS;
    return n;
}

uint16_t load_led_count()
{
    // Read-WRITE even though this only reads: a namespace that has never been
    // written does not exist, and a read-only open logs
    // "[E][Preferences.cpp:50] begin(): nvs_open failed: NOT_FOUND" on every boot
    // of a fresh device. A read-write open creates it instead. Same in
    // led_animations.h.
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    uint16_t n = internal_storage.getUShort(LED_NVS_KEY_COUNT, (uint16_t)MAJORA_LED_COUNT_DEFAULT);
    internal_storage.end();
    return _led_clamp_count(n);
}

void save_led_count(uint16_t n)
{
    n = _led_clamp_count(n);
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    internal_storage.putUShort(LED_NVS_KEY_COUNT, n);
    internal_storage.end();
    LOG("[LED] Saved count: %u\n", (unsigned)n);
}

// Brightness level, 0..100. Persisted separately from the volume ("audio"
// namespace) on purpose: they are unrelated settings.
static uint8_t _led_clamp_brightness(int p)
{
    if (p < 0)
        return 0;
    if (p > 100)
        return 100;
    return (uint8_t)p;
}

uint8_t load_led_brightness()
{
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    uint8_t p = internal_storage.getUChar(LED_NVS_KEY_BRIGHT, (uint8_t)LED_BRIGHTNESS_DEFAULT);
    internal_storage.end();
    led_brightness_pct = _led_clamp_brightness(p);
    return led_brightness_pct;
}

void save_led_brightness(uint8_t p)
{
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    internal_storage.putUChar(LED_NVS_KEY_BRIGHT, p);
    internal_storage.end();
    LOG("[LED] Saved brightness: %u%%\n", (unsigned)p);
}

// Device current budget, 300..2000 mA. Read-write open for the same NOT_FOUND
// reason as the count above.
uint16_t load_led_budget()
{
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    led_budget_ma = _led_budget_clamp(
        internal_storage.getUShort(LED_NVS_KEY_BUDGET, (uint16_t)LED_BUDGET_DEFAULT_MA));
    internal_storage.end();
    return led_budget_ma;
}

// ---------------------------------------------------------------------------
// Applying the configuration
// ---------------------------------------------------------------------------

// Defined in services/led_animations.h: it reports the strip's frame rate and duty,
// which needs the frame-period function from services/lightshow.h — included later
// in this translation unit, hence the forward declaration. Called from here so a
// RUNTIME count change reports the rate it just selected, not only the boot path
// (a 28 -> 144 change left no record of the new rate in the 2026-12-02 log).
void led_log_frame_plan();

// Resizes the strip and applies the ceiling scaled by the saved brightness. Safe
// to call at runtime (the web UI does): updateLength() reallocates the pixel
// buffer and clears it, and the per-LED buffers are all sized MAJORA_MAX_LEDS so
// nothing can be overrun.
static void _led_apply(uint16_t count)
{
    majora_led_count = count;
    majora.updateLength(majora_led_count);

    uint8_t ceiling = _led_ceiling_for(majora_led_count);
    uint8_t eff = led_off_override ? 0 : _led_effective_brightness();
    majora.setBrightness(eff);

    LOG("[LED] count=%u (max %u) budget=%u mA ceiling=%u/255 bright=%u%% eff=%u/255 (~%u mA worst case)%s\n",
        (unsigned)majora_led_count, (unsigned)MAJORA_MAX_LEDS,
        (unsigned)led_budget_ma,
        (unsigned)ceiling, (unsigned)led_brightness_pct, (unsigned)eff,
        (unsigned)_led_estimate_ma(majora_led_count, eff),
        led_off_override ? " [session off]" : "");

    // Put the strip OUT, for real. A WS2812 latches its last frame and keeps
    // displaying it while the MCU resets (the LEDs are powered independently), so a
    // board that reset with a lit strip starts the next boot with that load on the
    // rail — and the radio start a few hundred ms later is the heaviest moment this
    // board has. Field log 2026-12-02: a 144-LED strip at the 38/255 ceiling plus
    // `[NET] radio start: cell 3360 mV` browned the rail out four times in a row.
    //
    // This has to happen HERE, not next to majora.begin(): clear() only zeroes the
    // RAM buffer, and a show() before updateLength() above would transmit the
    // constructor's default length, leaving the rest of a longer strip still lit.
    majora.clear();
    majora.show();

    // The rate follows the count, so it belongs in the same log block.
    led_log_frame_plan();
}

// Boot path: read the persisted count, brightness and budget, then apply them.
// MUST run before the first show() — Adafruit's ESP32 driver grows its RMT encoding
// buffer to fit the largest frame ever transmitted and never shrinks it
// (esp.c:54-61, ~96 bytes per LED), so showing 200 LEDs once permanently commits
// 18.8 KB. The budget has to be loaded first: the ceiling is derived from it.
void apply_led_config()
{
    load_led_brightness();
    load_led_budget();
    _led_apply(load_led_count());
}

// Runtime setter for the web UI: persist, then apply live.
//
// Note for anyone raising the count from the UI: Adafruit's ESP32 driver grows its
// RMT encoding buffer (~96 bytes per LED) to the largest frame ever transmitted and
// never shrinks it (esp.c:54-61). Setting 200 and going back to 28 therefore leaves
// ~18.8 KB committed for the rest of the session. Harmless, but it is why the
// count should be set to the strip actually attached rather than experimented with.
void set_led_count(uint16_t n)
{
    n = _led_clamp_count(n);
    if (n == majora_led_count)
        return;
    save_led_count(n);
    _led_apply(n);
}

// Runtime budget setter for the web UI: persist, then re-derive the ceiling.
// Safe mid-show for the same reason as brightness — it only changes the value
// setBrightness holds and the ceiling behind it, not the strip geometry or any
// buffer. The console reads the new ceiling back on its next status poll.
void set_led_budget(uint16_t ma)
{
    ma = _led_budget_clamp((int)ma);
    if (ma == led_budget_ma)
        return;
    led_budget_ma = ma;
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    internal_storage.putUShort(LED_NVS_KEY_BUDGET, ma);
    internal_storage.end();

    uint8_t eff = led_off_override ? 0 : _led_effective_brightness();
    majora.setBrightness(eff);
    LOG("[LED] budget=%u mA -> ceiling %u/255, eff %u/255, ~%u mA worst case\n",
        (unsigned)led_budget_ma,
        (unsigned)_led_ceiling_for(majora_led_count), (unsigned)eff,
        (unsigned)_led_estimate_ma(majora_led_count, eff));
}

// Runtime brightness setter for the web UI. Unlike a count change this neither
// resizes the buffer nor stops a running show: setBrightness() scales at
// setPixelColor() time, so the next frame already uses the new level.
void set_led_brightness(uint8_t p)
{
    p = _led_clamp_brightness(p);
    // Any deliberate brightness from the console ends the gesture's session-only
    // "off" state: a user who drags the slider wants light, not to find the strip
    // still overridden off. This has to force the apply below even when the level
    // itself did not change, which is exactly the case it will meet (the slider
    // shows the saved level while the strip is overridden dark).
    bool was_overridden = led_off_override;
    if (p > 0)
        led_off_override = false;
    if (p == led_brightness_pct && !was_overridden)
        return;
    led_brightness_pct = p;
    save_led_brightness(p);
    uint8_t eff = _led_effective_brightness();
    majora.setBrightness(eff);
    LOG("[LED] brightness=%u%% (eff %u/255, ceiling %u/255, ~%u mA worst case)\n",
        (unsigned)p, (unsigned)eff,
        (unsigned)_led_ceiling_for(majora_led_count),
        (unsigned)_led_estimate_ma(majora_led_count, eff));
}

// Current ceiling and its worst-case current draw, for the web UI. Surfacing these
// matters: the ceiling is derived from the count, so changing the count silently
// changes how bright the strip can be, and the user should see why. The user
// brightness is a percentage of this ceiling, not of 255.
uint8_t led_brightness_ceiling()
{
    return _led_ceiling_for(majora_led_count);
}

uint8_t led_brightness_percent()
{
    return led_brightness_pct;
}

// The strip current budget, for the console.
uint16_t led_budget_milliamps()
{
    return led_budget_ma;
}

uint8_t led_effective_brightness()
{
    // The value the strip is actually rendering at, so the console's `eff` cannot
    // disagree with the panel while the session-only override is on.
    return led_off_override ? 0 : _led_effective_brightness();
}

uint16_t led_worst_case_ma()
{
    if (led_off_override)
        return 0; // setBrightness(0) scales every channel to zero
    return _led_estimate_ma(majora_led_count, _led_effective_brightness());
}

// Session-only "lights off" — the gesture layer's fourth lights state
// (docs/gesture-map-v3.md §4.3). Never touches NVS; see the note at
// led_off_override above.
//
// The OFF direction must be applied by the CALLER only after its confirmation
// blinks have finished: setBrightness() scales the ui_feedback overlay too, so
// switching off first would render the four blinks invisible.
bool led_off_override_active()
{
    return led_off_override;
}

void set_led_off_override(bool on)
{
    if (on == led_off_override)
        return;
    led_off_override = on;
    majora.setBrightness(on ? 0 : _led_effective_brightness());
    LOG("[LED] lights %s (session only; saved brightness %u%%)\n",
        on ? "off" : "on", (unsigned)led_brightness_pct);
}

#endif // SERVICE_LED_CONFIG
