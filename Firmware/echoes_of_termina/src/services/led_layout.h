#if !defined(SERVICE_LED_LAYOUT)
#define SERVICE_LED_LAYOUT

//? ------------------------------------------------------------------------------------------
//*! 28-LED mask layout presets for the generated FFT animation.
//*!
//*  THE PROBLEM
//*  The V1 mask's chain does not run left-to-right across the face. It visits the
//*  centre column, the eyes and the spikes in the order that was easiest to wire, so
//*  the FFT's centre-out band mapping lights physically mismatched pairs: the display
//*  is lopsided even though the spectrum itself is correct.
//*!
//*  HOW TO READ THE FFT TABLES — this is the part that is easy to get wrong:
//*  An FFT table is ordered by BAND, not by pixel position. At 28 LEDs the FFT has 14
//*  bands, one mirror pair per band. For band b:
//*      left zone  = table[b]      (1-based, as in the editor and .echoes files)
//*      right zone = table[27 - b]
//*  The first half walks one side from bass to treble; the second half walks the other
//*  side back from treble to bass. Do NOT index these tables by a logical pixel
//*  position: that would put Mask B's eyes at the treble end instead of the bass end.
//*  The envelope table uses the same pair form, but its index is a height step, not a
//*  frequency band; see its comment below.
//*!
//*  THE TWO PRESETS
//*  A: eyes as mid frequency. The path starts at the bottom of the centre column,
//*     climbs to the top, jumps to the eyes (band 8), then runs along the bottom
//*     and side spikes up to the horns.
//*  B: eyes as bass. The path starts at the eyes (band 0), runs around the bottom and
//*     side spikes up to the horns, then climbs the centre column from bottom to top.
//*  Both were checked against echoes_outline.dxf: every pair (t[b], t[27-b]) is a
//*  mirror pair across the mask's vertical axis, and the V1 assembly was confirmed to
//*  follow that drawing.
//*!
//*  ORIENTATION NOTE
//*  The DXF is Y-down in the editor (see ui/led_canvas.py), which is why the spike
//*  names in core/majoras_loader.py read "upside down" against the physical mask. The
//*  zone numbers are what matter here; do not re-order the tables from those names.
//*!
//*  SCOPE
//*  Generated animations only. The FFT uses the selected A/B frequency path; the
//*  envelope uses a separate height-sorted order (see led_envelope_height) because a
//*  level bar should fill bottom-to-top, not follow a frequency contour. Authored
//*  .echoes shows address physical zones directly and are never remapped.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

typedef enum
{
    LED_LAYOUT_STRIP = 0,  // identity: 1..28 (and every non-28 strip length)
    LED_LAYOUT_MASK_A = 1, // V1 mask, eyes as mid frequency (band 8)
    LED_LAYOUT_MASK_B = 2, // V1 mask, eyes as bass (band 0)
} led_layout_t;

#ifndef LED_LAYOUT_DEFAULT
#define LED_LAYOUT_DEFAULT LED_LAYOUT_STRIP
#endif

#define LED_LAYOUT_NVS_KEY "layout"
#define LED_LAYOUT_MASK_BANDS 14 // 28 LEDs / 2 per band

// Both tables are permutations of 1..28; the boot check rejects a missing or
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

static_assert(sizeof(led_layout_mask_a) == 28, "Mask A table must hold 28 zones");
static_assert(sizeof(led_layout_mask_b) == 28, "Mask B table must hold 28 zones");
static_assert(sizeof(led_envelope_height) == 28, "Envelope table must hold 28 zones");

static uint8_t led_layout_mode = LED_LAYOUT_DEFAULT;

static bool _led_layout_mode_valid(uint8_t m)
{
    return m <= (uint8_t)LED_LAYOUT_MASK_B;
}

// A table is valid only if it is a permutation of 1..28. This is what catches a
// transcription omission before it turns into unlit zones at a show.
static bool _led_layout_table_valid(const uint8_t *t)
{
    uint32_t seen = 0;
    for (uint8_t i = 0; i < 28; i++)
    {
        uint8_t v = t[i];
        if (v < 1 || v > 28)
            return false;
        uint32_t bit = 1UL << (v - 1);
        if (seen & bit)
            return false;
        seen |= bit;
    }
    return seen == 0x0FFFFFFFUL;
}

static const uint8_t *_led_layout_table_for(uint8_t m)
{
    if (m == LED_LAYOUT_MASK_A)
        return led_layout_mask_a;
    if (m == LED_LAYOUT_MASK_B)
        return led_layout_mask_b;
    return nullptr;
}

// The table the FFT should use, or nullptr for identity. Mask layouts are only
// meaningful at 28 LEDs; a longer strip keeps the existing centre-out mapping.
const uint8_t *led_layout_table()
{
    if (majora_led_count != 28)
        return nullptr;
    return _led_layout_table_for(led_layout_mode);
}

// The envelope's height order, or nullptr for the ordinary centre-out bar. The
// envelope uses the same "is this a mask?" signal as the FFT (28 LEDs and a mask
// layout selected), but not the A/B frequency path: a level bar should fill by
// height, not by spectrum. Mask A and Mask B share this order.
const uint8_t *led_envelope_table()
{
    if (majora_led_count != 28)
        return nullptr;
    if (led_layout_mode == LED_LAYOUT_STRIP)
        return nullptr;
    return led_envelope_height;
}

const char *led_layout_name()
{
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
    if (m != LED_LAYOUT_STRIP &&
        (!_led_layout_table_valid(_led_layout_table_for(m)) ||
         !_led_layout_table_valid(led_envelope_height)))
    {
        LOG("[LED] Layout %u rejected: table is not a permutation of 1..28\n", (unsigned)m);
        return;
    }
    led_layout_mode = m;
    save_led_layout(m);
    LOG("[LED] Layout -> %s%s\n", led_layout_name(),
        (m != LED_LAYOUT_STRIP && majora_led_count != 28) ? " (inactive until 28 LEDs)" : "");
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
    if (m != LED_LAYOUT_STRIP &&
        (!_led_layout_table_valid(_led_layout_table_for(m)) ||
         !_led_layout_table_valid(led_envelope_height)))
    {
        LOG("[LED] Layout %u invalid; using strip\n", (unsigned)m);
        m = LED_LAYOUT_STRIP;
    }
    led_layout_mode = m;
    LOG("[LED] Layout: %s%s\n", led_layout_name(),
        (m != LED_LAYOUT_STRIP && majora_led_count != 28) ? " (inactive: not 28 LEDs)" : "");
}

#endif // SERVICE_LED_LAYOUT
