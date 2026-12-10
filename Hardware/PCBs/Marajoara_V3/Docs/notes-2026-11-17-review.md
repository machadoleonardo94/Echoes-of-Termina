# Marajoara V3 — session notes, 2026-11-17

> **Status:** historical · verified 2026-11-20 · owner hardware

> **Snapshot (2026-11-17), annotated 2026-11-20:** the figures below describe the files as they were
> that day — 121 footprints, unrouted. The board as built has 155 footprints, 758 track segments, 185
> vias and 132 nets; see [`Production review.md`](Production%20review.md). All the design documents,
> `CAPABILITIES.md` included, now live in this folder.

Scope of this session, as agreed: **(1)** review the required pinout for the functions proposed
on the schematic, and **(2)** state what the schematic gets wrong against the ESP32's hardware
requirements. No schematic, layout, firmware or BOM file was modified; this file is the only
artefact.

## What this review is based on

- `Marajoara_V3.kicad_sch` (saved 2026-11-16 18:01) — the source of truth.
- Its netlist, exported with `kicad-cli 10.0`:
  `kicad-cli sch export netlist --format kicadxml -o <out.xml> Marajoara_V3.kicad_sch`
  → 124 components, 106 nets. Every statement below about what the schematic connects was
  read from that export, not from the layout.
- `Marajoara_V3.kicad_pcb` — only to measure how far the layout lags the schematic (see A3).
- `max98357a-max98357b.pdf` in this directory, for the amplifier's strap behaviour.
- Espressif references for the ESP32 restrictions (links in §4).

**The layout is behind the schematic, and only slightly.** Net-for-net, the layout matches the
schematic on all 106 nets except that **R35 and R37 are missing from it** (and D2, which is
deliberately excluded from the board). The layout is also still unrouted: 0 tracks, 0 vias,
0 copper zones. So the pinout below is the schematic's, and the layout has no revisions to
undo — only those two parts to add when it is rebuilt.

---

# 1. Required pinout, function by function

## 1.1 Verdict at a glance

| # | Function | Pins in the schematic | Pin choice | Function as drawn |
|---|---|---|---|---|
| 1 | microSD | CLK 14, CMD 15, D0 2 | ✅ correct (SDMMC slot 1 IO_MUX trio) | ⚠ 1-bit as intended; **IO2 strap handling is wrong** (E2) |
| 2 | Stereo speaker | BCLK 27, DIN 13, LRC 18 | ✅ correct (one bus, three pins) | ❌ **right-channel strap is outside the datasheet window** (1.2) |
| 3 | Microphone | BCLK 26, WS 25, SD 34 | ✅ correct (I²S1, input-only pin for data) | ✅ works as drawn |
| 4 | 2 digital LED outs | 23 (mask chain), 33 (strip port) | ✅ correct (two RMT-capable, non-strap outputs) | ⚠ logic-level margin at the top of the rail (1.4) |
| 5 | Rail voltage | 36 (ADC1_CH0) | ✅ correct (ADC1 only — ADC2 dies with Wi-Fi) | ⚠ divider sized for 4.2 V, rail reaches ≈4.6 V (1.5) |
| — | Housekeeping | 0, 19, 32, 4, 35, 21, 22, 1, 3 | ✅ mostly forced (see 1.6) | ⚠ CHRG has no pull-up while STDBY has two (E4) |

**The pin assignment itself is sound.** All five required blocks are served by pins that are
legal for the peripheral and free of the four reserved pins (16, 17, 5, 12). The failures found
are in the *straps and levels around* the pins — not in the choice of pins. That is a good
outcome for a pinout review: nothing has to move, several components do.

Budget after the schematic: 24 module GPIOs − 4 reserved (5, 12, 16, 17) = 20 assignable;
19 used; **IO39 (`SENSOR_VN`) is the only free pin**, and IO1/IO3 are held for the UART0 console
on `PORT1`.

## 1.2 Stereo speaker — the one real functional defect

The intent is right and cheap: both MAX98357A listen to `I2S_SPK_D`/`BCLK`/`LRC`, and each picks
its half of the stereo word from the voltage on `SD_MODE` at power-up. The schematic straps:

| Amp | Strap | Divider top | V(SD_MODE) | Datasheet window |
|---|---|---|---|---|
| U7 → J3 | R31 10 k | `VCC` | ≈0.91 × VCC | > B2 (1.4 V) ⇒ **Left** |
| U8 → J4 | R32 220 k | `VCC` | ≈0.31 × VCC | B1…B2 (0.77…1.4 V) ⇒ **Right** |

The problem is the reference. **`SD_MODE`'s trip points are absolute volts** (B0 ≈ 0.16 V,
B1 ≈ 0.77 V, B2 ≈ 1.4 V, with 1.245 V / 1.5 V spread), while the divider is ratiometric to
`VCC`. `VCC` is the battery rail behind the two PMOS pass elements — 4.2 V at full charge,
≈3.4 V near cutoff, and **≈4.6 V whenever USB is plugged** (via D5). With the pin's own 100 k
pull-down, U8's share works out to:

| VCC | V(SD_MODE) on U8 | Result |
|---|---|---|
| 3.7 V | 1.16 V | Right ✅ |
| 4.0 V | 1.25 V | at B2(min) — a coin toss |
| 4.2 V | 1.31 V | **above B2(min)** — chip-dependent |
| 4.6 V | 1.44 V | **above B2(typ)** — latches as **Left** ❌ |

So the right speaker only reliably plays the right channel while the cell is *low*; on a charged
cell, and definitely while charging, both amplifiers latch left and the product becomes
mono-left. It is the kind of defect that passes a bench test on a half-discharged pack and fails
in the field — and the comparator spread means it fails per-unit, not per-design.

This is not fixable by re-picking R32, which is what makes it a design decision rather than a
value tweak. For the right channel to be guaranteed for *every* chip, V(SD_MODE) must stay
inside the intersection of all units' windows, i.e. **0.825 V < V < 1.245 V** (B1 max to B2 min),
and the pin's pull-down itself spreads 92…108 k. Requiring that over `VCC` ∈ [3.4, 4.6] V gives:

- at 4.6 V, R_int 108 k: need R > 291 k
- at 3.4 V, R_int 92 k: need R < 287 k

— an empty interval. **No resistor works with the divider referenced to `VCC`.**

The fix is one net: reference both `SD_MODE` dividers to **3.3 V** instead of `VCC` (R31/R32 top
to `+3.3V` or `3V3MCU`). Then R32 = 220 k gives 0.97…1.09 V across the pull-down spread —
inside the guaranteed window with ~150 mV on each side, and completely independent of cell
voltage and USB. That is also the configuration the datasheet describes (a pull-up from the
3.3 V logic supply, `DDIO`). Side benefit: `SD_MODE` then always sits below the amp's VDD, so
the pin can never be pushed toward its input limit while the rail is high.

If you would rather have the strap visible and re-strappable, use a 3-position solder jumper in
the same pattern as JP2/JP3: pad 3 to VDD (left), pad 1 through 220 k to 3V3 (right), and open =
the pin's own pull-down ≈ 0 V = shutdown, which also gives you a per-channel mute for bench work.

Note the contrast with the gain straps, which are *fine*: `GAIN_SLOT`'s trip points are ratios
of VDD (3 dB = 0.65…0.85 × VDD, 6 dB = 0.9…1.0 × VDD, 9 dB = 0.4…0.6 × VDD), so driving them
from `VCC` is correct by construction. Only `SD_MODE` mixes an absolute threshold with a
ratiometric divider. (One check while you are there: the JP2/JP3 "100 k ⇒ 3 dB" position is only
3 dB if `GAIN_SLOT`'s internal bias is ≈33 k; at 100 k it would land at 0.5 × VCC, which is the
9 dB window — same as leaving the jumper open. The EC table does not publish that internal
value, so confirm it before taping out.)

## 1.3 microSD — pins right, strap wrong

CLK/CMD/D0 on **14/15/2** is the correct and only convenient choice: those are SDMMC slot 1's
IO_MUX pins (slot 0 is GPIO6–11 plus GPIO5/16/17). 1-bit is the right depth — 4-bit needs IO12,
which is one of the reserved pins, and 1-bit at 20 MHz is ~2.5 MB/s against a 320 kbit/s audio
stream. D1/D2/D3 are pulled up at the socket (R14/R9/R10) and never reach the MCU, which
satisfies the SD physical layer without spending pins.

The defect is on the same net as D0. **R13 (10 k to +3.3 V) holds IO2 high at reset**, and IO2
is a strapping pin: the ROM needs GPIO0 *and* GPIO2 low to enter the serial bootloader, and
GPIO0-low with GPIO2-high lands in `HSPI_FLASH_BOOT`, which esptool documents as a boot failure
("check GPIO2"). The schematic's workaround is BT3, wired **D0 ↔ PROG**: it lets the user short
IO2 to IO0 and pull both down with BT1. Consequences:

- entering download mode takes **two buttons at once** (BT1 + BT3) plus a reset (BT2);
- **pressing only `PROG` during power-up can wedge the boot** — and `PROG` is the user's
  play/pause button, so this is reachable by accident;
- there is no DTR/RTS path anywhere (E6), so nothing can automate the sequence;
- pressing BT3 while the card is mid-transaction shorts a live data line into GPIO0.

Options are laid out in §3, D2. My preference: **R13 10 k → 220 k**. Against the pin's ~45 k
internal pull-down that holds IO2 at ≈0.56 V at reset — below VIL (0.825 V), so BT1 alone enters
the ROM loader and DTR/RTS automation becomes possible — while still terminating D0 for the card.
The usable window is R > ~135 k (any lower and IO2 reads high again) and it stays valid even if
the internal pull-down spreads 30…60 k, so 220 k sits comfortably inside it. It is weaker than
the 10–100 k the SD spec suggests for a data line, but D0 is only high-Z at idle, and the driver
can also enable the pad's internal pull-up if the card ever complains.

## 1.4 The two LED outputs — correct pins, one margin note

`Mask_out` (IO23) → R27 330 → S1 … S10 → `TOP1` → `EYE1` → `BOTTOM1` → `MID1` → `EYE2`: one
channel for the whole mask. `Strip_out` (IO33) → R34 330 → J5: a second, independent channel for
an external strip. Both pins are ordinary outputs (not strapping, not input-only, not console)
and both can be RMT channels — the correct way to pick LED pins on an ESP32. Note that the
second channel is the last one available this way: IO39, the only free pin, cannot drive.

Margin note: the pixels are powered from `VCC` (≈3.4…4.6 V), so their VIH = 0.7 × VDD is
2.4…3.2 V against a 3.3 V drive. Fine on battery; ~3.2 V at 4.6 V is inside spec but with almost
no noise margin, and the 330 Ω series resistor is sized for cable, not for level shifting. If
field units show dead first pixels when plugged in, that is where to look.

## 1.5 Rail sense — right pin, ratio needs one more term

IO36 = `SENSOR_VP` = ADC1_CH0 is the right pin: ADC1 is mandatory because every ADC2 pin is
unavailable while Wi-Fi runs, and 32/33/34/35 were already committed. The divider
R20 100 k → R21 220 k → R23 100 k gives 0.238 × VCC with C11 100 n at the pin, which is a good
pattern — the 76 k Thevenin source is far above what the SAR ADC likes, but the 100 n makes it a
sampled reservoir (τ ≈ 7.6 ms), so a once-a-second read is unaffected. (Do not read it faster
than ~every 50 ms.)

The sheet's own annotation says `V(ADC) < 1050 mV` with `V_reg(max) = 4.2 V`. **`VCC` is not
capped at 4.2 V**: with USB plugged it sits at ≈4.6 V, so the pin sees **≈1.10 V**, 5 % over the
stated bound and in the compressed top of the 2.5 dB attenuation range. Either size the divider
for 4.6 V (e.g. R21 → 240 k gives 0.227, i.e. 1.04 V at 4.6 V) or decide that the firmware uses
the Arduino default 11 dB range and update the annotation. Either is fine; the current note is
simply inconsistent with the rail it measures.

## 1.6 Housekeeping

- **PROG (IO0)** is the boot strap doubling as a user button — see E10.
- **EXT (IO19)** takes the touch module and BT4 through R18/R19 — see E3 for the level.
- **Latch (IO32)** is the correct and only choice: `rtc_gpio_hold_en()` needs an RTC GPIO, the
  RTC set is 0, 2, 4, 12, 13, 14, 15, 25, 26, 27, 32, 33, 34, 35, 36, 39, and after 12 is
  reserved and the rest are spent, 32 is the last output-capable one.
- **CHRG (IO4) / STDBY (IO35)** carry the charger flags with the status LEDs acting as the
  pull-ups (R15 2.2 k from the charger's VCC pin) — see E4; as drawn, STDBY has two pull-up
  resistors in parallel and CHRG has none.
- **I²C (21/22)** with 2.2 k pull-ups to +3.3 V and a 3.3 V pin on `PORT2` — correct and safe.
- **UART0 (1/3)** on `PORT1` pin 2/3, with D2 (SS14) to +5V on pin 1 but marked DNP, so the port
  is a 3-wire console — see E6.

---

# 2. What the schematic gets wrong on ESP32 hardware requirements

Ordered by what would hurt most. "Requirement" is the module/chip constraint; "as drawn" is the
schematic; "fix" is the smallest change that satisfies it.

### E1 — Reserved pin 16 is connected (must be NC)
**Requirement:** on a PSRAM module, GPIO16/17 are the PSRAM die's CS/CLK; ESP-IDF marks them
SPI0/1 and says they "should not be used for other purposes". All four reserved pins must be
bare.
**As drawn:** IO17 (pin 28) is NC ✅, IO5 and IO12 are NC ✅, but **IO16 (pin 27) has R24 10 k to
+3.3 V** and nothing else (`Net-(U2-IO16)` = U2.27 + R24.2).
**Cost:** nothing good. If the module's pad is bonded, it is a 10 k load on PSRAM CS (≈330 µA
for every asserted CS, plus a stub on a 80 MHz SPI line); if it is not bonded, it is dead copper.
**Fix:** delete R24. If the pull-up is deliberate (keeping PSRAM deselected while the ESP32 is
in reset), say so in a sheet note and keep the value in the 100 k range — an unlabelled stub on
the one pin class this board exists to protect is the thing to avoid.

### E2 — GPIO2 is strapping and is held high at reset
See §1.3. **Requirement:** GPIO0 and GPIO2 both low to enter the serial bootloader; GPIO2 high
with GPIO0 low is not a valid boot mode.
**Fix:** R13 → 220 k, and re-render BT3 as a BOOT button to GND (or drop BT3 if R13 does the
job). Decide before routing, because BT1/BT3 placement depends on it.

### E3 — IO19 is driven above the pad's absolute maximum
**Requirement:** any GPIO: −0.3 … 3.6 V absolute maximum; VIH = 0.75 × VDD.
**As drawn:** `TOUCH1` (a socket) and BT4 both come from **`+BATT`**, through R18 10 k into
R19 100 k to GND. At 4.2 V that is **3.82 V** on IO19 — 0.22 V over the pad limit and over
VDD+0.3, so the ESD clamp takes the difference (tens of µA through R18): survivable, but out of
spec. At nominal 3.7 V it is 3.36 V — inside, but with the same thin margin.
**Fix:** power `TOUCH1` from `3V3MCU` (then the divider only attenuates, and a touch module that
drives to 3.3 V needs no divider at all), or keep the BATT feed and change R19 to 33 k
(4.2 V → 3.1 V).

### E4 — Input-only pin 35 has to be pulled up externally, and the pull-ups are lopsided
**Requirement:** GPIO34–39 have **no internal pull-up or pull-down**; an open-drain input on
them needs an external resistor. GPIO4 (CHRG) does have an internal pull-up available.
**As drawn:** `STDBY` carries **R35 100 k and R37 100 k in parallel to +3.3 V** (50 k), while
`CHRG` carries **no resistor at all** — its only pull-up is D4 + R15 through the LED, so its
released level is LED-leakage defined (≈2.7…3.5 V, near VIH 2.475 V). Given that the layout is
missing exactly R35 and R37, this looks like an unfinished edit rather than intent.
**Fix:** one 100 k per net. Put R35 on `STDBY` (required — IO35 cannot self-pull-up) and move
R37 to `CHRG` (then IO4 does not depend on its internal pull-up either, and both flags read the
same way). This also removes the 2× parallel 100 k.

### E5 — EN's RC delay is far shorter than the reference design
**Requirement:** EN must stay low until the 3.3 V rail is stable; Espressif's DevKitC reference
uses 10 k + 1 µF (≈10 ms).
**As drawn:** R5 10 k + C6 **100 n** ⇒ EN crosses VIH ≈1.4 ms after the rail starts.
**Fix:** C6 → 1 µF, or verify on a bench unit that 3V3MCU is settled within 1 ms (the AP2112K
plus 10 µF makes that plausible). Cheap either way; worth deciding explicitly rather than by
accident.

### E6 — No DTR/RTS, so nothing can put the board into download mode automatically
**Requirement:** production programming needs EN + GPIO0 under host control (DTR/RTS), and on
this design GPIO2 too (E2).
**As drawn:** `PORT1` is a 4-pin DF13 (5 V via DNP D2, RX0, TX0, GND). No DTR/RTS, no BOOT pad.
Every board has to be programmed by hand: hold BT1 + BT3, tap BT2, release.
**Fix:** decide the programming story now, while the layout is open — e.g. a 4-pad pogo footprint
(3V3, GND, EN, IO0) on the back side, or accept manual flashing and make BT1/BT3 reachable
together. Combined with E2's R13 fix, adding one EN/IO0 pair would make the port automatable.

### E7 — ADC headroom assumes a rail that the board does not have
See §1.5: 0.238 × 4.6 V = 1.10 V against the sheet's own 1050 mV assumption. Decide attenuation
in firmware and make the annotation match the real rail.

### E8 — VBUS has no decoupling
**Requirement:** ESP32-class boards put 4.7–10 µF + 100 n on the incoming 5 V for hot-plug
transients; here `+5V` (VBUS, Q3/Q4 gates, R16, D5) carries **no capacitor at all** — all bulk
sits after D5/R16, so the charger's VCC pin sees the plug-in step through 0.22 Ω.
**Fix:** 10 µF + 100 n at the USB-C connector. (Also note R22 470 Ω bleeds the 5 V rail at
≈10 mA whenever USB is connected — presumably deliberate to turn Q3/Q4 on quickly when USB is
pulled, but it is 10 mA of nothing while charging.)

