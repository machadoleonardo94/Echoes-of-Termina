# V3 staleness check — 2026-12-10

> **Status:** historical · verified 2026-12-10 · owner hardware

V3 was written up as fabrication-ready on 2026-11-18. On 2026-12-10 18:43 its schematic was updated
with the fixes that came out of the V2 review. Nothing downstream of the schematic was regenerated:
the PCB is from 2026-11-20 23:32, the production package from the same minute, and the PDF from
2026-11-17. This note records what that means.

## 1. What changed in the schematic

| Item | Before | Now (10 Dec 18:43) |
|---|---|---|
| `SD_D0` pull-up | 220 k (`R23`) | 10 k (`R22`, +3.3 V → `SD_D0`) |
| `SD_CLK` | 10 k pull-up (`R22`) | 22 Ω series (`R23`, `SD_CLK` → `TF1` CLK), no pull-up |
| Download trigger | none; the 220 k was supposed to let the module's weak pull-down win | `D8` BAT54S, `SD_D0` → `R54` 330 Ω → `PROG` |
| USB D± | direct to `U9` | `R55`/`R56` 22 Ω series |

`D8` pin 1 is no-connected, `R54` is the current limit, and the PROG net is now `BT1`, `C2`, `Q7`,
`R5` (10 k pull-up), `R54`, `U2.25`.

## 2. The PCB was wrong for three hours, and is now fixed

The first version of this note was written against the 20 Nov board, where `R22` and `R23` had
**swapped roles** — `R22` on the clock, `R23` pulling DAT0 up. Fabricating that board with the new BOM
would have produced a 22 Ω pull-up from 3.3 V to DAT0 (IO2 held high at reset, no download mode) and
no series resistor in the clock, with `D8`/`R54`/`R55`/`R56` absent altogether.

The board was re-synced at **19:12 on 10 Dec** and now carries the schematic exactly:

| Ref | PCB copper now | Matches schematic |
|---|---|---|
| `R22` | +3.3 V ↔ `SD_D0` | yes (10 k) |
| `R23` | `Net-(TF1-CLK)` ↔ `SD_CLK` | yes (22 Ω series) |
| `D8` | 3 = `SD_D0`, 2 → `R54`, 1 no-connect | yes |
| `R54` | `Net-(D8-Pad2)` ↔ `PROG` | yes |
| `R55`/`R56` | `J2` D± ↔ `U9` D± | yes |

Refs match the schematic exactly: 154 parts plus `FID1`–`FID3`. DRC reports 31 items, none of them
electrical — 27 `lib_footprint_issues` (footprints edited on-board relative to the library), 2
silk-over-copper and 2 silk-to-edge warnings.

The `production/` package was regenerated at the same time and is current: `bom.csv` now lists `D8`
C7420333, `R54` in the 330 Ω group, `R22` in the 10 k group and `R23`/`R55`/`R56` as 22 Ω `C17561`.
The PDF was re-plotted at 19:12 as well.

## 3. Documentation claims that are now false

### CAPABILITIES.md

| Line | Says | Now |
|---|---|---|
| 123 | "R47 10 k pulls L/R high" | it is `R37` (this error predates today and is also noted in `readmeV2` C22) |
| 291 | "`SD_D0` SDMMC D0, 220 k" | 10 k + `D8` trigger |
| 388 | F9: "R23's 220 k makes IO2 low at reset" | `R23` is the 22 Ω clock resistor; the trigger is `D8`/`R54` |

### PINOUT.md (header already marks it historical, but the tables read as current)

| Line | Says | Now |
|---|---|---|
| 70 | "CLK … R12 10 k↑" | no pull-up; `R23` 22 Ω series |
| 72 | "D0 … R13 10 k↑" | `R22` 10 k |
| 82 | ADC "R20 100 k / R21 220 k / R23 100 k" | `R32`/`R33` 220 k + `R46` 100 k |
| 92, 260 (F1) | "R24 10 k pull-up on IO16" | deleted; IO16 is bare |
| 261 (F2) | "BT3 wires IO2 to IO0 … decide the intent" | BT3 deleted; the trigger is `D8`/`R54` |

