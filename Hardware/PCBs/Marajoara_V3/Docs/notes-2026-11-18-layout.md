# Marajoara V3 — layout review

> **Status:** historical · verified 2026-11-20 · owner hardware

> **Snapshot (2026-11-18), annotated 2026-11-20:** the counts in §1 describe that day's board (153
> footprints, 755 tracks, 185 vias). The current files carry 155 footprints and 758 track segments.
> [`CAPABILITIES.md`](CAPABILITIES.md) now lives in this folder too.

Consolidated notes on the routed board, written 2026-11-18 while the design is in the last DRC steps.
Companion to `notes-2026-11-17-review.md` (schematic) and `CAPABILITIES.md` (what the board promises).

Everything here is measured from the files with `kicad-cli` and the `pcbnew` API, or computed from
first principles. Items that could not be checked from the files are collected in §9 and are the only
ones that need eyes on the bench.

---

## 1. State of the board

| | |
|---|---|
| Source | `Marajoara_V3.kicad_pcb`, read-only |
| Stack | **2 copper layers** (F/B), 1 oz assumed |
| Outline | **230.8 × 176.5 mm** — mask-shaped, not rectangular |
| Footprints | **150** placed, 132 nets |
| Routing | **741 track segments, 181 vias, 4375 mm of copper** |
| Zones | 2 × `GND` pour, both layers |
| Connectivity | **0 unconnected items** — the board is fully routed |
| Via drill | 0.3 mm on all 181 |

The netlist and the PCB agree: DRC's schematic-parity pass reports **no pad/net mismatches**. The
recent pin edits propagated correctly, which is the thing that most often goes wrong at this stage.

---

## 2. DRC status

31 violations, and they are all cosmetic or environmental:

| Type | Count | What it means |
|---|---|---|
| `lib_footprint_issues` | **27** | the libraries `Aleoexpress` and `PCM_Espressif` are not in the current library table — every part from them warns. Not a board defect, but it makes the project non-reproducible on a fresh machine |
| `silk_edge_clearance` | 2 | silkscreen clipped by the board edge at (196.6, 163.7) |
| `silk_over_copper` | 2 | silkscreen clipped by a solder-mask opening at (205.4, 113.2) |

**98 schematic-parity problems, all of one kind:** `footprint_symbol_field_mismatch` on the
`Datasheet` field — PCB holds `~`, schematic holds empty. Harmless, and fixable in bulk with *Update
PCB from Schematic* if a clean report is wanted.

### The seven ignored checks

DRC's clean result excludes these; two of them hide real assembly-level questions, so I checked them
by hand:

| Ignored check | Manual result |
|---|---|
| `footprint_type_mismatch` | **6 footprints** whose pads disagree with the footprint's own attribute: `JP1`, `JP2`, `JP3` (SMD pads, not marked SMD), `TF1` (microSD tray), `U1` (TP4056) — same, and `U8` (INMP441: **THT pads, not marked through-hole**) |
| `missing_courtyard` | **2 footprints** with no courtyard: `U4`, `U5` — both are the DNP amplifier modules, so harmless |
| `pth/npth_inside_courtyard` | not checkable without running them; the 6 above are the risk group |
| `footprint_filters_mismatch` | not reported; the 6 above cover the likely cases |
| `track_not_centered_on_via`, `tuning_profile_track_geometries` | fabrication/quality-of-life only |

The six attribute mismatches do not affect copper. They affect **assembly classification** — the
position/BOM files group parts by that attribute, so a through-hole module marked as SMD can land in
the wrong feeder group. Worth fixing before the pick-and-place file is exported.

---

## 3. The pin changes

Only one pair moved since the schematic review, and the whole trap network moved with it:

| Net | Was | **Now** | Consequence |
|---|---|---|---|
| `Button_GPIO` (primary touch) | IO32 | **IO33** (pad 9) | the +BATT-powered module, the 3.3 V zener D10, the 100 nF C30 and the latch diode D7 all moved with it |
| `Button2_GPIO` (secondary touch) | IO33 | **IO32** (pad 8) | the 3.3 V-powered module and its 100 k R14 |

