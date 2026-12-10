# Production review — Marajoara V3

> **Status:** current · verified 2026-11-20 · owner hardware

Written 2026-11-18, at the point where the schematic is closed, the board is routed and DRC-clean, and
the fabrication outputs have been generated. This is the third and last of the design reports:

| Report | Covers |
|---|---|
| `notes-2026-11-17-review.md` | the schematic, decision by decision |
| `notes-2026-11-18-layout.md` | the routed board, copper and placement |
| **this file** | scope, requirements, pin budget, the microphone, and what must be true before shipping |

Sources: `Marajoara_V3.kicad_sch`, `Marajoara_V3.kicad_pcb`, `production/`,
`Firmware/echoes_of_termina/src/shared/pinout.h`, and the project `README.md` at the repo root.
Everything below is measured from those files; counts and the pin table were re-checked on
2026-11-20.

---

## 1. Scope

From the project README and the original brief, the board must provide, for a battery-powered
audio-visual mask:

1. a **microSD card**
2. a **stereo speaker output**
3. a **microphone input**
4. **two digital LED outputs**
5. **one analog read of the rail voltage**

with the ESP32 module's **PSRAM pins kept free** (IO16/IO17), plus IO5 and IO12 reserved for the
flash-voltage strap. The product is single-sided assembly, 5 V USB-C or J1 input, 2 × 18650, and the
firmware is the existing `echoes_of_termina` A2DP + SD player with a `.echoes` show decoder.

### Requirement → implementation

| # | Requirement | Implementation | Status |
|---|---|---|---|
| 1 | microSD | 1-bit SDMMC on **IO14 / IO15 / IO2** | yes |
| 2 | stereo out | 2 × MAX98357A, I²S0 on **IO13 / IO18 / IO27**, J3/J4 | yes |
| 3 | microphone | INMP441 on I²S1 **IO25 / IO26 / IO34**, on the bottom face | wired, **untested**, no firmware |
| 4 | two LED outputs | **IO23** mask chain (28 px), **IO19** external strip | yes |
| 5 | rail analog read | **IO36** (`ADC1_0`, 0.1852 × V), plus **IO39** for the cell | +1 bonus channel |
| — | PSRAM pins free | IO5, IO12, IO16, IO17 all unconnected | yes |
| — | single-sided assembly | 153 of 155 footprints on `F.Cu` (exceptions: `R1` and the INMP441 module `U8`) | yes |

Every requirement is met, and the board gives one more ADC channel than asked for. The two things the
scope does *not* deliver are the charge-state taps (§3.4) and a working microphone path (§4).

---

## 2. Pin budget — closed, with no spare

Twenty-two GPIOs are used, four are reserved, and **nothing is free**:

| GPIO | Net | GPIO | Net |
|---|---|---|---|
| 0 | `PROG` (boot) | 25 | `I2S_MIC_BCLK` |
| 1 / 3 | `TX0` / `RX0` | 26 | `I2S_MIC_WS` |
| 2 | `SD_D0` | 27 | `I2S_SPK_BCLK` |
| 4 | `latch_enable` | 32 | `Button2_GPIO` |
| 13 | `I2S_SPK_D` | 33 | `Button_GPIO` |
| 14 | `SD_CLK` | 34 | `I2S_MIC_D` |
| 15 | `SD_CMD` | 35 | `PWR_SRC` |
| 18 | `I2S_LRC` | 36 | `ADC1_0` (rail) |
| 19 | `Strip_out` | 39 | `ADC1_1` (cell) |
| 21 / 22 | `SDA` / `SCL` | 5, 12, 16, 17 | reserved, unconnected |

The README used to say "GPIO39 is then the only free pin". That stopped being true when IO39 took the
cell channel (the README was corrected on 2026-11-20). **The budget is closed** — any future feature
needs a pin given up, an I²C expander
on PORT1, or a different module.

---

## 3. Pinout discrepancies

### 3.1 The three moves made for layout convenience

