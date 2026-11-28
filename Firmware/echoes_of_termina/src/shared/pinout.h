#ifndef PROJECT_GLOBAL_PINOUT
#define PROJECT_GLOBAL_PINOUT

#include "shared/dependencies.h"

//? ------------------------------------------------------------------------------------------
//*! Board pinout selection.
//*!
//*  Three pinout flags cover the four supported board/module combinations:
//*      -DECHOES_V1      → Echoes V1 PCB, ESP32-WROOM-32 N4 or N8 (no PSRAM)
//*      -DECHOES_V2      → Echoes V2 PCB, ESP32-WROOM-32 N8R2 (PSRAM target)
//*      -DMARAJOARA_V3   → Marajoara V3, ESP32-WROOM-32 N8R2 (PSRAM)
//*  There is no separate pinout for a flash-size variant; the N8R2 PSRAM study
//*  decides whether more flash is actually needed.
//*!
//*  V1 is the only map that puts I2S0 on GPIO16/17, the module's PSRAM CS/CLK
//*  pins, so V1 can never enable PSRAM. V2 and V3 leave IO16/17 free; their
//*  PSRAM availability therefore follows the fitted module, not the pin map.
//*  Defining zero boards, or more than one, is a hard error rather than a
//*  silent fallback onto the wrong hardware.
//*!
//*  Why compile time and not a runtime variable: the module's PSRAM chip is
//*  wired internally to GPIO16 (CS) and GPIO17 (CLK), so whether the external
//*  RAM may be used at all is a property of the pinout, and psramInit() runs
//*  before setup(). PINOUT_PSRAM_AVAILABLE is `ECHOES_HAS_PSRAM` AND
//*  `PINOUT_PSRAM_PINS_FREE`; testSPIRAM() in components/ESP32/setup.h is
//*  driven from it, and the invariant block below rejects a contradictory
//*  combination.
//? ------------------------------------------------------------------------------------------

#if (defined(ECHOES_V1) + defined(ECHOES_V2) + defined(MARAJOARA_V3)) != 1
#error "Define exactly one board: -DECHOES_V1, -DECHOES_V2 or -DMARAJOARA_V3 (see platformio.ini)"
#endif

#if defined(ECHOES_V1)

// ── Echoes V1 (bench board) ─────────────────────────────────────────────────
// Pin map: the FABRICATED V1 boards, which are what the firmware must drive.
// The V1 KiCad files were edited after fabrication and then reverted to this
// map (button 4, latch 13, strip 25, mic 27/26). An earlier respin plan
// (19/23/32) is not in the current files; do not reintroduce it. The
// production/ folder predates this revert, so it may still describe 19/23/32.
// The 2026-11-28 bench session cost a latch failure and a dark strip by
// following that respin plan; do not do it again. A future respin gets its own
// pinout/env.
// Fitted as N4 (4 MB) or N8 (8 MB); neither module has PSRAM.
#define PINOUT_NAME "Echoes V1"

// The MAX98357A sits on GPIO16/17/18 — the very GPIO16/17 the module's PSRAM
// chip uses for CS/CLK. Driving I2S therefore scrambles every external RAM
// access, so this pin map can never enable PSRAM, even with an N8R2 fitted.
#define PINOUT_PSRAM_PINS_FREE 0

// V1's latch (IO13) and button (IO4) are RTC-capable, so V1 uses the same
// latch-hold / light-sleep / standby path as V2/V3. The hold keeps the PMOS
// gate high while the digital domain is clock-gated; it is not a product
// exception. (The 0 values here were a leftover from the IO23/IO19 remap.)
#define PINOUT_BUTTON_RTC 1
#define PINOUT_LATCH_RTC 1

//* Outputs: V1 has a single LED channel, so only Mask_output exists; its net
//* is still called Strip_out on the V1 schematic. IO25 on the fabricated board.
#define Mask_output 25 // net: Strip_out

