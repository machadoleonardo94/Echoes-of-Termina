# Marajoara V3 — pinout and why it is what it is

> **Status:** historical · verified 2026-11-20 · owner hardware

> **Status (2026-11-20): historical.** This file was written before the board was routed; the counts
> in the next paragraph (121 footprints, 0 tracks, 0 vias) are the pre-route state it analysed, and
> several findings below (F1–F5, F9) were resolved or superseded by the 2026-11-18 routing revision.
> It is kept for the reasoning, not as current numbers. The as-built pin map is in
> [`Production review.md`](Production%20review.md) §2–§3; what the board promises is in
> [`CAPABILITIES.md`](CAPABILITIES.md).

Board: `Marajoara_V3.kicad_pcb` / `Marajoara_V3.kicad_sch`.
Sources of truth used here: the PCB pad→net map (121 footprints, placed, **not routed yet**:
0 tracks, 0 vias, 0 copper zones), the schematic net names and annotations, and
`Firmware/echoes_of_termina/src/shared/pinout.h`, which agreed with the board on all 19 signals at
the time — it no longer does; the deltas are in `Production review.md` §3.2.

Everything below is stated as "the board does X", not "the module can do X", unless a
datasheet is cited.

---

## 1. What the device has to do

The five blocks the product cannot ship without, plus the housekeeping the existing
firmware and mechanical design already assume:

| # | Block | Part | Pins needed |
|---|---|---|---|
| 1 | microSD | TF-CARD XG8P tray, SDMMC 1-bit | 3 |
| 2 | Stereo speaker out | 2× MAX98357A on one I²S bus | 3 |
| 3 | Microphone | INMP441 on the second I²S peripheral | 3 |
| 4 | 2 digital LED outputs | 800 kHz WS2812B, timing-critical | 2 |
| 5 | Rail voltage sense | 1 ADC channel | 1 |
| | housekeeping | PROG button, EXT button/touch, power latch, CHRG#, STDBY#, I²C | 7 |

That is **12 pins for the five must-haves** and 19 in total. The whole review comes down to
whether those 19 land somewhere safe.

---

## 2. The pins that are not available

Four pins are reserved before anything is assigned. They are not equivalent: two are owned by
silicon inside the module, two are sampled by the ROM at reset.

| Pin | Why it is out | Failure mode if used |
|---|---|---|
| **IO16, IO17** | The 2 MB PSRAM die hangs off the same SPI0/1 bus and takes these two pins for CS and CLK. ESP-IDF marks 16/17 as "SPI0/1 … usually connected to the SPI flash and PSRAM integrated on the module and therefore should not be used" ([GPIO docs](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/peripherals/gpio.html)). | Every PSRAM access is corrupted — this is exactly the V1 bring-up failure that cost days. |
| **IO5** | `VDD_SDIO` select, latched at reset (internal pull-up ⇒ 3.3 V). | Held low at boot, the flash/PSRAM rail comes up at 1.8 V. |
| **IO12** (MTDI) | Flash voltage select, latched at reset (internal pull-down ⇒ 3.3 V), per [esptool boot-mode docs](https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html). | Pulled high at boot the flash is fed 1.8 V and browns out: "may prevent flashing and/or booting". |

Two more classes are spent before the budget is drawn:

- **IO6–IO11** are the flash bus and are not even brought out on the ESP32-WROOM footprint.
- **IO1/IO3** are UART0. They are kept for the console and exposed on the `PORT1` DF13
  header (pin 3 = TX0, pin 2 = RX0) rather than given to a peripheral.

**Budget:** the module exposes 24 GPIOs. Minus 4 reserved = **20 assignable**. The design
uses 19 and leaves exactly one free.

---

## 3. The map

Module pads are the ESP32-WROOM pads; `Net` is the schematic net on that pad.

