# Marajoara V3 — hardware capabilities

> **Status:** current · verified 2026-11-20 · owner hardware

**What this is:** the reference sheet for what the board *can do*, with the numbers the firmware and
the bench are allowed to expect. It is written to be checked against the layout: §16 is a checklist of
things that are real only once copper exists.

**Status:** schematic closed 2026-11-17 (152 components, `Marajoara_V3.kicad_sch`); layout routed
2026-11-18 and re-checked against the files 2026-11-20 — **155 footprints** (153 on `F.Cu`, 2 on
`B.Cu`), **758 track segments**, **185 vias**, 2 `GND` pours, **132 nets**, 0 unconnected items.
Every number below is either taken from a datasheet, measured in the PMOS-switcher study, or computed
from the schematic values; estimates are marked ≈.

The review history behind these decisions lives in
[`notes-2026-11-17-review.md`](notes-2026-11-17-review.md) (schematic) and
[`notes-2026-11-18-layout.md`](notes-2026-11-18-layout.md) (layout).

---

## 1. Identity

| | |
|---|---|
| Board | Marajoara V3 — the mask board |
| MCU module | ESP32-WROOM-32 **N8R2** (8 MB flash, 2 MB PSRAM), PCB antenna |
| Radios | Wi-Fi 802.11 b/g/n 2.4 GHz + Bluetooth Classic/BLE (A2DP sink) |
| Power | 2 × 18650 in parallel (2 × 2000 mAh ⇒ **4000 mAh**, 14.8 Wh nominal) with per-pack polyfuses |
| Input | two 5 V sources: USB-C (power + data) and **J1** (alternative 5 V input, reverse-protected by Q5) |
| Audio | stereo out (2 × MAX98357A), mono in (INMP441) |
| Light | 28-pixel mask chain + external strip port, two independent channels |
| Storage | microSD, SDMMC 1-bit |
| UI | 2 capacitive touch inputs + 2 service buttons (boot, reset) |
| Sensors | 2 ADC channels: cell voltage and system rail |

---

## 2. Compute and memory

| | Value | Notes |
|---|---|---|
| CPU | 2 × Xtensa LX6 @ 240 MHz | one core typically owns audio/decode, the other the UI/network |
| Internal SRAM | 520 KB total, ≈180–200 KB free heap with Wi-Fi associated | DMA-capable; the scarce resource, not PSRAM |
| Flash | 8 MB | two 4 MB OTA slots (`ota_0`/`ota_1`) + `otadata` + NVS, no filesystem partition |
| PSRAM | **2 MB**, usable | GPIO16/17 left unconnected on purpose; this is the reason for the V3 remap |
| RTC domain | available | latch hold (`rtc_gpio_hold_en`) and both touch inputs are RTC-capable |

### What PSRAM buys, given that SRAM is the limit

The two memories are not interchangeable, and the difference is the whole reason this board exists:

| | Internal SRAM | PSRAM |
|---|---|---|
| Size | 520 KB total, ≈180–220 KB free heap with Wi-Fi up | **2 MB** |
| Speed | single-cycle, 240 MHz | quad SPI through the cache, ≈4–8× slower on a miss |
| DMA | **yes** — I²S, RMT, SDMMC, SPI all require it | **no** — `MALLOC_CAP_DMA` excludes it |
| Usable during a flash write | no (cache off) | no (same cache) |

So PSRAM cannot host the things that need speed or DMA — it buys **capacity so that internal SRAM
stays free for the things that do**. Without it every consumer competes for ~180 KB; with it, only
Wi-Fi, the BT stack, DMA descriptors and task stacks do.

| Consumer | Where it must live | Size |
|---|---|---|
| Wi-Fi + lwIP | internal | ≈45 KB |
| BT/A2DP stack | internal | ≈40 KB |
| I²S DMA rings, 2 buses | internal (DMA) | ≈16 KB |
| RMT buffers + task stacks | internal | ≈25 KB |
| **Audio decode ring** | **PSRAM** | 64–256 KB |
| **Read-ahead pre-buffer** | **PSRAM** | up to ≈1.5 MB = **~50 s of 320 kbps audio** |
| **FFT window + history** | **PSRAM** | 32–64 KB |
| **HTTP upload/download payload** | **PSRAM** | 64–128 KB (a 4 MB OTA stage never touches internal RAM) |
| JSON, `String`, web responses | PSRAM preferred | 8–32 KB, and this is what stops internal-heap fragmentation |

