# Work order — battery run 12-02 → 12-08: what is already in the tree, what is not

> **Status:** current · verified 2026-12-09 · owner firmware

Handoff from the 2026-12-08 analysis. The items marked as built in §1 are in
this release; the rest is still open. §3 lists what remains. §5 is how to prove
each item on the bench.

**Status 2026-12-09.** The gauge, the `VOLT` fields, the console tile, the
alarm audio-only path and the track-start heap watermark (`[AUDIO] start`,
`/api/status` `max_block`) are in. The inferred playtime pairing in §3.2, the
heap guard in §3.1 and the end-of-charge anchor in §3.5 are still open.

All measurements come from the five day files `2026-12-02.txt … 2026-12-08.txt`
(1131 lines, 4 runs, 134 h 33 m) and the chart `docs/diagrams/battery-12-02-12-08.png`.
Numbers marked *(inferred)* or *(not measured)* are exactly that.

---

## 1. State of the tree — already implemented, verify do not redo

`git status` is dirty for reasons wider than this note (alarm volume, LED frame
budget, docs). The items below come from this analysis and are in the working
tree now:

| # | Change | Where | What it does |
|---|---|---|---|
| A | Awake/loaded floor 3550 mV replaces the old 3100 mV low-rail warning | `POWER_AWAKE_FLOOR_MV`, `POWER_AWAKE_FLOOR_SAMPLES` in [power_saving.h](../src/services/power_saving.h) | Two consecutive 1 s samples under 3550 while something plays → `_power_low_battery()`: stop the load, cue, 3 red blinks, 250 ms rest, then cutoff if resting < 3300, else standby |
| B | Wake below the floor is refused | `_power_restore()` | On a GPIO wake with the radios down, samples first; under 3550 it logs `ev=wake_block`, flushes, stays off, and the touch is swallowed |
| C | Local playback no longer holds the radio | `_power_networks_off(bool keep_audio)`, the `active` branch of `power_saving()` | After the same 5 min quiet window, a local track drops the radio but keeps 240 MHz, decoder and strip. Web streams keep the radio (`audio_is_radio()`); paused tracks keep it |
| D | Clock persistence is bounded | `_clock_store()`, `clock_poll()` | One NVS write per hour while awake (plus every NTP fix and manual set) so a reset that takes the RTC loses ≤ ~1 h, not the session |
| E | The log survives a long track | `TELEM_PLAYBACK_FLUSH_MS` (10 min), `telemetry_poll()` | While the card is busy, a forced batch every 10 min instead of waiting for an `eof` that a 2 h track never reaches |
| F | Docs | `docs/power-saving.md` | §1, §2, §3 and §5 describe A–E |

If any of A–E is reverted or rewritten, §4 lists what must keep working.

---

## 2. What the run established (evidence for the changes)

| | measured |
|---|---|
| Playback | **7 h 13 m**: 5 h 16 m paired `start`+`eof`, + 1 h 57 m from an orphan `eof` *(inferred)* |
| 12-03 run | 11:12 → 18:18, 65 tracks, 4080 → 3516 mV, −70.5 mV/h, R² 0.97 |
| 12-03 end | **BROWNOUT** at 3516 mV / 24 %, then 92 min latched dark |
| 12-04 | 24 h standby, 3612 → 3576 mV, no playback |
| 12-05 | 3576 → 3284 mV, clean `SLEEP reason=cutoff` at 22:06:36, off 10 h to mains |
| 12-08 | boot 3.42 V / 12 %, **BROWNOUT** 36 s after a GPIO wake at 3452 mV / 16 % |
| Heap in playback | free 166 → 53–58 KB, largest block 107 → 37–41 KB, watermark **6 KB** |
| Core temp | 63–65 °C idle, 78–79 °C after hours of playback |

- **The floor is a loaded floor.** After the 12-03 brownout the cell read 3.42 V
  at the reboot and 3.58 V 30 min later with no charge. 12-05 proved the cell
  still gives 49 h below 3.6 V when idle, so the resting cutoff stays 3300.
- **A reset that takes the RTC re-bases the clock to the last NTP fix**
  (12-08: 2 h 37 m stale; 12-05 → 12-08: 3 days). 12-03 kept its clock, so the
  latch protects power, not necessarily the clock.
- **Drift without NTP ≤ ~1.4 %** (1117 s after 21 h 40 m ≈ 20 min/day, one hot
  sample at 64–79 °C, no 32 kHz crystal).
- **The logger still lost 17 records** on the 1 h 57 m track before change E:
  15 `VOLT` + one `AUDIO start` + one `HEAP` = the 12:59–13:29 hole.

