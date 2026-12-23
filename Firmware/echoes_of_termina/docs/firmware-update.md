# Firmware updates for Echoes V1 (8 MB) — scaffold

> **Status:** current · verified 2026-12-15 · owner firmware

> **2026-12-14:** the separate N4 LITE target now stages uploads on the SD card
> from the console and hands them to its own updater; it still has no network
> OTA. See [`four-mb-n4.md`](four-mb-n4.md) §10. The N4 development target in
> this document remains UART-only; the N8/V2 changes are in the note below.

> **2026-12-15:** build 65 makes `webpage2/` (now `web/`) the single page source, opens the
> SD card browser at `/` with Move/rename, enables Force recovery on every
> staging board, stages firmware to `/firmware.part` before swapping, and adds
> the board marker check to both normal and forced installs. No major problems
> were reported on hardware (2026-12-22).

> **2026-12-22:** build 66 puts the Power bench card in every image and lets the
> 20-day scheduled restart run on a networked board. The examples below still show
> the build 65 files. Installed on a V1 N8
> from build 64 through the console update path the same day.

**Status:** implemented scaffold, build 65 · 2026-12-15
**Scope:** Echoes V1 with the **N8** module (8 MB flash, dual-slot OTA) and the
other OTA-capable board (V2). The N4 development board stays on UART; the N4
LITE target has its own SD staging/updater flow in
[`four-mb-n4.md`](four-mb-n4.md) §10.

**Question:** how does a user who has a configured Echoes install a compiled
`.bin` without a cable, and how do we publish that `.bin`?

This note records the design that is now in the firmware, the console, and
`tools/`. It is a scaffold, not a finished retail updater: the hardware path is
built and compiles, but it still needs a bench run on a real V1 N8 board, and the
device has no authentication yet.

---

## 0. Decision summary

| Decision | What we do | Why |
|---|---|---|
| User transport | Wi-Fi console at `http://echoes.local` | The device is already provisioned; no cable, no desktop app |
| Check for updates | The **browser** fetches a JSON manifest over HTTPS | The browser validates TLS; the ESP32 saves ~40 KB and a certificate store |
| Provide the BIN | Local file picker, uploaded over the LAN | Works with a build from a developer, a downloaded release, or a USB stick |
| Internet install | Browser downloads the image, verifies size, then uploads it | One code path on the device: multipart → SD |
| When flash is written | On the next boot, before Wi-Fi/I2S/decoder | The risky write runs with maximum free RAM and no radio |
| Apply gate | `/firmware.apply`, written only by “Install update” | Staging a file must not change firmware on an accidental reboot |
| Image checks | board ID, byte count, SHA-256, app-image header | A wrong/truncated/merged image is refused before `Update.begin()` |
| UART | Development and recovery only | the 8 MB builds are production; N4 is dev-only |
| N4 dev (4 MB) | UART only; console says so | One app slot, no inactive partition |

The product sentence:

> Open the console, press **Check for updates** (or **Provide .bin**), then
> **Install update**. The board verifies the image, reboots once, writes the
> inactive slot before Wi-Fi starts, and comes back on the new build.

### 0.1 First install (builds before 20)

The new card cannot appear on firmware that predates it. Builds before 20 have no
`/api/info`, no firmware card, and their `updatefromSD()` applies any
`/firmware.bin` on the next boot. That last behaviour is the bootstrap: an old
board can be moved to build 20 with the old portal's
`POST /api/stage-firmware` + `POST /api/reboot`, or with `espota`, or over UART.
After it reboots into build 20, the three-button flow exists and every later
update uses it. Do not tell a user on build 19 to look for **Install update**;
it is not there yet.

### 0.2 The OTA listener starts on association, not at boot

`ArduinoOTA.begin()` opens a lwIP UDP socket, so it needs a station netif with an
IP. `setup_OTA()` is therefore called from `_net_on_connected()`
(`net_manager.h`), not from `setup_wifi_mode()`: the boot-time call ran before
the station attempt and logged `[OTA] Skipped — WiFi not connected` forever
(field log 2026-11-29). Expect