### E9 — JTAG is gone, and that should be a written decision
GPIO12–15 are the JTAG pins, and the design spends **GPIO13 (I²S DIN), GPIO14 (SD_CLK) and
GPIO15 (SD_CMD)** on purpose. That is a fine trade (UART0 is exposed on `PORT1`), but it means no
in-circuit debugger ever, so the UART console and the boot log matter more. The boot log is
enabled by IO15's 10 k pull-up (MTDO high) ✅ — keep that resistor.

### E10 — GPIO0 is a user-facing button
`PROG` is both the boot strap and the play/pause gesture button. With E2 as drawn, a user who
presses play/pause while powering up gets `HSPI_FLASH_BOOT` and a dead device until reset. After
the E2 fix it "only" gets stuck in the ROM loader. Either way it is a support ticket.
**Fix (choose one):** keep GPIO0 as a service pad and move the play/pause gesture to the
touch/`EXT` input; or accept it and document "release PROG when powering on". This is a product
decision, but it belongs to this schematic revision because it decides whether BT1 is a user
button or a service button.

### E11 — USB presence bypasses the power latch
Not a violation, but a consequence to state: `VCC` is fed from `+5V` through D5 regardless of
Q1/Q3/Q4, so **plugging USB powers the whole board and boots the ESP32** even with the latch
off — there is no "charging, off" state. The TP4056 is enabled whenever VBUS is present (CE tied
to VCC), so a phone charger will both charge and run the mask. Confirm that is the intent; if you
want a charge-only state, the D5/Q4 path needs a switch the firmware (or a jumper) can break.

### E12 — Leftovers that should not reach copper
- **U4/U5** (module-style MAX98357A alternates) are half-wired in the schematic: their DIN,
  BCLK, LRC, GAIN and supply are connected, but **Out+/Out− are NC and the SD pin is NC** — so
  populating them instead of U7/U8 produces a silent board. Either complete them or mark them
  DNP in the sheet so nobody builds that variant.
- **R33 0 Ω** is dangling on both pins (two single-node nets). Delete it or connect it.
- **D2** is DNP but leaves `PORT1` pin 1 as dead copper; if the port must supply 5 V to an
  adapter, fit it, otherwise document that the port is 3-wire.
- The symbol's footprint field points at **ESP32-WROOM-32UE** while the value/BOM says
  **ESP32-WROOM-32-N8R2**. Same outline, different antenna (IPEX vs PCB antenna, with its copper
  keep-out). Confirm which one is bought before the layout is built around it.

---

# 3. Decisions to settle before routing

Short list, in the order I would take them.

- **D1 — Stereo strap (blocks the feature).** Move R31/R32's top from `VCC` to `+3.3V`.
  Everything else about the audio path is already correct.
- **D2 — Download-mode story (blocks flashing and BT placement).** Pick: (a) R13 220 k and BT3
  becomes a normal BOOT-to-GND button; (b) R13 220 k and BT3 deleted (one button: BT1);
  (c) keep as drawn and document the two-button sequence. I recommend (b) plus E6's pogo pads.
- **D3 — IO16's R24.** Delete (recommended) or annotate.
- **D4 — CHRG/STDBY pull-ups.** One 100 k each, R35 on STDBY and R37 moved to CHRG.
- **D5 — IO19 level.** `TOUCH1` to 3V3MCU, and/or R19 → 33 k.
- **D6 — ADC divider top value.** 220 k → 240 k, or keep and fix the annotation to match 4.6 V.
- **D7 — PROG as a user button.** Product decision (E10).
- **D8 — Programming interface.** Pogo pads or manual, and whether `PORT1` stays 3-wire (E6).
- **D9 — EN capacitor.** 100 n → 1 µF or bench-verify (E5).
- **D10 — VBUS bulk cap** (E8) and the two schematic leftovers (E12).

Nothing in D1–D10 moves a GPIO. That is the useful headline: **the pinout can be agreed as it
stands**, and the routing can start as soon as D1–D5 are settled.

---

# 4. Appendix

## A1 — Pin table as drawn (from the schematic netlist)

| GPIO | Module pad | Net | Function | Constraint check |
|---|---|---|---|---|
| 0 | 25 | `PROG` | boot strap + play/pause button | strap: 10 k pull-up ✅, user-reachable ⚠ (E10) |
| 1 | 35 | `TX0` | UART0 TX → PORT1.3 | console |
| 2 | 24 | `SD_D0` | SDMMC D0 | strap held high ❌ (E2) |
| 3 | 34 | `RX0` | UART0 RX → PORT1.2 | console |
| 4 | 26 | `CHRG` | TP4056 CHRG# | no external pull-up ⚠ (E4) |
| 5 | 29 | — | **reserved** | NC ✅ |
| 12 | 14 | — | **reserved** | NC ✅ |
| 13 | 16 | `I2S_SPK_D` | MAX98357A DIN | ✅ |
| 14 | 13 | `SD_CLK` | SDMMC CLK | IO_MUX slot 1 ✅ |
| 15 | 23 | `SD_CMD` | SDMMC CMD | strap must be high: 10 k pull-up ✅ |
| 16 | 27 | `Net-(U2-IO16)` | **reserved** | R24 10 k ❌ (E1) |
| 17 | 28 | — | **reserved** | NC ✅ |
| 18 | 30 | `I2S_LRC` | MAX98357A LRCLK | ✅ |
| 19 | 31 | `Button_GPIO` | touch / BT4 input | 3.82 V at 4.2 V cell ❌ (E3) |
| 21 | 33 | `SDA` | I²C → PORT2 | 2.2 k ↑ ✅ |
| 22 | 36 | `SCL` | I²C → PORT2 | 2.2 k ↑ ✅ |
| 23 | 37 | `Mask_out` | WS2812B chain S1…S10 → ports | ✅ |
| 25 | 10 | `I2S_MIC_WS` | INMP441 WS | ✅ |
| 26 | 11 | `I2S_MIC_BCLK` | INMP441 SCK | ✅ |
| 27 | 12 | `I2S_SPK_BCLK` | MAX98357A BCLK | ✅ |
| 32 | 8 | `latch_enable` | PMOS hold (RTC GPIO) | ✅ only RTC pin left |
| 33 | 9 | `Strip_out` | external strip (J5) | ✅ |
| 34 | 6 | `I2S_MIC_D` | INMP441 SD | input-only ✅ |
| 35 | 7 | `STDBY` | TP4056 STDBY# | needs external pull-up: 2×100 k ⚠ (E4) |
| 36 | 4 | `ADC1_0` | rail divider | ADC1 ✅, ratio ⚠ (E7) |
| 39 | 5 | — | free | ADC1_CH3, input-only |

## A2 — Reserved / unused, as drawn

NC in the schematic: IO5, IO12, IO17, IO39, module pin 32 (NC), and the flash/SDIO6–11 pins
(pads 17–22). IO16 has R24. The UART0 pair is on the `PORT1` header.

## A3 — Layout vs schematic

Netlist comparison, 106 nets: identical except `STDBY` (schematic adds R35 + R37) and
`Net-(PORT1-Pin_1)` (schematic adds D2). Components: 124 in the schematic, 121 in the layout →
missing **R35, R37, D2**. No other difference. Layout is unrouted (0 segments, 0 vias, 0 zones).

## A4 — Note on the previous session's file

`PINOUT.md` (written before the schematic was treated as the source of truth) is superseded by
this file. Its F1/F2/F3 correspond to E1/E2/E3 here. F4 (no pull-up on STDBY) is resolved — the
schematic does carry R35/R37, the layout just has not got them yet. F9 is **confirmed, not
resolved**: the schematic really does route IO33, IO4 and IO35, so the README's "planned" rows
are stale. F5–F8 and F10 stand as written. That file was left untouched, per this session's
instruction.

## A5 — References

- ESP32 GPIO restrictions (16/17 = SPI0/1, 34–39 input-only, ADC2 vs Wi-Fi, 12–15 = JTAG):
  <https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/peripherals/gpio.html>
- Strapping pins, GPIO2 and download mode:
  <https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html>
- SDMMC slot 1 IO_MUX pin map (14/15/2/4/12/13):
  <https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32/api-reference/peripherals/sdmmc_host.html>
- MAX98357A `SD_MODE` trip points and channel select (Table 5, absolute volts), `GAIN_SLOT`
  (Table 8, ratios of VDD): `max98357a-max98357b.pdf` in this directory.

---
---

# Update — revision 2 (saved 15:38, same day)

The schematic was re-saved at 15:38 and re-exported (139 components, 147 nets; KiCad also reports
"the schematic has annotation errors" — see U1.2). This section records what the revision does,
answers the four open questions, and re-statuses the earlier findings.

Changes read from the sheet: CH340 pair added (U9 CH340G left unwired, U10 CH340C wired), F1/F2
polyfuses per pack connector, R18 100 k in series with R32 (SD_MODE now 320 k from `VCC`), R24
deleted, second ADC on IO39 taken from `V_EN`, rail divider changed to 220 k/220 k/100 k, IO35
freed, BT5 + TOUCH2 wired through R38/R44, BC847 auto-reset pair Q1/Q5, Q6 added, `VUSB` net
introduced, and D8–D11 / R33–R44 renumbered.

## U1 — Two defects to clear before routing

### U1.1 `VUSB` has no source (critical)

`VUSB` = **D8.A, Q4.G, Q6.G, R39 (470 Ω to GND)**. That is all. No pin of J2 is on it, and `+5V`
(VBUS, R16, R19, D2, J1) is a different net.

So `VUSB` sits at 0 V permanently, and the whole USB branch is dead:

- Q4 and Q6 are **permanently on** (gates at 0 V), so the battery is always connected to `VCC`;
- **D8 never conducts**, so USB can never feed `VCC`;
- on a flat cell, USB gives no 3V3 → the CH340 never enumerates → **a discharged device cannot be
  programmed**, which is the opposite of why the bridge was added;
- the rail ADC can never see ≈4.6 V, so "USB present from the rail voltage" can never fire.

**Fix:** the power symbol at line 30925 should be `+5V`, not `VUSB`. That single change restores the
intended behaviour: USB present → Q4/Q6 off → the pack is isolated from `VCC`, D8 feeds `VCC`
at ≈4.6 V, and the two ADCs then read exactly what you designed them to read (`VCC` = 4.6 V with
USB, `V_EN` = the cell either way).

If instead you want the static "charges while running" topology, delete Q4/Q6/D8 and sense VBUS
separately — **IO35 is now free and input-only**, which makes it a natural VBUS-present input
through a 100 k/100 k divider.

### U1.2 D10 and R42 are each placed twice (the annotation error)

Evidence from the netlist: `D10.1` is on **both** `Button_GPIO` and `Net-(D10-K)`; `D10.2` is on
**both** `Button_GPIO` and `GND`; `R42.1` is on both `latch_enable` and an unconnected net, `R42.2`
likewise. The schematic contains two symbols carrying the reference D10 and two carrying R42.

If that reaches the PCB, pad 2 of D10 is claimed by two nets — `Button_GPIO` and `GND` — so the
EXT input ends up shorted to ground (or the update silently keeps whichever net KiCad likes), and
the latch line through R42 can end up disconnected.

**Fix:** delete the strays (the D10 whose anode sits on GND and the fully unconnected R42), or run
Annotate, then re-export and confirm no pin appears on two nets.

## U2 — Answers to the four questions

### Q1 — CH340G vs CH340C: **CH340C**

Same SOP-16, same pinout for every pin you use; the difference is the clock. CH340G needs a 12 MHz
crystal plus two 22 pF caps on XI/XO (pins 7/8). CH340C has an internal oscillator, and pins 7/8
are NC — which is exactly how U10 is already drawn.

- Saves 3 parts, 3 placements and the only oscillator net on an RF board. Net cost is lower even
  though the die costs a few cents more.
- Baud tolerance from the internal RC is fine at 115200–921600 (a UART tolerates ~±2 %).
- No EEPROM — only matters if you want a custom VID/PID, which needs the CH340B.
- Check LCSC stock for CH340C in SOIC-16 before committing; that is the only real risk.
- **U9 is currently a fully unconnected symbol** (every pin NC). Delete it once you commit, or it
  will still claim a footprint.

Two notes on the bridge as drawn:

- **The auto-reset circuit is correct.** Q1/Q5 with R22/R24 is the cross-coupled pair: Q1.B and
  Q5.E on ~DTR, Q1.E and Q5.B on ~RTS, collectors on EN and IO0. Verified pin by pin. It also
  remains safe when a terminal raises both lines at once.
- **Power domain.** The CH340 sits on the always-on `+3.3V`, so its oscillator and USB PHY run
  even with no cable attached — on a battery mask this is probably the largest always-on consumer
  after the LEDs (datasheet operating current is ~12 mA; the disconnected state will be some
  fraction of that). Measure it on the bench; if it matters, gate the bridge's 3.3 V with a small
  PMOS driven by VBUS. Add a local 100 n at pin 16, and consider a TVS on D+/D− now that the
  connector is a cable-exposed interface.

### Q2 — PSRAM pins: **leave them open, no pull-up or pull-down**

Your deletion of R24 is right, and nothing replaces it:

- the PSRAM die is **inside the module** (the same reason GPIO6–11 are not yours), so on a PSRAM
  variant the 16/17 pads lead nowhere useful — you cannot bias the PSRAM from them;
- CS and CLK are driven **push-pull** by the ESP32; they are only undriven during reset, when the
  PSRAM is also undriven and does not need a defined CS to come up. Espressif's own module
  reference designs put nothing on these lines;
- a pull-up would cost ~330 µA whenever CS is asserted, add a stub to an 80 MHz line, and put
  copper on the one pin class this board exists to keep clean. "Open" here is a specified state,
  not neglect.

Keep the no-connect flags (so DRC stays quiet) and keep the `pinout.h` invariant that refuses 16/17
whenever PSRAM is enabled. If a plain non-PSRAM module is ever fitted, 16/17 become ordinary GPIOs
— the board should still not start relying on them.

### Q3 — R18 100 k + R32 220 k (320 k): **keeps the fix, and moves the failure somewhere harmless**

`V(SD_MODE) = VCC × R_int / (R_int + 320 k)` with R_int 92…108 k, i.e. 0.223…0.252 × VCC:

| VCC | V(SD_MODE) | Latches as |
|---|---|---|
| 4.6 V (USB) | 1.03–1.16 V | Right ✅ (85 mV under B2) |
| 4.2 V (full) | 0.94–1.06 V | Right ✅ |
| 3.9 V | 0.87–0.98 V | Right ✅ |
| 3.7 V | 0.83–0.93 V | Right, at the edge |
| 3.5 V | 0.78–0.88 V | Right or (L+R)/2 |
| 3.3 V | 0.74–0.83 V | mostly (L+R)/2 |

The right channel is guaranteed from about **3.70 V up**, and 3.5 V is where the AP2112K stops
holding 3.3 V anyway — so in practice the strap is correct for the entire usable discharge curve.
Compare with the previous 220 k, which was only safe *below* 3.98 V and latched **Left** above
≈4.48 V, i.e. across most of the pack and all of USB. The failure mode has gone from "both speakers
play the left channel" to "mono mix at the last sliver of the battery", which is the right kind of
trade.

If you want zero doubt instead: reference the divider to **+3.3 V and delete R18** — 220 k alone
gives 0.97–1.09 V, dead centre of the window. Do **not** keep 320 k on 3.3 V: that lands at
0.74–0.83 V, i.e. in the mono window.

Housekeeping: `R18` was the button divider's 10 k in revision 1 and is now the SD_MODE series
resistor. Any note or BOM that says "R18 10 k" is stale.

### Q4 — 420 k sensing resistor: 10 µA, i.e. **45 years**

- `I = 4.2 V / 420 k = 10 µA`; 4000 mAh ÷ 10 µA = **400 000 h ≈ 45.6 years**;
- per day that is 0.24 mAh = **0.006 % of capacity per day**;
- and with the latch off it is **zero**, because Q3 isolates `V_EN` — your reasoning is right;
- for context, the cell's own self-discharge is 1–3 %/month ≈ 40–120 mAh/month (1.3–4 mAh/day), so
  the divider is 6–18 % *of the self-discharge*. The rail divider (540 k, only while `VCC` is up)
  adds 7.8 µA.

The dividers are not the drain to worry about. The board's real always-on consumers are:

| Load | Current | Per day |
|---|---|---|
| 420 k battery divider | 10 µA | 0.24 mAh |
| 540 k rail divider | 7.8 µA | 0.19 mAh |
| **D9 (VCC indicator, R36 2.2 k)** | **0.73–0.91 mA** | **17–22 mAh** |
| **D1 (3V3 indicator, R6 2.2 k)** | **≈0.6 mA** | **14 mAh** |
| CH340 on 3.3 V | mA-class, unmeasured | — |

The two power LEDs together are ~1.5 mA ≈ **36 mAh/day ≈ 0.9 % of a 4000 mAh pack per day**, about
140× the divider. If the mask can sit unused with the latch on, take R6/R36 to 10 k (≈0.15 mA each)
or drop D1 entirely — that is worth far more than any divider change.

## U3 — Status of the earlier findings

| Earlier | Status in revision 2 |
|---|---|
| **E1** IO16 pull-up | ✅ resolved — IO16 is NC |
| **E2** GPIO2 strap / BT3 | ❌ **open, and now it blocks a feature that exists**: the CH340 can reset the board but cannot put it in the ROM loader while R13 holds IO2 high |
| **E3** IO19 over absolute max | ❌ **worse** — see N3 |
| **E4** CHRG/STDBY pull-ups | superseded by "firmware ignores charger state", but see N5/N6 |
| **E5** EN RC 1.4 ms | unchanged; harmless now that the bridge drives EN directly |
| **E6** no DTR/RTS | ✅ resolved — correct cross-coupled pair |
| **E7** ADC headroom | ✅ resolved — rail divider now 0.185 × VCC (0.85 V at 4.6 V) |
| **E8** VBUS decoupling | ❌ still no capacitance on `+5V` |
| **E9** JTAG | still a documented trade |
| **E10** GPIO0 as user button | open (product decision) |
| **E11** USB bypasses the latch | **inverted** — as drawn USB cannot power the board at all (U1.1) |
| **E12** leftovers | U4/U5 still half-wired; U9 new; R33 resolved |

## U4 — New findings from this revision

