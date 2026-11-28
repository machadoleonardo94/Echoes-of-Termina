#if !defined(SERVICE_BUTTONS)
#define SERVICE_BUTTONS

//? ------------------------------------------------------------------------------------------
//*! Button input — two buttons, polled, debounced, event-emitting.
//*!
//*!  Two layers, deliberately apart:
//*!    buttons.h  (this file) — turns pin levels into gestures. Knows nothing
//*!                             about audio, WiFi or LEDs.
//*!    controls.h             — binds gestures to features. That is the file to
//*!                             edit when the interface changes.
//*!
//*!  Wiring (see shared/pinout.h):
//*!    BTN_PROG  prog_switch  GPIO0   pulled up,   press shorts to GND  (active LOW)
//*!    BTN_EXT   button       pinout.h pulled down, press feeds 3V3      (active HIGH)
//*!
//*!  Polled, not interrupt-driven. GPIO0 is the boot-strapping pin and shares a
//*!  node with the USB adapter's auto-reset RC network (the 100 nF there makes an
//*!  injected glitch last tens of milliseconds), and it idles on a weak ~45k
//*!  internal pull-up. An edge ISR on that node latched every microsecond-scale
//*!  glitch the strip, the I2S clocks and the amplifier inject, which arrived in
//*!  the log as phantom presses. Polling costs one digitalRead() per button per
//*!  loop and lets a level have to survive a debounce window before it counts.
//*!
//*!  Gesture ladder, per button, in the order the state machine decides it:
//*!    MIN_PRESS   shorter than this is electrical noise and is discarded
//*!    CLICK       press released before HOLD_MS, and no further press within
//*!                multi_gap_ms of the release        → BTN_EV_CLICK
//*!    DOUBLE      2 presses in one burst                → BTN_EV_DOUBLE
//*!    TRIPLE      3 presses in one burst                → BTN_EV_TRIPLE
//*!    HOLD        still down after HOLD_MS              → BTN_EV_HOLD, then
//*!                BTN_EV_REPEAT every REPEAT_MS while it stays down, then
//*!                BTN_EV_RELEASE (this used to drive a volume ramp; in the wall
//*!                map REPEAT is emitted and logged but ignored by controls.h)
//*!    VERY_LONG   still down after VERY_LONG_MS         → BTN_EV_VERY_LONG
//*!
//*!  Two map-independent rules sit on top of the ladder:
//*!    BTN_BOOT_GUARD_MS  nothing is sampled for 2 s after reset, and a pin that
//*!                       is already down at that boundary is adopted as the
//*!                       power-on press and swallowed until release
//*!    from_boot          a press observed when the pin was configured is the
//*!                       press that powered the board on (or woke it): never a
//*!                       gesture, swallowed until release
//*!
//*!  A hold cancels the burst it interrupts: press-press-hold is a HOLD, never a
//*!  DOUBLE followed by a hold.
//*!
//*!  ── multi_gap_ms, and why a button would set it to 0 ─────────────────────
//*!  Reserving the DOUBLE and TRIPLE slots costs latency on every single click:
//*!  the tap cannot be committed until the window closes, because at the moment
//*!  of release a second tap may still be coming. Measured on the bench board,
//*!  that is a 400 ms delay between the finger leaving the button and anything
//*!  happening — paid on the most frequent gesture there is.
//*!
//*!  So the window is a per-button property. A button whose clicks are
//*!  single-purpose sets it to 0: the click is emitted the moment the button comes
//*!  up, and the DOUBLE/TRIPLE tiers simply do not exist for that button (two
//*!  taps produce two clicks, which is what a user tapping twice on a
//*!  single-purpose button means). A button that carries a ladder keeps a window
//*!  and pays the latency on its clicks only.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

// Diagnostic build (-DBUTTON_TRACE=1): log every raw edge and a periodic idle
// level report for both pins. This is what proves an external button is wired
// correctly, and controls.h uses it to refuse disruptive actions.
#ifndef BUTTON_TRACE
#define BUTTON_TRACE 0
#endif