**The practical answer:** PSRAM turns "stream it perfectly or glitch" into "pre-buffer fifty seconds
and stop worrying about SD or Wi-Fi latency", gives the FFT a real history window, and keeps a 4 MB
firmware upload from fragmenting the heap that Wi-Fi needs. It is not extra speed — it is headroom,
and the reason V1's pin map had to be abandoned was that it made this headroom unavailable.

---

## 3. Storage

| | |
|---|---|
| Interface | SDMMC slot 1, **1-bit** (CLK IO14, CMD IO15, D0 IO2) |
| Clock | 20 MHz default speed ⇒ **2.5 MB/s**; 40 MHz high-speed is available if the card and routing allow ⇒ 5 MB/s |
| Card | FAT32, SDHC/SDXC |
| Pull-ups | CMD/CLK/D0 10 kΩ at the MCU; D1–D3 10 kΩ at the socket only (never reach the MCU) |

**Expectation:** a 320 kbps MP3 is 40 KB/s — 60× headroom at default speed. Concurrent use with
Wi-Fi is fine: the card is on the SDMMC peripheral, not on SPI. Expect ~1.5–2 MB/s of real throughput
for large-file copies, which is what the Wi-Fi file manager should plan for.

---

## 4. Audio output — stereo

| | |
|---|---|
| Bus | I²S0, three pins shared by both amplifiers: BCLK IO27, DOUT IO13, LRC IO18 |
| Amplifiers | 2 × MAX98357A (TQFN, U6/U7). Module-style alternates U4/U5 are footprint backups |
| Channel split | by strap, latched from SD_MODE at power-up: U6 = **left** (10 k → 3.3 V = 3.0 V), U7 = **right** (220 k → 3.3 V = 0.97–1.09 V, inside B1…B2 for every unit) |
| Gain | solder jumpers JP1/JP2: open = 9 dB, VDD = 6 dB, 100 k to VDD = 3 dB |
| Supplies | VDD = `VCC` (battery rail 3.0–4.7 V), within the part's 2.5–5.5 V |
| Loads | 4 Ω / 3 W drivers on PicoBlade **J3 (left)** and **J4 (right)** |
| Interface | I²S standard (MAX98357A is the I²S variant), 16/24-bit, LRCLK 8/16/32/44.1/48/88.2/96 kHz |
| Output power | ≈3.2 W/ch at 5 V, ≈2.2 W/ch at 4.2 V, ≈1.3 W/ch at 3.4 V into 4 Ω |
| Efficiency | class D ≈90 %, no output filter required for short speaker leads |

**Expectation:** true stereo from three GPIOs; both channels are guaranteed correct at every rail
voltage because the straps reference 3.3 V, not the cell. Amplifier current is the second-largest
load after the pixels — see §7 for what that costs the budget.

---

## 5. Audio input

| | |
|---|---|
| Bus | I²S1, its own clocks: BCLK IO26, WS IO25, data IO34 (input-only pin) |
| Microphone | INMP441, 24-bit, 60 Hz–15 kHz, −26 dBFS sensitivity, ≈1.4 mA |
| Channel | jumper JP3: open = **right** (R47 10 k pulls L/R high), bridged = left |
| Supply | +3.3 V |

**Expectation:** a clean 24-bit capture at up to 48 kHz; the firmware must read the *right* slot
unless JP3 is bridged. The mic is powered whenever the board is on, so its 1.4 mA is part of the
always-on budget.

---

## 6. Light output — two channels

| | Channel A — mask | Channel B — strip |
|---|---|---|
| Pin | IO23 (`Mask_out`) → 330 Ω | IO19 (`Strip_out`) → 330 Ω → J5 |
| Pixels | 28 (10 onboard S1…S10, then the five DF13 port strips: 6 + 1 + 8 + 2 + 1) | external, up to ~200 per the product limit |
| Drive | RMT TX | RMT TX |
| Power | `VCC` | `VCC` (always live on J5) |

**Timing expectations** (WS2812B, 800 kHz, 1.25 µs/bit, 24 bit/pixel + >50 µs latch):

| Pixels | Frame time | Max refresh |
|---|---|---|
| 28 | 0.87 ms | ≈1.1 kHz |
| 78 (28 + 50) | 2.4 ms | ≈420 Hz |
| 200 | 6.1 ms | ≈165 Hz |

