# Echoes of Termina

An audio-visual devkit built from simple parts: a battery-powered ESP32 board with
a stereo speaker output, addressable LEDs, a microSD card and two buttons — plus the
desktop tool that authors the lightshows it plays.

![Echoes V1](Media/echoes-v1.jpg)

| | |
|---|---|
| **Hardware** | ESP32-WROOM-32 board, 2x MAX98357A I2S amplifiers, WS2812B output, microSD, TP4056 charger, 2 buttons |
| **Firmware** | Bluetooth A2DP sink, local SD playback, `.echoes` lightshow decoder, Wi-Fi control panel |
| **Desktop** | Python/PySide6 editor: drop in an MP3, design the LED animation, upload the project to the board |
| **Status** | v0.8.0 pre-release — bench bring-up done, mask full board validation pending |

The project is three separable pieces that meet at the microSD card and the
`.echoes` script format: `Hardware/` (KiCad boards), `Firmware/` (PlatformIO /
Arduino for ESP32), and `Executable/` (the Windows editor and analyser).

---

## Hardware

![PCB and mask render](Media/pcb-and-mask-render.jpg)

Deliberately small bill of materials — an ESP32 module, two I2S class-D amplifiers, a
microSD socket, a charging IC, a handful of passives and the LED chain.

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

### Boards

| Directory | What it is |
|---|---|
| `Hardware/PCBs/Echoes_of_Termina/` | The bench devkit board — the reference for the pinout and the first board to come up |
| `Hardware/PCBs/Echoes_V2/` | A second board revision kept as the upgrade path from `Echoes_of_Termina` — the bench board that takes a spring-loaded microSD tray |
| `Hardware/PCBs/Marajoara_V3/` | The mask board: ESP32-WROOM-32 N8R2 (footprint named `ESP32-WROOM-32UE`), 10 onboard WS2812B, DF13 ports for the LED strips, PSRAM usable |
| `Hardware/PCBs/Marajoara_V2/`, `Hardware/PCBs/Marajoara_PCB/` | Earlier revisions, kept for reference and upgrade paths |
| `Hardware/PCBs/LED breakout boards/Top_6_WS2812B/`, `Mid_2_WS2812B/`, `Bottom_8_WS2812B/` | Small daisy-chained LED carrier strips for the mask (6 / 2 / 8 pixels) |
| `Hardware/Printed parts/Basic Echoes case/` | Enclosure STLs for the bench board, plus its Fusion 360 archive (`Echoes box.f3z`) |
| `Hardware/Printed parts/Speaker_40mm_Case/` | Parametric OpenSCAD case for a 40 mm driver, with measured acoustics — see its own [README](Hardware/Printed%20parts/Speaker_40mm_Case/README.md) |

Every KiCad project lives under `Hardware/PCBs/` in its own directory, with that
board's fabrication outputs in its `production/` subdirectory; enclosure and printed
parts live under `Hardware/Printed parts/`.

The ESP32-C3 variant survives only in the `Media/` photos: it is retired, with no board
directory and no firmware project left in the tree. It had no microSD slot and no audio
stage, and kept its show in internal flash instead.

![Echoes V1 PCB render](Media/echoes-v1-pcb-render.jpg)

### Pinout

Compile-time, selected per environment (`src/shared/pinout.h`); defining two
boards, or none, is a build error rather than a silent fallback.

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

Three environments select a map — `echoes-v1`, `echoes-v1-n4` and `echoes-v2` — and
`src/shared/pinout.h` refuses to compile unless exactly one board flag is set. V1 keeps
the DAC on the PSRAM pins, so it builds with PSRAM off. The third column is the map the
`echoes-v2` build compiles, and the Marajoara V3 mask is wired to it: it moved I2S, the
SD lines, the buttons and the second LED channel off GPIO16/17. The middle column is the
intermediate Echoes V2 bench PCB (32U-N8): its LED, button and latch pins differ from the
target map, and it needs a respin before it is a build target — that is why the `echoes-v2`
environment compiles the third column instead.

That map closed the pin budget: GPIO5, GPIO12, GPIO16 and GPIO17 are left to strapping
and the PSRAM chip, GPIO1/GPIO3 to the UART0 console, and GPIO34–39 are input-only. The
mask chain and the external strip are two independent LED channels, the charger's
`CHRG#`/`STDBY#` drive panel LEDs only (no MCU status tap — charge state is inferred from
the rail and cell ADC channels), and the external button input is fed by a touch module
that presents itself as an ordinary active-high press.

