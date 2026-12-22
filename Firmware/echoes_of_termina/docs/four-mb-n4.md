# Echoes V1 on a 4 MB (N4) module

> **Status:** current · verified 2026-12-01 · owner firmware

> **2026-12-14 LITE update:** the original single-slot `echoes-v1-n4` dev target
> in this note is still UART-only. The **N4 LITE** field variant
> (`echoes-v1-n4-lite`) adds a 512 KiB SD updater in `ota_1` and a console/card
> update path; see §10. Statements below about
> “no SD update” and “not implemented” describe the original dev target.

Status: **two N4 targets.** `echoes-v1-n4` is the development-only target that
debugs the single N4 bench device and exercises test functions; it is updated
over UART only. `echoes-v1-n4-lite` is the field variant for the N4 modules in
stock: no network OTA, console/card staging and a 512 KiB SD updater (§10). The
8 MB N8R2 production module keeps the dual-slot OTA path.

The low-budget Echoes V1 replaces the 8 MB module with an **N4** part — 4 MB of
flash, no PSRAM. This note records why the current firmware does not fit a 4 MB
dual-slot OTA table, what the `echoes-v1-n4` target does instead, and how to
flash it.

---

## 1. What "N4" actually changes

| | ESP32-WROOM-32 N8 (today) | ESP32-WROOM-32 N4 (low budget) |
|---|---|---|
| Flash | 8 MB | **4 MB** |
| PSRAM | 2 MB (module-dependent) | none |
| Internal RAM | 320 KB | 320 KB (same) |
| Pinout used by Echoes V1 | GPIO16/17/18 I2S | identical |

The PSRAM difference costs nothing on this board: `src/shared/pinout.h` already
sets `PINOUT_PSRAM_AVAILABLE 0` for Echoes V1 because the MAX98357A sits on
GPIO16/17 — the pins the module's PSRAM chip uses for CS/CLK — and
`testSPIRAM()` in `src/components/ESP32/setup.h` deliberately keeps the external
heap off. V1 has always run without PSRAM, so the N4 module is a drop-in on the
same PCB and the same pin map. **Only the flash budget changes.**

Module ordering codes: `ESP32-WROOM-32U-N4` if the board keeps the U.FL antenna
connector (the current BOM line is `ESP32-WROOM-32U-N8`), or
`ESP32-WROOM-32E-N4` for the cheaper PCB-antenna part if the RF layout allows it.

---

## 2. Does the current firmware fit? No — not with dual-slot OTA

Measured app images (platform `espressif32 @6.12.0`, Arduino core 3.20017):

| Image | Bytes | MiB |
|---|---|---|
| `v0.8.0-pre` release, `echoes-v1` | 2,178,752 | 2.078 |
| `echoes-v1` rebuilt 2026-11-25 | 2,178,784 | 2.078 |
| `echoes-v1-n4` rebuilt 2026-11-25 (clock/alarm/standby) | **2,185,584** | **2.084** |
| `echoes-v1-n4` rebuilt 2026-11-26 (build 19) | **2,213,553** | **2.111** |
| `echoes-v1-n4` rebuilt 2026-11-26 (build 20) | **2,241,088** | **2.137** |

A 4 MB chip is 4,194,304 bytes. A dual-slot table needs the 64 KB system area,
two equal app slots and (ideally) a 64 KB coredump:

| Layout | Per-slot size | Image fits? |
|---|---|---|
| dual slot + coredump (`0x1F0000`) | 2,031,616 B (1.94 MiB) | no — short by 209,472 B |
| dual slot, coredump dropped (`0x1F8000`) | 2,064,384 B (1.97 MiB) | no — short by 176,704 B |
| **single `factory` slot, coredump dropped (`0x3F0000`)** | **4,128,768 B (3.94 MiB)** | **yes — ~1.9 MB spare** |

Two things follow:

1. Even after compiling out the OTA code itself the build-20 image is 2,241,088 B
   — still 209,472 B too big for the tighter dual-slot table (176,704 B without
   the coredump). Keeping OTA would mean cutting real features (~180–210 KB)
   **and** shipping with essentially zero headroom, so the next feature would
   break the build again.
2. With one slot there is 1.74 MiB of headroom, which is the point of the
   low-budget board: the same firmware as the 8 MB board, minus the update paths
   that need a second slot.

**Decision: one app partition, no OTA.** This is the trade-off the earlier note
pointed at. It is acceptable because the N4 board is a development/debug unit:
every firmware change there is a bench UART flash, and no production unit
depends on a Wi-Fi update path. The N8R2 production board is unchanged
and keeps `ArduinoOTA`, `/api/stage-firmware` and the staged/armed
`/firmware.bin` path.

