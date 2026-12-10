# Repository evaluation — 2026-11-28

> **Status:** current · verified 2026-11-28 · owner docs

**Evaluation snapshot — 2026-11-28** · repository state `b60241b` (2026-11-27)
**Scope:** the device as it exists in the tree, what is actually proven, where the sources of truth disagree, and what can be fixed while the next PCBs are in transit.
**Not a release note.** This document is written to survive the next hardware revision; the marketing/overview README can be rewritten from it later. No application or board code was changed to produce it.

| Question | Short answer |
|---|---|
| What is the device? | A battery-powered ESP32 audio-visual mask/devkit: stereo I²S output, a WS2812B mask chain plus external strip, microSD playback, Bluetooth A2DP and an AP-first Wi-Fi console. |
| What is tested? | The V1 and bench/dev boards: audio, SD, Bluetooth, Wi-Fi console, gestures, cues, standby and rail sag. |
| What is **not** tested? | PSRAM on any board, the microphone, the second LED channel, the second touch input, the cell ADC, `PWR_SRC`, OTA/drop-in on hardware, and every V2/V3 board. |
| Echoes V1 | The fabricated board is known-good; `ECHOES_V1` and the current KiCad files match it. An earlier 19/23/32 layout edit was reverted (C1). |
| Echoes V2 | A pin-corrected V1 with only partial fixes. Development is **suspended** until V3 validates the hardware; do not order or debug it this month (C3/C12). |
| Marajoara V3 | The validation vehicle and product target. Layout is design-complete and DRC-clean; the **order package** still needs field work, and most V3-only firmware is unwritten (C4–C9, Appendix B). |
| Release sequence | V1 stays as-is; **V3 validates the hardware first**, then V2 is corrected from those findings. V2/V3 are targeted roughly **3–5 months** out. |
| Firmware | `0.9.0-pre`, build 51; the current interface is the single-touch wall map, not the two-button map in the old README. |
| Biggest risk | V3-specific firmware is largely unwritten, and the V3 rail ADC would read a full cell as ~3.1 V (C7). |
| This month | Freeze the V3 order package; write the V3 support and bring-up code; keep V1/V2 hardware frozen; clean the documentation set. |

---

## 1. Device overview

### 1.1 What it is

Echoes of Termina is three separable pieces that meet at a microSD card and a text script format:

| Piece | Location | Role |
|---|---|---|
| Hardware | `Hardware/` | KiCad boards, printed parts, fabrication outputs |
| Firmware | `Firmware/echoes_of_termina/` | ESP32 Arduino/PlatformIO firmware |
| Desktop | `Executable/echoes/` | PySide6 editor, FFT analyser, `.echoes` authoring and upload |

The product idea is simple: a battery-powered board plays audio, drives addressable LEDs, and streams a timestamped `.echoes` lightshow off the card. A phone can stream to it over Bluetooth; a browser can configure it over Wi-Fi; the desktop editor authors the show.

### 1.2 The boards

| Board | Role | Module as drawn | PSRAM | LED outputs | Card socket | State |
|---|---|---|---|---|---|---|
| **Echoes V1** (`Echoes_of_Termina`) | Bench devkit, working reference | `ESP32-WROOM-32U-N8` (u.FL; no PSRAM in the BOM) | No | 1 (`Mask_output` IO25) | `TF-SMD_TF-CARD-XG8P-H1.5` | Fabricated board works; current KiCad and `ECHOES_V1` match it. Production outputs from 2026-08-28 predate the revert. |
| **Echoes V2** | V1 form factor with the **V3 pin map**; frozen | `ESP32-WROOM-32 N8R2` target (current PCB is 32U-N8) | Yes, target | 2 (`Mask_out` IO23, `Strip_out` IO19) | Same tray footprint | Current PCB 2026-11-12 is intermediate; `production/` empty; power copper still 0.4 mm; not built. Correct after V3 findings. |
| **Marajoara V3** | Mask board, product target | `ESP32-WROOM-32-N8R2` (PCB antenna) | **Yes, 2 MB** | 2 (`Mask_out` IO23, `Strip_out` IO19) | Same tray footprint | 155 footprints, 758 tracks, 185 vias; 0 unconnected (reported); production 2026-11-20; not built |
| Marajoara V2 / Marajoara_PCB | Earlier C3 mask revisions | `ESP32-C3-Supermini` | No | 1 | None | Historical, retired; kept for reference |
| LED breakout boards | 6 / 2 / 8-pixel mask strips | — | — | — | — | Carry the 28-pixel chain |

The important correction to the old README: **V1 is not an N8R2 board.** Its BOM/PCB value is `ESP32-WROOM-32U-N8` (8 MB flash, **no PSRAM**, u.FL). V2's target is N8R2, but the current V2 PCB is also a 32U-N8; it must be respun. V3 is N8R2. On V1, PSRAM is unusable even with an N8R2 because I²S owns IO16/17; V2 inherits V3's free IO16/17 but still needs its `R12` pull-up removed.

**Release sequencing (owner, 2026-11-28):** V1 is the board that "just works" and stays as the known-good reference. V2's V1 errors were only partially patched and development was suspended to prioritise V3's form factor. **V3 validates the hardware capabilities first; V2 is corrected from those findings; V2 and V3 are targeted for release in roughly 3–5 months.** This is a deliberate serialisation, not a documentation gap: V2 should not be ordered or debugged in this cycle.

### 1.3 Hardware blocks

| Block | Part / interface | Notes |
|---|---|---|
| MCU | ESP32-WROOM-32 family | 240 MHz LX6, 520 KB internal SRAM, 8/16/4 MB flash depending on board |
| Speaker out | 2 × MAX98357A, I²S0 | Stereo, 4 Ω / 3 W on PicoBlade J3/J4; channel by strap |
| Microphone | INMP441, I²S1 | Wired and pinned on V3, **no capture path** |
| Storage | microSD, 1-bit SDMMC | CLK/CMD/D0 = IO14/15/2 on every board |
| Light | WS2812B | 28-pixel mask chain on V3 (10 onboard + port strips), external strip on J5 |
| Power | 2 × 18650, TP4056, AP2112K-3.3 | V3 also has an LM66200 mux (`U10`) fitted; the discrete Q3/Q4 path is the alternate |
| UI | Touch + service button | V3: TOUCH1 on IO33 (+BATT), TOUCH2 on IO32 (3.3 V), PROG on IO0 |
| Radio | Wi-Fi 2.4 GHz + Bluetooth Classic/BLE | A2DP sink is Bluetooth Classic only |
| Host | USB-C (CH340) + DF13 ports | USB-C is power/serial, not a data path to the card |

### 1.4 Firmware behaviour today

Two mutually exclusive modes, selected at boot from NVS and switchable at runtime:

- **Wi-Fi mode** — AP-first. On first boot the board raises a WPA2 AP (`Echoes`, password `abcd1234`) at `192.168.4.1`; a polled station attempt uses up to two saved networks. The old WiFiManager captive portal is gone. The console on port 80 is the configuration surface.
- **Bluetooth mode** — A2DP sink. The phone is the transport. No console.
- **Standalone show** — the SD player plus the `.echoes` engine with the radio off.

The current user interface is the **wall map** in [`gesture-map-v3.md`](../../../Firmware/echoes_of_termina/docs/gesture-map-v3.md), not the two-button map in the old README:

