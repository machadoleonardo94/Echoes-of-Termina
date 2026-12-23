# Hardware

> **Status:** current · verified 2026-12-10 · owner hardware

Deliberately small bill of materials — an ESP32 module, two I2S class-D amplifiers, a
microSD socket, a charging IC, a handful of passives and the LED chain.

![PCB and mask render](../Media/pcb-and-mask-render.jpg)

| Block | Part | Notes |
|---|---|---|
| MCU | ESP32-WROOM-32 N8R2 / 32UE | 8 MB flash, 2 MB PSRAM (see the pinout caveat below) |
| Speaker output | 2x MAX98357A (I2S) | stereo pair, channel chosen per amplifier by solder jumper; 4 Ω / 3 W drivers on PicoBlade connectors |
| Microphone input | INMP441 on I2S_NUM_1 | wired and pinned out, **not tested and not coded** |
| Storage | microSD over 1-bit SDMMC | CLK / CMD / D0; hinged socket on the mask boards, spring-loaded tray on Echoes V2 |
| LED output | 5 V WS2812B data | two channels on the mask board (`Mask_out` chain + `Strip_out` port); 1 to 200 pixels, brightness ceiling scaled to the count |
| Charging | TP4056 + USB-C | charge status LEDs |
| Power | AP2112K-3.3, PMOS latch on `latch_enable` | 2x 220 uF polymer + 100 nF decoupling |
| Buttons | PROG (GPIO0, active low) + external (active high) | polled, debounced gesture layer |

## Boards

| Directory | What it is |
|---|---|
| `PCBs/Echoes_of_Termina/` | The bench devkit board — the reference for the pinout and the first board to come up |
| `PCBs/Echoes_V2/` | A second board revision kept as the upgrade path from `Echoes_of_Termina` — the bench board that takes a spring-loaded microSD tray |
| `PCBs/Marajoara_V3/` | The mask board: ESP32-WROOM-32 N8R2 (footprint named `ESP32-WROOM-32UE`), 10 onboard WS2812B, DF13 ports for the LED strips, PSRAM usable |
| `PCBs/Archive/Marajoara_V2/`, `PCBs/Archive/Marajoara_PCB/` | Retired revisions, kept for reference |
| `PCBs/LED breakout boards/Top_6_WS2812B/`, `Mid_2_WS2812B/`, `Bottom_8_WS2812B/` | Small daisy-chained LED carrier strips for the mask (6 / 2 / 8 pixels) |
| `Printed parts/Basic Echoes case/` | Enclosure STLs for the bench board, plus its Fusion 360 archive (`Echoes box.f3z`) |
| `Printed parts/Speaker_40mm_Case/` | Parametric OpenSCAD case for a 40 mm driver, with measured acoustics — see its own [README](Printed%20parts/Speaker_40mm_Case/README.md) |

Every KiCad project lives under `PCBs/` in its own directory (retired boards under
`PCBs/Archive/`), with that board's
fabrication outputs in its `production/` subdirectory; enclosure and printed parts live
under `Printed parts/`.

Power-path studies for the mask board live in [`Simulation/`](Simulation/): the LTspice
decks, the generated results and the report that sizes the rail.

![Echoes V1 PCB render](../Media/echoes-v1-pcb-render.jpg)

## Pin map

Compile-time, selected per environment from
[`Firmware/echoes_of_termina/src/shared/pinout.h`](../Firmware/echoes_of_termina/src/shared/pinout.h);
defining two boards, or none, is a build error rather than a silent fallback. The header is
the source of truth: columns one and three are the two maps it implements, checked against
it on 2026-12-10; the middle column is the physical Echoes V2 bench PCB, explained below.

| Signal | Echoes V1 (bench) | Echoes V2 bench PCB | V2 target / Marajoara V3 (mask) |
|---|---|---|---|
| I2S speaker DOUT / BCLK / LRC | 16 / 17 / 18 | 13 / 27 / 18 | 13 / 27 / 18 |
| I2S mic BCLK / WS / SD | 27 / 26 / 34 | 26 / 25 / 34 | 25 / 26 / 34 |
| microSD CLK / CMD / D0 | 14 / 15 / 2 | 14 / 15 / 2 | 14 / 15 / 2 |
| LED data — mask chain | 25 | 23 | 23 |
| LED data — strip port | — | 33 | 19 |
| External button | 4 | 19 | 33 |
| Second button (touch) | — | — | 32 |
| Power latch | 13 | 32 | 4 |
| Rail ADC / cell ADC | 36 | 36 | 36 / 39 |
| `PWR_SRC` sense | — | — | 35 |
| I2C SDA / SCL | 21 / 22 | 21 / 22 | 21 / 22 |

The middle column is the intermediate Echoes V2 bench PCB (32U-N8): its LED, button and
latch pins differ from the target map, and it needs a respin before it is a build target —
which is why the `echoes-v2` environment compiles the third column instead.
`Hardware/PCBs/Marajoara_V3/Docs/Production review.md` §3.2 records the deltas against the
header and the firmware features they touch.

The module's PSRAM chip owns GPIO16 and GPIO17 internally. Echoes V1 puts I2S on both of
those pins, so that environment must build with PSRAM disabled — the pinout header asserts
this and refuses to compile a contradictory combination. The V2/V3 map puts the amplifier
on pins the 1-bit SD bus no longer needs, which is what makes PSRAM usable there.

## Retired: the ESP32-C3 variant

The C3 survives only in the `Media/` photos. It is **legacy** — kept for the record, not a
board to build today — and it differs from the ESP32 designs in ways that matter: it has
**no microSD slot** and no audio stage, so the show lives in the module's internal flash
filesystem (`LittleFS`, uploaded with `pio run -t uploadfs`), which is about 1.4 MB on the
4 MB module against a card that is measured in gigabytes. That build also reads the whole
script into RAM rather than streaming it, supports `SET` and `FADE` only, and drives a
fixed 28-pixel chain. The project itself was retired and removed from the tree.

| C3 test fit | C3 board, no audio stage |
|---|---|
| ![C3 test fit](../Media/c3-testfit.jpg) | ![C3 without audio](../Media/c3-no-audio.jpg) |
