# Telemetry log — format contract

> **Status:** current · verified 2026-12-09 · owner firmware

Reference for the opt-in event log. The design rationale is in
[telemetry-logging.md](telemetry-logging.md); this file is what a reader (or a
script) can rely on.

## Location

| | |
|---|---|
| Folder | `/Echoes/logs/` on the SD card |
| File | `YYYY-MM-DD.txt`, local date, one per day |
| Undated | `0000-00-00.txt` — boot/events recorded before the first valid time |
| Encoding | UTF-8, LF line endings, one event per line |

The folder is a normal entry under `/Echoes`, so the console's SD browser can
open, download or delete individual days. `Erase logs` in the Diagnostics card
removes every `.txt` in it.

## Line format

```
HH:MM:SS,EVENT,key=value,key=value,up=<seconds since boot>
```

- `HH:MM:SS` is **local** time (`ECHOES_TZ`). `--:--:--` in the undated file.
- `EVENT` is upper case, fixed per event (see below).
- Fields are `key=value`. **Values never contain commas or newlines** (the writer
  sanitises names); a parser can split on `,` and then on the first `=`.
- `up=` is on every line: it orders events inside one second and across a
  light-sleep wake, where the wall clock may not have advanced.
- A file may end with a truncated line if power was lost mid-write. Ignore a
  final line without a terminating `\n`.

## Events

Implemented now:

| Event | Fields | When |
|---|---|---|
| `BOOT` | `reason, build, boot, src, synced, heap, sd, prev, downtime, why` | Once per boot, after the first valid time (or undated after 60 s) |
| `TIME` | `ev=first\|sync, src, undated, jumped`, `boot_downtime` | First valid time of the run / first live NTP fix |
| `ENABLED` | `ev=on, src=console` | Toggle turned on |
| `DISABLED` | `ev=off, src=console` | Toggle turned off (written before the flag drops) |
| `LOGS` | `ev=budget, kb` | Footprint crossed the 16 MB reporting threshold |
| `SD` | `ev=mount\|bench, ok, mb, free_mb, w, r4k, r512, media, mkb` | Card state at boot; a write failure on the serial log; and one line per on-demand benchmark (`w`/`r4k`/`r512`/`media` in KB/s, `mkb` = media bytes read) |
| `DROP` | `n` | Queue overflowed while a flush was deferred |
| `HEAP` | `free, min, max, psram` (KB) | Hourly, plus one early sample |
| `ENV` | `temp_c, cpu` | Hourly with `HEAP` |
| `AUDIO` | `ev=start\|stop\|eof\|pause\|resume\|error`, `file`; `ev=state` adds `running, rate, ch, bits, vol, drop, t, rail` | SD playback lifecycle; basename only. `state` is one probe per track, taken ~10 s in: `vol` is the step the amplifier is actually being given (0 is silence), `drop` the sample frames I2S refused, `t` the decoder's own playhead. It is the only record that describes the output stage rather than the file |
| `ALARM` | `ev=armed\|disarmed\|ring\|dismiss\|finished`, `hour`, `minute`, `file`, `repeat_s`, `audio_only`; `ring` adds `vol, step, mv` | Alarm configuration and ring lifecycle. `ring` carries `audio_only=1` when the cell is under 3700 mV (speakers only, strip and radio off). On `ring`, `vol` is the percent applied, `step` the 0..21 the amplifier gets (`0` is digital silence, and `_volume_step()` also maps 4% to 0), and `mv` the rail that low-cell decision was taken on. `finished` carries `repeat_s=600` when the ignored alarm will ring again, `0` when it will not (dismissed is `dismiss`) |
| `RADIO` | `ev=start\|connected\|eof\|stop\|fail`, `host`, `err` | Web radio lifecycle; host only, no path. `stop` is the only end event a stream ever gets |
| `PANIC` | `reason`, `boot`, `min_heap` | First boot after a PANIC/WDT reset |
| `WDT` | `stall_ms`, `heap` | A loop pass took more than 5 s |
| `CRASHLOOP` | `boots`, `window_s` | Three or more boots inside 60 s |
| `MODE` | `from`, `to`, `why` | Mode switch (`why=gesture`) or Wi-Fi→BT fallback (`why=no_network`) |
| `IDLE` | `after_s`, `heap` | Radios off after five idle minutes. Not written for a requested standby (console Sleep, 4 s gesture): nothing idled, and the record says so by being absent |
| `SLEEP` | `after_s`, `heap`; `reason=idle\|console\|gesture\|power_off\|latch_off` | Once per standby session, immediately before the first light sleep; flushed by force. `after_s` is present only when the idle timeout started it — a requested standby carries `reason=console` or `reason=gesture` instead. The console Sleep / PROG 4 s off state writes `reason=power_off`; the true **Power off** latch drop writes `reason=latch_off` |
| `WAKE` | `cause`, `slept_s`, `cycles`, `heap`, `sd` | After light sleep: `cause=alarm\|gpio\|timer\|other`. An alarm that starts on a timer wake reports `cause=alarm` immediately (otherwise the ring would hide under the aggregated `timer` heartbeat); `cycles` counts the 10 s sleep cycles aggregated, `sd=1` when the folder probed cleanly |
| `VOLT` | `mv`, `pct`, `soc`, `st`, `win`; `at=eof` on a track-boundary sample; `ev=low\|wake_block,rail` on a guard trip | Every 120 s, plus one early sample so a fresh file has a baseline, plus one at every track boundary. The awake-floor guard records `ev=low,rail` when it suspends, and `ev=wake_block,rail` when a wake is refused below the floor |
| `WIFI` | `ev=up`, `rssi`, `ch`, `ip`; `ev=down`, `rssi_last`, `up_s` | `up` once per association (portal start or a reconnect detected in `clock_poll`); `down` when the radio goes away (idle timeout, local playback, power off), with the last RSSI and the seconds since association |
| `FW` | `ev=start\|applied\|failed\|refused\|rejected\|ota_start\|ota_end\|ota_error`, `from`, `bytes`, `step`, `err`, `why`, `code` | Staged image, SD apply, and OTA, each flushed before the reboot it precedes |
| `STRESS` | `mode, supply, leds, tone, v_off, v_min, sag, r, last, result, end` | One line per power-bench run (`-DSTRESS_TEST=1` only); flushed after the result and before WiFi is restored |