```
[NET] associated: HOMELAN, slot 1, ip 192.168.0.12 (...)
[OTA] Ready on port 3232 at 192.168.0.12
```

after every association and after a standby wake. A station drop calls
`stop_OTA()` before the netif disappears; `net_connect_slot()` does the same
before replacing the station. An AP-only boot still has no OTA listener — that
is deliberate, not a failure. With `upload_protocol = espota` in
`platformio.ini`, upload by IP:

```
pio run -e echoes-v1 -t upload --upload-port 192.168.0.12
```

---

## 1. The three actions

The console's **Firmware** card has exactly three user actions, deliberately
separate:

| Button | What it does | What it never does |
|---|---|---|
| **Check for updates** | Fetches the manifest URL from the browser, filters `images[]` by this board, compares `build` | Does not download the image, does not touch the board |
| **Provide .bin…** | Opens a file picker, then `POST /api/stage-firmware` with board/build/size/SHA-256 and the file | Does not reboot, does not write flash |
| **Install update** | `POST /api/firmware/apply`; the board re-verifies the staged file, writes `/firmware.apply`, replies, reboots | Does not trust the upload alone |

When **Check** finds a newer matching image with a SHA-256, it also offers
**Download & stage**. That is the internet path; it still ends at the same
staging endpoint, so there is only one upload implementation.

### 1.1 End-to-end flow

```
                 HTTPS (browser validates TLS)
  GitHub raw / Pages ──────────────► browser console
        latest.json                        │
                                           │ 1. compare board + build
                                           │ 2. optional: download .bin
                                           ▼
                              POST /api/stage-firmware
                              ?board=…&build=…&size=…&sha256=…
                                           │
                                           ▼
                              SD: /firmware.bin
                                  /firmware.meta   (device-computed SHA)
                                           │
                              POST /api/firmware/apply
                                           │ 3. re-hash, verify, arm
                                           ▼
                              SD: /firmware.apply
                                           │
                                      ESP.restart()
                                           │
                                           ▼
                         setup() → updatefromSD()
                         before Wi-Fi, I2S, decoder
                                           │
                         verify again → Update.writeStream()
                                           │
                                      ESP.restart()
                                           │
                              GET /api/info shows new build
```

The console waits for `/api/info` after the reboot and only claims success when
the reported build changes. A board that returns on the old build is reported as
a failed update, not a success.

---

## 2. Why this shape

### 2.1 The browser does the internet request

The console page is served over plain HTTP on the LAN. If the board fetched the
manifest itself it would need `WiFiClientSecure` + a CA store in WiFi mode, where
the image already runs close to its RAM ceiling. It would also duplicate TLS
work the phone/laptop has already done.

The browser has a validated TLS stack, a screen for the release notes, and the
user's own network. It fetches `latest.json`, checks that an image exists for
`ECHOES_BOARD_ID`, and only then downloads the `.bin`. The device never parses a
remote document.

Consequence: the manifest host must send `Access-Control-Allow-Origin` because
`http://echoes.local` is a different origin. R2's bucket CORS does when configured
(`AllowedOrigins: ["*"]` for public firmware), and GitHub raw does too. For a
bench, `tools/serve_firmware.py` serves the generated folder with the header.

### 2.2 Stage, arm, apply are three states, not one

The previous path treated “a `/firmware.bin` exists” as “install it on the next
boot”. That is convenient for a developer and wrong for a user: a power cut, a
mode switch or a plain reboot between upload and intent would install an image
the user had not confirmed.

The scaffold separates:

| State | File | Meaning |
|---|---|---|
| staged | `/firmware.bin` + `/firmware.meta` | Uploaded and verified; nothing will happen on reboot |
| armed | `/firmware.apply` | The user pressed **Install update**; the next boot flashes it |
| applied | no image; `/firmware.bak` | The old image is kept for inspection; the new slot is active |

A reboot with only the staged state leaves the firmware alone. A new upload
removes any previous arm marker, so re-staging cannot accidentally inherit an old
“install” intent.

### 2.3 The flash happens at boot

