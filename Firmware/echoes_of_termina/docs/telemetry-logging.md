# Telemetry and timestamped logs — roadmap

> **Status:** historical · verified 2026-12-09 · owner firmware

Status: **implemented through phase 6** (build 19). Phases 1–2 are verified on
hardware; phases 3–6 still need the runtime pass (30 min idle, a mode switch, a
playback, a staged update, then a soak). The earlier "design only" status is
superseded.
Scope: serial log timestamps + an opt-in SD telemetry log (`/Echoes/logs/…`),
modelled on `EquipaHA_S3/src/utilities/save_to_sd.h` but adapted to this firmware
(clock NVS, power saving, the `Serial.*` call sweep, 4 MB / N4 target).

Progress: **phases 1–6 implemented.** Phase 3 adds the requested events; phase 4
adds the diagnostic set; phase 5 converted every remaining `Serial.*` call, so
`Serial.` now appears only in `log_serial.h`; phase 6 added
`Tools/Bench/telemetry_summary.py`, recorded the image sizes and finished this contract.
`tools/check_iram.py` guards the IRAM budget on every link.

Resolved decisions: **D1** ISO dates, **D2** `/Echoes/logs`, **D3** explicit
wrappers (no `#define Serial`), **D4** serial timestamps never gated, **D5**
16 MB reporting threshold — over-budget allowed, no deletion, trimming deferred,
**D6** no SSID/MAC/full paths.

---

## 1. What already exists (and what we can lean on)

| Piece | Where | Relevance |
|---|---|---|
| Time source (NTP + manual, persisted epoch) | `services/wifi_portal.h:2453-3033` | `clock_source` (`NONE/MANUAL/NTP`), `clock_synced`, `_clock_epoch_valid()`, `ECHOES_TZ`. **This is the only trustworthy time source** — no RTC, no `strftime` (IRAM budget). |
| Clock plumbing in setup | `main.cpp:16` `clock_begin()` before anything logs | TZ is set and a persisted epoch is restored *before* SD, WiFi, I2S. |
| SD mount + `sdcard` flag | `components/SDCARD/setup.h` | Mounted at `main.cpp:76`, i.e. **after** the first ~40 serial lines. |
| `appendFile()` | `components/SDCARD/features/sdcardFunctions.h:111` | Prints two debug lines per call → **not usable** by telemetry. |
| Power states | `services/power_saving.h` | idle-begin (5 min), light sleep (30 min), wake cause. |
| Mode changes | `services/mode_manager.h` | `switch_mode()`, `load_mode()`, BT/WiFi setup. |
| Battery ADC | `services/readings.h`, `components/ESP32/setup.h:73` | `adc_input` (GPIO36, rail, ×4 divider) sampled every 60 s. `adc_cell` (GPIO39) exists on one pinout but is unused. |
| Console + NVS + JSON patterns | `services/wifi_portal.h` (cards, `_portal_leds`, `internal_storage`) | Template for the enable toggle and the log summary. |
| Reset/wake reason | not read anywhere yet | `esp_reset_reason()`, `esp_sleep_get_wakeup_cause()`. |
| Serial logging | 282 `Serial.print*`/`write` calls in 20 files | `wifi_portal.h` 82, `sdcardFunctions.h` 37, `SDCARD/setup.h` 26, `controls.h` 24, `update_firmware_ota.h` 14, … |

There is no telemetry, no reset-reason read and no log directory today.

---

## 2. Constraints that shape the design

1. **IRAM is the scarce resource; flash is not.** Measured on `echoes-v1`
   (2026-11-25): `.iram0.vectors` 1,027 B + `.iram0.text` 129,663 B = **130,691 of
   131,072 B — 381 bytes free (99.7% full)**. V1 has since moved to the no-PSRAM
   `esp32-n8` board profile and at build 19 measures **5,128 B free**; `echoes-v2`
   builds with `esp32-n8r2` and measures **340 B free**.
   That is why `_clock_json()` documents `strftime`
   as a 2.8 KB IRAM cost that breaks the link: with only 340 B of headroom, any new
   `IRAM_ATTR`, ISR-side logging or cache-disabled routine fails the build. The
   log layer itself costs **0 IRAM bytes** (functions and format strings live in
   flash/DROM) and ~2 KB of flash.
   Flash: 2.22 MB of the 4.13 MB slot (53.9%), 1.84 MB free on N4.
   Static DRAM: 76,388 B (23.3%). **Heap is the real runtime budget**: 182 KB free
   before WiFi, 89–93 KB at idle with the portal up (captured boot, 2026-11-25).
