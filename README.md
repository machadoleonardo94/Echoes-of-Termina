# Echoes of Termina

> **Status:** current · verified 2026-12-10 · owner docs

An audio-visual devkit built from simple parts: a battery-powered ESP32 board with a
stereo speaker output, addressable LEDs, a microSD card and two buttons — plus the
desktop tool that authors the lightshows it plays.

![Echoes V1](Media/echoes-v1.jpg)

| | |
|---|---|
| **Hardware** | ESP32-WROOM-32 board, 2× MAX98357A I2S amplifiers, WS2812B output, microSD, TP4056 charger, 2 buttons |
| **Firmware** | Bluetooth A2DP sink, local SD playback, `.echoes` lightshow decoder, Wi-Fi control panel |
| **Desktop** | Python/PySide6 editor: drop in an MP3, design the LED animation, upload the project to the board |

Three separable pieces meeting at the microSD card and the `.echoes` script format:
`Hardware/`, `Firmware/` and `Executable/`. [STATUS](Docs/STATUS.md) is the one-page
answer to "what is true today"; [known limits](Docs/spec/limitations.md) has the detail.

## Start here

```powershell
cd Firmware\echoes_of_termina
pio run -e echoes-v1               # bench board, 8 MB
pio run -e echoes-v1 -t upload     # flash the bench board over OTA (espota)
```

The environment list and its per-board flags are in `platformio.ini`; the 4 MB
UART-only board is in
[`docs/four-mb-n4.md`](Firmware/echoes_of_termina/docs/four-mb-n4.md).

- **Editor:** `Executable\echoes\Run Echoes.bat` — see the [editor README](Executable/echoes/README.md).
- **Boards, BOM, pin map, fabrication outputs:** [Hardware](Hardware/README.md).
- **Everything else:** [Docs/README.md](Docs/README.md) indexes every document in the
  repository with its status and the date it was last checked.

## Firmware

Two mutually exclusive modes, chosen at boot from NVS and switchable at runtime:

**Bluetooth mode** — the board is an A2DP sink (`ESP32-A2DP`). The phone streams SBC
over the air, the sink decodes it and drives I2S directly: no file, no card. Feedback
tones and the volume overlay are mixed into the same output path.

**Wi-Fi mode** — the board raises its own AP from boot and serves the HTTP console on
port 80, then joins a saved network from `loop()`: the station attempt never blocks the
boot, and the console is reachable either way. The hotspot is `192.168.4.1`; once
associated, the console also answers on `echoes.local`, because mDNS is started when
there is a station address to publish.

Local playback is the ESP32-audioI2S decoder reading MP3/AAC/WAV from the card — there
is no OPUS or Vorbis decoder in the firmware, which is why the editor transcodes.
`.echoes` shows are never loaded into RAM: the decoder streams them off the card with
the playhead, so a long show costs the same memory as a short one.

Each of these has a document of its own:

| Topic | Document |
|---|---|
| Gestures and the wall UI | [`gesture-map-v3.md`](Firmware/echoes_of_termina/docs/gesture-map-v3.md) |
| Console routes | [`Docs/spec/console-api.md`](Docs/spec/console-api.md) |
| Updates: OTA, SD drop-in, UART | [`firmware-update.md`](Firmware/echoes_of_termina/docs/firmware-update.md) |
| Script format | [`Docs/spec/script-format.md`](Docs/spec/script-format.md) |
| Power, standby, telemetry | [`power-saving.md`](Firmware/echoes_of_termina/docs/power-saving.md), [`telemetry.md`](Firmware/echoes_of_termina/docs/telemetry.md) |

## Repository layout

| Path | Contents |
|---|---|
| `Hardware/` | KiCad projects under `PCBs/` (each with its fabrication outputs), printed-part sources under `Printed parts/`, power-path studies under `Simulation/` |
| `Firmware/` | PlatformIO firmware under `echoes_of_termina/`, an ESPHome port under `esphome/` |
| `Executable/` | Desktop editor under `echoes/`, browser prototype under `browser/` |
| `Media/` | Photos and demo clips, the Blender scene and build script under `renders/`, brochure assets under `brochure/` |
| `Tools/` | Bench reports, the audio→MP3 converter (Opus, Ogg, M4A), the documentation indexer |
| `Docs/` | The documentation index, specs, dated reports and vendor datasheets |

## Demo

| Clip | Shows |
|---|---|
| [Song of Storms test](Media/song-of-storms-test.mp4) | A `.echoes` lightshow played back on the mask |
| [FFT strip test](Media/fft-strip-test.mp4) | The generated spectrum animation driving a strip |

Board photos of the retired ESP32-C3 variant are in `Media/`; it is not a build target.
