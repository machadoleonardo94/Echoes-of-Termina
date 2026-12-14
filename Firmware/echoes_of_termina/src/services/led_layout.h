#if !defined(SERVICE_LED_LAYOUT)
#define SERVICE_LED_LAYOUT

//? ------------------------------------------------------------------------------------------
//*! 28- and 12-LED mask layout presets for the generated FFT animation.
//*!
//*  THE PROBLEM
//*  The V1 mask's chain does not run left-to-right across the face. It visits the
//*  centre column, the eyes and the spikes in the order that was easiest to wire, so
//*  the FFT's centre-out band mapping lights physically mismatched pairs: the display
//*  is lopsided even though the spectrum itself is correct.
//*!
//*  HOW TO READ THE FFT TABLES — this is the part that is easy to get wrong:
//*  An FFT table is ordered by BAND, not by pixel position. At 28 LEDs the FFT has 14
//*  bands and at 12 LEDs it has 6, one mirror pair per band. For band b:
//*      left zone  = table[b]              (1-based, as in the editor and .echoes files)
//*      right zone = table[count - 1 - b]
//*  Do NOT index these tables by a logical pixel position: that would put Mask B's
//*  eyes at the treble end instead of the bass end. The envelope tables use the same
//*  pair form, but their index is a height step, not a frequency band.
//*!
//*  THE 28-LED PRESETS
//*  A: eyes as mid frequency. The path starts at the bottom of the centre column,
//*     climbs to the top, jumps to the eyes (band 8), then runs along the bottom
//*     and side spikes up to the horns.
//*  B: eyes as bass. The path starts at the eyes (band 0), runs around the bottom and
//*     side spikes up to the horns, then climbs the centre column from bottom to top.
//*  Both were checked against echoes_outline.dxf: every pair (t[b], t[27-b]) is a
//*  mirror pair across the mask's vertical axis, and the V1 assembly was confirmed to
//*  follow that drawing.
//*!
//*  THE 12-LED CASE
//*  The 12-LED build is the 10 spikes + 2 eyes: the 28-LED face with the 16
//*  centre-column zones removed. Spikes are 1..10 clockwise; eyes are 11/12.
//*  There is only one FFT path, so Mask A and Mask B select the ENVELOPE order:
//*      A: height order, bottom-to-top (eyes at step 3)
//*      B: FFT order, eyes first (a radial fill)
//*  Both are permutations of 1..12; see led_envelope_12_a/b.
//*!
//*  ORIENTATION NOTE
//*  The DXF is Y-down in the editor (see ui/led_canvas.py), which is why the spike
//*  names in core/majoras_loader.py read "upside down" against the physical mask. The
//*  zone numbers are what matter here; do not re-order the tables from those names.
//*!
//*  SCOPE
//*  Generated animations only. At 28 LEDs the FFT uses the selected A/B frequency
//*  path and the envelope uses a separate height-sorted order. At 12 LEDs the FFT
//*  path is fixed and A/B choose the envelope order. Authored .echoes shows address
//*  physical zones directly and are never remapped.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

typedef enum
{
    LED_LAYOUT_STRIP = 0,  // identity: 1..N (and every non-mask strip length)
    LED_LAYOUT_MASK_A = 1, // 28: eyes mid; 12: height envelope
    LED_LAYOUT_MASK_B = 2, // 28: eyes bass; 12: FFT-order envelope
} led_layout_t;

#ifndef LED_LAYOUT_DEFAULT
#define LED_LAYOUT_DEFAULT LED_LAYOUT_STRIP
#endif

#define LED_LAYOUT_NVS_KEY "layout"

// Both 28-LED tables are permutations of 1..28; the boot check rejects a missing or
// duplicated zone. A keeps the eyes at band 8; B rotates the same cycle so the eyes
// are band 0.
static const uint8_t led_layout_mask_a[28] = {
    15, 14, 11, 10, 7, 5, 4, 1, 27, 17, 18, 19, 20, 21,
    22, 23, 24, 25, 26, 28, 2, 3, 6, 8, 9, 12, 13, 16};