2. **Time is often absent.** SD mounts ~1 s before the console exists, NTP may
   take 10–60 s, and in **Bluetooth mode NTP never runs at all** — the clock is
   whatever NVS restored (stale by the powered-off time). A log line written
   before the first fix must not be lost, and a stale restored clock must be
   marked, not trusted.
3. **SD contention.** Writes during `audio_is_playing()` / `is_lightshow_playing()`
   / `ftp_client_active` risk decoder underruns on a 1-bit 20 MHz bus. Writes must
   be batched and deferred, not one open/close per event.
4. **Light sleep may not preserve the SD card.** `docs/power-saving.md:114` lists
   this as an open question on this board: "SD card and RMT are not re-initialized
   after light sleep." Telemetry must survive a failed append and re-probe.
5. **Privacy.** This is a consumer speaker. Filenames, SSIDs and IPs say things
   about the owner. Default off (as requested), and the default field set should
   avoid content/identity unless the user opts into "verbose".
6. **Opt-out by default.** No NVS key = disabled. Disabled must cost no SD I/O,
   no queue, and (ideally) no RAM.
7. **4 MB/N4 build** compiles out OTA; telemetry must not reintroduce an `Update.h`
   dependency or grow the image past the slot.

### 2.1 IRAM breakdown (measured 2026-11-25, `echoes-v1`)

`iram0_0_seg` is 128 KB (131,072 B); before the V1 board split the image used
**130,691 B — 381 B free**. Attributed from `firmware.map` (128,777 B accounted,
the rest alignment):

| Library | IRAM | Contents |
|---|---:|---|
| `libbtdm_app.a` | 30.2 KB | Bluetooth Classic controller (A2DP) |
| `libfreertos.a` | 15.9 KB | `tasks.c` 7.6, `queue.c` 3.5, vectors 1.2 |
| `libesp_hw_support.a` | 13.2 KB | PSRAM 4.4, RTC clock 2.4, sleep 2.0, flash/MMU |
| `libc.a` | 11.1 KB | `mktime` 1.5, `tzset_r` 1.0, `localtime_r` 0.6, `gmtime_r` 0.5, stdio ~2.6 |
| `libspi_flash.a` | 9.0 KB | cache-disabled flash access |
| `libphy.a` | 8.7 KB | radio calibration |
| `libhal.a` | 6.5 KB | SPI/flash/WDT IRAM HAL |
| `libheap.a` | 4.5 KB | TLSF |
| `libesp_system.a` | 4.0 KB | |
| `libesp_ringbuf.a` | 3.7 KB | ISR-safe ring buffer (WiFi/BT) |
| `libdriver.a` | 3.5 KB | RMT 1.5 (NeoPixel), I2C 1.1 |
| `libcoexist.a` | 2.9 KB | WiFi/BT coexistence |
| **project code** | **3 B** | no `IRAM_ATTR` anywhere in `src/` — the log layer is flash-only |

Reduction levers, in payoff order — **none is needed for phase 2, which costs 0 IRAM**:

| Lever | Frees | Cost / risk |
|---|---:|---|
| Replace `mktime` + `localtime_r` + `tzset` with fixed-offset arithmetic (`ECHOES_TZ` has no DST) | ~4.0 KB | touches alarm scheduling and clock display; loses generic POSIX TZ overrides |
| No-PSRAM board profile on boards that cannot use it | 4.8 KB | **done for V1** (`boards/esp32-n8.json`, 2026-11-26); V2 keeps PSRAM |
| Drop the PSRAM-cache libc duplication (`sections.ld`, no-PSRAM builds only) | ~11.4 KB | not done; needs a project-local linker-script override and an OTA + SD soak |
| Drop Bluetooth (WiFi-only SKU) | ~35 KB | product decision — removes A2DP |
| `CONFIG_FREERTOS_PLACE_FUNCTIONS_INTO_FLASH`, coexist off | ~10 KB | requires rebuilding the IDF/Arduino libs from source, not the prebuilt ones |
| ESP32-S3 | — | different chip (512 KB SRAM, far larger IRAM) |

**Build 19 (2026-11-26):** N4/N16/V1 measure **5,128 B free**, the 8 MB V2
**340 B**. The 4,788 B difference is the PSRAM init object, pulled in by
`-DBOARD_HAS_PSRAM` in `boards/esp32-n8r2.json`. Echoes V1 builds with
`boards/esp32-n8.json` (8 MB flash, no PSRAM flags); V2 keeps `esp32-n8r2`
because its N8R2 target uses PSRAM. It therefore stays at **340 B free** until a
bigger lever is taken.

**Guard:** `tools/check_iram.py`, wired as a post-link `extra_scripts` hook, prints
the free IRAM after every link, warns below 1 KB, fails below 128 B, and fails open
if it cannot parse the ELF — it must never break a build.