Build 20's console makes the split visible: `/api/info` reports `"ota": false`
for this target, the **Firmware** card disables **Provide .bin** and **Install
update**, and `/api/firmware/apply` returns `501 no_ota_slot`. See
[`firmware-update.md`](firmware-update.md).

---

## 3. The partition table

`partitions_4mb.csv`:

```
nvs,      data, nvs,      0x9000,   0x5000,
factory,  app,  factory,  0x10000,  0x3F0000,
```

- No `otadata`, no `ota_0`/`ota_1`: the bootloader always boots `factory`.
  `esp_ota_get_next_update_partition()` returns NULL, which is exactly why the
  firmware-side update paths are compiled out rather than left to fail.
- No coredump partition (2026-11-29): the application never reads one, the N4 is
  the bench/debug unit, and a panic still prints to UART. The 64 KB goes to
  `factory` and the table stops overlapping. The 1 KB coredump stack remains in
  the precompiled framework, so this is a flash saving, not a heap one.
- No SPIFFS/LittleFS: the web UI is an embedded string, Wi-Fi credentials live in
  NVS and media lives on the SD card — same as the 8 MB table.
- NVS stays at `0x9000` / `0x5000` (20 KB), the same as the 8 MB and 16 MB
  tables, so stored settings and credentials keep working across the swap.

---

## 4. What the 4 MB build disables

`-DECHOES_NO_OTA=1` (set by the `echoes-v1-n4` environment) defines
`ECHOES_OTA 0` in `src/shared/dependencies.h`, which:

| Path | 8 MB / 16 MB build | 4 MB build |
|---|---|---|
| ArduinoOTA (`espota`, port 3232) | on | not compiled; `[OTA] Disabled — single app partition (4 MB flash build)` |
| `POST /api/stage-firmware` | writes `/firmware.bin` | answers **501**, writes nothing |
| `/firmware.bin` on the card at boot | applied, reboots | reported once, renamed `/firmware.bad` |
| `POST /api/reboot` | still reboots | still reboots (message says the image is ignored) |

Everything else is unchanged: Wi-Fi portal and mDNS (`echoes.local`), FTP server,
Bluetooth A2DP, SD playback, `.echoes` lightshows, LEDs, buttons and audio cues.
The only lost capability is updating without a cable.

**Consequence:** every future firmware change on an N4 board needs the UART.
Budget for a pogo/programming header or keep the SD-card door accessible —
flashing is now a bench operation, not a portal upload.

---

## 5. What changed in the tree

| File | Change |
|---|---|
| `boards/esp32-n4.json` | new board: 4 MB flash, no PSRAM flags, `maximum_size` 4 MB |
| `partitions_4mb.csv` | single `factory` app slot at `0x3F0000`; no coredump (2026-11-29) |
| `platformio.ini` | new `[env:echoes-v1-n4]` (`esp32-n4`, 4 MB table, `-DECHOES_NO_OTA=1`, esptool @460800) |
| `src/shared/dependencies.h` | `ECHOES_OTA` switch; `Update.h` and `ArduinoOTA.h` only included when OTA exists |
| `src/components/ESP32/features/update_firmware_ota.h` | OTA body under `ECHOES_OTA`; no-OTA stubs (`ota_running()` false, one-line log) |
| `src/components/SDCARD/setup.h` | `updatefromSD()` refuses and renames the image instead of failing inside `Update.begin()` |
| `src/services/wifi_portal.h` | staging endpoint answers 501, reboot message adjusted |
| `src/main.cpp` | OTA pump compiled out; comments point here |

---

## 6. Build

```powershell
cd Firmware\echoes_of_termina
pio run -e echoes-v1-n4
```

Output: `.pio/build/echoes-v1-n4/`. The size check reports
`Flash: 55.0% (used 2,234,505 bytes from 4,063,232 bytes)`; the app image itself
(`firmware.bin`) is 2,241,088 bytes once the segment headers are added.

Ready-to-flash artifacts at the project root:

| File | Use |
|---|---|
| `firmware-4mb-n4-full.bin` | **merged image, write at `0x0`** — bootloader + partition table + app |
| `firmware-4mb-n4.bin` | app image only, write at `0x10000` when the 4 MB table is already in place |

---

## 7. Flashing

### Option A — PlatformIO over UART

```powershell
pio run -e echoes-v1-n4 -t upload --upload-port COM7
```