| Signal | Planned | **As built** | Why it moved | Safe? |
|---|---|---|---|---|
| Power latch | IO32 | **IO4** | IO32 was wanted for a touch input; it sits closer to the latch network | IO4 is RTC-capable, so `rtc_gpio_hold_en` still survives deep sleep |
| External button | IO19 | **IO33** | IO19 became the strip's data line, and the strip port is on that side of the mask | IO33 is RTC + touch capable |
| Second LED out | IO33 | **IO19** | the mirror of the above; the strip's data leaves at the outside edge | yes |
| Charger `CHRG#`/`STDBY#` | IO4 / IO35 | **not connected** | the pin budget closed | **dropped** — see §3.4 |

### 3.2 Sources of truth: the board against the firmware

<!-- cols: 22,20,20,20,18 -->
| Signal | README (V3) | Board | `pinout.h` | Verdict |
|---|---|---|---|---|
| LED data, external strip | 23 | **19** | 23 (as `LED_output`) | README and board disagree; firmware drives the *mask* |
| LED data, mask chain | 33 *(planned)* | **23** | — | never declared in firmware |
| External button | 19 | **33** | **19** | **firmware is wrong** |
| Second button | — | **32** | — | firmware uses 32 for the latch |
| Power latch | 32 | **4** | **32** | **firmware is wrong** |
| `CHRG#` / `STDBY#` | 4 / 35 *(planned)* | **absent** | — | feature dropped, README still claims it |
| `PWR_SRC` | — | 35 | — | never declared |
| ADC | 36 | 36 + **39** | 36 | firmware knows one of two |
| I²S mic `BCLK` / `WS` | 26 / 25 | **25 / 26** | 26 / 25 | **firmware is wrong** — latent, the mic is not coded |
| I²S speaker / SD / PROG / I²C | — | — | — | identical |

> **Update 2026-11-20 — docs synced, firmware still stale.** The README pinout table and the
> *Status and known limitations* bullet now describe the board as built, so the *README (V3)* column
> above is the pre-sync value. The mic row was added in that pass: the files route `I2S_MIC_BCLK` to
> module pin 10 (IO25) and `I2S_MIC_WS` to pin 11 (IO26), the opposite of what `pinout.h` and this
> report's §2 originally printed. §2 is corrected; the pair is worth confirming against the module
> datasheet before the first mic test. `pinout.h` is now the only stale source — its fix is in §11.

**The firmware pin map does not match the board — but this is not a fabrication blocker.** There is no
physical Marajoara V3 yet, and although `platformio.ini` carries a `marajoara-v3` environment, nothing
has been flashed with it; the mismatch becomes a defect the moment someone does. The three lines are:

```c
#define LED_output 23   // comment says "Strip_out"; IO23 is actually Mask_out
#define button     19   // IO19 is actually Strip_out
#define latch      32   // IO32 is actually Button2_GPIO
```

and the board wants `button 33`, `latch 4`, plus declarations for `button2 32`, `strip 19`,
`mask 23`, `pwr_src 35` and `adc_cell 39`. As it stands the firmware would drive the wrong LED chain,
read a WS2812B data line as the button, and — worst of the three — drive IO32 (a touch module's
output) instead of holding the latch on IO4, so **the board would power off as soon as the touch
released**.

### 3.3 The README

The V3 pinout table and §"Status and known limitations" described the *plan*, not the board. Four rows
were wrong (§3.2) and two claims were not supported; both were corrected on 2026-11-20:

- "pairs the cell-voltage ADC with `CHRG#`/`STDBY#` taps on the charger, so the firmware can tell
  charging from full from discharging" — **there are no such taps** (§3.4).
- "GPIO39 is then the only free pin" — IO39 is used.

Also: the README calls the module **ESP32-WROOM-32UE** and the footprint is named after it, while the
schematic's value is **N8R2** — the decided part (Q1). The land pattern and the antenna keep-out already
suit the PCB-antenna N8R2, so what is left is naming: align the README and the footprint (§11 P3).

### 3.4 Charge state has no hardware tap

`U1` pin 7 (`CHRG#`) drives `D3` (red) and pin 6 (`STDBY#`) drives `D2` (blue) — visible indicators,
nothing else. The MCU cannot read charger state. The firmware must infer it from the two ADC channels
(rail voltage above battery plus a rising cell = charging), which is exactly what the 0.1852 dividers
support, but it is an inference, not a status line. If a hard status is wanted, it needs a pin that
does not exist — or an I²C expander.