enum ButtonId : uint8_t
{
    BTN_PROG = 0, // GPIO0  — onboard PROG/BOOT button, active LOW
    BTN_EXT = 1,  // pin `button` — external button, active HIGH
    BTN_COUNT = 2
};
enum ButtonEvent : uint8_t
{
    BTN_EV_CLICK = 0, // short press, burst closed
    BTN_EV_DOUBLE,    // two presses in one burst
    BTN_EV_TRIPLE,    // three presses in one burst
    BTN_EV_HOLD,      // held past HOLD_MS (fires once)
    BTN_EV_REPEAT,    // still held, every REPEAT_MS after HOLD
    BTN_EV_RELEASE,   // released after a HOLD
    BTN_EV_VERY_LONG, // held past VERY_LONG_MS (fires once, swallows repeats)
};

typedef void (*ButtonHandler)(ButtonId id, ButtonEvent event, uint16_t held_ms);

// ---------------------------------------------------------------------------
// Timing
// ---------------------------------------------------------------------------

#define BTN_DEBOUNCE_MS 25    // a level must hold this long before it is believed
#define BTN_MIN_PRESS_MS 50   // anything shorter is a blip, not a human
#define BTN_HOLD_MS 600       // press-and-hold starts here (pause gesture)
#define BTN_REPEAT_MS 150     // auto-repeat period while held (diagnostic only now)
// 1 s of margin under the touch module's own 5 s release in normal (non-latched)
// mode. No gesture may need more than 4 s: the module lets go by itself, so a
// press that is still "down" at 5 s is the hardware, not the user. Keep this in
// one place — a later module revision is the only thing that should change it.
#define BTN_VERY_LONG_MS 4000 // network / standby, cleared on release
#define BTN_MULTI_GAP_MS 400  // gap that closes a click burst
#define BTN_MAX_CLICKS 3      // a 4th press in a burst stays a TRIPLE
// No input is measured before this. A touch still down when setup() finishes is
// the press that powered the board on, and the module releases at 5 s, so 2 s is
// enough to be sure — and it gives control back quickly. See the guard in
// buttons_poll() and docs/gesture-map-v3.md §3.2.
#define BTN_BOOT_GUARD_MS 2000

// ---------------------------------------------------------------------------
// Wiring table — one line per button, the only place a pin is named.
// `multi_gap_ms` is that button's click-decision window; 0 means "commit the
// click on release" (see the multi_gap_ms note above).
// ---------------------------------------------------------------------------

struct ButtonWiring
{
    uint8_t pin;
    uint8_t active_level; // the level a press produces
    const char *name;
    uint16_t multi_gap_ms;
};

static const ButtonWiring button_wiring[BTN_COUNT] = {
    // PROG is the service button, not part of the user map: the wall product
    // reaches power-off with a 4 s hold and nothing else uses it. It has no
    // DOUBLE or TRIPLE, so its clicks are instant.
    {prog_switch, LOW, "PROG", 0},
    // EXT (TOUCH1) carries the whole user interface — click, double, triple, 4 s —
    // and the 40 cm touch lead plus the 5 s module release are why it pays the
    // click window and why VERY_LONG stays at 4 s.
    {button, HIGH, "EXT", BTN_MULTI_GAP_MS},
};

struct ButtonRuntime
{
    bool raw;               // most recent sample (may still be bouncing)
    bool stable;            // debounced level, true == pressed
    bool from_boot;         // press was already down when the pin was configured
    uint32_t raw_change_ms; // when raw last changed
    uint32_t pressed_ms;    // when the settled press began
    uint32_t last_repeat_ms;
    uint32_t burst_deadline_ms; // when a pending click burst stops waiting
    uint16_t last_held_ms;
    uint8_t clicks;         // presses counted in the open burst
    bool hold_reported;
    bool very_long_reported;
};

static ButtonRuntime buttons[BTN_COUNT];
static ButtonHandler button_handler = nullptr;
static uint32_t button_heartbeat_ms = 0;
// Set by the first poll at or after BTN_BOOT_GUARD_MS, which also samples the
// pins once and adopts whatever is already down as a boot press. Never cleared:
// a light-sleep wake re-arms through buttons_begin(), which owns its own
// from_boot rule, and the 2 s boot window does not apply to a wake.
static bool button_boot_guard_done = false;

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