| Block | Signal | GPIO | Pad | Net | Series / pull |
|---|---|---|---|---|---|
| **microSD** (SDMMC slot 1, 1-bit) | CLK | 14 | 13 | `SD_CLK` | R12 10 k↑ |
| | CMD | 15 | 23 | `SD_CMD` | R11 10 k↑ |
| | D0 | 2 | 24 | `SD_D0` | R13 10 k↑ |
| | D1/D2/D3 | — | — | `SD_D1/D2/D3` | R14/R9/R10 10 k↑ at the socket only |
| **Speaker** (I²S0) | BCLK | 27 | 12 | `I2S_SPK_BCLK` | shared by U7, U8, U4, U5 |
| | DIN | 13 | 16 | `I2S_SPK_D` | shared by U7, U8, U4, U5 |
| | LRC | 18 | 30 | `I2S_LRC` | shared by U7, U8, U4, U5 |
| **Mic** (I²S1) | BCLK | 26 | 11 | `I2S_MIC_BCLK` | |
| | WS | 25 | 10 | `I2S_MIC_WS` | |
| | SD | 34 | 6 | `I2S_MIC_D` | input-only pin |
| **LED out 1** | mask chain | 23 | 37 | `Mask_out` | R27 330 → S1 DIN |
| **LED out 2** | strip port | 33 | 9 | `Strip_out` | R34 330 → J5 pin 2 |
| **ADC** | rail sense | 36 | 4 | `ADC1_0` | R20 100 k / R21 220 k / R23 100 k, C11 100 n |
| Housekeeping | PROG | 0 | 25 | `PROG` | BT1 to GND, boot button |
| | EXT | 19 | 31 | `Button_GPIO` | R18 10 k, R19 100 k, D6, `TOUCH1` |
| | power latch | 32 | 8 | `latch_enable` | R29 330 → D7 → Q2 → Q1 gate |
| | CHRG# | 4 | 26 | `CHRG` | TP4056 U6.7, D4 + R15 2.2 k |
| | STDBY# | 35 | 7 | `STDBY` | TP4056 U6.6, D3 + R15 2.2 k |
| | I²C SDA / SCL | 21 / 22 | 33 / 36 | `SDA` / `SCL` | `PORT2` header |
| | UART0 TX / RX | 1 / 3 | 35 / 34 | `TX0` / `RX0` | `PORT1` header |

Reserved: `5, 12, 16, 17`. Unconnected: `39` (`SENSOR_VN`) — the only free pin.
`16` carries a 10 k pull-up (R24) — see finding F1.

---

## 4. Why each choice, in the order the decisions had to be made

### 4.1 microSD: 1-bit SDMMC, and that is what frees PSRAM

The ESP32's SDMMC **slot 1** is hard-wired to a fixed pin set through IO_MUX, and slot 0 is
8-bit but its signals are GPIO6–11 (the flash bus) plus **GPIO5, GPIO16 and GPIO17** — three
of the four reserved pins — so it is unusable on a WROOM module at any width
([SDMMC host driver](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32/api-reference/peripherals/sdmmc_host.html)):

| Slot 1 | CMD | CLK | D0 | D1 | D2 | D3 |
|---|---|---|---|---|---|---|
| GPIO | 15 | 14 | 2 | 4 | **12** | 13 |

So the CLK/CMD/D0 trio **14 / 15 / 2** is the hardware path, and the design uses it — that is
why the card clock is not on a more convenient pin.

The decision is to stop at 1-bit. Going to 4-bit would take IO4, **IO12** and IO13 back, and
IO12 is one of the four reserved pins. 1-bit SD at 20 MHz default speed is ≈2.5 MB/s, two
orders of magnitude more than a 320 kbps MP3 stream needs, so the width costs nothing and
saves two things at once: the flash-voltage strap, and IO4/IO13 for other work.

The socket still has D1/D2/D3 terminated high through R14/R9/R10 (10 k) even though they
never reach the MCU. That is deliberate and correct: the SD physical spec wants the unused
data lines pulled up, and doing it at the socket keeps the nets short and keeps the pins off
the budget.

### 4.2 Speaker: one I²S bus, two amplifiers, three pins

Stereo is not three more pins. Both MAX98357A listen to the **same** DIN/BCLK/LRC, and each
one picks its channel at power-up from the voltage on `SD_MODE`, which has an internal ~100 k
pull-down and three comparator trip points (B0 ≈ 0.16 V, B1 ≈ 0.77 V, B2 ≈ 1.4 V). Per the
datasheet's Table 5: above B2 = left, between B2 and B1 = right, between B1 and B0 =
(L+R)/2, below B0 = shutdown.