PlatformIO asks esptool for the merged image and writes bootloader, partition
table and app in one session. 460800 baud is set in the environment because
921600 is not reliable on every CH340/FTDI adapter.

### Option B — esptool directly

```powershell
python -m esptool --chip esp32 --port COM7 -b 460800 write_flash 0x0 firmware-4mb-n4-full.bin
```

Add `--erase-all` for a clean slate (this also clears NVS: Wi-Fi credentials,
volume, mode and LED settings). Without it, NVS at `0x9000` is preserved and the
board rejoins the saved network on first boot.

### COM7 on the bench

COM7 is `\Device\VCP0` (a USB-serial VCP port). Two distinct failures happen here:

**"Could not open COM7, the port is busy" / `PermissionError(13, 'Access is denied.')`**
— the port exists but another process holds it. The usual holder is the serial
monitor that was printing the boot log: VSCode's built-in **Serial Monitor** keeps
the handle open even while its panel is hidden, and so does a PlatformIO
**Monitor** task (`pio device monitor`). Close both (Serial Monitor → *Stop
Monitoring*, and stop the Monitor terminal), then retry. If nothing appears to own
it, unplug and replug the USB cable — a VCP handle left by a crashed monitor
survives until the device is re-enumerated.

**"No serial data received" / "Failed to connect"** — the port opened, but esptool
could not sync. On this FT232 the DTR/RTS lines are not wired to EN/GPIO0
(`platformio.ini`, `[env:echoes-v1]`), so esptool's reset sequence does nothing and
the chip keeps running the app. Put it in download mode by hand: hold **BOOT**
(GPIO0), tap **EN**/RST once, release **BOOT**. Then skip esptool's reset phase:

```powershell
python -m esptool --chip esp32 --port COM7 -b 460800 --before no_reset --after no_reset write_flash 0x0 firmware-4mb-n4-full.bin
```

Because `--after no_reset` also skips the reset *after* flashing, tap **EN** once
when esptool finishes so the new image boots. The alternative is the USB-serial
adapter on PORT1, where DTR/RTS are wired and the normal PlatformIO command works
end to end.

### Verify the boot log

```
[PINOUT] Echoes V1 — PSRAM disabled
[HEAP] spiram free 0 KB of 0 KB | psramFound=0 psramSize=0 KB
[OTA] Disabled — single app partition (4 MB flash build)
[SD CARD] SETUP FINISHED!
[WIFI] ---- WiFi Mode ----
[PORTAL] Started at http://echoes.local (or http://<ip>/)
```

`psramFound=0` is expected on N4 (and was already the case on V1 with PSRAM
disabled in software). `[OTA] Ready on port 3232` must **not** appear.

---

## 8. Bench note from the current device

The log that came with the request shows `Brownout detector was triggered` right
after `[WIFI] ---- WiFi Mode ----`, then a clean reboot that connects normally.
That is a supply problem, not a flash problem: the radio's transmit bursts pull
the 3.3 V rail down. On a low-budget board check, in this order:

1. the USB supply / cable (a weak port or a long thin cable is the usual cause),
2. the 3.3 V regulator and its bulk capacitance (the design has 2×220 µF polymer
   plus 100 nF; a cheaper BOM must not drop below that),
3. the battery/charger path if it browns out on battery too.

It is worth fixing before shipping: a brownout during Wi-Fi association looks
exactly like a firmware crash to the user.

---

## 9. Can the N4 update without UART?

**Not with the original single-slot dev layout; yes for the LITE variant in §10.**
`Update` needs an inactive app
partition to write; the N4 has one running `factory` partition and no `otadata` /
`ota_0`. You cannot erase and rewrite the partition the CPU is executing from, and
the ESP32 ROM bootloader cannot boot an image from the SD card. The USB-C port is
charging-only; the UART is on `PORT1`.

The current image is **2,241,088 B**. A 4 MB dual-slot table gives
2,031,616 B per slot with a coredump (2,064,384 B without), so the image is
**209,472 B / 176,704 B too large**. Compression or delta updates do not remove
the need for an inactive slot.

The only non-UART route that preserves the current feature set is a
**recovery/updater partition**, and it is not implemented:

```text
nvs,      data, nvs,      0x9000,   0x5000,
otadata,  data, ota,      0xE000,   0x2000,
factory,  app,  factory,  0x10000,  0x280000,   # 2.5 MB main app
ota_0,    app,  ota_0,    0x290000, 0x150000,   # 1.3125 MB updater
coredump, data, coredump, 0x3E0000, 0x10000,
```

How it would work:

1. The main app stages the new image to `/firmware.bin` on the SD card (it does
   not write flash), writes an update-request marker, calls
   `esp_ota_set_boot_partition(ota_0)`, and reboots.
2. The small updater app runs from `ota_0`. It has no Wi-Fi, Bluetooth, audio or
   LED code; it reads the staged image, verifies board/size/SHA, writes the
   `factory` partition, sets the boot partition back to `factory`, and reboots.
3. If the updater fails, it can retry from the card; UART remains the recovery
   path. The one-time migration to the new bootloader/partition table/both apps
   is still a UART flash.

This costs a second firmware, a new partition table, a merged factory image,
bootloader/`otadata` handling and serious power-loss testing. The main app would
have ~380 KB of factory headroom, and the updater must fit 1.3125 MB. It is
a **1–2 week spike**, not a small feature.

In rising order of cost:

1. **Keep UART for N4** — the current decision. N4 is development-only; a bench
   flash over UART is acceptable.
2. **Recovery/updater partition** — the only in-field Wi-Fi/SD path, with the
   one-time UART migration and risks above.
3. **Shrink the image by ~180–210 KB** and use the `0x1F0000` dual-slot table
   with a 64 KB coredump. Possible cuts: Bluetooth, web radio/TLS, the embedded
   portal page, lightshows/animations. That buys a build with ~0 headroom — every
   later feature has to pay for itself again.
4. **Use an N8 module** — same PCB, 8 MB, existing dual-slot OTA. This is the
   clean product fix if N4 units must be updated in the field.
5. **Move to N16** (add an `esp32-N16` environment; `boards/esp32-n16.json`
   exists) and keep the 16 MB dual-slot table.

**Recommendation:** keep N4 on UART while it is a development/bench board. If a
field unit must update without a cable, change the module to N8/N16; only fund
the recovery/updater partition if N4 becomes a shipping SKU and the cost is
accepted. The console already reports `"ota": false` for N4 and refuses to stage
or install over Wi-Fi.

---

## 10. N4 LITE — SD updater (implemented 2026-12-14)

**Status:** compiles and size-checks; **not yet bench-tested**. This is the
field-lite target for the N4 modules already in stock. It is deliberately not a
field-proof release: updates can be staged to the SD card from the console or
prepared by hand, but there is no authentication or signed manifest, and
changing the updater itself still needs UART.

### Layout

`partitions_4mb_lite.csv` uses two unequal OTA slots with **no network OTA**:

```csv
nvs,      data, nvs,     0x9000,   0x5000,
otadata,  data, ota,     0xE000,   0x2000,
ota_0,    app,  ota_0,   0x10000,  0x370000,   # main app, 3.4375 MiB
ota_1,    app,  ota_1,   0x380000, 0x80000,    # SD updater, 512 KiB
```

The main app is in `ota_0`, not `factory`. Arduino's generated `boot_app0.bin`
selects `ota_0`, so a normal PlatformIO upload of the main target (0x10000)
lands on the main app and boots it. The main app asks for an update by selecting
`ota_1` and rebooting; the updater runs from `ota_1` and uses the usual
`Update` library to write the inactive `ota_0`. `Update.end()` validates the
new image and selects `ota_0` for the next boot.

Measured 2026-12-15 (PlatformIO/espressif32 6.12.0, Arduino 3.20017, with
`STRESS_TEST=1` as the current LITE environment sets it):

- main app image: 2,232,432 B; 1,372,048 B (~1.31 MiB) free in `ota_0`;
- updater image: 364,320 B; 159,968 B free in `ota_1` (the updater build has a
  `board_build.app_partition_name = ota_1` size check);
- main IRAM free: 5,048 B; main RAM used: 84,060 B.

Since build 66 `STRESS_TEST=1` is set for every environment (2026-12-22), so the
Power bench card ships in the field image too.

### Build and initial UART install

Run from `Firmware/echoes_of_termina`:

```powershell
pio run -e echoes-v1-n4-lite
pio run -e echoes-v1-n4-lite -t upload --upload-port COM7

cd updater
pio run -e echoes-n4-lite-updater
pio run -e echoes-n4-lite-updater -t upload --upload-port COM7
```

Flash the **main first, then the updater**. Both uploads write the same
bootloader, partition table and `boot_app0.bin`; the final `boot_app0.bin`
selects `ota_0` (the main app). The updater uploader is configured for
`0x380000`, not the normal 0x10000 app offset.

The usual COM-port caveats from §7 apply. In particular, on the FT232 bench
adapter with DTR/RTS not wired to EN/GPIO0, use the manual BOOT/EN sequence and
`--before no_reset --after no_reset` esptool commands from §7.

