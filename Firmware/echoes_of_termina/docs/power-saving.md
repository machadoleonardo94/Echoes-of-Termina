# Power saving / standby

> **Status:** current · verified 2026-11-27 · owner firmware

**Status:** implemented and exercised on the N4 bench board (builds 23-32,
2026-11-27). The stage transitions, the wake path and the on-demand standby have
all been seen in a serial capture; the **current draw figures are still targets**,
not measurements — the one thing this note cannot tell you is how many mA the
sleep states actually use. Cell monitoring is real: the off state wakes hourly and
writes one `VOLT` record per hour (`gesture-map-v3.md` §4.2).

The monitor lives in [`power_saving.h`](../src/services/power_saving.h) and is
called once per `loop()` from `main.cpp`. It is enabled by
`POWER_SAVING_ENABLE` (default `1`).

---

## 1. What counts as idle

The five-minute radio window and the later sleep state are separate:

```text
radios off after 5 min without a user action, unless:
  a web stream is playing (the radio is the source)
  a Bluetooth client is connected
  the radio setting holds it (below)
light sleep only when nothing is playing:
  no SD player playing or paused
  no authored lightshow
  no alarm ringing
```

A local SD track no longer keeps the radio up. The decoder, I2S and strip keep
running; only the console goes, exactly as it already does on any idle board. A
**paused** player still keeps the radio, because it is a deliberate pause and
the user may be about to resume. A player that exists but has stopped is
released by the first stage with `audio_stop_all()`.

Since build 67 the owner can keep the radio past the window, from the console's Network
card or `POST /api/net/radio` (`services/radio_hold.h`, NVS `power/radiohold`):

| `hold` | Behaviour |
|---|---|
| `save` | the five-minute window; the default |
| `playing` | the window starts only once playback ends |
| `always` | the radio stays up, and the board stays awake with it |

The deep-discharge cutoff runs at the sleep decision, which a held board never reaches.
So two samples under the 3550 mV awake floor lift the hold until the rail is back at
3700 mV, and the normal window and sleep follow. An explicit Sleep or Power off also wins.

The alarm is the exception to the floor rules: it is never cut by the 3550 mV
awake-floor guard. Under **3700 mV** (`POWER_ALARM_ONLY_MV`) it runs
**audio-only** — decoder and amplifier on, LED strip and radio off — and accepts
a brownout, because a wake-up that never rings is worse. A BROWNOUT boot with an
alarm armed (or a persisted ring that survived the reset) keeps the radio off so
the alarm can ring again on the speakers.

Portal *activity* is recorded at the top of the handlers that represent a person:
loading `/`, any POST, browsing/downloading files, the alarm picker, Refresh on
the Diagnostics card. `WebServer::client()` is not used for this: it still points
at the previous request when the new one is accepted.

The page's own timers — `/api/status` every 3 s, `/api/clock` and `/api/radio`
every 5 s, `/api/net` every 10 s — are **not** activity and, since 2026-11-27,
select nothing: the ten-minute "a page has been served" extension was removed in
build 29 (`gesture-map-v3.md` §6.5). One window, five minutes, measured from the
last real action. A forgotten tab therefore cannot hold the board awake, and the
page going stale is the visible sign that it slept.

The monitor runs in WiFi mode only. In Bluetooth mode the A2DP sink owns I2S and
has a different teardown/restore path; sleeping there is a separate job.

## 2. Stages

| Idle time | Action | Expected effect |
|---|---|---|
| 5 min | Radios off; CPU 80 MHz and strip cleared when nothing plays | Removes the largest idle consumer: WiFi |
| 30 min | Light sleep, wake on TOUCH1 or 10 s timer | CPU and digital peripherals clock-gated |

While a **local track plays**, the 5-minute step takes only the radio: the CPU
stays at 240 MHz and the decoder and strip keep running. The light-sleep step
waits until playback, the show or the alarm ends. A web stream keeps the radio,
because the stream itself arrives over it.

