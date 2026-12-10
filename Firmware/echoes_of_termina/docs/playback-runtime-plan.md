# Measuring playback runtime on battery — telemetry plan

> **Status:** draft · verified 2026-12-08 · owner firmware

The question is one number: **how long does the board play music from a full
charge?** To answer it after the fact, four facts have to survive a power cut.

| # | fact | today |
|---|---|---|
| 1 | when playback started, on a clock that cannot jump | yes (`up=`) |
| 2 | a voltage series dense enough to show the discharge curve | **no** — dropped |
| 3 | the last instant the board was alive, and what it was doing | partial |
| 4 | evidence that nothing was lost | only `DROP n=`, after the fact |

The 2026-12-01/02 run shows the gap: 4 h 25 m of playback with no records,
`DROP n=153`, and 21 m 20 s of play actually in the file out of ~5 h.

---

## 1. Why the log was losing playback

Four mechanisms, all in `src/services/telemetry.h`:

1. **The flush is deferred by design.** `_telem_busy()` used to return true
   whenever `audio_is_playing() || is_lightshow_playing()`, and `_telem_flush()`
   returns early. Nothing was written for the whole of a playback session. It also
   swept up web radio, which never touches the card — fixed, see §5.
2. **The queue was 8 records deep** (`TELEM_QUEUE_LEN`, ~152 B each; 48 since
   2026-12-02, see §5). `_telem_push()` silently drops the oldest on overflow. At the
   120 s `VOLT` cadence that was 16 minutes of history — a 3.5-minute track was
   safe, a 20-minute one was not, and a 4-hour session kept only its last 8 records.
3. **The cadence itself collapses in exactly the state being measured.** `VOLT`
   is 120 s awake but 30 min while `power_saving_standby_active()` — i.e. once the
   radios are off (`TELEM_VOLT_MS_SLEEP`). A battery playback run lives in that
   state, so even a perfect flush would give ~10 points for a 5-hour run. The
   cadence should follow the **activity**, not the radio.
4. **A deferred flush is also an invisible flush.** A missing sample can mean
   "the cadence was 30 min", "the queue dropped it", or "the board was asleep".
   The log cannot say which, so every gap has to be argued in the analysis
   instead of read.

Points 2–4 are the ones that cost the most time later. **A gap should be
self-describing**, not inferred.

---

## 2. Board state: log the edges, not the pairs

Right now the reader reconstructs state from `AUDIO start`/`eof` pairs, `SLEEP`/
`WAKE`, and silence. Every one of those is ambiguous when a record is lost.
Emit an explicit edge instead:

```
STATE,from=IDLE,to=PLAY_SD,why=gesture,up=1204,mv=4022
```

One line per transition. Intervals are then differences of two edges, and a
missing edge is obvious rather than silent.

| state | predicate that already exists | notes |
|---|---|---|
| `BOOT` | `telemetry_boot_capture()` | until the first state is resolved |
| `IDLE` | `power_saving_standby_active()` | radios off, awake, nothing playing |
| `AWAKE` | radios on, no audio | portal reachable |
| `PLAY_SD` | `audio_is_playing() && !audio_is_radio() && !alarm_is_ringing()` | the state this experiment measures |
| `PLAY_RADIO` | `audio_is_playing() && audio_is_radio()` | arrives over Wi-Fi, so the card is free and it logs normally |
| `ALARM` | `alarm_is_ringing()` | also uses the player, so exclude it from `PLAY_SD` |
| `STRESS` | the bench run's active flag | mutually exclusive with the rest |
| `SLEEP` | `_power_sleep()` call site | `slept_s` already tells the duration |
| `OFF` | `_power_off_cutoff()`, `power_saving_power_off()` | terminal, one line then flush |

Overlapping conditions are **flags on every sample**, not states:

| flag | source |
|---|---|
| `wifi` | `WiFi.status() == WL_CONNECTED` |
| `show` | `is_lightshow_playing()` (can run with or without audio) |
| `sd` | mount status, as `WAKE` already does |
| `chg` | **missing today** — see below |