---

## 3. Design

### 3.1 Two independent layers

```
  any project code
        │
        ├── logf("[POWER]", "idle %us", s)      ← serial layer  (services/log_serial.h)
        │      → Serial: "[12:34:56.789] [POWER] idle 300s"
        │
        └── telemetry_event(TELEM_VOLT, "mv=4021,pct=87")
               → RAM ring buffer → batched append to /Echoes/logs/2026-11-25.txt
```

- **Serial layer** changes only *where a line is printed*, never what it says.
- **Telemetry layer** is a separate, opt-in, event-based sink. It must be usable
  from modules that never print (e.g. a future battery task).
- Both share one clock accessor so a log line and a telemetry line never disagree.

### 3.2 Serial format

Requested: `[hh:mm:ss] [TASK] Log message`. Proposed:

```
[12:34:56.789] [POWER] light sleep (idle 1800 s), heap 118 KB
[+000012.345] [SD] SETUP STARTED!            ← clock not valid yet: uptime, not wall time
```

- **Milliseconds** are worth the 4 extra chars: the project's bugs so far are
  timing bugs (I2S underruns, button debounce, NTP settle).
- **Uptime fallback** instead of `--:--:--`: early-boot lines stay orderable and
  obviously pre-clock. `--:--:--` looks like a broken clock.
- Time is **local** (`ECHOES_TZ`), matching the console's clock card. The date is
  not repeated on serial (a day-long session is rare); it is in the file name.
- The stamp is formatted per line (`time()` + `localtime_r` + one `snprintf`) into
  a stack buffer — **no shared cache**. Three contexts log (loop, audio/A2DP
  callbacks, WiFi/HTTP) and a cache would need a lock to stay un-torn; the cost is
  a few microseconds at ~1 line/s. When the clock is invalid the stamp is pure
  uptime and the `time()`/`localtime_r` calls are skipped.
- After an NTP fix or a manual set, emit one line:
  `[12:34:56.789] [CLOCK] time source -> ntp (was +000612.111)` so a reader can
  see the jump in the serial stream.

**Application to the 282 call sites (D3 = explicit wrappers).**

`services/log_serial.h` provides:

```c
#define logf(tag, ...)  log_writef(tag, __VA_ARGS__)   // "[time] [tag] text"  (new code)
#define logln(tag, msg) log_writeln(tag, msg)
#define LOG(fmt, ...)   log_writef(nullptr, fmt, ...)   // "[time] <fmt…>"      (sweep)
#define log_raw(...)    Serial.printf(__VA_ARGS__)      // no prefix: \r progress, dumps
```

Almost every existing line already carries its tag inside the format string
(`"[POWER] idle 5 min …"`), so the sweep needs no per-line judgement: a regex
`Serial.printf(` → `LOG(` and `Serial.println(` → `LOG(` keeps the text and adds
only the timestamp. `logf(tag, …)` is for new code. That turns the bulk conversion
into one scripted, reviewable commit instead of 282 hand edits.

Pass 1 still converts the boot/power/network path by hand (~70 sites in
`main.cpp`, `ESP32/setup.h`, `SDCARD/setup.h`, `power_saving.h`,
`mode_manager.h`, `wifi_settings.h`, `readings.h`) because that is what users and
support engineers actually look at, and it sets the convention. Pass 2 is the
scripted sweep. End state: `Serial.` is not used outside `log_serial.h` **by
convention** — a review note, not a build failure. Deliberately no lint gate
(D5 scope): the firmware is small, the rule is documented here, and a hard check
would cost more than it catches.

Compile-time gating: with `-DECHOES_LOG_LEVEL=0` the macros expand to nothing, so
a release image can drop lines without touching call sites.

### 3.2a Why not a `#define Serial` shim (D3)

The shim is tempting — one macro, all 282 sites timestamped at once — but it is a
preprocessor rename of an identifier that third-party headers in this project also
use. Three concrete cases, verified in `.pio/libdeps/echoes-v1`:

| Header | Line | Consequence of `#define Serial echo_serial` |
|---|---|---|
| `WiFiManager/WiFiManager.h` | 815 `Print& _debugPort = Serial;` | Becomes `Print& _debugPort = echo_serial;`. Only compiles if the wrapper derives from `Print`, otherwise the error lands **inside WiFiManager**, not in our code. WiFiManager is instantiated by `setup_WIFI()`, so this is a live blocker, not a hypothetical. |
| `SimpleFTPServer/FtpServerKey.h` | 25 `#define DEBUG_PRINTER Serial` | The library's own alias then points at our wrapper. It requires a `Print`-compatible API and drags the wrapper into FTP code paths we do not control. |
| `Adafruit BusIO/Adafruit_BusIO_Register.h` | 81 `void print(Stream *s = &Serial);` | The default argument needs a `Stream*`; a `Print`-derived wrapper fails at **header parse time**. Latent today (the OLED is not included yet), live the day someone wires the display. |