Electrically this is benign: both are RTC GPIOs with touch capability, neither is a strapping pin, and
the cold-start path (touch → D7 → Q2 gate → latch) is hardware and does not care which GPIO reads it.
What must change is **everything that names a pin** — the firmware pin map, `CAPABILITIES.md` §9 and
§11, and the PDF.

### Current pin map (from the netlist, U2 pads)

| Pad | GPIO | Net | Pad | GPIO | Net |
|---|---|---|---|---|---|
| 4 | IO36 | `ADC1_0` rail | 25 | IO0 | `PROG` |
| 5 | IO39 | `ADC1_1` cell | 26 | IO4 | `latch_enable` |
| 6 | IO34 | `I2S_MIC_D` | 30 | IO18 | `I2S_LRC` |
| 7 | IO35 | `PWR_SRC` | 31 | IO19 | `Strip_out` |
| 8 | IO32 | **`Button2_GPIO`** | 33 | IO21 | `SDA` |
| 9 | IO33 | **`Button_GPIO`** | 36 | IO22 | `SCL` |
| 10 | IO25 | `I2S_MIC_WS` | 37 | IO23 | `Mask_out` |
| 11 | IO26 | `I2S_MIC_BCLK` | 34 | IO3 | `RX0` |
| 12 | IO27 | `I2S_SPK_BCLK` | 35 | IO1 | `TX0` |
| 13 | IO14 | `SD_CLK` | 23 | IO15 | `SD_CMD` |
| 16 | IO13 | `I2S_SPK_D` | 24 | IO2 | `SD_D0` |
| 14, 27, 28, 29 | IO12, 16, 17, 5 | reserved, unconnected | | | |

---

## 4. Power distribution — the one real electrical risk

> **Updated 2026-11-19:** the rail below was widened to 0.65/0.8 mm; the numbers in this section are
> the pre-widening measurement. See §14 for the current figures (0.69 Ω, −27 %).

Copper is 1 oz, so a trace's resistance is **0.486 mΩ per square**, i.e. per metre:

| Width | Ω per metre | 1 A drop per 100 mm |
|---|---|---|
| 0.3 mm | 1.62 | 162 mV |
| **0.5 mm** | **0.97** | **97 mV** |
| 0.8 mm | 0.61 | 61 mV |
| 1.2 mm | 0.41 | 41 mV |
| 1.5 mm | 0.32 | 32 mV |
| 2.0 mm | 0.24 | 24 mV |

Measured lengths and the resulting summed resistance:

| Net | Total length | Widths used | Summed R | Note |
|---|---|---|---|---|
| **`VCC`** | 945 mm | **885 mm at 0.5** | **≈0.86 Ω** | the LED rail, spread across the whole mask |
| **`+BATT`** | 200 mm | 198 mm at 0.8 | **≈0.12 Ω** | cell → fuse → latch |
| `VUSB` | 114 mm | 50 mm at **0.2**, 31 at 0.3, 23 at 0.5 | ≈0.20 Ω | the 0.2 mm run needs identifying (§9) |
| `+3.3V` | 180 mm | 86 at 0.5, 78 at **0.3** | ≈0.22 Ω | 0.11 V at the ESP32's 0.5 A peak |
| `3V3MCU` | 8 mm | 0.5 | 8 mΩ | fine |
| `GND` | 22 mm of track | zones on both layers | — | the pour carries the return |

**The sag budget at 1.6 A, cell to the far pixel:**

| Element | Drop |
|---|---|
| `+BATT` (0.12 Ω) | 0.19 V |
| Q1 + Q3/Q4 (0.19 Ω) | 0.30 V |
| per-pack fuse (≈0.05 Ω) | 0.08 V |
| `VCC` trunk, 0.5 mm carrying a tapered load | 0.10–0.25 V |
| **Total** | **≈0.67–0.82 V** |

A 3.4 V cell therefore leaves **2.6–2.7 V** at the far end of the mask. The WS2812B needs roughly
3.3 V minimum, and the ESP32 browns out around 2.5 V. Two consequences:

1. **The rail guard's floor must come up.** `CAPABILITIES.md` proposed shutting down at 3.4–3.5 V;
   with the real copper the usable floor at high brightness is nearer **3.7–3.8 V**.