`pinout.h` follows these maps; the V2/V3 block was corrected against
`Marajoara_V3.kicad_pcb` on 2026-11-21 (button 33, latch 4, mask 23 / strip 19, mic
BCLK 25 / WS 26). `Hardware/PCBs/Marajoara_V3/Docs/Production review.md` §3.2 records the
deltas and the firmware features they touch.

The module's PSRAM chip owns GPIO16 and GPIO17 internally. Echoes V1 puts I2S on
both of those pins, so that environment must build with PSRAM disabled — the pinout
header asserts this and refuses to compile a contradictory combination. The V2/V3 map
puts the amplifier on pins the 1-bit SD bus no longer needs, which is what makes PSRAM
usable there.

---

## Firmware

Two mutually exclusive modes, chosen at boot from NVS and switchable at runtime:

**Bluetooth mode** — the board is an A2DP sink (`ESP32-A2DP`). The phone streams SBC
over the air, the sink decodes it and drives I2S directly: no file, no card. Feedback
tones and the volume overlay are mixed into the same output path.

**Wi-Fi mode** — the board raises its own AP from boot and serves the HTTP console on
port 80, then joins a saved network from `loop()`: the station attempt never blocks the
boot, and the console is reachable either way. The hotspot is `192.168.4.1`; once
associated, the console also answers on `echoes.local`, because mDNS is started when
there is a station address to publish. The portal lists the card, starts and pauses
playback, sets volume, adjusts the LED strip, manages files, stages a firmware image and
reboots.

Local playback is the ESP32-audioI2S decoder reading MP3/AAC/WAV from the card —
there is no OPUS or Vorbis decoder in the firmware, which is why the editor
transcodes.

### Lightshow playback

`.echoes` scripts are not loaded into RAM. The decoder streams them off the card with
the playhead, so exactly one command is resident at a time and a long show costs the
same memory as a short one; seeks and rewinds re-scan from the start of the file. A
file that is not time-sorted is rejected at load rather than played as a burst.

A show follows the SD player's position. The same engine also runs a standalone show
with the radio switched off, which is what makes a card-plus-battery mask work
without a phone or a network.

### Two-button interface

Two buttons, one gesture engine. `services/buttons.h` turns pin levels into
debounced gestures and knows nothing else; `services/controls.h` decides what each
gesture does — it is the only place the interface is defined, so the map below can be
argued about (and changed) without touching the state machine.

| Button | Pin | Idle level | Note |
|---|---|---|---|
| `PROG` | GPIO0 | high, press shorts to GND | onboard boot button, single-purpose |
| `EXT` | GPIO4 | low, press feeds 3V3 | external button; a touch module on Marajoara V3 presents the same active-high press |

#### Gesture map

| Gesture | When it fires | `PROG` (GPIO0) | `EXT` (GPIO4) |
|---|---|---|---|
| **click** | released before 600 ms — and, on `EXT`, no further press within 400 ms | play / pause — with nothing loaded in Wi-Fi mode, resumes the last source (stream or SD file), falling back to a standalone show | next song — with nothing loaded in Wi-Fi mode, resumes the last source |
| **double** | two presses in one burst | — | cycle the LED animation: none → envelope → FFT |
| **triple** | three presses in one burst | — | switch mode (reboots the board) |
| **hold / repeat** | still down at 600 ms, then one repeat every 150 ms | volume down, 5 % per tick | volume up, 5 % per tick |
| **very long** | still down at 4000 ms | restart the current song | bring Wi-Fi back after a standalone show tore it down |

The two buttons are deliberately asymmetric. `PROG` is single-purpose, so its clicks
are committed **the instant the button comes up** — no 400 ms wait. `EXT` carries the
full multi-click ladder, and only its clicks pay that window, because at the moment of
release a second tap may still be coming. The window is a per-button property
(`multi_gap_ms`), not a global constant.

#### How a press is classified

Every press must survive a 25 ms debounce before the ladder even sees it. Then,
per button:

| Tier | Fires when | Result |
|---|---|---|
| `MIN_PRESS` | the press ends within 50 ms of starting | discarded as an electrical blip; an open click burst is left untouched |
| `CLICK` | released before 600 ms | `BTN_EV_CLICK` — `PROG` commits it on release; `EXT` waits 400 ms with no further press first |
| `DOUBLE` | two presses in one burst (`EXT` only) | `BTN_EV_DOUBLE` |
| `TRIPLE` | three presses in one burst (`EXT` only) | `BTN_EV_TRIPLE` — a fourth press stays a triple |
| `HOLD` | still down at 600 ms | `BTN_EV_HOLD`, then `BTN_EV_REPEAT` every 150 ms, then `BTN_EV_RELEASE` on let-go |
| `VERY_LONG` | still down at 4000 ms | `BTN_EV_VERY_LONG` once — it stops the repeat train |