**Logic-level margin:** the pixels run from `VCC` (3.0–4.7 V), so their VIH is 2.1–3.3 V against a
3.3 V drive. Comfortable on battery, ~0.1 V of margin at 4.7 V on USB — acceptable, but do not
further reduce the drive.

---

## 7. Power

### Rails

| Rail | Source | Range | Consumers |
|---|---|---|---|
| `VUSB` | USB-C VBUS, or J1 through Q5 | 4.6–5.3 V while either source is present | charger input, CH340, mux VIN1 |
| `V_EN` | cell through the latch PMOS | cell − 0.1 V | mux VIN2 |
| `VCC` | mux output (LM66200 or Q3/Q4) or D1 from USB | 3.0–4.7 V | 3.3 V LDO, amplifiers, all pixels, dividers |
| `3V3MCU` | AP2112K-3.3 (600 mA) | 3.3 V | ESP32, SD, mic, I²C port |

### Charging

| | |
|---|---|
| Charger | TP4056, 1 S, CC/CV 4.2 V |
| Charge current | **545 mA** (PROG 2.2 k) = 0.14 C on the 4 Ah pack ⇒ ≈8 h from empty |
| Termination | 1/10 C by the TP4056 |
| Indicators | red = charging, blue = standby, green = VCC, green = 3.3 V, green = USB present |
| Charge while running | yes, and the system runs from the 5 V source while either one is connected (see the budget below) |

### Source selection

Two builds, one mux — **populate one**:

| | Discrete (shipped reference) | LM66200 (U10) |
|---|---|---|
| Battery path loss at 1 A | 193 mW (Q1 + Q3/Q4) | ≈40 mW |
| Battery path loss at 2 A / 50 °C | 851 mW | 160 mW |
| Series resistance, cell → `VCC` | ≈0.19 Ω (measured) | ≈0.04 Ω |
| Current ceiling | ≈3.6 A continuous (PMOS) | **2.5 A** |
| Extra features | none | soft start, open-drain source flag on IO35 |
| When a 5 V source is present (USB-C or J1) | battery isolated, system on the 5 V source | same |

Add ≈0.05 Ω of polyfuse (two 2 A-hold parts in parallel), so cell-to-rail sag is **≈0.38 V at 1.6 A
on the discrete build, ≈0.14 V with the LM66200** — the second is the reason to fit it.

### Current budget

The binding limit is **current**, not power: 2.5 A at the mux (12.5 W only at 5 V).

| Load | 50/255 white | Full white |
|---|---|---|
| 28 mask + 50 strip = 78 px | 0.98 A | 4.68 A |
| 2 × MAX98357A, music average (crest factor) | 0.20–0.40 A | — |
| 2 × MAX98357A at full scale, both channels | 1.2 A at 4.2 V, 1.4 A at 5 V | — |
| ESP32 + SD + mic | 0.15 A average, 0.60 A peak | — |
| **Typical total, music playing** | **≈1.35–1.55 A** | — |

- **Default budget 1600 mA**, hard cap **2000 mA**, mux rating 2500 mA.
- The 2 W / ≈0.5 A reserved for the MCU is included in those figures.
- Full-scale audio (a bench sine, not music) plus 50/255 light is **≈2.3–2.5 A** — right at the mux
  rating. That is the "cry" case: survivable for peaks, not for sustained operation. Music's crest
  factor is what keeps the real average near 0.3 A.
- Full-white 78 pixels is 4.7 A and is **not** available: the brightness ceiling is a protection, not
  a preference.
- Per-pack fuse loading: 1 A each at the 2 A cap (50 % of hold), 0.8 A at the default (40 %).

### Runtime expectations

| State | Current | 4000 mAh |
|---|---|---|
| Off (latch open) | ≈10 µA (cell divider) + touch module | years; cell self-discharge dominates |
| On, awake, dark | ≈19–33 mA | **≈6.4 days** |
| On, light sleep | same order | the CPU is ≈1 mA of it — the pixels are 80 % |
| Playing (light + audio, no radio) | ≈1.4 A | ≈2.9 h |
| Playing + Wi-Fi streaming | ≈1.6–1.8 A | ≈2.3 h |

The always-on list, in order: 28 pixels at 0.5–1 mA each (14–28 mA), the two power LEDs (1.45 mA), the
mic (1.4 mA), the amplifiers' standby (0.75 mA), the latch drive (0.26 mA), the CH340 leak through
R48 (0.26 mA), the dividers (17 µA).