2. **The far pixels will be visibly dimmer and redder** than the near ones before anything protects
   anything, because the drop is inside the LED rail itself.

This is the single change worth making while the board is still cheap: **widen `VCC` to 1.5–2 mm for
the trunk, or pour it as a zone on the back layer**. At 1.5 mm the trunk's contribution falls from
0.10–0.25 V to 0.03–0.08 V, and `+BATT` at 1.2 mm falls from 0.19 V to 0.13 V.

### `VCC` is not one piece of copper

The `VCC` track graph splits into **15 separate islands**, joined only at connector pads. The mask's
port strips are therefore fed *through the DF13 connectors* — each contact carries its strip's current
(≈100–150 mA at 50/255, within a 1 A contact rating) and adds its contact resistance in series. That
is fine, but it means:

- the port harness is part of the power path, not just signal;
- re-flowing or re-crimping a port connector changes the brightness of that strip;
- any future revision should tie the strip grounds and `VCC` at the board, not rely on the harness.

---

## 5. Signal integrity — all good

| Net | Length | Vias | Min width | Verdict |
|---|---|---|---|---|
| `SD_CLK` | **24.7 mm** | **0** | 0.3 | excellent — short, no layer change |
| `SD_CMD` | 39.9 mm | 2 | 0.3 | fine |
| `SD_D0` | 40.1 mm | 0 | 0.3 | fine |
| `I2S_SPK_BCLK` | 168.1 mm | 1 | 0.3 | ✅ matched with the other two |
| `I2S_LRC` | 163.8 mm | 1 | 0.2 | ✅ within 2 % |
| `I2S_SPK_D` | 166.7 mm | 1 | 0.2 | ✅ |
| `I2S_MIC_BCLK` | 28.1 mm | 0 | 0.2 | ✅ short, the mic module is beside the MCU |
| `I2S_MIC_WS` | 23.9 mm | 0 | 0.2 | ✅ |
| `I2S_MIC_D` | 35.1 mm | 1 | 0.2 | ✅ |
| `Strip_out` | 26.8 mm | 2 | 0.2 | ✅ with the 330 Ω at the driver |
| `Mask_out` | 20.9 mm | 0 | 0.2 | ✅ |
| `SDA` / `SCL` | 17.6 / 22.0 mm | 2 / 0 | 0.2 | ✅ 2.2 k pull-ups |

The long I²S speaker trio is expected — the amplifiers sit at the mask's sides and the MCU in the
middle — and 168 mm at 2.8 MHz BCLK is electrically nothing. The matching is what matters and it is
within 5 mm.

`SD_CLK` deserves the callout: 24.7 mm, no via, 0.3 mm, next to a solid ground pour. At 20 MHz that is
about as good as a 1-bit SD interface gets on two layers.

---

## 6. Decoupling

| Capacitor | Function | Distance to its load | Verdict |
|---|---|---|---|
| C15…C24 (10 × 100 nF) | per-pixel decoupling | **5.4–5.6 mm** to the nearest pixel | acceptable for a 5 mm pitch strip; ideal is < 3 mm |
| C25 (220 µF) | LED rail bulk | 1.9 mm from the nearest `VCC` node | ✅ |
| C28, C29 (100 nF) | ADC pin filters | 2.4 mm from the divider junction | ✅ |
| C5 (100 nF on `3V3MCU`) | MCU decoupling | 4.0 mm from L1, so 4–5 mm from the module's 3V3 pin | acceptable; < 2 mm would be better |
| C4 / C12 / C14 (10 µF) | 3.3 V bulk | 2.4 mm from their resistors | ✅ |

The ADC pair matters most: both caps sit at the divider junction, which is where the ESP32's sample
switch wants them.

---

## 7. Antenna keep-out

`U2` sits at **(204.0, 121.0)**, rotation 0, with its pads on the two long edges at **X = 195.28** and
**X = 212.78**. So the module's long axis is Y, and the antenna is at one of its Y ends.