A hold swallows the burst it interrupted: press-press-hold is a `HOLD`, never a
`DOUBLE` followed by a hold. A very-long hold also undoes the volume ramp its own
first four seconds performed, so "restart this song" never leaves the volume yanked to
one end.

#### Feedback

Each action answers back, because the two backends look identical from the outside:

- **Tones** — `audio_cues.h` mixes short cues into the audio (play, pause, next,
  confirm, deny, mode-switch arpeggio, and a rising/falling volume tick whose pitch
  reports the level; cues mix after volume control so they stay audible at any
  setting).
- **Strip overlay** — `ui_feedback.h` draws a volume bar while a ramp runs; the
  animation cycle blinks 1 / 2 / 3 times in blue to say *which* animation was landed
  on (the audio-reactive modes otherwise look identical while silent); a triple-click
  gets three blocking white flashes before the reboot; the very-long Wi-Fi restore
  gets two green flashes.
- **Serial log** — every line is timestamped; gestures print
  `[BTN] PROG/EXT <event> (<held> ms)`. The opt-in SD event log is documented in
  [`docs/telemetry.md`](Firmware/echoes_of_termina/docs/telemetry.md).

To trace the button pins, build a local copy with `-DBUTTON_TRACE=1` in
`build_flags`: every raw edge and a 5-second idle-level census are logged, and the
destructive gestures (mode switch, standalone show) are refused so a misread cannot
cost the verification session. There is no separate diagnostic environment.

The full evaluation, including measured press timings, the state diagrams and the
design decisions behind the map, is in
[`Firmware/echoes_of_termina/docs/two-button-ui.md`](Firmware/echoes_of_termina/docs/two-button-ui.md).

### Portal API

| Route | Purpose |
|---|---|
| `GET /api/status`, `/api/files`, `/api/info`, `/api/firmware` | state, directory listing, identity, staged image |
| `POST /api/play`, `/api/play-last`, `/api/stop`, `/api/pause`, `/api/next`, `/api/prev` | transport; from idle, Play repeats the remembered source |
| `POST /api/volume`, `/api/leds`, `/api/leds/test`, `/api/leds/layout-test` | volume (NVS), strip count/brightness/current budget/animation/layout, the two test overlays |
| `GET /api/radio`, `POST /api/radio/play`, `/api/radio/pause`, `/api/radio/stop`, `/api/radio/favorite` | web radio |
| `GET /api/net`, `POST /api/net/slot`, `/api/net/forget`, `/api/net/connect`, `/api/net/ap`, `/api/net/scan` | network card: saved networks, scan, hotspot |
| `POST /api/mode`, `/api/power/sleep`, `/api/power/off`, `/api/reboot` | mode switch (restarts), quiet sleep, latch off (409 while an alarm is armed; `force=1` overrides), reboot |
| `GET /api/clock`, `POST /api/clock/sync`, `/api/clock/set`, `GET /api/alarm/sources`, `POST /api/alarm`, `/api/alarm/test` | clock (NTP or manual) and alarm |
| `GET/POST /api/logs`, `POST /api/logs/erase` | telemetry log state/toggle, erase |
| `POST /api/upload`, `/api/download`, `/api/delete`, `/api/rmdir`, `/api/mkdir`, `/api/rename` | file management |
| `POST /api/stage-firmware`, `/api/firmware/apply` | staged image and apply (dual-slot builds only) |
| `POST /api/cue`, `GET/POST /api/sounds`, `POST /api/sdbench`, `GET/POST /api/stress` | bench tools: one cue, voice packs, SD throughput, power ramps (stress card only in the bench build) |

### Update paths

- **OTA (over the air, from the computer):** ArduinoOTA on boards in Wi-Fi mode (`espota`
  upload). The image travels over the network and is applied live.
- **Drop-in update (recommended, from the SD card):** an app image on the card as
  `/firmware.bin`, applied when the board is power-cycled — before Wi-Fi, I2S and the decoder
  claim RAM. How the image reached the card does not matter and the firmware cannot tell:
  `POST /api/stage-firmware` from a browser and a card moved to a PC reader both leave the same
  file in the same place.