---

## 8. Measurement

| | Cell channel `ADC1_1` (IO39) | Rail channel `ADC1_0` (IO36) |
|---|---|---|
| Divider | 100 k + 220 k + 100 k ⇒ **0.238 × V** | 220 k + 220 k + 100 k ⇒ **0.185 × V** |
| At 3.0 V / 3.4 V | 0.714 / 0.810 V | — |
| At 4.2 V | **1.000 V** | 0.778 V |
| At 4.65 V (USB) | — | 0.861 V |
| Attenuation | **2.5 dB** (window 0.10–1.25 V) | **2.5 dB** |
| Resolution | 1.28 mV/code at the cell | 1.65 mV/code at the rail |
| Filtering | 100 n at the pin, 76–82 kΩ source ⇒ **sample ≤ 20 Hz** | same |
| Accuracy | ±1–2 % **after** eFuse-Vref calibration; ±5–6 % raw | same |
| Reference | true cell voltage, independent of the latch and of USB | the muxed rail |

**Expectations:** the cell channel resolves state of charge to a few percent after calibration; the
rail channel is the guard's input and the USB-presence cross-check. Neither is fast enough for
waveform capture — they are slow, accurate housekeeping channels.

---

## 9. User interface

| Input | Pin | Source | RTC | Cold start | Wake from deep sleep |
|---|---|---|---|---|---|
| Touch A (primary) | **IO32** | +BATT-powered touch module, 330 Ω, clamped by 3.3 V zener, 100 n debounce | ✅ | **yes** (hardware latch via D7 → Q2 → Q1) | ✅ |
| Touch B | **IO33** | 3.3 V-powered touch module, 330 Ω, 100 k pull-up | ✅ | no (needs the 3.3 V rail) | ✅ |
| Service `PROG` | IO0 | button on the back face + 10 k pull-up | ✅ | sets download mode | — |
| Service `RESET` | EN | button | — | — | — |

Both touch inputs are active-high and both are RTC GPIOs, so deep sleep is a real option (`ext1`
wake on either). The latch is IO4 — **drop it and the board powers off**: `VCC`, all pixels, the amps
and the mic go to zero, leaving only the 10 µA divider and the +BATT touch module. It comes back on
any touch A or the `BT5` button.

---

## 10. Host interfaces

| Port | What | Expected use |
|---|---|---|
| USB-C (J2) | 5 V in, D+/D− to the CH340, CC 5.1 k ×2 | power + charge; serial console; **hands-free flashing** (DTR/RTS drive EN/IO0 through Q6/Q7) |
| UART0 | TX IO1 / RX IO3, 115200 through the CH340, also on PORT2 | boot log, `@`-protocol console, esptool |
| PORT2 | 4-pin DF13: 5 V (via D8), RX0, TX0, GND | external USB-TTL adapter; can power the board |
| PORT1 | 4-pin DF13: 3.3 V, SDA IO21, SCL IO22, GND | I²C expansion (2.2 k pull-ups on board) |
| J1 | **alternative 5 V input**: J1.1 → Q5 (reverse-protection PMOS) → `VUSB`, J1.2 → GND | a wall feed in place of USB-C; the body diode blocks a reversed plug. It is also live *from* USB while J1 is empty, so feed it only when USB is not attached |
| J5 | 3-pin strip: `VCC`, data (IO19 via 330 Ω), GND | external WS2812B chain |
| DF13 ×5 | mask-strip chain: `VCC`, data in, data out, GND | the port boards that continue the 28-pixel chain |

**Flashing expectation:** with IO2 pulled to 0.56 V at reset, esptool can enter the ROM loader by
driving DTR/RTS alone — no button combination. A board with U9 unpopulated still flashes from PORT2
by holding `PROG` and tapping `RESET`.

---

## 11. Pin map (final)

26 GPIOs: 4 reserved and unconnected, **22 used, none free**.

