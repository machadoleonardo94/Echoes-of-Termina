# Schematic review — Echoes V2

> **Status:** current · verified 2026-12-09 · owner hardware

First pass 2026-12-09 18:40; **third pass 22:29**, after the battery/mic fixes, the SD rework
(10 k + Schottky trigger) and the 330 Ω series resistor on that trigger. The schematic reviewed here
is that one: 115 components, 108 nets, one sheet. The board file is still the 18:21 one — it predates
every edit — and it is unplaced: 53 of its 105 footprints sit outside the outline.

The purpose of this review is the question the layout is waiting on: **does the V2 schematic
actually carry Marajoara V3's pinout and V3's component choices, in the V1 form factor?**

Short answer: yes. The pin map was already identical to V3's; the first pass found two blocking
gaps — no battery connector and no microphone channel default — plus a strap-hostile `SD_D0`
pull-up, and all three are now fixed. What is left is one dead port pin, one power-ceiling decision,
two naming nits and some ERC housekeeping.

| | |
|---|---|
| Pin map vs V3 (as built) | **22 of 22 signals identical** |
| Pin map vs `pinout.h` (`ECHOES_V2`) | **identical** |
| Analog front-end (dividers, clamps, latch, UART) | copy of V3 |
| Battery input | **added** — `BATT1` KK-254 → `F1` → `+BATT` (E1) |
| Mic channel default | **added** — `R10` 10 k, 2-pad `JP3`, open = right (E2) |
| `SD_D0` / IO2 strap | **replaced 2026-12-24** — 10 k, hidden `BT4` FLASH button to `PROG` through `R56` 330 Ω (E5) |
| ERC | 70 violations; the stray `+5V` symbol and one wire stub remain (`D8` pin 1 is no-connected) |
| Board outline | 99.0 × 59.5 mm, identical to V1 (V3 is 145 × 165) |
| Verdict | **Decide E3/E4/E6, name E8/E9, clean E10 — then the layout can start** |

---

## 1. How this was checked

The schematic was not read by eye. KiCad 10.0.4's CLI exported the netlists and ran ERC, so every
statement below comes from the same connectivity engine the board will be built from:

```powershell
kicad-cli sch export netlist --format kicadsexpr -o v2.net Echoes_V2.kicad_sch
kicad-cli sch erc --severity-all --format report -o v2_erc.rpt Echoes_V2.kicad_sch
```

The same two commands were run on `Echoes_of_Termina.kicad_sch` (V1) and `Marajoara_V3.kicad_sch`
so that every delta below is a real delta and not a tool artefact. Component/footprint/LCSC fields
were read from the schematic files themselves, placement and outline from the `.kicad_pcb`.

Two traps worth recording, because they cost time here and will cost time again:

- **`production/netlist.ipc` is not a reliable netlist.** V1's copy predates the pin revert and
  V3's copy disagrees with V3's own schematic in places (`R2`, `Q3`). Compare schematics, not the
  IPC dumps.
- **Symbol mirrors rotate.** A hand-rolled s-expression parser puts every mirrored transistor
  (~5 mm) off its wires. Use `kicad-cli`; do not hand-parse geometry.

---

## 2. Pin map — pass

Every signal lands on V3's as-built pin, on the same module pad, with V3's net name. Pad numbers
are from the V2 netlist (`U3`); the V3 column is `Production review.md` §2. There are 22 rows; the
"19 signals" in `PINOUT.md` is the pre-route budget and no longer matches V3's own board.