---

## 4. The microphone

**Verdict: correctly driven, correctly powered, correctly mounted — and completely unproven.**

### Circuit

| Net | Pin | What it is | Check |
|---|---|---|---|
| `+3.3V` | U8.5 | supply | the mic's abs max is 3.6 V; running it from `VCC` (4.2 V) would destroy it, and it is not |
| `GND` | U8.4 | ground | yes |
| `I2S_MIC_BCLK` | U8.1 | SCK | IO26, 22.3 mm, no vias |
| `I2S_MIC_WS` | U8.2 | WS / LRCLK | IO25, 25.3 mm, no vias |
| `I2S_MIC_D` | U8.6 | data out → MCU | IO34, **input-only pin**, 25.6 mm, 1 via |
| `Net-(JP3-B)` | U8.3 | L/R select | 10 k `R37` to 3.3 V, `JP3` to GND |

**Channel select:** `JP3` open ⇒ L/R = 3.3 V ⇒ the mic drives the **right** slot. Bridging `JP3` puts
it in the left slot. This is a hard-wired choice, so the firmware must be configured for the matching
slot — reading the wrong one yields digital silence that looks like a dead microphone.

**Format:** the INMP441 is standard I²S (Philips), 24 bits left-justified inside a 32-bit slot, one
BCLK delay after WS. The ESP32 side needs 32-bit slots, stereo, `I2S_COMM_FORMAT_STAND_I2S`, and the
sample shifted out of the top bits. BCLK must be ≤ 3.072 MHz, i.e. WS ≤ 48 kHz — 16 kHz is the
natural choice here.

**Two I²S peripherals, no conflict:** the speakers are on I²S0 (13/18/27) and the mic on I²S1
(25/26/34). Both can run at once, which matters if the firmware ever wants simultaneous play and
capture.

### Mounting

`U8` is now on **B.Cu**, mirrored, rotated 90°, at (178.8, 115.6) — the inside face of the mask. That
is the right direction: the module's acoustic port is on its bottom face, so with the module on the
board's back, the port faces **away from the board and toward the wearer**. Two consequences to close
before the shell is printed:

1. **The shell must not press against the port.** There is no cut-out in the board under `U8` (the
   only holes are the two 20 mm eyes, the mouth slot and two 1 mm drills), so the port needs a clear
   cavity of a few millimetres in front of it.
2. **The mic will hear the speakers.** It is 3–10 cm from two 3 W drivers, on the same board, with no
   acoustic isolation and no AEC reference path. The firmware will need ducking or echo cancellation,
   or the shell will need a gasket between the mic and the drivers. This is the most likely
   bring-up surprise in the whole design.

### What is missing

- **No firmware capture path.** The README is explicit: "wired and pinned out, not tested and not
  coded". Nothing has measured its noise floor, its gain, or whether the right slot is really the
  right slot.
- **No local decoupling on the main board.** `U8`'s supply is the general `+3.3V` rail. The module
  probably carries its own 100 nF + 1 µF (verify on the physical part); if it does not, add them at the
  connector — a MEMS mic's PSRR is good but not infinite, and the 3.3 V rail feeds the ESP32's
  switching activity.

---

## 5. Schematic state

Closed and consistent (152 symbols, 132 nets). Changes since the schematic review: `Q1/Q3/Q4/Q5` are
now **AO3401** (`C15127`), matching the PMOS study exactly; the LED colours are corrected (`D4/D5/D6`
= `C2297`, `D3` = `C84256`); the 220 kΩ parts are `C17556`. The I²S, SD, latch, and divider networks
are unchanged and verified.

### Still open