| Gesture on TOUCH1 | Action |
|---|---|
| click | resume / play / next |
| hold 600 ms | pause (never resume) |
| double | lights: none → envelope → FFT → off |
| triple | switch mode (reboots) |
| 4 s | network/standby state machine |
| PROG 4 s | power off (service gesture; all other PROG events ignored) |

Volume has no gesture any more — console or phone only. The old `PROG` play/pause, `EXT` volume ramp and double-click reconnect are historical.

This wall map has been exercised on the **fabricated V1** (`echoes-v1-n4`). Its `EXT` is GPIO4, its latch is GPIO13 and its LED is GPIO25 — the current KiCad V1 files and `ECHOES_V1` match that board. The 19/23/32 layout edit is historical and was reverted. See C1.

The AP-first behaviour is a deliberate post-WiFiManager change (`net_manager.h`); it is one of the largest documentation drifts in the tree (C10).

### 1.5 Desktop and script format

The editor still matches the old README's description: MP3 playback, LED canvas, `SET`/`FADE`/`RAMP`, chart/MIDI import, track slots, spectrum analyser, device panel. It has not been touched since 2026-10-21, so it predates the wall UI, the AP-first console and the V3 pin map.

The `.echoes` format itself is unchanged: one command per line, absolute timestamps, LED addresses as `*`, a range, or a list. The firmware streams the file rather than loading it into RAM.

One content problem is already recorded in `gesture-map-v3.md` §10.19: four authored shows on the card parse as `0 commands, 0 track header(s)`. The player is fine; the files or the exporter are not. That is a demo/product blocker (C17).

---

## 2. Sources of truth, and what is actually verified

### 2.1 Precedence

When two documents disagree, use this order:

1. **Physical board:** `Hardware/PCBs/<board>/<board>.kicad_pcb` and the schematic netlist. For V1 the fabricated board and current KiCad agree (button 4, latch 13, LED 25, mic 27/26); for V3 they agree on the V3 map.
2. **Firmware pin map:** `Firmware/echoes_of_termina/src/shared/pinout.h`. For V1 and V3 it now agrees with the board; V2 targets the V3 map (C1).
3. **Firmware behaviour:** the code, plus [`gesture-map-v3.md`](../../../Firmware/echoes_of_termina/docs/gesture-map-v3.md) for the current wall UI.
4. **V3 production:** `Marajoara_V3.kicad_pcb` + `production/bom.csv` / `positions.csv`; the [`Production review`](<../../../Hardware/PCBs/Marajoara_V3/Docs/Production review.md>) is advice, not the file.
5. **README:** overview only. It currently contains multiple superseded claims.

### 2.2 Verified on hardware

The bench evidence in the docs is real, but it is **V1/bench evidence**, not V2/V3 evidence:

| Area | Evidence | State |
|---|---|---|
| Buttons / gestures | `two-button-ui.md` §2: both pins, 15 min, measured tap durations, both playback backends | Verified on the **fabricated V1** with EXT on **GPIO4**; that is the V1 map (C1) |
| Wi-Fi console / AP / saved networks | `gesture-map-v3.md` §8.5, §9; build 23–42 logs | Verified on N4 |
| Standby / off state / cues | `gesture-map-v3.md` §7, §8.5; `power-saving.md` | Behaviour verified; current draw still a target |
| Rail sag | `power-characterisation-v1-plan.md` §9.1–9.2: 12-LED and 144-LED runs, ~190–220 mΩ source resistance | Verified on V1/N4-class hardware; audio-only row still open |
| Bluetooth / SD / A2DP | `two-button-ui.md` §2 | Verified on V1/N4 |
| Web radio | `web-radio.md`; one AAC stream on the N4 | Experimental; PSRAM path unproven |
| OTA / SD drop-in | `firmware-update.md` §9 | **Compile-only**; hardware tests outstanding |

### 2.3 Verified from files (this pass)

- V3 board counts: **155 footprints, 758 track segments, 185 vias, 2 B.Cu, 132 net IDs**; the docs report 0 unconnected (DRC not re-run in this pass).
- V3 production files exist: BOM/CPL/drill/gerber dated **2026-11-20 23:32**. The package is timestamped four seconds *before* the board save (`bom.csv` 23:32:53, PCB 23:32:58), so re-export before ordering rather than assuming the package carries the last save.
- V3 pin map matches `pinout.h` for speaker, SD, mask (IO23), strip (IO19), button (IO33), button2 (IO32), latch (IO4), rail ADC (IO36), cell ADC (IO39) and `PWR_SRC` (IO35).
- V2 board matches the V2 `pinout.h` map; its `production/` folder is empty.
- Fabricated V1, current KiCad and `ECHOES_V1` agree (button 4, latch 13, mask 25, mic 27/26); the 19/23/32 edit was reverted (C1).
- Firmware identity is `0.9.0-pre`, build **51** (`platformio.ini`), not the `0.8.0` in the README or the build 38 in the gesture doc.
- V3 BOM: **37 part lines / 137 designators**; `U10` LM66200 fitted; `Q3/Q4`, `D1`, `R39`, `R52/R53`, `U4/U5` excluded from BOM/CPL in the PCB; five BOM lines still have no LCSC code.

### 2.4 Not verified

- PSRAM on any physical board. No V3 hardware exists; V2 is not a PSRAM board as drawn.
- The V3 microphone, second touch, second strip, cell ADC or `PWR_SRC`.
- The V3 mask chain, DF13 harness, latch on IO4, rail at the far end of the mask, or antenna in the shell.
- OTA/drop-in on hardware; the update code compiles but has not been through a power-cut test.
- The console's security model; there is no authentication.
- The desktop editor's current compatibility with the AP-first console.

---

## 3. Divergences

A divergence is a place where two sources of truth disagree. These are ordered by what they can break.

### C1 — V1 pinout is resolved: fabricated board, current KiCad and `ECHOES_V1` agree (resolved)

The V1 board was fabricated with 4/13/25/27/26. The layout was edited after fabrication and then **reverted to the pins that work**; the current KiCad V1 files and `ECHOES_V1` both match the fabricated board.

| Signal | Fabricated V1 + current KiCad + `ECHOES_V1` | Historical 19/23/32 plan |
|---|---|---|
| External button | **GPIO4** | IO19 |
| Power latch | **GPIO13** | IO23 |
| LED data | **`Mask_output` 25** | IO32 |
| Mic BCLK / WS | **27 / 26** | 26 / 25 |
| Speaker DOUT/BCLK/LRC | 16 / 17 / 18 | 16 / 17 / 18 |
| SD CLK/CMD/D0 | 14 / 15 / 2 | 14 / 15 / 2 |
| Rail ADC | 36 | 36 |

The 19/23/32 mapping is a historical respin plan, not the board in hand. The `production/` folder predates the revert and may still describe it; treat it as stale until regenerated. The 2026-11-28 bench session cost a latch failure and a dark strip by following that plan — do not reintroduce it into `ECHOES_V1`. A future respin gets its own pinout/env.

**V1 sleep:** button IO4 and latch IO13 are RTC-capable, so V1 uses the normal latch-hold / light-sleep / standby path. The earlier `PINOUT_LATCH_RTC=0` was a leftover from the IO23/IO19 remap, not a hardware limit; it is now 1. The mic is still untested; leave it as a memory experiment.

### C2 — The README gives V1 PSRAM it does not have, and V2 a PSRAM target it cannot yet use (critical for planning)