| Signal | V2 GPIO | Pad | V2 net | V3 GPIO |
|---|---|---|---|---|
| `PROG` | 0 | 25 | `PROG` | 0 |
| `SD_D0` | 2 | 24 | `SD_D0` | 2 |
| `SD_CLK` | 14 | 13 | `SD_CLK` | 14 |
| `SD_CMD` | 15 | 23 | `SD_CMD` | 15 |
| `I2S_SPK_D` | 13 | 16 | `I2S_SPK_D` | 13 |
| `I2S_SPK_BCLK` | 27 | 12 | `I2S_SPK_BCLK` | 27 |
| `I2S_LRC` | 18 | 30 | `I2S_LRC` | 18 |
| `I2S_MIC_BCLK` | 25 | 10 | `I2S_MIC_BCLK` | 25 |
| `I2S_MIC_WS` | 26 | 11 | `I2S_MIC_WS` | 26 |
| `I2S_MIC_D` | 34 | 6 | `I2S_MIC_D` | 34 (input-only) |
| `Mask_out` | 23 | 37 | `Mask_out` | 23 |
| `Strip_out` | 19 | 31 | `Strip_out` | 19 |
| `Button_GPIO` | 33 | 9 | `Button_GPIO` | 33 |
| `Button2_GPIO` | 32 | 8 | `Button2_GPIO` | 32 |
| `latch_enable` | 4 | 26 | `latch_enable` | 4 |
| `PWR_SRC` | 35 | 7 | `PWR_SRC` | 35 |
| rail ADC | 36 | 4 | `ADC1_0` | 36 |
| cell ADC | 39 | 5 | `ADC1_1` | 39 |
| `SDA` | 21 | 33 | `SDA` | 21 |
| `SCL` | 22 | 36 | `SCL` | 22 |
| `TX0` | 1 | 35 | `TX0` | 1 |
| `RX0` | 3 | 34 | `RX0` | 3 |