| Band (12 mm beyond each end) | Metal found |
|---|---|
| **−Y (top)** | **none** ✅ |
| +Y (bottom) | 3 GND vias, `+3.3V` and `EN` track ends |
| −X (left) | dense: `+3.3V`, `EN`, `SD_*`, `ADC1_*`, `PWR_SRC`, `Button2_GPIO`, `I2S_MIC_*` |
| +X (right) | dense: `SDA`, `SCL`, `PROG`, `latch_enable`, `Strip_out`, `I2S_LRC`, `Mask_out` |

With the standard WROOM-32 footprint orientation the antenna faces −Y, and that band is clean — the
keep-out is satisfied. **This is the one item worth a 3D-view confirmation**, because the pad span is
symmetric and cannot prove which end the antenna is on: if the footprint were mirrored to face +Y,
there would be ground vias 3 mm from the antenna and the radio would suffer.

---

## 8. Two design details that will cause a wrong board, not a broken one

### `BT3` bridges the two strap pins

`BT3.1` is on `SD_D0` (**IO2**) and `BT3.2` is on `PROG` (**IO0**). Pressing it shorts IO0 to IO2 —
both strapping pins, neither to ground. A boot button must pull **IO0 to GND**; as wired it cannot:
with `R5` 10 k pulling PROG to 3.3 V and `R23` 220 k pulling `SD_D0` to 3.3 V, pressing the button just
ties two high nodes together, leaves IO0 high, and disturbs the SD data line.

`BT1` (PROG → GND) *is* the boot button, so the board is not un-flashable — but `BT3` as wired has no
useful function. Either move `BT3.1` to GND (making it a second boot button, which is what the
reference design wanted) or delete it.

### `BT5` and the standby switch

`BT5` sits between `+BATT` and a 2.2 k / 100 k divider (`R38`/`R40`) — the standby switch that drops
the latch path. Behaviourally fine; noted so that the firmware's "off" state is understood to still
leave `+BATT` on `TOUCH1` and the 10 k/100 k divider across the cell.

---

## 9. What cannot be checked from the files

Ordered by how much a mistake would cost:

1. **Antenna orientation** (§7) — one glance in the 3D viewer.
2. **Mechanical fit.** The board is mask-shaped with DF13 ports at the edges; whether the connectors
   line up with the harness exits, and whether the mounting holes land on the shell's bosses, is not in
   the files.
3. **The `VUSB` 0.2 mm run.** 50 mm of the USB rail is 0.2 mm wide. If that is the CH340/TP4056 tap
   (tens of mA) it is fine; if it is in the system path (up to 2 A) it is a 0.2 V drop. Trace it once.
4. **The DF13 harness pinouts** against the port boards — the board assumes VCC/DIN/DOUT/GND on 1-4.
5. **Ignored DRC checks** (§2) — the six attribute mismatches affect the assembly files.
6. **The `L`/`R` silk.** `J3` is `U6` = the **right** channel (R26 220 k) and sits on the wearer's
   left. Either swap R25/R26 or label by channel; either way the two resistor values decide it.
7. **No fiducials and no test points** among the 150 footprints. For a 230 × 176 mm board with a
   TQFN-16, an SOT-583 and 0.4 mm pitch parts, three fiducials on the top side are cheap insurance for
   assembly.
8. **Panelisation.** A mask-shaped outline needs either a routed panel with tabs or a custom stencil
   frame; the fab will ask.
9. **`C25` and `J2` carry both THT and SMD pads** — normal for a USB-C shield and plausible for a
   bulk capacitor, but worth confirming the intent so the BOM matches.

---

## 10. Chances — ordered by value per unit of disruption

1. **Widen or pour `VCC`** (§4). The largest single gain in brightness headroom, and the only one that
   changes the guard's floor. No component moves; just re-route the trunk at 1.5–2 mm or drop a `VCC`
   zone along the mask's back.
2. **Widen `+BATT` to 1.2 mm.** 0.19 V → 0.13 V at cap, a few minutes of re-routing.
3. **Fix the library paths** so DRC stops reporting 27 phantom violations and the project opens
   cleanly anywhere.
4. **Bulk the far end instead of widening everywhere**: a 100 µF at the last port connector costs one
   part and removes the far-end dip if re-routing is not attractive.