| Claim | README (`README.md` lines 31, 83–101) | Board / BOM |
|---|---|---|
| V1 module | `ESP32-WROOM-32 N8R2 / 32UE`, 2 MB PSRAM | `ESP32-WROOM-32U-N8`, 8 MB flash, **no PSRAM** |
| V2 module | "the revision that moved I2S … off those pins" | N8R2 **target**; current PCB is 32U-N8 with no PSRAM |
| V3 module | N8R2, PSRAM usable | N8R2, correct |

The README's V1/V2 prose reads as if both boards have 2 MB PSRAM that is merely disabled. On the BOM's module they do not. The V1 `pinout.h` caveat is still correct for safety, but it protects a chip that is not fitted — and if an N8R2 is substituted, the I²S pins (IO16/17) would corrupt every PSRAM access anyway. That is also the memory question behind the unbuilt V1 mic: without usable PSRAM, the mic capture buffer competes with the decoder in internal SRAM.

**Impact:** V2's software target is N8R2, but the current V2 PCB has no PSRAM part; only V3 is a physical PSRAM vehicle today.

**Resolution:** state the module per board; keep V2's `ECHOES_HAS_PSRAM=1` as the target, but respin the V2 PCB with the N8R2 and `R12` DNP before claiming it. Treat the V1 mic as a memory-budget experiment, not a feature, until an N8R2/PSRAM path is proven on V3.

### C3 — V2 now targets PSRAM, but the current PCB cannot deliver it (critical for the respin)

V2 now **inherits the V3 pin map** and builds with `ECHOES_HAS_PSRAM=1`, so the pinout side is ready: button 33/32, latch 4, mask 23, strip 19, mic 25/26/34, cell ADC 39. The current V2 PCB is still an intermediate 32U-N8 with `R12` pulling IO16 up, so **the board, not the software, is the blocker**.

Because V2 is frozen until V3 validates the hardware, this is not an order-time decision: **V3 is the PSRAM test vehicle for this cycle.** When V2 is respun, it needs the N8R2 module, `R12` DNP, and the V3 pin map it already has in `pinout.h`; then the V2 package can be generated from the V3 findings.

**Resolution for this cycle:** keep `ECHOES_HAS_PSRAM=1` as the V2 target, do not order the current V2 PCB, and record V3 as the only physical PSRAM test. Do not re-add a separate V2 pin map.

### C4 — V3's fitted mux and the firmware's 4 A budget disagree (critical for the order)

The V3 BOM fits **`U10` LM66200DRLR**, rated **2.5 A**, and excludes the discrete `Q3/Q4` PMOS path. But the firmware's LED budget is:

```c
#define POWER_DRAIN_MAX_MA 4000   // PMOS: hard device limit
#define LED_BOARD_RESERVE_MA 300
#define LED_STRIP_BUDGET_MA 3700
```

`CAPABILITIES.md` still calls the discrete path the "shipped reference" and gives the LM66200 a 2.5 A ceiling. The two statements cannot both describe the board being ordered.

**Impact:** the static step table happens to keep the strip at 1.3–1.7 A today, so this is not an immediate overcurrent. But the advisory budget, the clamp and the `POWER_DRAIN_MAX_MA` constant can all exceed the fitted mux, and the documentation points at the wrong variant.

