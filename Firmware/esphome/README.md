# ESPHome firmware

> **Status:** current · verified 2026-12-09 · owner firmware

ESPHome port of Echoes V1, separate from the PlatformIO firmware in
`../echoes_of_termina/`. Target: ESP32-WROOM-32 **N4** (4 MB flash, no PSRAM),
flashed over UART.

## V1 pin map

From `../echoes_of_termina/src/shared/pinout.h` (`ECHOES_V1`). The fabricated
board uses button 4, latch 13, strip 25 and mic 27/26; the older 19/23/32
respin map is not valid.

| Function | GPIO | In `echoes.yaml` | State |
|---|---|---|---|
| WS2812 mask (Strip_out) | 25 | `led_mask_pin` | used |
| MAX98357A DIN / BCLK / LRC | 16 / 17 / 18 | `i2s_dout_pin`, `i2s_bclk_pin`, `i2s_lrclk_pin` | used |
| Button (RTC) | 4 | `button_pin` | used |
| Power latch (RTC) | 13 | `power_latch_pin` | used |
| Rail ADC (0.25x divider) | 36 | `adc_rail_pin` | used |
| INMP441 SCK / WS / SD | 27 / 26 / 34 | `mic_sck_pin`, `mic_ws_pin`, `mic_sd_pin` | deferred (PSRAM board) |
| microSD CLK / CMD / D0 | 14 / 15 / 2 | `sd_clk_pin`, `sd_cmd_pin`, `sd_d0_pin` | deferred |
| PROG / boot strap | 0 | `prog_pin` | spare |
| I2C SDA / SCL | 21 / 22 | `i2c_sda_pin`, `i2c_scl_pin` | spare |

## What is wired

- **I2S speaker** - `i2s_audio` + `speaker` on the MAX98357A (16/17/18, stereo
  44.1 kHz, 100 ms ring). This is the output for every audio path.
- **Wi-Fi audio stream** - `speaker_source` media player fed by the
  `audio_http` media source. Direct HTTP and HTTPS stream URLs are supported;
  `http:` is the safer choice on the no-PSRAM board. MP3 is the compiled codec.
- **HTTPS** - `time: sntp` plus the full ESP-IDF CA bundle, so certificate
  validation has a clock and a root store. TLS still costs ~30-40 KB of RAM.
- **Web server** - port 80, version 3, `local: true` so the UI assets are served
  from flash. The Logs panel streams the same output as the UART log; LED, ADC
  and button entities are controllable from the page. Web OTA is explicitly off.
- **Power latch** - GPIO13 is driven high in `on_boot` priority 800.
- **LED mask** - 28-pixel WS2812 chain on GPIO25, solid colour only. A click on
  the button toggles it for a quick hardware check.
- **Rail ADC** - GPIO36, 12 dB attenuation, x4 for the divider, 60 s updates.

## Deferred

- **SD playback** - ESPHome has no SD card component or SD media source.
- **Microphone / voice** - waits for the PSRAM board.
- **OTA** - waits for the N8 module. The N4 boots one 3.9 MB factory slot.
- **TTS / announcements** - low priority.
- **FFT / LED effects** - later; LEDs start as solid colour.

## Build and flash

`secrets.yaml` is ignored by git; copy `secrets.example.yaml` and fill it in.

```powershell
esphome config echoes.yaml     # validate
esphome run echoes.yaml --device COM7
```

`partitions_4mb.csv` gives one 3.9 MB factory slot, matching the PlatformIO
`echoes-v1-n4` target, so there is **no OTA**. The fallback AP is `Echoes` /
`marajoara`; open `http://192.168.4.1/` on it for the web UI and serial log. On
the normal network use `http://echoes.local/` or the device IP. A bad Wi-Fi
credential is otherwise fixed by reflashing over UART.

Config validated against ESPHome **2026.7.3**; a full build was not run here
(the local ESPHome install has no PlatformIO). The audio stack runs without
PSRAM; the buffers are deliberately small (24 KB network ring, 100 ms speaker
ring).