### Production review.md

- The opening claim — "the schematic is closed, the board is routed and DRC-clean, and the fabrication
  outputs have been generated" — is no longer true.
- §5's packaging findings (`P1`–`P12`) describe a package that no longer matches the design.
- §3.2's pin table is still correct: all 22 signals match the current netlist.

### Elsewhere

- `readmeV2.md` C22: the mic pull-up is `R37` (still correct) but it still reports CAPABILITIES as
  saying `R47` (still wrong).
- `Echoes_V2/Docs/Schematic review.md` E5 said "V3 ships 220 k, no diode" — corrected on 10 Dec.

## 4. Deliberate choices (confirmed by the owner, 10 Dec)

- **`R1` is a 0 Ω resistor with both pins unconnected** — kept as an art/placement choice. It is
  electrically inert, and it is already absent from `designators.csv`, but it is still in `bom.csv` as
  `R1,0805,1,0R,NA` — a BOM line with no LCSC code that JLCPCB will reject or ask about. Drop it from
  the BOM (or give it a 0 Ω code if it is actually meant to be placed).
- **`PORT2` pin 1 is left open on purpose** — the UART port is 3-wire. Worth one line in the docs so
  the next reader does not "fix" it.
- **The PROG gesture pulls DAT0 low**: holding `PROG` for the 4 s power-off drags `SD_D0` down through
  `R54` + `D8` (≈7.7 mA into the button). Bounded and non-destructive, but every press glitches the
  SD bus while the show is streaming — including a log write, if one is in flight. See §6.
- `Marajoara_V3.pdf` is from 17 Nov — it does not show `D8`, `R54`, `R55`, `R56`, or the new
  `R22`/`R23` roles.

## 5. Before V3 can be called fabrication-ready again

The schematic, PCB, production package and PDF are all current as of 10 Dec 19:12. What is left:

1. Patch the document references in §3.
2. Drop `R1` from `bom.csv`, or give it a code.
3. Apply the same JLC BOM substitutions as V2 if the order goes through JLCPCB:
   `C46594680` (BZX84C3V3) is not in their library at all; `C162422` (10 µF), `C83528` (1N4148W),
   `C57668` (BC847), `C65189` (2N7002), `C382139` (TP4056) have cheaper fee-free equivalents
   (`C15850`, `C81598`, `C20069135`, `C8545`, `C16581`).
4. Decide the PROG-gesture handling (§6) before the firmware freezes.

## 6. The D8 / PROG-gesture trade

`D8`'s cathode is on the **`PROG` net**, which is shared by the button `BT1` and by `Q7` (the CH340
auto-reset). So:

- **With the CH340**: `esptool` asserts DTR → `Q7` pulls `PROG` low → `D8` clamps DAT0. The user never
  touches the button, so there is no gesture conflict at all.
- **Without the CH340**: the button is the only thing that can pull `PROG` low, so `D8` is the *only*
  way to get IO2 low during a manual "hold PROG, tap reset". Removing `D8` in that build does not
  remove the conflict — it removes download mode, and the ROM lands in `HSPI_FLASH_BOOT`.

So "no CH340 ⇒ no `D8`" is inverted. `D8` is needed in both builds; what differs is who drives it.

Resolutions, in order of preference:

1. **Keep `D8` in both builds, and stop the SD when `PROG` goes low.** Two lines in the gesture
   handler: on `PROG` low, stop the player, flush/close the SD, start the 4 s timer. The clamp then
   has an idle bus to pull down and the power-off gesture survives. Cost: a brief accidental `PROG`
   press stops the show, so gate it at ~150–200 ms if that matters.
2. **Keep `D8`, move the power-off gesture** to the touch input (`Button_GPIO`), which the firmware
   already reads. No new hardware.
3. **In the no-CH340 build, bring the adapter's DTR to a pad on the `PROG` net** instead of relying on
   the button. `D8` then behaves exactly as it does with the CH340, and the gesture is untouched.
