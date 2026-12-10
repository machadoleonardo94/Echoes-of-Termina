# Mask layouts for the 28-LED face

> **Status:** current · verified 2026-12-01 · owner firmware

**Status:** implemented, build 52 · 2026-12-01
**Source of truth:** [`src/services/led_layout.h`](../src/services/led_layout.h). This note
explains why the tables are shaped the way they are and how to read them; the tables
themselves must not be copied out of the header, or the two will drift.

---

## 1. The problem

The V1 mask's chain does not run left to right across the face. It visits the centre
column, the eyes and the spikes in the order that was easiest to wire, so a generated
animation that maps bands onto pixel positions — the FFT's centre-out spread — lights
physically mismatched pairs. The spectrum is correct and the face still reads lopsided.

A mask layout replaces the position mapping with a **band table**: which zone each
frequency band should light. It is a preference, not a calibration — no measurement is
involved, only the drawing and the assembly.

## 2. How to read the tables

An FFT table is ordered by **band**, not by pixel position. At 28 LEDs the FFT has 14
bands and one mirror pair per band, so band `b` lights two zones:

```
left  = table[b]        (1-based, as in the editor and .echoes files)
right = table[27 - b]
```

The first 14 entries walk one side from bass to treble; the last 14 walk the other side
back from treble to bass. **Do not index these tables by a logical pixel position** —
that puts Mask B's eyes at the treble end and makes the remap look broken.

Two presets:

| Preset | Eyes | Path |
|---|---|---|
| `Mask A` | band 8 (mid frequency) | bottom of the centre column → top → the eyes → bottom and side spikes → horns |
| `Mask B` | band 0 (bass) | the eyes → bottom and side spikes → horns → the centre column, bottom → top |

Both are permutations of 1..28, both were checked against `echoes_outline.dxf`, and every
pair `(t[b], t[27-b])` is a mirror about the mask's vertical axis. The V1 assembly was
confirmed to follow that drawing.

Spot checks against `led_layout.h`, useful when reading a bench report:

| | band 0 | band 8 | band 13 |
|---|---|---|---|
| Mask A | 15 / 16 (bottom of the centre column) | 27 / 28 (the eyes) | 21 / 22 (horns) |
| Mask B | 27 / 28 (the eyes) | 11 / 12 | 1 / 2 |

## 3. The envelope is not the FFT table

The level animation gets its own order, `led_envelope_height`, and it is deliberately
**not** the A/B table. A bar should fill by physical height, bottom to top; following a
frequency contour makes it jump from the top of the centre column to the eyes and then to
the bottom spikes. Read it in the same pair form, where the index is a height step rather
than a band:

```
step k -> (led_envelope_height[k], led_envelope_height[27 - k])
```

It is sorted by the DXF y coordinate (Y-down), so step 0 is the bottom spikes (zones
17/26) and step 13 is the top horns (21/22). Mask A and Mask B share this order, so
switching between them changes the FFT and leaves the envelope identical: what the
envelope gains from a layout is the height order, not the A/B path.

## 4. Scope and conditions

- **Generated animations only.** An authored `.echoes` show addresses physical zones
  directly and is never remapped. A layout change cannot break a show that already plays.
- **28 LEDs only.** `led_layout_table()` and `led_envelope_table()` return `nullptr` when
  `majora_led_count != 28`, and every renderer keeps its original centre-out mapping. The
  selected value is still stored, so fitting the mask later activates it without a visit
  to the console.
- **Validation.** Both the boot load and the runtime setter check that the table is a
  permutation of 1..28. A duplicated or missing zone is refused (strip fallback at boot,
  rejected set at runtime) instead of silently leaving LEDs dark at a show.
- **Mid-show safe.** The setter only changes which physical zones the generated renderers
  paint; it does not resize the strip or touch a show's buffer.
- Persisted in the LED namespace (`led`) under `layout`; the boot log prints the choice
  and says when it is inactive because the strip is not 28 LEDs.

## 5. From the console

| Endpoint | Purpose |
|---|---|
| `POST /api/leds` `layout=0..2` | 0 = strip (no remap), 1 = Mask A, 2 = Mask B; persisted and applied live |
| `GET /api/status` `layout` | the selected value, so the page and the device cannot disagree |
| `POST /api/leds/layout-test` | walk the 14 pairs of the selected layout; `400` when no mask table is active |

The LED card's **Test layout** button is enabled only when the strip is 28 LEDs and a
layout is selected. The walk is a request, not a setting: 14 pairs at 300 ms each, drawn
by the `UI_FB_LAYOUT` overlay, so the handler returns at once and neither the decoder nor a
running show is held for the ~4.3 s. The walk clears the strip after its last pair, and the
overlay's exit path clears it again.

How to read the result:

- **Two lit LEDs per step, physically mirrored.** That is a correct table.
- **Mirrored but the pair order runs the wrong way** (bass at the outer spikes instead of
  the centre column): the table was indexed by position, not by band.
- **A step with one LED, or a dark step:** a duplicated zone in the table; the permutation
  check should have refused it, so the check itself is the bug.
- **The envelope** is verified separately: play any track with the envelope animation and
  the bar must fill bottom to top. It will not follow the A/B pair order, by design (§3).

## 6. Not covered

- The second LED channel (`Strip_output`, GPIO19 on the V2/V3 map) is not driven yet, so
  no layout applies to it.
- No layout exists for any strip length other than 28; those keep the centre-out mapping.
- Nothing here is measured against battery current. A layout changes *which* zones a band
  lights, never how many, so the brightness ceiling and the worst-case current in
  `led_config.h` are unaffected.

## See also

- [`src/services/led_layout.h`](../src/services/led_layout.h) — the tables and the checks.
- [`src/services/led_animations.h`](../src/services/led_animations.h) — where the FFT and
  envelope consume them.
- [`src/services/ui_feedback.h`](../src/services/ui_feedback.h) — the pair walk.
- [`wifi-console-evaluation.md`](wifi-console-evaluation.md) — the console card.
