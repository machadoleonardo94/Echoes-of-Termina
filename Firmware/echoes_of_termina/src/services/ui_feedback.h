#if !defined(SERVICE_UI_FEEDBACK)
#define SERVICE_UI_FEEDBACK

//? ------------------------------------------------------------------------------------------
//*! UI feedback — the strip as the interface's answer.
//*!
//*!  With one reachable input and no screen, some actions cannot be confirmed
//*!  anywhere else:
//*!    • "cycle LED animation" changes a setting whose two audible modes only look
//*!      different once music is playing, so the user would be tapping blind
//*!    • a lights-off or a pause needs an answer the hand can see from across a room
//*!    • a mode switch reboots the board — 8 s of nothing, right after a gesture that
//*!      needs to be acknowledged
//*!
//*!  So the strip carries the acknowledgements, in both modes, for free: the LEDs are
//*!  already there, already driven, and cost nothing on the audio path. See
//*!  docs/gesture-map-v3.md §4.5.
//*!
//*!  The volume bar used to live here. Volume is console-only in the wall map, and
//*!  the bar went with the ramp (docs/gesture-map-v3.md §4.4) — it was removed, not
//*!  unbound.
//*!
//*!  ── How it takes over ─────────────────────────────────────────────────────
//*!  The overlay OWNS the strip while a gesture is being reported, and the other two
//*!  renderers stand down (run_lightshow() and run_led_animation() both consult
//*!  ui_feedback_active()). That is not politeness: each of them ends its frame with
//*!  majora.show(), which blocks for the whole RMT transfer (~29 µs per LED, ~4 ms at
//*!  144 LEDs). Two renderers drawing the same frame would halve the frame rate for
//*!  no visible gain.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

// Forward declaration, on purpose. lightshow.h and led_animations.h both have to
// consult ui_feedback_active() to stand down while the overlay draws, so this file
// has to come BEFORE them — which means the frame period they own is declared here
// rather than pulled in. One translation unit, so the definition later in
// lightshow.h is the same function.
uint16_t lightshow_frame_period_ms();

// How long a report stays on the strip after the last update.
#define UI_FLASH_TOTAL_MS 700 // one confirmation sequence, start to finish

enum UiFeedbackMode : uint8_t
{
    UI_FB_IDLE = 0,
    UI_FB_FLASH,   // N blinks, framed in a colour that says what was confirmed
    UI_FB_PREVIEW, // a steady fill held for a duration (console's "Test light")
    UI_FB_LAYOUT,  // one mirror pair at a time (console's "Test layout")
};

static UiFeedbackMode ui_fb_mode = UI_FB_IDLE;
static uint32_t ui_fb_until_ms = 0;
static uint32_t ui_fb_last_frame_ms = 0;
static uint8_t ui_fb_blinks = 0; // how many blinks to draw
static uint32_t ui_fb_color = 0; // packed NEO_RGB, 24-bit: a uint16_t would truncate it
static uint8_t ui_fb_layout_step = 0;
static uint32_t ui_fb_layout_next_ms = 0;

// True while the overlay is drawing. run_lightshow()/run_led_animation() yield on it.
bool ui_feedback_active() { return ui_fb_mode != UI_FB_IDLE; }

// ---------------------------------------------------------------------------
// Requests
// ---------------------------------------------------------------------------

// `blinks` flashes in `color` (packed 24-bit, as majora.Color() returns). Used to
// confirm an animation change (blink count = animation + 1), the fourth lights
// state (four blinks, then dark) and a mode switch before the reboot.
void ui_flash(uint8_t blinks, uint32_t color)
{
    if (blinks == 0)
        blinks = 1;
    if (blinks > 4)
        blinks = 4;
    ui_fb_mode = UI_FB_FLASH;
    ui_fb_blinks = blinks;
    ui_fb_color = color;
    ui_fb_until_ms = millis() + UI_FLASH_TOTAL_MS;
    ui_fb_last_frame_ms = 0;
}

// Steady fill at `color` for `duration_ms`. The console's "Test light" uses this to
// answer "is the strip working?" and to show the configured brightness without
// needing a song playing. It is just another overlay: a running show/animation
// stands down for the duration and resumes where its playhead says it should be.
void ui_preview(uint32_t color, uint32_t duration_ms)
{
    if (duration_ms < 100)
        duration_ms = 100;
    if (duration_ms > 10000)
        duration_ms = 10000; // a stuck request must not leave the strip lit forever
    ui_fb_mode = UI_FB_PREVIEW;
    ui_fb_color = color;
    ui_fb_until_ms = millis() + duration_ms;
    ui_fb_last_frame_ms = 0;
}