**N3 — IO19's level problem got worse.** BT5 now reaches the pin through R38 **2.2 k** (R40 100 k
only defines the released state), so a press puts ≈4.2 V on IO19 — up to ~270 µA into the clamp if
the clamp holds at the 3.6 V limit, and less in practice. TOUCH2 must stay on `+BATT` (it has to
wake the latch when the board is off), and its output now reaches IO19 through **R44 330 Ω** — up to
1.5–1.8 mA into the clamp for as long as a finger is on it. **Fix, one divider for both:** 10 k in
series (replace R38 and R44) and 33 k from IO19 to GND → 3.22 V at 4.2 V, a defined low when
released, and R40 becomes unnecessary.

**N4 — CH340 power domain** — see Q1.

**N5 — IO4 is still on `CHRG` while IO35 was freed.** If the firmware no longer reads charger state,
free IO4 as well: it becomes a second spare pin (ADC2 only, so digital use). Decide both together.

**N6 — R35/R37 are now vestigial.** With STDBY no longer on the MCU, two 100 k pull-ups to 3.3 V
serve nothing (the LEDs already have their path through R15). Delete them, or keep one and use it
on `CHRG` if IO4 stays.

**N7 — U9 (CH340G) is a fully unconnected symbol.** Delete it after choosing, or mark it excluded
from BOM *and* board, so it does not claim a footprint.

**N8 — BT3/R13 now block the auto-reset.** This is the last thing between you and one-click flash:
R13 → 220 k makes IO2 read 0.56 V at reset, and BT3 can then be deleted or become a BOOT-to-GND
button. Until then the CH340 resets the board into `HSPI_FLASH_BOOT`.

**N9 — U2 is now the -32U (u.FL) variant.** External antenna only; confirm the pigtail route and
clearance in the enclosure. (The value still says `ESP32-WROOM-32-N8R2` — keep the value and the
footprint consistent, since the two variants differ at the antenna.)

**N10 — C8 is drawn with a `C_THT_RECT` (through-hole) symbol** on an otherwise SMD board. Check
whether that is intended.

**N11 — Polyfuse sizing.** Peak load is 10 WS2812B (≈600 mA) + two MAX98357A (≈1 A peaks) + ESP32
(≈0.5 A) ≈ 2 A, so specify hold ≥1.5–2 A, else the fuses trip on LED transients. At 1 A expect
0.05–0.15 Ω → 50–150 mV of rail drop, which lands in the `V_EN` battery reading: sample the battery
at low LED current, or compensate.

## U5 — Pin budget, corrected

My earlier count said 24 GPIOs on the module; it is **26** (0–5, 12–19, 21–23, 25–27, 32–36, 39).
Revision 2 spends:

| | Count |
|---|---|
| GPIOs on the ESP32-WROOM footprint | 26 |
| reserved (5, 12, 16, 17) — all NC ✅ | 4 |
| used by function + console | 21 |
| **free** | **1 — IO35** (+IO4 if you free CHRG) |

IO39 is no longer free: it is the battery ADC. If you want the VBUS-present input from U1.1, IO35
is exactly the pin for it.

---
---

# Update 2 — revision 3 (saved 16:02), and the PMOS switcher report

## U6 — Correction: the `VUSB` finding, after reading the report

I read `C:\Github\AleoExpress_KiCad_libs\PMOS load switcher\showcase\README.md` (and the circuit
figures). My U1.1 read the netlist correctly but drew the wrong conclusion, and the report says
why.

The gate node is *supposed* to be defined by leakage when USB is absent. From §05: D9's reverse
leakage is **the only current into the node** and R13 is **the only path down**; as temperature
rises the leakage lifts `V(VUSB)`, `|VGS|` collapses, the pair conducts worse, which raises the
drop and the leakage again. The qualified answer is the bleed value: **470 Ω** holds the node at
0.615 V at 50 °C (vs 1.28 V at 1.1 kΩ, and 2.2 kΩ failed), buying 45 °C of Q4 junction and a
graceful response to a 5× leakage error. So "R39 pulls it down and the reverse-biased D8 perturbs
Q4's operating point" is the designed behaviour, not a defect — and per §03 the board keeps
running from the cell regardless.

What was actually wrong last revision was only that **nothing could raise the node**, so USB could
never take priority or feed `VCC`. That is now fixed: `VUSB` = J2 VBUS + J1 + D8.A + Q4.G + Q6.G +
R39 (470 Ω) + R45, and `+5V` no longer exists as a supply.

**Marajoara V3's power path is now the qualified circuit, one for one:**

| Reference report | Marajoara V3 | Role |
|---|---|---|
| Q1 | Q3 (S = +BATT, D = `V_EN`, G = Q2/R41) | cell latch, blocks reverse current |
| Q3/Q4 | Q6/Q4 (G = `VUSB`) | USB-priority pair, gates on the bleed node |
| D9 SS34 | D8 SS34 (A = `VUSB`, K = `VCC`) | USB ORing only |
| R13 470 Ω | R39 470 Ω (`VUSB` → GND) | the bleed that sets the operating point |

The 470 Ω costs ~10.6 mA / 39 mW from USB while plugged, exactly as §06 states, and nothing from
the cell. V3's load (≈0.6 A of pixels + two 1.5 W amps) is well under the 2 A the report qualifies,
so the thermal corner is comfortable.

## U7 — Designator remap (everything moved in the annotation)

The whole sheet was re-annotated, so the numbers in §1–§U5 of this file no longer match. Key parts:

| Was | Now | Part |
|---|---|---|
| U2 | U2 | ESP32-WROOM-32 |
| U6 | U1 | TP4056 |
| U1 | U3 | AP2112K-3.3 |
| U3 | U8 | INMP441 |
| U7 / U8 | **U6 / U7** | MAX98357AETE (left / right) |
| U4 / U5 | U4 / U5 | MAX98357A module alternates |
| U9 (CH340G) | — | **deleted** ✅ |
| U10 (CH340C) | **U9** | CH340C |
| R13 (SD_D0 pull-up) | R23 (10 k) | IO2 strap — still 10 k |
| R31/R32 (SD_MODE) | R25 (10 k, left) / R27+R26 (right) | see U8 |
| R13–R14 (STDBY pull-ups) | R13/R14 (100 k to 3.3 V) | see P6 |
| D8 (SS34), D9 | D8 (SS34) | USB ORing |

## U8 — The four questions

### Q1 — CH340 powered only when USB is present: yes, and the switch needs one more resistor

Correct instinct: with the latch off, `+3.3V` is already dead, so gating only matters while the
board is *on* without USB — which is the state the firmware will hold during a sleep/idle show.
Gating removes the bridge's mA-class oscillator/PHY current from that state.

The implementation (Q7 PMOS from `+3.3V`, Q8 NMOS pulling its gate down) is the right shape, with
three fixes:

1. **`Q7`'s gate has no pull-up** — `Net-(Q7-G)` is only Q7.G + Q8.D. With Q8 off (USB absent) the
   gate floats and the PMOS state is decided by leakage: it is not guaranteed off. Add **100 k from
   Q7.G to +3.3V** (its source). Then VGS = 0 when off, −3.3 V when on, and the 100 k only costs
   33 µA while on.