| # | Item | Why it matters |
|---|---|---|
| S1 | **`D8` and `BT3` are still symbols, with footprints assigned** | they are *not on the board*, so the schematic and the PCB disagree. Worse: a normal *Update PCB from Schematic* would **re-add both**. Delete the symbols (or clear their footprint fields) before the files are archived |
| S2 | Five BOM rows have no LCSC code: **`U10` LM66200, `U8` INMP441, `S1…S10` WS2812B, `Q6/Q7` BC847, `TF1` microSD** | the assembler cannot source them. `TF1` also still carries a Chinese description instead of a part number in one field |
| S3 | `R1` (0 Ω) has both pads unconnected | inert; either it is a placeholder for a future cut or it is a stray part |
| S4 | `R25`/`R26` decide the channel, and they disagree with the `L` silk | swap the values or relabel (§8, Q2) |
| S5 | The `PWR_SRC` divider `R52/R53` must be DNP when `U10` is fitted | one net, two meanings (§8, Q4) |
| S6 | ~~`D9` and `D10` use the wrong symbol~~ | **Fixed 2026-11-18**, verified — see §5.1 |

### 5.1 `D9`/`D10` — the zener clamps (found, fixed, verified)

Found on review of `C46594680` (BZX84C3V3): the part and the footprint were right, but **the symbol
came from a different package family**, so the two terminals landed on the wrong pads.

| | Before | After the fix |
|---|---|---|
| Symbol | `Diode:BZV55B3V0` — BZV55 is a 2-lead SOD-80 part: **1 = K, 2 = A** | `ALeoExpress:BZV55B3V0`, renumbered to **1 = A, 3 = K** (the correct SOT-23 mapping) |
| Pad 1 | signal | **GND** |
| Pad 2 | GND | **no net** (NC) |
| Pad 3 | *no net* | **signal** |

**Why the original was broken:** the BZX84C's cathode is pad 3, and pad 3 was floating — no current
path across the junction, so neither clamp did anything. `RX0` saw the CH340's 5 V through `R36` 2.2 k
and `Button_GPIO` saw the +BATT touch module's ≤4.2 V through `R13` 330, both into the ESP32's ESD
diodes alone.

**Verified on the board:** `D9` pad 3 → `RX0`, pad 1 → `GND`, pad 2 unconnected; `D10` pad 3 →
`Button_GPIO`, pad 1 → `GND`. The footprints were rotated rather than re-placed, so the re-route cost
one extra segment (`RX0` 37.5 mm, `Button_GPIO` 85.7 mm).

**One hygiene note:** the symbol still *carries the BZV55 name* while behaving like a BZX84. Rename it
(`BZX84C3V3_SOT23` or similar) so the next person does not repeat the mistake — and un-ignore
`footprint_filters_mismatch`, which is precisely the check that would have caught it (it is one of the
seven ignored checks, layout notes §2).

**Clamp voltage:** 3.3 V is tight against a 3.3 V rail but adequate — V_IH is 2.48 V, and the series
resistors hold the clamp current at 0.77 mA (`RX0`) and 2.7 mA (touch), far inside a BZX84's rating. A
3.6 V part would leave more margin on a respin.

---

## 6. Layout state

Routed and clean: 155 footprints, **758 tracks, 185 vias**, 2 ground pours, **0 unconnected items**,
and DRC reports only 31 cosmetic/environmental violations (27 missing-library warnings, 2 silk clipped
by the board edge, 2 silk clipped by a mask opening) plus 98 parity items that are all the same
`Datasheet` field (PCB `~` vs schematic empty). Re-checked after the `D9`/`D10` fix: the counts are
unchanged, so the cathode re-route cost nothing. Counts re-read from the files 2026-11-20 (the
footprint and track totals moved slightly with the last two symbol adds).

The two signals the layout review flagged: **`VCC` has now been widened** (2026-11-19 00:16) and
`+BATT` has not changed.

<!-- cols: 15,12,34,19,20 -->
| Net | Length | Widths | Summed R | Was |
|---|---|---|---|---|
| **`VCC`** | 945 mm | 496 mm @ **0.8**, 320 mm @ **0.65**, 71 mm @ 0.5, 58 mm @ 0.2–0.4 | **0.69 Ω** | 0.94 Ω → **−27 %** |
| `+BATT` | 200 mm | 198 mm @ 0.8 | 0.12 Ω | unchanged |
| `VUSB` | 114 mm | 50 mm @ 0.2 | 0.20 Ω | unchanged |
| `+3.3V` | 175 mm | 81 mm @ 0.3, 71 mm @ 0.5 | 0.25 Ω | unchanged |