| GPIO | Net | Function | RTC |
|---|---|---|---|
| 0 | `PROG` | service button, boot strap | ✅ |
| 1 / 3 | `TX0` / `RX0` | UART0 → CH340 + PORT2 | — |
| 2 | `SD_D0` | SDMMC D0, 220 k | ✅ |
| 4 | `latch_enable` | power latch (hold through reset) | ✅ |
| 13 / 14 / 15 | `I2S_SPK_D` / `SD_CLK` / `SD_CMD` | audio out + SD | ✅ |
| 18 | `I2S_LRC` | audio out | — |
| 19 | `Strip_out` | external strip | — |
| 21 / 22 | `SDA` / `SCL` | I²C | — |
| 23 | `Mask_out` | 28-pixel mask chain | — |
| 25 / 26 / 27 | `MIC_WS` / `MIC_BCLK` / `SPK_BCLK` | I²S | ✅ |
| 32 | `Button_GPIO` | touch A (+BATT), also the latch trigger | ✅ |
| 33 | `Button2_GPIO` | touch B (3.3 V) | ✅ |
| 34 | `I2S_MIC_D` | mic data, input-only | ✅ |
| 35 | `PWR_SRC` | power-source flag from the mux | ✅ |
| 36 | `ADC1_0` | rail | ✅ |
| 39 | `ADC1_1` | cell | ✅ |
| *reserved* | 5, 12, 16, 17 | VDD_SDIO strap, flash-voltage strap, PSRAM CS/CLK | — |

---

## 12. Firmware contract

Things the hardware expects the firmware to do — violating one of these is a defect, not a tuning
choice:

1. **Brightness budget.** Enforce 1600 mA default / 2000 mA cap measured as *current*, not watts.
2. **Rail guard.** Trim the LED frame when `VCC` falls below ≈3.7 V (100 ms cadence, hysteresis),
   and never degrade the audio path to do it.
3. **Zero the strip before a rail-off sleep.** The pixels latch their last frame and keep drawing it.
4. **Hold IO4 only around deliberate restarts.** An un-held latch is what makes a brownout or watchdog
   reset safe.
5. **Shutdown on voltage, not only time** — fire the timer at ≈3.4–3.5 V, above the LDO's dropout.
6. **Calibrate both ADC channels** against the eFuse Vref before trusting any gauge.
7. **Read the mic's right slot** unless JP3 is bridged.
8. **Sensor models are not shared pins.** `IO16/IO17` must never be referenced; `IO5/IO12` are straps.
9. **OTA:** verify a SHA-256, refuse below ≈3.6 V, mark the new image valid after a health check so
   rollback can work.

---

## 13. Envelope and limits

