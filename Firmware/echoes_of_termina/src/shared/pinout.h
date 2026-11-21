#ifndef PROJECT_GLOBAL_PINOUT
#define PROJECT_GLOBAL_PINOUT

#include "shared/dependencies.h"

//? ------------------------------------------------------------------------------------------
//*! Board pinout selection.
//*!
//*  Exactly one board flag, set by the build environment in platformio.ini:
//*      -DECHOES_V1      → Echoes V1 bench board
//*      -DECHOES_V2      → Echoes V2 bench revision
//*      -DMARAJOARA_V3   → Marajoara V3 mask board
//*!
//*  All three carry an ESP32-WROOM-32 module, but the pin maps differ: V1 puts
//*  the DAC on the PSRAM pins, V2 moved I2S, the SD lines and both LED
//*  channels, and V3 closed the pin budget and re-assigned the button, the
//*  latch and the microphone pair. Defining zero boards, or more than one, is a
//*  hard error rather than a silent fallback onto the wrong hardware.
//*!
//*  Why compile time and not a runtime variable: the module's PSRAM chip is
//*  wired internally to GPIO16 (CS) and GPIO17 (CLK), so whether the external
//*  RAM may be used at all is a property of the pinout, and psramInit() runs
//*  before setup(). PINOUT_PSRAM_AVAILABLE below is what testSPIRAM() in
//*  components/ESP32/setup.h is driven from.
//? ------------------------------------------------------------------------------------------

#if (defined(ECHOES_V1) + defined(ECHOES_V2) + defined(MARAJOARA_V3)) != 1
#error "Define exactly one board: -DECHOES_V1, -DECHOES_V2 or -DMARAJOARA_V3 (see platformio.ini)"
#endif

#if defined(ECHOES_V1)

// ── Echoes V1 (bench board) ─────────────────────────────────────────────────
// Pin map: Hardware/PCBs/Echoes_of_Termina/Echoes_of_Termina.kicad_pcb, U3.
#define PINOUT_NAME "Echoes V1"

// The MAX98357A sits on GPIO16/17/18 — the very GPIO16/17 the module's PSRAM
// chip uses for CS/CLK. Driving I2S therefore scrambles every external RAM
// access, so PSRAM must stay disabled on this board (see setup.h testSPIRAM).
#define PINOUT_PSRAM_AVAILABLE 0

//* Outputs:
#define LED_output 25

//* I2S_NUM_0 — MAX98357A speaker via the ESP32-A2DP sink
#define I2C_DOUT 16
#define I2C_BCLK 17
#define I2C_LRC 18

//* I2S_NUM_1 — INMP441 microphone. Wire its L/R pin to GND for the left channel.
#define MIC_SCK 27
#define MIC_WS 26
#define MIC_SD 34

//* microSD — 1-bit (CLK/CMD/D0 only)
#define SDMMC_CLK 14
#define SDMMC_CMD 15
#define SDMMC_D0 2

//* Extras:
#define prog_switch 0
#define button 4
#define latch 13

//* I2C:
#define i2c_sda 21
#define i2c_scl 22

//* Analog input:
#define adc_input 36

#elif defined(ECHOES_V2)

// ── Echoes V2 (bench revision) ──────────────────────────────────────────────
// Pin map: Hardware/PCBs/Echoes_V2/Echoes_V2.kicad_pcb, U3 (ESP32-WROOM-32U-N8,
// 8 MB flash, no PSRAM). V2 is the board that took the I2S and SD traffic off
// the PSRAM pins, split the LED data into two channels and moved the external
// button to IO19; the latch stayed on IO32.
#define PINOUT_NAME "Echoes V2"
#define PINOUT_PSRAM_AVAILABLE 0

//* Outputs: onboard mask chain first, external strip port second.
#define LED_output 23 // net: Mask_out
#define LED_strip 33  // net: Strip_out

//* I2S_NUM_0 — MAX98357A speaker, on the SDMMC data nets the 1-bit card skips.
#define I2C_DOUT 13 // net: I2S_SPK_D
#define I2C_BCLK 27 // net: I2S_SPK_BCLK
#define I2C_LRC 18  // net: I2S_LRC

//* I2S_NUM_1 — INMP441 microphone.
#define MIC_SCK 26 // net: I2S_MIC_BCLK
#define MIC_WS 25  // net: I2S_MIC_WS
#define MIC_SD 34  // net: I2S_MIC_D (input-only pin)

//* microSD — 1-bit; D1 is wired to IO4 but the card is read 1-bit.
#define SDMMC_CLK 14
#define SDMMC_CMD 15
#define SDMMC_D0 2

//* Extras:
#define prog_switch 0 // net: PROG
#define button 19     // net: Button_GPIO
#define latch 32      // net: latch_enable (RTC GPIO, so the hold survives reset)

//* I2C:
#define i2c_sda 21
#define i2c_scl 22

//* Analog input:
#define adc_input 36 // net: ADC1_0 (rail)

#elif defined(MARAJOARA_V3)

