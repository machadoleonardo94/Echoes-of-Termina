# Echoes Studio — browser tool

> **Status:** draft · verified 2026-10-29 · owner desktop

A browser prototype of the Echoes desktop editor. Open a page, load a track,
place `SET` / `FADE` / `RAMP` cues on the 28-zone mask, preview it against the
waveform, and export the same `.echoes` project the firmware already reads.
No Python, no PySide6, no ffmpeg on the happy path.

It also fetches the current release firmware and verifies its SHA-256.

> **Status: prototype, not a replacement.** The editing loop is real and has
> been exercised in Chrome. Device discovery, Wi-Fi upload and USB flashing are
> deliberately absent — see [The three jobs](#the-three-jobs), especially
> [USB](#2-upload-over-usb--not-with-this-board-not-as-a-one-click).

---

## Run it

Serve the **repository root**, not just this folder — the firmware panel reads
`dist/`. Any static server works; these are two convenient ones:

```powershell
# from the repository root
npx serve .
# or, if Python happens to be installed:
python -m http.server 8000
```

Then open `http://localhost:3000/Browser%20tool/` (or port 8000). Click
**Load demo** for a 24-second synthesized track with a ready-made 79-cue show,
or drop an MP3 on the page.

`localhost` matters: Web Crypto (firmware SHA-256) and the File System Access
API require a secure context. `http://192.168.x.x` is not one.

The tool itself is static HTML/CSS/ES modules. Python only appears above as one
convenient static server; any static file server works.

---

## What is wired

| Area | State |
|---|---|
| Audio decode | MP3, WAV, AAC/M4A, FLAC and OGG through Web Audio |
| Waveform | peak + RMS envelope with a **Wave** height slider (persisted) |
| Timeline | wheel zoom, horizontal scrollbar, shift/middle-drag pan, fit |
| Mask | same `echoes_outline.dxf` and `majoras.png` as the desktop editor, same eye-anchor alignment |
| Zones | click to toggle, drag to paint, shift-click to add/remove; labels on hover/selection or via **Numbers** |
| Cues | `SET`, `FADE`, `RAMP`; per-cue time, colour A/B, duration, decay, LED spec |
| Cue list | dense two-column list on wide screens, draggable height; double-click a colour chip to recolour |
| Preview | merged from every track, evaluated at the playhead |
| Tracks | add, rename (double-click), delete; project keeps one `[Track]` section per track |
| Export | project `.echoes`, merged `.echoes`, audio, and a folder via `showDirectoryPicker` |
| Audio fallback | a non-MP3 source is exported as 16-bit WAV (the firmware decodes WAV) |
| History | undo / redo (Ctrl+Z / Ctrl+Shift+Z) |
| Firmware | prototype only: reads the old `dist/v0.8.0-pre/SHA256SUMS.txt`; final panel is planned below |
| Persistence | none — refresh loses the project (prototype) |

The script model is a direct port of
[`Executable/echoes/core/script_engine.py`](../echoes/core/script_engine.py):
same timestamps, LED specs, fade maths and command grammar. `SET` / `FADE` /
`RAMP` round-trip through `parseProject` → `serializeProject` unchanged.

---

## Firmware upload (planned, not in this build)

The release layout is being separated:

- `dist/` — executable release files only (the editor/standalone build).
- `firmware/<version>/<board>.bin` — compiled app-only images plus a
  `latest.json` manifest with size and SHA-256.

The final firmware panel will offer two entry points:

1. **Choose a local `.bin`** — works offline, verified with SHA-256.
2. **Fetch from source** — pulls the current image from the project's GitHub
   release page, verified with SHA-256.

Wi-Fi update stays the preferred path: the device portal stages the app-only
image to `/firmware.bin` with the existing `/api/stage-firmware`, calls
`/api/reboot`, and `updatefromSD()` applies it before Wi-Fi starts. No new
flash-write code is needed for that. Direct OTA (`/api/ota`) is reserved for the
future SD-less board.

This prototype still reads the old `dist/v0.8.0-pre` manifest so it remains
testable; it will be pointed at `/firmware` when the panel is rebuilt.

---

## What is not wired

- **Device discovery / Wi-Fi upload.** The desktop editor's device panel is not
  here. The reason is architectural, not laziness — see below.
- **USB flashing / serial monitor.** Blank boards are flashed by the maintainer
  over serial; this is not a user-facing feature. End users get the Wi-Fi
  staging path or the SD fallback described above.
- **MP3 encoding.** Web Audio decodes MP3 but does not encode it. MP3 sources
  are copied as-is; everything else becomes WAV. A 4-minute stereo WAV is about
  40 MB, which is fine for a card but not elegant. `lamejs` or `ffmpeg.wasm`
  would close this gap at the cost of a dependency.
- **Importers, note highway, FFT, macros, metadata.** The Clone Hero `.chart`
  and MIDI importers, the note highway, the spectrum analyser, macro keys and
  `song.ini` metadata are still only in the desktop editor.
- **Multi-user / cloud.** Everything is local. No project leaves the browser.

---

## The three jobs

### 1. Fetch the current firmware — yes

`Firmware` reads the release manifest next to the app, lists the three app
images, fetches one, hashes it with `crypto.subtle.digest('SHA-256', …)` and
compares against the manifest before offering the download.

What a browser cannot do is **build** the firmware. PlatformIO stays in CI or on
a maintainer's machine; the browser is a distribution and verification client.
That is a good split: the bytes users flash are the bytes the release signed
with a checksum.

Two caveats:

- The manifest path is hard-coded to `../dist/v0.8.0-pre/`. A real release would
  read a versioned `latest.json` (or the GitHub Releases API, which sends CORS
  headers) and keep the checksum alongside it.
- `crypto.subtle` is unavailable on a plain-HTTP LAN origin. Serve over
  `localhost` or HTTPS, or ship a small JS SHA-256 fallback.

### 2. Upload over USB — maintainer-only, not a user feature

Blank boards are flashed by the maintainer over serial (VSCode/PlatformIO).
The browser tool deliberately does not expose this path; end users get Wi-Fi
staging or the SD fallback. The hardware constraints below explain why serial
flashing is a bench task rather than a one-click browser action.

Three separate problems stack up:

**There is no USB data path.** The BOM has a USB-C receptacle for charging and
nothing else — no CH340, no CP210x, no native-USB ESP32. First flash goes
through an external USB-to-serial adapter on `PORT1`. A browser can talk to that
adapter through Web Serial, but it cannot create a port that is not there.

**The adapter cannot reset the chip.** `platformio.ini` records the measured
fact: on the bench FTDI, DTR/RTS are not wired to EN/GPIO0, so esptool can
never put the ESP32 into download mode. Flashing means holding BOOT and tapping
EN by hand. A Web Serial flasher inherits that ritual exactly; it does not
remove it.

**The release ships app images, not factory images.** `dist/.../firmware.bin`
is a raw application image (about 2.1 MB). A blank board also needs the
bootloader and partition table from a first `pio run -t upload`. Worse, the
partition table has two OTA slots and `otadata` remembers which one booted last:
writing an app at `0x10000` does not necessarily make it the slot the bootloader
chooses. A safe serial flasher needs either a merged factory image with a blank
`otadata`, or an explicit erase of the `otadata` region. Neither artifact is in
`dist/` today.

Given all that, **Web Serial + [esptool-js](https://github.com/espressif/esptool-js)
is technically possible** — it is the same ROM bootloader protocol as
`esptool.py` — but it is a tool for an already-provisioned board with a manual
boot gesture, not the "plug in and click Flash" story the question imagines.

If browser-first is the direction, the cheapest fix is a board change: a
CH340/CP2102 plus the two-transistor auto-reset circuit. That is roughly
$0.40 of parts and it turns one cable into both flashing and a serial data path.
The README currently rejects a USB bridge on cost; that decision was made for a
Python/OTA world and is worth reopening if the browser becomes the product.

The alternative is to skip USB entirely: add `POST /api/ota` to the firmware
(streaming `Update.h`, the same API ArduinoOTA already uses), and let the
browser update over Wi-Fi. That is less work than a flasher and fits the
existing portal.

### 3. Lightshow planning — yes, with two gaps

The core loop ports cleanly because the desktop editor's data model is already
plain text and its canvas assets are already files:

- the DXF reader is ~120 lines of JavaScript, and the 28 handles map exactly as
  `majoras_loader.py` maps them;
- the script parser/evaluator is a direct port, including the geometric fade
  and the truncation rules;
- the mask uses the same PNG with the same two eye anchors, so the artwork and
  zones line up without a new calibration;
- Web Audio gives the waveform, the transport clock and the preview for free.

The gaps are **encoding** (MP3, above) and **the desktop-only authoring tools**
(chart/MIDI import, note highway, FFT). Those are portable — the importers are
text parsers and the FFT is an `AnalyserNode` — but they are real work, not a
weekend.

---

## The part that bites: a hosted page cannot talk to `echoes.local`

This is the constraint that decides the product shape, and it is easy to miss
until the editor is finished.

The portal API is plain HTTP on the LAN, with no CORS headers. That is fine for
the page the firmware itself serves — same origin — and invisible to the Python
editor, which is a native process. A browser page hosted anywhere else hits:

1. **Mixed content.** An HTTPS page (GitHub Pages, Netlify, a PWA) cannot
   `fetch('http://echoes.local/api/status')`. Chrome blocks it as active mixed
   content. This is not a CORS problem you can header your way out of.
2. **CORS.** Even over HTTP, `http://localhost:8000` → `http://echoes.local` is
   cross-origin. The firmware would need `Access-Control-Allow-Origin` and an
   `OPTIONS` handler on every `/api/*` route.
3. **No mDNS discovery.** Browsers have no API to browse `_http._tcp`. Typing
   `echoes.local` may work if the OS resolver handles mDNS, and may not —
   especially on Windows without Bonjour.
4. **Private Network Access.** Chrome increasingly preflights public → private
   requests, so the device would need `Access-Control-Allow-Private-Network:
   true` as well.

The realistic architectures:

| Shape | How it talks to the device | Cost | Verdict |
|---|---|---|---|
| **A. Device-hosted UI** | Same origin: the firmware (or the SD card) serves the editor | App has to fit flash/SD; Web Serial unavailable on an `http://` origin; UI ships with firmware | Best zero-install fit for Wi-Fi control; worst release cadence |
| **B. Localhost bridge** | A tiny Go/Rust/Tauri binary serves the UI at `http://localhost` and proxies device HTTP | One native binary to install — but no Python, no PySide6, and the UI updates independently | Best UX if Wi-Fi upload must stay; still "an executable" |
| **C. USB-serial only PWA** | Web Serial for flashing plus a new serial file protocol in firmware | Tether required; ~90 KB/s at 921600; firmware work; Chromium only | Clean zero-install story, wrong ergonomics for a mask on a shelf |
| **D. Export and copy** | Write a folder to a mounted SD card with `showDirectoryPicker`, or download files for the portal's upload page | Manual step; no firmware change | What this prototype supports, and a perfectly good devkit workflow |

The prototype deliberately takes **D**. `Export folder…` writes
`project.echoes`, `mask.echoes` and the audio into a folder you choose; drop
that folder under `/Echoes/Lightshows/<name>/` on the card, or upload the same
files through the existing portal. No CORS, no mixed content, no new firmware.

**Recommendation.** Decide which constraint is non-negotiable before porting
more UI:

- If "open a URL, install nothing" is the product, go **A** (serve the editor
  from the device) or **D** (export to card). Do not build a hosted HTTPS editor
  that pretends it can POST to `echoes.local`.
- If the Wi-Fi portal must remain the upload path, go **B**. A ~5 MB static
  bridge is still a better install story than Python + PySide6, and it can also
  do mDNS discovery, which the browser cannot.
- If USB tethering is acceptable, **C** is coherent, but budget firmware work
  for the serial file protocol and accept Chromium-only.

---

## A phased path

1. **Now — editor + fetch/verify.** This prototype. Use it to judge the feel:
   waveform, mask, cue placement, export.
2. **Device handoff without firmware work.** Add a "Send to card" flow that
   writes the project folder, and a device panel that shows the exact portal
   upload steps. This is a day of work and removes the file-shuffling friction.
3. **Wi-Fi firmware update from the browser.** Add `POST /api/ota` to the
   firmware and CORS/`OPTIONS` to `/api/*`. Then a locally served editor (or a
   device-hosted page) can update over the network instead of USB.
4. **Only if needed — Web Serial flasher.** Add a merged factory image to the
   release, erase `otadata`, and test the manual boot gesture on the bench.
   Without a board revision, keep it a recovery tool, not the default.
5. **Port the authoring tools.** Chart/MIDI importers first (they are parsers),
   then the note highway, then the FFT.

---

## Feature parity

| Desktop (`Executable/echoes/`) | Browser prototype |
|---|---|
| PySide6 editor | static page, no install |
| MP3 via ffmpeg | MP3 source copied; other sources → WAV |
| DXF + PNG mask | same files, same anchors |
| SET / FADE / RAMP | same grammar, same evaluator |
| Multi-track project + merged export | yes |
| Clone Hero `.chart` / MIDI import | no |
| Note highway / envelope view | no (waveform only) |
| FFT spectrum analyser | no |
| Macros, `song.ini`, hardware converter | no |
| Device panel, mDNS, Wi-Fi upload | no (export-to-folder instead) |
| Undo / redo, keyboard transport | yes |
| Firmware fetch + checksum | yes (desktop has no equivalent) |

---

## Files

```
browser/
  index.html          shell, dialogs, controls
  styles.css          dark theme
  js/model.js         .echoes parse/serialise/evaluate (port of script_engine.py)
  js/dxf.js           CIRCLE/LWPOLYLINE reader + handle→zone maps
  js/mask.js          canvas mask, image alignment, selection
  js/timeline.js      waveform, cue markers, playhead, zoom/pan
  js/audio.js         Web Audio transport, envelope, demo synth, WAV encoder
  js/app.js           wiring, project state, export, firmware panel
  assets/             echoes_outline.dxf + majoras.png (copied from the desktop editor)
```

The only copied assets are the two the desktop canvas already owns. If the
artwork moves, copy it again — there is no build step that would notice.

---

## Testing

Exercised in Chrome 156 (headless, 1600×1000) over CDP:

- demo load (79 cues), waveform, mask render
- zone click, shift-click, selection spec (`27`, `27-28`, `28`)
- add `SET`, change colour, apply; add `RAMP` with duration/target colour
- undo, timeline seek, play/pause (playhead advances, audio context runs)
- firmware manifest: 3 rows, 2.08 MB / 2.06 MB, SHA-256 matches
  `0576fcc0…` for `echoes-v1`
- no console exceptions

Not tested: real hardware, Web Serial, Safari/Firefox (no Web Serial; File
System Access differs), `showDirectoryPicker` in a real user gesture, and long
sessions with very large shows.

---

## Why not just run the Python editor in the browser?

Pyodide can run Python, but it cannot run PySide6's native Qt widgets, and the
editor leans on Qt for the canvas, dialogs and event loop. Emulating that in a
browser is a bigger project than porting the ~1,500 lines of logic that matter.
The browser wins by using browser-native primitives (Web Audio, Canvas, File
System Access), not by dragging the desktop stack along.
