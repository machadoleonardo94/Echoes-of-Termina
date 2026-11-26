# Power saving / standby

**Status:** prototype implemented for the N4 development board. Not measured on
hardware yet; timings and current figures are targets, not results.

The monitor lives in [`power_saving.h`](../src/services/power_saving.h) and is
called once per `loop()` from `main.cpp`. It is enabled by
`POWER_SAVING_ENABLE` (default `1`).

---

## 1. What counts as idle

```text
no SD player playing or paused
no authored lightshow
no alarm ringing
no portal activity for 5 minutes (10 minutes once a page has been served)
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
every 5 s — are **not** activity. They mark the console as "seen" (which selects
the 10 minute window) but do not reset the timer, so a forgotten tab cannot hold
the board awake forever: ten minutes after the last click, radios drop anyway and
the page goes stale until a button wakes the board. With no page ever served, the
window is five minutes.

The monitor runs in WiFi mode only. In Bluetooth mode the A2DP sink owns I2S and
has a different teardown/restore path; sleeping there is a separate job.

## 2. Stages

| Idle time | Action | Expected effect |
|---|---|---|
| 5 min (10 with a page seen) | Radios off, CPU 80 MHz, strip cleared | Removes the largest idle consumer: WiFi |
| 30 min | Light sleep, wake on button or 10 s timer | CPU and digital peripherals clock-gated |

### Stage 1 — radios off

- `wifi_disable_for_show()` stops OTA, the portal, mDNS and WiFi.
- `setCpuFrequencyMhz(80)`.
- `majora.clear()` + `show()`.
- A stopped player is released first.

The device is **not reachable over WiFi** after this point. Either button wakes
it: a button event runs `_power_restore()`, which sets 240 MHz, calls
`wifi_enable()` and starts a 1.2 s guard so the wake press cannot also play or
skip.

### Stage 2 — light sleep

- `esp_light_sleep_start()` with a 10 s timer and GPIO wake on both buttons.
- `PROG` wakes on LOW, `EXT` on HIGH; per-pin `gpio_wakeup_enable` is used
  because the two buttons have opposite polarity.
- The power-latch pin (`latch`) is held with `rtc_gpio_hold_en()` across the
  sleep. Without that hold the PMOS latch can release and the board powers off.
- On wake: release the hold, disable the wake sources, `rtc_gpio_deinit()` the
  button pads, re-run `buttons_begin()`, restore 240 MHz.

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
2. Open `http://echoes.local` and leave it open without clicking. The 10 minute
   window applies; at ~10 minutes the board must idle **even though the page is
   still polling**:
   ```text
   [POWER] idle 10 min — radios off, CPU 80 MHz
   ```
   The page goes stale; press a button to bring the portal back.
3. Reboot and do not open the page. After 5 minutes:
   ```text
   [POWER] idle 5 min — radios off, CPU 80 MHz
   ```
   The portal must disappear.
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
  pull is present during sleep.
- **Alarm late / wrong time** → inspect the `[POWER] wake cause/time` lines;
  RTC drift or missing time compensation.
- **Wi-Fi does not return** → `wifi_enable()` sees a heap/credential failure;
  check `[WIFI]` lines.
- **Console sleeps while open** → HTTP activity is not reaching
  `power_saving_note_http()`; every handler should call it.