//* I2S_NUM_0 — MAX98357A speaker via the ESP32-A2DP sink
#define I2S_DOUT 16
#define I2S_BCLK 17
#define I2S_LRC 18

//* I2S_NUM_1 — INMP441 microphone. JP3 bridges L/R to GND for the left slot;
//* leave it on the 3V3 side for the right slot (the V1 mic is untested).
#define MIC_SCK 27
#define MIC_WS 26
#define MIC_SD 34 // input-only

//* microSD — 1-bit (CLK/CMD/D0 only)
#define SDMMC_CLK 14
#define SDMMC_CMD 15
#define SDMMC_D0 2

//* Extras:
#define prog_switch 0 // net: PROG, boot strap
#define button 4      // net: Button_GPIO (RTC)
#define latch 13      // net: latch_enable (RTC; held through light sleep)

//* I2C:
#define i2c_sda 21
#define i2c_scl 22

//* Analog input:
#define adc_rail 36         // net: ADC1_0 (rail), input-only
#define ADC_RAIL_SCALE 4.0f // V1 divider is 0.25 x V

#elif defined(ECHOES_V2) || defined(MARAJOARA_V3)

// ── Echoes V2 / Marajoara V3 (shared pin map) ────────────────────────────────
// V2 is the V1 form factor with the V3 pin map; there is deliberately no
// separate V2 pinout to maintain. The current V2 PCB is an intermediate
// revision (32U-N8, different LED/button/latch pins) and must be respun; V2
// revision waits for Marajoara V3 validation.
//
// V3 pin map: Hardware/PCBs/Marajoara_V3/Marajoara_V3.kicad_pcb, U2
// (ESP32-WROOM-32 N8R2; the KiCad footprint is still named ...32UE because it
// is the practical land pattern, while the sourced part is the PCB-antenna
// N8R2). GPIO16/17 are not broken out, which is what makes PSRAM usable.
//
// The map:
//   • mask chain Mask_out IO23, external strip Strip_out IO19
//   • button Button_GPIO IO33, button2 Button2_GPIO IO32
//   • latch IO4 (RTC), PWR_SRC IO35, cell ADC IO39, rail ADC IO36
//   • microphone BCLK IO25 / WS IO26 / DIN IO34
//   • speaker I2S0 DOUT IO13 / BCLK IO27 / LRC IO18
// All of IO4/IO32/IO33 are RTC-capable, so this is the only map with the full
// sleep/wake path. V1 cannot use it (see the V1 block).
#if defined(ECHOES_V2)
#define PINOUT_NAME "Echoes V2"
#else
#define PINOUT_NAME "Marajoara V3"
#endif
#define PINOUT_PSRAM_PINS_FREE 1
#define PINOUT_BUTTON_RTC 1
#define PINOUT_BUTTON2_RTC 1
#define PINOUT_LATCH_RTC 1

//* Outputs: mask chain first, external strip second. Only the mask chain is
//* driven by the current renderer; Strip_output is reserved for the second
//* channel work.
#define Mask_output 23  // net: Mask_out
#define Strip_output 19 // net: Strip_out (not driven yet)

//* I2S_NUM_0 — MAX98357A speaker, driven by the A2DP sink.
//* The DAC's BCLK and DIN moved onto the SDMMC data nets that the 1-bit microSD
//* no longer needs (IO27 = old SD_D2, IO13 = old SD_D3); LRC stays on 18.
#define I2S_DOUT 13     // net: I2S_SPK_D    (was SD_D3)
#define I2S_BCLK 27     // net: I2S_SPK_BCLK (was SD_D2)
#define I2S_LRC 18      // net: I2S_LRC

//* I2S_NUM_1 — INMP441 microphone, its own peripheral and its own clock pins.
#define MIC_SCK 25      // net: I2S_MIC_BCLK
#define MIC_WS 26       // net: I2S_MIC_WS
#define MIC_SD 34       // net: I2S_MIC_D (input-only)