- **Serial (first flash, from a USB-to-serial adapter on `PORT1`):** the bootloader and
  partition table — and the base image on a blank board — come from a PlatformIO session
  over the UART0 console on GPIO1/GPIO3. There is no data path over the USB-C connector,
  and no bridge to the card, by design; see the storage limitation below.
- **UART only (4 MB N4):** the N4 build has one app slot, so OTA and the SD drop-in are
  compiled out. Flash it over the serial adapter at 460800; see
  [`docs/four-mb-n4.md`](Firmware/echoes_of_termina/docs/four-mb-n4.md).
- **USB-C:** charging only. The connector carries power and nothing else, so once the
  board has a runnable image there is no reason to reach for a cable.

### Build

```powershell
cd Firmware\echoes_of_termina
pio run -e echoes-v1               # bench board, 8 MB
pio run -e echoes-v1-n4            # 4 MB dev board, UART only
pio run -e echoes-v2               # 8 MB + PSRAM target, PCB still to be respun
pio run -e echoes-v1 -t upload     # flash the bench board over OTA (espota)
```

| Environment | Board | Notes |
|---|---|---|
| `echoes-v1` | Echoes V1 (N8) | 8 MB, dual-slot OTA, PSRAM off (I2S owns GPIO16/17) |
| `echoes-v1-n4` | Echoes V1 (N4) | 4 MB single slot, UART only, dev board |
| `echoes-v2` | Echoes V2 target (N8R2) | 8 MB, dual-slot OTA, PSRAM on; PCB needs a respin |

`echoes-v1-n4` is a development target, not a production SKU. There is no N16 environment
(`boards/esp32-n16.json` is kept for a module that was never assembled) and no separate
diagnostic twin: the bench-only cards are compiled into the N4 build with
`-DSTRESS_TEST=1`.

The VS Code extension recommendation is **pioarduino**
(`.vscode/extensions.json`); it drives the same `platformio.ini` and `pio` core, so
the commands above do not change. The official PlatformIO IDE extension is marked
unwanted to avoid two copies of the core.

---

## The script format

One command per line, absolute timestamps against the audio file, LED addresses given
as `*` (all), a range `7-8`, or a list `4,11`:

```
0:07.226  SET  150 150 0        4,11   # set a colour now
0:07.327  FADE 150 150 0 80     4,11   # decay it, 80 % brightness lost per second
0:13.599  RAMP 0:03 0 0 255 255 0 0 *  # blue to yellow over three seconds
```

`SET` writes a colour, `FADE` decays it at a rate, `RAMP` interpolates between a
start and an end colour across a duration. Fades are time-based rather than
frame-based, so a strip of any length animates at the same speed.

A project file keeps one `[TrackName]` section per track, and a track may carry a
human label after its header — shown in the editor's track selector, and ignored by
the firmware (which skips `[...]` lines entirely):

```
[Slot 4] Column + Eyes (Drums)
# Imported from notes.mid
# Mask sector: Column + Eyes
# Instrument: Drums

0:04.032  FADE 32 96 224 99  9-12
```

---

## Desktop editor

![Editor — Lost Woods project](Media/editor-lost-woods.jpg)

`Executable/echoes/` is a PySide6 application. You give it an MP3, it plays the track
while you place animations on the LED map, and it uploads the finished project to the
board over the portal — no cable, no card swap.

- LED canvas: the mask layout is loaded from DXF artwork in `assets/`, so redrawing
  the artwork moves the zones instead of requiring code changes. The default board is
  the 28-zone Majora mask; a plain strip is just a different layout.
- Script editor and command toolbox: add `SET`/`FADE`/`RAMP` at the current playhead
  with a click, with a timestamp readout driving the write position.
- Note highway and envelope views for timing against the music.
- Importers: Clone Hero `.chart` and MIDI, both mapped onto the LED ring so a chart
  becomes a lightshow without hand-authoring.
- Spectrum analyser window (also standalone via `Run Spectrum.bat`) for picking
  frequencies before deciding where an animation lives.
- Track slots, mixdown of multiple audio stems to one MP3, macro hotkeys, metadata
  (`song.ini`), and a hardware-version converter that remaps LED numbering between
  board revisions.
- Device panel: mDNS discovery of `echoes.local`, file browser, upload, and remote
  play/pause.

Requirements: Python 3.10+ with PySide6 (installed automatically on first run) and
`ffmpeg` on `PATH` if the source audio is not already MP3. Launch with
`Run Echoes.bat`.