---

## 3. Remaining work

### 3.1 Instrument the heap at every track start (then guard)

Status: the `[AUDIO] start` line and `/api/status` `max_block` are in. The guard
is still open.

**Why.** During the 12-03 marathon free heap fell to 53–58 KB and the largest
allocatable block to 37–41 KB; the watermark hit 6 KB. No panic in that run, but
a 6 KB margin is one allocation from OOM or a decoder stutter, and the log does
not say which track caused it.

**Do not invent a threshold.** First make the number visible:

- In `_play_path()` ([wifi_portal.h](../src/services/wifi_portal.h), before
  `connecttoFS`), log `free=` and `max=` in KB on the serial line, once per
  track start.
- Expose the same two numbers in `/api/status` (the JSON already carries heap
  fields; add the largest block if it is missing).
- Do **not** add keys to the `AUDIO` telemetry record: `_telem_media()` takes no
  KV and the bench tools parse that line by position.

**Then, only if a run reproduces ≤ ~20 KB max block at start**, add a guard:
refuse the track with a serial line and a short cue instead of letting the
decoder OOM, and leave the playlist index unchanged so the next track can be
tried. The floor value comes from the measured distribution, not from this note.

**Out of scope:** reducing decoder buffers, lowering the bitrate, PSRAM (the N4
has none), touching the lightshow FPS budget.

### 3.2 Fix the playtime undercount in `battery_report.py`

`audio_sessions()` closes a track only on `start → eof/stop`. When a `start`
record was dropped by the ring, the `eof` is discarded and the track vanishes
from the report — 5 h 16 m instead of 7 h 13 m for this run.

- Live file: repo-root `Tools/Bench/battery_report.py` (it has moved; the copy
  under `Firmware/echoes_of_termina/tools/Bench/` is deleted). One copy only.
- Rule: an `eof`/`stop` with no open session and a previous audio end in the
  same run, less than 3 h earlier, is a session `[previous end, eof]`. Mark it
  `why="inferred"` and keep it out of the "complete sessions" count, so the
  5 h 16 m / +1 h 57 m split stays readable.
- Guard against double counting: the `ALARM` path writes `eof` then `stop` in
  the same second; the `stop` must not open a zero-length session.
- Re-run the 12-01/02 report after the change and diff the numbers:
  `docs/battery-24h-2026-12-02.md` publishes 21 m 20 s measured there, and some
  of those orphan `eof`s are the old playlist-advance bug, not dropped records.
  The new rule will pair them. Either re-issue that doc or exclude runs before
  the 2026-12-02 firmware — do not leave the two documents disagreeing.
- Do not change the `up=`-based time reconstruction; the 1–5 s residual is
  expected (integer truncation).

### 3.3 Decide the two open behaviours (owner, then code)

Both are one-line policies but they change what a user sees; do not pick them
silently.

1. **A ringing alarm vs the floor — decided 2026-12-08.** The alarm is exempt
   from the guard and from the sleep path; a brownout is accepted. Under 3700 mV
   it runs **audio-only**: decoder and amplifier on, LED strip and radio off
   (`POWER_ALARM_ONLY_MV`). A BROWNOUT boot below 3700 with an alarm armed keeps
   the radio off so the alarm can ring again. A persisted `ringing` flag
   re-triggers the alarm before any clock test (a brownout can re-base the RTC),
   the handled minute is persisted only on a clean finish/dismiss, and a pending
   10-minute repeat is restored from NVS. `power-saving.md` documents the
   behaviour.
2. **A boot that is low but not a brownout.** `power_boot_guard()` acts only on
   `ESP_RST_BROWNOUT`. A `POWERON` boot at 3.42 V (12-05, on mains) starts the
   radio with no floor check. Options: check the floor in the boot path when the
   reset is not BROWNOUT, or leave it — but state which, because the next run's
   acceptance depends on it.

### 3.4 Charging: V1 has no sense line — the rail slope is the signal

`pwr_src` (GPIO 35) exists in the pin map but is **not wired on V1**; it is a V3
feature for the U10 population. Do not read it on V1, and fix the pinout comment
that reads as if V1 had it. `V_REG` is the only battery input.

That is still enough to tell *net charge direction*, which is what the gauge
needs. Measured on the second 2026-12-08 file (in progress, EOC not reached):

| segment | slope |
|---|---|
| playback while charging, 13:04–16:03 | **+110 mV/h** (3512 → 3896 mV) |
| playback on battery (12-03) | −70 mV/h |
| resets / power cycles while charging | +144 mV/h (noisy, n=15) |
| playback with the radio streaming, 16:43–17:26 | **−314 mV/h** |