`soc` is the console gauge's instant value on the cell reading (V1: V_REG; V2/V3:
the cell divider) (`docs/battery-run-2026-12-08-findings.md` §3.5). `pct` is
unchanged: it stays the old linear `(mV - 3300) / 9` field that the battery
documents and the bench parsers quote, so the two can be compared offline.
`at=eof` marks the sample taken at a track boundary, the class the gauge is
calibrated on. `st` is the gauge state at that sample (`dis|chg|full|unk`) and
`win` is the 10 minute trend window range in mV (0 until three samples). Those
two make the gauge's decision reconstructable from the log.

`BOOT` fields:
- `reason` — `POWERON`, `EXT`, `SW`, `PANIC`, `INT_WDT`, `TASK_WDT`, `WDT`,
  `DEEPSLEEP`, `BROWNOUT`, `SDIO`, `UNKNOWN`.
- `build` — `FIRMWARE_BUILD`.
- `boot` — persisted boot counter (a crash loop shows as a jump).
- `src` — clock source at write time: `ntp`, `manual` or `none`.
- `synced` — `1` only after a live NTP fix; a restored epoch is `0` (stale).
- `heap` — free heap in KB at capture.
- `sd` — card was mounted.
- `prev` — previous run's last dated timestamp (`YYYY-MM-DDTHH:MM:SS`), or `-`.
- `downtime` — seconds from `prev` to the moment the record was written, or `-1`
  when that cannot be known at write time (see below).
- `why` — `-` normally; `latch_off` when the previous run ended with the console's
  true Power off. The marker survives the off, so the button power-on boot is not
  mistaken for a fault.

`TIME` carries the rest of the boot story:
- `jumped` — seconds the live NTP fix moved the clock.
- `boot_downtime` — the real gap from `prev` to this boot, computed once the
  clock is trustworthy. `BOOT` usually cannot supply it: NVS stores the clock at
  the NTP fix, while the file keeps growing until power-off, so the restored
  epoch is almost always *older* than the last line and `downtime` comes out
  `-1`. `boot_downtime` uses `now - uptime` as the boot instant, so it is correct
  whether the boot record was queued at boot or on a late enable.

Reserved tokens (declared, not emitted): `PREV_BOOT` (folded into `BOOT`),
`NTP` (the sync record is `TIME`, which carries `jumped` and `boot_downtime`);
the Wi-Fi down record is `WIFI ev=down`.

## Behaviour worth knowing

- **Off by default.** The flag is `logs`/`enabled` in NVS; nothing is written,
  measured or queued until it is on. The queue is malloc'd on enable and freed on
  disable.
- **Writes are batched.** One open/append/close per flush. Flushes wait while a
  local file is playing or a lightshow is running (the SD bus is shared), except
  for the boot record, which is written at once. A **web stream does not hold the
  card**, so a radio session flushes normally.