The same state is reachable on demand: the **4 s gesture** enters standby after a
3 s cancelable grace (`gesture-map-v3.md` §7), and the console's **Sleep** button
does it immediately (§4.2 of the same note).

**Sleep vs Power off.** The console's Sleep is the **standby** state above (the
TOUCH1 4 s gesture): radios off, 10 s light sleep, touch wakes, and an armed alarm
still rings from the timer wake. The console's **Power off** is different — it
drives the 3V3 latch LOW (`_power_latch_drop()`). On battery and USB the 3V3 rail
collapses and the board stays off; cutting Q1 starves U2, so the brownout-detector
line at the cut is expected, and Q3 blocks the 5 V backfeed. Pressing the button
re-powers Q1 in its active region, and that boot carries `why=latch_off`. The
console waits **5 s** after the request before the drop, so the log, telemetry and
HTTP reply finish first. PROG 4 s still enters the 1 h off state
(hourly cell record, touch to wake); that state does not poll the alarm and is not
exposed on the Power card.

A latched-off board cannot wake itself, so an armed alarm is lost. `/api/power/off`
therefore answers **409** while an alarm is armed, naming the alarm time, and only
`force=1` drops the latch; the console shows that warning and asks again. Sleep
keeps the alarm armed and lets its timer wake ring; `/api/power/sleep` answers 409
while the alarm is actually ringing, because the alarm owns the device until it is
dismissed.

The latch path logs and flushes `[POWER] power off — intentional latch drop, not a
fault` **before** the cue and the drop, and writes a `power`/`latch_off` NVS marker.
The next boot — the button re-powering Q1 — logs
`[TELEM] previous run ended by console Power off (latch) — intentional, not a fault`
and its `BOOT` record carries `why=latch_off`.

### Stage 1 — radios off

- `wifi_disable_for_show()` stops OTA, the portal, mDNS and WiFi, and tells the
  network state machine (`net_note_down()`) that its AP is gone.
- `setCpuFrequencyMhz(80)`.
- `majora.clear()` + `show()`.
- A stopped player is released first.

The device is **not reachable over WiFi** after this point. A press wakes it: a
button event runs `_power_restore()`, which sets 240 MHz, calls `net_restore()`
(AP first, then the station attempt — both non-blocking) and starts a 1.2 s guard
so the wake press cannot also play or skip.

### Stage 2 — light sleep

- `esp_light_sleep_start()` with a 10 s timer and GPIO wake on TOUCH1 (`PROG` is
  no longer a user input; `gesture-map-v3.md` §4.2).
- The power-latch pin (`latch`) is held with `rtc_gpio_hold_en()` across the
  sleep. Without that hold the PMOS latch can release and the board powers off.
- On wake: release the hold, disable the wake sources, `rtc_gpio_deinit()` the
  button pad, re-run `buttons_begin()`, restore 240 MHz.

A timer wake does not restore WiFi. It lets `clock_poll()` / `alarm_poll()` run;
if nothing is due the next `power_saving()` pass re-enters sleep. If an alarm is
due, the alarm path starts with the radio already off, and its finish path
re-enables WiFi. A ring that starts on a timer wake is reported by name — the
serial line says `[POWER] wake cause=alarm` and the telemetry `WAKE` record
carries `cause=alarm` instead of the `timer` heartbeat.

## 3. Time and alarms across sleep

Light sleep preserves RAM, so the clock and alarm state survive. A reset that
does take the RTC (a brownout) restores the epoch persisted in NVS; it is written
hourly while awake, on every NTP fix and manual set, and at the power-off gesture,
so the loss is bounded to roughly an hour instead of the whole session.

System time is normally compensated by the core; the prototype also:

- compares `time()` before/after against `esp_clk_rtc_time()` and corrects it if
  the difference is more than 3 s;
- on a timer wake, if neither advanced, adds the known 10 s sleep interval as a
  last-resort correction.