static const char *button_id_name(ButtonId id)
{
    return button_wiring[id].name;
}

static const char *button_event_name(ButtonEvent event)
{
    switch (event)
    {
    case BTN_EV_CLICK: return "click";
    case BTN_EV_DOUBLE: return "double";
    case BTN_EV_TRIPLE: return "triple";
    case BTN_EV_HOLD: return "hold";
    case BTN_EV_REPEAT: return "repeat";
    case BTN_EV_RELEASE: return "release";
    case BTN_EV_VERY_LONG: return "very-long";
    }
    return "?";
}

static void button_emit(ButtonId id, ButtonEvent event, uint16_t held_ms)
{
#if BUTTON_TRACE
    LOG("[BTN] %s %s (%u ms)\n", button_id_name(id),
        button_event_name(event), (unsigned)held_ms);
#else
    // REPEAT is still emitted — it is the tick that proves a long hold is alive —
    // but it has no consumer in the wall map and it fires every 150 ms, which put
    // ~27 lines into the port for one 4 s gesture on the bench (2026-11-27 13:58)
    // and buried the events that matter. Diagnostic builds keep it.
    if (event != BTN_EV_REPEAT)
        LOG("[BTN] %s %s (%u ms)\n", button_id_name(id),
            button_event_name(event), (unsigned)held_ms);
#endif
    if (button_handler != nullptr)
        button_handler(id, event, held_ms);
}

// ---------------------------------------------------------------------------
// Setup / poll
// ---------------------------------------------------------------------------

void buttons_begin(ButtonHandler handler)
{
    button_handler = handler;

    for (uint8_t i = 0; i < BTN_COUNT; i++)
    {
        const ButtonWiring &w = button_wiring[i];
        // The internal pull is what holds the pin at its idle level: `button`
        // has a pull-down resistor on the PCB, but there is no reason to make
        // the firmware depend on it (and the ESP32's own pull is enough).
        pinMode(w.pin, (w.active_level == LOW) ? INPUT_PULLUP : INPUT_PULLDOWN);

        ButtonRuntime &b = buttons[i];
        b.raw = b.stable = (digitalRead(w.pin) == w.active_level);
        b.raw_change_ms = millis();

        // A button that is already down here is the press that powered the board
        // on (or the one that woke it from light sleep). It is NOT a gesture:
        // setup() does not poll, so this press is only observed seconds later,
        // and without this flag the state machine measures `held` from
        // `pressed_ms` — which was never set, i.e. from boot — and fabricates a
        // multi-second HOLD followed by VERY_LONG. That is exactly the phantom
        // "5 s press then volume-up + WiFi restore" seen on cold boots.
        // Suppress it until it is released; the next press is a normal gesture.
        b.pressed_ms = millis();
        b.from_boot = b.stable;

        // Once per boot, and again only when a pin BECOMES down at this call.
        //
        // buttons_begin() runs again after EVERY light-sleep wake — every 10 s while
        // standby holds — so an unconditional line here wrote two banners per cycle,
        // ~17k lines a day, which is what buried the bench log (2026-11-27 20:03-20:09,
        // one pair per wake for forty minutes). The 2026-11-28 17:20 log showed the
        // same shape again for a *held* button: the light sleep returned immediately
        // (the finger was the wake source), buttons_begin() ran, and `b.stable` was
        // true every time. The line is news only on a transition, not on every
        // re-entry, so remember the previous level per button.
        static bool banner_logged = false;
        static bool was_down[BTN_COUNT] = {false};
        const bool became_down = b.stable && !was_down[i];
        was_down[i] = b.stable;
        if (!banner_logged || became_down)
        {
            banner_logged = true;
            LOG("[BTN] %s on GPIO%u, active %s — idle level %s\n",
                          w.name, (unsigned)w.pin,
                          (w.active_level == LOW) ? "LOW (press to GND)" : "HIGH (press to 3V3)",
                          b.stable ? "PRESSED AT BOOT (ignored until release)" : "released");
        }
    }
}