`updatefromSD()` runs from `setup()` before Wi-Fi, I2S, the decoder or the
standalone player allocate anything. That is the same reason the old SD drop-in
worked, and it is the safest moment to erase and write an OTA slot. The console
does not stream directly into flash: a dropped Wi-Fi connection during an HTTP
upload would leave a half-written inactive slot and a reboot in the middle of the
transfer. Uploading to SD first makes the network failure recoverable.

### 2.4 Why not device-side `/api/ota`

Streaming an image straight into `Update` while the portal is up would have to
fight the decoder's RAM, the task watchdog, and a browser that can vanish at any
chunk. It also removes the “verify the whole file before writing flash” property.
The staged route is one reboot slower and much easier to reason about.

### 2.5 Why UART is not the user path

UART is fine on a bench: BOOT/EN, a CH340/FTDI adapter and `esptool`. It is not
a user experience for a mask in a living room. On Echoes V1 the USB-C port is
charging only; the UART is on `PORT1`, and the bench adapter's DTR/RTS are not
wired to EN/GPIO0. UART remains the recovery path and the N4 development path,
not the release path for the OTA-capable builds.

---

## 3. Firmware identity

`/api/info` and `/api/firmware` report the same identity fields, built from build
flags, not from pinout guesswork. A shared pinout is not a shared flash layout:
`echoes-v1-n8`, `echoes-v1-n4` and a 16 MB `echoes-v1-n16` build are the same PCB
with different modules.

| Env | `board` | Name | Flash | PSRAM | OTA | Layout |
|---|---|---|---|---|---|---|
| `echoes-v1` | `echoes-v1-n8` | Echoes V1 (N8) | 8 MB | no (I2S owns GPIO16/17) | yes | `8mb-dual` |
| `echoes-v1-n4` | `echoes-v1-n4` | Echoes V1 (N4) | 4 MB | no | **no** | `4mb-single` |
| `echoes-v1-n4-lite` | `echoes-v1-n4-lite` | Echoes V1 (N4 LITE) | 4 MB | no | no (SD staging + updater) | `4mb-lite` |
| `echoes-v2` | `echoes-v2` | Echoes V2 (N8R2) | 8 MB | yes | yes | `8mb-dual` |

There is no N16 environment today: `boards/esp32-n16.json` is kept for a module that
was never assembled, so nothing builds or releases it.

The flags live in [`platformio.ini`](../platformio.ini):

```ini
-DECHOES_FW_VERSION=\"0.9.1-pre\"
-DECHOES_BUILD_ID=65
-DECHOES_BOARD_ID=\"echoes-v1-n8\"
-DECHOES_FLASH_MB=8
-DECHOES_HAS_PSRAM=0
-DECHOES_PARTITION_LAYOUT=\"8mb-dual\"
```

`FIRMWARE_BUILD` in the source is now an alias of `ECHOES_BUILD_ID`, so the
telemetry and log lines keep their meaning while the manifest generator reads the
same number the firmware reports.

Example `/api/info`:

```json
{
  "schema": 1,
  "device": "echoes-of-termina",
  "protocol": 1,
  "board": "echoes-v1-n8",
  "board_name": "Echoes V1 (N8)",
  "chip": "ESP32",
  "flash_mb": 8,
  "psram": false,
  "ota": true,
  "sd_update": false,
  "partition": "8mb-dual",
  "fw": "0.9.1-pre",
  "build": 65,
  "built": "Dec  9 2026 14:24:00",
  "mac": "AA:BB:CC:DD:EE:FF",
  "hostname": "echoes",
  "features": ["wifi", "bt", "sd", "led", "ota"],
  "max_leds": 200,
  "manifest_url": "https://…/Echoes/latest.json"
}
```

`psram` is the runtime availability of a usable PSRAM heap, not what the module
solders on. Echoes V1 deliberately disables it: the I2S pins are the PSRAM
CS/CLK pins, and leaving PSRAM init in IRAM costs ~4.9 KB for a heap this board
can never use.

---

## 4. API additions