5. **Fix the six footprint attributes** before exporting the position file.
6. **Add three fiducials** on the top side.
7. **Clean the `Datasheet` parity noise** in one *Update PCB from Schematic* pass.
8. **Move the two silk violations** (the edge clip at 196.6, 163.7 and the mask clip at 205.4, 113.2).
9. **Put the `L`/`R` and the `+`/`-` polarity marks** where §9.6 says they belong — the anti-phase
   failure from the capabilities report is a harness mistake that silkscreen prevents for free.
10. **Stitch the ground** across the LED data lines if any flicker shows up — the pour already does most
    of this; 10–15 extra vias between the two zones would finish it.

---

## 11. Pre-fab checklist

- [ ] Antenna end confirmed clear in 3D (no pour, no vias, no parts within the keep-out)
- [ ] `VCC` trunk widened or poured, or the guard floor raised to 3.7–3.8 V in the firmware contract
- [ ] `VUSB` 0.2 mm run identified and accepted (or widened)
- [ ] Library paths (`Aleoexpress`, `PCM_Espressif`) added so DRC is clean on any machine
- [ ] Six footprint attributes corrected; position file regenerated
- [ ] `BT3` wiring decided (to GND, or removed)
- [ ] `L`/`R` and `+`/`-` decided and placed; R25/R26 swapped if the label wins
- [ ] Fiducials added on the top side
- [ ] Panel/route strategy agreed with the fab for the mask-shaped outline
- [ ] Silk clipped by the edge and by the mask opening moved or accepted
- [ ] `Datasheet` parity noise cleared (optional, cosmetic)
- [ ] Assembly notes: JP1/JP2 gain positions, JP3 mic channel, U4/U5 and Q3/Q4/U10 DNP matrix

---

## 12. Fiducials — recommendation (added 2026-11-18)

**Why they matter here:** all 149 active footprints are on the **top side** (only the stray `R1` is on
the back), so this is single-sided assembly — one set of top-side fiducials is all that is needed. The
machine otherwise aligns on pad centroids, which is a ±0.05–0.1 mm proposition on a 230 × 176 mm board;
with 0.5 mm pitch parts (`U6`/`U7` TQFN-16, `U10` SOT-583) that is the difference between a comfortable
place and a rework risk. A fiducial costs copper and a mask opening — nothing.

### Specification

| Item | Value | Why |
|---|---|---|
| Footprint | `Fiducial_1mm_Mask2mm` (KiCad `Fiducial` library) | 1 mm dot in a 2 mm opening is the universal standard and JLCPCB's reference shape |
| Copper | 1 mm diameter, **no net** | a netted fiducial gets a ratline and confuses BOM/DRC |
| Mask opening | 2 mm diameter (0.5 mm bare ring) | the camera needs contrast against the board |
| Silkscreen | **none** over it or its ring | silk in the window destroys the contrast |
| Clear ring | ≥ 2 mm of bare laminate around the opening | no copper, no other mask aperture, no silk |
| Distance to parts | ≥ 3 mm | the placement camera's ring light; tall parts cast shadows |
| Distance to edge | ≥ 4–5 mm | the mask outline and any route/tab |
| Count / layout | **3**, non-collinear, spread wide | rotation must be unambiguous |

### The trap on this board: the pour

Both layers are one continuous `GND` zone, so a fiducial dropped on the board will have copper filling
right up to its pad clearance — and that copper shows *through* the 2 mm mask opening as a shiny ring,
which is exactly what the camera is trying to avoid. **Each fiducial needs a zone cutout of ≥ 4 mm
diameter** (a keepout area, or a zone with a hole). This is the most common way a fiducial silently
stops working.

### Placement — corrected 2026-11-18

> **Correction.** The first version of this table was wrong: it measured clearance to the *bounding
> box*, not to the mask's outline. The shape curves inward at the corners, so two of the three points
> came out **0.0 and 0.1 mm from the actual board edge** — effectively on the cut line. The
> coordinates below were re-derived with a real point-in-polygon test against the outline and its five
> holes (two 20 mm eye cutouts, a mouth slot and two 1 mm drills), and with clearance measured to the
> outline polyline.

Three points, ≥ 3 mm from every part, ≥ 3 mm from every track and via, ≥ 4 mm from the outline and
from every hole:

| | Position (mm) | To edge | To nearest hole | To nearest part | To nearest track |
|---|---|---|---|---|---|
| **F1** | **(114.8, 94.1)** | 24.6 mm | 33.8 mm | 24.4 mm | 15.6 mm |
| **F2** | **(293.8, 98.1)** | 25.3 mm | 32.2 mm | 25.4 mm | 18.2 mm |
| **F3** | **(244.4, 195.6)** | 14.8 mm | 36.5 mm | 8.2 mm | 9.1 mm |

Pairwise 178 / 165 / 109 mm: a wide, scalene triangle that brackets the whole component field. The
first two sit in the mask's upper lobes, which are the emptiest areas on the board by a factor of two.

**What was placed on 2026-11-18 did work,** but the triangle was central and only ≈ 115 mm across on a
230 mm board (all three inside the y = 113…196 band). Clearances were healthy — the tightest was 4.4 mm
to mounting hole `H2` — so it would have aligned fine; the wide triangle is simply better against
board warp.

| As placed | Position | Verdict |
|---|---|---|
| FID1 | (244.4, 195.6) | keep — 14.8 mm to edge, 8.2 mm to the nearest part |
| FID2 | (147.9, 149.1) | move to **(114.8, 94.1)** for a wider triangle |
| FID3 | (255.8, 113.2) | move to **(293.8, 98.1)** |

### The trap: the pour

### Two more details

- Mark all three **"Exclude from BOM" and "Exclude from position files"** in the footprint properties,
  so the assembly files stay clean.
- No bottom-side fiducials are needed while the back is bare. If the back ever gets parts, add three
  more — a single-sided set cannot align a second pass.

### Optional, only if the assembler asks

Two *local* fiducials flanking `U6`/`U7` (≈ 10 mm either side, diagonally) would let a machine do local
board-level alignment for the 0.5 mm TQFN. JLCPCB does not need them at this pitch; a finer-pitch
board would.

---

## 13. Removal notes: `BT3` and `D8` (2026-11-18)

**`BT3`** — removing it leaves `BT1` (`PROG` → `GND`) as the boot button, plus the `Q6`/`Q7`
auto-reset pair on DTR/RTS. Flashing is unaffected. Good removal: as wired, `BT3` bridged `PROG` to
`SD_D0` and could not pull `IO0` low.

**`D8`** (SS14, anode on `VUSB`, cathode on `PORT2.1`) — it **supplied** 5 V *to* an external USB-TTL
adapter on `PORT2`, it did not receive power from it. Two consequences:

- `PORT2.1` now has no connection; an FTDI adapter plugged in must be self-powered.
- Correct a statement in `notes-2026-11-17-review.md`: PORT2 "can power the board" was backwards — the
  diode pointed outward. The board is powered by `USB-C` (J2) and `J1` only.
- The upside is that `PORT2` can no longer back-feed the rail at all, which removes a small reverse
  path from the harness into `VUSB`.

**State of the files at the time of writing:** the schematic on disk predates this edit
(`Marajoara_V3.kicad_sch` 15:17, `Marajoara_V3.kicad_pcb` 16:01), so the netlist still lists `D8` and
`BT3`. Re-export and re-run parity after the schematic is saved, or the released files will disagree.

(The 23:38 save still contains both symbols even though the board no longer has them — see §14.)

---

## 14. Production close-out (2026-11-18, 23:41 save)

Measured state of the board as it went to `production/`:

| | |
|---|---|
| Footprints | **153** (150 parts + 3 fiducials) |
| Routing | **754 tracks, 185 vias**, 2 ground pours |
| Connectivity | **0 unconnected items** |
| DRC | 31 violations, all cosmetic/environmental: 27 × missing library (`Aleoexpress`, `PCM_Espressif`), 2 × silk clipped by edge, 2 × silk clipped by a mask opening |
| Parity | 98 items, **all** the `Datasheet` field (`~` vs empty) — no pad/net mismatches |
| `D8`, `BT3` | gone from the board ✅ — but still symbols in the schematic, so a schematic→PCB sync would bring them back |