The board exploits precisely that:

| Amp | SD_MODE bias | V(SD_MODE) at 3.3 V | Channel |
|---|---|---|---|
| U7 | R31 10 k to VCC | ≈3.0 V (> B2) | **left** |
| U8 | R32 220 k to VCC | ≈1.03 V (B1…B2) | **right** |

Schematic notes say it in words: *"Left channel / Rbias 10k"*, *"Right channel / Rbias 220k"*.
(The board carries two further MAX98357A footprints, U4/U5, as module-style alternates; they
are excluded from the BOM and sit on the same three nets, so they change neither the count nor
the mapping.) Analog gain is a separate strap on `GAIN_SLOT`, exposed as solder jumpers JP2/JP3
with the three datasheet settings annotated on the sheet (open = 9 dB, VDD = 6 dB, 100 k to
VDD = 3 dB).

Pin choice: **LRC stays on 18** — the only speaker pin that never had to move. **DIN moved
16→13** and **BCLK moved 17→27**; both 16 and 17 are the PSRAM pins, and 13/27 were the
cheapest replacements because they were already free:

- GPIO13 was the D3 line of the abandoned 4-bit SD bus (`SD_D3` still exists at the socket).
- GPIO27 was the old mic bit clock; the mic moved to 25/26/34, which is the standard
  INMP441 breakout order, so the mic's four wires run pin-for-pin into the module.

Net result: the DAC ends up on three pins that are physically adjacent on the module's
right-hand side, next to U7/U8. This is the single change that "makes PSRAM usable" — V1 was
not short of pins, it had simply put I²S on 16/17.

### 4.3 Mic: the two input-only leftovers

The INMP441 is a slave that drives its data line, so `MIC_SD` **must not** be an output — and
GPIO34 is input-only with no pull-up, which makes it the perfect landing spot rather than a
compromise. The mic gets its own I²S peripheral (I²S1), so its clock pins never contend with
the speaker's: 26/25/34, none of which touch a reserved pin.

### 4.4 Two LED outputs: RMT on two ordinary output pins

WS2812B data is a strict 800 kHz bit pattern; both channels want a dedicated RMT TX channel,
which on ESP32 can be routed from any GPIO. What constrains the choice is only what a pin
*must not* be: not strapping, not input-only, not the console. The two channels landed on the
ordinary output pins that were still free once SD, I²S, the latch and the buttons had taken
theirs — 23 and 33 — and they split the two jobs the mask actually has:

- **IO23 (`Mask_out`)** → R27 330 → S1, then the daisy chain S1…S10 → `TOP1` → `EYE1` →
  `BOTTOM1` → `MID1` → `EYE2` through the DF13 headers. One channel drives the whole
  ten-pixel mask plus every strip board.
- **IO33 (`Strip_out`)** → R34 330 → J5 (3-pin terminal block) for an external strip, fully
  independent of the mask chain's length.

330 Ω is a long-cable value, not a short-trace value; it is harmless at 1.25 µs bit periods
and it protects the first pixel's input.

Note that the second channel is the *last* one obtainable this way: the next spare pin, IO39,
is input-only, so a third LED channel would have required giving something up.

### 4.5 Rail sense: the only ADC1 pin that was left

The product's primary mode is Wi-Fi, and **every ADC2 pin stops working when Wi-Fi is up**
([GPIO docs](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/peripherals/gpio.html)).
So the rail reading must be on ADC1: GPIO32–39 only. Of those, 32 is the latch, 33 is the
strip, 34 is the mic, 35 is the charger — leaving 36 and 39. The board uses **36**
(`SENSOR_VP`, ADC1_CH0) and leaves 39 free. Either would have worked; 36 sits next to the
divider.

The divider is 100 k → 220 k → 100 k, i.e. `V_adc = V_rail × 100/420 = 0.2381 × V_rail`
(1.00 V at a 4.2 V rail), with C11 100 n at the pin. That ratio is chosen to fit the 2.5 dB
attenuation setting (≈1.05 V full scale) with ~5 % headroom, as the schematic annotation
says. The Thevenin impedance is 76 k, far above what the SAR ADC likes to see from a source —
but C11 turns the divider into a sampled reservoir (τ ≈ 7.5 ms), so a reading taken once a
second is fine, and a reading taken every millisecond would not be.