| Route | Method | Purpose |
|---|---|---|
| `/api/info` | GET | Board/version/OTA identity; polled after a reboot |
| `/api/firmware` | GET | Identity + SD free space + staged image state |
| `/api/stage-firmware` | POST | Multipart `file` + query `board`, `build`, `version`, `size`, `sha256`; stages `/firmware.part` and swaps it in with `/firmware.meta` only after verification |
| `/api/firmware/apply` | POST | Re-verify, write `/firmware.apply`, reply, reboot |
| `/api/firmware/force` | POST | Every staging board: write `/firmware.force` and reboot; the boot path still checks the app image and board marker |
| `/api/reboot` | POST | Plain reboot; does **not** apply a staged image |

`/api/firmware` staged object:

```json
"staged": {
  "present": true,
  "ready": true,
  "armed": false,
  "bytes": 2230816,
  "build": 65,
  "version": "0.9.1-pre",
  "sha256": "1bd22ba4…",
  "reason": ""
}
```

`reason` is one of `missing_meta`, `invalid_meta`, `wrong_board`, `size_mismatch`,
`missing_sha256`, `no_sd`, or `no_ota_slot`. The console shows it instead of
offering an install that cannot work.

`/api/stage-firmware` checks the query claims against the stream it receives:

- `board` is required and must equal `ECHOES_BOARD_ID`;
- `size`, when present, must equal the uploaded byte count;
- `sha256`, when present, is compared to a SHA-256 computed while writing;
- the image must be an ESP32 app image (`0xE9`, chip ID at 12) with the app
  descriptor at `0x20`, so a merged factory image is refused;
- the image must contain `ECHOES_SD_BOARD=<board>`; this is the check that still
  holds when force recovery skips `/firmware.meta`;
- the upload is written to `/firmware.part`; a failed or interrupted upload
  removes the part and leaves an existing verified image and metadata untouched.

---

## 5. Files on the SD card

| Path | Written by | Meaning |
|---|---|---|
| `/firmware.bin` | console upload | app-only image; ignored unless armed |
| `/firmware.part` | console upload in progress | temporary stage; removed on failure |
| `/firmware.meta` | device, at upload end | board, version, build, bytes, device-computed SHA-256 |
| `/firmware.meta.part` | device, during staging | temporary metadata; swapped with the image |
| `/firmware.apply` | `POST /api/firmware/apply` | user intent; the next boot flashes |
| `/firmware.force` | console Force recovery or hand-placed | recovery override: apply without metadata; also counts as armed |
| `/firmware.bak` | boot updater, on success | previous image, one generation |
| `/firmware.bad` | boot updater, on failure | quarantined image; ignored |

`/firmware.force` is the cable-less recovery: put an app `bin` plus a
`firmware.force` on the card, or press **Force recovery** in the console, and the
board skips the metadata checks. The boot path still checks the app image and the
board marker. The SD card card can now browse `/` and move/delete these files
without removing the card.

---

## 6. Publishing the `.bin`

### 6.1 Manifest

`releases/latest.json` is generated, not hand-edited:

```json
{
  "schema": 1,
  "product": "echoes-of-termina",
  "version": "0.9.1-pre",
  "build": 65,
  "generated": "2026-12-09T18:26:05Z",
  "source": "local build, no VCS",
  "notes": "Echoes V1 N8 and N4 pre-release",
  "images": [
    {
      "board": "echoes-v1-n8",
      "name": "Echoes V1 (N8)",
      "chip": "ESP32",
      "flash_mb": 8,
      "psram": false,
      "ota": true,
      "partition": "8mb-dual",
      "version": "0.9.1-pre",
      "build": 65,
      "file": "https://pub-758fbb0c0c8d4b1aba2a21dd83aa909e.r2.dev/Echoes/Echoes_V1_N8_B65.bin",
      "size": 2239312,
      "sha256": "1bd22ba4…",
      "install": ["stage"]
    },
    {
      "board": "echoes-v1-n4",
      "name": "Echoes V1 (N4)",
      "chip": "ESP32",
      "flash_mb": 4,
      "psram": false,
      "ota": false,
      "partition": "4mb-single",
      "version": "0.9.1-pre",
      "build": 65,
      "file": "https://pub-758fbb0c0c8d4b1aba2a21dd83aa909e.r2.dev/Echoes/Echoes_V1_N4_B65.bin",
      "size": 2219776,
      "sha256": "bfdd23b3…",
      "install": ["uart"]
    }
  ]
}
```