`chg` matters more than it looks: today "on USB" is inferred from a rising
voltage or from the operator ticking `supply=` in the bench card. For a discharge
run the cable must be provably out, and a `chg=0` flag on every sample is the
cheap way to prove it. The TP4056 has `CHRG`/`STDBY` open-drain outputs; if
either is routed to a spare GPIO, one `digitalRead` gives a real charge state.
Until then, treat `mv > 4150` as "probably on charge" and never as a measurement.

---

## 3. Storage: two tiers, different promises

The mistake to avoid is trying to make one best-effort path carry a
must-not-lose measurement. Split it:

**Tier A — events (rare, must survive).** `BOOT`, `TIME`, `RUN`, `STATE`,
`AUDIO start|eof|stop`, `ERROR`. Force-flushed at a moment when the SD bus is
free. A few lines per minute at most.

**Tier B — samples (periodic, may be thin).** `VOLT`, `HEAP`, `ENV`. Kept in a
ring and flushed opportunistically. Losing some is fine **as long as the ring
itself is checkpointed somewhere that survives a brownout.**

### The durable checkpoint (the actual fix for the end of a run)

RAM does not survive a brownout, and the brownout is exactly how this experiment
ends. A ~32-byte struct in NVS does:

```c
struct PowerCheckpoint {   // NVS namespace "pwr", key "chk"
    uint8_t  ver, boot, state, flags;
    uint16_t mv, pct;
    uint32_t up_s;            // monotonic uptime at the sample
    uint32_t play_start_up;   // uptime when the current playback began
    time_t   epoch;           // wall clock (may be stale; diagnostic only)
};
```

Written on every `VOLT` sample (120 s). On the next boot, if the reset reason is
`BROWNOUT` and the checkpoint belongs to the previous run, emit and flush:

```
RUN,ev=died,up=,mv=,st=PLAY_SD,play_s=,gap=,lost=
```