void buttons_poll()
{
    uint32_t now = millis();

    // ── 0. Boot guard ───────────────────────────────────────────────────────
    // Nothing is sampled before BTN_BOOT_GUARD_MS. The pins are read exactly once
    // at the boundary, and a pin that is down there is adopted as a boot press
    // and swallowed until release.
    //
    // The boundary is the FIRST POLL, not literally 2000 ms: setup() does not
    // poll, so on the bench the first pass lands at the end of setup (~3.7 s with
    // an SD mount). A press that starts after the guard but before that first poll
    // is therefore adopted too, which is the safe direction — the alternative is
    // measuring it from `pressed_ms` and fabricating a hold.
    //
    // Both halves are load-bearing. Skipping the guard lets the press that
    // powered the board be measured from the first poll. Skipping the adoption
    // does the same for a press that started *during* the window: HOLD would
    // fire 600 ms after the boundary and pause the track when the module let go
    // at 5 s. See docs/gesture-map-v3.md §3.2.
    if (!button_boot_guard_done)
    {
        if (now < BTN_BOOT_GUARD_MS)
            return;

        button_boot_guard_done = true;
        for (uint8_t i = 0; i < BTN_COUNT; i++)
        {
            const ButtonWiring &w = button_wiring[i];
            ButtonRuntime &b = buttons[i];
            bool down = (digitalRead(w.pin) == w.active_level);

            b.raw = b.stable = down;
            b.raw_change_ms = now;
            b.pressed_ms = now;
            b.from_boot = down;
            b.clicks = 0;
            b.hold_reported = false;
            b.very_long_reported = false;

            LOG("[BTN] %s first poll at %u ms (guard %u ms) — level is %s\n",
                w.name, (unsigned)now, (unsigned)BTN_BOOT_GUARD_MS,
                down ? "PRESSED (adopted as a boot press, ignored until release)" : "released");
        }
        return; // the next pass starts the state machine on a settled level
    }

    for (uint8_t i = 0; i < BTN_COUNT; i++)
    {
        const ButtonWiring &w = button_wiring[i];
        ButtonRuntime &b = buttons[i];

        // ── 1. Sample, and remember when the raw level last moved ───────────
        bool raw = (digitalRead(w.pin) == w.active_level);
        if (raw != b.raw)
        {
            b.raw = raw;
            b.raw_change_ms = now;
#if BUTTON_TRACE
            LOG("[BTN] %s raw -> %s @%u ms\n", w.name,
                          raw ? "PRESSED" : "released", (unsigned)now);
#endif
        }

        // ── 2. Believe the level only once it has held still ────────────────
        if ((now - b.raw_change_ms) >= BTN_DEBOUNCE_MS && raw != b.stable)
        {
            b.stable = raw;

            if (raw)
            {
                // Press begins. `clicks` is deliberately NOT cleared here: a
                // press inside an open burst is the second or third click of
                // that burst. The burst closes itself in step 4 below.
                b.pressed_ms = now;
                b.hold_reported = false;
                b.very_long_reported = false;
            }
            else
            {
                uint32_t held = now - b.pressed_ms;

                if (b.from_boot)
                {
                    // The press that started before setup (power-on or wake) ends
                    // here. It was never a gesture; report it once and swallow it.
                    b.from_boot = false;
                    b.last_held_ms = (uint16_t)min(held, (uint32_t)0xFFFF);
                    LOG("[BTN] %s release after boot press (%u ms) — ignored\n",
                                  w.name, (unsigned)b.last_held_ms);
                }
                else if (held < BTN_MIN_PRESS_MS)
                {
                    // Electrical blip, not a human. Leave the open burst alone:
                    // a real tap in progress must not be disturbed by noise.
                    LOG("[BTN] %s ignored %u ms blip\n", w.name, (unsigned)held);
                }
                else if (b.hold_reported)
                {
                    b.last_held_ms = (uint16_t)min(held, (uint32_t)0xFFFF);
                    button_emit((ButtonId)i, BTN_EV_RELEASE, b.last_held_ms);
                }
                else
                {
                    b.last_held_ms = (uint16_t)min(held, (uint32_t)0xFFFF);
                    if (w.multi_gap_ms == 0)
                    {
                        // Single-purpose button: nothing can follow this tap that
                        // would reinterpret it, so decide it now. This is the whole
                        // point of a 0 window — no waiting on a click that is never
                        // going to be a double.
                        button_emit((ButtonId)i, BTN_EV_CLICK, b.last_held_ms);
                    }
                    else
                    {
                        if (b.clicks < BTN_MAX_CLICKS)
                            b.clicks++;
                        b.burst_deadline_ms = now + w.multi_gap_ms;
                    }
                }
            }
        }

        // ── 3. While it is down: hold → very-long → repeat ──────────────────
        // Not for a boot press: it is not a gesture, so it must not ramp the
        // volume, trigger the very-long action or reboot the board.
        if (b.stable && !b.from_boot)
        {
            uint32_t held = now - b.pressed_ms;

            if (!b.hold_reported && held >= BTN_HOLD_MS)
            {
                b.hold_reported = true;
                b.clicks = 0; // the hold swallows whatever burst it interrupted
                b.last_repeat_ms = now;
                button_emit((ButtonId)i, BTN_EV_HOLD, (uint16_t)min(held, (uint32_t)0xFFFF));
            }
            else if (b.hold_reported)
            {
                if (!b.very_long_reported && held >= BTN_VERY_LONG_MS)
                {
                    // VERY_LONG claims the gesture: a reboot-class action is
                    // about to happen, so the repeat train that a ramp was
                    // running on stops here rather than carrying on underneath.
                    b.very_long_reported = true;
                    button_emit((ButtonId)i, BTN_EV_VERY_LONG, (uint16_t)min(held, (uint32_t)0xFFFF));
                }
                else if (!b.very_long_reported && now - b.last_repeat_ms >= BTN_REPEAT_MS)
                {
                    b.last_repeat_ms = now;
                    button_emit((ButtonId)i, BTN_EV_REPEAT, (uint16_t)min(held, (uint32_t)0xFFFF));
                }
            }
        }
        // ── 4. Or, if the burst went quiet, decide click / double / triple ──
        else if (b.clicks > 0 && (int32_t)(now - b.burst_deadline_ms) >= 0)
        {
            uint8_t n = b.clicks;
            b.clicks = 0;
            ButtonEvent event = (n >= 3) ? BTN_EV_TRIPLE
                               : (n == 2) ? BTN_EV_DOUBLE
                                          : BTN_EV_CLICK;
            button_emit((ButtonId)i, event, b.last_held_ms);
        }
    }

#if BUTTON_TRACE
    // Periodic idle census: the quickest way to see a dead wire (a pin that
    // never reads its idle level), a stuck button, or which pin a press lands on.
    if (now - button_heartbeat_ms >= 5000)
    {
        button_heartbeat_ms = now;
        // One line, not one LOG per button: the census is a single reading.
        char line[96];
        int n = snprintf(line, sizeof(line), "[BTN] levels:");
        for (uint8_t i = 0; i < BTN_COUNT && n < (int)sizeof(line); i++)
            n += snprintf(line + n, sizeof(line) - (size_t)n, " %s(GPIO%u)=%s",
                          button_wiring[i].name,
                          (unsigned)button_wiring[i].pin,
                          digitalRead(button_wiring[i].pin) ? "HIGH" : "LOW");
        LOG("%s\n", line);
    }
#endif
}

// Raw press mask, one bit per ButtonId.
//
// "Raw" is the point: this is the pin level as sampled this pass, without the
// debounce window, the 400 ms burst window or the boot guard's adoption. The
// standby grace (services/controls.h) has to notice a NEW finger within
// milliseconds — a CLICK would only be emitted 400 ms after the release, which
// is after the board has already gone to sleep.
uint8_t buttons_pressed_mask()
{
    uint8_t mask = 0;
    for (uint8_t i = 0; i < BTN_COUNT; i++)
        if (buttons[i].raw)
            mask |= (uint8_t)(1u << i);
    return mask;
}

#endif // SERVICE_BUTTONS