Rules:

- `images[]` is a list; the console finds this board by `board`, never by index
  or label.
- `install` is `["stage"]` for OTA boards and for N4 LITE, and `["uart"]` for
  the plain N4 dev target; LITE also carries `sd_update: true`. A UART-only
  image also carries a `merged` object when a merged image exists.
- `file` is either an absolute `https://` URL (the flat R2 collector) or a path
  relative to `latest.json` (the versioned catalog). The console resolves it with
  `new URL(file, manifestBase)`.
- `sha256` is lowercase hex. The board verifies it during upload and again at
  boot; the browser uses it to reject a manifest entry that has no integrity
  value for the internet path.
- `build` is the monotonic integer `/api/info` reports.
- `source` is free text because this project does not tag releases; do not
  pretend a commit hash exists.

### 6.2 Flat R2 collector (current)

[`tools/collect_firmware.py`](../tools/collect_firmware.py) builds the selected
PlatformIO environments (unless `--no-build`), reads the effective `-DECHOES_*`
flags, maps each env to `.pio/build/<env>/firmware.bin`, and copies it into
`releases/` with a build-numbered name:

```text
releases/Echoes_V1_N8_B65.bin
releases/Echoes_V1_N4_B65.bin
releases/latest.json
releases/SHA256SUMS.txt
```

`Echoes_V1_N8` is the N8 Echoes V1 build (`echoes-v1`, 8 MB). Its manifest
`board` is `echoes-v1-n8`, the same value `ECHOES_BOARD_ID` compiles in, so the
filename is only for humans.

```powershell
python tools/collect_firmware.py

# use images already present in .pio/build instead of running pio run:
python tools/collect_firmware.py --no-build
```

The default `file` URLs are absolute and use the R2 prefix:

```text
https://pub-758fbb0c0c8d4b1aba2a21dd83aa909e.r2.dev/Echoes/
```

Useful flags:

- `--build` is the default; `--no-build` exports existing `.pio/build` images
  (assuming they match the current `platformio.ini`).
- `--production-only` omits the N4 development target from `latest.json`.
- `--base-url=` (PowerShell) writes filenames relative to `latest.json`.
- `--dry-run` prints the build command and names without writing.
- `--env echoes-v1` builds/collects a single target.
- Old `B<build>` files are left alone; the script never deletes a previous build.
- It rejects a merged/factory image: only the app-only image belongs in an OTA
  slot.

Upload the generated files to the R2 prefix, then upload `latest.json` **last**.

### 6.3 Versioned catalog (alternative)

[`tools/make_firmware_manifest.py`](../tools/make_firmware_manifest.py) is the
older layout for hosts that want an immutable version folder:

```text
releases/<version>/<board>/firmware.bin
```

It reads the same flags, copies the image into the version folder, hashes it,
and writes `manifest.json`, `latest.json` and `SHA256SUMS.txt`.

```powershell
pio run -e echoes-v1
python tools/make_firmware_manifest.py --env echoes-v1 --notes "Console firmware card"
```

A full release builds every release target first (the N4 dev target is included
so the catalog is complete, but it is UART-only):

```powershell
pio run -e echoes-v1 -e echoes-v1-n4 -e echoes-v2
python tools/make_firmware_manifest.py --notes "…"
```

The N4 merged image is optional and looked for at
`.pio/build/echoes-v1-n4/firmware-full.bin` or
`firmware-4mb-n4-full.bin`. A file that does not start with `0xE9` is ignored
with a warning; this catches an app-only file given the wrong name.

Use one layout at a time: both scripts write `latest.json`.

### 6.4 Publishing

The default manifest URL is a build flag in `platformio.ini`:

```text
https://pub-758fbb0c0c8d4b1aba2a21dd83aa909e.r2.dev/Echoes/latest.json
```

Publish the generated files to that R2 prefix (or change the flag and pass the
same prefix as `--base-url`). Upload the `.bin` files first and `latest.json`
last. The console also lets the user edit the URL; the value is stored in
`localStorage`, so a bench can point at a laptop without reflashing.

`r2.dev` is a development endpoint and is rate-limited. Move to an R2 custom
domain before the fleet grows; then update both `--base-url` and
`ECHOES_UPDATE_MANIFEST_URL`.

R2 bucket CORS for the console:

```json
[
  {
    "AllowedOrigins": ["*"],
    "AllowedMethods": ["GET", "HEAD"],
    "AllowedHeaders": ["*"],
    "ExposeHeaders": ["Content-Length"],
    "MaxAgeSeconds": 3600
  }
]
```

For a local test:

```powershell
python tools/collect_firmware.py --out releases
python tools/serve_firmware.py
# put the printed http://<laptop>:8099/latest.json in the console
```

`serve_firmware.py` adds `Access-Control-Allow-Origin: *`, which
`python -m http.server` does not. It is a bench tool; it has no auth.

### 6.5 Release checklist

1. Bump `ECHOES_BUILD_ID` (and `ECHOES_FW_VERSION` when the version changes) in
   `[env]` in `platformio.ini`.
2. Run `python tools/collect_firmware.py` (it builds the selected targets by
   default; add `--production-only` for the public catalog, or `--no-build` to
   export images already in `.pio/build`). Confirm each filename, `board` and
   `build`.
3. Upload the generated files to the R2 prefix; upload `latest.json` last.
4. Confirm every `file` listed in `latest.json` is actually uploaded; a subset
   release should be generated with `--env`, not published with dead links.
5. Test on a real V1 N8: stage, install, wait for `/api/info` to show the new
   build, then check the old build can be restored from `/firmware.bak` or UART.
6. Keep the previous `B<build>` files; do not overwrite a published build.
7. Check a wrong-board image is refused and a truncated upload leaves the old
   firmware running.

---

## 7. Safety and failure behaviour

| Event | What happens |
|---|---|
| Upload interrupted | `/firmware.part` is removed; an existing verified `/firmware.bin` and `/firmware.meta` stay in place |
| Wrong board | `stage` refuses the query and the image marker; boot refuses if the marker disagrees |
| Truncated image | `size` mismatch removes the file; a short `Update.writeStream` quarantines it |
| SHA mismatch | Stage rejects before metadata; apply rejects before arming; boot rejects before `Update.begin()` |
| Merged image | `0x20` app-descriptor check rejects it; it belongs at `0x0` over UART |
| Force recovery with wrong image | `/firmware.meta` is skipped, but the app-image check and board marker still refuse it |
| Power loss while armed | The inactive slot is incomplete; the bootloader still has the old active slot |
| Power loss after `Update.end()` | The new slot is bootable; `/firmware.bin` is already renamed |
| Bad image boots but portal never returns | Console times out after 90 s and tells the user to power-cycle / recover over UART |
| Reboot with only a staged image | Nothing happens; `/firmware.apply` is required |
| Old `/firmware.bad` | Ignored; preserved for inspection |

The updater keeps exactly one backup generation. There is no automatic rollback
UI: ESP32 Arduino does not enable bootloader rollback by default, and a rollback
button without a tested image would be worse than an honest recovery note.

### 7.1 Limits of this scaffold

- **No authentication.** Anyone on the LAN can stage, arm and reboot. That is the
  existing portal's model; it is not acceptable for a retail mask. The next step
  is a per-device token/PIN for mutating `/api/*` (see
  [`wifi-console-evaluation.md`](wifi-console-evaluation.md) §9).
- **SHA-256 is not a signature.** It catches corruption and a wrong file; it does
  not stop a malicious publisher or a LAN attacker who uploads a matching
  image/meta pair.
- **The browser trusts the manifest host.** A compromised host can offer a
  malicious image with a matching hash. Certificate validation protects the
  transport, not the publisher. A signed manifest is the eventual answer.