| | |
|---|---|
| Operating temperature | **0–50 °C**, set by the cells (the PMOS study's envelope) |
| Continuous current | 1.6 A default, 2.0 A cap, 2.5 A at the mux |
| Peak current | 2.5 A through the mux; 4.7 A of pixels is physically not available |
| Charge rate | 545 mA |
| Enclosure | not sealed; no liquid protection assumed |
| Mechanical | two-part printed mask shell, 4 × M3 mounting points on the PCB |

**What the board cannot do:** see §14 — every hard limit is listed there with its cause.

---

## 14. Limitations

Each line is a decision baked into the schematic; none of them is a firmware fix.

| # | Limitation | Because | Consequence |
|---|---|---|---|
| L1 | **1-bit SD only**, ≤5 MB/s | IO12 is the MTDI flash-voltage strap; 4-bit SDMMC needs it | fine for audio (60× margin), slow for large file copies and OTA staging |
| L2 | **No free GPIO** — 22 used, 4 reserved | 26 GPIOs, and the reserved four protect PSRAM and the flash rail | any new sensor must hang off I²C on PORT1, and cannot signal an interrupt |
| L3 | **No USB device on the ESP32** | the CH340 is a UART bridge | no USB MIDI, HID, mass-storage or audio class; serial only |
| L4 | **No hardware audio mixing, volume or limiting** | the ESP32 produces the I²S stream | a soft limiter is the only protection; an overdriven stream clips into the amplifiers |
| L5 | **2.5 A ceiling at the mux** (≈3.6 A discrete build) | LM66200 rating | 78 pixels at full white (4.68 A) is physically unavailable; the brightness ceiling is protection, not preference |
| L6 | **Both inputs are 5 V only, and neither is a barrel jack** | USB-C and J1 both feed `VUSB`; there is no wide-input regulator | a 9 V or 12 V wall supply is not accepted — it must be a 5 V USB-class source |
| L7 | **Either 5 V input powers the board** | `VUSB` → D1 → `VCC` | no "charge while off"; plugging USB *or* J1 always boots the mask |
| L8 | **No on-board cell protection** | relies on the pack's own PCM | the TP4056 guards the charge path only; discharge protection is the cell's or the firmware's |
| L9 | **No hardware undervoltage cutoff** | nothing compares the cell to a threshold in hardware | the shutdown timer and the brownout that drops the latch are the only guards |
| L10 | **No NTC, no JEITA** | TP4056 `TEMP` is tied to GND, which disables its temperature monitor | **charging is not temperature-guarded** — sub-zero charging is possible and permanently damages the cell |
| L11 | **No current sense, no gas gauge** | R2's 220 mΩ is an inrush limiter, not a measured shunt | state of charge is a voltage model; ±1–2 % after calibration, worse mid-discharge on a flat Li-ion curve |
| L12 | **Amplifiers and mic cannot be powered down** | SD_MODE is strapped, VIN is `VCC` | 0.75 mA (amps) + 1.4 mA (mic) always on while awake; silence needs the I²S clocks stopped |
| L13 | **No console while on battery** | the CH340 is powered from `VUSB` | the boot log is visible only with USB attached; PORT2 + an FTDI adapter is the alternative |
| L14 | **No JTAG** | IO12–15 carry the flash strap, SD and I²S | debugging is UART printf only |
| L15 | **No SD card detect** | saves a GPIO | no hot-swap event; the firmware polls and retries |
| L16 | **No RTC backup** | no coin cell or supercap | time comes from NTP or the phone on every boot |
| L17 | **PCB antenna only** | the N8R2 builds; no u.FL variant fitted | if the mask shell attenuates 2.4 GHz, there is no external-antenna fallback |
| L18 | **Flash writes stall the cache** | OTA/NVS writes disable it, and PSRAM shares that cache | audio must pause during a write; PSRAM is unreachable then |
| L19 | **Radio and audio share the CPU and the 2.4 GHz band** | one chip | coexistence under load is firmware tuning, not a hardware margin |
| L20 | **28 pixels are fixed by the port boards** | the chain is 10 onboard + 6 + 1 + 8 + 2 + 1 | extending the mask means chaining after the last port or using J5 |
| L21 | **Two independent LED channels, no more** | IO23 and IO19 | a third chain would need a spare pin that does not exist |

---

## 15. Failure modes

Ordered roughly by how likely they are to be seen in the field.

| # | Mode | Trigger | Symptom | Mitigation |
|---|---|---|---|---|
| F1 | **Brownout on a weak USB port** | 28 px bright + 545 mA charging on a 500 mA host | reset loop, flicker or stuttering, only when plugged in | rail guard plus a USB-present brightness cap; the battery cannot help — USB priority isolates it by design |
| F2 | **Hard reset at the current limit** | sustained >2.5 A (LM66200 build) | `VCC` collapses instead of sagging: a reset, not a dim | enforce the 1.6/2.0 A budget in firmware |
| F3 | **Polyfuse trip** | one pack fitted, >2 A sustained | supply capability halves, sag doubles, recovers on cooling | fit both packs, or hold ≤1.2 A with one |
| F4 | **Latch stuck on** | firmware hang with IO4 held high | cell drains to the pack's cutoff | never hold IO4 outside a deliberate restart; the watchdog and brownout then drop it for you |
| F5 | **Discrete-build thermal drift** | 2 A at 50 °C ambient | Rds rises → deeper sag → the guard cuts light; measured 87 °C at Q4 | LM66200 build, or a 1 A ceiling |
| F6 | **First pixel misses frames** | `VCC` at 4.7 V on USB (VIH 3.29 V vs a 3.3 V drive) | colour noise or a dead first pixel, clean on battery | keep the drive at 3.3 V, no extra series resistance; a level shifter if it shows |
| F7 | **Strip tail glitches** | long cable on J5 | the last pixels of a long strip mis-colour | shorter leads or a split at the connector |
| F8 | **SD mount or CRC errors** | long CLK trace, marginal card, poor contacts | "card not found" at boot, dropouts during playback | short equal CLK/CMD/D0, 10 k at the MCU, mount retries |
| F9 | **Download mode missed** | something holds IO2 high at reset | the ROM lands in `HSPI_FLASH_BOOT` and hangs | R23's 220 k makes IO2 low at reset; release `PROG` on power-up |
| F10 | **Speaker plugged into J1** | J1 is a 5 V input, not an amplifier output | with USB present Q5 drives 5 V into a 4 Ω coil: ≈1.25 A through Q5 and the port, and no sound. On battery alone nothing happens | different keying for J1 vs J3/J4, and silkscreen it |
| F11 | **One speaker in anti-phase** | a cable flipped on J3 or J4 | mono content cancels in the air; thin, distant sound | mark pin 1 on both connectors and on the harness |
| F12 | **Silent board with the "better" amplifier** | U4/U5 populated instead of U6/U7 | no sound at all | the module alternates carry their own bias and output; keep the DNP rule |
| F13 | **No console after assembly** | U9 (CH340) left unpopulated, or its supply branch faulted | no serial port appears | PORT2 + FTDI, `PROG` held while tapping `RESET` |
| F14 | **`PWR_SRC` unreadable** | the populate matrix ignored (R50 and the divider both fitted) | the flag reads high in both states | follow the matrix; the firmware validates it against the rail ADC at boot |
| F15 | **Wrong ADC attenuation** | firmware uses 0 dB | the cell channel clips at ≈4.0 V, so a full cell never reads higher | assert 2.5 dB in the driver; calibrate |
| F16 | **Mic silence** | JP3 open (right channel) but the firmware reads the left slot | captures contain nothing | bridge JP3 for left, or read both slots |
| F17 | **Charging below 0 °C** | no NTC | permanent capacity loss by lithium plating, no warning | do not charge cold; add an NTC to `TEMP` if the product must |
| F18 | **Phantom touches** | condensation or sweat on an unsealed board | spurious gestures, drifting ADC | conformal coat or gasket; the 3.3 V clamps already protect the inputs |
| F19 | **The mask lights up when charging** | USB insertion boots the board | unexpected show while plugged in | firmware: boot dark when the source is USB, or hold the latch |

---

## 16. Verify after layout

Check these against the routed board; each one is a capability that only exists if the layout allows
it. The rows that can be read from the files were verified on the 2026-11-18 revision; the ones that
need eyes or a meter are collected in `Production review.md` §9.

| # | Check | Pass condition |
|---|---|---|
| 1 | Antenna keep-out under the N8R2 | no copper or ground plane in the module's antenna zone; it is the only radio path |
| 2 | USB-C CC and VBUS | 5.1 k on CC1/CC2, VBUS short and wide, ≥10 µF at the connector |
| 3 | `VCC` bulk | 220 µF holds the 1.6 A transients; verify the drop at the amplifiers' pins, not at the capacitor |
| 4 | SD routing | CLK/CMD/D0 short, equal, with the 10 k pull-ups at the MCU; no stubs |
| 5 | I²S runs | BCLK/LRC length-matched between module and both amplifiers; the two amps share taps |
| 6 | Strip data | 330 Ω in series at the driver, not at the connector |
| 7 | Fuse and mux paths | cell → fuse → Q1/latch → mux → `VCC` is the only high-current loop; measure its resistance and compare with §7's 0.38 V at 1.6 A |
| 8 | Dividers | 100 n at each ADC pin, close to the module; keep the 76–82 kΩ nodes away from the RMT/LED return currents |
| 9 | Touch lines | 330 Ω + zener within a few mm of IO32; IO33's pull-up at the pin |
| 10 | Thermal | Q1/Q3/Q4 (or U10) have copper area; at 2 A the discrete build is the hot one |
| 11 | Latch hold | IO4 has no other load that could fight the hold through reset |
| 12 | Ground | analogue (dividers) and power (pixels) returns meet at one point near the battery |

---

## 17. Sources

- MAX98357A/AETE `SD_MODE` and `GAIN_SLOT` tables: `Datasheets/max98357a-max98357b.pdf` (repo root).
- CH340C UART bridge (U9): WCH CH340 family datasheet — the CH340G edition also documents the C
  variant, which is why it is the one used. Kept local, not vendored.
- PMOS load switcher qualification (losses, junction temperatures, the 470 Ω bleed, the LM66200
  comparison): `C:\Github\AleoExpress_KiCad_libs\PMOS load switcher\showcase\README.md` and the
  combined report it links.
- ESP32 restrictions (IO16/17 = PSRAM, 34–39 input-only, ADC2 vs Wi-Fi, RTC GPIO list):
  <https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/peripherals/gpio.html>
- SDMMC slot 1 pin map and speed modes:
  <https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32/api-reference/peripherals/sdmmc_host.html>
- Strapping pins and download mode:
  <https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html>
