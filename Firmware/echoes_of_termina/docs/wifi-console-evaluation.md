# Echoes Wi-Fi console — evaluation

> **Status:** historical · verified 2026-11-25 · owner firmware

**Status:** evaluation / proposal · 2026-11-25 · partially implemented through build 21

**Firmware update scaffold:** the firmware card, `/api/info`, `/api/firmware`,
`/api/stage-firmware` metadata and `/api/firmware/apply` are implemented; see
[`firmware-update.md`](firmware-update.md) for the current flow and test status.

**Snapshot:** the builds, screens and memory tables below are the proposal as
written. Current measurements live in
[`webradio-memory-review.md`](webradio-memory-review.md),
[`web-radio.md`](web-radio.md) and [`four-mb-n4.md`](four-mb-n4.md).  
**Question:** can Echoes get a browser console like the
[Lightpack C3 USB console](https://machadoleonardo94.github.io/lux-et-tenebris/Firmware/lightpack-C3/console/),
but over Wi-Fi, with pairing, control and firmware installation?  
**Short answer:** yes, but not as a GitHub-Pages-hosted page, and not as a
single console for every board. The console belongs on the device; the 4 MB
(N4) update path belongs on a localhost bench companion or the UART.

This note evaluates the Lightpack console as a reference, audits what Echoes
already has, and proposes a console shape, API additions, a four-image release
manifest, and a realistic 4 MB update plan. It builds on the earlier analysis in
[`Executable/browser/README.md`](../../../Executable/browser/README.md), which reached the
same conclusion for the editor: a hosted HTTPS page cannot talk to
`http://echoes.local`.

---

## 0. Decision summary

| Decision | Recommendation | Why |
|---|---|---|
| Where the console runs | **On the device**, served same-origin from firmware (or SD) | Avoids mixed content, CORS and Private Network Access; works on phones |
| Where serial flashing runs | **A small localhost companion** (Web Serial) | Web Serial needs a secure context; `http://echoes.local` is not one |
| Hosted GitHub Pages role | Demo, docs, release downloads only | An HTTPS page cannot `fetch('http://echoes.local')` |
| Pairing model | Device AP + captive portal, then `echoes.local`; optional PIN/token for the console | The browser cannot join a Wi-Fi network for the user |
| Firmware identity | Add `GET /api/info` with board, build, flash, OTA capability, partition | A multi-image console cannot safely guess |
| Firmware catalog | Versioned folders + `latest.json`, filtered by board | Three production images, one development image |
| 8/16 MB update | Keep stage → arm → reboot → `updatefromSD()` | Already implemented; runs before Wi-Fi/I2S claim RAM |
| 4 MB update | **UART only** | N4 is a development/debug board, not a production SKU |
| Live control during playback | Not on PSRAM-less boards; design for hand-off and return | Playing drops Wi-Fi to free ~40 KB |
| Trust boundary | Add a device token/PIN before shipping Wi-Fi firmware upload | The portal currently has no auth |

The product in one paragraph:

> **Echoes Console** is the device-hosted page you open after the mask joins
> your network: it pairs, shows what the board is, plays and manages the card,
> and installs the right firmware for that board — or tells you exactly which
> cable to use when it cannot.

---

## 1. The Lightpack console as a reference

### 1.1 What it is

A static page (HTML/CSS/ES modules, no bundler) that opens the C3 over **Web
Serial**. It is not a Wi-Fi console at all: the page deliberately works with
the radio off, because the ceramic antenna cannot always carry a configuration
session.

Its scope is broader than a remote control:

- live mode switching and a 28-field tunable registry, grouped by the mode that
  consumes each field; the pages are Shared, Step flame, Impact detector, Pulse
  whip, Rainbow flow, Gyro fade, Presets and Diagnostics;
- telemetry (accel/gyro, impact, loop rate, rail, heap, network, buttons);
- five preset slots, import/export, diagnostics;
- saved Wi-Fi networks and a radio on/off switch;
- a USB updater that streams an app image over the existing `@` link;
- a recovery path through esptool-js and the C3 ROM bootloader;
- a `?demo` mode for evaluating the UI without hardware.

The console README is explicit that the page is a **bench instrument**, not a
product remote: Chrome/Edge desktop only, a data cable, and physical USB access
as the trust boundary.

### 1.2 What is worth copying

| Pattern | Why it works |
|---|---|
| **One line = one message**, device frames prefixed `@` and JSON | Human console output and protocol frames share one port without a second channel |
| **Request/ack with an explicit offset** for firmware chunks | A dropped CDC byte is retried at the same offset; the transfer is idempotent |
| **The device owns the dirty flag** | `unsaved` is the firmware's state, not a browser guess |
| **Manifest + SHA-256 + explicit slot** | The browser verifies before writing; the board only marks a complete slot bootable |
| **Recovery is a separate ROM path** | Works when the installed firmware cannot answer at all |
| **Static, no build step** | A URL is the install; there is no toolchain to rot |
| **Demo mode** | The UI can be reviewed and screenshotted without a board |
| **DOM-free protocol module + Node tests** | Framing and command builders are testable without a browser |
| **A gate page that explains the browser requirement** | Web Serial failures are otherwise silent and confusing |

### 1.3 What does not transfer

| Lightpack assumption | Echoes reality |
|---|---|
| USB CDC is the transport | Echoes USB-C is **charging only**; there is no data path. The UART is on `PORT1` |
| The page is hosted on HTTPS and talks to a local port | Echoes control is an HTTP API on the LAN; an HTTPS page cannot reach it |
| One board, one processor, one image | Three production images plus one development image, two partition layouts; at least five build environments |
| The board can always answer | During playback the radio is **off**; the console is unreachable |
| Physical cable is the trust boundary | Wi-Fi reaches the device from the whole LAN; no auth today |
| Update writes an inactive OTA slot | The 4 MB build has **one** app slot; there is nowhere to write |
| 2 KB base64 chunks are acceptable | A 2 MB image over Wi-Fi has different failure modes (HTTP upload, SD write, reboot) |

### 1.4 Where the Lightpack console is weak

These are not reasons to reject it; they are the parts not to inherit.

- **Chromium desktop only.** Web Serial excludes Firefox, Safari and every
  phone. A mask on a shelf is usually configured from a phone.
- **Cable-bound.** It solves the opposite problem from Echoes: a local,
  physical, trusted link.
- **Single-target assumptions.** The manifest validates `name` and
  `chipFamily`, but not a board revision; the UI has no image picker.
- **Slow updates.** 2 KB base64 chunks with an ack each, roughly 2–4 minutes
  for a 1.3 MB image.
- **First-install cliff.** The `@UPDATE` command exists only from a specific
  build; older boards need one cable flash before the console can update them.
- **Mutable `latest/` channel.** Convenient, but the bytes behind a URL change
  in place; there is no immutable versioned folder for the console path.
- **Monolithic UI.** A single ~85 KB `app.js` is fine at this size but will not
  absorb file management, firmware selection and diagnostics without becoming
  the bottleneck.
- **No authentication.** Correct for USB; wrong for Wi-Fi.

---

## 2. What Echoes already has

Echoes is further along than "no console": it has a **device-hosted portal**,
an HTTP API, a desktop client that discovers and pairs, and two working update
paths on 8/16 MB boards.

### 2.1 The portal

`src/services/wifi_portal.h` serves an embedded page at `/` with:

- device status (IP, SD, playing, track, volume, LED count/cap/current, rail
  voltage in mV, Wi-Fi RSSI and uptime);
- volume, LED count and generated-animation selection;
- transport (play/pause/stop/next/prev);
- an SD browser with upload, download, rename, delete and mkdir;
- firmware staging (`POST /api/stage-firmware`) and reboot, but **no firmware
  UI** in the page;
- mDNS as `echoes.local`, port 80.

The API is small and form-encoded:

| Route | Purpose |
|---|---|
| `GET /api/status`, `GET /api/files`, `/api/info`, `/api/firmware` | state, directory listing, identity, staged image |
| `POST /api/play`, `/api/play-last`, `/api/stop`, `/api/pause`, `/api/next`, `/api/prev` | transport (the deck's idle Play replays the remembered source) |
| `POST /api/volume`, `/api/leds`, `/api/leds/test`, `/api/leds/layout-test` | volume; strip count, brightness, animation and mask layout; the two test overlays |
| `GET /api/net`, `POST /api/net/slot`, `/forget`, `/connect`, `/ap`, `/scan` | network card: saved networks, scan, hotspot |
| `POST /api/mode`, `/api/power/sleep`, `/api/power/off`, `/api/reboot` | mode switch (restarts), quiet sleep, true latch off (409 if an alarm is armed; `force=1` overrides), reboot |
| `POST /api/upload`, `/api/download`, `/api/delete`, `/api/rmdir`, `/api/mkdir`, `/api/rename` | file management |
| `POST /api/stage-firmware`, `/api/firmware/apply` | SD firmware update |
| `GET /api/radio` | stream state and three favorite URLs |
| `POST /api/radio/play`, `/pause`, `/stop`, `/favorite` | web radio (experimental; keeps Wi-Fi up — see [`web-radio.md`](web-radio.md)) |
| `POST /api/cue`, `GET/POST /api/sounds`, `POST /api/sdbench`, `GET/POST /api/stress` | bench tools: one cue, voice packs, SD throughput, power ramps |

This predates the implemented console: `/api/info`, `/api/firmware` and the board and
firmware fields in `/api/status` now exist (§0), so a hosted console can identify the
device and choose an image. Still true: no auth, no CORS and no request log — which is
why the console must not be exposed and why staging is the only path a browser drives.

### 2.2 The desktop client already pairs

`Executable/echoes/core/device_discovery.py` implements the pairing sequence a
console needs, just natively:

1. probe `echoes.local`;
2. probe the last known IP;
3. scan the local `/24` for HTTP servers that answer `/api/status` with an
   `ip` field;
4. keep polling in a `DeviceMonitor`, cache the IP, and emit state changes.

`main_window.py` calls this "pairing": it is a session pairing (find + verify),
not a security pairing. The editor then polls `/api/status` every second,
browses media, uploads projects and controls transport.

This is the strongest argument for a **localhost companion**: it can do
everything the browser cannot (mDNS browse, subnet scan, serial port, raw
sockets), and it already exists in Python.

### 2.3 Firmware update paths today

| Path | 8 MB / 16 MB | 4 MB / N4 |
|---|---|---|
| ArduinoOTA (`espota`, UDP 3232) | yes, Wi-Fi mode | compiled out |
| `POST /api/stage-firmware` → `/firmware.bin` → reboot → `updatefromSD()` | yes | endpoint answers **501**, writes nothing |
| `/firmware.bin` on the card at boot | applied, reboots | renamed `/firmware.bad`, ignored |
| UART / esptool | yes | **the only path** |

`updatefromSD()` runs from `setup()`, before Wi-Fi, I2S and the decoder claim
RAM. It writes the inactive OTA slot through `Update.h`, renames the staged
file to `/firmware.bak` on success or `/firmware.bad` on failure, and reboots.
That is a good design; the console should keep it rather than stream OTA from a
request handler.

The 4 MB table is `nvs / factory / coredump`: no `otadata`, no `ota_0`/`ota_1`.
The image is 2,185,584 bytes against a 4,063,232-byte factory slot. A dual-slot
table would give at most 1.94–1.97 MiB per slot — short by 121–154 KB — which is
why the N4 target compiles the update paths out rather than leaving them to fail
at runtime. See [`four-mb-n4.md`](four-mb-n4.md).

### 2.4 The Wi-Fi / playback wall

This is the single most important constraint for the console design, and it is
not a UI problem.

Measured on Echoes V1 (no PSRAM), portal up:

| State | Free heap |
|---|---|
| Idle: Wi-Fi + portal | ~45 KB |
| After `wifi_disable_for_show()` | ~86 KB |
| Playing | ~51 KB |

`POST /api/play` therefore does not play inside the handler. It queues the
request, lets the HTTP reply drain, then tears Wi-Fi down and rebuilds the
player against the larger heap. While a track plays the portal is gone. Resume
is explicitly refused while Wi-Fi is connected, because playing with the radio
up is choppy and can abort inside lwIP.

Consequences:

- The console can be live during a **web stream** on PSRAM-less boards since the
  8×512 DMA patch (see [`web-radio.md`](web-radio.md)), though the 4.8 KB input
  ring leaves little jitter margin.
- SD playback keeps Wi-Fi up on small strips when free heap is high (build 18:
  ≥85 KB with a show, ≥70 KB audio-only, ≤56 LEDs). Otherwise it drops Wi-Fi and
  the console shows "offline; playback continues", exactly as the current page does.
- To regain control after a teardown the user must stop playback (button) or the
  firmware must bring Wi-Fi back when the queue ends. **Auto-return** is a small,
  high-value firmware feature.
- Echoes V2 has PSRAM, but moving lwIP/net80211 BSS to PSRAM and tuning
  `CONFIG_SPIRAM_*` is still an **untested** experiment, not a promise the console
  can make.

### 2.5 The image matrix: two production, one development

The release matrix contains two production app images (V2 once its PCB is respun):

| Environment | Board | Flash | PSRAM | OTA | Image |
|---|---|---|---|---|---|
| `echoes-v1` | Echoes V1 N8 | 8 MB | off | yes | 2,178,752 B |
| `echoes-v2` | Echoes V2 (N8R2) | 8 MB | on | yes | 2,178,896 B |

The N4 target is a **development-only** board used to debug the single N4 unit
and test functions. It is not a production SKU and is updated over UART only:

| Environment | Board | Flash | PSRAM | OTA | Image |
|---|---|---|---|---|---|
| `echoes-v1-n4` | Echoes V1 N4 | 4 MB | off | **no** | 2,185,584 B |

`echoes-v2` is the N8R2 target and the only PSRAM board.

The prior Browser-tool README still describes "three app images" and hard-codes
three labels. That is already stale. The console must be **data-driven from a
manifest**, not from a list of environments in JavaScript.

### 2.6 The prior documentation

The Browser-tool README's section
[“The part that bites: a hosted page cannot talk to `echoes.local`”](../../../Executable/browser/README.md)
already laid out the architecture:

- hosted HTTPS → mixed content;
- `localhost` → cross-origin, needs CORS;
- browsers cannot browse mDNS;
- Chrome preflights public → private requests (Private Network Access);
- realistic shapes: device-hosted UI, localhost bridge, USB-only PWA, export
  and copy.

It recommends device-hosted or export/copy for a zero-install product, a
localhost bridge if Wi-Fi upload must stay, and `/api/ota` for the browser
update path. This evaluation agrees, with one correction: **`/api/ota` is not
the right first move for Echoes.** The existing stage-to-SD + reboot path is
safer and already runs before the radio and decoder claim RAM. Streaming OTA
from a request handler buys convenience at the cost of memory and failure
modes. Add it only for an SD-less board, which does not exist today.

---

## 3. Requirements

### 3.1 Functional

| Area | Must have | Nice to have |
|---|---|---|
| Pair | Open `echoes.local` (or last IP), show board identity, survive DHCP changes | Subnet scan, multiple devices, QR code |
| Control | Play/pause/stop/next/prev, volume, LED count, animation | Seek, queue view, mode switch, brightness |
| Library | Browse `/Echoes`, upload a project, download, rename, delete, mkdir | Drag-and-drop folders, free-space meter, resume |
| Firmware | Show current board/build; choose a matching image; verify; install; verify after reboot | Local file, catalog, rollback, release notes |
| Diagnostics | IP, RSSI, heap, SD, uptime, reset reason, log tail | Serial monitor, command console |
| Safety | Refuse wrong-board/truncated images; explain 4 MB; no dead ends | Signed manifests, audit log |

### 3.2 Non-functional

- **Zero install for control.** A phone browser is the primary client.
- **No build step.** Static HTML/CSS/JS, same as the Lightpack console.
- **Works on Safari iOS and Chrome Android.** No Web Serial requirement for the
  control surface.
- **Small memory footprint.** The portal runs on a board with ~45 KB free; the
  console must not add large buffers.
- **Resilient to the Wi-Fi drop.** No infinite spinners, no commands queued
  into a dead socket.
- **Board-aware.** It must never present an image for the wrong pinout,
  partition table or flash size.
- **Honest.** If the console cannot do something (4 MB OTA, live control during
  playback), it says so and gives the next step.

### 3.3 Explicit non-goals

- Replacing the desktop editor's authoring canvas.
- Streaming audio over Wi-Fi.
- Controlling playback while the radio is off.
- A cloud service, account system, or remote access outside the LAN.
- OTA on the 4 MB build without a partition-table change.

---

## 4. Architecture

### 4.1 Options

| Shape | Transport | Pros | Cons | Verdict |
|---|---|---|---|---|
| **A. Device-hosted console** | Same-origin HTTP from the board | Zero install; phones; no CORS/mixed content; pairing is the captive portal; can serve from SD | No Web Serial; UI ships with firmware/SD; LAN-exposed | **Primary** |
| **B. Localhost companion** | `http://localhost` + proxy to device; Web Serial | Secure context; mDNS/subnet scan; serial flash/monitor; independent UI | Install step; extra process; packaging | **Secondary, for firmware/serial** |
| **C. Hosted HTTPS page** | `fetch('http://echoes.local')` | Zero install; easy updates | Mixed content is fatal; CORS; PNA; no mDNS | **Not viable for control** |
| **D. Native desktop editor** | Python HTTP + pyserial | Already pairs; can scan; can flash | Python/PySide6; not phone; heavy | Keep for authoring; share API |
| **E. USB-only PWA** | Web Serial to UART adapter | Works from HTTPS; can flash 4 MB | Cable, adapter, BOOT/EN ritual; no Wi-Fi control | Recovery tool only |

### 4.2 Recommendation

**Build A as the product and B as the bench tool.** They share one API client,
one manifest parser and one design language; they are two shells around the
same console logic. Much of A already exists: the current portal is the v0
console, with the routes and the playback hand-off in place. The work is the
UI, identity, firmware tab and safety, not a new server.

- **A — Echoes Console (device-hosted).** Served by the firmware at `/`, or
  from `/console/` on the SD card with an embedded fallback. Relative `/api/*`
  calls. This is the page a user opens at `http://echoes.local`.
- **B — Echoes Bench (localhost).** A tiny local static server, plus either
  browser Web Serial (Chromium) or a native serial bridge (pyserial over a
  WebSocket) for other browsers. It can:
  - scan the subnet and resolve `echoes.local`;
  - proxy device HTTP (no CORS on the device required, though adding CORS is
    still useful);
  - open the UART, flash merged images with esptool-js (or esptool.py through
    the bridge), and show the boot log;
  - host the same console UI during development, with a mock device.
- **C — GitHub Pages** is the demo/download page: `?demo` console, release
  notes, firmware catalog, and the “open your device” link. It must not pretend
  to control a device.

### 4.3 Why device-hosted wins

1. **Same origin.** No mixed content, no CORS preflight, no Private Network
   Access. The page is served by the thing it controls.
2. **Phone-first.** The captive portal is already a browser page; the console
   is the natural next screen.
3. **Pairing is the portal.** The user joins `Echoes of Termina`, the captive
   portal opens, they enter Wi-Fi credentials; after reboot the console is at
   `echoes.local`.
4. **No install.** This is the same advantage the Lightpack console has, without
   the cable.
5. **It can use the device's own knowledge.** The page can be rendered with the
   board name, build and capabilities already known, instead of discovering
   them over a cross-origin request.

The cost is that the UI ships with the firmware. That is acceptable if the
console and the API are versioned together. If UI iteration becomes the
bottleneck, serve the assets from SD; see §6.6.

### 4.4 Why not a hosted control page

An HTTPS page cannot make an active `http://` request. This is not a header
you can add. `http://localhost` is a secure context, so a locally served page
works; that is option B. A public HTTPS page cannot become localhost.

Private Network Access and CORS are additional blockers, but they are
downstream of mixed content: even with permissive headers, the request is
blocked before it is sent.

---

## 5. The console

### 5.1 Shape

**Implemented split (build 21):** the console is two device-hosted pages.

- `/` — the main window, for everyday use: Now Playing (with the experimental
  internet radio inside it), Volume, LED Strip, Alarm, SD Card.
- `/control` — the control panel: Device Status, Diagnostics, Download logs,
  Updates, Technical data (plus the bench-only Power bench card).

The single-page tab sketch below is the original rationale, kept as design
history. The split keeps maintenance controls off the page a user opens during a
show, and each page only loads the handlers for the cards it shows.

```
┌──────────────────────────────────────────────────────────────┐
│  ◆ ECHOES   Echoes V2   · 0.9.0-pre · build 10   ● online  │
│  Wi-Fi 192.168.2.140 · -58 dBm · SD 28.4 GB free   [Pair]   │
├──────────────────────────────────────────────────────────────┤
│  Now      Library      Files      Firmware      Diagnostics  │
├──────────────────────────────────────────────────────────────┤
│                                                              │
│   Now Playing                                                │
│   ┌────────────────────────────────────────────────────┐     │
│   │  Lost Woods                                        │     │
│   │  /Echoes/Lightshows/lost_woods/lost_woods.mp3      │     │
│   │  ─────────────●────────────────────  1:42 / 3:18   │     │
│   │  [◀◀]  [▶/❚❚]  [■]  [▶▶]        Volume █████░ 80% │     │
│   └────────────────────────────────────────────────────┘     │
│                                                              │
│   Strip                                                      │
│   LEDs 28   Brightness cap 180/255   ~1.2 A worst case       │
│   Animation: [None] [Envelope] [FFT]                         │
│                                                              │
│   Note: starting playback turns Wi-Fi off on this board.     │
│   The console will reconnect when the show ends.  [Play]     │
└──────────────────────────────────────────────────────────────┘
```

On a phone the tabs become a bottom bar; the header collapses to name, state
and battery/rail. The page is usable at 360 px.

### 5.2 Pairing

There are three different things called “pairing”; name them in the UI.

| Kind | What happens | Who does it |
|---|---|---|
| **Network provisioning** | Board opens `Echoes of Termina` AP; user enters SSID/password in the captive portal; board joins and reboots | User, via the device AP |
| **Console pairing** | Console opens `echoes.local` or an IP; verifies `/api/info`; optionally asks for a device PIN | Browser, same origin |
| **Bluetooth audio pairing** | Phone pairs to `Echoes_of_Termina` A2DP sink | OS settings; not the console |

The console can only do the second. The first must be guided, not automated:

1. Power the board with no saved network. It opens the AP for **60 seconds**
   (today) and plays a cue.
2. Join `Echoes of Termina` on the phone. The captive portal opens (or browse
   to `http://192.168.4.1` if the OS does not auto-open it).
3. Enter the network credentials. The board joins, saves them and reboots into
   Wi-Fi mode.
4. Open `http://echoes.local` (or the IP shown on the portal).
5. If it fails, the board falls back to Bluetooth. Triple-click `EXT` switches
   back to Wi-Fi mode and reboots; the long `EXT` press only restores Wi-Fi
   after a standalone show, while still in Wi-Fi mode.

Captive-portal auto-open is OS-dependent (iOS and Android both have their own
rules), so the AP page and the manual should show the URL and, ideally, a QR
code. Do not assume the portal will appear by itself.

Two concrete fixes:

- **60 seconds is too short** to find the network, type a password and wait for
  DHCP on a phone. Use 3–5 minutes for first provisioning, or no timeout when
  the portal was opened by an explicit button gesture.
- **The AP is open.** Add a WPA2 password (printed on the case or shown on the
  serial boot log) before shipping. An open AP that accepts firmware uploads is
  a liability.

For returning users, the console should:

- try the current origin first (it is already the device);
- remember the last host/IP in `localStorage` for the companion/desktop case;
- show a clear “device unreachable” state with the last known IP, not a spinner;
- handle multiple devices by letting the user name them (`Echoes · mask`,
  `Echoes · bench`) and store the mapping.

The browser cannot browse mDNS or scan the subnet. A device-hosted page does
not need to: it is already at the device. The companion can scan. Do not build a
fake discovery UI in the hosted page.

### 5.3 Now / control

Controls:

- play, pause, stop, next, prev;
- seek (needs a new endpoint);
- volume (persisted);
- LED count, brightness (percent of the derived safety ceiling), animation mode,
  and the 28-LED mask layout (Strip / Mask A / Mask B — see
  [`led-mask-layout.md`](led-mask-layout.md));
- mode switch (Wi-Fi ↔ Bluetooth) — this reboots the board, so it is a
  deliberate action with a confirmation;
- “return to console after playback” toggle (needs firmware support).

Playback hand-off:

1. User presses Play.
2. If this board cannot keep Wi-Fi and playback alive (today, every board),
   show a short confirm: *“Playback turns Wi-Fi off. The show continues; this
   page will reconnect when it ends.”*
3. `POST /api/play`; the device replies before tearing the radio down.
4. The console stops polling, switches to an “offline / playing” state with the
   track name, and polls every 5 s for the device to return.
5. If it does not return, show: *“Still playing. Hold EXT for 4 s to bring
   Wi-Fi back, or press PROG to pause.”*
6. On return, re-fetch `/api/info` and `/api/status`, and reconcile.

Do not queue commands while offline. A queued “pause” that fires ten minutes
later is worse than a disabled button.

If the V2 PSRAM experiment succeeds, the console can enable a “live” mode for
that board only. Until it is measured, do not expose a toggle that promises it.

### 5.4 Library / files

- Root: `/Echoes`; shortcuts to `Music` and `Lightshows`.
- List folders first, then files; show size, type, and whether playable.
- Project bundle upload: select multiple files + optional folder name; create
  the folder, upload sequentially, verify each file size, then refresh.
- Drag-and-drop on desktop; file picker on mobile.
- Show SD free/total in the header (needs `/api/status` fields).
- Rename/delete/mkdir with confirmations; no recursive delete UI unless the
  firmware supports it.
- Upload progress via `XMLHttpRequest.upload.onprogress` (fetch does not expose
  upload progress). One upload at a time; the WebServer is single-threaded.
- After upload, re-list and compare size. The desktop client already does this;
  the console should too.

### 5.5 Firmware

**Implemented scaffold (build 20; moved to the control panel in build 21):** the
device-hosted control panel (`/control`) carries a **Firmware** card with the
three actions this section proposed — **Check for updates** (browser fetches a
manifest over HTTPS), **Provide .bin** (local file
over the LAN), and **Install update** (stage → arm → reboot). `/api/info`,
`/api/firmware`, `/api/stage-firmware` metadata and `/api/firmware/apply` exist;
`updatefromSD()` verifies board, size and SHA-256 before writing the inactive
slot. The detailed flow, manifest and release tooling are in
[`firmware-update.md`](firmware-update.md). The paragraphs below remain the
design rationale; the “Catalog” and “Install” bullets are now implemented in the
shape described there.

The firmware card is the reason the console needs identity.

**Identity card**

```
Board      Echoes V2 (ESP32, 8 MB, PSRAM)
Firmware   0.9.0-pre · build 10 · 2026-11-25
Layout     8 MB dual-slot (OTA)
Running    ota_1 · staged: none
```

**Catalog**

- Fetch `firmware/latest.json` from the SD card under `/firmware/` (or from
  the companion while it is serving the console).
- Filter `images[]` by `board` (or `flash_mb` + `psram` for older firmware).
- Show version, build date, size, SHA-256, notes.
- “Choose local .bin” fallback for builds with no catalog.
- Verify SHA-256 in the browser before upload; show a mismatch prominently.

**Install (8/16 MB, OTA-capable)**

1. Preconditions: board identity matches, `ota: true`, SD mounted, enough free
   space (~3 MB), no playback.
2. Upload the app image to `POST /api/stage-firmware` with progress, board,
   build, size and SHA-256.
3. Device writes `/firmware.bin` and `/firmware.meta` (with the SHA-256 it
   computed), validates, replies with bytes written and SHA-256.
4. `POST /api/firmware/apply` re-verifies and writes `/firmware.apply`.
5. The board reboots and applies the image **before Wi-Fi starts**, so the
   browser sees a gap rather than flash progress. If a serial monitor is open,
   it shows `[SD-UPDATE]` percentages; otherwise wait and poll.
6. Poll `/api/info` until it answers; compare `build` (and the image hash if
   `/api/info` exposes one).
7. Success: “Updated to build 10.” Failure: show the device log tail / serial
   steps and the `.bad` file path.

**Install (4 MB, no OTA)**

Do not show a disabled “Install” button with no explanation. Show:

> This board has one app slot. Firmware is installed over UART, not Wi-Fi.
> [Download merged image] [Open serial flasher] [Step-by-step guide]

The serial flasher lives in the localhost companion. If the console is opened
on a phone, the buttons download the image and show the instructions; flashing
is a bench action.

**Failure states**

| Failure | Console behaviour |
|---|---|
| Wrong board | Refuse before upload; explain which image matches |
| Truncated upload | Device rejects and removes; console shows bytes received vs expected |
| SHA mismatch | Refuse; offer re-download |
| Reboot never returns | Show recovery steps; do not claim success |
| Device returns old build | Show both builds; suggest power-cycle, then recovery |
| `.bad` present | Offer download/inspect; link to serial recovery |

### 5.6 Diagnostics

Read-only, cheap:

- board, firmware, build, partition, reset reason, boot count;
- IP, RSSI, MAC, hostname, mDNS state;
- heap (total/free/largest), PSRAM (if any), SD total/used;
- uptime, loop rate if available, rail/battery ADC;
- last N log lines (optional ring buffer).

Deep logs belong to the companion's serial monitor. The device page should not
try to be a serial terminal: it is on the wrong side of the radio, and the log
is most useful when the radio is off.

### 5.7 Demo mode

`?demo` with a representative board state, as the Lightpack console does. It
lets the UI be reviewed, screenshotted and tested without hardware, and it is
the only version that can live on GitHub Pages.

### 5.8 Clock and alarm (implemented)

The device-hosted page carries a **Clock & Alarm** card:

- current local time, source (`NTP`, `NTP stale`, `manual`, or unset) and the
  last sync;
- **Sync now** (`POST /api/clock/sync`) and **Set time** (manual date/time);
- an **Alarm on** toggle, an `HH:MM` time box, a **Music** picker built from
  playable files under `/Echoes` (`GET /api/alarm/sources`), and an
  **Alarm volume** slider (`POST /api/alarm/volume`) independent of the music
  volume, so a silent queue can still have a loud wake-up;
- **Save alarm** (`POST /api/alarm`), one daily alarm;
- **Test** (`POST /api/alarm/test`), which plays the selected file immediately
  through the same path, for checking the source and output without waiting for
  the clock.

Time rules:

- `configTzTime()` starts SNTP on every Wi-Fi association and the daily check
  re-arms it after 24 h; the sync interval is set to 24 h as well.
- Manual time is stored in NVS and restored at boot; it is labelled as manual
  and is overridden by the next association or **Sync now**.
- The console's clock is rendered with the compile-time IANA zone
  (`ECHOES_TZ_NAME`, default `America/Sao_Paulo`) and ticks locally between
  `/api/clock` polls.

Alarm rules:

- At `HH:MM` the board picks the selected file, falls back to the first
  playable file in `/Music` or `/Lightshows` if it was deleted, and plays it
  through the same standalone + lightshow path as Play.
- It is exactly **one song**: the track is not repeated and the parent-folder
  playlist is not advanced. At EOF the alarm returns to the music level and
  re-enables Wi-Fi. If nobody stopped it, it rings again **10 minutes** later,
  and repeats that until a button dismisses it.
- Pressing a button before EOF stops it, cancels any pending repeat and
  suppresses all button events for **2 seconds**. The guard is in the action
  layer, so the same press cannot also pause, change volume or skip.
- The alarm has its **own persisted volume** (Alarm card slider, default 100 %);
  the music level in the Volume card is never changed, so music at 0 % still
  wakes the room. The level applies live when it is changed during a ring.
- Under **3700 mV** the alarm is **audio-only**: the speakers play, the LED strip
  and the radio stay off. The wake-up is never cut by the awake-floor guard; a
  brownout is accepted, and the BROWNOUT boot keeps the radio off when an alarm
  is armed so the alarm can ring again.
- The strip is explicitly blanked when the alarm ends. The generated-animation
  pump clears the pixel buffer before each frame and drops the envelope peak on
  silence, so stale pixels cannot leave the strip lit after the song.
- Exiting — by EOF or by button — re-enables Wi-Fi (`wifi_enable()`), so the
  console comes back.
- The alarm is a Wi-Fi-mode feature: the SD player cannot share I2S with the
  A2DP sink. In Bluetooth mode the alarm logs a warning and does not ring.
- N4 is a development board; it uses the same clock/alarm code but is flashed
  over UART.

### 5.9 Standby (implemented for N4)

The N4 now has an idle monitor in [`power_saving.h`](../src/services/power_saving.h):

- **5 min idle** → radios off, CPU 80 MHz, strip cleared. The console is no
  longer reachable; either button restores Wi-Fi and the portal.
- **30 min idle** → light sleep, wake on either button or a 10 s timer.
- A paused track keeps the radio; a stopped player is released at stage 1.
- A **playing local track** no longer keeps the radio: after the same five idle
  minutes the console goes while playback continues. A web stream keeps the
  radio because the stream arrives over it.
- HTTP activity is recorded in every portal handler, so an open console page
  keeps the board awake.
- The power latch is held across light sleep; the wake press is swallowed by a
  1.2 s guard so it cannot also play/pause.
- Alarm lateness is bounded by the 10 s sleep timer. Wi-Fi/NTP is off while
  asleep, so long standby can drift; the design note covers the options.

Full rationale, limits and bring-up tests: [`power-saving.md`](power-saving.md).

### 5.10 Web radio (implemented, experimental)

The console carries a **Web Radio** card: a stream-URL field, Play / Pause /
Stop, and three favorite slots persisted in NVS (`radio/fav0..2`). This is the
one playback path that **keeps Wi-Fi up** — the audio arrives over the radio —
so the page stays reachable while a stream plays. It is a separate queue from
`POST /api/play`, which still takes the radio down for SD playback.

Feasibility hinges on the stream buffer, not the UI: ESP32-audioI2S allocates
300 KB in PSRAM (Echoes V2) but only 8 KB in internal RAM by default; the
firmware raises that to 24 KB on V1/N4, where the radio, portal and decoder
must share the remaining heap. The firmware therefore gates on free heap and on
`https://` (mbedTLS needs ~40 KB) and reports the headroom in `/api/radio`. On
the PSRAM-less boards this is expected to stutter or fail; the console says so
instead of pretending.

The two URLs supplied for the bench — `https://lofi.radio/` and
`https://studio.lofigirl.com/projects/medieval-lofi` — are **web pages, not
streams** and cannot play; the page explains that when they are tried. Working
direct streams were found (`http://stream.laut.fm/lofi`,
`http://streams.ilovemusic.de/iloveradio17.mp3`) and one seeds slot 1.

Full findings, API and bench plan: [`web-radio.md`](web-radio.md).

---

## 6. Firmware and API changes

### 6.1 `GET /api/info` (new, required)

```json
{
  "schema": 1,
  "device": "echoes-of-termina",
  "protocol": 1,
  "board": "echoes-v2",
  "board_name": "Echoes V2",
  "chip": "ESP32",
  "flash_mb": 8,
  "psram": true,
  "ota": true,
  "partition": "8mb-dual",
  "fw": "0.9.0-pre",
  "build": 10,
  "built": "2026-11-25T18:00:00-03:00",
  "mac": "AA:BB:CC:DD:EE:FF",
  "features": ["wifi", "bt", "sd", "led", "ota"],
  "max_leds": 200
}
```

Implementation notes:

- `board` should be a build flag, not inferred from `PINOUT_NAME` alone:
  `-DECHOES_BOARD_ID=\"echoes-v1-n4\"` per environment. A shared pinout is not a
  shared flash layout, so the ID has to tell `echoes-v1-n8` from `echoes-v1-n4`.
- `fw` and `build` come from the same constants the manifest generator reads.
  `FIRMWARE_BUILD` already exists (currently 9); add a version string.
- `ota` is `ECHOES_OTA`; `partition` is a short layout name, not a filename.
- Keep the response small (~300 bytes); it is polled.

### 6.2 Extend `GET /api/status`

Add:

- `uptime_ms`, `reset_reason`, `boot_count`;
- `rssi`, `mac`, `hostname`;
- `heap_free`, `heap_largest`, `psram_free`;
- `sd_total`, `sd_used`;
- `fw`, `build` (or require `/api/info`; duplicating is cheap);
- `rail_mv`, `cell_mv` where available;
- `staged_firmware` (path/size/state) if a staged image exists.

**Implemented in build 21:** `uptime_s`, `rail_mv` and `rssi` are returned by
`/api/status`, and the **Device Status** card shows them as metric tiles along
with the existing free-heap field. The rail is sampled through the one ADC path
in `services/readings.h`, refreshed at most once a second. The status object also
carries the LED strip's `bright` (user level, percent of the safety cap) and
`eff` (the value handed to `setBrightness`), which the console's brightness
slider uses. Not implemented: `cell_mv` (the `adc_cell` channel has no
read/calibration path), `sd_total` / `sd_used` (they live in `/api/firmware`),
`reset_reason` and `boot_count`.

Do not add the Wi-Fi password, ever.

### 6.3 New control endpoints

| Endpoint | Body | Notes |
|---|---|---|
| `POST /api/seek` | `seconds` | Clamp to duration; only when playing/paused |
| `POST /api/leds` | `count`, `anim`, `bright` (0–100) | **Implemented in build 21.** `bright` is a percentage of the per-count safety ceiling, persisted in NVS, applied live (it does not stop a show). It is a separate setting from the audio volume |
| `POST /api/leds/test` | — | **Implemented in build 21.** Steady white at the saved brightness for 1.5 s, then back to the show/animation |
| `POST /api/mode` | `mode=wifi` or `bt` | Saves and reboots; confirm in UI |
| `GET /api/log` | `since` | Optional ring buffer, ~2 KB; return `{lines, next}` |
| `GET /api/firmware` | — | Current/staged image metadata, SD free space |

`POST /api/ota` is **not** recommended as the first path. The existing
stage+reboot path is safer. If it is added later, it must stream to the
inactive slot, kick the task watchdog, and never run while the decoder or I2S
is active.

### 6.4 Image validation (new, required for safety)

A manifest checked in the browser is not enough: a user can upload any file to
`/firmware.bin` with `curl`, and the device currently only checks size >256 KB
and whatever `Update.begin()` validates.

Add a sidecar written by the console before the image:

`/firmware.meta`
```json
{
  "schema": 1,
  "board": "echoes-v2",
  "fw": "0.9.0-pre",
  "build": 10,
  "size": 2178896,
  "sha256": "..."
}
```

`updatefromSD()` then:

1. reads `/firmware.meta`; if absent, either refuse (default) or require an
   explicit `/firmware.force` marker for recovery;
2. checks `board` against `ECHOES_BOARD_ID`;
3. checks `size` against the file size and the target partition;
4. optionally computes SHA-256 while streaming and compares before
   `Update.end()`;
5. on any mismatch, renames both files to `.bad` and boots the current image.

This is the difference between “a console that can update” and “a console that
can brick a board by picking the wrong row”.

For 8 MB boards, a wrong image usually still boots and can be recovered over
UART. For a mask in a sealed case, that is still a bad user experience.

### 6.5 Auto-return after playback

Add a persisted setting (`auto_wifi_return`, default on) and a hook when the
playlist ends or the user stops:

- if `active_mode == MODE_WIFI` and the radio is off, call `wifi_enable()`;
- `wifi_enable()` already releases the player, checks the heap floor and
  re-registers the portal/OTA;
- log one line: `[WIFI] Auto-return after playback`.

This turns “the console disappears until you press a button” into “the console
comes back in a few seconds”. It also makes the console's reconnect logic
testable.

### 6.6 Serving the console from SD (optional)

If the UI outgrows the embedded string:

- route `GET /console/*` to `/console/*` on SD, with a path allowlist and MIME
  map;
- serve `index.html` for `/` and `/console/`;
- keep a minimal embedded fallback at `/fallback` (status + IP + “copy the
  console folder to the card”);
- cache headers: `no-cache` for `index.html`, `max-age` for hashed assets;
- path traversal: reject `..`, absolute paths, and anything outside `/console`;
- do not serve `/firmware.bin` or NVS-backed files.

Trade-off: SD makes the UI independently updatable, but adds a card dependency
and a file-serving attack surface. Start embedded; move to SD only if the UI
iteration cost justifies it. The embedded page must use `send_P`/chunked
sending for anything over ~20 KB, or it will allocate the whole page in RAM.

### 6.7 CORS (only for the companion)

The device page does not need CORS. A localhost companion does, unless it
proxies. If direct cross-origin calls are wanted:

- `Access-Control-Allow-Origin: http://localhost:<port>` (or a small allowlist);
- `Access-Control-Allow-Headers: Content-Type, X-Echoes-Token`;
- `Access-Control-Allow-Methods: GET, POST, OPTIONS`;
- an `OPTIONS` handler for `/api/*`;
- `Access-Control-Allow-Private-Network: true` for Chrome PNA.

Do not use `*` together with a token; and do not add CORS “just in case” — it
widens the CSRF surface.

---

## 7. Firmware images: production boards, one dev image, no version control

### 7.1 Board IDs

| Build env | `board` | Name | Flash | PSRAM | OTA | Channel |
|---|---|---|---|---|---|---|
| `echoes-v1` | `esp32-n8` | Echoes V1 (N8) | 8 MB | no | yes | production |
| `echoes-v1-n4` | `esp32-n4` | Echoes V1 (N4) | 4 MB | no | **no** | **dev only** |
| `echoes-v2` | `esp32-n8r2` | Echoes V2 (N8R2) | 8 MB | yes | yes | production when built |

The board ID should be a build flag in `platformio.ini`, not derived at runtime
from the pinout: `echoes-v1` (N8) and `echoes-v1-n4` share a pinout but not a
flash layout.

### 7.2 `firmware/latest.json`

Keep the executable distribution (`dist/`) separate from the firmware catalog.

```json
{
  "schema": 1,
  "product": "echoes-of-termina",
  "version": "0.9.0-pre",
  "build": 10,
  "built": "2026-11-25T18:00:00-03:00",
  "source": "local build, no VCS",
  "notes": "First console build; /api/info + firmware metadata.",
  "images": [
    {
      "board": "echoes-v1",
      "name": "Echoes V1 (N8, 8 MB)",
      "chip": "ESP32",
      "flash_mb": 8,
      "psram": false,
      "ota": true,
      "partition": "8mb-dual",
      "file": "0.9.0-pre/echoes-v1/firmware.bin",
      "size": 2178752,
      "sha256": "…",
      "install": ["stage", "uart"]
    },
    {
      "board": "echoes-v1-n4",
      "name": "Echoes V1 (N4, 4 MB)",
      "chip": "ESP32",
      "flash_mb": 4,
      "psram": false,
      "ota": false,
      "partition": "4mb-single",
      "file": "0.9.0-pre/echoes-v1-n4/firmware.bin",
      "size": 2144160,
      "sha256": "…",
      "install": ["uart"],
      "merged": {
        "file": "0.9.0-pre/echoes-v1-n4/firmware-full.bin",
        "size": 2209696,
        "sha256": "…",
        "offset": 0
      }
    }
  ]
}
```

Rules:

- `images[]` is a list, never an object keyed by environment; the console must
  not hard-code labels.
- `install` is an enum: `stage` (app-only over Wi-Fi), `uart` (merged/serial),
  `both`.
- `merged` is required for `uart`-only boards; for 8/16 MB recovery, provide a
  merged factory image separately, but do not make it the default Wi-Fi path
  (it can wipe NVS if written at `0x0`).
- `sha256` is lowercase hex; the console verifies before upload and displays
  the first 10 characters.
- `source` is free text because there is no VCS; `build` is the monotonic
  integer the firmware reports. Do not pretend a git commit exists.
- Keep the current version folder immutable; `latest.json` points at it. Keep
  at least the previous version for rollback.

### 7.3 Generating the manifest without version control

A small `tools/make_firmware_manifest.py` (or a PlatformIO extra script) can:

1. read the environment list from `platformio.ini`;
2. map each env to `board`, flash, PSRAM and `ota` (a static dict, reviewed);
3. read `.pio/build/<env>/firmware.bin`;
4. compute size and SHA-256;
5. read `.pio/build/<env>/firmware-full.bin` if present (N4);
6. emit `firmware/<version>/manifest.json` and update `firmware/latest.json`.

The version and build number must match the firmware's `/api/info`. The
simplest source of truth is a `version.h` included by both the firmware and the
script, or a `-D` pair in `platformio.ini`:

```ini
build_flags = ${env.build_flags}
  -DECHOES_BOARD_ID=\"echoes-v2\"
  -DECHOES_FW_VERSION=\"0.9.0-pre\"
  -DECHOES_BUILD_ID=\"10\"
```

Then the manifest generator reads the same values from the env; no git tag is
needed. A `built` timestamp and a free-text `source` complete the record.

### 7.4 Release checklist

1. Bump `ECHOES_FW_VERSION` / `ECHOES_BUILD_ID` once, for all envs.
2. `pio run -e echoes-v1 -e echoes-v1-n4 -e echoes-v2`
   (diagnostic envs excluded).
3. Generate `firmware/<version>/<board>/firmware.bin` and the N4 merged image.
4. Generate `manifest.json` + `SHA256SUMS.txt`.
5. Update `latest.json` to point at the new folder.
6. Keep the previous version folder.
7. Test at least: one 8 MB board (stage + apply), the N4 (UART), and a wrong
   board image (must be refused).

---

## 8. The 4 MB problem

### 8.1 What “upload to SD over Wi-Fi” can and cannot do

The proposal was: upload the 4 MB image over Wi-Fi to the SD card while
monitoring the serial port. Break it into two claims:

- **Can** upload a file to the SD card under `/Echoes` over Wi-Fi. The portal
  already does this for media.
- **Cannot** put an app image at `/firmware.bin` on the current N4 firmware:
  `POST /api/stage-firmware` returns 501 without writing, and `/api/upload` is
  restricted to `/Echoes`. Even if the file were there, the partition table has
  one `factory` slot and no `otadata`; `Update.begin()` has no inactive
  partition, and `updatefromSD()` is compiled out and renames `/firmware.bin`
  to `/firmware.bad`.

So the flow would be: upload the image under `/Echoes` (works), reboot (works),
watch the serial log print “Ignored — this build has one app partition”, and
still need the UART. That is not an update path; it is a file transfer followed
by a manual flash.

On an 8/16 MB board the same flow is a real update: stage the app image, reboot,
`updatefromSD()` writes the inactive slot before Wi-Fi starts, and the serial
log shows the progress. That is the path to keep.

### 8.2 Options for the N4 development board

| Option | What it costs | Verdict |
|---|---|---|
| **A. UART / Web Serial** | A USB-serial adapter, BOOT/EN ritual on some adapters, a companion | **Chosen**; N4 is dev-only and this is the only path that works |
| **B. Recovery partition** | Repartition (factory ~2.5 MB + small updater ~1.2 MB), a second app to build/maintain, bootloader/otadata switching, bench testing | **Not planned**; no production unit needs it |
| **C. Shrink to dual-slot** | Cut 121–154 KB from the image, then live with ~0 headroom | Not needed; production uses the N8R2 module |
| **D. Use an N8 module** | ~1–2 USD BOM change, same PCB | Production already uses the N8 module |
| **E. Keep 4 MB as a bench-only board** | No OTA, documented | **This is the decision** |

### 8.3 Recovery-partition sketch (not planned)

This is the only architecture that could apply a Wi-Fi-uploaded image on a
4 MB board without a cable. It is **not planned**: the N4 is a development
board, and production units are the N8R2 module with dual-slot OTA. The sketch is kept
only as a reference if that decision changes.

Partition table (one possible split):

```
nvs,      data, nvs,      0x9000,   0x5000
otadata,  data, ota,      0xE000,   0x2000
factory,  app,  factory,  0x10000,  0x280000   # 2.5 MB main app
ota_0,    app,  ota_0,    0x290000, 0x140000   # 1.25 MB updater
coredump, data, coredump, 0x3D0000, 0x10000
```

Flow:

1. Main app sees `/firmware.bin` + `/firmware.meta` on SD (staged over Wi-Fi).
2. It marks `ota_0` bootable (`esp_ota_set_boot_partition`) and reboots.
3. The updater app (Wi-Fi off, no audio) reads the card, validates the image,
   erases and writes `factory` with `esp_partition_write`, marks `factory`
   bootable, reboots.
4. Main app boots; `/api/info` reports the new build.

Why it is not free:

- The main app must stay under 2.5 MB; today it is 2.19 MB, leaving ~426 KB.
  That is less headroom than the current 1.9 MB factory slot.
- The updater is a second firmware to build, test and keep compatible. It must
  fit ~1.25 MB; a stripped Wi-Fi + SD + HTTP + flash writer might, but it is
  not obvious with the Arduino core.
- Writing `factory` from the updater is safe only because the updater runs from
  `ota_0`; this needs careful IRAM/flash-cache handling and bench testing.
- A failed update can leave the board with no valid main app; the updater must
  be able to retry from SD, and the user must be able to recover over UART.
- The bootloader must support `factory` + `ota_0`; `esp_ota_set_boot_partition`
  and the otadata selector must be tested on the bench.

This is a 1–2 week spike with a real chance of rejection on size alone. Do not
put it on the console critical path.

### 8.4 Recommended N4 flow

**Bench (now):**

1. Build `echoes-v1-n4`; produce `firmware-4mb-n4-full.bin` at `0x0` and the
   app-only image at `0x10000`.
2. Put the board in download mode: hold BOOT (GPIO0), tap EN/RST, release BOOT.
3. On the FTDI bench adapter, DTR/RTS are not wired to EN/GPIO0, so esptool
   cannot reset it; use `--before no_reset --after no_reset` and tap EN after
   the write.
4. `python -m esptool --chip esp32 --port COMx -b 460800 --before no_reset
   --after no_reset write_flash 0x0 firmware-4mb-n4-full.bin`.
5. Watch the boot log for `[PINOUT] Echoes V1`, `[OTA] Disabled`, and the
   portal line.

**Companion (proposed):**

- Web Serial + esptool-js, merged image at `0x0`, 460800 baud.
- A “preserve settings” mode that writes bootloader/partition/app without
  touching NVS at `0x9000`; a “clean install” mode that erases all.
- A serial monitor that stays open after flashing and shows the boot log.
- Download links for the exact image the board needs, keyed by `board`.

The console on the phone can still upload media and show the board identity; it
just cannot install firmware on N4. That is an honest split.

---

## 9. Security and trust

The Lightpack console can say “physical USB access is the trust boundary.” A
Wi-Fi console cannot. Today the Echoes portal:

- runs on port 80, no TLS;
- has no authentication or authorization;
- accepts firmware staging, file deletion and reboot from anyone on the LAN;
- opens an **open** AP named `Echoes of Termina` during provisioning;
- has no CSRF protection beyond same-origin defaults.

A console that makes firmware installation easy also makes remote bricking
easy. Minimum changes before shipping:

1. **WPA2 on the provisioning AP.** A password on the case or serial log.
2. **A device token for mutating API calls.** Generate a random token in NVS;
   print it on the serial boot log and (optionally) a QR label. The console
   stores it after a one-time PIN entry. Header: `X-Echoes-Token`.
3. **A pairing PIN, not a reused gesture.** The console asks for a 6-digit code
   shown on the serial boot log or printed on the case; the device exchanges it
   for a token. A button-confirmed flow would need a free gesture — every
   current `PROG`/`EXT` gesture is already allocated — so do not promise it
   without designing a new interaction.
4. **Origin check + custom header** on mutating requests. This does not stop a
   determined LAN attacker, but it stops a malicious website from CSRF-ing a
   browser that has the token.
5. **Firmware authorization.** Require the token for `/api/stage-firmware`,
   `/api/firmware/apply` and `/api/reboot`; validate board/size/hash; never
   auto-apply an unverified image without an explicit force marker.
6. **Do not return secrets.** No Wi-Fi password, no token in `/api/status`.
7. **Rate-limit** token attempts and staging.

What not to do:

- Do not add HTTPS with a self-signed certificate on the ESP32; browsers will
  reject it and the UX is worse than HTTP on a trusted LAN.
- Do not use HTTP Basic auth with a fixed default password; it is worse than a
  per-device token.
- Do not rely on CORS for security; it is a browser policy, not an
  authorization system.

For a devkit, a token + button confirmation is proportionate. For a retail
mask, add a unique label code and a signed manifest.

---

## 10. Phased plan

| Phase | Deliverable | Effort | Risk |
|---|---|---|---|
| **0. Decide** | Confirm audience (end user vs bench), N4 shipping status, auth requirement; write the `/api/info` and manifest schema | 1–2 days | Low |
| **1. Identity + catalog** | `GET /api/info`; board/version/build flags; `latest.json` generator; filter by board; `SHA256SUMS` | 3–4 days | Low–medium |
| **2. Console MVP** | Device-hosted page: pair/status/now/library/files/firmware/diagnostics; demo mode; playback hand-off | 5–7 days | Medium |
| **3. Safe update** | `/firmware.meta`, device validation, 8 MB stage+reboot flow, post-reboot verification, failure UX | 3–4 days | Medium |
| **4. Bench companion** | Localhost static server + Web Serial: serial monitor, esptool-js merged flash, subnet scan, proxy | 5–8 days | Medium–high |
| **5. N4 updater** | Not planned — N4 is development-only and stays on UART | — | — |
| **6. Hardening** | Token/PIN, AP password, CSRF/Origin, rate limits, audit | 2–3 days | Medium |

The MVP (phases 1–3) is about **2–3 weeks** for one developer who knows the
codebase. Phase 4 is only needed for 4 MB flashing and deep diagnostics; if N4
is not shipping, it can wait.

### Suggested layout

```
Firmware/echoes_of_termina/
├── console/                  # static UI; no build step
│   ├── index.html
│   ├── app.js
│   ├── api.js
│   ├── firmware.js
│   └── style.css
├── tools/
│   ├── make_firmware_manifest.py
│   └── serve_console.py      # localhost companion, phase 4
├── firmware/
│   ├── latest.json
│   └── 0.9.0-pre/<board>/...
└── src/services/wifi_portal.h
```

If the console is embedded, generate a header from `console/` at build time;
if it is SD-served, copy the folder to `/console` on the card. Do not hand-edit
a 100 KB raw string literal.

### Acceptance criteria

- A phone can join the provisioning AP, configure Wi-Fi, open the console and
  see the correct board and firmware without typing an IP.
- A 5 MB project uploads with progress and is verified on the card.
- An 8 MB board installs a matching image over Wi-Fi; a wrong-board image is
  refused; an interrupted upload leaves the old image running.
- A 4 MB board is told “UART required” and can follow a one-page guide; no
  button claims to update it over Wi-Fi.
- The console never reports success until `/api/info` shows the new build.
- Playback turns Wi-Fi off, the page says so, and the console returns (or
  explains how) when playback ends.
- An old firmware without `/api/info` still works in a degraded mode: control
  and files yes, firmware panel no.

---

## 11. Test plan

### 11.1 Unit / no hardware

- Manifest parser: unknown board, missing fields, bad SHA, duplicate board,
  `ota:false`, merged image.
- Compatibility: board match, flash/PSRAM mismatch, image too large for slot,
  old firmware fallback.
- Path handling: `..`, absolute path, Unicode, long names, `/Echoes` root.
- Upload: zero-byte file, interrupted XHR, size mismatch, full card.
- Firmware: wrong SHA, truncated file, wrong board, missing metadata,
  `.bad` state.
- Demo mode: every tab renders with mock data; no network calls.

### 11.2 Browser / device

| Browser | Device page | Companion |
|---|---|---|
| Chrome desktop | yes | yes (Web Serial) |
| Edge desktop | yes | yes |
| Safari iOS | yes | no Web Serial |
| Chrome Android | yes | no Web Serial |
| Firefox | yes | no Web Serial |

Test on a real phone at 360 px, not only desktop DevTools.

### 11.3 Hardware matrix

| Board | Flash | OTA | Tests |
|---|---|---|---|
| Echoes V1 N8 | 8 MB | yes | stage + apply, wrong image, interrupted, NVS preserved |
| Echoes V1 N4 | 4 MB | no | identity, 501, UART flash, merged image, boot log |
| Echoes V2 | 8 MB + PSRAM | yes | build-only; pinout/buttons; playback + Wi-Fi experiment, stage, LEDs |

### 11.4 Failure injection

- Power loss during stage upload.
- Power loss during `updatefromSD()`.
- Wi-Fi drop during stage.
- SD removed during upload / update.
- Wrong board image with valid SHA.
- Corrupted image with valid size.
- Reboot into an image that does not start the portal.
- Token wrong/missing; CSRF from another origin.
- Open AP with a nearby attacker (lab).

### 11.5 Performance

- 2 MB stage upload over Wi-Fi: measure at 2.4/5 GHz, near/far.
- 5 MB project upload: time, heap, SD free.
- Status polling at 1/2/5 s: heap and responsiveness.
- Console page size and first render on a phone.
- Update from stage to portal return: seconds.

---

## 12. Open questions

1. **Who is the console for?** End users configuring a mask, or the maintainer
   on a bench? The answer changes the auth and the firmware UX.
2. **Must it control playback live?** If yes, the PSRAM/Wi-Fi coexistence
   experiment on V2 is the critical path, and the N4/V1 cannot do it.
3. **Is N4 a shipping SKU or a one-off?** Answered: a one-off development
   board. UART-only is final; production is the 8 MB module.
4. **Is a device PIN/token acceptable?** If not, the console cannot safely
   expose firmware upload on a LAN.
5. **Where does the UI live?** Embedded in firmware (simple, coupled) or on SD
   (independent, card-dependent)? Start embedded.
6. **Who publishes images, and is there a signing key?** SHA-256 in a manifest
   protects against corruption, not a malicious publisher. Without VCS, the
   manifest is a local build record, not provenance.
7. **Multiple devices?** One mask at a time is simple; a fleet needs names,
   IPs and a discovery UI, which points to the companion.

---

## Appendix A — Current API inventory

| Route | Method | Auth | Notes |
|---|---|---|---|
| `/` | GET | none | embedded portal HTML |
| `/api/info` | GET | none | board, fw, build, OTA capability, manifest URL |
| `/api/firmware` | GET | none | identity + staged state + SD space |
| `/api/status` | GET | none | IP, SD, playback, volume, LEDs, uptime, rail mV, RSSI, heap |
| `/api/files` | GET | none | `?path=` under `/Echoes` |
| `/api/play` | POST | none | queues, then drops Wi-Fi |
| `/api/stop` | POST | none | only while portal reachable |
| `/api/pause` | POST | none | `state=pause` or `resume`; toggle if absent |
| `/api/next`, `/api/prev` | POST | none | only while portal reachable |
| `/api/volume` | POST | none | `v=0..100`, persisted |
| `/api/leds` | POST | none | `count=1..200`, `anim=0..2`, `bright=0..100` |
| `/api/leds/test` | POST | none | steady white at the saved brightness for 1.5 s |
| `/api/upload` | POST | none | multipart `file`, `?dir=` |
| `/api/download` | GET | none | `?path=` |
| `/api/delete`, `/api/rmdir`, `/api/mkdir`, `/api/rename` | POST | none | path-validated |
| `/api/stage-firmware` | POST | none | multipart `file`; board/build/size/SHA-256 query; 501 on N4 |
| `/api/firmware/apply` | POST | none | verify, arm `/firmware.apply`, reboot; 501 on N4 |
| `/api/reboot` | POST | none | reboots; does not apply a staged image |
| `/api/clock` | GET | none | time source, local time, alarm state |
| `/api/clock/sync` | POST | none | request NTP; 409 without Wi-Fi |
| `/api/clock/set` | POST | none | manual date/time fields |
| `/api/alarm` | POST | none | `enabled`, `hour`, `minute`, `source` |
| `/api/alarm/volume` | POST | none | `v=0..100`, alarm-only level, persisted |
| `/api/alarm/test` | POST | none | plays the source immediately; same dismiss path |
| `/api/alarm/sources` | GET | none | playable files for the picker |

## Appendix B — Sources reviewed

- Lightpack C3 console: `Firmware/lightpack-C3/console/README.md`,
  `index.html`, `js/protocol.js`, `js/serial.js`, `js/app.js`,
  `releases/latest/manifest.json`, and the published page.
- Echoes portal: `src/services/wifi_portal.h`, `src/services/wifi_settings.h`,
  `src/services/mode_manager.h`.
- Echoes update: `src/components/SDCARD/setup.h`,
  `src/components/ESP32/features/update_firmware_ota.h`,
  `docs/four-mb-n4.md`, `partitions_4mb.csv`, `partitions_8mb.csv`,
  `partitions_16mb.csv`, `platformio.ini`.
- Echoes release: `dist/v0.8.0-pre/RELEASE-NOTES.md`, `SHA256SUMS.txt`,
  `Executable/browser/README.md`, `Executable/browser/js/app.js`.
- Desktop pairing: `Executable/echoes/core/device_discovery.py`,
  `core/device_media.py`, `ui/main_window.py`.

## Appendix C — What to do next

1. Decide the three questions that change the architecture: audience, N4
   shipping, live-playback requirement.
2. Add `/api/info` and the board/version build flags. This is small and
   unblocks everything else. **Done in build 20.**
3. Write the manifest generator and publish the four images (including N4).
   **Generator and local server are in `tools/`; publishing is a release step.**
4. Build the console firmware tab first, because it forces the identity,
   compatibility and failure UX to be correct. **Implemented scaffold; hardware
   bench pass still required.**
5. Then build the control/library/files UI around it.
6. Add the localhost companion only when 4 MB flashing or serial logs are
   actually needed.