The trunk's share of the sag budget therefore falls by the same 27 %: at 1.6 A the worst case goes
from **0.82 V to 0.75 V** (0.19 `+BATT` + 0.30 PMOS + 0.08 fuse + 0.07–0.18 `VCC`). At a 3.4 V cell that
still leaves ≈2.65 V at the far end of the mask, below the WS2812B's ~3.3 V floor — **so the guard-floor
recommendation stands at 3.7–3.8 V**, with slightly more margin at mid-brightness. Removing the
constraint entirely would need the whole path under ≈0.1 V, which is a four-layer or pour-everything
proposition.

New since the layout review: `U8` moved to the back (§4), and three fiducials are placed. Those need
their **pour cut-outs** (a 2 mm mask window over a continuous ground plane shows a shiny ring and the
camera sees no dot), and they should be marked *exclude from BOM and position files* — the current
`positions.csv` correctly omits them.

---

## 7. Production files

`production/` was regenerated at **2026-11-19 00:17:18**, 19 s after the 00:16:59 board save, and
contains `bom.csv`, `designators.csv`, `positions.csv`, `netlist.ipc` and the gerber zip. They are
current with the board that carries both the zener fix and the widened `VCC`.

| Check | Result |
|---|---|
| BOM lines | 40 |
| 220 kΩ parts | `C17556` — the 100 kΩ mis-coding is gone |
| Green LEDs | `C2297`; red `C84256` |
| MOSFETs | `AO3401` `C15127` |
| `D8`, `BT3` in the BOM | absent (they are off the board) |
| Fiducials in `positions.csv` | absent — correctly excluded |
| `U8` placement | `bottom`, rotation 90 |
| Parts with **no LCSC code** | **5 rows** (open): `U10`, `U8`, `S1…S10`, `Q6/Q7`, `TF1` |
| **Generated** | **2026-11-19 00:17:18** — after the `D9`/`D10` fix (00:06) and the `VCC` widening (00:16:59), so the package carries both |
| Layer set | F/B copper, mask, silk, paste, `Edge_Cuts`, PTH and NPTH drills — **all present** |
| Widening in the copper? | **yes** — `F_Cu` apertures include **0.65 mm and 0.8 mm**; `B_Cu` too |
| Drill audit | **0.3 mm × 185** = every via on the board (185); NPTH **3.2 mm × 4** = the mounting holes; 0.8/0.9/1.0/1.19/1.2 mm for the THT pads, 266 plated holes total |
| Board outline | `Edge_Cuts.gm1`, 6752 draws + 18 arcs, closed profile |
| Extra files | adhesive, courtyard, fab, margin, `User_Comments`, `User_Drawings`, `Eco1`, `Eco2` and the two drill maps — harmless, but the fab ignores them and they make the drop noisy |
| Revision string | `TF.ProjectId … rev?` — **no revision is set in the project** |
| Plotter version | **KiCad 9.0.9** produced the gerbers while the project is edited in **10.0** — fine for Gerber, worth knowing |

---

## 8. Open questions — each needs a decision before the order

| # | Question | Recommendation |
|---|---|---|
| **Q1** | N8R2 (PCB antenna) or WROOM-32UE (u.FL)? | **Answered — N8R2**, for firmware and product. The README still says UE and the footprint is named `ESP32-WROOM-32UE`; align both (§11 P3) |
| **Q2** | `L` silk on the wearer's left vs the channel that plays there | swap `R25`/`R26` (10 k on `U6`) so `J3` really is left; two resistor values, no layout change |
| **Q3** | `VCC` width | **Answered** — widened to 0.65/0.8 mm on 2026-11-19; network resistance 0.94 → **0.69 Ω**. Keep the guard floor at 3.7–3.8 V (§6) |
| **Q4** | Charge state without `CHRG#`/`STDBY#` | infer from the two ADCs; make `R52/R53` DNP when `U10` is fitted so `PWR_SRC` has one meaning |
| **Q5** | Unsourced parts | **Partly answered** — `Q6`/`Q7` picked up `C57668`. Still missing: `J5`, `S1…S10`, `TF1`, `TOUCH1/2`, `U8`, `U10` (§11 P4) |
| **Q6** | Microphone: firmware path, shell port, speaker isolation | close all three together; a mic that hears the speakers is worse than no mic |
| **Q7** | Fiducial pour cut-outs | add a ≥4 mm keep-out around each of the three |
| **Q8** | `D8`/`BT3` symbols in the schematic | delete them, or the next schematic→PCB sync re-adds both |
| **Q9** | `R1` purpose | delete it, or document the cut it precedes |
| **Q10** | Fiducials in the schematic or PCB-only? | PCB-only is fine for fabrication; document it so the next revision does not lose them |
| **Q11** | Zener clamps `D9`/`D10` | **Answered** — fixed and verified (§5.1); regenerate `production/` before ordering |