**Update 2026-11-19 — `VCC` was widened.** The strips went from 0.5 mm to **0.65 mm (320 mm) and
0.8 mm (496 mm)**, leaving only 71 mm at 0.5 mm and 58 mm at 0.2–0.4. Summed copper resistance:
**0.94 → 0.69 Ω (−27 %)**. `+BATT` is unchanged at 0.12 Ω, `VUSB` 0.20 Ω, `+3.3V` 0.25 Ω.

The trunk's share of the sag budget falls by the same 27 %: worst case **0.82 → 0.75 V** at 1.6 A
(0.19 `+BATT` + 0.30 PMOS + 0.08 fuse + 0.07–0.18 `VCC`). A 3.4 V cell still leaves ≈2.65 V at the far
end, under the WS2812B's ~3.3 V floor, so the **guard floor stays 3.7–3.8 V**; the widening buys margin
at mid-brightness rather than removing the constraint. Fully removing it would need the whole cell-to-pixel
path under ≈0.1 V, which is a four-layer or pour-everything proposition.

**Gerbers verified** (`production/`, regenerated 2026-11-19 00:17:18): `F_Cu` apertures include
**0.65 and 0.8 mm**, so the widened tracks are in the copper; the PTH drill has **0.3 mm × 185** — one
per via on the board — and the NPTH has the four 3.2 mm mounting holes; the profile is a closed
`Edge_Cuts` contour. The package also carries the `D9`/`D10` fix. Notes: the plot came from **KiCad
9.0.9** while the project is edited in 10.0, the project has **no revision string** (`rev?`), and the
zip includes adhesive/courtyard/fab/margin/user/drill-map files the fab will ignore.

**Microphone.** `U8` now sits on **B.Cu**, mirrored, rotation 90, at (178.8, 115.6) — the only parts on
the back are `U8` and the stray `R1`. Its nets are short and quiet: `I2S_MIC_D` 25.6 mm with 1 via,
`BCLK` 22.3 mm, `WS` 25.3 mm, none of them crossing the LED returns. As good as this interface gets on
two layers.

**Fiducials.** Three are placed. The pour cut-outs are still required (§12) and the footprints must stay
excluded from the BOM and position files — `production/positions.csv` confirms they are.

The remaining layout questions, with recommendations, are §8 Q3, Q7 and §9 of `Production review.md`.

---

## 15. Current development state (roundtrip, 2026-11-19 00:30)

Where this file, `notes-2026-11-17-review.md` and `Production review.md` agree with the 23:41 board and
the 00:17 gerbers.

| | |
|---|---|
| Stack / size | 2 layers, 230.8 × 176.5 mm, mask-shaped with 5 cut-outs (2 × 20 mm eyes, mouth slot, 2 × 1 mm drills) |
| Parts | **153 footprints** — 149 active on `F.Cu`, `U8` and `R1` on `B.Cu`, plus 3 fiducials |
| Routing | **755 tracks, 185 vias** (0.6/0.3 mm, 0.15 mm ring), 2 ground pours, **0 unconnected items** |
| DRC | 31 violations: 27 missing-library, 2 silk-edge, 2 silk-over-mask. Parity: 98, all the `Datasheet` field |
| Module | **N8R2** (PCB antenna) — the −Y antenna band is clear of copper ✅; the `U2` footprint name still says `ESP32-WROOM-32UE` |
| Copper | `VCC` **0.69 Ω** (0.65/0.8 mm, was 0.94), `+BATT` 0.12 Ω, `VUSB` 0.20 Ω, `+3.3V` 0.25 Ω |
| Microphone | `U8` on `B.Cu`, mirrored, rot 90, at (178.8, 115.6); nets 22–26 mm, no LED-return crossings |
| Fiducials | 3 placed, excluded from the CPL ✅ — **pour cut-outs still required** (a 2 mm window over a solid plane shows a shiny ring) |
| Gerbers | regenerated 00:17:18, copper apertures include 0.65/0.8 mm, drill 0.3 mm × 185 = one per via |

Open on this side, in order: the fiducial pour cut-outs, the six footprint pad-type attributes, the two
silk clips, the missing library paths, and the assembly-level items in `Production review.md` §11 (CPL
Y axis, `U8` back-side THT, populate-one matrix). Nothing on this list changes the routing.