![Standalone FFT spectrum analyser](Media/spectrum-analyser.jpg)

An importer is included for translating .chart and .midi files used in Clone Hero projects.
The importer composes the label as `zone (instrument)` — "Column + Eyes" + MIDI track
`PART DRUMS` → `Column + Eyes (Drums)` (the `PART ` prefix is dropped and shouting
names are title-cased; a bare `.chart` section such as `ExpertSingle` contributes no
instrument) — and writes `# Mask sector:` / `# Instrument:` comments into the body so
the saved project documents where the track came from. The track selector shows the
label alone (falling back to the stored section name for unlabelled tracks), and
Script Properties labels its rows *Track 1..N* and lets you edit each label, whose
field shows the full `zone (instrument)` text. Merged mask exports carry no headers,
so labels never reach the board.

![Importer — Template](Media/Importer-from-Clone-Hero.jpg)


---

## Demo

| Clip | Shows |
|---|---|
| [Song of Storms test](Media/song-of-storms-test.mp4) | A `.echoes` lightshow played back on the mask |
| [FFT strip test](Media/fft-strip-test.mp4) | The generated spectrum animation driving a strip |

Additional board photos in `Media/`: `c3-testfit.jpg` and `c3-no-audio.jpg`
show the C3 variant. It is **legacy** — kept for the record and visible in the photos,
not a board to build today — and it differs from the ESP32 designs in ways that matter:
it has **no microSD slot** and no audio stage, so the show lives in the module's
internal flash filesystem (`LittleFS`, uploaded with `pio run -t uploadfs`), which is
about 1.4 MB on the 4 MB module against a card that is measured in gigabytes. That
build also reads the whole script into RAM rather than streaming it, supports `SET` and
`FADE` only, and drives a fixed 28-pixel chain. The project itself was retired and removed
from the tree; these photos are what is left.

| C3 test fit | C3 board, no audio stage |
|---|---|
| ![C3 test fit](Media/c3-testfit.jpg) | ![C3 without audio](Media/c3-no-audio.jpg) |

---

## Repository layout

| Path | Contents |
|---|---|
| `Hardware/` | KiCad projects under `PCBs/` (each with its fabrication outputs), printed-part sources under `Printed parts/`, DXF artwork and STEP/STL models |
| `Firmware/echoes_of_termina/` | The ESP32 firmware — components, services, shared pinout, partition tables |
| `Executable/echoes/` | Desktop editor, FFT analyser, `projects/` folder, release builder |
| `Datasheets/` | Vendor datasheets (MAX98357A) |
| `Media/` | Photos, renders and demo clips used by this document |
| `dist/` | Packaged pre-releases: editor ZIP, firmware images, checksums |

---

## Status and known limitations

- **Bluetooth, SD playback and the console work without PSRAM.** The old limit — the
  portal could not coexist with the decoder — was removed by serving the pages from
  flash as build-time gzip and by vendoring the audio library with an 8×512 I2S DMA
  ring. Wi-Fi mode also hands the Bluetooth reservation back to the heap on the way in
  (~48 KB measured). PSRAM is still useful margin, and three IDF levers remain untried on
  the V2/V3 map:
  `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY` (lwIP/net80211/pp/bt BSS into PSRAM),
  `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` (prefer PSRAM for Wi-Fi buffers) and
  `CONFIG_SPIRAM_SPEED_80M`. Even with PSRAM, IDF holds back 32 KB of DMA-capable
  internal RAM (`CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL`), because DMA into external
  RAM has real limits.
- **The microphone is unbuilt.** The INMP441 is on the board and on its own I2S
  peripheral with its own pins, but there is no capture path in the firmware and
  nothing has been measured.
- **The C3 variant is retired.** No microSD slot and no audio: a show had to fit in the
  module's internal flash, loaded into RAM wholesale rather than streamed, and the script
  dialect stopped at `SET` and `FADE`. The firmware project was removed from the tree and
  the photos in `Media/` are what remain; it is not a supported target.
- **Web radio is experimental, not PSRAM-only.** With the 8×512 DMA patch and the
  Bluetooth reservation released, a stream starts above 82 KB free (52 KB once the player
  exists) and the web-stream input ring is 24 KB usable — ~1.5 s at 128 kbit/s. One AAC
  stream played on the N4 bench; on the PSRAM-less boards that ring is still the only
  margin against Wi-Fi jitter, so expect stutter on a busy network. Echoes V2's PSRAM
  gives the library a 300 KB ring and the decoder and lwIP more room, and is the target
  once the PCB is respun. HTTPS needs ~60 KB after the player and is effectively
  PSRAM-only. The firmware refuses below the gates with the numbers instead of spending
  the heap and reporting "not a playable stream" six seconds later.