---

## 9. Production checklist

### Design — before gerbers are frozen
- [x] Decide Q3 (`VCC` width) — widened to 0.65/0.8 mm, 0.69 Ω
- [ ] Decide Q1 (module variant: N8R2 vs 32UE)
- [x] Fix `D9`/`D10`: renumbered to 1 = A, 3 = K, cathode on the signal, anode on GND (§5.1)
- [x] Regenerate `production/` — done 2026-11-19 00:17:18; the gerbers carry both fixes
- [ ] Set a revision string in the project (the gerbers currently say `rev?`)
- [ ] Fix the six footprint pad-type attributes and the `Datasheet` parity noise
- [ ] Fiducial pour cut-outs; confirm the three positions with the mask shell
- [ ] Delete `D8`/`BT3` symbols (Q8) — **do this before any "update PCB from schematic"**
- [ ] Move or accept the two silk clips

### Assembly
- [ ] Add LCSC codes for the five unsourced lines (Q5)
- [ ] Populate matrix in the assembly notes: `U10` vs `Q3/Q4`, `U6/U7` vs `U4/U5`, `JP1`/`JP2` gain,
      `JP3` channel, `R52/R53` DNP with `U10`
- [ ] Confirm the DF13 harness pinout (VCC / DIN / DOUT / GND) against the port boards
- [ ] Confirm the mask shell leaves the mic port clear

### Firmware — before the first build for this board
- [ ] `pinout.h`: `button 33`, `latch 4`, plus `button2 32`, `strip 19`, `mask 23`, `pwr_src 35`,
      `adc_cell 39` (§3.2 — no `MARAJOARA_V3` build selects it yet, so this is latent, not broken)
- [ ] LED `LED_output` = the mask chain (23) with the strip (19) as a second channel
- [ ] AP2112K/ADC calibration constants for 0.1852 ratios at 2.5 dB
- [ ] Charge-state inference for §3.4
- [ ] Mic capture path, right slot (`JP3` open), 32-bit slots, ≤48 kHz

### Bring-up
- [ ] Measure the rail at the far end of the mask at 50/255 and confirm the guard floor
- [ ] Measure the mic's noise floor and gain, and verify the channel with a known-left source
- [ ] Confirm the latch holds through a resets with `IO4`
- [ ] Check the antenna range with the shell on

---

## 10. Sign-off

| Area | State |
|---|---|
| Scope | **Complete** — all five required functions, plus a second ADC channel |
| Schematic | **Closed**, with `D9`/`D10` corrected on 2026-11-18 (§5.1); five non-electrical items remain open (S1–S5) |
| Layout | **Routed, connected, and now widened** — 0 unconnected, `VCC` at 0.65/0.8 mm (0.69 Ω). Guard floor stays 3.7–3.8 V |
| Microphone | **Wired correctly, unproven** — no capture path, no measurements yet |
| Module | **N8R2 decided** for firmware and product (Q1); the README and the footprint name still say UE (§11 P3) |
| Firmware pin map | **Stale but latent** — no `MARAJOARA_V3` build exists yet; fix before the first flash (§3.2) |
| Production files | **Current** — regenerated 00:17:18 with both fixes; copper and drill counts verified. But the order-side files carry 12 inconsistencies (§11), five of them blockers |
| Fab | **Ready once §11's field work is done** — the board itself needs only the fiducial pour cut-outs and a revision string |