The app prints `[FW] board=echoes-v1-n4-lite fw=... build=... layout=4mb-lite`
immediately after the Void Setup banner. Check the bootloader table too: it must
list `nvs 0x9000`, `otadata 0xE000`, `ota_0 0x10000` and `ota_1 0x380000`, and
load the app from `0x10000`. An app loaded from `0x100000` under an AT-style
table (with `at_customize`) is an older image, not this build.

### Updating from the console

The main app has the staging/apply code enabled, but **Install update** only writes
`/firmware.apply`; the flash write stays in the `ota_1` updater.

1. Open `/control` → **Updates**.
2. **Provide .bin…** (or **Check for updates** → **Download & stage**) writes
   `/firmware.bin` and `/firmware.meta` to the SD card.
3. **Install update** verifies the metadata and writes `/firmware.apply`, then
   reboots. The main app hands off to the updater; the updater validates the
   image and writes `ota_0`.
4. **Force recovery** is available whenever `/firmware.bin` is present, even
   without a valid `/firmware.meta`. It writes `/firmware.force` and reboots.
   This skips the metadata checks; the boot path still requires an app-only
   image, the size fit and the board marker. `POST /api/firmware/force` works on
   every staging board; the console shows the same button on N8/V2.

### Updating from the card

1. Build the main target: `pio run -e echoes-v1-n4-lite`.
2. Copy `.pio/build/echoes-v1-n4-lite/firmware.bin` to the **root** of the SD
   card as `/firmware.bin`. This is the app-only image, not a merged bootloader
   image.
3. Create an empty file `/firmware.force` at the card root.
4. Power-cycle the board.

The main app sees `/firmware.bin` + `/firmware.force`, clears the LED strip,
selects `ota_1`, holds the power latch through reset and reboots. The updater
then validates the image and writes `ota_0`. On success it removes the markers,
renames the image to `/firmware.bak` and reboots into the new main app.

`/firmware.force` bypasses the metadata sidecar (board/size/SHA). It can be
written by the console's **Force recovery** button or placed on the card by
hand. The updater still requires an app-only ESP image that fits `ota_0`, and it
requires the image to contain the compiled board marker
(`ECHOES_SD_BOARD=echoes-v1-n4-lite`). A `/firmware.meta` + `/firmware.apply`
pair is also accepted when no force marker is present; that path additionally
checks the board ID, byte count and SHA-256.

Failure behaviour:

- invalid image, metadata or board marker **before** the erase → image moved to
  `/firmware.bad`, markers removed, old `ota_0` main boots;
- SD read/`Update` failure after the erase → board stays in `ota_1`; power-cycle
  to retry from the still-present card image. UART is the recovery path.

### Console and API

`/api/info` reports `"ota": false` and `"sd_update": true` for LITE, with
`"partition": "4mb-lite"`. The Firmware card enables **Provide .bin**,
**Install update** and **Force recovery**; the first two use the same
`/api/stage-firmware` and `/api/firmware/apply` flow as the OTA boards, while
force uses `POST /api/firmware/force`, which every staging board now has. The release/manifest tooling
tags this board with `install: ["stage"]` and `sd_update: true`; it does not yet
package the updater or an initial-flash image.

### Porting notes

The updater is a separate PlatformIO project at
`Firmware/echoes_of_termina/updater/`. Its V1 pin assumptions are overridable
compile-time macros (`ECHOES_LITE_LATCH_PIN`, `ECHOES_LITE_SD_CLK`,
`ECHOES_LITE_SD_CMD`, `ECHOES_LITE_SD_D0`). Another product needs its own board
ID, partition table and updater environment; the image/metadata helpers come
from the shared `src/shared/firmware_image.h`.

### Bench checklist

1. Flash main, then updater, over UART; confirm the main boot log appears and
   `/api/info` reports the LITE board ID, `sd_update: true`, `ota: false`.
2. Upload a matching image from `/control` with **Provide .bin**; confirm
   `/api/firmware` shows it ready, then **Install update** and confirm the
   `[SD-UPDATE] LITE` hand-off, the `[N4-UPDATER]` log and the new build.
3. Put `/firmware.bin` on the card without metadata and press **Force recovery**;
   confirm `.force` is written and the updater applies the image.
4. Try a wrong-board image (force path), a truncated image, a missing card, and a
   bad metadata/SHA image; each must leave the old main bootable.
5. Cut power during the `ota_0` write; verify the next boot re-enters `ota_1`
   and retries, then complete over UART if the card is gone.