//* microSD — 1-bit. The card only has CLK/CMD/D0 wired to the MCU, so D2/D3's
//* nets now carry the DAC's I2S signals.
#define SDMMC_CLK 14
#define SDMMC_CMD 15
#define SDMMC_D0 2

//* Extras:
#define prog_switch 0       // net: PROG, boot strap
#define button 33           // net: Button_GPIO (RTC)
#define button2 32          // net: Button2_GPIO (RTC; touch module output)
#define latch 4             // net: latch_enable (RTC, so the hold survives reset)

//* Power-source sense and the second ADC channel:
#define pwr_src 35          // net: PWR_SRC (input-only; not read yet)
                            // U10 fitted: LM66200 ST — high = VIN1/USB, low = VIN2/battery or fault.
                            // U10 DNP: R52/R53 divider — high = USB present, low = no USB.
#define adc_cell 39         // net: ADC1_1 (cell), input-only
                            // Divider is 100k/(220k + 220k + 100k) = 0.1852 x V on V2/V3.
#define ADC_RAIL_SCALE 5.4f // 1 / 0.1852
#define ADC_CELL_SCALE 5.4f // 1 / 0.1852

//* I2C:
#define i2c_sda 21
#define i2c_scl 22

//* Analog input:
#define adc_rail 36 // net: ADC1_0 (rail)

#endif

// ---------------------------------------------------------------------------
// PSRAM availability
// ---------------------------------------------------------------------------
//
// Two independent facts:
//   • ECHOES_HAS_PSRAM       — the fitted module has the 2 MB PSRAM part.
//   • PINOUT_PSRAM_PINS_FREE — the pin map leaves GPIO16/17 alone.
// Both must be true. This is what lets a no-PSRAM module keep the V2/V3 pin
// map without forcing a new pinout, and what blocks PSRAM on the V1 map.
#ifndef ECHOES_HAS_PSRAM
#define ECHOES_HAS_PSRAM 0
#endif

#define PINOUT_PSRAM_AVAILABLE (ECHOES_HAS_PSRAM && PINOUT_PSRAM_PINS_FREE)

#if ECHOES_HAS_PSRAM && !PINOUT_PSRAM_PINS_FREE
#error "ECHOES_HAS_PSRAM=1 but this pinout uses GPIO16/17 (the PSRAM CS/CLK pins)."
#endif

// ---------------------------------------------------------------------------
// Pinout invariants
// ---------------------------------------------------------------------------

// No pin may serve two functions. These run for every board, so a future edit
// that moves one define onto another function fails the build instead of
// producing a board that half works.
#define PINOUT_SAME(a, b) ((a) == (b))

#if PINOUT_SAME(button, prog_switch) || PINOUT_SAME(button, latch) || \
    PINOUT_SAME(prog_switch, latch)
#error "button, prog_switch and latch must be different pins"
#endif

#if PINOUT_SAME(I2S_DOUT, I2S_BCLK) || PINOUT_SAME(I2S_DOUT, I2S_LRC) || \
    PINOUT_SAME(I2S_BCLK, I2S_LRC)
#error "the three I2S speaker pins must be different"
#endif

#if PINOUT_SAME(MIC_SCK, MIC_WS) || PINOUT_SAME(MIC_SCK, MIC_SD) || \
    PINOUT_SAME(MIC_WS, MIC_SD)
#error "the three I2S microphone pins must be different"
#endif

#if PINOUT_SAME(SDMMC_CLK, SDMMC_CMD) || PINOUT_SAME(SDMMC_CLK, SDMMC_D0) || \
    PINOUT_SAME(SDMMC_CMD, SDMMC_D0)
#error "the microSD pins must be different"
#endif

#if PINOUT_SAME(Mask_output, I2S_DOUT) || PINOUT_SAME(Mask_output, I2S_BCLK) || \
    PINOUT_SAME(Mask_output, I2S_LRC) || PINOUT_SAME(Mask_output, button) ||    \
    PINOUT_SAME(Mask_output, latch)