The 10 s timer means an alarm can fire up to **10 seconds late**. That is the
price of keeping the CPU off; shorten `POWER_SAVING_SLEEP_US` if that matters.

Clock accuracy while asleep is the main open question. The N4 has no external
32.768 kHz crystal; the internal RTC oscillator drifts. WiFi/NTP is off in
standby, so a long standby can move the alarm. Options if drift is material:

1. wake WiFi briefly once a day for NTP, then sleep again;
2. keep the WiFi association in modem sleep instead of turning it off;
3. fit an external RTC/32 kHz crystal;
4. accept drift and rely on the user pressing a button (which restores NTP).

## 4. Wake and interaction

`power_saving_handle_button()` is called from the action layer **after** the
alarm handler:

- while the 1.2 s wake guard is active, every event is swallowed;
- if radios are off, the first event restores them and is swallowed;
- otherwise any button event postpones the 5 minute timer.

This prevents the wake press from also starting playback, changing volume or
skipping a track.

## 5. Known limitations

- **WiFi console unavailable in standby.** That is the intended trade-off:
  5 minutes after the last request the radio goes away. This now includes a
  playing local track — the console goes, the music continues. A button brings
  the radio back (and, by the existing wake path, stops the track).
- **Bluetooth mode is excluded.** No A2DP teardown/restore yet.
- **NTP is unavailable while asleep.** On restore, `start_wifi_portal()` calls
  `clock_on_network_connected()`, so NTP fixes the clock again.
- **Alarm precision is 10 s** because of the sleep timer.
- **An alarm is never cut by the awake-floor guard.** Under 3700 mV it runs
  audio-only: decoder and amplifier on, LED strip and radio off
  (`POWER_ALARM_ONLY_MV`). It may still brown out. The BROWNOUT boot keeps the
  radio off when an alarm is armed, and a persisted `ringing` flag re-rings
  before any clock test, so a reset mid-ring or a stale RTC still wakes the
  user. The handled minute is persisted only on a clean finish/dismiss, and a
  pending 10-minute repeat is restored from NVS.
- **A non-BROWNOUT boot is still not floor-gated.** `power_boot_guard()` only
  acts on a BROWNOUT reset, so a cold `POWERON` at ~3.4 V starts the radio. The
  running sample and the first sleep decision own that case; refusing the boot
  would strand a cell that still idles for days. A BROWNOUT boot below 3700 with
  an alarm armed is the exception: the radio is held off.
- **A weak charger can look like a flat cell for ordinary playback.** V1 has no
  VBUS/power-source sense, so a port that holds the loaded rail under 3550 mV
  for two consecutive samples stops non-alarm playback and goes to standby. An
  alarm is exempt and may brown out instead. The guard cannot tell a charger sag
  from a cell sag.
- **RTC drift** can move alarms during long standby; see §3.
- **Power has not been measured.** The expected win is large (WiFi off, 80 MHz,
  then CPU off), but the board's regulator, charger, SD card and amplifier quiescent
  currents set the floor.
- **SD card and RMT are not re-initialized after light sleep.** If the card or
  LED driver does not survive the sleep on this board, remount/re-init on wake.
- **A ring after a light sleep was silent (2026-12-09) — the amplifier was innocent.**
  The player's IIR history (`Audio.h:m_filterBuff`) had no initializer, and a player
  allocated over a heap block whose stale bytes read as NaN turns the filter chain into
  a NaN fixed point: `out = a0*x + a1*NaN + ... - b1*NaN` stays NaN, and `(int16_t)NaN`
  is -1, so every sample the decoder produces is written as one LSB of DC. Silence at a
  perfect 44.1 kHz, `drop=0`, healthy rail, healthy decoder peak. It tracked light sleep
  only because the wake path — radio teardown, the standby cue's I2S driver install and
  uninstall, the SD/telemetry churn — is what leaves those bytes behind, while a player
  built before the sleep lands on a cleaner block. `peak=written/decoded` on the
  `[AUDIO]` line is what pinned it: `1/14731` on the silent ring against `920/14731`
  for the same file played while awake (920 is `(14731>>1) * volumetable[6] >> 6`, the
  correct figure), and `1/0` on a buffer that was still silent, which put the fault on
  the filter chain rather than on the decoder or the amplifier.