Reserved pins are clean: IO12 (pad 14), IO16 (27), IO17 (28), IO5 (29) and the module's NC pad 32
all have no net, and pads 17–22 (the module's internal flash) are untouched. **This is the fix that
matters:** readmeV2 C3 reported an `R12` pull-up on IO16 killing PSRAM; `R12` is now the rail
divider's 220 k, and nothing touches IO16/IO17. PSRAM is usable on this map, as V3 intends.

`pinout.h`'s `ECHOES_V2` block already declares exactly this map (`Mask_output 23`,
`Strip_output 19`, `button 33`, `button2 32`, `latch 4`, `pwr_src 35`, `adc_cell 39`,
`adc_rail 36`, `ADC_*_SCALE 5.4`), so schematic and firmware agree. The comment above it ("the
current V2 PCB is an intermediate revision… and must be respun") and readmeV2 C3 describe the
pre-edit state: the schematic and the board's net names now carry the V3 map, so what is left is the
module footprint and the placement/routing.

---

## 3. Block-by-block against V3

| Block | V2 | V3 | Verdict |
|---|---|---|---|
| USB-C / CC | `J1` GT-USB-7101A, 5.1 k on CC1/CC2 | same part, same resistors | same |
| Charger | `U1` TP4056, PROG 2.2 k (≈0.55 A), TEMP→GND, LEDs as pull-ups | same, plus a 220 mΩ charger-input resistor | same IC, V3 adds the 220 mΩ |
| Power mux | `U10` LM66200, VIN1=`VUSB`, VIN2=`V_EN`, VOUT=`VCC`, `!ON` via 10 k to GND, ST→`PWR_SRC` | identical | same |
| Latch | `Q1` AO3401 S=`+BATT` D=`V_EN` G=`Q2`D+`R41` 100 k; button `BT5`→`R38`→`D7`; hold via `R42` 330→`D11` | identical | same |
| 3.3 V | `U2` AP2112K, EN 100 k+100 n, `L1` 22 n to `3V3MCU` | identical | same |
| microSD | 1-bit; 10 k on CMD/D1–D3, **10 k on D0**; 22 Ω series on CLK; Schottky `D8` from D0 to `PROG` | same, mirrored into V3 on 10 Dec | same (E5) |
| Audio | `U4`/`U7` MAX98357A TQFN on one I²S bus; SD_MODE 10 k (left) / 220 k (right); JP1/JP2 gain straps | same, plus two DNP module alternates | same |
| Mic | `U6` INMP441, VDD `+3.3V`, 25/26/34, `R10` 10 k on L/R + 2-pad `JP3` | same part, same strap | same (E2) |
| LED out | `J5` mask via `R14` 330, `J2` strip via `R21` 330, both from `VCC` | `J5` strip + onboard chain + five DF13 chains | same electrical pattern |
| Touch/buttons | `BT1` PROG, `BT2` reset, `BT5` wake, `TOUCH1` on `+BATT` via 330+3.3 V zener, `TOUCH2` on `+3.3V` via 330+100 k | identical | same |
| UART | `U9` CH340C, DTR/RTS → `Q6`/`Q7` → EN/IO0, `R19` 100 k pull-up on RX0 | identical | same |
| I²C | `PORT2` 2.2 k pull-ups | `PORT1`, same | same function, port names swapped |
| ADC | `VCC`→220 k→220 k→100 k→`ADC1_0`; `+BATT`→220 k→220 k→100 k→`ADC1_1`; 100 n each | identical values | same, 0.1852 × V both |

The zener clamps are already in V3's corrected orientation (`D1`/`D10`: A=1→GND, K=3→signal), which
is the fix V3 needed in §5.1. The `PWR_SRC` sense matches V3 and `pinout.h`'s note: U10 `ST` is
open-drain, high on VIN1/USB, low on battery or fault. `L1` (22 n, `+3.3V`→`3V3MCU`) is carried over
unchanged; with 10 µF either side it is a mild LC filter rather than a ferrite bead, and it is the
same on V3, so it is not a V2 decision.

---

## 4. Findings

Severity is what it costs if it ships. E1 and E2 are schematic defects; E3–E5 are decisions the
layout needs; the rest is hygiene.

### E1 — Battery input was missing (fixed)

`+BATT` used to be fed only by the TP4056: no connector, pad or fuse brought the cells onto it, so the
board would have run from USB only, with the latch, the cell divider and the `+BATT`-powered touch
decorative.

**Now:** `BATT1` (Molex KK-254, `C49023803`, so the harness is V3's part) → `F1` (polyfuse,
`C2760293`) → `+BATT`, the same single-input topology as V3's `BATT1`. If the cells arrive as two
packs, add a second connector + fuse in parallel, as V3 does with `BATT1`/`BATT2`.

### E2 — Microphone channel select had no default (fixed)

`JP3` used to be a 3-pad jumper with no resistor on L/R: open floated the pin, so the slot depended on
the module's internal bias — and the wrong slot looks exactly like a dead microphone.

**Now:** `R10` 10 k pulls L/R to 3.3 V and `JP3` is the 2-pad jumper to GND — V3's arrangement, so
**open = right slot**, which is what the firmware will be configured for. Bridging `JP3` selects left.

### E3 — `PORT1` pin 1 is dead (decide before layout)

`PORT1` is V2's debug port: pin 2 `RX0`, pin 3 `TX0`, pin 4 `GND`, and **pin 1 unconnected**. In V1
that pin was a 5 V feed (`+5V`→`D8` SS14→pin 1) for whatever hung off the port; V3 ties its
`PORT1` pin 1 to `+3.3V`.

So the connector is now a 3-wire port with a dead first pin. Either restore a supply — `+3.3V` as
V3 does, or a diode-fed 5 V if a V1-era port board needs it — or deliberately make `PORT1` 3-pin.
Leaving an unconnected pin on a keyed DF13 is the worst of the three.

### E4 — The 2.5 A mux is the only power path, and the firmware still says 4 A (decide)

V2 fits `U10` LM66200 (2.5 A) and **has no discrete `Q3`/`Q4` path at all** — V3 keeps that as a 4 A
alternate, V2 cannot. So this board is 2.5 A by construction, and the 4 A vs 2.5 A disagreement that
readmeV2 C4 records for V3 is inherited here without V3's escape hatch.

The firmware's live LED budget is 2.0 A max (`LED_BUDGET_MAX_MA`, default 1.0 A) at 60 mA/LED, so a
28-pixel mask at full white (1.68 A) fits on its own. What does not fit is the sum: 2.0 A of LEDs
plus two 3 W amplifiers (≈1.5 A of peaks) plus the module (≈0.3 A) is over the mux. And
`POWER_DRAIN_MAX_MA` is still `4000` with the comment "PMOS: hard device limit" — a **dead
constant** (nothing references it) that now contradicts the fitted part.

**Fix:** pick the V2 ceiling and make everything agree with it — 2.5 A with the budget constants and
comments corrected (and the LED+audio peak case acknowledged), or add the discrete path. Do not ship
a tree where the only power switch is 2.5 A and the constant says 4 A.

### E5 — IO2 is `SD_D0`; the Schottky trigger works, but it needs a series resistor

> **Update 2026-12-24 (Echoes Lite):** the diode (`D8` here, later `D12`) is gone. It existed so the
> CH340 auto-reset could reach download mode without a manual step, and the CH340 was trimmed. In its
> place, `BT4` (**FLASH**) links `SD_D0` to `PROG` through `R56` 330 Ω, like `BT4` on V1. It is not
> exposed to the user. To flash over serial: hold BOOT and FLASH, tap RST. BOOT on its own no longer
> touches the SD card. Never press FLASH during playback. The text below is kept as the reasoning
> for the earlier revision.

`SD_D0` is GPIO2 and cannot move: SDMMC slot 1's IO_MUX puts D0 on IO2, and every alternative costs
pins this board does not have (SPI-mode SD needs a CS; 4-bit slot 1 needs IO12, which is forbidden).
GPIO2 is also a boot strap: [esptool's rules](https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html)
say GPIO2 "must also be either left unconnected/floating, or driven Low" to reach the serial
bootloader, and GPIO0-low with GPIO2-high lands the ROM in `HSPI_FLASH_BOOT` instead. The CH340
auto-reset only drives EN and IO0 — it never touches IO2.

Espressif's [SD pull-up page](https://docs.espressif.com/projects/esp-idf/en/v4.2/esp32/api-reference/peripherals/sd_pullup_requirements.html)
is the same story from the other side: GPIO2/DAT0's startup state is a **weak pull-down (WPD)** and
its strapping requirement is "Low for Download mode". The pin is already biased the right way; the
only question is whether something external overrides it — and a 10 k SD pull-up does, which is why
the diode exists.

**Current design:** `R9` 10 k (back inside the SD spec's 10 k–100 k) plus `D8` BAT54AW, a dual
common-anode Schottky whose common anode sits on `SD_D0` and whose cathode 2 sits on `PROG`. That is
the Arduino jumper rebuilt as a one-way valve:

- `PROG` high (normal operation): the diode is reverse-biased, DAT0 is untouched.
- `PROG` low (button, or `Q7` during the auto-reset): the diode conducts and clamps DAT0 to V_f. At
  the ~0.3 mA the 10 k can supply, V_f ≈ 0.2 V — well under V_IL (0.83 V), so the ROM samples low
  and esptool enters download mode with no manual step.
- The 10 k stays legal for the SD bus, which the 220 k was not.

**The fault current is what sets the value.** `R31` 330 Ω now sits between the diode and `PROG`, and
that is the right pick of the three candidate values. At reset the clamp only has to beat a 10 k
pull-up (in parallel with the module's ~45 k WPD, so ~8.2 k Thevenin), and through 330 Ω it pulls
DAT0 to **0.32 V** — half a volt under V_IL:

| `R` in series | DAT0 at reset | DAT0 while the ESP32 drives it | Current into `PROG` |
|---|---|---|---|
| none | ~0.20 V ✓ | dragged down | ~70 mA ✗ |
| **330 Ω (fitted)** | **~0.32 V ✓** | **~3.0 V ✓** | **~7.7 mA** |
| 660 Ω (2 × 330) | ~0.43 V ✓ | ~3.14 V ✓ | ~4.1 mA |
| 2.2 k | ~0.86 V ✗ | ~3.25 V ✓ | ~1.3 mA |

330 Ω is the one to keep: one part, an already-stocked value, 0.5 V of strap margin, and 7.7 mA —
five times under the pad's 40 mA absolute maximum, with the DAT0 node still at 3.0 V when the ESP32
drives it, so the card sees a valid high. 660 Ω is the gentler middle if card-driven read bursts
during a held press worry you; it costs a second footprint for the same PN. **2.2 k is out:** with
only a 10 k pull-up the clamp cannot get below V_IL through 2.2 k — it lands at 0.82–0.86 V, right on
the 0.825 V threshold, so download mode would depend on the diode's V_f and the module's weak
pull-down.

**Second finding on `D8` (resolved):** the spare cathode (pin 1) is now no-connected, which cleared
the third ERC error. If it is ever wanted, the useful use is a redundant trigger on `DTR` (low only
during esptool's reset window, never during a user gesture) — not a pull-up.

**Still coupled to the button:** with the series resistor the bus survives a press (DAT0 stays high
while driven), but the cleanest close is a two-line firmware change — stop the SD as soon as `PROG`
goes low on the way to the 4 s power-off. That removes the last interaction between the gesture and
the card.

**If the diode is ever dropped:** the alternative is 220 k and the module's weak pull-down
(0.56 V at reset, no parts, but outside the SD pull-up range). V3 now carries the same `D8`/`R54`
trigger (10 Dec), so the two boards agree.

**A permanent IO0–IO2 link is still the wrong shape for this board.** The
[ESP-IDF SD pull-up page](https://docs.espressif.com/projects/esp-idf/en/v4.2/esp32/api-reference/peripherals/sd_pullup_requirements.html)
lists it as the devkit workaround for exactly this clash: GPIO2's startup state is a weak pull-down
(WPD), the SD pull-up wins, and download mode is lost — "put the jumper in place, and the auto-reset
circuit will pull GPIO2 low along with GPIO0". V1 did that with a momentary button (`BT4`). It does
not belong here as a link, because `PROG` is the 4-second power-off gesture: a permanent link drags
DAT0 low every time the user holds the button during playback — ~3 mA of contention through a 1 k
link, a short across the card's driver through a wire. The diode above is the right version of the
same idea: one-way, so a held button cannot fight a driven DAT0 once the series resistor is in. The
same page also rules out a permanent pull-down on GPIO2 ("can interfere with DAT0 signals and must be
removed").

If the diode trigger proves unreliable on the bench, in order of cost:

1. **Normally-open 2-pad jumper, IO2 to GND through 1 k**, closed only while flashing. No IO0
   involvement, no permanent effect — `BT4` done right.
2. **A pogo pad on IO2** for the factory fixture. The production answer: no user-facing jumper, the
   fixture holds IO2 low with IO0 and EN.
3. **A gated pull-down**: one NPN with a 100 nF coupling cap from EN, pulling IO2 low for ~10 ms
   after each reset. Automatic and link-free, but four parts and a new failure mode — only worth it
   if 1 and 2 are unacceptable.

**Verify on the first board:** hold PROG, reset, read the ROM banner. It must say `DOWNLOAD_BOOT`,
not `HSPI_FLASH_BOOT`; repeat with an SD card inserted, and meter IO2 at reset if the banner is
ambiguous.

### E6 — Input protection (partly fixed; the 5 V side is still open)

The battery input now has `F1` (E1), which is the important one. V3 also has `D1` SS34 from `VUSB`
to `VCC` and a 220 mΩ in the charger input; V2 still has `VUSB` going straight to `U1` and `U10`.
For a battery product with a USB-C port that is the usual weak point (readmeV2 C23).

**Decide:** protect the 5 V side or record that V2 deliberately keeps V1's simpler front end. Either
answer is defensible; silence is not, because the next reader will assume V3 parity.

### E7 — `SD_D0` pull-up value (reworked)

`R9` is back to 10 k with the Schottky trigger in E5: the diode, not the resistor value, now does the
strap, and 10 k is the value the SD bus actually wants. If `D8` is ever removed, the pair to restore
is 220 k *and* no diode (V3's choice) — do not leave a 10 k pull-up with no trigger.

### E8 — Module value and footprint still disagree across the tree (partly fixed)

The footprint is now `RF_Module:ESP32-WROOM-32D` — a PCB-antenna land pattern, so the antenna
keep-out issue is gone. What remains is naming: the value is `ESP32-WROOM-32E-N8R2`, V3's is
`ESP32-WROOM-32-N8R2` for the same LCSC `C5361945`, and V3's footprint is
`PCM_Espressif:ESP32-WROOM-32UE` while this one is the KiCad `32D`. One physical part, three names.
Pick one — the `32D` name is the honest one for a PCB-antenna N8R2 — and use it on both boards.

### E9 — Sourcing and library naming (partly fixed)

- `TF1` now carries `C7529392` (V3's code) and its footprint library is spelled `Aleoexpress`, so
  the tray is sourceable and the case mismatch is gone.
- `JP3` is now the 2-pad jumper, matching V3's BOM line.
- Still open: `U6` (INMP441) has no LCSC code on either board — V3's P4; and `PORT1`/`PORT2` are on
  `Connector_Hirose:` where V3 uses `Aleoexpress:` for the same `C7433470` footprint. Align the
  library name so one library serves both projects.

### E10 — ERC: leftovers from the V1→V2 edit (open)

70 violations, most of them the project's normal library/field noise (V1: 74, V3: 108 with the same
categories). One of the three wire stubs is gone and `D8` pin 1 is no-connected; what is still
V2-specific and should be cleaned before layout:

| Item | Detail |
|---|---|
| Stray `+5V` power symbol | `#PWR043` at (74.93, 129.54) has a 3.81 mm wire stub and no net — the ghost of V1's 5 V rail |
| One more wire stub | (201.93, 68.58), 2.54 mm, running into `U3` pad 20 |
| `U3` pad 20 | the module's internal-flash SCK pad, reported "not connected"; needs an explicit no-connect like the other reserved pads |
| Missing `PWR_FLAG`s | `VUSB`, `+BATT`, `V_EN`, `3V3MCU`, `GND` and the stray `+5V` all raise "power pin not driven" |
| `U3` IO34 | "input pin not driven" — correct for a mic data input; V3 has the same one |

None of these change connectivity; they are the difference between an ERC list you can read and one
you cannot. Deleting the stub and the `+5V` symbol is a five-minute edit.

### E11 — Stale annotations (low)

Same class as V3's F6, and the same text was copied forward:

- `SDMMC 4bit` — the board is 1-bit.
- `8R 2W Stereo I2S Amplifier` — the speakers are 4 Ω / 3 W.
- `ADC_ATTEN_DB_2_5 … V(ADC)/VCC <= 0.19` — correct for the divider (0.1852) and worth keeping, but
  the firmware currently configures 12 dB (readmeV2 C7), so this note is a requirement, not a
  description.

### E12 — Speaker channel default vs silk (low, but check before routing)

`U4` is biased left (`R37` 10 k) and drives **`J7`**; `U7` is biased right (`R25` 220 k) and drives
**`J6`**. The annotations agree with that. V3 instead has `J4` = left (`U7`, 10 k) and `J3` = right
(`U6`, 220 k), so the designators do not map one-to-one. The V2 connectors are still parked off the
board, so nothing is committed yet — when placing them, make the silk say L/R, or match V1's
`J3`/`J4` harness positions.

`JP1` = right-channel gain strap, `JP2` = left, in both boards' netlists, which is a nice thing to
keep consistent because the parts are otherwise identical.

### E13 — `PWR_SRC` has no alternate on V2 (low)

`pinout.h` says "U10 DNP: R52/R53 divider" but V2 has no `R52`/`R53` at all. With U10 fitted that is
fine; if U10 ever goes DNP, `PWR_SRC` floats (only `R50` 10 k to 3.3 V). Either drop the DNP note
from V2's documentation or add the divider pads.

### E14 — WS2812B `VIH` at 5 V (low, inherited)

Both LED ports run from `VCC`, which is ≈4.9 V when USB is present, against 3.3 V data:
`VIH = 0.7 × VDD ≈ 3.43 V`. V3 accepts this (F5). V2 inherits it on both channels. Accept, or clamp
the LED rail to the battery, or add a level shifter on the two data lines.

### E15 — USB-C: the 5.1 k pull-downs are correct, but nothing reads the source's contract (open)

`J1` has `R20`/`R7` 5.1 k from CC1/CC2 to GND — the correct `Rd` wiring for a sink, and it works in
either plug orientation. It does **not** select a current. Type-C current is advertised by the
*source* through its `Rp` (56 k = default 500/900 mA, 22 k = 1.5 A, 10 k = 3 A), and the sink is
expected to read the CC voltage and keep its draw under that; the
[Espressif guide](https://docs.espressif.com/projects/esp-iot-solution/en/latest/usb/usb_overview/usb_typec_hardware_guide.html)
says so in as many words. V2 has no CC logic and no PD controller, so it cannot know the contract.

The board's own draw makes that material: `U10` can pass 2.5 A into `VCC`, and the TP4056 adds
~0.55 A of charge current, so `VUSB` can present about 3 A to whatever it is plugged into. 2 A is not
a Type-C tier — it is either inside a 3 A contract or outside a 1.5 A one:

| Source | Advertised | 2 A draw |
|---|---|---|
| C-to-C charger, `Rp` 10 k | 3 A | within contract ✓ |
| C-to-C charger, `Rp` 22 k | 1.5 A | over — the charger limits or sags |
| Laptop/PC C port (default) | 500/900 mA | over by ~6×; the port trips |
| USB-A charger + A-to-C cable | default (the cable carries `Rp`) | spec says no; many 2 A A-chargers don't enforce |

Note also that the TP4056 on its own is already at 545 mA, above the 500 mA default tier.

**Options:** a 5 V PD sink trigger (`HUSB238`, `CH224K`) between the connector and `VUSB` to ask for
5 V/3 A explicitly and report the contract; a CC controller (`TUSB320`) plus a firmware current
clamp; or no added part, with the firmware budget written for the default tier and the charge
current dropped (2.2 k → 2.7 k gives 450 mA, inside a 500 mA port). Confirm the receptacle's VBUS
rating too — the 8-pin `GT-USB-7101A` carries VBUS on A9/B9 only, so 2 A is 1 A per pin.

---

## 5. Component-choice parity with V3

Every part V2 uses appears in V3's BOM with the same LCSC code and value, except where noted. That is
the strongest signal that the "V3 is the reference" rule was followed.

| Function | V2 | V3 | Same LCSC |
|---|---|---|---|
| MCU | ESP32-WROOM-32E-N8R2 | ESP32-WROOM-32-N8R2 | `C5361945` (value text differs) |
| LDO | AP2112K-3.3 | AP2112K-3.3 | `C51118` |
| Charger | TP4056 | TP4056 | `C382139` |
| Power mux | LM66200DRLR | LM66200DRLR | `C3235556` |
| Latch PMOS | AO3401 | AO3401 ×4 | `C15127` |
| Amplifier | MAX98357AETE+T ×2 | ×2 + 2 DNP modules | `C910544` |
| Microphone | INMP441 | INMP441 | none on either |
| UART bridge | CH340C | CH340C | `C84681` |
| microSD | TF-CARD XG8P H1.5 | same | V3 `C7529392`, V2 none |
| USB-C | GT-USB-7101A | same | `C7469647` |
| Clamps | BZX84C3V3 ×2 | ×2 | `C46594680` |
| LEDs | red `C84256`, blue `C965817`, green `C2297` | same | yes |
| Battery input | — | 2× KK-254 + 2 polyfuse | V3 only |
| Input protection | — | SS34 + 220 mΩ + F1/F2 | V3 only |

Differences that are deliberate and should stay documented: no onboard WS2812 chain (`S1…S10`), no
DF13 mask-chain ports (`TOP1`/`EYE1`/`EYE2`/`BOTTOM1`/`MID1`), no discrete mux, no module-style amp
alternates, and the two terminal blocks `J2`/`J5` instead of one.

---

## 6. Layout state (context, not a review)

- **The board is behind the schematic.** It was saved at 18:21, the schematic at 21:13: `BATT1`,
  `F1`, `R10` and the new `R9`/`JP3` do not exist in it, and it still has `R32` on `SD_D0`. First
  step of the next session is *Update PCB from Schematic*, which will add four footprints and
  re-annotate the SD pull-ups — before anything is routed.
- Outline identical to V1: 99.0 × 59.5 mm, same origin, so the V1 shell and mounting apply. V2 keeps
  V1's two placed holes (`H1`/`H2`, same coordinates) and adds `H3`/`H4`, which are still parked —
  the physical V1 board only ever had two, so check the extra pair against the shell before routing.
- 53 of 105 footprints are parked outside or below the outline — the entire new power/UART block
  (`U9`, `U10`, `Q6`, `Q7`, `U7`) and the new connectors (`J5`, `J6`, `J7`, `TOUCH2`), plus the parts
  they displaced — so placement is effectively at zero.
- Of the 62 references V2 shares with V1, only 11 have moved, i.e. the board is still V1's
  arrangement with the new blocks appended.
- Nodes that got busier than V1: `VCC` now carries both LED chains, both amplifiers, the 3.3 V
  regulator and the mux output; `+BATT` carries the charger, the latch and both dividers. Copper
  width and bulk placement for `VCC` is the thing to get right first (V3 widened it to 0.65/0.8 mm
  for 0.69 Ω — `Production review.md` §6).

---

## 7. Before the layout starts

Done in the second pass:

- [x] **E1** `BATT1` + `F1` into `+BATT`
- [x] **E2** mic L/R pull-up and right-slot default
- [x] **E5**, **E7** `SD_D0` pull-up at 220 k — the strap-safe value (bench check outstanding)
- [x] **E8** module footprint moved to the PCB-antenna land pattern
- [x] **E9** `TF1` LCSC code and library spelling; `JP3` now 2-pad

Still to do in the schematic:

- [ ] **E8** one value string for the module across V2 and V3, one footprint library
- [ ] **E9** `U6` LCSC code; `PORT1`/`PORT2` on `Aleoexpress:` like V3
- [ ] **E10** delete the `+5V` ghost and the pad-20 stub; no-connects on the reserved module pads;
      `PWR_FLAG`s
- [ ] **E11** the stale annotations

Decide before routing:

- [ ] **E3** `PORT1` pin 1: 3.3 V, 5 V, or a 3-pin port
- [ ] **E4** the 2.5 A ceiling against the 4 A constants
- [ ] **E6** protect the 5 V side, or record why not
- [ ] **E14** accept the WS2812B `VIH` margin at 5 V, or level-shift the two data lines
- [ ] **E12** speaker L/R silk when `J6`/`J7` are placed
- [ ] **E13** drop the `R52/R53` DNP note or add the pads
- [ ] **E5** done: `R31` 330 Ω fitted, `D8` pin 1 no-connected — bench-check the ROM banner

Re-run the two `kicad-cli` commands at the top of this file after the edits; the pin table in §2 and
the ERC list in E10 should both be reproducible from the files alone.