#error "the LED data pin is shared with another function"
#endif

#if PINOUT_SAME(i2c_sda, i2c_scl)
#error "SDA and SCL must be different pins"
#endif

#if PINOUT_SAME(adc_rail, button) || PINOUT_SAME(adc_rail, latch)
#error "the ADC input is shared with a digital function"
#endif

// Optional pins are V3-only today, but they must not alias a core pin on any
// board. These checks are the reason Strip_output/button2/pwr_src/adc_cell can be
// added without editing the core invariants again.
#if defined(Strip_output) && (PINOUT_SAME(Strip_output, Mask_output) ||                                     \
                              PINOUT_SAME(Strip_output, I2S_DOUT) || PINOUT_SAME(Strip_output, I2S_BCLK) || \
                              PINOUT_SAME(Strip_output, I2S_LRC) || PINOUT_SAME(Strip_output, button) ||    \
                              PINOUT_SAME(Strip_output, latch))
#error "Strip_output shares a pin with the mask chain, I2S, button or latch"
#endif

#if defined(button2) && (PINOUT_SAME(button2, prog_switch) ||                                   \
                         PINOUT_SAME(button2, button) || PINOUT_SAME(button2, latch) ||         \
                         PINOUT_SAME(button2, Mask_output) || PINOUT_SAME(button2, I2S_DOUT) || \
                         PINOUT_SAME(button2, I2S_BCLK) || PINOUT_SAME(button2, I2S_LRC))
#error "button2 shares a pin with a core function"
#endif

#if defined(button2) && defined(Strip_output) && PINOUT_SAME(button2, Strip_output)
#error "button2 shares a pin with Strip_output"
#endif

#if defined(pwr_src) && (PINOUT_SAME(pwr_src, adc_rail) ||                                 \
                         PINOUT_SAME(pwr_src, adc_cell) || PINOUT_SAME(pwr_src, button) || \
                         PINOUT_SAME(pwr_src, button2) || PINOUT_SAME(pwr_src, latch))
#error "PWR_SRC shares a pin with an ADC, button or latch"
#endif

#if defined(adc_cell) && (PINOUT_SAME(adc_cell, adc_rail) ||                                 \
                          PINOUT_SAME(adc_cell, pwr_src) || PINOUT_SAME(adc_cell, button) || \
                          PINOUT_SAME(adc_cell, button2) || PINOUT_SAME(adc_cell, latch))
#error "the cell ADC shares a pin with an ADC, button or latch"
#endif

// The module has 40 GPIOs; anything above 39 does not exist.
#if (Mask_output < 0) || (Mask_output > 39) || (I2S_DOUT < 0) || (I2S_DOUT > 39) || \
    (I2S_BCLK < 0) || (I2S_BCLK > 39) || (I2S_LRC < 0) || (I2S_LRC > 39) ||         \
    (MIC_SCK < 0) || (MIC_SCK > 39) || (MIC_WS < 0) || (MIC_WS > 39) ||             \
    (MIC_SD < 0) || (MIC_SD > 39) || (SDMMC_CLK < 0) || (SDMMC_CLK > 39) ||         \
    (SDMMC_CMD < 0) || (SDMMC_CMD > 39) || (SDMMC_D0 < 0) || (SDMMC_D0 > 39) ||     \
    (prog_switch < 0) || (prog_switch > 39) || (button < 0) || (button > 39) ||     \
    (latch < 0) || (latch > 39) || (i2c_sda < 0) || (i2c_sda > 39) ||               \
    (i2c_scl < 0) || (i2c_scl > 39) || (adc_rail < 0) || (adc_rail > 39)
#error "a pinout define is outside the module's 0..39 GPIO range"
#endif