2. **R45/R46 halve the gate drive.** The 10 k/10 k divider from `VUSB` gives 2.5 V on Q8's gate —
   right at the 2N7002K's maximum VGS(th) of 2.5 V. Use **R45 = 100 k and delete R46**: with USB
   present the gate sees 5 V (R39's 470 Ω holds `VUSB` at 0 when it is not), so Q8 is hard on in one
   case and hard off in the other.
3. **Two lines to tidy now that the bridge can be unpowered:**
   - `RX0` (IO3) is driven by the CH340's TXD; with Q7 off that pin is high-Z, so **IO3 floats**.
     Add 10 k from `RX0` to `+3.3V`.
   - The ESP32 drives `TX0` (IO1) into the *unpowered* CH340's RXD; its ESD clamp will pass a few
     hundred µA and hold the bridge's VCC near 2.6 V. Put **1–10 k in series** between IO1 and the
     CH340 RXD (keep the `PORT2` tap on the ESP32 side). Q7's body diode is the right way round, so
     this is the only back-feed path.

Keep C26/C27 (100 n) where they are, and note V3 is tied to VCC on this net — correct for a 3.3 V
supply. The auto-reset pair still behaves: with the bridge off, DTR/RTS are high-Z and Q1/Q5 stay
off, so no phantom resets.

### Q2 — PSRAM pins: open is correct (confirmed on this revision)

`unconnected-(U2-IO16-Pad27)` and `unconnected-(U2-IO17-Pad28)` — both bare, no pull-up. That is
right, and the reason is that the PSRAM is not reachable from these pads at all: it is the module's
own die, wired inside the can. Its CS/CLK are push-pull ESP32 outputs, driven whenever PSRAM is in
use and undriven only during reset, when the PSRAM is equally undriven. Espressif's module reference
designs add nothing here, and a pull-up would cost ~330 µA whenever CS is asserted plus a stub on an
80 MHz line. Leave them NC and keep the no-connect flags.

### Q3 — SD_MODE moved to 3V3: **no violation, but the value is now wrong**

Absolute maximums, straight from the datasheet: `VDD, LRCLK, BCLK, DIN → −0.3 V to +6 V`;
**`All Other Pins → −0.3 V to (VDD + 0.3 V)`**. `SD_MODE` is an "other pin", so it must stay below
VDD + 0.3 V. The datasheet's caution — ensure VDD > VDDIO, else add a series resistor — is about
*left-channel* mode where SD_MODE is pulled hard toward the logic rail, and it closes with
"**This is not a concern when using the right channel or (left/2 + right/2) modes.**"

In this design SD_MODE is a divided voltage, never a driven high:

- left amp: 10 k to 3.3 V → **3.0 V**, against VDD ≥ 3.3 V ⇒ 0.3 V or more below the limit ✅;
- right amp (if R26 goes): 220 k → **0.97–1.09 V** ✅;
- and because `+3.3V` comes from the AP2112K whose input is `VCC`, **3V3 ≤ VCC in every state** (in
  dropout it tracks VIN − 200 mV). The "VDD < VDDIO" corner the datasheet warns about cannot occur
  here.

So moving to 3V3 is not just acceptable, it is the better reference: the channel stops tracking the
cell and USB. Sequencing is also benign — 3V3 rises after the amp's VDD, so the amp starts in
shutdown and settles into its band well before the ESP32 (the I²S master) produces BCLK/LRC. The
channel is a level function of the pin (Table 5), not a one-shot latch.

**But the divider kept its extra 100 k:** `U7.C4 ← R27 220 k ← R26 100 k ← +3.3V` = 320 k.

| Right-amp divider | V(SD_MODE), Rint 92–108 k | Band |
|---|---|---|
| 320 k (R27 + R26) | **0.74–0.83 V** | straddles B1 (0.65/0.77/**0.825**) ⇒ mono-mix or right, per unit ❌ |
| 220 k (R27 only) | **0.97–1.09 V** | inside B1…B2 with ~150 mV each side ✅ |

That is exactly the trap flagged in U2/Q3: 320 k belongs on `VCC`, not on 3.3 V. **Delete R26** and
the right channel is guaranteed for every chip. (Left side is fine as drawn: 3.0 V > B2.)

### Q4 — Battery divider now on `+BATT`: the 420 k drain is unchanged

`+BATT → R32 100 k → R33 220 k → ADC1_1 (IO39) → R35 100 k → GND` = 420 k across the cell, so it
is now permanent rather than gated by Q3. Same arithmetic as before: **10 µA, 0.24 mAh/day,
0.006 %/day, ≈45.6 years to empty a 4000 mAh pack** — 6–18 % of the cell's own self-discharge. In
exchange the cell reads correctly whether the board is on battery, on USB, or with the latch off,
which the previous `V_EN` tap could not do. Good trade.

Rail divider is `VCC → R30 220 k → R31 220 k → ADC1_0 → R34 100 k → GND` = 0.185 × VCC ⇒ 0.85 V at
4.6 V ✅ (E7 stays resolved).

## U9 — New findings in this revision

| # | Sev | Finding | Fix |
|---|---|---|---|
| **P1** | **high** | Right-channel SD_MODE sits at 0.74–0.83 V with R26 in series → mono-mix or right, per unit (U8/Q3) | Delete **R26** (220 k alone) |
| **P2** | **high** | `Q7`'s gate has no pull-up → the bridge's load switch is not guaranteed off when USB is absent | 100 k from Q7.G to +3.3V |
| **P3** | med | R45/R46 give only 2.5 V of gate drive to Q8, at the 2N7002K's max VGS(th) | R45 → 100 k, delete R46 |
| **P4** | med | **`+5V` is now a one-pin net** — D6's cathode hangs on it, so `PORT2` pin 1 (the UART port's power pin) is dead copper | Label it `VUSB` (adapter may power the board) or delete D6 and mark the pin NC |
| **P5** | med | **D10 is still placed twice** — pad 1 on `Button_GPIO` and `Net-(D10-K)`, pad 2 on `Button_GPIO` and `GND`. Annotation cannot fix this; one symbol must go | Delete the stray D10 (the one whose anode is on GND) |
| **P6** | med | `STDBY`'s two 100 k pull-ups are now vestigial (IO35 is NC) and they **reverse-bias the blue status LED** by 3.3 V whenever USB is absent | Delete R13 and R14 |
| **P7** | low | `CHRG` (IO4) has no pull-up and is high-Z when not charging → a floating input, on a pin the firmware no longer reads | Free IO4, or 100 k to +3.3V if it stays |
| **P8** | low | `R1` (0 Ω) still dangles on both pads | Delete |
| **P9** | low | IO3/IO1 tidying for the gated bridge (U8/Q1.3) | 10 k pull-up on RX0, series R on TX0 |

Unchanged from earlier and still open: **BT3/R23 holding IO2 high at reset** (now the only thing
blocking the auto-reset the CH340 enables), E3's IO19 overvoltage (BT5 through R38 2.2 k, TOUCH2
through R44 330 Ω), E8's missing VBUS capacitance, E10's GPIO0-as-user-button decision, and the
half-wired U4/U5 alternates.

---
---

# Update 3 — revision 4 (saved 16:49), and J1 reversed

## U10 — What happens if J1 is placed in reverse

`J1.1` is on `VUSB`, `J1.2` on `GND`, with **nothing in series** — J1 is a second 5 V input wired
straight across the same net as the USB-C VBUS pins. Rotating the header 180° (or plugging the
2-pin plug the wrong way round) puts **the external + on the board's ground plane** and the
external − on `VUSB`. Every node then sits at −5 V relative to the board's own ground.

This is destructive, and the mechanism is a near-short, not just a bias:

1. Board `GND` (now at +5 V) drives current through **U1's internal ground-to-VCC clamp diode**
   into the TP4056's `VCC` pin, and out through **R2, 0.22 Ω**, back to the reversed supply.
   The loop is 0.22 Ω plus a forward diode: **several amps to ~10 A**, not milliamps.
2. **R2 is a 1 W 1206** and would dissipate 5–22 W in that loop; it fails, and U1's clamp diode
   dies with it. A current-limited bench supply only saves the pair by collapsing — R2 still sees
   about 0.9 W at 2 A.
3. Everything else hanging on `VUSB` is reverse-biased meanwhile: U9's `V3` pin (tied to `VUSB`
   today, see U11), D8, R39 (10.6 mA, 53 mW in an 0805), and the PMOS gates, which are driven hard
   on — harmless, because `GND` and `VCC` end up at the same potential.
4. **The polyfuses do not help.** F1/F2 sit on the battery branch; the reverse current never goes
   through them.

**Three ways to fix it, in order of what I would do:**

**a. Series PMOS ideal diode on J1 only** — no voltage drop, and it also lets J1 and USB-C be
plugged in at the same time without back-feeding each other. **The orientation is the whole trick:**

```
J1.1 ──[D]  PMOS  [S]── VUSB        body diode is D→S, so it
                │                  conducts forward, blocks reverse
                [G]── GND  (+ 100 k G→S so the gate is defined when J1 is empty)
```

- normal: D = 5 V, S ≈ 5 V ⇒ VGS ≈ −5 V ⇒ on, body diode forward as well;
- reversed: D = 0 V, S = +5 V *relative to the board* ⇒ body diode reverse-biased, VGS = 0 ⇒ off.

With `S` toward the connector instead of `D`, the body diode carries the reverse current and the
board is reverse-biased anyway — which is why the drain faces the connector.

**b. Series Schottky (one part, already in the BOM).** Anode at `J1.1`, cathode at `VUSB`. Blocks
the reverse case for the cost of 0.3–0.4 V: from a 5 V feed `VUSB` becomes ≈4.6 V, which still
drives Q4/Q6 hard and keeps the TP4056 in regulation, but the charge current tapers sooner at the
top of the pack.

**c. Zero components: make the footprint rotation-proof.** Use a **1×3 header** with pins **1 and 3
on `GND` and pin 2 on `VUSB`**. A 180° rotation maps pin 1↔pin 3 (both ground) and leaves pin 2
in the middle; a 2-pin housing seated on either pair (1–2 or 2–3) is also correct. One extra pad,
and both the assembly rotation and a wrong-way plug become harmless.

Whichever you choose: **why a series part works at all** is worth writing on the sheet — with the
J1 branch blocked, the board has a single connection to the reversed supply (its ground), so no
current can flow and the board simply floats at the external + potential. That is also why the
protection must be in the J1 branch and not shared with USB-C, which cannot be reversed.

If J1 has no job now that USB-C supplies 5 V, deleting it is the cheapest fix of all.

## U11 — Blocking: the CH340 has no supply

`Net-(U9-VCC)` contains **only C27 (100 n) and U9.16 (VCC)** — the bridge's VCC pin is connected to
a decoupling cap and to nothing else. Meanwhile **`V3` (U9.4) sits on `VUSB` (5 V)**.

Correct configurations, from the CH340 datasheet:

| Supply | VCC (pin 16) | V3 (pin 4) |
|---|---|---|
| **5 V from `VUSB`** (what this revision is trying to do) | `VUSB` | **100 n to GND only** — never tied to VCC, it is the internal 3.3 V regulator output |
| 3.3 V | `+3.3V` | tied to VCC |

So the two nets are swapped: `VCC` should be on `VUSB` and `V3` should be the one with C27 to
ground. As drawn the bridge cannot enumerate, and in the J1-reversal case of U10 the `V3` pin would
sink current through its internal regulator.

The rest of the bridge wiring is good and worth keeping:

- `R48` 10 k in series from `U9.TXD` to `RX0`, with **`D9` (BZX84C3V3)** clamping `IO3` to ≈3.1 V.
  That is a working 5 V→3.3 V clamp — but check the edge: **10 k into a small zener's ~300 pF is a
  ~3 µs time constant**, about a third of a bit at 115200. It will link at 115200 and probably not
  above 460800. Either drop `R48` to 1 k (the clamp current becomes ≈1.9 mA, well inside the
  CH340's drive), or replace zener+10 k with a 10 k/20 k divider, or run the bridge at 3.3 V.
- `TX0` → `U9.RXD` needs nothing: 3.3 V into a 5 V-powered CH340 input is a valid TTL high.
- The DTR/RTS pair (R36/R37 → Q1/Q5) is unchanged and still correct.

## U12 — Leftovers from the deleted Q7 gating

Q7 is gone, but its control side stayed: `Q8` (drain → `R47` 100 k → +3.3 V; gate → `R46` 100 k →
GND and **`R45`, whose pad 1 is unconnected**). Q8 is therefore off forever and its drain idles at
3.3 V, doing nothing. Delete **Q8, R45, R46, R47** unless a new job is planned for them.

## U13 — Status of the previous findings

| # | Finding | Status in revision 4 |
|---|---|---|
| P1 | SD_MODE 320 k → mono band | ✅ **fixed** — R26 gone, `R27` 220 k straight to +3.3 V ⇒ 0.97–1.09 V ⇒ right channel for every chip |
| P2 | Q7 gate pull-up | ✅ moot (Q7 deleted) |
| P3 | R45/R46 divider | ⚠ superseded by U12 |
| P4 | `+5V` orphan net | ✅ **fixed** — D6's cathode is on `VUSB`, `+5V` no longer exists |
| P5 | D10 placed twice | ✅ **fixed** — no pin appears on two nets; D10 is now the `Button_GPIO` clamp |
| P6 | `STDBY` R13/R14 vestigial, reverse-bias D1 | ❌ still there |
| P7 | `CHRG`/IO4 floating | ❌ still there (IO4 has no pull-up and is high-Z when not charging) |
| P8 | `R1` 0 Ω dangling | ❌ still there |
| P9 | RX0/TX0 tidying | ✅ done as a clamp (see the edge-rate note in U11) |
| **E2** | **IO2 held high at reset (R23 10 k, BT3)** | ❌ **still the one thing that stops the CH340 auto-reset from entering the ROM loader** |

New in this revision: **U11** (CH340 unpowered) and **U12** (Q8 cluster). E3 is now solved by a
different route than the divider I suggested — `D10` (BZX84C3V3) clamps `IO19`, and with R38 2.2 k
the clamp current at 4.2 V is (4.2 − 3.3)/2.2 k ≈ 410 µA, with IO19 settling at ≈3.1–3.3 V, inside
the pad rating. Good fix; just confirm the zener's knee is above the ESP32's VIH (2.475 V), which it
is with margin.

---
---

# Update 4 — revision 5 (saved 16:59)

## U14 — Verified fixes

| Item | As drawn now | Verdict |
|---|---|---|
| J1 reverse protection | `Q7.3(D)` on `J1.1`, `Q7.2(S)` on `VUSB`, gate divider R26 100 k (G→S) / R49 10 k (G→GND) | ✅ correct. Drain faces the connector, so the body diode (D→S) conducts forward and blocks a reversed plug; VGS = −5 × 100/110 = **−4.55 V** on, 0 V (off) when reversed. The 100 k/10 k also keeps the gate defined with J1 empty |
| CH340 supply | `U9.16` on `VUSB` + C27 100 n; `U9.4` (V3) + C26 100 n to GND | ✅ correct 5 V configuration, and it is genuinely dead with no USB — no battery drain, no gating switch needed |
| U7 (right) bias | R27 220 k → **+3.3 V** | ✅ 0.97–1.09 V ⇒ right channel guaranteed for every chip (R26 recycled as the Q7 gate pull-up — neat) |
| Q8 / R45–R47 | gone | ✅ |
| D10 duplicate | gone; D10 is the IO19 clamp | ✅ |

## U15 — Two line-level items still open on the bridge

**a. `TX0` → `U9.RXD` has no series resistor** (the 10 k + zener is only on the *other* direction).

While the board runs on battery, `VUSB` is 0 V so the CH340 is unpowered, but **UART0's TX0 idles
high** and drives 3.3 V into the CH340's RXD pin. That pin's upper clamp diode (pin→VCC) is then
forward-biased against a 0 V rail, so current flows into the bridge's VCC node — of the order of
**10 mA** (ESP32 pad ≈40 Ω, clamp ≈80 Ω, drop ≈0.8 V), i.e. tens of mAh/day, and it partially powers
a chip that is supposed to be off. Add **4.7 k–10 k in series** between `U2.TX0` and `U9.3`: that
drops the phantom current to ≈250 µA and does not touch the edge rate (the CH340's input is a few pF,
unlike the zener on the RX side). Keep the `PORT2` tap on the ESP32 side.

**b. `RX0` (IO3) has no pull-up** — with the bridge unpowered, its TXD is high-Z and the only thing
else on the line is the zener, which does not define a level. IO3 floats on battery. Add **100 k from
`RX0` to `+3.3V`** (or 10 k; either is far stronger than the leakage it has to beat).

## U16 — Two notes on the J1 switch

- Because the gate divider is referenced to the source, **Q7 is on whenever `VUSB` is live, even with
  J1 empty** — the J1 pads sit at ≈5 V through the channel while USB is plugged. Harmless, but it
  means an exposed pair of pads is live: keep them covered or marked, and note that a short across
  them pulls USB through Q7 with no current limit.
- Pick the part as the report picks Q4: **AO3401A-class** (the report qualifies it at 2 A), not a
  generic SOT-23 placeholder — J1 can carry the whole board's load when it is the only supply.

## U17 — What is still open

| # | Item | Why it matters |
|---|---|---|
| **E2** | `R23` 10 k + `BT3` still hold **IO2** high at reset | the CH340 can reset the board but still cannot enter the ROM loader — the only blocker left for hands-off flashing |
| U15 | TX0 series R, RX0 pull-up | phantom-power drain and a floating UART input |
| P6 | `STDBY` R13/R14 (2 × 100 k) | vestigial, and they reverse-bias D1 by 3.3 V whenever USB is absent |
| P7 | `CHRG` on IO4, no pull-up | floats when not charging; free the pin or add 100 k to 3V3 |
| P8 | `R1` (0 Ω) dangling on both pads | cosmetic |
| E12 | U4/U5 half-wired (Out±/SD open) | populating the alternates instead of U6/U7 gives a silent board |

Pin budget is unchanged: 26 GPIOs, 4 reserved and NC, 21 used, **IO35 free** (IO4 becomes a second
spare if CHRG is released).

---
---

# Update 5 — revision 6 (saved 17:15)

## U18 — Verified

| Item | As drawn now | Verdict |
|---|---|---|
| **E2** | `SD_D0` pull-up `R23` = **220 k** | ✅ IO2 = 3.3 × 45/(45+220) = **0.56 V** at reset, below VIL 0.825 V ⇒ the CH340's auto-reset now reaches the ROM loader. E2 is closed |
| STDBY pull-ups | R13/R14 gone from `+3.3 V`; the LED cathodes now sit straight on U1.6/U1.7 | ✅ no more reverse bias on D1 |
| Second touch | `TOUCH2` powered from **+3.3 V**, out → R44 330 → **IO4**, with `R14` 100 k pull-up | ✅ (see the two notes below) |
| RX0 pull-up | `R45` 100 k → +3.3 V on `RX0` | ✅ U15b closed |
| TX0 series R | `R48` 10 k now sits **between `TX0` and `U9.RXD`** | ✅ the ~10 mA phantom-power path through the unpowered bridge's RXD clamp is now ~250 µA |
| IO35 | net renamed **`FREE`** | ✅ good — documents the one spare pin |
| R1 | kept deliberately (net-tie / bias fix) | noted, no action |

Notes on the second touch: it is +3.3 V-powered, so it only works when the board is already on — it
is a second in-use button, not a wake source. `TOUCH1` stays on `+BATT` and keeps that job (it is
still ORed into `Button_GPIO` through R13 330 and the D10 clamp). Both paths are active-high, which
matches the firmware's `EXT` convention.

## U19 — One regression: the level shift ended up on the wrong line

The two UART lines now have their protection the wrong way round:

| Line | As drawn | Problem |
|---|---|---|
| **CH340 `TXD` → `RX0` (IO3)** | direct, no series R, no clamp | the CH340 runs at **VCC = VUSB ≈ 5 V**, so its TXD high is ≈4.8 V straight into a 3.3 V pad. IO3 sits on its clamp, ≈1–3 mA continuously (UART idle is high) — out of spec, and it partially powers the ESP32's clamp **whenever USB is plugged** |
| **`TX0` (IO1) → CH340 `RXD`** | `R48` 10 k in series, `D9` zener on the TX0 side | R48 is in the right place, but the zener is guarding the ESP32's own 3.3 V output, where there is nothing to clamp |

**Fix — move `R48` and `D9` one net over:**

```
U9.TXD ──[R48 10 k]── RX0 (IO3) ──┬── D9 (BZX84C3V3) ── GND
                                  └── R45 100 k ─────── +3.3 V
U9.RXD ────────────── TX0 (IO1)        (3.3 V into a 5 V input is a valid TTL high)
```

That both clamps the 5 V TXD to ≈3.1 V at IO3 and leaves the ESP32→CH340 direction series-limited
(≈250 µA into the unpowered bridge). Keep the zener on the IO3 side of the series resistor, as it is
a clamp and not a divider — but note its ~300 pF: with 10 k in front of it the edge time constant is
≈3 µs, about a third of a bit at 115200. It will link there; if you want margin above 460800, either
drop the series resistor to 1 k (clamp current ≈1.9 mA, inside the CH340's drive) or use a 10 k/20 k
divider instead. This is the same trade recorded in U11.

## U20 — Small: BT3 is now redundant

With R23 at 220 k, IO2 is already low at reset, so BT3 (SD_D0 ↔ PROG) has no job. It is not harmful
at reset, but while the card is running it shorts a live 20 MHz data line into GPIO0 — worth deleting
now that it is not needed.

## U21 — Remaining opens

- `U4`/`U5` still half-wired (Out±/SD open) — populating them instead of `U6`/`U7` gives a silent board.
- `R1` — kept on purpose, per the author; recorded here so nobody "cleans" it up.
- E8 (no capacitance on `VUSB`/VBUS at the connector) still stands; `C26`/`C27` are on the bridge,
  not on the incoming 5 V.
- E10 (PROG on GPIO0 is user-reachable) is still a product decision.

Pin budget: 26 GPIOs, 4 reserved and NC (`5, 12, 16, 17`), **21 used**, `IO35` labelled FREE — i.e.
the board is full again, with one documented spare.

---
---

# Update 6 — U4/U5 are supply alternates (17:17)

Intent confirmed: `U4`/`U5` are the module-style MAX98357A footprints, kept so the board can be built
when `U6`/`U7` (the TQFN `MAX98357AETE+T`) are unobtainable. As a fallback they are **not yet
functional** — two open pins, and one of them is fatal:

| Pin | State | Effect if you populate U4/U5 today |
|---|---|---|
| `Out+` (8), `Out−` (9) | NC on both | no path to J3/J4 — silent |
| **`SD` (5)** | **NC on both** | the chip's internal ~100 k pull-down holds SD at 0 V ⇒ **shutdown** — silent even with the outputs wired |
| `GAIN` (4) | already shared with U6/U7 via `GAIN_L`/`GAIN_R` | ✅ |
| `VIN` (7), `GND` (6) | already on `VCC`/`GND` | ✅ |
| `LRC`/`BCLK`/`DIN` | already shared | ✅ |

**What the alternates need so a swap is a build-time decision, not a redesign:**

1. **Outputs in parallel with the TQFN ones.** `U4.8/9` → the `Net-(J3-Pin_1/2)` nets, `U5.8/9` →
   `Net-(J4-Pin_1/2)`. That is electrically a second class-D output on the same speaker, so the rule
   becomes **populate U4+U5 *or* U6+U7, never both** — mark the pair not-populated in the schematic
   and say so in the BOM.
2. **Channel straps on `SD` (pin 5), one per amp:**
   - **U4 (left)** can share `Net-(U6-~{SD_MODE})` as-is. Two internal 100 k pull-downs in parallel
     (≈50 k) against R25 10 k still give 3.3 × 50/60 = **2.75 V**, far above B2 (1.5 V) ⇒ left ✓. No
     extra part.
   - **U5 (right) needs its own 220 k to +3.3 V.** It cannot share U7's net: with both pull-downs in
     parallel R27's 220 k gives 0.61 V, which is below B1 (0.65 V) ⇒ the mono mix. And a single
     smaller resistor cannot serve both cases either — 100 k gives 1.65 V with one pull-down (above
     B2 ⇒ left), so the two configurations need different values. One extra 220 k, same value as R27.

   (If the module breakouts you buy already fit an SD strap, check where it sits: the generic purple
   board leaves SD floating, which is shutdown.)

With those five wires and one resistor, the alternate path works, and the choice between TQFN and
module becomes a purchasing decision. Worth a sheet note either way — otherwise the next person will
assume both pairs are live and wonder why the backup build is silent.

> **Author's note (17:32):** the module breakouts carry their own bias — a 1 M strap, i.e.
> (L+R)/2 mono — and their own output. J3/J4 belong to the TQFN path. So the NC pads on U4/U5 are
> intentional and this item is **closed**; the only residue is documentation: a backup build is
> mono, and the sheet does not say where the modules' outputs land. Say it in one line.

---
---

# Update 7 — consolidated status, revision 7 (saved 17:31)

## Closed since the first review

| Was | Now |
|---|---|
| E1 — IO16 pull-up | NC ✅ |
| E4 / P6 — STDBY pull-ups, reverse-biased D1 | removed; LEDs run from U1 alone ✅ |
| E3 — IO19 over abs max | D10 BZX84C3V3 clamp, ≈410 µA, IO19 ≈3.1–3.3 V ✅ |
| E12 — U4/U5 | intentional supply alternates (own bias, own output) ✅ |
| P1 — right-channel SD_MODE | R27 220 k → +3.3 V, 0.97–1.09 V ✅ |
| P4 — `+5V` orphan net | gone ✅ |
| P5 — duplicate D10 | gone ✅ |
| P7 — CHRG/IO4 floating | IO4 repurposed as `Button2_GPIO`, CHRG# drives its LED only ✅ |
| U1.1 — `VUSB` with no source | VUSB = VBUS ✅ |
| U11 — CH340 unpowered / V3 mis-wired | VCC on `VUSB` + C27, V3 on C26 ✅ |
| U15 — phantom power + floating IO3 | R48 in the TX0→RXD path, R45 100 k pull-up ✅ |
| U19 — level shift on the wrong line | R46 10 k in the TXD→RX0 path, D9 on the IO3 side ✅ |
| E2 — IO2 held high | R23 220 k ⇒ IO2 0.56 V at reset, auto-reset reaches the ROM loader ✅ |

## Open problems

| # | Sev | Problem | Fix |
|---|---|---|---|
| **O1** | med | **USB plug-in inrush into ≈690 µF through D8, unlimited.** `VUSB` itself carries only C27 (100 n); the bulk (C25 220 µF + C31 220 µF + 3 × 10 µF, ≈690 µF) hangs on `VCC` behind D8. When the board is off and USB is plugged in, that bank charges through D8 with only the cable to limit it — the PMOS report measured 2.55 A peak into 220 µF (§03), so this is roughly 3× the capacitance it qualified | Scope the plug-in; if the host limits or the trace suffers, either cut the bank to 1 × 220 µF + 10 µF or add a soft-start / 1 Ω series part in the D8 branch. Add 10 µF + 100 n at J2 regardless |
| **O2** | med | **`PROG` is on GPIO0 and the user can press it.** With IO2 now correctly low, holding play/pause at power-up drops the chip into the ROM download loader and it sits there until reset (before the fix it was worse: `HSPI_FLASH_BOOT`) | Product decision: move the play/pause gesture to the touch input and keep GPIO0 as a service button, or accept it and document "release PROG on power-up" |
| **O3** | low | **`BT3` is redundant** — R23 already pulls IO2 low — and while the card runs it shorts a live 20 MHz DAT0 line into GPIO0 | Delete BT3 |
| **O4** | low | **EN RC = 1.4 ms** (R6 10 k + C3 100 n) vs the DevKitC's ≈10 ms | C3 → 1 µF, or bench-verify 3V3 settles first |
| **O5** | low | **C31 has no value** (blank in the netlist) | Restore `220uF` or delete; it will show up empty in the BOM |
| **O6** | low | **JP1/JP2/JP3 are all open by default** with no production instruction: gain would be 9 dB and the mic channel is set by the INMP441's internal pull-down | Write the intended bridge position into the BOM/assembly notes |
| **O7** | low | **U2 is the `-32U` (u.FL) footprint** — external antenna only | Confirm the pigtail route and clearance in the enclosure |
| **O8** | low | **Polyfuse hold current unverified** — the peak (10 pixels + 2 amps + ESP32) is ≈2 A | Pick hold ≥1.5–2 A so LED transients do not trip it |
| **O9** | low | **Backup build is mono** and the sheet does not show where U4/U5's outputs land (see Update 6) | One line of text |
| **O10** | low | **USB always powers the board** (VUSB → D8 → VCC), so there is no "charging while off" | Confirm that is intended |

Nothing on that list touches a GPIO assignment. The pin map is stable at 26 GPIOs: 4 reserved and NC,
21 used, `IO35` the documented spare — so the layout can be routed once O1–O3 are settled.

---
---

# Update 8 — O-list answers, revision 8 (saved 18:49)

## Corrections to my own numbers

**O1 was measured on a stale revision.** The bulk on `VCC` today is **C25 220 µF + C8 10 µF +
C10 10 µF + 12 × 100 n ≈ 241 µF**, not ≈690 µF — the second 220 µF and the amplifier-block
capacitors are gone. 241 µF is the same order as the 220 µF the PMOS report measured at **2.55 A
peak** through a 301 mΩ cable, which it qualified as a ride-through. **O1 closes**: no new inrush
problem. `VUSB` carries C27 (100 n), which is also the CH340's own decoupling; 1–10 µF at J2 is
still a cheap nicety for the hot-plug edge, but the bulk is behind D8 and the cable dominates.

**O5 was also a stale read.** `C31` does not exist in this save — the netlist has C1…C30 only. The
blank-value `C31` came from the 17:31 export, i.e. a part that was deleted within the hour. Closed.

## Answers

| # | Answer |
|---|---|
| **O1** | Closed — see above (241 µF ≈ the qualified 220 µF case) |
| **O2** | Closed. `BT1` is service-only on the back face, so the "user wedges the boot" case is gone. Two consequences worth noting: with **U9 unpopulated the DTR/RTS auto-reset is dead** (Q1/Q5 drive from the CH340's pins), so the `PORT2` FTDI route is manual — hold `BT1` (IO0 low) and tap `BT2`; R23 at 220 k makes that reliable on its own. And an FTDI on `PORT2` back-feeds `VUSB` through D6, so it powers the board *and* charges the cell while attached — expected, just visible on the charge LED |
| **O3** | BT3-DNP is harmless; keep it. On the button count: there is no LyraT schematic in this repo (only the ESP32-A2DP library's board list mentioning LyraT Mini / 42 / 43), so I can't speak to that board's wiring. The general pattern it follows is **EN (reset) + IO0 (boot) + a user key**: the first two exist because the ROM's download mode has to be requested by hand when the host has no DTR/RTS automation. Your BT3 is not part of that pattern — it only existed because IO2 was pulled high, and R23 at 220 k retired the need. If it is ever populated, note that it shorts a live DAT0 line into GPIO0 while the card runs, so DNP is the right state |
| **O4** | Fine as a fallback. With the auto-reset fitted, the EN capacitor only shapes power-up (Q1 pulls EN down directly), so a 1 µF does not slow flashing — it just delays the first boot by ~10 ms |
| **O5** | Closed — C31 is gone |
| **O6** | **R47 10 k to +3.3 V on the mic's L/R is fine** (the INMP441 leaks µA; bridging JP3 to GND then sinks 330 µA through the jumper). Two things follow. The **default channel is now right** (L/R high = right slot), with JP3 selecting left — whoever writes the mic code must read the right slot unless JP3 is bridged. And do **not** substitute 10 k for the 100 k on `JP1`/`JP2` pad A: that one is the 3 dB gain-band leg, not a bias pull-up — 10 k there lands in a different gain band |
| **O7** | Keeping the `RF_Module:ESP32-WROOM-32U` symbol with an `N8R2` value is fine: `-32E` and `-32U` share pads and outline. The only real constraint is the **PCB-antenna keep-out** under the module's antenna end if you fit the N8R2 (and leaving the IPEX end clear if the -U is ever the fallback) |
| **O8** | Closed — 2 A hold covers the ≈2 A peak. One knock-on: the fuse sits between the cell and `+BATT`, and the battery divider taps `+BATT`, so 0.05–0.15 Ω of fuse adds 50–150 mV of sag to the cell reading at 1 A. Read it at low LED current, or compensate |
| **O9** | Closed |
| **O10** | Still open, and it was not the mono one: **USB presence powers the board** (`VUSB` → D8 → `VCC`), so there is no "charging while the mask is off" state — plugging USB boots the ESP32. Confirm that is intended |

## UART network, current values (all good)

`U9.TXD → R46 2.2 k → RX0` with D9 (BZX84C3V3) and R45 100 k pull-up on the IO3 side, and
`TX0 → R48 10 k → U9.RXD`. The 2.2 k brings the clamp path's time constant down to ≈0.7 µs, so the
edge-rate caveat from U19 is resolved; the 10 k on the other direction keeps the unpowered-bridge
leakage at ≈250 µA. Nothing to change.

---
---

# Update 9 — O1/O2/O3/O10 and the no-diode UART case

## O1 — No: `VUSB` must stay light, and the reason is the handover

The author's instinct is right, and it can be quantified, because **`VUSB` *is* the Q4/Q6 gate node**.
Any capacitance there forms an RC with R39 (470 Ω) and delays the moment the pair turns back on when
USB is pulled. The load then has to ride on `VCC`'s bulk (241 µF) alone:

| C on `VUSB` | Gate-node fall to ≈1.5 V (1.2·RC) | Rail droop at 1 A into 241 µF |
|---|---|---|
| **100 n (C27, as drawn)** | ≈56 µs | **≈0.23 V** ✅ |
| 1 µF | ≈0.56 ms | ≈2.3 V ❌ |
| 10 µF | ≈5.6 ms | ≈23 V ❌ |

So 100 n is not just "enough for the CH340" — it is about the largest value that should live on that
node. The bulk belongs where it already is, on `VCC`, behind D8, where it does not participate in the
gate drive. **O1 stays closed; do not add capacitance to `VUSB`.**

## O2 / O3 — the LyraT does not use three buttons

I read the LyraT V4.3 documentation (the schematic PDF itself could not be parsed here, but the
board guide is explicit): it has **six buttons — 2 physical and 4 touch** — and of the two physical
ones the guide says "*holding down the **Boot** button and momentarily pressing the **Reset** button
initiates the firmware upload mode*". So the flashing combination is **two buttons**, and the other
four are user keys. LyraT also carries a USB-UART bridge with an automatic-upload circuit, which is
why its buttons are a fallback rather than the normal route — the same role the CH340 + Q1/Q5 now
play on this board.

Two things worth taking from it:

- The LyraT avoids IO2 entirely by **not** putting SD data on it; instead it offers 1-line or 4-line
  SD through a switch that allocates **GPIO12** to the card. That is Espressif answering the same
  conflict this design answers by staying 1-bit — and it confirms that 4-line SD and the IO12 strap
  are the real trade, not a matter of opinion.
- So Marajoara V3's "three buttons" was never a board convention; it was a consequence of IO2 being
  pulled up. With R23 at 220 k, flashing is **BT1 + BT2** — exactly Boot + Reset.

**Verdict on BT3: vestigial, and keeping it DNP is fine.** It no longer sets anything (IO2 is already
low), it costs nothing unpopulated, and its pads remain usable as a service point. The only reason
not to populate it is that a press during card traffic shorts a live DAT0 line into GPIO0.

## O10 — closed on the firmware lever, with a floor to remember

Agreed: boot-on-USB + light sleep gives the "off while charging" behaviour. Two notes so the sleep
mode does not surprise anyone later:

- the hard-wired parts do not sleep: D3 (VCC indicator) and D5 (USB indicator) stay lit and the
  CH340 stays powered while USB is in, so the floor is roughly 1.5–2 mA regardless of firmware;
- if the firmware ever goes to **deep** sleep rather than light sleep, it must hold IO32 with
  `rtc_gpio_hold_en()` first, or the latch drops and the board powers off.

## UART without D9 — how much series resistance is tolerable

The pin's own clamp to VDD does the job if the current is small; the question is how small. With
`VUSB` ≈ 4.8 V and the ESP32's clamp holding IO3 near 3.6–3.9 V:

| Option | V at IO3 | Clamp current | Edge (10 pF) | Verdict |
|---|---|---|---|---|
| **D9 + 2.2 k (as drawn)** | 3.1–3.3 V | ≈0.7 mA (into D9, not the pin) | ≈0.7 µs | ✅ keep |
| 10 k, no D9 | ≈3.7 V (clamp) | ≈120 µA | ≈0.1 µs | works; ~0.1 V over the 3.6 V abs max |
| 4.7 k, no D9 | ≈3.7 V | ≈260 µA | ≈50 ns | borderline — the clamp is doing real work |
| **10 k + 18 k divider, no D9** | 3.0–3.1 V | none | ≈64 ns | ✅ the in-spec way to drop D9 |

So: **10 k is the tolerable floor without the diode** (≈120 µA through the clamp), 4.7 k is the
practical limit, and anything below that is asking the ESD diode to carry milliamps continuously. If
D9 is going to be DNP, replace R46 with a 10 k/18 k divider instead — that stays inside the absolute
maximum at every `VUSB` from 4.6 to 5.2 V (2.96–3.34 V) and is faster than the zener path anyway.

---
---

# Update 10 — deep sleep, the no-zener divider, and the Lyra Mini's R90

## Sleep: IO19 is not in the RTC domain

Of the two button inputs, only one can do anything in **deep** sleep:

| Net | GPIO | RTC GPIO | Light sleep | Deep sleep |
|---|---|---|---|---|
| `Button_GPIO` (TOUCH1 +BATT, BT5, D7 latch-OR) | **IO19** | **no** | readable ✅ | **not readable, cannot wake** ❌ |
| `Button2_GPIO` (TOUCH2 3.3 V) | IO4 | **RTC_GPIO10** ✅ | ✅ | **ext-wake ✅** |
| `latch_enable` | IO32 | RTC_GPIO9 ✅ | ✅ | hold with `rtc_gpio_hold_en()` ✅ |

The ESP32's RTC GPIOs are 0, 2, 4, 12, 13, 14, 15, 25, 26, 27, 32, 33, 34, 35, 36, 39 — IO19 is not
among them, so in deep sleep its pad is powered down and neither the ULP nor the wake logic can see
it. The practical consequence is an inversion the user will feel: **TOUCH1 — the +BATT touch that can
power the mask on from cold — cannot wake it from deep sleep**, while TOUCH2 (the 3.3 V one, which
cannot power it on) can.

Three ways out, in order of how little they cost:

1. **Use light sleep** for the waking state (as planned) — both touches work, IO32 hold not needed,
   and the current floor is dominated by the LEDs and the CH340 anyway (≈1.5–2 mA while USB is in).
2. **Swap the two touch nodes**: put the +BATT/latch touch on **IO4** and the 3.3 V touch on **IO19**.
   The clamp (D10), debounce (C30), the latch-OR diode (D7) and its series resistor move with it, and
   IO19 then needs no clamp because its source is 3.3 V — same part count, and the primary touch can
   wake the chip.
3. Keep the wiring and accept that deep sleep is only escapable by TOUCH2.

## The no-zener divider: right arithmetic, one trap

`R46 = 10 k`, 18 k to GND where D9 was — yes, that is the divider, and with R45's 100 k pull-up still
in place the numbers are good: **3.10 V** at `VUSB` = 4.8 V, 2.98 V at 4.6 V, 3.34 V at 5.2 V — all
inside 3.6 V and above VIH (2.475 V).

Two things to know before committing:

1. **Footprint.** D9 is a SOT-23 (BZX84); an 0805 resistor will not drop into those pads. The 18 k
   needs its own 0805 pair (or D9's footprint has to change at layout time).
2. **Idle level when the bridge is unpowered.** With `VUSB` at 0 the CH340's TXD is high-Z and the
   node is set only by R45 (100 k to 3.3 V) and the new 18 k to GND: **≈0.50 V**, i.e. below VIL —
   a permanent break on the ESP32's RX. The zener has the opposite behaviour: it does nothing when the
   line is undriven, so R45 alone defines a clean high. A 10 k series with **no** lower leg also idles
   high (3.3 V through R45) at the cost of the pin riding its clamp at ≈3.7 V / ≈120 µA.

So the ranking is: **zener (in-spec level + correct idle) > 10 k only (correct idle, 0.1 V over
spec) > divider (in-spec level, wrong idle)**. The divider is fine only if firmware never reads UART0
while running on battery.

## Lyra Mini's R90

I could not parse the schematic PDF here (the fetch tool rejects `application/pdf`), so I cannot
confirm what R90 connects to. What is documented is the rule that made me suggest 220 k: esptool's
boot-mode page states GPIO2 "must also be either left unconnected/floating, or driven Low, in order
to enter the serial bootloader", and it names `HSPI_FLASH_BOOT` as the failure you get when GPIO2 is
high with GPIO0 low. If R90 really is a 10 k pull-up from IO2 to 3.3 V, then either the board's
automatic-upload circuit also pulls IO2 down (some Espressif boards drive IO0, IO2 and EN together),
or R90 sits on a different pad.

Two ways to settle it without guessing:

- **Bench test, 2 minutes:** pull IO0 low (bridge BT1) and pulse EN, then watch UART0 at 115200. The
  ROM prints `boot:0x…` — that hex value *is* the GPIO_STRAP register, so it tells you exactly what
  the ROM sampled. `DOWNLOAD_BOOT` = fine; `SPI_FAST_FLASH_BOOT` / `HSPI_FLASH_BOOT` = the strap won.
- With R23 already at 220 k the question is moot on this board: IO2 sits at 0.56 V, the safest state,
  and the pull-up only has to keep DAT0 terminated. Nothing to change.

---
---

# Update 11 — the four-way pin rotation (saved 19:37): deep sleep is back on the table

The swap was done as a **rotation**, not a pair swap, and it is the better answer:

| Signal | Was | Now | RTC GPIO | Why it works |
|---|---|---|---|---|
| `Button_GPIO` (TOUCH1 +BATT, BT5, D10, C30, D7 latch-OR) | IO19 | **IO32** | RTC_GPIO9 ✅ | the primary touch can now cold-start **and** wake |
| `Button2_GPIO` (TOUCH2 3.3 V, R14 pull-up) | IO4 | **IO33** | RTC_GPIO8 ✅ | secondary also wakes |
| `latch_enable` (R42 → D11 → Q2) | IO32 | **IO4** | RTC_GPIO10 ✅ | `rtc_gpio_hold_en(4)` keeps the PMOS on through reset |
| `Strip_out` (R28 → J5) | IO33 | **IO19** | not needed | an output has no reason to sit in the RTC domain |

That is the correct allocation: every signal that has to *act while the chip sleeps* is on an RTC
pad, and the one output that does not care gives up its RTC pin. So **light sleep is no longer
forced** — deep sleep is viable, with:

- `esp_sleep_enable_ext1_wakeup()` on IO32 and/or IO33 (both active-high ⇒ level-high wake);
- `rtc_gpio_hold_en(4)` before any restart, exactly as the old code held IO32;
- both touches still working from cold: TOUCH1 through the hardware latch (D7 → Q2 → Q3), TOUCH2
  only once the 3.3 V rail is up.

Chains verified intact after the move: `Strip_out` = IO19 → R28 330 → J5; `Mask_out` = IO23 → R29 330
→ S1…S10 → ports; `latch_enable` = IO4 → R42 330 → D11 → Q2 gate. No dangling nets (only `FREE`).

**Firmware delta for later:** `pinout.h` currently says `button 19`, `latch 32`, `LED_output 23`. It
needs `button 32`, `second button 33`, `latch 4`, `LED_output 23` (mask) and a second LED channel on
**19** (strip).

**New pin map (26 GPIOs, 4 reserved, 21 used, IO35 free):**

| GPIO | Net | Function | RTC |
|---|---|---|---|
| 0 | `PROG` | service button (+ BT3/JTAG-less boot) | ✅ |
| 1 / 3 | `TX0` / `RX0` | UART0 → CH340 + PORT2 | — |
| 2 | `SD_D0` | SDMMC D0, R23 220 k | ✅ |
| 4 | `latch_enable` | PMOS latch output | ✅ |
| 13 / 14 / 15 | `I2S_SPK_D` / `SD_CLK` / `SD_CMD` | DAC + SD | ✅ |
| 18 | `I2S_LRC` | DAC | — |
| 19 | `Strip_out` | external WS2812B (J5) | — |
| 21 / 22 | `SDA` / `SCL` | I²C → PORT1 | — |
| 23 | `Mask_out` | mask chain S1…S10 → ports | — |
| 25 / 26 / 27 | `I2S_MIC_WS` / `MIC_BCLK` / `SPK_BCLK` | I²S | ✅ |
| 32 | `Button_GPIO` | TOUCH1 / BT5, latch-OR | ✅ |
| 33 | `Button2_GPIO` | TOUCH2 (3.3 V) | ✅ |
| 34 | `I2S_MIC_D` | mic data | ✅ |
| 36 | `ADC1_0` | rail | ✅ |
| 39 | `ADC1_1` | cell | ✅ |
| **35** | **`FREE`** | spare — and RTC, so a third wake source or another analog input | ✅ |

---
---

# Update 12 — ADC ranges and the standby budget

## ADC: both channels are fine, at 2.5 dB

`ADC1_0` (IO36) = `VCC × 100/540` = **0.185 × VCC**; `ADC1_1` (IO39) = `BATT × 100/420` =
**0.238 × BATT**. ESP-IDF's recommended linear input windows are 100–950 mV at 0 dB, 100–1250 mV at
2.5 dB, 150–1750 mV at 6 dB.

| Channel | Range of interest | @ 0 dB (≤950 mV) | **@ 2.5 dB (≤1250 mV)** |
|---|---|---|---|
| `ADC1_0` rail | 3.4 V → **0.630**, 4.2 V → 0.778, USB 4.65 V → 0.861, worst 4.95 V → **0.917** | fits, 33 mV headroom — too tight | ✅ 333 mV headroom |
| `ADC1_1` cell | 3.0 V → **0.714**, 3.7 V → 0.881, 4.2 V → **1.000** | **over the ceiling** at 4.0 V | ✅ 250 mV headroom |

**Use `ADC_ATTEN_DB_2_5` on both**, which is also what the sheet's earlier annotation assumed.

Resolution at 2.5 dB ≈ 305 µV/code ⇒ **1.65 mV/code on the rail, 1.28 mV/code on the cell** — about 600
codes across the 3.4–4.2 V band, far finer than a fuel gauge needs.

Two caveats that decide whether those numbers are real:

1. **Calibrate.** The ESP32's raw ADC error is ±5–6 %, which is *larger than the signals you are
   trying to separate*: the gap between "full cell on the rail" (0.778 V) and "USB present"
   (0.861 V) is only 83 mV, and an uncalibrated 5 % at 0.78 V is 39 mV. Use the eFuse Vref
   (`esp_adc_cal` / `adc_cal` two-point fit) to get to ±1–2 %; otherwise the battery channel is ±0.2 V
   at the cell, which no gauge can use.
2. **Sampling rate.** The dividers present ≈76–82 kΩ to the pin; the 100 n at each pin is what makes
   that acceptable. τ ≈ 8 ms, so **do not read faster than about every 50 ms**, and never change the
   attenuation between back-to-back reads.

Both pins are ADC1 (so Wi-Fi-safe) and input-only (so the dividers see no pull-up) — the allocation
is right.

## Standby draw: the CPU is not the problem

Board on (latch held), no USB, ESP32 asleep. Measured against the current values:

| Load | Current | Where it comes from |
|---|---|---|
| **10 × WS2812B, idle** | **5–10 mA** | ≈0.5–1 mA per pixel even dark, `VCC`-powered; **anything on J5 adds the same per pixel** |
| **D3, VCC indicator** | 0.73–0.86 mA | R9 2.2 k, `VCC` |
| **D4, 3V3 indicator** | 0.59 mA | R10 2.2 k, `+3.3 V` |
| **2 × MAX98357A standby** | 0.68–0.80 mA | 340–400 µA each: SD_MODE high, no BCLK (datasheet standby spec) |
| **INMP441** | ≈1.4 mA | mic supply current, always on when `VCC` is up |
| Latch drive | 0.26 mA | IO4 3.3 V → R42 330 → D11 → R43 10 k |
| R41 (BATT → Q3 gate) | 0.04 mA | the gate is held low while latched |
| CH340 phantom | 0.26 mA | TX0 high → R48 10 k → unpowered RXD clamp |
| Both dividers | 0.017 mA | 540 k + 420 k |
| ESP32, light sleep | 0.8–1.5 mA | radio off |
| ESP32, deep sleep | 0.02–0.05 mA | needs `ESP_PD_DOMAIN_VDDSDIO` off, else PSRAM standby adds hundreds of µA |
| **Total, light sleep** | **≈10–15 mA, call it 12** | |
| **Total, deep sleep** | ≈11–14 mA | the CPU saves ~1 mA of 12 — **8 %** |

**4.0 Ah ÷ 12 mA ≈ 330 h ≈ two weeks** — and the same two weeks in deep sleep, because the
peripherals set the floor.

Latch **off** (on the shelf) is a different, much better number: battery divider 9.5 µA + TP4056 BAT
leakage (µA) + whatever the `+BATT`-powered touch module draws ⇒ **≈10 µA plus the touch**, i.e. the
cell's own self-discharge dominates. The author's read on the TP4056 is right.

### Free cuts (three resistor values, no layout change)

| Change | Saves | Check |
|---|---|---|
| R9, R10 2.2 k → **10 k** | ≈1.1 mA | LEDs stay visible, just dimmer |
| R43 10 k → **100 k** | ≈0.23 mA | Q2 gate then sits at (3.3−0.65)×100/100.33 = **2.64 V**, still above the 2N7002K's 2.5 V worst-case VGS(th); the button path gets *better* (3.47 V) |
| R48 10 k → **47 k** | ≈0.20 mA | phantom current drops to ≈55 µA; edge constant 47 k × ~10 pF ≈ 0.5 µs, still fine at 115200 |

That lands at **≈10.4 mA → 385 h ≈ 16 days**.

### The 10× win needs a switched peripheral rail — and a pin you do not have

Pixels + amps + mic are ≈7–12 mA of the 12. Gating them (a PMOS between `VCC` and a `VCC_PERIPH`)
would leave ≈1.4 mA in light sleep (**≈119 days**) or ≈0.45 mA in deep sleep (**≈12 months**).

The constraint: the control has to be an **output**, and the only spare pin is **IO35, which is
input-only**. So gating needs one of:

- an **I²C GPIO expander** on the existing bus (TCA9534-class, ~1 µA quiescent) plus the PMOS — one
  part, keeps the pin map intact;
- freeing an output (e.g. the strip channel, if the mask never uses J5);
- accepting two weeks.

Two traps if you do gate it: the amp channel straps (R25/R27) and the mic's L/R pull-up (R47) are
referenced to **+3.3 V**, so with the peripheral rail off they would back-feed their chip's input
clamps (≈260 µA each through 10 k). Move those straps to the gated rail, where they also read
correctly when it is on.

**And a warning about J5**: its `VCC` is always live, so an attached 1 m / 60-pixel strip adds
**30–60 mA** of idle current — five times everything else on this list. Either the strip gets its own
switch, or document that the mask must not be stored with a long strip attached.

---
---

# Update 13 — 28 pixels, and the latch-lift shutdown

## Corrected standby

The mask carries **28 pixels**, not 10: S1…S10 onboard plus 16 on the port strips (6 + 2 + 8) and the
two eyes. At the WS2812B's ≈0.5–1 mA idle each that is **14–28 mA**, so:

| | 10 px (earlier) | **28 px** |
|---|---|---|
| Pixels idle | 5–10 mA | **14–28 mA** |
| Everything else | ≈5 mA | ≈5.2 mA |
| **Total, light sleep** | ≈12 mA | **≈19–33 mA, 26 typical** |
| 4.0 Ah | ≈14 days | **≈154 h ≈ 6.4 days** |

So "a week on light sleep" is exactly what the numbers say — and the free cuts (R9/R10 → 10 k,
R43 → 100 k, R48 → 47 k) buy only half a day, because the pixels are now 80 % of the budget.

## The latch-lift shutdown is better than any sleep mode

Driving IO4 low releases D11 → Q2 off → Q3's gate rises to `+BATT` → the whole `VCC` rail dies, and
the board is left with only the `+BATT` loads: **the 420 k divider (9.5 µA) and the TOUCH1 module**.
That is the 5.4 nA-class result of the PMOS report plus one divider — three orders of magnitude better
than deep sleep. Three notes so it behaves:

1. **Zero the strip before releasing the latch.** WS2812B latches its last frame and keeps drawing it;
   a "sleep" that leaves 28 pixels lit is 1.7 A, not 26 mA. Send a black frame (and ideally drop the
   brightness) before the latch goes away.
2. **Only call `rtc_gpio_hold_en(4)` around a deliberate restart.** If the hold is left on, a brownout
   or watchdog reset no longer drops the latch — and then the cell drains with the CPU dead, which is
   the one failure the whole strangle relies on avoiding.
3. **Fire the timer on voltage, not just time:** trigger around **3.4–3.5 V**, not near the cell's
   protection threshold. Below ≈3.5 V the AP2112K is out of regulation, so both ADC channels sag
   together and the firmware loses the reference it is trying to measure.

## New consequence of 28 pixels: the 2 A polyfuse is now a design constraint

28 × 60 mA = **1.68 A** at full white, before the amplifiers (≈0.7 A sustained at high volume) and the
ESP32 (0.3 A). A 2 A-hold polyfuse sits at 84 % of hold with the LEDs alone, and polyfuses are meant
to run at ≤50–70 % of hold; the trip point is typically 2× hold, but hold derates with ambient
temperature. So with this pixel count **the brightness ceiling stops being cosmetic and becomes the
protection**:

- keep the sustained total under ≈1.2 A (60 % of 2 A) — e.g. cap the 28 pixels at ≈40–60 % brightness,
  which is also what the `FADE` ceiling in the firmware already implies;
- or move to a 3 A-hold part if full-white frames must be possible;
- and note the power path (Q3/Q6/Q4, ≈50 mΩ each) sees that current too: the PMOS report qualified
  1–2 A, so a sustained 2.9 A worst case is outside its thermal envelope even though it would survive.

(Earlier numbers on this page stay valid: the dividers, the LED/mic/latch biases and the ADC ranges are
all independent of the pixel count.)

---
---

# Update 14 — fuse correction, and the lightpack-C3 console as the BSP starting point

## The polyfuse concern was per-fuse, and there are two

With both 18650 packs fitted, F1 and F2 are **parallel paths** into `+BATT`, so each carries roughly
half the load: at the 1.68 A full-white point that is ≈0.84 A each (**42 %** of a 2 A hold), and at a
2.9 A worst case ≈1.45 A each (**73 %**). Both are inside the 50–70 % comfort band that polyfuses
want, so the earlier "84 % of hold" figure only applies to the **single-pack** case — if a board is
ever shipped with one pack, one fuse carries everything and the brightness cap becomes mandatory
again. Good catch: the pack count is what makes it safe, not the fuse.

## What the lightpack-C3 USB console is, and what transfers

I read `docs/usb-control.md`, `console/README.md`, `docs/power-characterisation.md` and
`src/services/power_guard.h`. The console is a zero-install browser page (Chrome/Edge, Web Serial)
speaking a line protocol on the device's own console port:

- **`@`-prefixed lines on a shared stream.** Every protocol line starts with `@`; everything else is
  the device log. The host sorts the two. Device→host is `@` + compact JSON; host→device is
  `@VERB args`. 1024-byte inbound cap, one `Serial.write()` per frame so a log line can never land
  inside a frame.
- **Verbs**: `PING GET MODES SET COMMIT RELOAD STREAM PRESET IMPACT RADIO WIFI STRESS SENSE SAFE
  UPDATE REBOOT`.
- **`SET` is all-or-nothing, transient, and diffs.** `seq` is echoed, `changed` holds only the fields
  that actually moved *after* sanitising (including fields the caller did not send, pulled by a
  relation), `dirty` is the device's own RAM-vs-flash flag, and `COMMIT` is the only persisting path.
- **Telemetry ticks that observe without consuming**: `imp`/`ic`/`ia` read the impact detector without
  clearing its latch, so watching the stream cannot steal an event.
- **`@UPDATE` over the console**, not the bootloader: `Update.h` writing the *inactive* app slot,
  2048-byte base64 chunks, `offset` = bytes already received so a retried chunk is idempotent, image
  valid until `END`. esptool-js is only for **Recovery**.
- **Safe mode** armed by a brownout, cleared with `@SAFE OFF` or a click.
- **`@STRESS` / `@SENSE`**: a blocking bench characterisation — 5 s strip-blank window to unplug USB,
  20-LED probe, brightness ramp with a selectable ceiling and rail floor, per-step NVS, and a result
  vector (`stress_sag_mv`, `stress_r_mohm`, …) that survives the reboot.

### Transfers unchanged

| Asset | Why it fits Marajoara V3 |
|---|---|
| The framing rules, verb list, error style (`ok:false` + human text), `changed`/`dirty`/`seq` | transport-independent; the strongest case for `@` is *this* board, where UART0 carries ROM boot messages + app log + bridge traffic on one wire |
| `console/js/protocol.js`, `serial.js`, `tests/protocol.test.mjs` | DOM-free parser and transport, unit-tested; only `spec.js` and `app.js` need rewriting |
| "Field list declared once in firmware, mirrored in the console, asserted by a test" | exactly the multi-board discipline planned for Janjanbi |
| `@UPDATE` + dual OTA slots | `partitions_8mb.csv` already has `ota_0`/`ota_1` + `otadata` — the mechanism drops in |
| `power_guard.h` (10 Hz trim, ±hysteresis, never writes the stored brightness) | implements "brightness ceiling as protection" from Update 13 at runtime |
| `safe_mode.h`, `tools/usb_updater.py`, the `releases/latest/manifest.json` + SHA-256 pattern | CI/recovery story for free |

### Must change for V3

1. **Transport.** C3 = native USB CDC (`303A:1001`, driverless, resets on open). V3 = ESP32 + CH340
   UART. Consequences: the CH340 needs its driver on Windows (usually via Windows Update, not
   guaranteed); the link is a real UART, so `Serial.setRxBufferSize(4096)` *before* `begin()` replaces
   the HWCDC ring trick (the default 256 B RX queue cannot hold a full `SET`).
2. **Baud.** 115200 is fine for a control session, but a ~1 MB `@UPDATE` is ≈2–4 minutes there. The
   app can run the console at **921600** (CH340 handles it; the ROM loader stays 115200) and bring the
   update down in ≈15–20 s.
3. **DTR/RTS now do something.** On the C3 the reset-on-open is a CDC artifact that the console already
   tolerates (wait for boot, retry `PING` for ~12 s). On V3 the CH340's DTR/RTS drive Q1/Q5 → EN and
   IO0, so the same logic covers a reset-on-open, **and Recovery gets better**: esptool-js can toggle
   the pair to enter ROM mode, and with R23 at 220 k that now really lands in the bootloader — no
   "hold GPIO9" step. The one rule to keep: never toggle the control lines during a control session.
4. **Config surface.** V3's fields are different: two LED channels (28-pixel mask + N-pixel strip),
   two ADCs, two buttons/touches, a shutdown timer, and a brightness ceiling derived from the fuse
   budget. `spec.js` is a rewrite; the *rule* that it mirrors the firmware table is what to keep.
5. **Add a `board` field to `PING`.** Then one console page can serve Echoes V1, Marajoara V3 and
   Janjanbi by reading the board id instead of guessing from the chip.

### A free upgrade the two ADCs buy

The lightpack characterisation infers current from a **60 mA/LED model** and reads one rail, so every
resistance it reports is a model number. Marajoara V3 has **both** `ADC1_0` (after the fuse + Q3/Q6/Q4)
and `ADC1_1` (the cell). One `@SENSE` burst therefore *measures* the series drop instead of modelling
it:

```
R_series = (V_cell − V_rail) / I        # fuse + Q3 + Q6 + Q4, per sample
```

At 1 A a 150 mV drop is ≈90 codes on the cell channel — well inside the resolution from Update 12 — so
the fuse sag they wanted to measure is a two-channel subtraction, with no assumption about LED current
and no separate bench rig. It also lets the run separate the fuse from the PMOS by comparing a
battery-only pass with a USB-assisted one — and note the fuse only appears in the battery path, so the
"5 s unplug window" from the lightpack test is still the right instrument.

### Also worth copying for the multi-board guard

The `PING` reply already carries `chip`, `proto`, `fw`, `build`, `mac`, `uptime_ms`; adding `board` and
the `pinout.h` name string gives the same compile-time selection discipline the firmware already uses
(`ECHOES_V1` / `MARAJOARA_V3` with `#error` on contradiction), now visible to the host as well.

---
---

# Update 15 — transport split: WiFi is the console, USB is the bench

Decision: HTTP over WiFi carries the console; the CH340 link carries flashing, the boot log, bench
measurements and a last-resort configuration path. That is the right split — the C3's advantage was
only the zero-install port, not the capability. What follows is the boundary and the one rule that
keeps it from becoming two products.

## The boundary

| Job | WiFi/HTTP | UART/CH340 | Why |
|---|---|---|---|
| Configuration (brightness, mode, LED count, timer) | **primary** | subset (`SET`/`COMMIT`) | the web UI already exists; the serial subset is for a board with no reachable AP |
| Files on the SD card | **primary** | never | 92 KB/s vs several MB/s, and the file manager already lives in the page |
| Firmware OTA | **primary** | fallback (`@UPDATE`) | dual-slot table is already there; serial OTA rescues bad WiFi credentials without a bootloader dance |
| Telemetry / streaming | **primary** | 0–10 Hz only | high rates need bandwidth; the bench needs a deterministic tap |
| **Boot log, panic, reset reason** | impossible | **only** | WiFi cannot report a crash before WiFi is up, nor a brownout reason |
| **Power characterisation** (`@STRESS`/`@SENSE`) | **must not** | **only** | see below |
| Flashing / recovery | — | **only** | esptool over the auto-reset pair |

## The rule: one state builder, two transports

The lightpack protocol's §8 is the asset to copy verbatim: *the HTTP API and the serial protocol share
the same state builder, the same clamp function and the same preset store, so they cannot disagree
about a limit, a field name or what a preset contains.* The only intentional difference is persistence
— `POST /api/config` saves immediately, `@SET` is transient and `@COMMIT` persists.

Concretely: implement `state_json()`, `config_apply()`, `config_commit()`, `preset_*()` **once**, and
have both the HTTP handlers and the `@` verbs call them. A test then asserts that the field table the
page uses matches the firmware's (`spec.js` vs `PRESET_FIELDS`), exactly as lightpack does. Without
that rule, "WiFi primary + serial partial" becomes two config paths that drift — and the drift shows
up as a value that saves from one surface and silently reverts from the other.

## Why the power runs must stay on serial

The lightpack docs make `@RADIO off` a precondition for `@STRESS`/`@SENSE`, and the same logic applies
here with more force: a WiFi-associated ESP32 draws 20–240 mA with large, packet-timed transients. The
whole point of the characterisation is to resolve the **fuse + Q3/Q6/Q4 series resistance** from
`(V_cell − V_rail)/I` with ≈1 mV resolution per code. A radio anywhere near that measurement corrupts
the current estimate it is divided by, so the bench channel has to be the wired one — where, as a
bonus, the board can be powered from USB so the cell is not being drained during the sweep.

## Minimal serial surface worth implementing

`PING` (with `board`), `GET`, `SET`/`COMMIT`, `STREAM 0–10`, `UPDATE BEGIN/DATA/END`, `REBOOT`,
`STRESS`/`SENSE` — plus the log itself. Skip presets-over-serial, files, `WIFI` verbs (the portal
handles that) and 50 Hz streaming. That is a few hundred lines on top of the HTTP handlers, because
every verb forwards into the shared builder above.

## Two smaller consequences

1. **Keep the console at 115200.** Raising the app to 921600 would make `@UPDATE` fast, but it would
   also garble the ROM boot log at the same terminal — and since WiFi OTA is the normal path, a
   USB update is a rare recovery where 2–4 minutes is acceptable. One baud, one readable log.
2. **Battery sessions.** A configuration session over WiFi costs 100–200 mA; the same session over USB
   costs the cell nothing. The page should say so, or the firmware should prefer the serial path when
   it detects an attached host. For a long bench session on battery, the wired console is the cheaper
   surface by an order of magnitude.

The browser side keeps `console/js/protocol.js`, `serial.js` and the vendored esptool-js Recovery page
(now hands-free on this board thanks to the auto-reset pair), while the device-served page keeps
owning the HTTP half. Both read the `board` id from their respective handshake and pick the same field
spec, so a future Janjanbi build does not need a second console.

---
---

# Update 21 — layout pinout audit, LCSC field audit, and drift against the report

Read-only audit of the 2026-11-17 22:02 save plus the current layout. **No project file was touched**;
this section is the report.

Method: `kicad-cli sch export netlist` for symbol pins and component fields; the `.kicad_pcb`
footprint blocks for pad numbers, coordinates and nets. Note that the layout is *placed but
unrouted*, so "layout" here means pad numbering and pad→net assignment, not copper.

## 21.1 Transistor pinout — PMOS G/S/D is correct

Every transistor uses the standard SOT-23 numbering, and the layout inherits it unchanged (pads 1 and
2 on one side at ±0.95 mm, pad 3 opposite):

| Ref | Part | Symbol pins | Layout pads → nets | Verdict |
|---|---|---|---|---|
| Q1 | PMOS (XR5P04) | 1=G 2=S 3=D | 1 → `Net-(Q1-G)`, 2 → `+BATT`, 3 → `V_EN` | ✅ latch: S on the cell, D to the rail, body diode blocks reverse |
| Q3 | PMOS (XR5P04) | 1=G 2=S 3=D | 1 → `VUSB`, 2 → `Net-(Q3-S)`, 3 → `V_EN` | ✅ priority pair, first element |
| Q4 | PMOS (XR5P04) | 1=G 2=S 3=D | 1 → `VUSB`, 2 → `Net-(Q3-S)`, 3 → `VCC` | ✅ second element — Q3/Q4 share **sources**, so with both off the two body diodes oppose and the battery is truly isolated |
| Q5 | PMOS (XR5P04) | 1=G 2=S 3=D | 1 → `Net-(Q5-G)`, 2 → `VUSB`, 3 → `Net-(J1-Pin_1)` | ✅ J1 reverse protection: D toward the connector, body diode conducts forward and blocks a reversed plug |
| Q2 | 2N7002K | 1=G 2=S 3=D | 1 → `Net-(D11-K)`, 2 → `GND`, 3 → `Net-(Q1-G)` | ✅ low-side latch driver |
| Q6 | BC847 | 1=B 2=E 3=C | B → `Net-(Q6-B)`, E → `Net-(Q6-E)`, C → `EN` | ✅ auto-reset, cross-coupled emitters |
| Q7 | BC847 | 1=B 2=E 3=C | B → `Net-(Q6-E)`, E → `Net-(Q6-B)`, C → `PROG` | ✅ the other half of the pair |

**The part behind the generic value:** the LCSC field `C42456992` resolves to **XR5P04 (XNRUSEMI)**,
which matches the `Observations` field "40V 5A 2W". Two consequences: the SOT-23 pinout 1=G/2=S/3=D
holds for it, so the layout is right; but the PMOS study's loss and junction figures were computed for
an **AO3401A-class** part, so its 87 °C junction estimate and 0.19 Ω series resistance do not transfer
exactly to the XR5P04 — re-derive if the 2 A thermal margin matters.

## 21.2 LCSC fields — one defect that breaks three functions

**`C149504` is `0805W8F1003T5E` (UNI-ROYAL, 100 kΩ) and it is assigned to every 220 kΩ position.**

| Ref | Value | If 100 kΩ is fitted | Result |
|---|---|---|---|
| **R26** | 220 k on U6 `SD_MODE` | V = 3.3 × 100/200 = **1.65 V** | above B2(max 1.5 V) ⇒ U6 latches **left** ⇒ both amps left, the mono-left failure the 220 k was chosen to fix |
| **R23** | 220 k on `SD_D0` | IO2 = 3.3 × 45/145 = **1.02 V** | above VIL (0.825 V) ⇒ IO2 reads high at reset ⇒ download mode blocked, `HSPI_FLASH_BOOT` again |
| **R32, R33, R34, R35** | 220 k in both ADC dividers | ratio becomes 100/(100+100+100) = **0.333** | rail channel sees 1.65 V at 4.95 V and the cell channel 1.40 V at 4.2 V ⇒ **both saturate** past the 1.25 V window |

Three separate functional failures from one field. The 220 kΩ positions need their own LCSC code
before any assembly order is placed.

Two more value/code collisions:

- **`C84256` is `NCD0805R1` — a red LED** — yet it is on D3 (`LED_RED`, correct) *and* on D4, D5, D6
  (`LED_GREEN`). The green positions need a green code, or the VCC/3V3/USB indicators will all be red.
- **`C910544` is on both U4/U5 (`MAX98357A`, the module alternates) and U6/U7 (`MAX98357AETE+T`, the
  TQFN)**. Different packages; only one pair is meant to be populated, but one code cannot describe
  both.

## 21.3 LCSC fields — naming and gaps

Three different field names carry the same information, so a BOM script reading only `LCSC` silently
drops three parts:

| Field | Parts |
|---|---|
| `LCSC` | 125 |
| `LCSC Part` | U6, U7 (`C910544`) |
| `LCSC Part Name` | **TF1** — holds the Chinese *description* "翻盖式 MicroSD卡(TF卡) 卡座", **not a C-code** |

Missing a code entirely (24 parts; H1–H4 mounting holes and JP1–JP3 solder jumpers legitimately need
none):

| Ref | Value | Footprint | Needs a code? |
|---|---|---|---|
| **U10** | LM66200DRLR | SOT-583-8 | **yes** — the alternative mux |
| **U8** | INMP441 | Aleoexpress module | **yes** |
| **S1…S10** | WS2812B | WS2812B_PTH_staggered | **yes** — ten of the mask's LEDs |
| **Q6, Q7** | BC847 | SOT-23 | **yes** |
| **J5** | 3-pin socket | Xinya XY308-2.54-3P | **yes** |
| TOUCH1, TOUCH2 | 3-pin socket | PinHeader 2.54 | yes if machine-assembled |

Also note the *value* of the generic parts does not identify them (`PMOS`, `Conn_01x02_Socket`,
`WS2812B`), and `Conn_01x02_Socket` legitimately maps to two different codes (`C49023803` Molex KK,
`C7433468` PicoBlade) — the footprint disambiguates, but a BOM reader cannot.

## 21.4 Drift between the delivered report and the schematic

These are in `CAPABILITIES.md` / the PDF and no longer match the 22:02 save. Corrected here rather
than in the files, per instruction.

| Report says | Schematic says | Impact |
|---|---|---|
| Cell divider `100 k + 220 k + 100 k ⇒ 0.238 × V`, "1.000 V at 4.2 V" | `R34 220k + R35 220k + R47 100k ⇒ **0.185 × V**`, **0.777 V** at 4.2 V | the fuel-gauge worksheet and the ADC table's cell column are wrong; both channels are now 0.185 |
| Rail divider is `R30/R31/R34` | `R32 220k + R33 220k + R46 100k` | designators drifted |
| "U6 = left (10 k) / U7 = right (220 k)" | `R26 220k` is on **U6** ⇒ U6 = **right**; `R25 10k` is on U7 ⇒ U7 = **left** | the channels and therefore the docs are **inverted** |
| "J3 (left) / J4 (right)" | J3 = U6 ⇒ **right**; J4 = U7 ⇒ **left** | **an `L` at J3 would be wrong** — this matters right now, because the L/R silkscreen is the next thing to be added |

Everything else in the report (pin map, SD, I2S, rail budget, standby, wake behaviour) still matches.

## 21.5 Three pinouts that cannot be verified from the files

Flagged, not asserted — each needs the part's datasheet, and a mistake in the first two is functional:

1. **U10 / LM66200** — the symbol orders `VIN1`=3, `VIN2`=6, `ST`=8, `!ON`=4 in an 8-pad SOT-583, and
   the layout puts VIN1 on `VUSB`, VIN2 on `V_EN`, VOUT on `VCC`, ST on `PWR_SRC`. If the real part's
   VIN1/VIN2 are reversed, the **priority inverts** (the battery becomes the preferred source). The
   footprint is also worth confirming: TI package codes put DRL in SOT-563 territory, while the symbol
   is an 8-pin part.
2. **S1…S10 / WS2812B** — the symbol numbers `1=DIN, 2=VSS, 3=VDD, 4=DOUT`, which is **not** the
   common 5050 order (`1=VDD, 2=DOUT, 3=VSS, 4=DIN`). The footprint is the custom staggered PTH one,
   so it may be deliberate — but if pad 1 sits where the LED's VDD pin is, all 28 pixels are
   reverse-biased. Check pad 1 against the LED's marking before the first board.
3. **XR5P04 pinout** — assume standard SOT-23 `1=G, 2=S, 3=D` unless its datasheet says otherwise.

## 21.6 Checklist arising

1. Give the 220 kΩ positions their own LCSC code (`C149504` is 100 kΩ) — **before** any assembly order.
2. Give the green LEDs a green code (`C84256` is red).
3. Add codes for U10, U8, S1–S10, Q6/Q7, J5 (and TOUCH1/2 if machine-assembled); give TF1 a real code
   instead of its description string.
4. Normalise the field name to `LCSC` on U6, U7 and TF1.
5. Fix the reported cell-divider ratio and designators in §8 of `CAPABILITIES.md`, and re-render the PDF.
6. Decide the channel naming: either label J3 = R and J4 = L, or swap R25/R26 so J3 is left.
7. Verify the LM66200 pin order/package and the WS2812B pad order against their datasheets.

---
---

# Update 22 — ADC limits recheck, the L/R/channel question, and the LM66200 datasheet

Re-read after the 13:57 save. Corrections seen and confirmed: **Q1/Q3/Q4/Q5 = AO3401, `C15127`**
(30 V / 4 A SOT-23) with `Observations` "MOSFET P-CH 30V 4A SOT-23", so the PMOS study's 0.19 Ω and
junction figures now transfer exactly; **D4/D5/D6 = `C2297`** (green) with D3 still `C84256` (red);
Q6/Q7 (BC847) remain without an LCSC code.

## 22.1 ADC limits with the 220 k divider

Both channels are now identical: **`R32 220k + R33 220k + R46 100k`** on the rail and
**`R34 220k + R35 220k + R47 100k`** on the cell — i.e. **0.1852 × V** on both, not the 0.238 the
delivered report states for the cell channel.

| Supply | Rail pin V | Cell pin V |
|---|---|---|
| 3.00 V | 0.556 | 0.556 |
| 3.40 V | 0.630 | 0.630 |
| 3.70 V | 0.685 | 0.685 |
| 4.20 V | 0.778 | 0.778 |
| 4.65 V (USB through D1) | 0.861 | — |
| 4.95 V (5.25 V USB − 0.3) | 0.917 | — |
| 4.35 V (cell at max) | — | 0.805 |

**Verdict: 2.5 dB remains the correct attenuation, and it is now safer than the report claimed.**

| Attenuation | Window | Headroom (top) | Verdict |
|---|---|---|---|
| 0 dB | 0.10–0.95 V | **33 mV** at 4.95 V rail | too tight — one USB overshoot saturates |
| **2.5 dB** | **0.10–1.25 V** | **333 mV** | ✅ the choice |
| 6 dB | 0.15–1.75 V | large, but 2.4 mV/code | worse resolution for nothing |
| 11 dB | 0.15–2.45 V | larger still, 3.3 mV/code | no |

- Bottom margin: 0.556 V at a 3.0 V cell is 456 mV above the 0.10 V floor ✅
- Resolution: 12-bit over ≈1.25 V ⇒ 305 µV/code ⇒ **1.65 mV/code at either rail**; the useful band
  3.0–4.2 V spans 222 mV = **728 codes** (~1.4 mV per step). Still far finer than a fuel gauge needs;
  the loss of span versus 0.238 is ≈23 % and does not matter.
- Divider drain is now **7.8 µA each, 15.6 µA together** (was 17 µA) — the standby table's line is
  still right to a tenth of a milliamp.
- The 100 kΩ positions must stay 100 kΩ: with `C149504` (a 100 k part) on both values, an all-100 k
  build makes the ratio 0.333 and both channels pin at full scale — still the top BOM risk from §21.

## 22.2 The L/R label and the audio channels disagree

The mirroring is real and the reasoning is sound: with the board's front face turned away from the
wearer, the PCB's right side lands on the **wearer's left**, so an `L` on the right of the board is
correct *as a position*.

The channels, however, do not match it. The straps decide the channel, and they are on the wrong
amplifiers for that label:

| Connector | Amp | SD_MODE strap | V(SD_MODE) | Channel it plays | Wearer's side | Label |
|---|---|---|---|---|---|---|
| **J3** (board right) | U6 | R26 **220 k** | 1.03 V (B1…B2) | **right** | **left** | `L` ✗ |
| **J4** (board left) | U7 | R25 **10 k** | 3.0 V (> B2) | **left** | right | `R` ✗ |

So the wearer's left ear receives the right channel. **Fix: swap the values of R25 and R26** — 10 k on
U6 (left) and 220 k on U7 (right). Two BOM values, no layout change, and the `L` on the right of the
board becomes true. (This also reconciles the delivered report, which claims U6 = left: the intention
was right, the resistor values are swapped.)

## 22.3 LM66200 — checked against TI, and two of my earlier claims were wrong

From TI's product page (the datasheet PDF is not fetchable here; the HTML viewer returned 503 three
times, so the pin *table* remains unverified — everything below is from TI's own product text):

**Confirmed:**

| Item | Value | Consequence for this board |
|---|---|---|
| Package | **SOT-5X3 (DRL), 8 pins, 2.1 × 1.6 mm** | ✅ the symbol's 8 pins and the `SOT-583-8` footprint agree (0.5 mm pitch, 1.48 × 1.5 mm pads) |
| Range / current | 1.6–5.5 V, **2.5 A**, 40 mΩ typ | ✅ 5 V in, 2.5 A ceiling as budgeted |
| Quiescent | 1.32 µA typ (4.4 µA max), standby 50 nA | ✅ no effect on the shelf, since VIN2 sits behind the latch |
| Reverse current | blocked when VOUT > VINx | ✅ replaces D1's job |
| Soft start | inrush control, ≈1.3 ms | ✅ better than the discrete path's unlimited inrush |
| Ordering of sources | **"automatically passes the higher of its two input voltages"** | ⚠ see below |

**Correction 1 — it is not a VIN1-priority part.** The LM66200 is a *highest-voltage-wins* ideal-diode
pair; there is no fixed priority input. So:

- USB at 5 V versus a ≤4.2 V cell ⇒ USB wins, as intended ✅;
- when a weak port sags **below the cell**, the **battery takes over silently** — which is strictly
  better than the discrete build, where the battery is locked out and the rail collapses. **Failure
  mode F1 in the report ("brownout on a 500 mA host") does not exist in the LM66200 build.**
- and because the part is symmetric, the VIN1/VIN2 pad-order worry from §21.5 **evaporates**: swapping
  the two inputs changes nothing electrically.

**Correction 2 — `ST` is a power-good output, not a source indicator.** TI's feature list calls it
"Power good". So `PWR_SRC` means two different things depending on the build:

| Build | What `PWR_SRC` reads |
|---|---|
| U10 fitted | *output rail good* — not "USB present" |
| U10 DNP (discrete) | USB present, via the R52/R53 divider (3.17 V with USB, 2.75 V without) |

That is one net with two meanings, and the divider actively holds the node at ≈3.17 V against the
PG output's pull-up. Recommendation: make it one meaning per build — **DNP R52/R53 when U10 is
fitted** (add to the populate matrix) — and have the firmware take "USB present" from the rail ADC,
where the gap is 84 mV at the pin in the discrete build and ≈141 mV with U10 (0.918 V versus
0.777 V). Both need the ±1–2 % calibration; neither works raw.

**Still unverified, and the one worth a bench check:** the `ON` pin polarity. TI's sentence is
ambiguous — "the active low enable pin (ON) disables both channels, allowing the user to put the
device into shutdown mode" — and the two readings have opposite fixes:

- if **low = enabled** (the usual meaning of an active-low enable), the 10 k to GND in the schematic
  is correct;
- if **low = shutdown**, the 10 k to GND holds the part permanently off and U10 does nothing.

Cheap test with no board change: fit U10, no USB, latch on, and measure `VCC`. It should sit at
`V_EN` minus ≈40 mΩ × I. If it reads zero, the pin is inverted and the resistor must go to `VUSB`
instead.

## 22.4 What this changes in the delivered report

1. Cell-channel ratio and range (§8 of `CAPABILITIES.md`): **0.1852**, 0.556–0.805 V, 1.65 mV/code —
   the same as the rail channel.
2. Designators in §8: `R32/R33/R46` (rail) and `R34/R35/R47` (cell).
3. Channels: U6 = right, U7 = left **as wound**; if R25/R26 are swapped as recommended, U6 = left and
   the report's "U6 = left" becomes correct.
4. LM66200: "USB is the priority input" → "highest voltage wins"; `PWR_SRC` → power-good when U10 is
   fitted; F1 disappears in the LM66200 build.
5. The PMOS numbers (from ×3) now apply as written, because the part is the AO3401A the study used.

---
---

# Update 23 — attenuation versus divider, and the `ON` pin resolved

## 23.1 Should the divider do the work and the ADC read at 0 dB?

The question is whether to keep **440 k / 100 k at 2.5 dB** or move to a stronger divider such as
**320 k / 50 k read at 0 dB**. The answer falls out of one identity:

> source resolution = **ADC window ÷ (ratio × 4096)**

| Arrangement | Ratio | Window | Max rail before the pin clips | Resolution at the rail |
|---|---|---|---|---|
| **440 k / 100 k @ 2.5 dB** (current) | 0.1852 | 1.25 V | **6.75 V** | **1.65 mV/code** |
| 440 k / 100 k @ 0 dB | 0.1852 | 0.95 V | 5.13 V | 1.25 mV/code — but see below |
| 320 k / 50 k @ 0 dB | 0.1351 | 0.95 V | 7.03 V | 1.72 mV/code |

**Both strategies fill the same window.** At 0 dB the window is smaller (0.95 V), so the divider must
divide harder, and the two effects cancel — the 320 k/50 k variant comes out **4 % coarser**, not
finer. The current arrangement is also the only one of the three that survives an out-of-spec supply:
at 0 dB with the present divider a 5.13 V rail clips, and a 5.5 V J1 adapter would clip hard, while
2.5 dB keeps reading to 6.75 V.

What actually differs between them:

| | 2.5 dB, 440/100 | 0 dB, 320/50 | Note |
|---|---|---|---|
| Headroom at a 4.95 V rail | **333 mV** | 281 mV | 2.5 dB wins |
| Signal sits at | 44–73 % of window | 43–70 % | wash on INL |
| Absolute pin voltage | 0.556–0.917 V | 0.405–0.668 V | higher is better against the ADC's fixed offset — 2.5 dB wins |
| Divider drain | **7.8 µA** | 11.4 µA | 2.5 dB wins, trivially |
| E96 values needed | 220 k, 100 k | 320 k (220+100), **49.9 k** | 50 k is not E96 |
| Accuracy after eFuse calibration | ±1–2 % | ±1–2 % | **identical** — the ESP32 calibrates all four attenuations |

**Verdict: keep 440 k / 100 k at 2.5 dB.** Moving to 320 k/50 k at 0 dB buys nothing, loses 4 % of
resolution and a third of the headroom, and needs a non-E96 value. The attenuation choice is not where
the accuracy is: the eFuse two-point calibration is worth roughly ten times more than either option,
and averaging 16–64 samples at ≤20 Hz adds two to four effective bits on top. The 100 nF at each pin
(C28, C29) is what makes 440 k a safe source impedance for the SAR sample switch — without it the
divider would have to come down to tens of kΩ.

The only case where 0 dB genuinely wins is a *small* signal — tens of millivolts, e.g. a shunt — where
its 232 µV/LSB matters. These channels read 0.4–0.9 V, so that does not apply.

*(If the goal were a wider measurement range instead of resolution, the opposite move is right: keep
2.5 dB and let the ratio drop, e.g. 470 k + 470 k + 100 k = 0.0962, which reads to 13 V.)*

**Settled 2026-11-18: 440 k / 100 k at 2.5 dB.** No divider change, no attenuation change. What the
driver must therefore hard-code:

| | Rail (IO36) | Cell (IO39) |
|---|---|---|
| Ratio | 0.1852 | 0.1852 |
| Pin voltage | 0.556 V @ 3.0 V … 0.917 V @ 4.95 V | 0.556 V @ 3.0 V … 0.805 V @ 4.35 V |
| Sensitivities | 1.65 mV/code | 1.65 mV/code |

Mandatory alongside: eFuse two-point calibration, 16–64 sample averaging, ≤20 Hz sampling, and a
plausibility clamp of 0.10–1.25 V at the pin. The one thing that can still invalidate the 0.1852
assumption is the BOM defect in §21 — `C149504` is a **100 k** part sitting on every 220 k position;
if the dividers are built with it the ratio becomes 0.333 and both channels pin at full scale.

On the wider point: an ESP32 ADC cannot do shunt-style current sensing — no differential input, no
PGA, ~1 LSB is 300 µV at 2.5 dB and the offset error is millivolts. Any future current measurement
(R2's 220 mΩ is already in the charge path and unmeasured) needs an external current-sense amplifier,
not another resistor divider.

---
---

# Update 24 — can an ADS1115 catch a collapsing rail?

## 24.1 The 220 k BOM item is closed

The 220 kΩ parts now carry their own code, `C17556`. §21.2's top finding is resolved; the divider
ratio 0.1852 is safe to build.

## 24.2 How fast does `VCC` actually fall?

Summed from the netlist: **241.2 µF** of bulk on `VCC` (C25 220 µF, C8 10 µF, C10 10 µF, and eleven
100 nF ceramics). `+BATT` has only C1 10 µF, and `+3.3V` 30 µF.

| Load | dV/dt | 3.7 → 3.4 V (the guard floor) | 3.7 → 2.5 V (BOD territory) |
|---|---|---|---|
| 1.6 A (default budget) | 6.6 V/ms | **45 µs** | **181 µs** |
| 2.0 A (cap) | 8.3 V/ms | **36 µs** | **145 µs** |

That is the whole event. A hard loss of source does not "sag", it *ends*: the useful warning window is
tens of microseconds wide.

## 24.3 ADS1115 timing budget

| Data rate | Conversion | + I²C at 400 kHz | Per channel | Two channels (MUX reconfig + convert) |
|---|---|---|---|---|
| **860 SPS** | 1.163 ms | ≈0.18 ms | **≈1.35 ms** | **≈2.7 ms** |
| 475 SPS | 2.11 ms | ≈0.18 ms | ≈2.3 ms | ≈4.6 ms |
| 250 SPS | 4.0 ms | ≈0.18 ms | ≈4.2 ms | ≈8.4 ms |
| 128 SPS | 7.81 ms | ≈0.18 ms | ≈8.0 ms | ≈16 ms |

For reference, the present guard loop reads the internal ADC at ≤20 Hz, i.e. **50 ms** per sample. So
the ADS1115 is **6× to 37× faster** than what the board does now, depending on the rate chosen — it
does not slow the guard down, it speeds it up.

## 24.4 Verdict: the ADS1115 is fast enough for the guard and far too slow for the collapse

- **Guard / trim loop** (reduce brightness as the pack sags, a thermal event over hundreds of ms to
  seconds): the ADS1115 at 250–860 SPS is 6–37× more than enough. It is a *better* sensor than the
  internal ADC for this, not a worse one.
- **A collapsing rail** (source loss, fuse trip, PCM cutoff): **36–145 µs**, versus a 1.35–2.7 ms
  sample period. The ADC is 15–75× slower than the event. It cannot see it, and no sampling ADC can —
  at 8.3 V/ms a sample taken 1 ms "late" is 8 V old. Adding the ADS1115 delays nothing that was ever
  catchable, because this failure was never catchable in firmware.

**What actually protects against a collapse:**

1. **The ESP32 brownout detector** — a comparator on the rail, threshold 2.43–3.46 V programmable,
   acts in microseconds and resets the chip; the reset drops the latch (`IO4` low) and everything goes
   dark. This is the real "de-rail protection" and it is already in the design.
2. **Keeping the 241 µF** — every microfarad is 121 µs per amp of extra ride-through, which is what
   lets the BOD win.
3. If a *firmware* trip is wanted with better time resolution than 50 ms, the tool is the internal ADC
   in continuous/DMA mode (the ESP32 SAR can run at kHz rates), not the ADS1115. Even then it buys
   diagnostic lead time, not protection.

**Recommended split of roles:**

| Path | Sensor | Rate | Purpose |
|---|---|---|---|
| Protection | ESP32 BOD + latch | µs, hardware | survive a collapse |
| Trim loop | internal ADC | 20–50 Hz | brightness budget against sag |
| Telemetry / SoC | ADS1115 | 128–860 SPS | precise, logged, calibrated |

## 24.5 Three traps in the ADS1115 plan

1. **Its input impedance fights a 440 kΩ divider.** The ADS1115's differential input impedance is in
   the MΩ range and scales with the PGA setting (roughly 22 MΩ at ±6.144 V down to ≈1 MΩ at
   ±0.256 V). With a 0.185 divider on a 5 V rail you would want the ±1.024 V range, where the source
   sees ~3.7 MΩ: **440 kΩ against 3.7 MΩ is a ≈12 % gain error**, and it drifts with temperature.
   Either give the ADS1115 channels their own low-impedance divider (e.g. 47 k + 10 k, ≈4.7 kΩ
   Thevenin, error < 0.2 %) or buffer them. Do **not** hang it on the existing 440 k/100 k pair and
   expect better numbers than the ESP32.
2. **16-bit resolution is a low-rate claim.** The noise-free resolution falls as the rate rises; at
   860 SPS the effective resolution is tens of µV, at 128 SPS it is ~10 µV. Fine either way for a
   rail — but it means "precise" and "fast" are the two ends of the same dial, and the guard only
   needs ~1 mV.
3. **R2 is not a shunt.** 220 mΩ at 2 A is 440 mV and 880 mW — a deliberate inrush limiter. A real
   shunt wants 10–50 mΩ plus a current-sense amplifier (INA226/INA181), and it belongs on the battery
   path, not in the charge input.

The I²C side is easy: the bus is currently just `U2` + `PORT1` + 2.2 k pull-ups, one master, so an
ADS1115 on `PORT1` (or on-board) has the bus to itself and the timing above holds without arbitration.

---
---

# Update 25 — R2 corrected, and what the monitoring path actually costs

## 25.1 R2 is a charge-path resistor, not a system shunt

Correction accepted, and §24.5(3) above was wrong. `R2` sits in series with the **charge path only**
(`VUSB` → `R2` → `U1` VCC), so it never carries the system current:

| What | Value |
|---|---|
| Current through R2 | ≤ the TP4056's CC, i.e. **≈0.40–0.46 A** at the charger input (545 mA into the cell at 3.7–4.2 V) |
| Drop across it | **89–101 mV** in CC |
| Dissipation | **36–47 mW**, not 880 mW |

Its purpose is to move part of the `(VIN − VBAT)` difference out of the TP4056's pass transistor and
into a resistor — at 5 V in and 3.7 V cell the charger would otherwise burn 0.71 W; R2 takes ≈9 % of
that and spreads it over a 1 W part. It also bounds the plug-in inrush into C26/C27, and the charger's
own CC loop bounds the inrush into the cell.

**That makes R2 a free charge-current sense point**, which is a better use than calling it a limiter:
≈90 mV of differential at 545 mA, and the ADS1115 at ±0.256 V resolves 7.8 µV/LSB ⇒ **≈35 mA/LSB**.
And because the TP4056 is linear, the cell current is recoverable from the measured input current:

> `I_cell ≈ I_in × (V_IN / V_BAT)`, both voltages already available — so the reading can be reported as
> charge current rather than input current.

**Two catches before hanging an ADC on it:**

1. **Common mode is 5 V.** The drop sits on top of ≈4.9 V. The ADS1115's analog inputs must stay
   within `GND − 0.3 … VDD + 0.3`, so at VDD = 3.3 V it cannot touch that node at all; it needs
   VDD = 5 V (then its I²C `VIH` is 0.7 × 5 = 3.5 V, above the ESP32's 3.3 V ⇒ level shifter needed).
2. **Do not divide it differentially with ordinary resistors.** Two matched dividers at 1 % across a
   5 V common mode gives ≈50 mV of differential error ⇒ **≈230 mA of current error**. A shunt this
   small ahead of a 4.2 V charger wants a current-sense amplifier (INA181/INA226 class) or a 0.1 %
   matched pair plus calibration.

## 25.2 Rail monitoring: the 3 V swing is exactly the lever

The read is right — because the ADS1115 accepts up to ~3.3 V while its PGA can still be set to a
wider range, the dividers no longer have to compress a 5 V rail into 0.9 V. A ratio near 0.6 is
enough, and a ratio near 0.6 is what makes the source impedance low enough that the input-impedance
error disappears:

| Rail | Divider | Ratio | Pin V at 5 V | Thevenin | Z_in error at ±6.144 V (22 MΩ) | Drain |
|---|---|---|---|---|---|---|
| **VCC / VUSB / +BATT** | 68 k + 100 k | 0.595 | 2.98 V | 40.5 kΩ | **0.18 %** | 30 µA |
| the same, tighter | 33 k + 47 k | 0.588 | 2.94 V | 19.4 kΩ | 0.09 % | 62 µA |
| **+3.3V** | 47 k + 47 k | 0.5 | 1.65 V | 23.5 kΩ | 0.11 % | 70 µA |
| 3.3 V, frugal | 100 k + 100 k | 0.5 | 1.65 V | 50 kΩ | 0.23 % | 33 µA |

Compare that with the 440 k/100 k pair: 0.185 ratio, 88 kΩ Thevenin, ≈0.4 % error — the same order,
but it cannot reach above 3.3 V at all, which is the deciding difference.

**The cost is current, not accuracy.** 30–70 µA per divider is three to seven times the board's entire
10 µA standby draw. If the monitors only need to run while awake, that is free. If they must run with
the latch open and the mask dark, gate the divider's top leg with a P-FET and a pull-up (off by
default), or accept 33 µA × N. There is no spare GPIO to switch it — the control would have to come
from an I²C expander on `PORT1`, which is also where the ADS1115 would live.

## 25.3 The monitoring architecture, settled

| Path | Sensor | Rate | Job |
|---|---|---|---|
| Collapse protection | ESP32 BOD + latch | µs, hardware | nothing in firmware can help |
| Trim loop | internal ADC, 2.5 dB | 20–50 Hz | brightness budget |
| Rail telemetry | ADS1115, VDD 3.3 V, 68k/100k dividers | 128–860 SPS | precise, logged, calibrated |
| Charge current | R2 220 mΩ + INA-type amp (or ADS1115 at 5 V + level shift) | 128–860 SPS | ≈35 mA/LSB, converted to `I_cell` |

## 23.2 `ON` — closed

Confirmed by the designer: **`ON` is active low and the 10 k pull-down to GND is correct**, so the
LM66200 is permanently enabled. The bench check proposed in §22.3 is withdrawn. Two consequences worth
keeping in mind: the mux can never be shut down in firmware (fine — its 1.32 µA is irrelevant), and it
has no way to force a source, so the automatic highest-voltage switchover is the only behaviour.

## 23.3 Audio L/R — the straps did not move

The 14:15:57 save is otherwise unchanged, but the channel straps are still:

| Amp | Strap | V(SD_MODE) | Channel | Connector | Wearer's side |
|---|---|---|---|---|---|
| U6 | R26 220 k | 1.03 V | **right** | J3 | **left** |
| U7 | R25 10 k | 3.0 V | **left** | J4 | right |

So with the board's front turned away from the wearer, J3 lands on the **left ear** and plays the
**right channel**. The `L` label is correct as a position and wrong as a channel until **R25 and R26
swap values** (10 k on U6, 220 k on U7). If the labels and the references were updated on the sheet,
the two resistor values are the part that decides it.

---
---

# Update 26 — production close-out (schematic)

Final state, 2026-11-18 23:38: **152 symbols, 132 nets, no accidental dangling nets.** The schematic is
closed; the consolidated pre-ship review is **`Production review.md`** in this directory, and it is the
document to read before ordering.

What changed since Update 25, and what is still open:

| Item | State |
|---|---|
| `Q1/Q3/Q4/Q5` | **AO3401 `C15127`** — the part the PMOS study measured, so §3's loss and junction numbers now apply verbatim |
| LED colours | fixed: `D4/D5/D6` = `C2297` green, `D3` = `C84256` red |
| 220 kΩ parts | fixed: `C17556`, no longer sharing the 100 kΩ code |
| `D8`, `BT3` | **off the board but still symbols with footprints assigned** — a *Update PCB from Schematic* would re-add both. Delete them before the project is archived |
| Microphone `U8` | moved to the **bottom side** (mirrored, rot 90, at 178.8 / 115.6). L/R is still `JP3` + `R37` 10 k, open = right channel; power is `+3.3V`, not `VCC` ✅ |
| `U10` LM66200 | `ON` confirmed active-low, the 10 k pull-down is correct, mux permanently enabled |
| 5 BOM rows | still without an LCSC code: `U10`, `U8`, `S1…S10`, `Q6/Q7`, `TF1` |

Note on this log's ordering: §23.2 and §23.3 above landed after Updates 24 and 25, so the file is not
strictly chronological from Update 23 onward. The content is intact; §23.2–23.3 and Updates 24–25 are
each self-contained.

Open questions that belong to the schematic — with recommendations — are **§8 Q1, Q2, Q4, Q5, Q8, Q9**
of `Production review.md`.

---
---

# Update 27 — the zener clamps are wired to the wrong pads (2026-11-18)

Found on review of `C46594680` (BZX84C3V3). The part and the footprint are right; **the symbol comes
from the wrong package family**, so its two terminals land on pads that are not the diode's.

| | |
|---|---|
| Symbol in use | `Diode:BZV55B3V0` — the BZV55 is a 2-lead SOD-80 glass diode: **pin 1 = K, pin 2 = A** |
| Symbol that matches the part | `Diode:BZX84Cxx` — SOT-23: **pin 1 = A, pin 2 = NC, pin 3 = K** (KiCad pairs it with `Package_TO_SOT_SMD:SOT-23` by default) |
| Footprint on the board | `Package_TO_SOT_SMD:SOT-23`, pads 1 / 2 / 3 |
| As built | pad 1 = `RX0` (D9) and `Button_GPIO` (D10); **pad 2 = GND; pad 3 = no net** |

The BZX84C's **cathode is pad 3**, and pad 3 is floating — so **neither clamp is connected**. `D9` and
`D10` protect nothing: `RX0` sees the CH340's 5 V through `R36` 2.2 k, and `Button_GPIO` sees the
+BATT-powered touch module at up to 4.2 V through `R13` 330, both into the ESP32's ESD diodes alone.
That is the state the UART level-shift work in Update 20 was meant to end.

**The trap in fixing it:** connecting pad 3 to GND instead would place the anode on the signal and the
cathode on GND — a forward-biased diode clamping the line at ≈0.7 V, which kills the UART and the
touch input outright. The correct wiring is **K (pad 3) → signal, A (pad 1) → GND, pad 2 (NC) empty**,
which also means the board needs two short traces re-routed (pad 1 changes from signal to GND, pad 3
from nothing to signal).

**Why DRC never said a word:** `footprint_filters_mismatch` is one of the seven ignored checks (§2 of
the layout notes). A BZV55 symbol on an SOT-23 footprint is exactly what that check is for; un-ignore
it before the next board.

Clamp voltage: 3.3 V is tight for a 3.3 V rail but adequate here — V_IH on the ESP32 is 2.48 V, and the
series resistors hold the clamp current at 0.77 mA (`RX0`) and 2.7 mA (touch), far inside a BZX84's
rating. A 3.6 V part would give more margin.

The `production/` outputs (generated 23:44) do **not** contain this fix — they were built from the same
schematic. Recorded as Q11 in `Production review.md`.

---
---

# Update 28 — current development state (roundtrip, 2026-11-19 00:30)

A single place where this file, `notes-2026-11-18-layout.md` and `Production review.md` agree with the
23:41 board and the 00:17 gerbers. Everything else in this file is the history of how we got here.

| Item | State |
|---|---|
| Module | **ESP32-WROOM-32 N8R2** (`C5361945`) — decided for firmware **and** product. PCB antenna, so the layout's −Y keep-out is the one that matters. The footprint is still named `PCM_Espressif:ESP32-WROOM-32UE` and the README still says UE; both are documentation/field fixes, not design changes |
| MOSFETs | `Q1/Q3/Q4/Q5` = **AO3401 `C15127`** — the part the PMOS switcher study measured, so its loss and junction numbers apply as written |
| Zeners | `D9`/`D10` = BZX84C3V3 `C46594680`, symbol renumbered **1 = A, 3 = K**, cathode on the signal, anode on GND ✅ (Update 27) |
| LEDs | `D3` red `C84256`, `D4/D5/D6` green `C2297`, `D2` blue `C965817` ✅ |
| Resistors | 100 k `C149504`, 220 k `C17556`, 10 k `C17414`, 330 `C17630`, 2.2 k `C17520`, 5.1 k `C27834` ✅ — but **`R39` carries the truncated code `C`** and **`R1` carries `1`** ❌ |
| Microphone | `U8` INMP441 on the **bottom side**, mirrored, rotation 90, at (178.8, 115.6); `+3.3V`, `JP3` + `R37` 10 k ⇒ open = **right** channel ✅ |
| Audio channels | `R26` 220 k on `U6` (right), `R25` 10 k on `U7` (left); `J3` = `U6`, `J4` = `U7`. With the board mirrored for the wearer, `J3` is the **left ear** — so swap `R25`/`R26` or relabel (Q2) |
| Power | `VCC` widened to 0.65/0.8 mm (0.69 Ω network, was 0.94 Ω); `+BATT` 0.12 Ω; guard floor stays 3.7–3.8 V |
| Latch | `IO4` (`IO32` is `Button2_GPIO` now); `PWR_SRC` = `IO35`; both ADC channels on `IO36`/`IO39` |
| Gerbers | regenerated **2026-11-19 00:17:18**, 19 s after the board save — they carry the diode fix and the widening |
| Firmware | `pinout.h`'s `MARAJOARA_V3` block is **stale but latent** (`button 19`, `latch 32`, `LED_output` on the mask chain while the comment says strip): no build selects it, so it is a task for the first flash, not for fabrication |
| Still open in the schematic | `D8`/`BT3` symbols with footprints assigned (a schematic→PCB sync would re-add both), five BOM rows without an LCSC code, `R52/R53` DNP with `U10` |

The order-side field work (malformed and missing LCSC codes, the UE footprint name, the populate-one
note for the mux, the CPL's Y axis) is itemised in **`Production review.md` §11** — none of it is a
schematic change.