The design is done. What stands between this and a correct order is paperwork: two malformed LCSC fields
(`P1`, `P2`), six missing ones (`P4`), the UE footprint name against the N8R2 part (`P3`), and the
populate-one note for the mux (`P5`). The firmware pin map (§3.2) is latent until a `MARAJOARA_V3`
build exists, and it is the one item that will make a correct board look broken when that day comes.

---

## 11. Production inconsistencies (second pass, 2026-11-19)

A pass over the *order-side* files — BOM, CPL, drill and the packaging — rather than the design.
Ordered by how likely each is to stop an order or produce a wrong board.

<!-- cols: 5,29,16,25,25 -->
| # | Inconsistency | Where | Consequence | Fix |
|---|---|---|---|---|
| **P1** | `R39`'s LCSC field is **`C`**, a truncated code | BOM row `R39,0805,1,470R,C` | an LCSC upload rejects the line, or nothing is fitted where the `VUSB` bleed belongs — the divider that sets Q3/Q4/Q5's operating point | give the real 470 Ω 0805 code |
| **P2** | `R1`'s LCSC field is **`1`** — junk | BOM row `R1,0805,1,0R,1` | the same rejection, for a part that does nothing anyway (§5 S3) | real 0 Ω code, or delete `R1` |
| **P3** | `U2`'s **footprint is `PCM_Espressif:ESP32-WROOM-32UE`** while its value is `ESP32-WROOM-32-N8R2`, and N8R2 is now the decided part (Q1) | BOM and schematic | the assembler reads a u.FL module in the footprint column and a PCB-antenna part in the value column | rename the footprint; the two variants share the land pattern (the u.FL sits on the module, not the board) |
| **P4** | six BOM rows have **no LCSC code**: `J5`, `S1…S10`, `TF1`, `TOUCH1/2`, `U8`, `U10` | BOM | those lines cannot be sourced | codes, or a hand-place column |
| **P5** | `Q3/Q4` (discrete mux) and `U10` (LM66200) are **both in the BOM** | BOM | the assembler fits both power paths | assembly note: populate one — `U10` + DNP `Q3/Q4` + DNP `R52/R53`, **or** `Q3/Q4` + DNP `U10` + fit `R52/R53` |
| **P6** | the **CPL's Y axis is KiCad's down-positive** convention (e.g. `BATT1` at Y = −16.4 mm from the aux origin) | `positions.csv` | an assembler that expects Y-up mirrors every part about the X axis | negate Y before upload, or use the fab's KiCad plugin — then check the placement preview, rotations included |
| **P7** | **`U8` is on the back and is through-hole** | CPL and board | a single-sided assembly order will not place it, and the mic is the one part the mask needs | hand-solder note, or order two-sided |
| **P8** | `R1` is **electrically floating** (both pads unconnected) | netlist | a 0 Ω part in the BOM that does nothing | delete it, or document the cut it precedes |
| **P9** | `designators.csv` is not a fabrication file | `production/` | noise in the drop | keep it out of the fab upload |
| **P10** | `TOUCH1/2` are 2.54 mm pin headers | BOM | normally hand-soldered with the touch modules | hand-place note |
| **P11** | vias are **0.6 mm pad / 0.3 mm drill = 0.15 mm annular ring** | gerbers | at the edge of some fabs' minimum (JLCPCB 0.13 mm, PCBWay 0.15 mm) | fine for those two; re-check with any other fab |
| **P12** | the ZIP carries adhesive, courtyard, fab, margin, user and drill-map files | `production/` | harmless — 24 files where 11 matter | optional tidy |

Two positives from the same pass, worth recording: **`U4`/`U5` are correctly absent from both the BOM
and the CPL** (the module alternates), and the **fiducials are correctly excluded from the CPL** while
staying on the board where the camera needs them.

**What this means for the order:** every blocker here is field or note work — `P1`, `P2`, `P3`, `P4`
and `P5`. None of them requires a design change, and none of them was visible in the schematic or the
layout review; they live entirely in the files the fab and the assembler read.