`play_s = up_s - play_start_up` is the runtime up to the last checkpoint; `gap`
(BOOT's `downtime`/the TIME fix) extends it to the reset. The answer is then a
subtraction in the log, accurate to one checkpoint interval (~2 min), instead of
an argument from a voltage delta.

NVS cost: 30 small writes an hour for a bench run. If that wear bothers you in
production, gate the 120 s cadence on `STRESS_TEST` or on a `PWR_RUN` flag and
keep 10 minutes otherwise.

### Never let a run span two files

`YYYY-MM-DD.txt` is right for daily use and wrong for a 5-hour run that crosses
midnight — and the filename depends on a clock that is wrong before the first
NTP fix. For a bench run, open a run-scoped file:

```
/Echoes/logs/PWR-<yyyymmdd-hhmm>-b<boot>.txt
```

opened at `RUN,ev=start`, closed at `RUN,ev=end`. One file = one run, no clock
dependency, no split.

---

## 4. Record schema

Nothing here needs new machinery — `telemetry_event()` already takes a
`key=value` string. Proposed shape for a run:

```
00:11:58 BOOT,reason=POWERON,build=63,boot=317,...,up=1
00:12:00 RUN,ev=start,id=317,mode=sd,vol=62,trk=1/42,wifi=0,chg=0,leds=12,mv=4172
00:12:02 STATE,from=IDLE,to=PLAY_SD,why=gesture,up=1202
00:12:04 VOLT,mv=4168,pct=96,st=PLAY_SD,f=0x3,up=1204
00:14:06 VOLT,mv=4142,pct=93,st=PLAY_SD,f=0x3,up=1326
...
03:41:50 VOLT,mv=3444,pct=16,st=PLAY_SD,f=0x3,up=12510   <- last checkpoint
03:41:58 BOOT,reason=BROWNOUT,build=63,boot=318,...,up=1
03:41:58 RUN,ev=died,up=12510,mv=3444,st=PLAY_SD,play_s=11308,gap=8,lost=0
```

Rules worth enforcing:

- `up=` on every line (already true) and **`epoch` captured at queue time**, not
  flush time — that is what made the 12-02 reconstruction possible; keep it.
- `st=` on every periodic sample, so a gap is attributable.
- `f=` as a short hex bitmask rather than four more keys (`TELEM_KV_MAX` is 140).
- `lost=` copied from `telem_dropped`, so a run can be declared complete or not
  without a second pass.

---

## 5. Minimal patch, if you want a trustworthy answer from this run

**Landed 2026-12-02** (build verified on `echoes-v1-n4`):

- `telemetry_note_track_end()` — a `VOLT` sample plus a forced flush, called from
  the `player_eof` seam in `run_audio_lightshow()` *before* `_play_next()`, and
  from `audio_stop_all()`. That is the only instant a playback session has the
  card to itself.
- `TELEM_QUEUE_LEN` 8 → 48, so a track up to 96 minutes at the 120 s cadence
  survives between boundaries.
- `_telem_busy()` now means "the card is busy", not "audio is playing":
  `(audio_is_playing() && !audio_is_radio()) || is_lightshow_playing()`. A web
  stream arrives over Wi-Fi and never touches the card, so radio logs at the
  normal cadence instead of being dark for the whole session.

Still open, in value order. None of it changes the text format for existing
events.

1. **Make the `VOLT` cadence follow activity.** Use 120 s whenever audio, alarm
   or a lightshow is active, regardless of `power_saving_standby_active()`. This
   is a one-line change in `telemetry_poll()`. With the boundary flush landed it
   is no longer load-bearing — the guarantee is one sample per track — but it is
   what turns a 5-hour run from one dot per track into a curve.
2. **`RUN ev=start|end|died`** with `up`, `mv`, `play_s`, `chg`.
3. **The NVS checkpoint** above, on the same 120 s activity cadence, so the
   brownout still leaves the last point and the elapsed time. Without it the
   runtime is bounded by the last track boundary, i.e. ± one track length.

With 1–3 a run is fully described even if it dies mid-track, and the analysis
tool stops needing to guess.

## 6. The proper version, for after the run

- `STATE` edges replacing paired `start`/`eof` inference.
- A fixed-size binary sample file (16 B/record, one `write()` per batch) so a
  torn write costs at most the last record, and 5 h of 10 s samples is 29 KB.
- `lost=` on `BOOT` and in `/api/status`, so an incomplete run is visible from
  the console, not only in the analysis.
- A real OCV curve replacing `pct = (mv - 3300) / 9` — the linear map puts 50 %
  at 3750 mV, which on a 1S cell is the middle of the flat plateau; it will
  never predict runtime. `mv` is the number that predicts; keep it primary.

---

## 7. Bench recipe for the run

1. Charge to 4.2 V with the board **idle** (not playing), then unplug.
2. Let it rest 30 minutes before starting playback, so the first `VOLT` of the
   run is the open-circuit voltage — expect ~4.15 V. Starting immediately after
   unplugging measures surface charge, not the cell.
3. Fix every variable and put it in `RUN,ev=start`: volume, playlist, LED count
   and brightness, WiFi on/off, screen timeout.
4. Start playback and leave it. Do not touch the buttons, do not open the portal.
5. Expect the run to end in the **awake-floor guard**, not a brownout. The
   loaded floor is `POWER_AWAKE_FLOOR_MV 3550` (two consecutive 1 s samples) —
   above the 3.4–3.5 V where this board browned out on 12-02/12-03, so it
   suspends before the rail collapses; the 250 ms resting sample then picks
   standby or the 3300 mV cutoff.
6. Note the wall time when you start, by hand. The log's clock is wrong until
   NTP, and the `up=` counter is the authority.

## 8. How we will know the run is valid

The analysis tool should refuse to report a duration unless:

- exactly one `RUN,ev=start` and one `RUN,ev=end|died` in the file;
- `lost=0` on the last record of the run;
- the sample count matches `played_s / 120 s` within one sample;
- every `VOLT` in the run carries `st=PLAY_SD` (no alarm, no pause, no lightshow
  mixed in).

If any of those fail, the run is reported with its bounds rather than a number —
which is what happened to the 12-01/02 evening, and what the changes above are
meant to make impossible.