- **OTA/FTP are not tracked as activity.** N4 has no OTA; FTP is disabled.

## 6. Measurements to take

| State | Where to measure | Target |
|---|---|---|
| Boot, WiFi portal open, 240 MHz | battery/rail | baseline |
| Stage 1: WiFi off, 80 MHz, LEDs off | battery/rail | largest step |
| Stage 2: light sleep, timer 10 s | battery/rail | lowest |
| Stage 2 with alarm enabled | battery/rail | same as stage 2 |
| Alarm under 3700 mV, audio-only | battery/rail | speakers only: no strip, no radio |
| Wake to portal | time | < 10 s |

Battery runtime is the integral, not the idle current: measure with a coulomb
counter or a timed discharge at a known load.

## 7. Bring-up test

1. Flash N4 over UART.
2. Open `http://echoes.local` (or the AP address) and leave it open without
   clicking. It polls, which does **not** count: at ~5 minutes the board idles
   **even though the page is still polling**:
   ```text
   [POWER] idle 300 s — radios off, CPU 80 MHz
   ```
   The page goes stale; touch the mask to bring the console back.
3. Reboot and do not open the page. The same five-minute line must appear, and the
   timed duration is the only difference the console's presence makes.
4. Wait 30 minutes:
   ```text
   [POWER] light sleep (idle 1800 s), heap ... 
   [POWER] wake cause=... time=...
   ```
   The board must stay powered (latch held) and wake every ~10 s.
5. Press either button. Expect:
   ```text
   [POWER] button wake — restoring radios
   [WIFI] Re-enabling WiFi...
   [WIFI] Reconnected: ...
   ```
   and the console back. The wake click must not start playback.
6. Set an alarm a few minutes ahead with the page closed. At the alarm:
   - the song must play;
   - the strip must be dark when it ends;
   - Wi-Fi must return;
   - the serial log must say `[POWER] wake cause=alarm` and the telemetry `WAKE`
     line must carry `cause=alarm`;
   - if nobody presses a button, the alarm must ring again 10 minutes later.
7. On a cell at ~3.6 V, with an alarm armed and the radio off:
   - the log says `[ALARM] low cell — speakers only (LEDs and radio off)`;
   - the strip stays dark, no `WIFI ev=up`, and the alarm still plays;
   - after a deliberate brownout, the boot says
     `brownout boot at … — alarm recovery: radio held off` and the alarm rings
     again without starting WiFi.

## 8. If it misbehaves

- **Board dies in light sleep** → latch hold is not effective; check
  `rtc_gpio_hold_en(latch)` and the latch pin's RTC capability.
- **No wake on button** → check `gpio_wakeup_enable` levels and that the button
  pull is present during sleep. The wake source is TOUCH1 only; PROG is a service
  button and is deliberately not armed (it is still held when a gesture fires).
- **Alarm late / wrong time** → inspect the `[POWER] wake cause/time` lines;
  RTC drift or missing time compensation.
- **Wi-Fi does not return** → `net_restore()` refused on the heap gate, or the
  station attempt is failing; check the `[NET]` lines (`AP up`, `trying slot`,
  `associated`, and the back-off message).
- **Console sleeps while open** → HTTP activity is not reaching
  `power_saving_note_http()`; every handler should call it. A poll is expected to
  do nothing.
- **Heap lower after a wake than after a boot** → something is re-registering
  routes on each radio restore. `WebServer::on()` appends; registration must be
  one-per-boot (`gesture-map-v3.md` §10.16).