- **No delta updates.** Every install uploads the full ~2.2 MB app image.
- **Compiled, not yet hardware-tested.** All release envs compile, but only
  the V1 N8 flow is the target of the next bench pass; V2 has the
  same code and needs the same checks before it is release-ready.

---

## 8. The N4 dev target (4 MB) is still UART

`echoes-v1-n4` compiles with `-DECHOES_NO_OTA=1`; `ECHOES_OTA` is 0, so
`Update.h`, ArduinoOTA, `/api/stage-firmware`'s write path and
`/api/firmware/apply` are compiled out. `/api/info` reports `"ota": false`, and
the console disables **Provide .bin** and **Install update** with an explanation.
`/api/stage-firmware` returns `501 no_ota_slot`; `/api/firmware/apply` returns
`501`. The board is flashed over UART; see
[`four-mb-n4.md`](four-mb-n4.md).

This is deliberate: N4 is a development/debug SKU. Production is the 8 MB module
(N8 on V1, N8R2 on the V2 target).

If an N4 ever has to update without UART, the only realistic route is a
recovery/updater partition (a small `ota_0` updater that writes the `factory`
slot from the SD card), and it still needs a one-time UART migration. The
partition sketch, costs and risks are in
[`four-mb-n4.md`](four-mb-n4.md) §9; it is not implemented.

---

## 9. Test status

Done in this scaffold:

- `pio run -e echoes-v1` succeeds: flash 2,232,609 B (54.1 % of the 3.94 MB
  slot), RAM 83,740 B (25.6 %), IRAM 5,048 B free.
- `pio run -e echoes-v1-n4` succeeds: flash 2,213,073 B (53.6 % of the 3.875 MB
  slot), RAM 83,756 B (25.6 %), IRAM 5,048 B free.
- `pio run -e echoes-v1-n4-lite` and the `updater/` project both build; the
  shared page and image-marker changes did not break the 4 MB layout.
- `tools/collect_firmware.py --env echoes-v1 --env echoes-v1-n4` produced
  `Echoes_V1_N8_B65.bin` and `Echoes_V1_N4_B65.bin` with the expected board IDs,
  absolute R2 URLs and `SHA256SUMS.txt`. The N8 image contains
  `ECHOES_SD_BOARD=echoes-v1-n8`.
- `tools/make_firmware_manifest.py` still produces the versioned layout.
- Embedded page JavaScript passes `node --check`.
- `tools/serve_firmware.py` serves the release folder with CORS.

Still needed on hardware:

1. Stage a matching V1 N8 image from the console; confirm `/api/firmware` shows
   `ready: true` and `/firmware.meta` contains the device-computed SHA.
2. Press **Install update**; confirm the serial log shows `[SD-UPDATE]`, the board
   reboots once into the new build, and `/api/info` changes.
3. Repeat with a wrong-board image, a truncated upload, a corrupted SHA, a merged
   image, and a power cut during the stage/armed window.
4. Confirm the N4 dev target shows the UART-only message and never offers an install.
5. Measure stage upload time and heap on a phone at 2.4 GHz.
6. Check root browsing, Move, firmware-file deletion/cleanup, and Force recovery on N8.

---

## 10. Next steps

1. **Publish the build 65 release** to R2, configure bucket CORS, upload
   `latest.json` last, and confirm the console can read both the manifest and a
   `.bin` from `http://echoes.local`.
2. **Bench the flow** on the V1 N8 with a real SD card and a real browser. The
   compile is not a substitute for the power-cut tests.
3. **Add a device token/PIN** before any retail unit. The firmware card makes
   remote bricking easier, so the trust boundary has to move with it.
4. **Sign the manifest** (or pin a public key) when there is a release key. SHA-256
   alone is integrity, not provenance.
5. **Add a staged-image discard button** if users need a one-click clear; the root
   SD browser can already delete the firmware files from the console.
6. **Consider a device-side check** only if the console must work from a browser
   with no internet. That costs TLS RAM and a CA store; it is not needed for the
   current product.