### 4.6 The housekeeping pins, and the one that had no alternative

- **IO0 / `PROG`** is not a choice: the boot strap and the onboard button are the same pin.
- **IO19 / `EXT`** is the touch module / external button input. It is a plain input on a
  normal pin, fed through R18/R19.
- **IO32 / `latch_enable`** is the one interesting case. The firmware calls
  `rtc_gpio_hold_en(latch)` so the PMOS gate stays driven through a CPU reset
  (`services/mode_manager.h`, `main.cpp`), and that hold only exists on RTC GPIOs. The RTC
  GPIOs are 0, 2, 4, 12, 13, 14, 15, 25, 26, 27, 32, 33, 34, 35, 36, 39; after reserving
  12/5 and spending the others, **32 is the literal last output-capable RTC pin**. It is not
  a preference.
- **IO4 / `CHRG`** and **IO35 / `STDBY`** are the charger's open-drain flags. Each has an
  LED in series with R15 2.2 k to the charger's VCC node, so the LED *is* the pull-up and
  doubles as the status indicator. IO35 was picked because the input-only pins are the natural
  place for a read-only flag.
- **IO21/22** is the I²C pair — the ESP32's default and the only pins left for `PORT2`.

---

## 5. Where the budget closes

| | Pins |
|---|---|
| GPIOs on the ESP32-WROOM footprint | 24 |
| − reserved for PSRAM (16, 17) | −2 |
| − reserved strapping (5, 12) | −2 |
| = assignable | **20** |
| − SD, speaker, mic, LEDs, ADC | −12 |
| − housekeeping (PROG, EXT, latch, CHRG, STDBY, SDA, SCL) | −7 |
| = free | **1** (IO39) |
| (kept aside: IO1/IO3 for the UART0 console on `PORT1`) | 2 |

The map is full, and it is full in the right order: constraints first, must-haves second,
housekeeping last. Any future feature — a third LED channel, a card-detect switch, a second
ADC — costs something that is already here.

---

## 6. Alternatives that were rejected

| Alternative | Why not |
|---|---|
| 4-bit SDMMC on slot 1 | Needs IO12 (flash-voltage strap) and IO4/IO13; buys bandwidth the audio path does not use. |
| SD over SPI | Same 3 pins plus a chip select, loses the IO_MUX fast path and the DMA-friendly peripheral. |
| Keep the DAC on 16/17 (V1 map) | Destroys PSRAM. |
| Speaker LRC on a second bus | ESP32 has two I²S peripherals and the mic needs one whole; LRC is shareable, so it is shared. |
| Mic SD on an output-capable pin | Wastes a scarce bi-directional pin on a signal that is only ever an input. |
| Rail ADC on an ADC2 pin (0/2/4/13/14/15/25/26/27) | ADC2 is unavailable whenever Wi-Fi is on. |
| Rail ADC on 32 or 33 | Already committed to the latch and the strip. |
| LED data on IO39 | Input-only, cannot drive. |
| Latch on 25/26/33 | Not RTC GPIOs; `rtc_gpio_hold_en` would not hold through reset. |
| A GPIO for charger enable (CE) | CE is tied to VCC through the 0.22 Ω sense resistor; the design chose "always charge when USB is present" and spends no pin. |

---

## 7. Findings — fix before routing

The board is placed but unrouted, so every one of these is still free to change.

