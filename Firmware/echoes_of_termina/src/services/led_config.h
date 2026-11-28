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

//*  THE TWO LIMITS, AND WHICH ONE BINDS
//*  The load-enabler PMOS cannot sustain more than 4 A of battery drain (owner,
//*  2026-11-27; the Lightpack-C3 document says the same of the same part). That is
//*  a DEVICE limit: strip plus ESP32, amplifier and card must stay under it, so the
//*  strip's share is 4 A minus a reserve for the rest of the board.
//*
//*  It is not, however, the limit that decides brightness. The rail browns out long
//*  before 4 A: measured source resistance is ~220 mOhm (see
//*  docs/power-characterisation-v1-plan.md 9.2), so 4 A would sag 880 mV and put a
//*  full cell below 3.3 V. The step table below therefore stays conservative — it
//*  holds the strip at 1.3-1.7 A, which is where a ~3.8 V rail floor lands once the
//*  radio's TX peaks are accounted for. Raise the table only together with a
//*  rail-feedback guard (Lightpack-C3 services/power_guard.h is the reference).
//*
//*  Worth repeating: budget is the DEVICE ceiling, the step table is the RAIL
//*  ceiling. They answer different questions and must not be merged.
#define POWER_DRAIN_MAX_MA 4000UL // PMOS: hard device limit, battery side
#define LED_BOARD_RESERVE_MA 300UL // ESP32 with WiFi TX peaks, amp, SD
#define LED_STRIP_BUDGET_MA (POWER_DRAIN_MAX_MA - LED_BOARD_RESERVE_MA)
#define LED_PER_LED_MA 60 // WS2812 worst case at full white, all three channels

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

// The strip budget that the measured rail implies, clamped to the device limit.
// Advisory only — the console shows it, nothing applies it silently, because a
// measurement taken on USB or on a warm cell can overstate what the pack can do.
//
// The floor here is the BROWNOUT rail (~3800 mV, gesture map 10.11), not the
// 3100 mV battery warning: those answer different questions, and using the warning
// threshold would suggest a budget three times what the rail can carry.
#define LED_RAIL_FLOOR_MV 3800
uint16_t led_suggested_budget_ma()
{
    _led_rail_load();
    if (led_rail_off_mv <= LED_RAIL_FLOOR_MV || led_rail_mohm == 0)
        return LED_STRIP_BUDGET_MA;
    uint32_t ma = ((uint32_t)(led_rail_off_mv - LED_RAIL_FLOOR_MV) * 1000UL) / led_rail_mohm;
    if (ma > LED_STRIP_BUDGET_MA)
        ma = LED_STRIP_BUDGET_MA;
    return (uint16_t)ma;
}

static uint8_t led_brightness_pct = LED_BRIGHTNESS_DEFAULT;

// Step table (the intended ceiling for a given strip length).
static uint8_t _led_ceiling_step(uint16_t n)
{
    if (n <= 28)
        return 255; // unscaled: preserves every existing mask show byte-for-byte
    if (n <= 56)
        return 127; // 50%
    if (n <= 96)
        return 63;  // 25%
    if (n <= 144)
        return 38;  // 15.2%
    return 31;      // 12.5% for 145..200
}

// Derived clamp: the largest setBrightness value that still keeps the strip inside
// the current budget. setBrightness(b) scales by (b+1)/256, so the constraint is
// n * 60 mA * (b+1)/256 <= budget.
static uint8_t _led_ceiling_clamp(uint16_t n)
{
    if (n == 0)
        return 0;
    uint32_t stored = (uint32_t)LED_STRIP_BUDGET_MA * 256UL / ((uint32_t)LED_PER_LED_MA * n);
    if (stored > 256)
        stored = 256;
    if (stored == 0)
        return 0;
    return (uint8_t)(stored - 1);
}

static uint8_t _led_ceiling_for(uint16_t n)
{
    uint8_t step = _led_ceiling_step(n);
    uint8_t clamp = _led_ceiling_clamp(n);
    return step < clamp ? step : clamp;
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

// ---------------------------------------------------------------------------
// Applying the configuration
// ---------------------------------------------------------------------------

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

    LOG("[LED] count=%u (max %u) ceiling=%u/255 bright=%u%% eff=%u/255 (~%u mA worst case)%s\n",
        (unsigned)majora_led_count, (unsigned)MAJORA_MAX_LEDS,
        (unsigned)ceiling, (unsigned)led_brightness_pct, (unsigned)eff,
        (unsigned)_led_estimate_ma(majora_led_count, eff),
        led_off_override ? " [session off]" : "");
}

// Boot path: read the persisted count and brightness, then apply them. MUST run
// before the first show() — Adafruit's ESP32 driver grows its RMT encoding buffer
// to fit the largest frame ever transmitted and never shrinks it (esp.c:54-61,
// ~96 bytes per LED), so showing 200 LEDs once permanently commits 18.8 KB.
void apply_led_config()
{
    load_led_brightness();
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