- **A long strip runs the generated animations slower by design.** The strip may hold
  8 % of the loop (`LIGHTSHOW_STRIP_DUTY_PCT`), so 28 LEDs run at the 60 fps ceiling and
  144 LEDs at ~18 fps; a longer strip or a heavier file gives up frame rate before the
  audio does.
- The MAX98357A channel-select resistors decide which amplifier carries which channel;
  verify them per board before trusting a stereo test. The default value is 1M for (L+R)/2. Swap for 10k for Left channel, and 220k for Right Channel
- Marajoara V3 is routed and DRC-clean (155 footprints, 758 tracks, 185 vias, 0 unconnected). It adds a second LED channel and the PSRAM-safe pin remap, and its charger has no `CHRG#`/`STDBY#` taps to the MCU — charge state is inferred from the rail and cell ADC channels instead. The pin map, the deltas against `pinout.h`, and the pre-ship checklist are in `Hardware/PCBs/Marajoara_V3/Docs/Production review.md`; the two-button UI rules are in `Firmware/echoes_of_termina/docs/two-button-ui.md` §13.
- **FTP is compiled out by default** (`PORTAL_ENABLE_FTP=0`): the object alone costs
  ~3 KB of static RAM and the portal covers file management. Add
  `-DPORTAL_ENABLE_FTP=1` to a local build to re-enable it.
- **The ESP32-S3 cannot carry this firmware as it stands, and the reason is the radio, not
  the RAM.** Espressif lists Bluetooth Classic (BR/EDR) as ESP32-only; the S3 is Bluetooth LE
  only, and A2DP — the profile the sink speaks — is a Classic one, so Bluetooth mode cannot be
  built on an S3 at all, and LE has no media-streaming profile this project could use instead.
  The S3's other famous gap, the internal I2S DAC, does not apply here: the MAX98357A is the
  DAC. Everything else in the BOM is present on the S3 — two I2S peripherals for the
  speaker and the INMP441, SDMMC, RMT for the LED data, up to 8 MB of octal PSRAM, an LX7
  core with SIMD — but not more room where it counts: Espressif's own comparison puts a
  Wi-Fi station at 273 KB free on an S3 against 230 KB on an ESP32, and the ~32 KB of
  DMA-capable internal RAM the decoder waits behind is held back on both. It is still a new
  board rather than a substitution:
  GPIO22-25 do not exist on the S3 and carry the LED data line and I2C SCL today, the ADC is
  GPIO1-20 only, `latch` on GPIO32 is not an RTC GPIO there and would not hold through a
  reset, and an octal-PSRAM module takes GPIO33-37 for flash and PSRAM — which is where the
  mic data line and the ADC input live now. It is a fallback, not a plan: board work stays on
  the ESP32 N8R2, and an S3 is judged against Marajoara V3's measurements rather than instead
  of them.
- **There is no on-board data path to the card, deliberately.** File management is the Wi-Fi
  portal or pulling the card and using a reader on the PC; USB-C on the board is a charging
  port and nothing else. A bridge MCU between the host and the ESP32 was the
  alternative and was rejected: it needs a second chip, a link and a protocol on both sides, and
  the card still ends up as the interface for anyone who will not use Wi-Fi — which makes the
  socket itself a product decision rather than a BOM line. The mask boards keep the hinged
  socket, which holds a seated card against a device that gets carried and hung; Echoes V2,
  which lives on a bench, takes a spring-loaded tray so the card can be swapped without
  fingernails.
- **A USB bridge was dropped on cost, not on speed.** The speed was never the binding
  constraint: a project is 2–5 MB — one song plus its lightshow — and uploads happen one
  project at a time. USB Full-Speed tops out at 12 Mbit/s (about 1 MB/s), and a plain
  USB-serial bridge at 2 Mbaud carries roughly 180 KB/s, which still moves a 5 MB project
  in well under a minute; a cheap CH340G-class chip would do the job. What ruled it out
  was the price of the convenience: a second chip, a link and a protocol on both sides,
  for file movement the Wi-Fi portal already covers — while bulk library management is
  what an SD card reader is for, at several hundred times the throughput. So the budget
  went elsewhere: one project at a time drops over the Wi-Fi portal, and the library is a
  card reader's job.