So "one macro" is really "reimplement enough of `HardwareSerial`/`Stream` that
third-party headers still compile", and every mistake surfaces in someone else's
file. The remaining costs are worse than the saved edits:

1. **Prefix injection must live in `write()`.** Then every byte passes through a
   line-start state machine: `Serial.write(const uint8_t*, n)` raw dumps
   (`sdcardFunctions.h` prints file bytes) would get timestamps injected inside
   binary/text payloads, and a bug corrupts output silently instead of failing
   to compile.
2. **No atomicy guarantee.** A `Print`-derived shim writes the prefix as one call
   and the body as another; the audio/A2DP task can interleave a line between
   them. Wrappers build the whole line in one buffer and write it in one call.
3. **It does not deliver the tag half of the goal.** `[TASK]` still requires
   touching lines, so the sweep happens anyway — and then some lines go through
   the layer and some do not, with no way to tell from the source.
4. **Release gating disappears.** A macro on `Serial` cannot be compiled out
   selectively (`warnings only`, `TELEMETRY=0`); wrappers can.
5. **Debuggability.** Every future library update that introduces `Serial` in a
   header can break the build in a file we do not own. The wrapper approach fails
   at *our* call site with *our* line number.

The bulk of the conversion is mechanical (one scripted commit, reviewable in
minutes) and buys per-line tags, levels and gating. That is why D3 is wrappers.

### 3.3 Telemetry file format

Path: **`/Echoes/logs/YYYY-MM-DD.txt`** (D1/D2). One event per line, LF only:

```
12:34:56,BOOT,up=0,reason=PANIC,build=11,boot=42,src=ntp,downtime=97,heap=142
12:35:02,VOLT,up=6,mv=4021,pct=87,src=ntp
```