- **`AUDIO ev=state` is stamped when the probe runs, written at the next free
  window.** The decoder holds the card for the whole track, so the record is
  queued about 10 s in and lands when the track ends or the ring is stopped.
  Read it by its own `up=`/timestamp, which is the probe's, not the write's.
- **The serial mirrors the card.** Each record is echoed to the serial as it is
  written, exactly as it appears in the file (`HH:MM:SS,EVENT,...`), with no extra
  prefix. The echo is skipped when the TX buffer cannot take the whole line, so a
  burst never stalls the loop; the card is still the record.
- **A track boundary is a free window.** The decoder has read the file to its end
  and the next `connecttoFS()` has not run, so `AUDIO eof` is the one moment a
  local playback session can reach the card. The logger takes a `VOLT` sample and
  flushes right there, before the track advances; the same happens on
  `AUDIO stop`, and on `pause`/`resume`, where `pauseResume()` has already
  stopped the reads. Without it a session longer than the queue (`48` records)
  loses its history — the 4 h 25 m hole in `battery-24h-2026-12-02.md`. A track
  longer than the queue still never reaches that boundary, so a forced batch is
  also written every **10 minutes** while local audio holds the card; that bounds
  the ring at ~5 `VOLT` records instead of letting it overflow at 96 minutes.
- **A restored clock is not a verified clock.** Before the first live NTP fix,
  timestamps carry the last known epoch and are stale by the powered-off
  interval. `BOOT` says `synced=0`; the serial log says
  `[CLOCK] restored, ntp (stale until a live fix)` — or `kept the running clock`
  when a warm reset left a newer system time than the persisted epoch. The epoch
  is written to NVS hourly while awake (plus on every NTP fix and manual set), so
  a reset that takes the RTC is at most about an hour stale, not a whole session.
- **Correcting a stale boot record.** `BOOT.downtime` is measured against
  whatever clock existed when the line was written, so on a cold boot it is
  usually `-1`. The next `TIME` line carries `boot_downtime`, the gap recomputed
  from the corrected clock; prefer it over `downtime`. `jumped` stays for clock
  diagnostics (it says how wrong the restored epoch was), and
  `downtime + jumped` remains a rough fallback.
- **Enabling mid-run does not rewrite history.** The boot record is queued before
  `ENABLED` so `prev=`/`downtime=` still describe the previous run; a time fix
  that happened before the user opted in is not replayed as a fresh `TIME` line.
- **16 MB is a threshold, not a cap.** Crossing it writes one `LOGS,ev=budget`
  line and changes nothing else. Nothing is ever deleted automatically.
- **Privacy.** No SSID, MAC address or full file paths are recorded.

## Parsing

```sh
# one event type
grep ',BOOT,' /Volumes/SD/Echoes/logs/*.txt

# downtime per boot, oldest first
grep ',BOOT,' /Volumes/SD/Echoes/logs/*.txt | sed 's/.*downtime=//' | paste -sd+ | bc

# every line that happened between 20:00 and 21:00 on one day
awk -F, '$1 >= "20:00:00" && $1 < "21:00:00"' /Volumes/SD/Echoes/logs/2026-11-25.txt
```

## Console API

| | |
|---|---|
| `GET /api/logs` | `{enabled, files, bytes, kb, oldest, free_kb}` |
| `POST /api/logs` | `enabled=1\|0` — persists and applies live |
| `POST /api/logs/erase` | Deletes every `.txt` in the folder, returns `{freed_kb}` |

`/api/status` carries `logs.enabled` plus the live status fields (uptime, rail
voltage, `batt_pct`/`batt_state`, Wi-Fi RSSI, free heap); the numbers above are
computed on demand so a status poll never walks the directory.

## Tooling

`Tools/Bench/telemetry_summary.py <file-or-folder>` (run from the repository
root) parses one log or a whole `/Echoes/logs` folder and prints event counts,
every `BOOT` with its reason and downtime, the `TIME` corrections (`jumped`,
`boot_downtime`) and the battery series. It also validates the format: a line
that is not `HH:MM:SS,EVENT,key=value,…` is reported, including a final line cut
short by a power loss. Exit code 1 means the file does not match this contract,
so it works as a check after a change.

```sh
python Tools/Bench/telemetry_summary.py 2026-11-26.txt
python Tools/Bench/telemetry_summary.py /Volumes/SD/Echoes/logs
```

`build=` in `BOOT`/`FW` is `FIRMWARE_BUILD` from `shared/firmware_identity.h`
(`ECHOES_BUILD_ID`, currently **21**), so a log says which image produced it.