static const uint8_t led_layout_mask_b[28] = {
    27, 17, 18, 19, 20, 21, 15, 14, 11, 10, 7, 5, 4, 1,
    2, 3, 6, 8, 9, 12, 13, 16, 22, 23, 24, 25, 26, 28};

// Envelope order: one mirror pair per physical height, bottom to top. This is
// deliberately NOT the FFT table: the FFT's eyes-at-band-8 and spike runs make a
// level bar jump around, while a bar should simply fill upward. Read it in the same
// pair form as the FFT tables:
//     step k -> (led_envelope_height[k], led_envelope_height[27 - k])
// Sorted by the DXF y coordinate (which is Y-down), so step 0 is the bottom spikes
// (zones 17/26) and step 13 is the top horns (21/22).
static const uint8_t led_envelope_height[28] = {
    17, 15, 14, 11, 18, 10, 19, 7, 20, 27, 5, 4, 1, 21,
    22, 2, 3, 6, 28, 23, 8, 24, 9, 25, 12, 13, 16, 26};

// 12-LED tables: the same face without the 16 centre-column zones. Spikes are
// 1..10 clockwise, eyes 11/12, so the pair form is (t[b], t[11 - b]).
static const uint8_t led_layout_mask_12[12] = {
    12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
// A: height order, bottom-to-top. Pairs (5,6)...(1,10); eyes at step 3.
static const uint8_t led_envelope_12_a[12] = {
    6, 7, 8, 11, 9, 10, 1, 2, 12, 3, 4, 5};
// B: FFT order, eyes first. Pairs (12,11),(1,10)...(5,6); a radial fill.
static const uint8_t led_envelope_12_b[12] = {
    12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

static_assert(sizeof(led_layout_mask_a) == 28, "Mask A table must hold 28 zones");
static_assert(sizeof(led_layout_mask_b) == 28, "Mask B table must hold 28 zones");
static_assert(sizeof(led_envelope_height) == 28, "Envelope table must hold 28 zones");
static_assert(sizeof(led_layout_mask_12) == 12, "12-LED mask table must hold 12 zones");
static_assert(sizeof(led_envelope_12_a) == 12, "12-LED envelope A must hold 12 zones");
static_assert(sizeof(led_envelope_12_b) == 12, "12-LED envelope B must hold 12 zones");

static uint8_t led_layout_mode = LED_LAYOUT_DEFAULT;

static bool _led_layout_mode_valid(uint8_t m)
{
    return m <= (uint8_t)LED_LAYOUT_MASK_B;
}

// A table is valid only if it is a permutation of 1..n. This is what catches a
// transcription omission before it turns into unlit zones at a show.
static bool _led_layout_table_valid(const uint8_t *t, uint8_t n)
{
    if (n < 1 || n > 28)
        return false;
    uint32_t seen = 0;
    for (uint8_t i = 0; i < n; i++)
    {
        uint8_t v = t[i];
        if (v < 1 || v > n)
            return false;
        uint32_t bit = 1UL << (v - 1);
        if (seen & bit)
            return false;
        seen |= bit;
    }
    return seen == ((1UL << n) - 1);
}

static const uint8_t *_led_layout_table_for(uint8_t m)
{
    if (m == LED_LAYOUT_MASK_A)
        return led_layout_mask_a;
    if (m == LED_LAYOUT_MASK_B)
        return led_layout_mask_b;
    return nullptr;
}

// Validate the tables for the length actually attached. A preset chosen for a
// different length is stored but not checked here.
static bool _led_layout_tables_valid(uint8_t m)
{
    if (m == LED_LAYOUT_STRIP)
        return true;
    if (majora_led_count == 28)
        return _led_layout_table_valid(_led_layout_table_for(m), 28) &&
               _led_layout_table_valid(led_envelope_height, 28);
    if (majora_led_count == 12)
        return _led_layout_table_valid(led_layout_mask_12, 12) &&
               _led_layout_table_valid(led_envelope_12_a, 12) &&
               _led_layout_table_valid(led_envelope_12_b, 12);
    return true;
}

// The table the FFT should use, or nullptr for identity. At 28 LEDs the selected
// A/B path; at 12 LEDs the single 12-zone path.
const uint8_t *led_layout_table()
{
    if (majora_led_count == 28)
        return _led_layout_table_for(led_layout_mode);
    if (majora_led_count == 12 && led_layout_mode != LED_LAYOUT_STRIP)
        return led_layout_mask_12;
    return nullptr;
}

// The envelope's order, or nullptr for the ordinary centre-out bar. At 28 LEDs
// A and B share the height order; at 12 LEDs A/B select height vs FFT order.
const uint8_t *led_envelope_table()
{
    if (led_layout_mode == LED_LAYOUT_STRIP)
        return nullptr;
    if (majora_led_count == 28)
        return led_envelope_height;
    if (majora_led_count == 12)
    {
        if (led_layout_mode == LED_LAYOUT_MASK_A)
            return led_envelope_12_a;
        return led_envelope_12_b;
    }
    return nullptr;
}

const char *led_layout_name()
{
    if (majora_led_count == 12)
    {
        if (led_layout_mode == LED_LAYOUT_MASK_A)
            return "mask 12 (height)";
        if (led_layout_mode == LED_LAYOUT_MASK_B)
            return "mask 12 (fft)";
        return "strip";
    }
    switch (led_layout_mode)
    {
    case LED_LAYOUT_MASK_A:
        return "mask A";
    case LED_LAYOUT_MASK_B:
        return "mask B";
    default:
        return "strip";
    }
}

uint8_t led_layout_get()
{
    return led_layout_mode;
}

void save_led_layout(uint8_t m)
{
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    internal_storage.putUChar(LED_LAYOUT_NVS_KEY, m);
    internal_storage.end();
    LOG("[LED] Saved layout: %u\n", (unsigned)m);
}

// Runtime setter for the console. Safe mid-show: it only changes which physical
// zones the generated animations paint; it does not resize the strip or touch a
// show's buffer.
void set_led_layout(uint8_t m)
{
    if (!_led_layout_mode_valid(m))
        m = LED_LAYOUT_STRIP;
    if (m == led_layout_mode)
        return;
    if (!_led_layout_tables_valid(m))
    {
        LOG("[LED] Layout %u rejected: table is not a valid permutation\n", (unsigned)m);
        return;
    }
    led_layout_mode = m;
    save_led_layout(m);
    LOG("[LED] Layout -> %s%s\n", led_layout_name(),
        (m != LED_LAYOUT_STRIP && majora_led_count != 12 && majora_led_count != 28)
            ? " (inactive: not a 12- or 28-LED mask)" : "");
}

// Boot path. Read-write even though this only reads: an absent namespace logs
// NOT_FOUND on every first boot otherwise (same reason as led_config.h).
void load_led_layout()
{
    internal_storage.begin(LED_NVS_NAMESPACE, false);
    uint8_t m = internal_storage.getUChar(LED_LAYOUT_NVS_KEY, (uint8_t)LED_LAYOUT_DEFAULT);
    internal_storage.end();

    if (!_led_layout_mode_valid(m))
        m = LED_LAYOUT_STRIP;
    if (!_led_layout_tables_valid(m))
    {
        LOG("[LED] Layout %u invalid; using strip\n", (unsigned)m);
        m = LED_LAYOUT_STRIP;
    }
    led_layout_mode = m;
    LOG("[LED] Layout: %s%s\n", led_layout_name(),
        (m != LED_LAYOUT_STRIP && majora_led_count != 12 && majora_led_count != 28)
            ? " (inactive: not a 12- or 28-LED mask)" : "");
}

#endif // SERVICE_LED_LAYOUT