Rules:
- `HH:MM:SS` local, comma-separated, second field = uppercase event token.
- Everything after is `key=value` so parsers survive added fields (positional CSV
  like EquipaHA's `TIME,SOURCE,TYPE,…` does not).
- `up=<seconds since boot>` is present on **every** line: it resolves ordering
  inside one second, and it orders lines across a light-sleep wake without
  trusting the clock.
- Values must not contain commas or newlines (sanitise filenames: replace `,`
  with `_`).
- Optional `#` header line only when the file is created (skip on read).
- Undated fallback: `/Echoes/logs/0000-00-00.txt` when no time source has been
  valid this boot (see 3.5). Sorts first, never mistaken for real data.

`FILE_APPEND` open → write all pending lines → close, once per flush. Not
`appendFile()` (it prints two lines per call).

**Living under `/Echoes` has a useful side effect:** the existing file manager
(`/api/files`, `/api/download`, `/api/delete`) already browses, downloads and
deletes anything below `/Echoes`, so the new API surface is just the enable
toggle and a summary. Two exclusions are needed: `_alarm_scan_sources()` and
`_alarm_find_first_playable()` must skip the `logs` directory so nothing dropped
there can become an alarm source, and the telemetry writer must tolerate a file
being deleted or renamed from the browser (it opens per flush, so it just
recreates).

### 3.4 Event catalogue

**Requested in the brief (phase 3):**

| Token | Fields | Trigger |
|---|---|---|
| `BOOT` | `reason`, `build`, `boot`, `src`, `downtime`, `heap`, `sd`, `why` | once per boot, after first valid time (3.5) |
| `MODE` | `from`, `to`, `why` | `switch_mode()`, `load_mode()` fallback |
| `FW` | `stage=staged\|applied\|failed\|rejected`, `build`, `err` | `/api/stage-firmware`, `updatefromSD()`, OTA start/end/error |
| `IDLE` | `after_s`, `heap` | `_power_networks_off()` |
| `SLEEP` | `after_s` or `reason`, `heap` | just before `esp_light_sleep_start()` |
| `WAKE` | `cause`, `slept_s`, `cycles`, `heap`,`sd` | after light sleep returns |
| `VOLT` | `mv`, `pct`, `soc`, `st`, `win`[, `at=eof`]; `ev=low\|wake_block`, `rail` on a guard trip | every 120 s, at track boundaries, and on a guard trip |
| `WIFI` | `ev=up`, `rssi`, `ch`, `ip`; `ev=down`, `rssi_last`, `up_s` | on association (not repeated), and when the radio goes down |

**Suggested additions (2.3), ranked by value per byte:**

1. **`PREV_BOOT`** — the previous run's last timestamp, read from the tail of the
   newest log file at boot. Gives "how long was it off / did it die mid-track"
   with **zero NVS wear**. This is the single highest-value line in the file.
2. **`PANIC`/`FAULT`** — panic handler / coredump presence + min free heap. Without
   it a `reason=PANIC` line raises a question the file cannot answer.
3. **`WDT`** — a `loop` stall (soft watchdog deadline missed by >2 s) with the
   phase name. The task WDT is 180 s, so it only catches hangs today; instrument
   the loop *before* it resets.
4. **`HEAP`** — `free`, `min`, `largest`, `psram` hourly + before/after every
   heavy transition (WiFi on/off, player start/stop). Memory is this board's most
   common failure mode and the existing `[MEM]` lines are ephemeral.
5. **`AUDIO`** — `ev=start\|stop\|eof\|error`, format/rate, basename. "The speaker
   went silent" is the #1 support question. `ev=state` (one probe per track) puts
   the level the amplifier got, the dropped-frame count and the decoder playhead
   on the card, so a ring that decoded to eof silently can be read without the
   serial port.
6. **`ALARM`** — `ev=armed\|ring\|dismiss`, hour/minute; `ring` also carries the
   percent and 0..21 step it applied. Second most common.
7. **`SD`** — mount ok/fail, card MB, free MB at boot, write failures, benchmark
   result (only when the bench env runs).
8. **`NTP`** — `ev=sync\|timeout\|manual`, `offset_s` when known. A wrong-clock
   report is otherwise indistinguishable from a wrong-timezone report.
9. **`ENV`** — `temp_c` (`temperatureRead()`, ~free) hourly; **`CPU`** — MHz on
   change.
10. **`CRASHLOOP`** — 3+ boots within 60 s (needs the persisted boot count):
    distinguishes a bad flash from a crash.
11. **`RADIO`** — stream host only, connect/fail/error. Web radio is experimental
    and fails in ways that are invisible after the fact.
12. **`BT`** — source connect/disconnect (no device names/addresses: privacy).
13. **`SHOW`** — lightshow attach/stop and command count (LED health).

Deliberately **not** logged (D6): SSID, passwords, MAC, full file paths, phone
device names, button-by-button activity (a pair of buttons at 03:00 in a bedroom
is exactly the "invasive" feeling 2.4 is about).

### 3.5 Boot record and the missing-time problem (2.2)

Sequence:

1. **`telemetry_boot_capture()`** — first lines of `setup()`, before `Serial` even
   (no SD, no time needed): `esp_reset_reason()`, `esp_sleep_get_wakeup_cause()`,
   boot counter from NVS (`logs`/`boots`, one write per boot), `FIRMWARE_BUILD`,
   `ESP.getFreeHeap()`. Held in a static `struct`, ~40 B.
2. **`telemetry_begin()`** — after `setup_SDCARD()`: load the enabled flag, create
   `/Echoes/logs` if missing, cache the current file name, **do not write yet**.
3. **`telemetry_poll()`** — from `loop()`, 1 s throttle:
   - if boot record unsent **and** time valid **and** SD ready → append `BOOT`,
     set `boot_sent = true` (RAM bool ⇒ exactly once per boot);
   - if the record is still unsent after 60 s **or** immediately before idle/sleep/
     reboot, append it to `0000-00-00.txt` with `--:--:--` and `up=` so nothing is
     lost when time never arrives (BT mode without a restored clock);
   - flush the queue on timer/full/state change (3.6).
4. Once `boot_sent`, the `PREV_BOOT`/`downtime` fields are filled by the boot
   record's own tail-read (see 3.4 item 1), so they are correct even when NTP
   fixed the time 40 s after boot.
5. On a later fix (e.g. NTP at +45 s), write `TIME,ev=sync,src=ntp,offset_s=N`
   into **today's** dated file. The undated file is never rewritten; the console
   labels it "before first time fix".

This satisfies "log may fail on boot; trigger the boot reason when possible, once
per boot" without a second boot record and without trusting the stale clock.

### 3.6 Write policy (the part that protects audio)

- Fixed-size queue, no `String`: 12 records × 96 B ≈ 1.2 KB RAM, allocated only
  when enabled. `struct { uint8_t kind; uint32_t up_s; char kv[80]; }`.
- **Urgent** (write now even while playing, coalesced into one open/close if two
  arrive together): `BOOT`, `MODE`, `FW`, `PANIC`, `SLEEP` (must be on the card
  before sleeping).
- **Deferred** (flush on stop/pause/idle/queue-full/5 s): `VOLT`, `WIFI`, `HEAP`,
  `AUDIO`, `ENV`, `SD`. The `BOOT` record is the exception: it is written at once,
  because its job is to survive the next reset. Dropped oldest-first only if the
  queue overflows while deferred (count the drops and emit `DROP,n=` on the next
  flush). A local track longer than the queue never reaches the 5 s path, so one
  small forced batch goes out every 10 minutes; that bounds the ring instead of
  letting a 2 h track lose its head.
- Never write while `ftp_client_active` (existing precedent in EquipaHA) or
  during a light-sleep transition.
- Re-probe the card on first failure; after 3 consecutive failures disable
  writing for 60 s and print one serial warning (not one per event).
- One `open(FILE_APPEND)` per flush, `close()` after — so a brownout loses at most
  the last line, which the reader tolerates.

### 3.7 Enable flag and console toggle (2.4)

- NVS: `internal_storage.begin("logs", false)`, key `enabled` (bool, default
  `false`). Namespace created on first write. No retention key yet — see §3.8.
- `bool telemetry_enabled` global, loaded in `telemetry_begin()`.
- **The toggle governs SD logging only.** Serial timestamps are always on (D4):
  they are visible only on the USB cable, persist nothing, and gating them makes
  support harder. `-DECHOES_TELEMETRY=0` (or `ECHOES_LOG_LEVEL=0`) is the
  "silent" build. Enabling writes `ENABLED,ev=on,src=console` immediately so the
  file explains where its own history starts.
- Console: **Diagnostics** card on `/control` (the control panel), followed by a
  **Download logs** card:
  - switch → `POST /api/logs` `enabled=1|0` (persists, applies live);
  - state line: `off | on — 14 files, 1.6 MB of 16 MB, oldest 2026-08-27, 12 lines today`;
  - `Erase logs` → `POST /api/logs/erase` (confirm in the UI);
  - the Download logs card lists `/Echoes/logs` and downloads one day at a time
    through the existing `GET /api/download`; the SD browser on `/` can still
    navigate, download or delete the same folder.
- `GET /api/status` gains only `logs:{"enabled":bool}`. The numbers (files, KB,
  oldest, free space) come from `GET /api/logs` on demand, so the one-second
  status poll never walks the directory.
- In Bluetooth mode the console is unreachable (radio off) — the toggle is set in
  WiFi mode and keeps applying after a mode switch. Document that.

### 3.8 Footprint reporting, SD-full and long-term use (D5)

**Volume model** (from the 3.3 format, measured per line):

| Source | Lines/day | Bytes/day |
|---|---|---|
| `VOLT` every 120 s | 720 | ~32 KB |
| events (boot, idle/sleep/wake, WiFi, hourly `HEAP`, audio/alarm) | ~50 | ~3 KB |
| **total** | | **~35 KB/day** |

⇒ **~1.1 MB/month**, and that is the *worst* case: the board spends most of its
life in light sleep or powered off, where `VOLT` does not run at all, so real
consumption is a fraction of it. **16 MB is many months of continuous logging and
effectively years of normal use** — a useful yardstick, not a limit.

**Policy — reporting only (this session):**
- **No cap enforcement, no deletion, no rotation.** The card is 32 GB: at
  ~35 KB/day the writer could run for centuries, so disk pressure is not a real
  concern and the firmware must never destroy data to save space.
- `TELEMETRY_BUDGET_KB 16384` is a **reporting threshold**, not a limit. Going
  over it is expected and allowed.
- **Measured once at boot** (one directory walk over ~20–50 files, a few ms), then
  kept in RAM: each flush adds its byte count, so the console total stays correct
  without re-walking the card. **No periodic measurement.**
- Crossing 16 MB writes one `LOGS,ev=budget,kb=…` line and the card shows
  `over budget`; logging continues untouched. At 35 KB/day that is ~15 months, or
  8–12 months with the board awake more often — a once-in-a-session-years check,
  not an operational control.
- `0000-00-00.txt` is capped at 64 KB, then started fresh (it only holds
  pre-time-fix lines).
- **Append failure is the only write guard** (card pulled, card genuinely full
  from media): 3 consecutive failures → one `SD,ev=fail` line, one serial warning,
  60 s backoff, then resume. No free-space polling.
- **Console footprint**: `files`, total `kb`, `oldest`, and the boot-time
  `free_kb` — enough to see the trend when you revisit trimming.
- **Erase**: deletes every `*.txt` in the folder (including today and the undated
  file), reports the freed bytes and resets the running counter.
- **Wear**: ~35 KB/day is nothing for an SD card (GBs/day rated); NVS sees one
  boot-counter write per boot. No hourly NVS writes — `PREV_BOOT` reads the log
  tail instead.

---

## 4. File-by-file change map

| File | Change |
|---|---|
| `src/services/log_serial.h` | **new** — prefix cache, `logf/logln/log_raw`, `log_begin()`, clock accessors used for serial (3.2). |
| `src/services/telemetry_api.h` | **new** — event enum + `telemetry_event_*()` declarations, mirroring `audio_cues_api.h` (needed because `power_saving.h`/`mode_manager.h` are included before the implementation). |
| `src/services/telemetry.h` | **new** — flag, NVS, queue, file naming, flush policy, footprint accounting + append-failure backoff, boot capture, poll. |
| `src/shared/dependencies.h` | include order: `log_serial.h` after `variables.h`; `telemetry_api.h` before `mode_manager.h`; `telemetry.h` after `power_saving.h` (it needs `audio_is_playing`, `is_lightshow_playing`, `alarm_is_ringing`). |
| `src/services/wifi_portal.h` | public `clock_time_valid()`, `clock_source_name()`, `clock_epoch()` accessors; `/api/logs` (toggle/erase/summary); status field; Diagnostics card; `logs` excluded from `_alarm_scan_sources()` / `_alarm_find_first_playable()`. |
| `src/services/power_saving.h` | `IDLE`, `SLEEP`, `WAKE` events; flush before `esp_light_sleep_start()`; re-probe SD on wake. |
| `src/services/mode_manager.h` | `MODE` events; `WIFI`/`BT` up events. |
| `src/services/wifi_settings.h` | RSSI + channel on successful association (single line), fallback path. |
| `src/services/readings.h` | 120 s sampler backed by one shared read (`adc_read_battery()`), so serial and telemetry never double-sample. |
| `src/components/SDCARD/setup.h` | mount failure event; `/Echoes/logs` creation; free-space read. |
| `src/components/ESP32/features/update_firmware_ota.h` | `FW` events at start/end/error. |
| `src/services/wifi_portal.h` + `SDCARD/setup.h` | `FW` staged/rejected/applied lines. |
| `src/main.cpp` | `telemetry_boot_capture()` at the top, `log_begin()`, `telemetry_begin()` after SD, `telemetry_poll()` in `loop()`. |
| `src/services/controls.h`, `alarm`, `audio_cues` | Phase 5: `logf` sweep + `ALARM`/`AUDIO` events. |
| `tools/check_iram.py` | **new** — post-link IRAM report/guard (§2.1). |
| `docs/telemetry.md` | **new** — the file format/event contract (this doc is the plan; that one is the reference). |
| `Tools/Bench/telemetry_summary.py` | **new (optional)** — parse a logs folder into daily counts + voltage curve; doubles as the format test. |

---

## 5. Phased roadmap

Each phase builds, flashes and is verifiable on its own. `FIRMWARE_BUILD` bumps
once, at phase 6, so `FW` logs read correctly.

### Phase 0 — freeze the contract (0.5 h)
Write `docs/telemetry.md`: event tokens, field names, path, the "no commas in
values" rule, footprint policy (16 MB threshold, no deletion).
**Exit:** contract agreed; nothing else changes.

### Phase 1 — serial timestamps (2–4 h) — **done**
`log_serial.h`; prefix on the boot/power/network path (~70 sites). No telemetry
yet, no SD impact.
**Verify:** `Tools/Bench/serial_capture.py COM7 20` shows `[HH:MM:SS.mmm]`; a boot with
the clock unset shows `[+000012.345]`; no IRAM regression; all five envs build.
**Exit:** every line a user sees during boot/idle/wake is stamped.

### Phase 2 — telemetry core (4–6 h) — **done (compile-verified)**
Flag + NVS, queue, `/Echoes/logs/YYYY-MM-DD.txt`, flush policy, `BOOT`/`PREV_BOOT`/
`TIME`, undated fallback, `/api/logs` toggle + summary + erase, Diagnostics card.
Emits `BOOT`, `TIME`, `ENABLED`/`DISABLED` (plus `DROP`/`LOGS` when they happen);
the rest of the catalogue is phase 3. Download and delete reuse the media browser.
**Runtime check pending:** default-off writes nothing; enable → power-cycle with no
NTP → undated file then dated file after fix; card removed → one warning, no crash;
toggle survives reboot; the folder appears in the file manager and deletes cleanly.

### Phase 3 — requested events (3–5 h) — **done (compile-verified)**
`IDLE`, `SLEEP`, `WAKE`, `VOLT` (120 s), `WIFI` RSSI, `MODE`, `FW`.
**Verify:** 30 min idle → `IDLE` then `SLEEP` then `WAKE` with `slept_s`; voltage
line every 2 min ±2 s over an hour; RSSI exactly once per association; a mode
switch produces `MODE` and the next `BOOT` names the new mode; a `VOLT` line lands
immediately after a wake rather than waiting for the timer.

### Phase 4 — suggested telemetry (2–4 h) — **done (compile-verified)**
`HEAP`/`ENV` hourly, `PANIC` and `WDT`, `CRASHLOOP`, `AUDIO`, `ALARM`, `RADIO`,
`SD` mount. `NTP` is folded into `TIME`, which already carries `jumped`.

### Phase 5 — serial tag sweep (1–2 h) — **done**
Scripted `Serial.*` → `LOG(...)` sweep (174 sites) plus 11 hand conversions for the
cases a regex cannot decide (string concatenation, per-button lines, file dumps,
multi-line literals). No lint gate (3.2).
**Exit reached:** a `Serial\.` grep over `src/` returns only `log_serial.h` — the
three deliberate uses there (two `write()` calls and the `log_raw` macro).

### Phase 6 — footprint reporting, release, docs (1.5 h) — **done**
16 MB reporting threshold + append-failure backoff (§3.8), `FIRMWARE_BUILD` bumped
to **19**, `docs/telemetry.md` finished, `Tools/Bench/telemetry_summary.py` added (parses
and validates a log or a whole folder, exit 1 on a format break), image sizes
recorded:

Build 19 (2026-11-26), `pio run` for all four environments:

| Env | Image | Free IRAM |
|---|---:|---:|
| echoes-v1 | 2,224,497 B | 5,128 B |
| echoes-v2 | 2,250,561 B | 340 B |
| echoes-v1-n4 | 2,213,553 B | 5,128 B |
| esp32-N16 | 2,224,497 B | 5,128 B |

The `esp32-N16` row is the build-19 record: that environment has since been
removed, because the module was never assembled.

**Exit:** a 7-day soak should leave one file per day, no lost boots, no audio
glitches; the console total stays within a line or two of the real folder size;
pulling the card mid-run costs one warning and a 60 s pause, not a crash; and
`Tools/Bench/telemetry_summary.py` returns `format OK`. The soak is the remaining open
item — everything else in this phase is in place.

Total: **~14–24 h**, spread over six reviewable commits.

---

## 6. Risks

| Risk | Likelihood | Mitigation |
|---|---|---|
| SD write causes audio underrun | medium | defer while playing, one open/close per flush, 1-bit 20 MHz has ~2.5 MB/s headroom for ~100 B; measure with `[AUDIO]`/underrun counter before and after |
| SD gone after light sleep | unknown (documented open question) | re-probe + 3-failure backoff; `WAKE` line records `sd=ok\|fail` so the soak answers it |
| Time restored from NVS is *wrong* (board off for weeks) | high | `src=stored_stale` + `downtime`; never claim `synced` without a live NTP fix (reuse `clock_synced`) |
| Card full (media, not logs) | very low (32 GB card) | reactive only: 3 failed appends → one `SD,ev=fail`, 60 s backoff, one serial warning; no free-space polling |
| Logs folder visible in the media browser | certain (by design) | default off; the card explains the folder; users can download/delete naturally; excluded from the alarm scanner |
| IRAM budget | low–medium | `snprintf` only, no `strftime`, no new float formats in the prefix path; check `pio run` IRAM report per env |
| 4 MB/N4 image growth | low | flash has 1.6 MB headroom; keep `ECHOES_TELEMETRY=0` path building |
| Queue overflow during a long show | medium | count drops, emit `DROP,n=`; voltage is the only periodic event so overflow needs ~6 min of blocked SD |
| Privacy complaint | medium | default off, no SSID/MAC/filenames by default, erase + download in the console |
| Flash wear from boot counter | low | 1 NVS write/boot; `PREV_BOOT` tail-read needs none |

---

## 7. Decisions

**Resolved**
- **D1** — `YYYY-MM-DD` file names.
- **D2** — `/Echoes/logs/`, so the existing file manager can browse/download/delete.
- **D3** — explicit `logf/logln` wrappers; no `#define Serial` (§3.2a).
- **D4** — serial timestamps always on; the console toggle governs SD only.
- **D5** — **16 MB is a reporting threshold, not a cap.** Over-budget is expected
  and allowed; nothing is deleted or paused; footprint is summed once at boot and
  then tracked in RAM, with no periodic measurement (§3.8). No lint gate on
  `Serial.` — convention only.
- **D6** — no SSID, MAC or full paths; basenames only where they are needed to
  debug (`AUDIO`, `ALARM`).

**Deferred to a later session**
- Trimming, if the footprint ever matters: delete the oldest ~1 MB once the
  16 MB threshold is crossed, with hysteresis so it does not trim on every boot.
- Optional age-based retention, if a size budget ever proves too coarse.
- A `Serial.` lint/build gate, if the convention ever slips.