// ── Marajoara V3 ────────────────────────────────────────────────────────────
// Pin map: Hardware/PCBs/Marajoara_V3/Marajoara_V3.kicad_pcb, U2
// (ESP32-WROOM-32UE, N8R2). GPIO16/17 are not broken out on this board, which is
// what makes the 2 MB PSRAM usable here.
//
// This block follows the board files, not the older plan documents:
//   • the mask chain is Mask_out (IO23) and the strip port is Strip_out (IO19)
//   • the external button is Button_GPIO (IO33) and the touch button is
//     Button2_GPIO (IO32)
//   • the power latch is IO4 (RTC, so the hold works)
//   • PWR_SRC is IO35 and the cell channel is IO39; the rail stays on IO36
//   • the microphone clock pair is BCLK IO25 / WS IO26, the reverse of V2
#define PINOUT_NAME "Marajoara V3"
#define PINOUT_PSRAM_AVAILABLE 1

//* Outputs: onboard mask chain first, external strip port second.
#define LED_output 23 // net: Mask_out
#define LED_strip 19  // net: Strip_out

//* I2S_NUM_0 — MAX98357A speaker, driven by the A2DP sink.
//* The DAC's BCLK and DIN moved onto the SDMMC data nets that the 1-bit microSD
//* no longer needs (IO27 = old SD_D2, IO13 = old SD_D3); LRC stays on 18.
#define I2C_DOUT 13 // net: I2S_SPK_D    (was SD_D3)
#define I2C_BCLK 27 // net: I2S_SPK_BCLK (was SD_D2)
#define I2C_LRC 18  // net: I2S_LRC

//* I2S_NUM_1 — INMP441 microphone, its own peripheral and its own clock pins.
#define MIC_SCK 25 // net: I2S_MIC_BCLK
#define MIC_WS 26  // net: I2S_MIC_WS
#define MIC_SD 34  // net: I2S_MIC_D (input-only pin)

//* microSD — 1-bit. The card only has CLK/CMD/D0 wired to the MCU on this
//* board, so D2/D3's nets now carry the DAC's I2S signals.
#define SDMMC_CLK 14
#define SDMMC_CMD 15
#define SDMMC_D0 2

//* Extras:
#define prog_switch 0 // net: PROG
#define button 33     // net: Button_GPIO
#define button2 32    // net: Button2_GPIO (touch module output)
#define latch 4       // net: latch_enable (RTC GPIO, so the hold survives reset)

//* Power-source sense and the second ADC channel:
#define pwr_src 35  // net: PWR_SRC
#define adc_cell 39 // net: ADC1_1 (cell), input-only

//* I2C:
#define i2c_sda 21
#define i2c_scl 22

//* Analog input:
#define adc_input 36 // net: ADC1_0 (rail)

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

#if PINOUT_SAME(I2C_DOUT, I2C_BCLK) || PINOUT_SAME(I2C_DOUT, I2C_LRC) || \
    PINOUT_SAME(I2C_BCLK, I2C_LRC)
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

#if PINOUT_SAME(LED_output, I2C_DOUT) || PINOUT_SAME(LED_output, I2C_BCLK) || \
    PINOUT_SAME(LED_output, I2C_LRC) || PINOUT_SAME(LED_output, button) ||   \
    PINOUT_SAME(LED_output, latch)
#error "the LED data pin is shared with another function"
#endif

#if PINOUT_SAME(i2c_sda, i2c_scl)
#error "SDA and SCL must be different pins"
#endif

#if PINOUT_SAME(adc_input, button) || PINOUT_SAME(adc_input, latch)
#error "the ADC input is shared with a digital function"
#endif

// The module has 40 GPIOs; anything above 39 does not exist.
#if (LED_output < 0) || (LED_output > 39) || (I2C_DOUT < 0) || (I2C_DOUT > 39) || \
    (I2C_BCLK < 0) || (I2C_BCLK > 39) || (I2C_LRC < 0) || (I2C_LRC > 39) ||       \
    (MIC_SCK < 0) || (MIC_SCK > 39) || (MIC_WS < 0) || (MIC_WS > 39) ||           \
    (MIC_SD < 0) || (MIC_SD > 39) || (SDMMC_CLK < 0) || (SDMMC_CLK > 39) ||       \
    (SDMMC_CMD < 0) || (SDMMC_CMD > 39) || (SDMMC_D0 < 0) || (SDMMC_D0 > 39) ||   \
    (prog_switch < 0) || (prog_switch > 39) || (button < 0) || (button > 39) ||   \
    (latch < 0) || (latch > 39) || (i2c_sda < 0) || (i2c_sda > 39) ||             \
    (i2c_scl < 0) || (i2c_scl > 39) || (adc_input < 0) || (adc_input > 39)
#error "a pinout define is outside the module's 0..39 GPIO range"
#endif

// The module's PSRAM chip owns GPIO16 (CS) and GPIO17 (CLK). A pinout that
// claims either pin while expecting PSRAM to work will scramble every external
// RAM access — the failure that cost the V1 bring-up several days.
#if PINOUT_PSRAM_AVAILABLE
#if (LED_output == 16) || (LED_output == 17) ||   \
    (I2C_DOUT == 16) || (I2C_DOUT == 17) ||       \
    (I2C_BCLK == 16) || (I2C_BCLK == 17) ||       \
    (I2C_LRC == 16) || (I2C_LRC == 17) ||         \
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
    (adc_input == 16) || (adc_input == 17)
#error "This pinout enables PSRAM but claims GPIO16/GPIO17 (the PSRAM chip's CS/CLK)."
#endif

#if defined(LED_strip) && ((LED_strip == 16) || (LED_strip == 17))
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
