# Power saving / standby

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

```text
no SD player playing or paused
no authored lightshow
no alarm ringing
no user HTTP activity for 5 minutes
no Bluetooth client
```

A **paused** player keeps the decoder and its I2S DMA buffers, so it is treated
as active. A player that exists but has stopped is not: the first stage releases
it with `audio_stop_all()`.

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
| 5 min | Radios off, CPU 80 MHz, strip cleared | Removes the largest idle consumer: WiFi |
| 30 min | Light sleep, wake on TOUCH1 or 10 s timer | CPU and digital peripherals clock-gated |

The same state is reachable on demand: the **4 s gesture** enters standby after a
3 s cancelable grace (`gesture-map-v3.md` §7), and the console's **Power off**
button does it immediately (§4.2 of the same note).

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
re-enables WiFi.

## 3. Time and alarms across sleep

Light sleep preserves RAM, so the clock and alarm state survive. System time is
normally compensated by the core; the prototype also:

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
  5 minutes after the last request the radio goes away. A button brings it back.
- **Bluetooth mode is excluded.** No A2DP teardown/restore yet.
- **NTP is unavailable while asleep.** On restore, `start_wifi_portal()` calls
  `clock_on_network_connected()`, so NTP fixes the clock again.
- **Alarm precision is 10 s** because of the sleep timer.
- **RTC drift** can move alarms during long standby; see §3.
- **Power has not been measured.** The expected win is large (WiFi off, 80 MHz,
  then CPU off), but the board's regulator, charger, SD card and amplifier quiescent
  currents set the floor.
- **SD card and RMT are not re-initialized after light sleep.** If the card or
  LED driver does not survive the sleep on this board, remount/re-init on wake.
- **OTA/FTP are not tracked as activity.** N4 has no OTA; FTP is disabled.

## 6. Measurements to take

| State | Where to measure | Target |
|---|---|---|
| Boot, WiFi portal open, 240 MHz | battery/rail | baseline |
| Stage 1: WiFi off, 80 MHz, LEDs off | battery/rail | largest step |
| Stage 2: light sleep, timer 10 s | battery/rail | lowest |
| Stage 2 with alarm enabled | battery/rail | same as stage 2 |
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
   - Wi-Fi must return.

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