#if defined(Strip_output) && ((Strip_output < 0) || (Strip_output > 39))
#error "Strip_output is outside the module's 0..39 GPIO range"
#endif
#if defined(button2) && ((button2 < 0) || (button2 > 39))
#error "button2 is outside the module's 0..39 GPIO range"
#endif
#if defined(pwr_src) && ((pwr_src < 0) || (pwr_src > 39))
#error "PWR_SRC is outside the module's 0..39 GPIO range"
#endif
#if defined(adc_cell) && ((adc_cell < 0) || (adc_cell > 39))
#error "the cell ADC is outside the module's 0..39 GPIO range"
#endif

// GPIO34-39 are input-only. Anything the firmware drives must stay below 34.
#if (Mask_output >= 34) || (I2S_DOUT >= 34) || (I2S_BCLK >= 34) || \
    (I2S_LRC >= 34) || (SDMMC_CLK >= 34) || (SDMMC_CMD >= 34) ||   \
    (SDMMC_D0 >= 34) || (latch >= 34)
#error "a driven output is assigned to an input-only GPIO34-39"
#endif
#if defined(Strip_output) && (Strip_output >= 34)
#error "Strip_output is assigned to an input-only GPIO34-39"
#endif

// Both ADC channels must be ADC1 (GPIO32-39); ADC2 is unavailable while Wi-Fi
// is up, which is exactly when the rail/cell readings matter.
#if (adc_rail < 32) || (adc_rail > 39)
#error "adc_rail must be an ADC1 pin (GPIO32-39)"
#endif
#if defined(adc_cell) && ((adc_cell < 32) || (adc_cell > 39))
#error "adc_cell must be an ADC1 pin (GPIO32-39)"
#endif

// The module's PSRAM chip owns GPIO16 (CS) and GPIO17 (CLK). A pinout that
// claims either pin while expecting PSRAM to work will scramble every external
// RAM access — the failure that cost the V1 bring-up several days.
#if PINOUT_PSRAM_AVAILABLE
#if (Mask_output == 16) || (Mask_output == 17) || \
    (I2S_DOUT == 16) || (I2S_DOUT == 17) ||       \
    (I2S_BCLK == 16) || (I2S_BCLK == 17) ||       \
    (I2S_LRC == 16) || (I2S_LRC == 17) ||         \
    (MIC_SCK == 16) || (MIC_SCK == 17) ||         \
    (MIC_WS == 16) || (MIC_WS == 17) ||           \
    (MIC_SD == 16) || (MIC_SD == 17) ||           \
    (SDMMC_CLK == 16) || (SDMMC_CLK == 17) ||     \
    (SDMMC_CMD == 16) || (SDMMC_CMD == 17) ||     \
    (SDMMC_D0 == 16) || (SDMMC_D0 == 17) ||       \
    (prog_switch == 16) || (prog_switch == 17) || \
    (button == 16) || (button == 17) ||           \
    (latch == 16) || (latch == 17) ||             \
    (i2c_sda == 16) || (i2c_sda == 17) ||         \
    (i2c_scl == 16) || (i2c_scl == 17) ||         \
    (adc_rail == 16) || (adc_rail == 17)
#error "This pinout enables PSRAM but claims GPIO16/GPIO17 (the PSRAM chip's CS/CLK)."
#endif

#if defined(Strip_output) && ((Strip_output == 16) || (Strip_output == 17))
#error "PSRAM is enabled but the LED strip pin claims GPIO16/GPIO17."
#endif
#if defined(button2) && ((button2 == 16) || (button2 == 17))
#error "PSRAM is enabled but button2 claims GPIO16/GPIO17."
#endif
#if defined(pwr_src) && ((pwr_src == 16) || (pwr_src == 17))
#error "PSRAM is enabled but PWR_SRC claims GPIO16/GPIO17."
#endif
#if defined(adc_cell) && ((adc_cell == 16) || (adc_cell == 17))
#error "PSRAM is enabled but the cell ADC claims GPIO16/GPIO17."
#endif
#endif

#endif // PROJECT_GLOBAL_PINOUT