// Walk the 14 mirror pairs of the selected mask layout, one pair every 300 ms.
// Non-blocking on purpose: the pump advances it, so the HTTP handler returns at
// once and neither the decoder nor a show is held for the ~4 s the walk takes.
// The caller is expected to check that a mask layout is actually active.
#define UI_LAYOUT_TEST_STEP_MS 300
#define UI_LAYOUT_TEST_TOTAL_MS (LED_LAYOUT_MASK_BANDS * UI_LAYOUT_TEST_STEP_MS + 100)

void ui_layout_test_start()
{
    if (led_layout_table() == nullptr)
        return;
    ui_fb_mode = UI_FB_LAYOUT;
    ui_fb_layout_step = 0;
    ui_fb_layout_next_ms = millis();
    ui_fb_until_ms = millis() + UI_LAYOUT_TEST_TOTAL_MS;
    ui_fb_last_frame_ms = 0;
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

static void _ui_fb_fill(uint32_t color)
{
    for (uint16_t i = 0; i < majora_led_count; i++)
        majora.setPixelColor(i, color);
    majora.show();
}

static void _ui_fb_clear()
{
    _ui_fb_fill(0);
}

// One band pair per step, in band order 0..13. table[b] and table[27-b] are exactly
// the two zones the FFT lights for that band, so a correct walk shows two physically
// mirrored LEDs at a time and a wrong table shows it immediately.
static void _ui_fb_draw_layout(uint32_t now)
{
    if ((int32_t)(now - ui_fb_layout_next_ms) < 0)
        return;
    ui_fb_layout_next_ms = now + UI_LAYOUT_TEST_STEP_MS;

    const uint8_t *table = led_layout_table();
    if (table == nullptr || ui_fb_layout_step >= LED_LAYOUT_MASK_BANDS)
    {
        _ui_fb_clear();
        return;
    }

    uint16_t a = (uint16_t)(table[ui_fb_layout_step] - 1);
    uint16_t b = (uint16_t)(table[27 - ui_fb_layout_step] - 1);
    majora.clear();
    if (a < majora_led_count)
        majora.setPixelColor(a, majora.Color(255, 255, 255));
    if (b < majora_led_count)
        majora.setPixelColor(b, majora.Color(255, 255, 255));
    majora.show();
    ui_fb_layout_step++;
}

static void _ui_fb_draw_flash(uint32_t now)
{
    // The blink is derived from elapsed time rather than counted per frame, so the
    // cadence does not depend on the frame period (which scales with strip length).
    uint32_t elapsed = UI_FLASH_TOTAL_MS - (uint32_t)(ui_fb_until_ms - now);
    uint32_t slot = UI_FLASH_TOTAL_MS / ui_fb_blinks;
    if (slot == 0)
        slot = 1;
    bool on = (elapsed % slot) < (slot / 2);

    uint32_t color = on ? ui_fb_color : 0;
    _ui_fb_fill(color);
}

// Frame pump. Call once per loop(), after buttons_poll().
void ui_feedback_pump()
{
    if (ui_fb_mode == UI_FB_IDLE)
        return;

    uint32_t now = millis();
    if ((int32_t)(now - ui_fb_until_ms) >= 0)
    {
        ui_fb_mode = UI_FB_IDLE;
        // Clear on the way out. Without this the last overlay frame would stay lit
        // whenever nothing else is rendering (LED_ANIM_NONE and no show playing).
        _ui_fb_clear();
        return;
    }

    // The pair walk runs on its own 300 ms step, not the render frame period.
    if (ui_fb_mode == UI_FB_LAYOUT)
    {
        _ui_fb_draw_layout(now);
        return;
    }

    uint32_t period = lightshow_frame_period_ms();
    if (period == 0)
        period = 16;
    if (ui_fb_last_frame_ms != 0 && now - ui_fb_last_frame_ms < period)
        return;
    ui_fb_last_frame_ms = now;

    if (ui_fb_mode == UI_FB_PREVIEW)
        _ui_fb_fill(ui_fb_color);
    else
        _ui_fb_draw_flash(now);
}

// Blocking acknowledgement, for the one action that is about to take the CPU away:
// a mode switch reboots the board, so the user sees three flashes and then the
// strip go dark, which is what tells them the gesture was accepted rather than
// missed. ~0.9 s, paid once, on a gesture nobody makes by accident.
void ui_flash_blocking(uint8_t blinks, uint32_t color)
{
    for (uint8_t b = 0; b < blinks; b++)
    {
        for (uint16_t i = 0; i < majora_led_count; i++)
            majora.setPixelColor(i, color);
        majora.show();
        delay(120);
        for (uint16_t i = 0; i < majora_led_count; i++)
            majora.setPixelColor(i, 0);
        majora.show();
        delay(120);
    }
}

#endif // SERVICE_UI_FEEDBACK