- 20–30 min is enough: +110 mV/h is +37…55 mV per window against −23 mV for
  battery playback, so ±20 mV/h separates them.
- It measures **net** power, not "plugged in". The last segment fell while the
  charger was still attached (radio streaming, or a port that cannot carry the
  load), so a falling rail does not prove the cable is out.
- Near end of charge the slope decays to zero and "charging" becomes
  indistinguishable from "full on the charger". Flat at ≥ 4.0 V for 30 min is
  the practical "full".
- The load step at a track boundary grows as the cell empties: +20…+50 mV at
  3.9 V, up to +96 mV at 3.55 V while charging. That is 4–20 points of gauge, so
  never let the displayed value rise on an `eof`, whatever the sample says.

Highest sample in this file is 4080 mV, so EOC still has to be measured; the
4150 anchor in §3.5 is a guess until it is. The charge run is plotted in
`docs/diagrams/battery-12-08-charge.png`.

### 3.5 Battery gauge — decided 2026-12-08, built

Status: the gauge, the `soc`/`st`/`win` fields and the console tile are in. The
end-of-charge anchor is still open.

The 12-03/12-05 pair shows the 3.6–4.0 V band as one straight line at two loads
(87 points in 7.1 h loaded vs ~0.2 pt/h resting), so it can carry a user-facing
gauge. The linear `pct=` stays in telemetry as the log's derived field.

| mV | % |
|---|---|
| ≥ 4150 | 100 |
| 4000–4150 | 90–100 *(tentative until the end-of-charge run)* |
| 3600–4000 | 5–90, 0.2125 %/mV |
| 3300–3600 | 5 → 0, 0.0167 %/mV |
| ≤ 3300 | 0 |

12-02 reached 4224 mV charging idle; the 12-08 charge file tops out at 4080 mV
under playback. The 100 % point depends on load — the charge run has to measure
both, and the anchor is whichever the gauge will actually see.

**Which samples feed the gauge.** Three load classes, best first:

1. **Resting** — the 30 min `VOLT` while the radios are down and the player is
   released. 12-04/05 are made of these; this is the true OCV.
2. **Track boundary** — `telemetry_note_track_end()` already writes a `VOLT` at
   the `eof` seam and from `audio_stop_all()`, and flushes it. Every `eof` in
   both 12-08 files carries a same-second `VOLT` for that reason. The load is
   amp quiescent only; it is 20–96 mV above the mid-track value (+30…+50 mV at
   3.9 V, +96 mV at 3.55 V) and roughly 30 mV below the settled rest.
3. **Mid-track** — the 2 min cadence. Keep it in the log for the sag study, but
   never feed it to the percentage.

The 3600 mV = 5 % anchor is itself a boundary sample (12-03's last record is the
`eof` `VOLT` at 3516 mV), so class 2 is what the map is calibrated on.

To make class 2 selectable without pairing against `AUDIO` lines, tag it: add
`at=eof` to the `VOLT` written by `telemetry_note_track_end()`. One key, the
bench parsers split KV generically, and `pct=` stays untouched. A track that
never ends (1 h 57 m in this run) has no boundary sample; the next sleep entry
is its class-1 replacement.

**Never apply the 3600–4000 line to a charging rail.** The 2026-12-08 charge file
rises 3512 → 4080 mV at +116 mV/h (R² 0.92); at 0.2125 %/mV that is 24 points/h,
i.e. ~740 mA into a 3000 mAh cell — more than the whole charger can deliver. The
same rise in OCV terms is much less charge, because under charge the terminal
voltage runs ahead of the OCV by IR and polarisation. While the rail is rising,
either hold the last discharge value and show a "charging" state, or use a
separate, much flatter charge curve (~0.03–0.04 %/mV from this file); re-anchor
at end of charge. Never let the charge run drive the gauge through the discharge
curve.

- **Show the lowest recent reading.** A track ends, the rail rebounds 30–50 mV
  and the raw estimate rises 5–10 points; the displayed value must not. Rising
  is allowed only by (a) a sustained ≥ 4150 float for ~30 min → 100 (the only
  charge detection V1 has, since there is no VBUS sense), or (b) whatever rule
  the end-of-charge run produces.
- **3600 mV is the 5 % anchor**, not 3500: 12-03 browned out at 3516 mV *loaded*
  while the same cell rested at 3.58–3.60. Do not confuse this with
  `POWER_AWAKE_FLOOR_MV` 3550, which is the guard, not the gauge.