| # | Severity | Finding | Suggested action |
|---|---|---|---|
| **F1** | high | **R24 10 k pull-up sits on IO16.** `Net-(U2-IO16)` = U2.27 + R24.2 and nothing else. It is a dead stub on a PSRAM pin: it does nothing (CS is driven) and, if the pad is bonded, it sinks ~330 µA for the whole time PSRAM CS is asserted. | Delete R24 and its net. Reserved pins should be bare. |
| **F2** | high | **Download mode needs two buttons.** R13 holds IO2 (SD_D0) high at reset; the ROM needs IO0 *and* IO2 low to enter the serial bootloader, and IO0-low + IO2-high lands in `HSPI_FLASH_BOOT` (the state esptool calls "check GPIO2"). BT3 wires IO2 to IO0, so entering download mode means BT1 + BT3 together — and pressing only `PROG` at power-up can hang the boot. | Decide the intent: either document "hold PROG + BOOT", or drop BT3 and give IO2 a reset-safe pull-down path. |
| **F3** | medium | **`EXT` input exceeds the pin's absolute maximum.** BT4/`TOUCH1` are fed from `+BATT`, through R18 10 k into a 100 k to GND: 4.2 V → **3.82 V** on IO19, against a −0.3…3.6 V pad rating. Only ~60 µA into the ESD clamp, but out of spec at top of charge. | Power `TOUCH1` from `3V3MCU`, and/or change R19 to 33 k (4.2 V → 3.1 V). |
| **F4** | medium | **`STDBY`/`CHRG` high level is set by LED leakage, not by a rail.** Both are open-drain outputs pulled up by D3/D4 + R15 (≈0.9 mA when lit). Released, the pin floats to VCC − V_LED(µA) ≈ 2.7–3.5 V — near VIH (2.475 V) and temperature-dependent, and IO35 has no internal pull-up to rescue it. | Add 100 k from each net to `3V3MCU` if status reads prove flaky. |
| **F5** | low | **WS2812B VIH margin when USB is present.** LEDs are powered from `VCC`, which is ≈4.9 V on USB (Q4/D5 from `+5V`); VIH = 0.7 × VDD ≈ 3.4 V against a 3.3 V drive, i.e. no margin at all. Fine on battery (4.2 V ⇒ 2.94 V). | Accept, or clamp the LED rail to the battery rail. |
| **F6** | low | **Stale schematic annotations.** "SDMMC **4bit**" (the board is 1-bit), "drive **GPIO25** high to latch power on" (the latch is IO32; IO25 is the mic WS), "8R 2W" (the speakers are 4 Ω / 3 W). | Correct the text so the next reader is not misled. |
| **F7** | low | **Firmware comment is inverted.** `pinout.h` says `LED_output 23 // net: Strip_out`, but pad 37 (IO23) is `Mask_out` (the onboard chain); `Strip_out` is IO33 → J5. The *pin* is right, the *net* is not. The second channel has no firmware definition at all. | Fix the comment; add a second LED pin when strip driving is implemented. |
| **F8** | low | **`pinout.h` rationale is wrong about SD.** "IO27 = old SD_D2" — the 4-bit slot-1 map is D2 = GPIO12 (reserved), D3 = GPIO13. IO27 was never an SD pin. Also the PSRAM invariant block guards 16/17 but not 5/12, so a future edit could quietly move the latch onto GPIO12 and pass the check. | Correct the comment; extend the invariant block to 5 and 12. |
| **F9** | low | **README table is stale.** "Second LED data (planned) — 33" and "CHRG#/STDBY# (planned) — 4/35" are routed on V3, not planned for a later revision. | Update the Pinout section when V3 is frozen. |
| **F10** | low | **Module part vs footprint.** Footprint `PCM_Espressif:ESP32-WROOM-32UE`, BOM value `ESP32-WROOM-32-N8R2`. Same outline, different antenna: one has a PCB antenna and a copper keep-out requirement, the other has an IPEX connector. | Confirm which is populated and keep the antenna region clear. |

Nothing in F1–F10 changes the pin *assignment*; F1 and F2 are the two that must be settled
before copper is poured.

---

## 8. References

- ESP32 GPIO restrictions (16/17 as SPI0/1, 34–39 input-only, ADC2 vs Wi-Fi):
  <https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/peripherals/gpio.html>
- ESP32 strapping pins (GPIO0, GPIO2, GPIO5, GPIO12, GPIO15) and download-mode entry:
  <https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html>
- SDMMC slot 1 IO_MUX pin map (14/15/2/4/12/13):
  <https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32/api-reference/peripherals/sdmmc_host.html>
- MAX98357A `SD_MODE` channel select (Table 5) and `GAIN_SLOT` (Table 8):
  `Datasheets/max98357a-max98357b.pdf` (repo root).