**Resolution:** pick the build. If U10 is fitted, clamp to **2.5 A** (and update the constant's comment); if the discrete path is wanted, change the BOM/assembly note to Q3/Q4 and keep 4 A. Do not leave both stories in the tree.

### C5 — The V3 BOM variant lives only in the PCB, not in the schematic (critical for regeneration)

The V3 package is pre-configured for one populate variant:

| Part | PCB BOM/CPL | Schematic `in_bom` | Meaning |
|---|---|---|---|
| `U10` LM66200 | fitted | yes | chosen power mux |
| `Q3`, `Q4` | excluded | yes | discrete mux alternate, not fitted |
| `D1` SS34, `R39` 470R | excluded | yes | USB/discrete-path parts, not fitted in the U10 build |
| `R52`, `R53` | excluded | no | DNP with U10 |
| `U4`, `U5` | excluded | no | MAX98357A module alternates |

The exclusion is encoded as `exclude_from_bom`/`exclude_from_pos_files` attributes on the PCB footprints. A schematic-driven BOM/CPL regeneration can re-add `D1`, `R39`, `Q3` and `Q4` unless the variant is preserved. There is no assembly note in the package that says which variant was intended.

**Impact:** a future regeneration can silently produce a different board than the one that was reviewed.

**Resolution:** encode the variant in the project/schematic (DNP or a variant), or freeze the current `production/` package and add an explicit "populate U10; DNP Q3/Q4/D1/R39/R52/R53" note. This is the same class of problem as the old `D8`/`BT3` schematic symbols.

### C6 — The V3 module is N8R2 but the footprint is still named UE (order blocker)

`U2`'s value is `ESP32-WROOM-32-N8R2`; its footprint is `PCM_Espressif:ESP32-WROOM-32UE`, and the BOM's footprint column says `ESP32-WROOM-32UE`. The production review (P3/Q1) already records this. The land pattern is said to suit the PCB-antenna N8R2, so this is a naming/ordering problem rather than a layout one.

**Impact:** an assembler reading the footprint column can source the u.FL variant or reject the line.

**Resolution:** rename the footprint (or add a distinct N8R2 footprint) and regenerate the BOM/CPL.

### C7 — V3 ADC scaling is fixed in code; bench verification still pending

The board's rail divider is `VCC → R32 220k → R33 220k → ADC1_0 → R46 100k → GND`, i.e. **0.1852 × V**. The cell divider is the same shape on `+BATT`, so both are 0.1852. The pre-fix code did:

```c
adcVoltage = 4 * esp_adc_cal_raw_to_voltage(adcReading, &adc_cal);
```

`× 4` assumed a **0.25** divider, so V3 read ~3.11 V at a 4.2 V rail. The code now uses `ADC_RAIL_SCALE`/`ADC_CELL_SCALE`: **4.0** on V1, **5.4** on V2/V3:

```c
adcVoltage = (uint32_t)(ADC_RAIL_SCALE * esp_adc_cal_raw_to_voltage(adcReading, &adc_cal));
```

The cell channel is sampled when `adc_cell` is defined.

Still open: the firmware configures `ADC_ATTEN_DB_12` while the docs' contract says 2.5 dB, and the two docs still print the cell divider as `100k + 220k + 100k ⇒ 0.238`. Those are documentation/calibration mismatches, not the old `×4` bug.

**Impact:** the code-side flat-battery behavior is fixed; the first V3 boot still needs a meter check against `adcVoltage` before trusting the gauge.

### C8 — Most V3-specific peripherals are pins, not features (critical for V3 scope)

`pinout.h` declares the V3-only signals as scaffolding; they are not implemented or tested yet:

| V3 hardware | Pin / define | Firmware use |
|---|---|---|
| Second touch input | `button2` = IO32 | **none** — `buttons.h` knows only PROG and EXT; V3 feature |
| Power-source flag | `pwr_src` = IO35 | **none** — scaffolding only; `ST` semantics documented in C22 |
| Cell ADC | `adc_cell` = IO39 | sampled in `readings.h` on V2/V3; gauge/cutoff still consume the rail |
| Second LED channel | `Strip_output` = IO19 | **none** — only `Mask_output` (IO23) is driven; V3 feature |
| Microphone | `MIC_SCK/WS/SD` 25/26/34 | `record_audio_i2s.h` scaffold exists, but it is not wired or tested |
| Charge-state inference | — | **not implemented** |

This is not a small omission: the V3 product description (two LED channels, charge inference, second touch, cell gauge) is currently a schematic, a pin header and a few scaffolding files, not a firmware feature set. [`two-button-ui.md`](../../../Firmware/echoes_of_termina/docs/two-button-ui.md) §13.8 already admits the second output has never been driven.

**Impact:** a V3 board flashed with today's firmware will light the mask chain, play audio and read the rail (now scaled correctly), but will ignore the strip port, the second touch, `PWR_SRC` and the cell value.

**Resolution:** leave the scaffolding in place for the V3 return; implement and test each feature before describing it as working. `record_audio_i2s.h` is part of that set, not dead code.

### C9 — IRAM headroom is too small for new V3 features (critical for scheduling)

`platformio.ini`'s IRAM guard says the V2/V3 images run with about **220 bytes** of the 128 KB IRAM limit free (2026-11-27), and the guard fails below 128 B, warns below 1 KB. The V1/N4 images keep about 5 KB.

**Impact:** the V3 work above (ADC, second strip, second touch, charge inference, mic) will not fit without either reclaiming IRAM or moving code to flash. A build that overflows is a hard stop, not a tuning issue.

**Resolution:** treat IRAM as a first-class budget in the V3 plan; measure after each feature; prefer flash-resident code and PSRAM for data. The guard is already there to catch it.

### C10 — The README's Wi-Fi section describes WiFiManager, which was removed (high)

`README.md` says the board "joins a network (WiFiManager captive portal)". The code has no WiFiManager; `net_manager.h`/`net_api.h` own the radio: AP from boot, two saved-network slots, polled station attempt, AP remains on failure. The README's portal description (mDNS, port 80, file/volume/firmware) is broadly right, but the provisioning story is wrong.

**Impact:** user-facing setup instructions are wrong; support will look for a captive portal that does not exist.

**Resolution:** rewrite the firmware/network section around AP-first, `192.168.4.1`, `Echoes`/`abcd1234`, saved slots and the non-blocking console.

### C11 — The README's gesture map is the pre-v3 desk map (high)

`README.md` lines 133–204 describe the two-button interface, PROG play/pause, EXT volume ramps and double-click animation cycling. The shipped code is the single-input wall map: TOUCH1 carries click/hold/double/triple/4 s, PROG is service-only, volume has no gesture, and double cycles lights. `two-button-ui.md` and `button-operating-summary.md` both carry historical banners saying exactly this.

**Impact:** the README teaches a control scheme the device no longer implements.

**Resolution:** replace the gesture section with a summary of `gesture-map-v3.md` §4, and link the old notes as historical measurement references only.

### C12 — The README's build table and version are stale (high)

| Claim | Reality |
|---|---|
| `marajoara-v3-bench` environment | **No such `[env:...]` exists** in `platformio.ini`; only a comment refers to it |
| Status `v0.8.0 pre-release` | Firmware is `0.9.0-pre`, build **51**; `dist/` only contains `v0.8.0-pre` |
| `echoes-v2` PSRAM | The env now sets `ECHOES_HAS_PSRAM=1` (V2 target); the current PCB is still 32U-N8 and must be respun. V2 is frozen. |
| `V1/V2 module` | V1 is N8 (no PSRAM); V2 target is N8R2, current PCB 32U-N8 |

**Impact:** the documented benchmark/upload command fails; release notes and artifacts do not match the code.

**Resolution:** remove or add the bench env; bump the README status; either cut a 0.9.0-pre artifact or label the tree as unreleased. Align the module column with C2.

### C13 — The V3 production review is partly superseded (high)

`Production review.md` was a strong document on 2026-11-19, but several sections are now wrong:

| Section | Says | Current tree |
|---|---|---|
| §3.2 | `pinout.h` is stale: button 19, latch 32, LED 23 | **Fixed 2026-11-21**: button 33, latch 4, mask 23, strip 19, button2 32, `pwr_src` 35, `adc_cell` 39 |
| §9 firmware checklist | "`pinout.h`: button 33, latch 4…" unchecked | Done |
| §5 S1 / Q8 | `D8`/`BT3` still schematic symbols | Removed from schematic and PCB |
| §7 | BOM 40 lines; generated 2026-11-19; 5 unsourced | 37 part lines; generated 2026-11-20 23:32; different LCSC gaps |
| §11 P1/P2/P4 | R39 field `C`, R1 field `1`, six unsourced rows | R39/R1 now excluded/NA; U10/TF1/Q6/Q7 sourced; missing set changed |

**Impact:** anyone following §3.2 will "fix" a pinout that is now correct; anyone following §7/§11 will chase sourcing problems that no longer exist and miss the ones that do.

**Resolution:** refresh the review, or add a prominent "superseded by 2026-11-21 pinout and 2026-11-20 BOM" banner. Do not delete the historical measurement sections.

### C14 — `CAPABILITIES.md` has three substantive conflicts (high)

| Item | `CAPABILITIES.md` | Board / code |
|---|---|---|
| Mic BCLK / WS | §5: BCLK IO26, WS IO25 | Board: BCLK **IO25**, WS **IO26**; `pinout.h` matches the board |
| Primary touch | §9: Touch A (primary, +BATT) = **IO32** | Board: TOUCH1 (+BATT) → R13 → `Button_GPIO` = **IO33**; TOUCH2 (3.3 V) → `Button2_GPIO` = IO32 |
| Current budget | §7/§12: 1600 mA default / 2000 mA cap; 2.5 A mux / 3.6 A discrete | Firmware: `POWER_DRAIN_MAX_MA 4000`; BOM: U10 2.5 A |

Two smaller ones: §5 says `R47` pulls the mic L/R high; the board uses **`R37` 10 k** (`R47` is the cell divider's lower leg). §8 says the cell divider is 0.238; the board gives 0.1852 (C7).

**Impact:** wiring the touch modules from §9 puts the +BATT module on the wrong pin; the mic pair is reversed; the current ceiling is wrong for the fitted mux.

**Resolution:** one correction pass against the board/netlist, then re-render the PDF.

### C15 — Build and GPIO drift in the firmware docs (medium)

| Document | Drift |
|---|---|
| `gesture-map-v3.md` | Status says build 38; `platformio.ini` is build 51; §10 already records fixes through build 42 |
| `two-button-ui.md` §13.8 | "second chain on GPIO33" — that was the interim V2 PCB; the target V2/V3 strip is **IO19** |
| `button-operating-summary.md` §1 | "EXT GPIO4 (Echoes V1) / GPIO19 (Marajoara V3)" — GPIO4 is the **fabricated V1**, correct; V3 is **IO33** (IO19 is the target V2/V3 strip). Only the V3 part is wrong. |
| `platformio.ini` header | The old "only V1 N4/N8, ignore V2/N16" text is gone; the file now lists the four-board matrix. N16 is removed. |
| `platformio.ini` `marajoara-v3` comment | "Its I2S lives on GPIO18/25/26/34" — speaker is **13/27/18**, mic is **25/26/34** |

The historical banners on the two-button docs are good; the stale details underneath still mislead.

### C16 — OTA is compiled but not hardware-tested, and the console has no authentication (high for retail)

`firmware-update.md` says the flow is a scaffold: all five environments compile, but only the N8R2 flow is the target of the next bench pass. The SD drop-in and ArduinoOTA paths have not been through a power-cut, wrong-image or truncated-image test on hardware.

Security is weaker than the product implies:

- The AP is WPA2, but the password is a shared default (`abcd1234`), not per-device.
- There is no login/token on the console; anyone on the LAN can stage firmware, delete files or reboot.
- SHA-256 is integrity, not a signature; the browser trusts the manifest host.
- `CAPABILITIES.md` §12.9 promises a low-voltage refusal and a post-update health check; neither is visible in the SD update path (`components/SDCARD/setup.h`).

**Impact:** a retail mask can be bricked or reconfigured by anyone on the network; a weak cell can be flashed.

**Resolution:** per-device token/PIN for mutating APIs, per-device AP password, signed manifest, low-voltage gate, and the five hardware tests in `firmware-update.md` §9.

### C17 — The authored shows are empty, and the exporter is the likely cause (high for the demo)

`gesture-map-v3.md` §10.19 records that `lost_woods.echoes`, `wisdom.echoes`, `Storms.echoes` and `Bagpipe_dance.echoes` all parse as `0 commands, 0 track header(s)`, so the mask runs dark for the whole track. Four unrelated tracks failing identically point at the writer/exporter, not the material.

**Impact:** the mask's headline feature — a lightshow synced to a song — does not demo from these files.

**Resolution:** reproduce the export in the desktop editor, inspect the written file, add a non-empty-command check to the exporter, and make the existing `[SHOW] Lightshow load failed` line visible to the user; regenerate the four shows.

### C18 — The README's card-socket claim is not supported by the files (medium)

The README says the mask boards use a hinged socket and Echoes V2 uses a spring-loaded tray. All three boards use the same `TF-SMD_TF-CARD-XG8P-H1.5` footprint/value (`microSD tray`). Either the distinction is in the physical part but not in the footprint name, or the README is stale.

**Impact:** mechanical/BOM expectations and the "swap the card without fingernails" story.

**Resolution:** confirm the physical part and either correct the README or rename/annotate the footprint.

### C19 — V1/V2 production outputs lag the boards (high)

- **V1 `production/` is dated 2026-08-28**, and its netlist still describes the historical 19/23/32 plan. It predates the fabricated 4/13/25 revert; regenerate it before using it as the V1 reference.
- **V2 `production/` is empty.** The PCB exists (2026-11-12), but V2 is frozen by decision; this is only a problem if V2 is resumed.
- **V3 `production/` is from the same save window** (BOM 2026-11-20 23:32:53, PCB 23:32:58) but has the variant/revision gaps in Appendix B; re-export to include the last board save.

### C20 — Several design notes are historical but still read as live (medium)

| Note | Why it is stale |
|---|---|
| `telemetry-logging.md` | Written before the v3 work; calls WiFiManager a "live blocker" and patches it into the design. WiFiManager is gone. |
| `wifi-console-evaluation.md` | §9 describes an **open** AP; the current AP is WPA2 `Echoes`/`abcd1234`. §2.4 says Wi-Fi and playback cannot coexist; the code keeps Wi-Fi up for ≤56 LEDs. |
| `webradio-memory-review.md` | A measurement record from the pre-vendored-library era; useful history, not current guidance. |
| `PINOUT.md` | Written before routing; superseded by `Production review.md` §2–§3. |
| `notes-2026-11-17-review.md`, `notes-2026-11-18-layout.md` | Historical snapshots; correct as snapshots, wrong as current state. |

`Docs/README.md` already labels several of these historical. The root README does not.

### C21 — V3 has no revision string and the generated PDFs are flagged stale (medium)

- The V3 PCB title block still says `2026-08-28` and there is no revision; the production review notes the gerbers say `rev?`.
- `Docs/README.md` says `Marajoara_V3-hardware-capabilities.pdf` and `Marajoara_V3-production-review.pdf` predate the 2026-11-20 edits and need re-rendering, even though the files are timestamped 2026-11-21 01:18.

**Impact:** traceability for the first manufactured batch; the PDFs and Markdown can disagree.

**Resolution:** set a revision (e.g. `V3.0` or `V3-A`), regenerate production and PDFs, and record the hash of the package that was ordered.

### C22 — `PWR_SRC` and the mic channel-select docs disagree (medium)

- `PWR_SRC` is IO35, but the U10 source flag and the `R52/R53` divider are mutually exclusive populate options. The BOM excludes `R52/R53` for U10; `CAPABILITIES.md` §15 F14 describes the opposite failure. Firmware does not read `PWR_SRC` at all.
- **LM66200 `ST` is not a PGOOD.** Per the datasheet, `ST` (pin 8) is open-drain: high when VIN1 is used, low when VIN2 is used, and **low during a fault regardless of channel**. On this board VIN1 = `VUSB`, VIN2 = `V_EN` (battery), so with U10 fitted `PWR_SRC` is high on USB, low on battery or fault. Without U10, the `R52/R53` divider gives high = USB present, low = no USB. It is a source indicator, not a health flag.
- The mic L/R is pulled up by **`R37` 10 k** to 3.3 V; `JP3` bridges to GND. `CAPABILITIES.md` says `R47`. `JP3` open = right slot.

**Impact:** charge-state inference is unimplementable until the `PWR_SRC` matrix is settled; the mic channel is a silent-failure trap.

### C23 — The USB charge port is the weak link on both boards (medium/high)

Owner notes, 2026-11-28:

| Board | USB-power behaviour |
|---|---|
| **V1** | USB can power the system while the battery also feeds the LED strip/system; the speakers are unrestricted. A low-power USB port therefore sees the charger plus LED/audio peaks. |
| **V3** | The power mux forces the whole load onto the USB rail while charging. A weak USB port can sag enough to brown the board out. |

Both cases still charge and operate from a **1 A** source, but power-limited: expect LED brightness and/or audio peaks to be curtailed. A **5 V / 3 A** supply is the recommended bench and wall supply. This is a source/current-budget issue, not a firmware bug, but it belongs in the bring-up matrix:

- measure `VUSB` and `VCC` while charging with 1 A, 2 A and 3 A supplies;
- confirm the USB-present LED cap / rail guard actually engages before brownout;
- do not treat “it charged from a laptop port” as a validated power case.

---

## 4. Open issues

Priority is about what blocks the next milestone, not about how interesting the work is.

| ID | Priority | Area | Issue | Next action | Blocks |
|---|---|---|---|---|---|
| **H1** | P0 | V3 order | Module footprint UE vs N8R2; BOM variant only in PCB; five LCSC gaps; no revision; fiducial cut-outs; silk clips; CPL Y-axis; U8 back-side THT | Freeze the package; fix the field work in Appendix B | V3 manufacture |
| **H2** | P2 (deferred) | V2/PSRAM | V2 is not a PSRAM board as drawn; development suspended until V3 validates | Record V3-only for this cycle; revisit in the V2 correction pass | Nothing this cycle |
| **H3** | — | V1 | **Resolved 2026-11-28:** fabricated board, current KiCad and `ECHOES_V1` agree (4/13/25/27/26); the 19/23/32 edit was reverted | Keep the historical respin map out of `ECHOES_V1`; V1 N4/N8 share the fabricated map | — |
| **H4** | P1 | V3 firmware | Per-board ADC scale is in code; 12 dB vs 2.5 dB and the cell-divider docs still disagree; cell value not yet consumed by gauge/cutoff | Verify with a meter; fix docs; wire cell into the gauge | V3 first boot |
| **H5** | P0 | V3 firmware | `button2`, `pwr_src`, `adc_cell`, `Strip_output` are pins, not features | Implement or scope out; add to test plan | V3 feature set |
| **H6** | P0 | V3 firmware | IRAM ~220 B free; new features will overflow | Budget/refactor; measure each build | V3 feature set |
| **H7** | P1 | V3 power | Fitted U10 2.5 A vs firmware 4 A budget | Pick variant; clamp 2.5 A or fit discrete | V3 order, LED budget |
| **H8** | P1 | V3 mic | No capture path; BCLK/WS doc swap; JP3 right slot; V1 mic untested and memory-bound | Implement I²S1 capture; verify channel; treat V1 mic as a memory experiment | Mic feature |
| **H9** | P1 | V3 rail guard | No LED rail-feedback trim; 3100 mV low-rail vs 3700/3800 mV contract | Adopt C3-style 10 Hz trim or update contract | Brightness headroom |
| **H10** | P1 | OTA/auth | Update untested; no auth; shared AP password; SHA not signature | Token/PIN, AP password, low-voltage gate, bench tests | Retail |
| **H11** | P1 | Show content | Four authored `.echoes` parse empty | Fix exporter; regenerate; add non-empty check | Demo |
| **H12** | P2 (deferred) | V2 layout | V2 `production/` empty; `VCC` 0.4 mm vs V3 0.8/0.65 | Correct after V3 validates; do not order now | V2 release (3–5 months) |
| **H13** | P1 | V1 production | V1 outputs Aug 28, older than the board/schematic; V2 none | Regenerate V1 after H3; V2 later | V1 reproducibility |
| **H14** | P2 | Docs | README WiFiManager/two-button/version/build table/API | Rewrite from this document | User docs |
| **H15** | P2 | Docs | `Production review.md` §3.2/§5/§7/§11 stale | Refresh or banner | Engineering decisions |
| **H16** | P2 | Docs | `CAPABILITIES.md` mic/touch/current/R37/cell ratio | Correction pass; re-render PDF | Wiring, gauge |
| **H17** | P2 | Docs | Gesture docs build 38 / GPIO33 / V3 GPIO19 / platformio comments | Fix details | Onboarding |
| **H18** | P2 | Build | `marajoara-v3-bench` documented but missing; dist only 0.8.0 | Add env or remove claim; cut 0.9.0-pre | Build/release |
| **H19** | P2 | Mechanical | V3 mic port clearance; DF13 harness; stand STL; socket claim | Confirm with shell/port boards | Enclosure |
| **H20** | P2 | Test | No V3 test matrix executed; no sleep-current measurement; RTC drift open | Write/execute bring-up matrix | V3 sign-off |
| **H21** | P3 | Docs | `telemetry-logging`, `wifi-console-evaluation`, `webradio-memory-review` read as live | Archive/annotate | Onboarding |

---

## 5. What is already defined to be fixed in the following month

The tree already contains most of the plan. This section consolidates it into a sequence that can run while the PCBs are in transit. Where a block cites a source document, the work is already defined there; items marked **[new]** are this evaluation's recommendation.

### 5.1 Week 1 — decide, freeze, and stop the documentation bleeding

**Hardware V3 — order package** *(defined in `Production review.md` §9/§11; updated status in Appendix B)*

- [ ] Choose the power variant: `U10` + DNP `Q3/Q4/D1/R39/R52/R53`, **or** `Q3/Q4` + DNP `U10` + fit `R52/R53`. Make the BOM, CPL, schematic and firmware budget agree (C4/C5).
- [ ] Rename the `U2` footprint from `ESP32-WROOM-32UE` to the N8R2 land pattern, or add a distinct N8R2 footprint (C6).
- [ ] Set a revision string in the project/title block; regenerate the gerbers (C21).
- [ ] Add LCSC codes or a hand-place column for `J5`, `S1–S10`, `TOUCH1/2`, `U8`, `R1`; decide `R1` (delete or document the cut) (H1).
- [ ] Add the fiducial pour cut-outs and confirm the three positions with the mask shell (H1).
- [ ] Resolve the two silk clips (move or accept) and the `positions.csv` Y-axis convention (H1).
- [ ] Add the assembly note: U10 fitted, U6/U7 fitted, U8 hand-solder on the back, DF13 harness pinout, JP1/JP2 gain, JP3 channel.
- [ ] Confirm the mask shell leaves the mic port clear (H19).
- [ ] Re-render the two V3 PDFs and update `Docs/README.md` (C21).

**Hardware V1 — fabricated board unchanged; pin block matches it** *(done 2026-11-28)*

- [x] Treat the **fabricated** V1 as authoritative: button 4, latch 13, `Mask_output` 25, mic BCLK/WS 27/26 (C1).
- [x] `ECHOES_V1` matches those pins; the current KiCad V1 files were reverted to the same map. The historical 19/23/32 edit is not in the files; do not reintroduce it.
- [ ] Re-test the fabricated V1 build's button, latch and mask output; do not claim the mic until it is wired/probed and the memory question is answered.
- [ ] Test V1 standby: `PINOUT_LATCH_RTC=1`; confirm IO13 stays high through light sleep and the board survives the 10 s timer wake.
- [ ] Regenerate the V1 `production/` package; the current one predates the revert to 4/13/25 and should not be used as the V1 reference.

**V2 / PSRAM sequencing** *(new, informed by C2/C3)*

- [ ] Record **V3 = the PSRAM validation vehicle for this cycle**; V2 is frozen until the V3 findings are in.
- [ ] V2's software target is already set (`ECHOES_HAS_PSRAM=1`, V3 pin map). Do not change the module, `R12`, flags or production files until the respin; revisit in the V2 correction pass (3–5 months).
- [ ] When V2 resumes, the software side is already decided: it inherits the V3 pin map and keeps `ECHOES_HAS_PSRAM=1`. The respin still needs the N8R2 module and `R12` DNP, then a new production package.

### 5.2 Week 2 — V3 firmware scaffolding (V2 stays frozen)

**V2 is deliberately out of scope this month.** The owner's sequence is V3 validation first, V2 correction from those findings, release in 3–5 months. Do not widen V2 copper, regenerate its package, order it, or spend a build on it now. Record V3 findings in a form that transfers to the V2 pass (rail resistance, mux behaviour, touch roles, strip timing, mic memory).

**Firmware V3 support, before the board arrives** *(defined in `Production review.md` §9 and `gesture-map-v3.md` §10; [new] for the ADC/peripheral detail)*

- [ ] Verify the ADC scales with a meter: V1 `ADC_RAIL_SCALE=4.0`; V2/V3 rail/cell `5.4`; decide 12 dB vs the docs' 2.5 dB (C7).
- [ ] Read the cell channel (`adc_cell` IO39) and use it for the gauge/cutoff; keep the rail channel for the under-load guard (C7/C8).
- [ ] Read `PWR_SRC` (IO35) and implement charge-state inference, or state that it is not implemented (C8/C22).
- [ ] Wire the second touch (`button2` IO32) into `buttons.h` as a second input, or explicitly reserve it (C8).
- [ ] Drive the second LED channel (`Strip_output` IO19) as an independent chain, with the existing brightness ceiling per chain (C8).
- [ ] Add the V3 PSRAM test: `testSPIRAM`, heap census, `ps_malloc`/`heap_caps` probe, then the three IDF levers (BSS external, `TRY_ALLOCATE_WIFI_LWIP`, 80 MHz) one at a time (H2/H5).
- [ ] Keep the IRAM guard green; record the headroom after each change (C9).
- [ ] Update `platformio.ini` comments (I²S pins, V2/V3 status) (C15).

### 5.3 Week 3 — product hardening before the boards land

**Microphone** *(defined in `Production review.md` §4; [new] for the capture path)*

- [ ] I²S1 capture: 32-bit slots, stereo, `I2S_COMM_FORMAT_STAND_I2S`, ≤48 kHz, right slot with `JP3` open.
- [ ] Measure noise floor and gain; verify the channel with a known-left source.
- [ ] Decide ducking/AEC or shell gasket; a mic that hears the speakers is worse than no mic.

**Rail guard / brightness** *(defined in `power-characterisation-v1-plan.md` §9.3; [new] for the schedule)*

- [ ] Adopt the C3-style 10 Hz rail-feedback trim (frame scaling, not stored brightness) **or** update `CAPABILITIES.md` §12 to the real 3100/3500 mV behaviour.
- [ ] Keep the static step table until the trim exists; do not raise it to the 4 A device limit.
- [ ] Close the open bench rows: audio-only, cell below 3.9 V, USB vs battery, current shunt.

**Console and updates** *(defined in `firmware-update.md` §10 and `wifi-console-evaluation.md` §9)*

- [ ] Per-device token/PIN for mutating APIs; per-device AP password; Origin/CSRF check; rate limit.
- [ ] Signed manifest (or pinned key); low-voltage refusal; post-update health check/rollback.
- [ ] Run the five hardware tests in `firmware-update.md` §9 on N8R2.

**Show content** *(defined in `gesture-map-v3.md` §10.19; [new] for the fix)*

- [ ] Reproduce the empty export in the desktop editor; add a "no commands" guard and a "track has commands" test.
- [ ] Regenerate `lost_woods`, `wisdom`, `Storms`, `Bagpipe_dance`; verify on the device with the show decoder.
- [ ] Keep the firmware's load failure loud (`[SHOW] Lightshow load failed`) rather than silently dark.

### 5.4 Week 4 / on arrival — V3 bring-up (V2 deferred)

**V3 day 1 — power and pins**

- [ ] Flash `marajoara-v3` over UART; confirm `[PINOUT] Marajoara V3 — PSRAM enabled`, `spiram free ~2048 KB`.
- [ ] Measure the rail at the battery and at the far end of the mask; compare with the divider calculation **before trusting `adcVoltage`** (C7).
- [ ] Confirm the latch on IO4 holds through reset and that the board survives a deliberate restart.
- [ ] Confirm TOUCH1 (IO33) and TOUCH2 (IO32) levels; confirm `PWR_SRC` (IO35).
- [ ] Drive the mask chain (IO23) and the strip (IO19) separately; measure frame time with both.

**V3 day 2 — audio, card, mic, charge**

- [ ] Bluetooth A2DP and SD playback; check the MAX98357A left/right straps.
- [ ] Mic capture (if implemented): right slot, noise floor, gain, speaker bleed.
- [ ] Charge-state inference: USB vs battery, `PWR_SRC`, rail/cell ADC; confirm the divider ratios.
- [ ] Rail-sag stress run at 28 and 144 pixels; record `R_fit`, `V_min`, reset reason.
- [ ] Long standby/off-state current; RTC drift over a day.

**V2 — freeze, and write down what it will need**

- [ ] Do not bring up or order V2 in this cycle. Its errors were only partially patched and the form factor work moved to V3.
- [ ] Capture the V3 findings that change V2: rail resistance/copper width, U10 vs discrete path, touch roles, strip timing, mic memory, PSRAM decision.
- [ ] When V2 resumes, its software already inherits the V3 pin map; respin the V1 form factor with the V3 findings. Do not reintroduce the interim V2 pins (strip 33, button 19, latch 32).

### 5.5 Acceptance criteria for the month

| Area | Done when |
|---|---|
| V3 order package | BOM/CPL/schematic agree on one variant; every line sourced or hand-place; revision set; gerbers regenerated; `production/` hash recorded |
| V1 truth | `ECHOES_V1` matches the fabricated board (4/13/25/27/26); V1 production regenerated with that note; button/latch/mask re-tested; standby refusal in place |
| V2 sequence | V2 is frozen, not ordered, and the V3 findings it will need are recorded for the later correction pass |
| V3 firmware | Rail ADC reads a known 4.2 V as 4.2 V ±2 %; cell channel reads; `button2`/`PWR_SRC`/`Strip_output` either work or are explicitly out of scope; IRAM guard green |
| PSRAM | V3 reports the full 2 MB and survives a 10-minute audio/PSRAM soak; the three IDF levers measured one at a time. V2 deferred. |
| Product | Console has a per-device credential; OTA passes the five tests; four authored shows have commands; mic measured or explicitly deferred |
| Docs | README no longer contradicts the code; `Production review.md` and `CAPABILITIES.md` match the 2026-11-21 pinout and 2026-11-20 BOM; historical notes are bannered |

---

## 6. Decisions needed from the owner

These cannot be resolved from the files; each one changes what gets built.

| # | Decision | Options | Recommendation | Why now |
|---|---|---|---|---|
| D2 | What happens to V2 now? | (a) freeze until V3 validates, then correct from findings; (b) finish it in parallel | (a) — matches the owner's sequencing and avoids a second moving target | V2/V3 release is 3–5 months out; V3 is the validation vehicle |
| D3 | Which V3 power path ships? | (a) U10 LM66200 2.5 A, (b) discrete Q3/Q4 (4 A device, ~3.6 A continuous) | (a) for the protection/soft-start, with a 2.5 A firmware cap | BOM, firmware budget and docs must agree |
| D4 | Is the primary touch IO33 or IO32? | Board says IO33 (+BATT); `CAPABILITIES.md` says IO32 | **IO33**; fix `CAPABILITIES.md` | Wrong wiring can put 4.2 V on the 3.3 V module |
| D5 | Is the mic a V3 launch feature? | (a) launch, (b) post-launch | (b) if the wall UI is the priority; the mic is unbuilt | It is the largest unproven analog block |
| D6 | Is the console for end users or the bench? | (a) end-user, needs auth, (b) bench only | (a) for a retail mask; auth is not optional | Firmware update endpoints are open today |
| D7 | Who owns the `.echoes` exporter? | desktop editor / firmware / content | Desktop editor, with a firmware load guard | The demo currently runs dark |
| D8 | Is V3 ordered now or after the paperwork? | (a) now, (b) after H1 | (b) — the board is ready, the package is not | A wrong BOM is expensive to fix after assembly |

---

## 7. What not to do

- **Do not order the V3 package as it stands.** The board is DRC-clean; the BOM/CPL variant, module name, revision and LCSC gaps are not.
- **Do not flash a V3 with today's ADC scaling** and conclude the battery is flat. Fix C7 first.
- **Do not raise the LED table to the 4 A device limit** while the BOM fits a 2.5 A mux. The step table is the rail ceiling; the budget is the device ceiling.
- **Do not reintroduce the historical 19/23/32 layout.** The fabricated board, current KiCad and `ECHOES_V1` are 4/13/25/27/26 (C1).
- **Do not assume V1 cannot sleep.** IO13 is RTC-capable and `PINOUT_LATCH_RTC=1`; V1 uses the same latch-hold path as V2/V3. Verify it on the bench before relying on it.
- **Do not give V2 a separate pinout.** It inherits the V3 map; only the V2 PCB needs the respin (N8R2, `R12` DNP).
- **Do not spend this cycle on V2 hardware.** V3 validates first; V2 is corrected from those findings.
- **Do not "fix" `pinout.h` from `Production review.md` §3.2.** That section is stale; the V3 block is already correct.
- **Do not reintroduce WiFiManager.** The AP-first `net_manager` is what removed the boot-blocking portal.
- **Do not use the two-button map for the wall product.** It is historical; the current map is `gesture-map-v3.md` §4.
- **Do not promise PSRAM on V2 as drawn.** V3 is the PSRAM vehicle this cycle; V2 is deferred.
- **Do not call the microphone tested.** It has no capture path and no measurements, and V1's memory budget is unresolved.
- **Do not call the V3 firmware complete.** Most V3-only peripherals are still pin definitions.
- **Do not add another 8 MB environment without updating the IRAM guard.** The V2/V3 images have ~220 B of headroom.

---

## Appendix A — Pinout matrix

`Board` = `*.kicad_pcb` / schematic netlist; `FW` = `src/shared/pinout.h`. Bold marks a disagreement.

| Signal | V1 fabricated + current KiCad + FW | Historical 19/23/32 plan | V2 target + FW | V3 board + FW |
|---|---|---|---|---|
| Speaker DOUT / BCLK / LRC | 16 / 17 / 18 | 16 / 17 / 18 | 13 / 27 / 18 | 13 / 27 / 18 |
| Mic BCLK / WS / SD | **27 / 26** / 34 | **26 / 25** / 34 | 25 / 26 / 34 | 25 / 26 / 34 |
| microSD CLK / CMD / D0 | 14 / 15 / 2 | 14 / 15 / 2 | 14 / 15 / 2 | 14 / 15 / 2 |
| LED — mask chain | **25** | **32** | 23 | 23 |
| LED — strip port | — | **32** | 19 | 19 |
| External button / TOUCH1 | **4** | **19** | 33 | 33 |
| Second button / TOUCH2 | — | — | 32 | 32 |
| Power latch | **13** | **23** | 4 | 4 |
| Rail ADC | 36 | 36 | 36 | 36 |
| Cell ADC | — | — | 39 | 39 |
| `PWR_SRC` | — | — | 35 | 35 |
| I²C SDA / SCL | 21 / 22 | 21 / 22 | 21 / 22 | 21 / 22 |
| Reserved / PSRAM | IO16/17 used by I²S | IO16/17 used by I²S | IO16/17 free (current PCB pulls IO16 up) | IO16/17 open |

Notes:

- The **fabricated V1**, current KiCad V1 files and `ECHOES_V1` agree: button 4, latch 13, `Mask_output` 25, mic 27/26. The 19/23/32 column is a historical plan that was reverted and is not in the current files (C1).
- V2 now inherits the V3 pin map; the current V2 PCB is the older 32U-N8/interim wiring and must be respun.
- V2/V3 both define `Mask_output` and `Strip_output`; the firmware only drives `Mask_output`, not `Strip_output`.
- V3's board and firmware agree on every row. The disagreements are in `CAPABILITIES.md` (mic pair, touch role), not in the files.

## Appendix B — V3 production deltas (what "ready to manufacture" still needs)

| # | Item | Current file | Action |
|---|---|---|---|
| B1 | `U2` footprint vs value | Footprint `PCM_Espressif:ESP32-WROOM-32UE`, value `ESP32-WROOM-32-N8R2`, BOM footprint `ESP32-WROOM-32UE` | Rename footprint or add N8R2 footprint; regenerate BOM/CPL |
| B2 | Power variant | BOM fits `U10` LM66200; excludes `Q3/Q4`, `D1`, `R39`, `R52/R53`; schematic still `in_bom=yes` for `D1/R39/Q3/Q4` | Encode the variant or freeze the package + assembly note |
| B3 | Current budget | Firmware 4000 mA; U10 2500 mA | Clamp to 2500 mA or fit the discrete path |
| B4 | LCSC gaps | `J5` blank; `S1–S10`, `TOUCH1/2`, `U8`, `R1` = `NA` | Source or hand-place column; decide `R1` |
| B5 | Revision | No revision; title block `2026-08-28`; the review recorded `rev?` in the gerbers | Set `V3.0`/`V3-A`; regenerate |
| B6 | Fiducials | Present on PCB, excluded from BOM/CPL; no pour cut-outs in the review | Add ≥4 mm mask/copper keep-out; confirm positions |
| B7 | `U8` assembly | Bottom-side through-hole INMP441 | Hand-solder note or two-sided assembly |
| B8 | CPL Y-axis | `positions.csv` uses KiCad down-positive Y | Negate Y or use the fab plugin; check rotations |
| B9 | Silk | Two silk clips | Move or accept |
| B10 | DF13 harness | 5 mask-strip ports (plus PORT1/PORT2), VCC/DIN/DOUT/GND | Confirm against the breakout boards |
| B11 | Mic port | No shell cut-out verified | Confirm with the mask shell |
| B12 | `R1` | 0 Ω, pads unconnected, BOM `NA` | Delete or document the cut |
| B13 | PDFs | Flagged stale by `Docs/README.md` | Re-render after the corrections |
| B14 | Export timestamps | `bom.csv` 23:32:53, PCB 23:32:58 | Re-export after the last board save; record the ordered package hash |

The board itself is done: 155 footprints, 758 tracks, 185 vias, 0 unconnected reported, `VCC` at 0.65/0.8 mm, `+BATT` at 0.8 mm. The blockers are field work, not layout.

## Appendix C — Build matrix

| Environment | Board profile | Flash | PSRAM | OTA | Hardware status |
|---|---|---|---|---|---|
| `echoes-v1` | `esp32-n8` | 8 MB | Off | Yes | V1 PCB N8; `ECHOES_V1` matches the layout; RTC latch-hold path enabled |
| `echoes-v1-n4` | `esp32-n4` | 4 MB | Off | No | V1 PCB N4; same map; UART only |
| `echoes-v2` | `esp32-n8r2` | 8 MB | **On** (target) | Yes | Frozen; not built; current PCB is 32U-N8, target is N8R2/V3 pins |
| `marajoara-v3` | `esp32-n8r2` | 8 MB | **On** | Yes | Not built; the V3 target |
| `marajoara-v3-bench` | — | — | — | — | **Documented but no env exists** |

All four existing environments compiled at build 20 per `firmware-update.md` §9; build 51 has not been re-verified in this pass. The V2/V3 images are the ones with ~220 B of IRAM headroom.

## Appendix D — First V3 boot checklist

1. Build: `pio run -e marajoara-v3`; confirm the IRAM guard reports headroom.
2. Flash over UART (the V3 USB-C is serial only, not a card/data bridge; `PROG` + `RESET` if needed).
3. Serial: `[PINOUT] Marajoara V3 — PSRAM enabled`; `spiram free` near 2048 KB.
4. **Before trusting the battery:** measure `VCC` with a meter and compare with `adcVoltage`. If 4.2 V reads ~3.1 V, stop — C7.
5. Touch: IO33 (TOUCH1) and IO32 (TOUCH2); `PWR_SRC` IO35.
6. Latch: IO4 holds through a deliberate reset; the board does not power off when the touch releases.
7. LEDs: mask on IO23, strip on IO19 (if `Strip_output` is implemented); measure both frame times.
8. Audio: Bluetooth A2DP and SD; check left/right straps.
9. Card: mount, playback, file listing.
10. Record the results in the V3 doc set; update the divergences that were closed.

---

*Written from the tree on 2026-11-28. No application or board code was modified; this file is the only addition.*