- **Telemetry:** add one key to the `VOLT` record next to `pct=` (`soc=` works,
  `kv[48]` still fits) from the same sample, instant value — the hold/median is
  display-side and can be recomputed offline. Leave `pct=` unchanged: the
  corpus and `docs/battery-24h-2026-12-02.md` quote it. Update
  `docs/telemetry.md`; the bench parsers split KV generically.
- **Averaging in the linear band:** at −50…−100 mV/h a 10 min window moves
  8–17 mV, above ADC noise, so the slope is measurable — but an `eof` spike
  inside the window biases a plain mean. Use a median of 5 samples, or sample
  away from track boundaries.
- **Consequence to accept:** 3600→3300 is 5 points, which is ~30–45 min of
  playback but most of a day of standby. The gauge will sit at 2–5 % for a long
  time after the music stops. That matches the playtime story; the charge run
  does not change it.

---

## 4. Invariants — do not break these while touching the above

- `POWER_OFF_CUTOFF_MV` stays **3300**. It is the resting cell floor; 12-05 is
  the proof it is reachable and that 3.6 V is not empty.
- The 3550 floor is **loaded only**. Never evaluate it on a resting sample to
  decide a cutoff, and never let it drop the latch by itself.
- The latch/off state is unchanged: gate low, no wake source, external recovery.
  The ordinary "power off" gesture keeps its hourly light-sleep cell check.
- An alarm must always be able to ring from a timer wake with the radio already
  off; the wake path must not depend on `net_restore()`.
- Telemetry schema: event names, the `pct` formula `(mV−3300)/9`, `BOOT`'s
  `prev`/`downtime` and `TIME`'s `jumped`/`boot_downtime` are read by the
  analysis tools. `up=` must stay monotonic within a run.
- NVS: at most one clock write per hour from the periodic path.
- A wake press must not both wake and start playback (the existing 1.2 s guard),
  and a wake refused by the floor must be logged, never silent.

---

## 5. Bench verification (before the next field run)

Overrides already exist for this purpose: `-DPOWER_AWAKE_FLOOR_MV=4200` trips the
floor on a healthy cell, `-DPOWER_OFF_CUTOFF_MV=4250` trips the cutoff.

| # | Setup | Expected |
|---|---|---|
| 1 | Battery, local track, healthy cell, console closed | after ~5 min: `[POWER] idle … radios off, playback continues`, `IDLE` record, music uninterrupted, page stale, button restores |
| 2 | `-DPOWER_AWAKE_FLOOR_MV=4200`, local track | `ev=low,rail=…`, cue + 3 red blinks, 250 ms, `[POWER] rail recovered … standby`, `SLEEP` record, no `BOOT` |
| 3 | same + `-DPOWER_OFF_CUTOFF_MV=4300` | `SLEEP,reason=cutoff,mv=…`, latch low, no reboot |
| 4 | Battery at ~3.4 V, in standby, press | `[POWER] wake rail … below the … awake floor — staying off`, `ev=wake_block`, no `WIFI ev=up`, no reboot |
| 5 | Battery at ~3.4 V, pull the rail | `BOOT,reason=BROWNOUT` then either the boot-guard cutoff line or `above the … floor, continuing` |
| 6 | One track ≥ 2 h | no `DROP`, continuous `VOLT`, playtime from 3.2 matches the track length |
| 7 | Brownout after ≥ 1 h uptime | `BOOT` clock stale by ≤ ~1 h, `TIME … jumped=…` smaller than the session length |
| 8 | Alarm with the radio off, cell ~3.5 V | alarm rings, `WAKE,cause=alarm`, then §3.3.1's chosen behaviour |
| 9 | Gauge: one track, then stop; then a charge from ~20 % | `soc=` on every `VOLT`; no step up across an `eof`; `pct=` unchanged; after ~30 min of ≥ 4150 float `soc=100` |

Run 4 and 7 are the ones that would have caught the 12-08 brownout and the
2 h 37 m re-base.

---

## 6. Acceptance for the next field run

1. Zero `BOOT,reason=BROWNOUT` above the floor.
2. A ≥ 2 h single track leaves no gap and no `DROP`.
3. After a deliberate brownout the clock is stale by ≤ one hour, not by the
   session length.
4. The report states: playtime (paired + inferred), brownout count and voltage,
   min free heap / max block at track start, core temp range, and how long the
   radio was off while playing.
5. Every `VOLT` carries `soc=`; a discharge never shows it rise; the 4000–4150
   segment and the end-of-charge anchor come out of the charge run, not out of
   this note.
