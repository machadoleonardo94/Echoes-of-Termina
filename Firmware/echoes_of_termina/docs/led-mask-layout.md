# Mask layouts for the 28- and 12-LED faces

> **Status:** current · implemented 2026-12-12 · owner firmware

**Status:** implemented 2026-12-12 · bench verification pending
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

An FFT table is ordered by **band**, not by pixel position. Band `b` lights two zones:

```
28 LEDs, 14 bands:  left = table[b]      right = table[27 - b]
12 LEDs,  6 bands:  left = table[b]      right = table[11 - b]
```

In words, `right = table[count - 1 - b]`. The zone numbers are 1-based, as in the editor
and `.echoes` files. **Do not index these tables by a logical pixel position** — that
puts Mask B's eyes at the treble end and makes the remap look broken.

The envelope tables use the same pair form, but their index is a height step, not a
frequency band.

## 3. The 28-LED presets

Two presets, both permutations of 1..28:

| Preset | Eyes | Path |
|---|---|---|
| `Mask A` | band 8 (mid frequency) | bottom of the centre column → top → the eyes → bottom and side spikes → horns |
| `Mask B` | band 0 (bass) | the eyes → bottom and side spikes → horns → the centre column, bottom → top |

Both were checked against `echoes_outline.dxf`: every pair `(t[b], t[27-b])` is a mirror
about the mask's vertical axis. The V1 assembly was confirmed to follow that drawing.

Spot checks against `led_layout.h`, useful when reading a bench report:

| | band 0 | band 8 | band 13 |
|---|---|---|---|
| Mask A | 15 / 16 (bottom of the centre column) | 27 / 28 (the eyes) | 21 / 22 (horns) |
| Mask B | 27 / 28 (the eyes) | 11 / 12 | 1 / 2 |

## 4. The 12-LED case

The 12-LED build is the 10 spikes + 2 eyes: the same face with the 16 centre-column
zones removed. The spikes are `1..10` clockwise; the eyes are `11/12`. The chain is
spikes first, then eyes.

The FFT has 6 bands, so the table is:

```
12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
```

which pairs as:

| Band | Pair | Physical |
|---|---|---|
| 0 | 12 / 11 | eyes |
| 1 | 1 / 10 | top spikes |
| 2 | 2 / 9 | upper spikes |
| 3 | 3 / 8 | side spikes |
| 4 | 4 / 7 | lower spikes |
| 5 | 5 / 6 | bottom spikes |

There is only one FFT path at 12 LEDs, so **Mask A and Mask B select the envelope order
instead**:

| Preset | 12-LED envelope |
|---|---|
| `Mask A` | height order, bottom-to-top; eyes at step 3 |
| `Mask B` | FFT order, eyes first; a radial fill |

Both envelope tables are permutations of 1..12. Read them in the pair form:

```
A:  6, 7, 8, 11, 9, 10, 1, 2, 12, 3, 4, 5
    steps: (5,6), (4,7), (3,8), (11,12), (2,9), (1,10)

B:  12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
    steps: (12,11), (1,10), (2,9), (3,8), (4,7), (5,6)
```

`A` is the face's height order: the bar fills from the bottom spikes up through the
eyes to the top spikes. `B` follows the FFT path: it grows from the eyes outward. Both
are persisted; switching Mask A/B changes the envelope without a reflash.

## 5. The envelope is not the FFT table

The level animation gets its own order, `led_envelope_height`, and at 28 LEDs it is
deliberately **not** the A/B table. A bar should fill by physical height, bottom to top;
following a frequency contour makes it jump from the top of the centre column to the
eyes and then to the bottom spikes. Read it in the same pair form, where the index is a
height step rather than a band:

```
step k -> (led_envelope_height[k], led_envelope_height[27 - k])
```

It is sorted by the DXF y coordinate (which is Y-down), so step 0 is the bottom spikes
(17/26) and step 13 is the top horns (21/22). Mask A and Mask B share this order at 28
LEDs, so switching between them changes the FFT and leaves the envelope identical.

At 12 LEDs the envelope is the table selected by A/B, as above. `Mask A` keeps the
height-sorted behaviour; `Mask B` is the radial FFT order.

## 6. Scope and conditions

- **Generated animations only.** An authored `.echoes` show addresses physical zones
  directly and is never remapped. A layout change cannot break a show that already plays.
- **28 or 12 LEDs only.** `led_layout_table()` and `led_envelope_table()` return
  `nullptr` for any other length, and every renderer keeps its original centre-out
  mapping. The selected value is still stored, so fitting the mask later activates it
  without a visit to the console.
- **12 LEDs is also a strip length.** The bench unit and the battery runs use `leds=12`;
  do not auto-apply a 12-LED table on the count alone. The layout setting is the signal,
  exactly as it is for 28.
- **Validation.** Both the boot load and the runtime setter check that the table is a
  permutation of `1..count` for the length actually attached. A duplicated or missing
  zone is refused (strip fallback at boot, rejected set at runtime) instead of silently
  leaving LEDs dark at a show.
- **Mid-show safe.** The setter only changes which physical zones the generated renderers
  paint; it does not resize the strip or touch a show's buffer.
- Persisted in the LED namespace (`led`) under `layout`; the boot log prints the choice
  and says when it is inactive because the strip is not a 12- or 28-LED mask.

## 7. From the console

| Endpoint | Purpose |
|---|---|
| `POST /api/leds` `layout=0..2` | 0 = strip (no remap), 1 = Mask A, 2 = Mask B; persisted and applied live |
| `GET /api/status` `layout` | the selected value, so the page and the device cannot disagree |
| `POST /api/leds/layout-test` | walk the 14 pairs (28 LEDs) or 6 pairs (12 LEDs); `400` when no mask table is active |

The LED card's **Test layout** button is enabled only when the strip is 12 or 28 LEDs and
a layout is selected. The walk is a request, not a setting: one pair every 300 ms, drawn
by the `UI_FB_LAYOUT` overlay, so the handler returns at once and neither the decoder nor
a running show is held. The walk clears the strip after its last pair, and the overlay's
exit path clears it again.

How to read the result:

- **Two lit LEDs per step, physically mirrored.** That is a correct table.
- **Mirrored but the pair order runs the wrong way** (bass at the outer spikes instead of
  the centre column): the table was indexed by position, not by band.
- **A step with one LED, or a dark step:** a duplicated zone in the table; the permutation
  check should have refused it, so the check itself is the bug.
- **The envelope** is verified separately: play any track with the envelope animation. On
  a 28-LED mask it must fill bottom to top; on a 12-LED mask, Mask A fills by height and
  Mask B grows from the eyes.

## 8. Not covered

- The second LED channel (`Strip_output`, GPIO19 on the V2/V3 map) is not driven yet, so
  no layout applies to it.
- No layout exists for any strip length other than 28 or 12; those keep the centre-out
  mapping.
- The desktop editor's `majoras_loader.py` still loads 28 zones. A 12-zone map for
  previewing or authoring `.echoes` shows on the 12-LED mask is separate work.
- Nothing here is measured against battery current. A layout changes *which* zones a band
  lights, never how many, so the brightness ceiling and the worst-case current in
  `led_config.h` are unaffected.

## See also

- [`src/services/led_layout.h`](../src/services/led_layout.h) — the tables and the checks.
- [`src/services/led_animations.h`](../src/services/led_animations.h) — where the FFT and
  envelope consume them.
- [`src/services/ui_feedback.h`](../src/services/ui_feedback.h) — the pair walk.
- [`wifi-console-evaluation.md`](wifi-console-evaluation.md) — the console card.
