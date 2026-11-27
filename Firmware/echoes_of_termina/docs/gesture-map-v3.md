# Gesture map v3 — wall product (TOUCH1 only)

**Status:** design locked for handoff · **not implemented**
**Date:** 2026-11-27 (America/Sao_Paulo)
**Target:** `echoes-v1-n4` only — ESP32-WROOM-32 N4, 4 MB flash, no PSRAM,
no OTA, UART flashing. The 8 MB, V2 and V3 builds are **out of scope** for this
revision.
**Scope:** the button interface, boot/mode policy, network/AP console and standby
behaviour for a mask mounted on a wall, where only TOUCH1 is reachable.
**Supersedes:** the shipped two-button map in
[`two-button-ui.md`](two-button-ui.md) §9 and
[`button-operating-summary.md`](button-operating-summary.md) §4 for the wall
product. The bench map remains valid for a desk board.
**Non-goals:** audio/lightshow engine changes, new light effects, console
authentication (deferred), volume gestures.

---

## 0. Summary

One accessible input (`TOUCH1`, wired to the external-button pin) carries the
whole interface: tap = resume/play/next, hold = pause, double = lights,
triple = mode, 4 s = network/standby. Volume is console/phone only. PROG is a
service button: it is ignored for normal control except a 4 s hold that powers
the board off. The console moves to a non-blocking AP with two saved-network
slots, starts on every WiFi-mode boot, and is the configuration surface for
users who do not want to join the device to their network.

The two hard constraints that shape everything:

1. The touch module releases itself after **5 s** in normal (non-latched) mode,
   so no gesture may require more than 4 s.
2. Only TOUCH1 is reachable once the mask is on the wall, so the old
   PROG-centric transport map is invalid.

On the N4 (no PSRAM), the AP console, the decoder and the lightshow share one
internal heap; §6.8 makes that budget a test gate, not an assumption.

---

## 1. Constraints and consequences

| constraint | consequence |
|---|---|
| Only TOUCH1 reachable; GPIO0/PROG hard to reach | every user gesture lives on `EXT`; PROG is service-only |
| Touch module is battery powered, active HIGH, self-releases at 5 s | wake-on-touch from light sleep is viable; `VERY_LONG` stays at 4 s |
| No volume buttons | volume is console-only (WiFi/AP) or phone-only (BT) |
| No boot blocking | AP console starts on boot; WiFiManager's 60 s/2 min portal is removed |
| Fresh device must be configurable offline | first boot defaults to WiFi mode and AP console |
| Console has no login | AP is WPA2; console authentication is a later work package |

---

## 2. Locked decisions

| item | decision |
|---|---|
| Accessible input | TOUCH1 (`BTN_EXT`) |
| PROG | service only: 4 s = power off; everything else ignored in `controls.h` |
| Click | resume / play / next |
| Hold | pause, committed on release |
| Double | lights: none → envelope → FFT → off |
| Triple | switch mode (reboot) |
| 4 s | network/standby state machine |
| Volume | no button gesture; console slider or phone |
| Standby | stop playback, 3 s cancelable grace, sleep; wake on touch |
| 4 s in Bluetooth mode | deny with cue |
| Power off | console button, or PROG held 4 s |
| AP console | on boot, non-blocking, SSID `Echoes`, WPA2 pass `abcd1234` |
| Network slots | two saved networks, NVS, last-good first |
| First boot mode | WiFi |
| REPEAT | diagnostic only |
| Boot input guard | `millis() >= 2000`; latch driven at the top of `setup()` |

---

## 3. Input layer

### 3.1 Wiring

| name | pin | active level | note |
|---|---|---|---|
| `TOUCH1` / `BTN_EXT` | GPIO4 (`echoes-v1-n4`, V1 pinout) | press = HIGH | touch module output; battery powered |
| `PROG` | GPIO0 | press = LOW | service button, boot-strap pin |
| `latch` | GPIO13 | HIGH = board on | driven at the top of `setup()`; RTC-capable |

The N4 uses the `echoes-v1` pinout; V2/V3 pin maps are out of scope.

The touch module is battery powered, so it can keep driving the pin while the
ESP32 is in light sleep. Its normal-mode output releases after 5 s even if the
finger stays down. Do not use a latched mode for the product gestures.

### 3.2 Boot sequence

Move the latch and the button layer to the top of `setup()`, before the strip
self-test, SD mount, firmware apply and mode setup:

```text
setup()
  rtc_gpio_hold_dis(latch); pinMode(latch, OUTPUT); digitalWrite(latch, HIGH)
  log_begin()
  buttons_begin(on_button_event)          ← moved to the top
  ... rest of boot ...
  active_mode = load_mode()               ← first boot (no NVS key) = WiFi
  if WiFi: net_begin(); start_wifi_portal()
  else:    setup_bluetooth_mode()
  controls_begin()
```

`buttons_poll()` ignores input until `millis() >= BTN_BOOT_GUARD_MS` (2000 ms).
This is the “fast check” that guards the boot: a touch held through power-on
releases itself at 5 s, so a 2 s window is enough, and the user gets control
back quickly.

Two details are load-bearing:

- `buttons_begin()` already marks a pin that is pressed when configured as
  `from_boot` and swallows it until release ([`buttons.h`](../src/services/buttons.h:172)).
  Keep that.
- **At the first poll after the guard, a pin that is already pressed must also
  be marked `from_boot`** and swallowed until release. Otherwise a touch that
  started during the 2 s window would be measured from the first poll, reach
  `HOLD` at 2.6 s, and pause when the module releases at 5 s. With this check,
  a press observed at the guard boundary is treated exactly like the power-on
  press.

The guard applies after every reset, including a mode-switch reboot: 2 s of
dead input after the acknowledgement. That is intentional.

### 3.3 Timing

| constant | value | notes |
|---|---|---|
| `BTN_DEBOUNCE_MS` | 25 ms | unchanged |
| `BTN_MIN_PRESS_MS` | 50 ms | unchanged |
| `BTN_HOLD_MS` | 600 ms | unchanged |
| `BTN_REPEAT_MS` | 150 ms | emitted, logged, **ignored** by `controls.h` |
| `BTN_VERY_LONG_MS` | 4000 ms | 1 s margin under the module's 5 s release |
| `BTN_MULTI_GAP_MS` | 400 ms | unchanged; every click on EXT pays this window |
| `BTN_MAX_CLICKS` | 3 | a 4th tap stays a triple |
| `BTN_BOOT_GUARD_MS` | **2000 ms** | new; poll gate after reset |
| `STANDBY_GRACE_MS` | **3000 ms** | new; cancelable delay before sleep |
| TOUCH auto-release | ~5000 ms | hardware property, not firmware |

The module's release is consistent, so 4 s remains. A later module revision may
need `BTN_VERY_LONG_MS` retuned; keep it in one place.

---

## 4. Gesture map

### 4.1 User map

| event | idle | SD playing | SD paused | radio | Bluetooth |
|---|---|---|---|---|---|
| **click** | play last source (show or radio) | next track | resume | next favourite | AVRCP next (or play if paused) |
| **hold → release** | — | pause | — | pause | AVRCP pause |
| **double** | lights cycle | lights cycle | lights cycle | lights cycle | lights cycle |
| **triple** | switch mode | switch mode | switch mode | switch mode | switch mode |
| **4 s** | network/standby | network/standby | network/standby | network/standby | deny (cue) |

`TOUCH1` only; `PROG` never appears in this table.

### 4.2 PROG (service)

| event | action |
|---|---|
| 4 s | power off: acknowledge, red fade, `latch` LOW, then light sleep and wait for a touch |
| click / double / triple / hold / repeat | logged and ignored by `controls.h`; still visible in `BUTTON_TRACE` |

PROG is the boot-strap pin: holding it during reset enters the ROM loader.
The power-off gesture is only valid after boot.

**The off state (settled 2026-11-27).** Latch off plus **light sleep**, not deep
sleep, and no timer:

- **On battery** the rail collapses as the gate drops, so the firmware stops
  there and the device is off. The load is gone, which lets the TP4056 reach its
  end-of-charge state instead of trickling into a running board.
- **On USB** the 5 V path keeps the rail up, so the board survives in light sleep
  with the gate low. A touch on `TOUCH1` wakes it, the gate is re-asserted and the
  board restarts. Deep sleep cannot do this — it has no way back without
  unplugging — which is why it was replaced.
- Only `TOUCH1` is a wake source. PROG is still held when the gesture fires, so a
  low-level wake on it would trigger immediately.
- No timer wake: "off" must not come back on its own.

### 4.3 Semantics

- **Click = resume / play / next.** If paused, resume. If nothing is loaded,
  play the last source (persisted), defaulting to a standalone show. If
  playing, advance: next track, next radio favourite, or AVRCP next.
- **Hold = pause on release, never resume.** `HOLD` sets `pause_pending`;
  ignore `REPEAT`; on `RELEASE` after a hold, pause once and clear. `VERY_LONG`
  clears `pause_pending` so a 4 s network/standby attempt does not pause first.
  This replaces the volume ramp's “undo the ramp” rule.
- **Double = lights.** Cycle `LED_ANIM_NONE → ENVELOPE → FFT → off`. The fourth
  state is a **session-only** brightness override, not a new `anim` enum value
  and not a persisted setting; the strip shows 1/2/3 blue blinks and 4 blinks
  then dark. The next double restores the level and returns to `NONE`. The
  portal's `anim=0..2` contract is unchanged.
  - **Do not call `set_led_brightness(0)` for this state.** That setter writes
    `leds/bright` to NVS ([`led_config.h`](../src/services/led_config.h:239)),
    so a fourth tap would make every later boot come up dark with the console
    reporting `bright: 0` — on a mask that is already on a wall, with no
    recovery but the console. Drive `majora.setBrightness(0)` directly and keep
    the previous level and the override flag in RAM; a power cycle then returns
    at the saved level, which is the correct default for a wall product.
  - The override has to be re-applied after any code path that recomputes
    brightness (`_led_apply()`, `set_led_count()`), and cleared by the next
    double.
- **Triple = switch mode.** Persist, acknowledge (3 white flashes + arpeggio),
  reboot. This is the only way out of Bluetooth mode, which has no console.
- **4 s = network/standby.** See §6.4.

Three implementation notes that are easy to miss:

- **Pause must be idempotent.** The radio uses `_radio_toggle_pause()` and BT
  uses AVRCP play/pause; the hold action needs a pause-only call so a hold on an
  already-paused source cannot resume it.
- **Resume works with WiFi up.** The console's `/api/pause` already calls
  `_audio_resume()` directly, without the button-path guard, so pause/resume is
  proven with the portal connected. The button map uses the same path: remove
  the `Resume blocked — WiFi is on` branch in `audio_toggle_pause()`
  ([`wifi_portal.h`](../src/services/wifi_portal.h:5233)), or stop calling the
  guarded wrapper. The memory work that keeps WiFi up during SD playback is
  what makes this acceptable; listen for choppiness on the N4 before calling it
  done.
- **Lights-off ordering.** `setBrightness(0)` scales the overlay too, so run the
  four confirmation blinks at the current brightness first and apply brightness
  0 only after the overlay ends. On the way back, restore brightness before the
  confirmation blinks.

### 4.4 Code that goes away

Remove, not merely unbind:

- `CTRL_VOLUME_STEP_PERCENT`, `ctrl_volume_step()`, `ctrl_ramp_active`,
  `ctrl_ramp_start_percent`, `ctrl_ramp_first_step`, `ctrl_ramp_undo()`.
- The `RELEASE`-persists-volume branch.
- Button-side `CUE_VOLUME_TICK` and `ui_show_volume()` calls (the console keeps
  the volume model; the overlay volume mode becomes unused and may be removed).
- The PROG click/hold/VERY_LONG transport bindings.

### 4.5 Feedback

| action | strip | cue |
|---|---|---|
| next track | 1 short blue blink | `CUE_NEXT` |
| next radio favourite | N blinks (N = favourite index) | `CUE_CONFIRM` |
| resume | — | `CUE_PLAY` |
| pause | 2 short white blinks | `CUE_PAUSE` |
| lights none/envelope/FFT | 1/2/3 blue blinks | `CUE_CONFIRM` |
| lights off | 4 blue blinks, then dark | low `CUE_CONFIRM` |
| mode switch | 3 white flashes, blocking | `CUE_MODE` arpeggio |
| reconnect / AP | 2 green blinks / 2 amber blinks | `CUE_WIFI_OK` / `CUE_AP_UP` |
| standby | 3-blink countdown, fade | `CUE_CONFIRM` |
| wake | 1 blink | `CUE_WIFI_OK` or AP cue |
| power off | red fade | `CUE_CONFIRM` |
| denied | 1 red blink | `CUE_DENY` |

Cues are only audible when the audio path is free; the strip is the always-on
channel. Keep every handler non-blocking except the mode-switch acknowledgement
and the power-off fade.

---

## 5. Modes and boot

- **First boot defaults to WiFi** when NVS has no `device/mode` key. After the
  user chooses Bluetooth from the console, the choice persists.
- **WiFi mode:** AP console starts on boot (non-blocking). If saved networks
  exist, a polled STA attempt runs; on success the console is also reachable on
  the LAN, and NTP starts (OTA is unavailable on the N4). On failure the AP
  remains.
- **Bluetooth mode:** A2DP sink; no WiFi, no console. Triple-click returns to
  WiFi at any time, including from boot after the 2 s guard.
- **Console button** (“Switch to Bluetooth”) saves, acknowledges and reboots.
  There is no console in Bluetooth mode, so the reverse direction stays on
  triple.

```text
load_mode()
  ├─ no key ──────────────► MODE_WIFI (first boot)
  └─ saved ──────────────► saved mode

WiFi mode
  ├─ AP console up immediately
  ├─ no slots ───────────► stay AP (skip STA)
  └─ slots ──────────────► try last, then other
        ├─ success ──────► STA console + NTP (no OTA on N4); AP closes after grace
        └─ failure ──────► AP console remains
```

---

## 6. Network and AP console

### 6.1 Non-blocking boot

WiFiManager's `autoConnect()` and its 60 s (previously 2 min) blocking timeout
are removed. The AP is started directly with `WiFi.softAP()` and the HTTP
server is pumped from `loop()`, so boot is never delayed by a portal wait.
The STA attempt is also a polled state machine; it must not block the loop, or
the AP page freezes during association.

If AP+STA coexistence does not fit the heap, use the **AP-only fallback**:
stop the AP, run the STA attempt, restart the AP on failure. The console
blips for a few seconds; that is acceptable.

### 6.2 Two saved networks

NVS namespace `net`:

| key | meaning |
|---|---|
| `ssid0`, `pass0` | slot 0 |
| `ssid1`, `pass1` | slot 1 |
| `last` | last-good slot (0/1) |
| `ap_ssid` | default `Echoes` |
| `ap_pass` | default `abcd1234` |

Migrate the existing single `wifi/ssid` + `wifi/password` into slot 0. Boot
tries `last`, then the other slot. The console shows both slots, the active
one, RSSI, STA IP and AP IP, with save/forget/connect.

### 6.3 AP console

- Address: **`192.168.4.1`**. Do not depend on `echoes.local` on the AP; mDNS
  may not resolve from the phone. Publish the IP in the docs and in the console.
- WPA2, SSID `Echoes`, password `abcd1234` by default; changeable in the
  console and stored in NVS. Never an open AP: the console has no login yet, so
  the AP password is the only gate to audio, files and firmware.
- AP start is non-blocking and plays `CUE_AP_UP`.
- The portal must be AP-aware: use `WiFi.softAPIP()` for the address, skip
  `clock_on_network_connected()` without a STA, and split the power-saving
  note into AP-up and STA-up.

### 6.4 4 s state machine

| state | 4 s action |
|---|---|
| Bluetooth mode | deny (cue) |
| STA connected | **standby** (§7) |
| AP up, no STA attempt running | **standby** |
| STA down, AP down, saved slots | reconnect (`last` → other), bounded; success → STA; failure → start AP |
| STA down, AP down, no saved slots | start AP |
| radios off / asleep | wake; first press swallowed until release |

This matches “WiFi down → try reconnect, else create AP; WiFi up → standby”.
The AP-up row is deliberate: without it, 4 s would be a no-op in the state a
fresh device lives in, and there would be no button path to standby from AP.

### 6.5 Inactivity and power saving

- **5 minutes without user HTTP activity** (background polls do not count) →
  AP/STA radio off, CPU 80 MHz, strip dark.
  - **One window, 5 minutes.** The current 10-minute extended window once a
    console page has been served (`POWER_SAVING_RADIO_IDLE_PAGE_MS`,
    [`power_saving.h`](../src/services/power_saving.h:38)) is removed in v3: a
    wall mask must not stay awake because a tab was opened once. The console is
    cheap to bring back (a press restores the AP), so the longer window buys
    nothing and hides the idle behaviour.
- **30 minutes** → light sleep, 10 s timer + GPIO wake on TOUCH1.
- **Wake and open are the same path:** after an idle timeout or standby, any
  press restores the network — AP if no STA, STA if a saved network is
  available — and the press is swallowed. The 4 s gesture is the explicit
  opener while awake with AP/STA down. Because the AP is non-blocking, the wake
  press can start it immediately; do **not** require a 4 s hold to bring the
  console back.
- `wifi_enable()` becomes `net_restore()`; the power-saving wake path and the
  AP idle timeout both use it.
- AP start resets the idle timer; AP up must not be reported as “network up”
  in the STA sense.

### 6.6 Console additions

| surface | change |
|---|---|
| Network card | scan, slot 0/1, save/forget/connect, AP SSID/password, STA/AP IP, RSSI, active slot |
| Mode card | “Switch to Bluetooth” → save + ack + reboot |
| Power card | “Power off” with confirmation **and** “Reboot”. Neither exists in the `/control` page today — only the endpoint ([`wifi_portal.h`](../src/services/wifi_portal.h:5069), handler at [`:4175`](../src/services/wifi_portal.h:4175)) — so both buttons are new, not a rewire. |
| Status | show AP IP when in AP, STA IP when connected, and a clear “offline” state |
| Login | **not in this version**; note the risk on the page |

### 6.7 Degraded / offline mode

- No STA → no NTP: manual clock, alarm still works from SD.
- No internet → radio unavailable; hide or disable the card with a reason.
- “Check for updates” needs the browser's internet; SD file management
  (upload/download/mkdir/rename/delete) works over the AP.
- **N4 has no OTA slot:** `/api/stage-firmware`, `/api/firmware/apply` and
  ArduinoOTA are compiled out or return 501, and a `/firmware.bin` on the card
  is ignored. Firmware updates are UART-only; do not promise console or OTA
  upload on this target.

### 6.8 N4 heap budget (must be measured)

The N4 is a 4 MB module with **no PSRAM** and a 12-LED bench strip; the
`echoes-v1-n4` env also sets `-DSTRESS_TEST=1` and `-DECHOES_WIFI_TX_DBM=11`
(bench-only). The AP console adds `softAP` + WebServer + mDNS on top of the
portal, so AP+STA is the first thing to measure; AP-only is the accepted
fallback.

Measure `ESP.getFreeHeap()` / `/api/status` `heap` at:

1. end of `setup_ESP32()` (baseline, before the radio)
2. AP up (`softAP` + `start_wifi_portal()` + mDNS)
3. AP+STA after association
4. console page + `/api/status` poll
5. player created (`new Audio`)
6. SD show loaded (`.echoes`, 12 LEDs)
7. radio starting, if tested (no PSRAM: internal ring only)
8. before AP teardown at 5 min idle
9. after standby wake

Existing gates to compare against: `WIFI_MIN_HEAP_KB` 70,
`RADIO_START_MIN_HEAP_KB` 75, `RADIO_DECODE_MIN_HEAP_KB` 45,
`SD_KEEP_WIFI_AUDIO_KB` 70, `SD_KEEP_WIFI_SHOW_KB` 85,
`SD_KEEP_WIFI_MAX_LEDS` 56. Acceptance: the AP console + STA + idle must stay
above the WiFi gate with margin; if not, take the AP-only fallback and record
the number. Add the measured figures to this document before changing the map.

### 6.9 Bench workflow for the next agent

- Device: N4 on **COM7**, STA console at `http://192.168.2.143` or
  `http://echoes.local`; AP console at `http://192.168.4.1` (SSID `Echoes`,
  pass `abcd1234`).
- Flashing is the owner's: `pio run -e echoes-v1-n4 -t upload --upload-port COM7`.
  No OTA; budget a UART flash for every iteration.
- **Reset command:** `POST /api/reboot` already exists
  ([`wifi_portal.h`](../src/services/wifi_portal.h:4175)). Expose it as a
  “Reset board” button on `/control` and document
  `curl -X POST http://192.168.2.143/api/reboot`. Give it a distinct pre-reset
  log/telemetry marker so a monitor window can be aligned; the current line is
  `[PORTAL] Reboot requested`.
- Monitoring: attach `pio device monitor -p COM7 -b 115200` only for the boot
  window; trigger the reset over HTTP first, then attach, then release the
  port. Do not hold COM7.
- Logs: telemetry is opt-in; `/api/logs` and `/Echoes/logs` on the SD card are
  the fresh capture surface. The old logs were cleared; download a run's logs
  through the file browser rather than keeping the UART open.
- The owner can provide console reads; the agent should not need COM7 except
  for a flash.
- The owner has already observed issues in the current build. Write them down
  here before changing the map, and reproduce them with the reset + log
  workflow above.

---

## 7. Standby

Triggered by 4 s in the states listed in §6.4.

| t | event |
|---|---|
| 0 s | 4 s gesture fires; acknowledge; start 3 s grace |
| 0–3 s | any **new press** cancels; playback and radios unchanged |
| 3 s | stop audio (`audio_stop_all`), radios off (`wifi_disable_for_show`), CPU 80 MHz, strip dark |
| 3 s+ | `_power_sleep()`: light sleep, 10 s timer, GPIO wake on TOUCH1, latch held |
| wake | first press swallowed; `net_restore()` (AP or STA); **do not resume playback**; wake cue |

Rules:

- Cancel on a **new raw press**, not on the burst events: a `CLICK` is only
  emitted after the 400 ms window, so a press at 2.9 s would otherwise be
  confirmed after the device has already slept. Add a small accessor such as
  `buttons_pressed_mask()` and poll it during the grace. Do not cancel on
  `REPEAT` or on the `RELEASE` of the same 4 s press; the hold's own tail must
  not cancel the standby.
- Do not enter standby while an alarm is ringing or a firmware update is in
  progress; deny with a cue.
- Bluetooth mode: deny (A2DP teardown/restore is not implemented).
- The battery-powered touch module keeps driving the pin during light sleep;
  verify the wake pulse on the bench. Its 5 s release is longer than the wake
  detection needs.
- The alarm's 10 s timer wake still runs; a due alarm follows the existing
  alarm path with the radio off.

---

## 8. Implementation plan

### 8.1 Work packages

| # | package | files |
|---|---|---|
| 0 | Latch + `buttons_begin()` at the top; `BTN_BOOT_GUARD_MS` 2000; first-poll `from_boot`; REPEAT diagnostic | `main.cpp`, `buttons.h` |
| 1 | New map; pause-on-release; remove volume ramps; PROG 4 s power off; lights-off 4th state; `buttons_pressed_mask()` for the standby cancel | `controls.h`, `buttons.h`, `ui_feedback.h` |
| 2 | First boot WiFi; console “Switch to Bluetooth”; keep triple; fix stale comments | `mode_manager.h`, `wifi_portal.h` |
| 3 | Remove WiFiManager; `net_begin`/`net_restore`/`net_poll`; two slots + migration; AP on boot; AP-only fallback | `wifi_settings.h`, `power_saving.h`, `mode_manager.h` |
| 4 | AP-aware portal; network card/API; AP IP/mDNS; degraded cards; 5 min inactivity | `wifi_portal.h` |
| 5 | Standby: 3 s cancelable grace; `power_saving_sleep_now()`; wake on touch; restore network, not playback | `controls.h`, `power_saving.h` |
| 6 | Console power-off, mode and **reset** endpoints/buttons; red fade; pre-reset marker | `wifi_portal.h` |
| 7 | Cues: AP_UP on `ap_start`, WIFI_OK/FAIL, standby countdown, pause/lights | `audio_cues.h`, `ui_feedback.h` |
| 8 | Docs: rewrite the two gesture docs, update radio/power/console notes, fix drift | `docs/*.md` |
| 9 | N4 heap instrumentation and measurement (boot, AP, AP+STA, player, show, idle) | `main.cpp`, `wifi_portal.h`, `power_saving.h` |

### 8.2 Do not

- Do not reintroduce volume gestures or ramps.
- Do not use WiFiManager's blocking portal.
- Do not rely on `echoes.local` for AP setup.
- Do not add a 10 s gesture; the module releases at 5 s.
- Do not read buttons before the 2 s guard, or let a press during the guard
  become a hold.
- Do not write NVS on repeat/tick paths.
- Do not make PROG part of the user map.
- Do not ship an open AP.
- Do not test OTA or `/api/stage-firmware` on the N4; it has no OTA slot and
  returns 501. Flash over UART.
- Do not hold COM7; reset over HTTP, attach the monitor only for the boot
  window.

### 8.3 Invariants

1. No user action requires PROG; only power-off uses it, as a service gesture.
2. No gesture depends on more than 4 s of touch.
3. The first press after a standby wake does nothing until release.
4. A hold that becomes `VERY_LONG` leaves no pause behind.
5. AP console is WPA2, never open, and recoverable with a touch after idle.
6. Mode switch remains reachable from Bluetooth (no console there).
7. Boot reads no buttons before 2 s; the latch is driven first.
8. Alarm and standby precedence stay above the gesture map.

### 8.4 Pre-implementation audit (2026-11-27)

The map was checked line by line against the tree before any code changed. The
verdict on the status line is correct — **none of §8.1 is implemented**:
`BTN_BOOT_GUARD_MS`, `buttons_pressed_mask()`, `STANDBY_GRACE_MS`,
`net_begin`/`net_restore`/`net_poll` and `pause_pending` do not exist anywhere,
WiFiManager is still the only network path, and the two-button map is still
bound in `controls.h`.

What the audit added to the plan — each of these is work the map promised but
the code has nowhere, so none of them is a rename:

| # | the map says | the tree has | what it costs |
|---|---|---|---|
| 1 | click = “next radio favourite”, N blinks (§4.1, §4.5) | favourites load/save only; **no advance-to-next action**, and `_radio_open()` connects inline | a new action, queued through the existing `radio_pending` mechanism so the handler stays non-blocking |
| 2 | click from idle plays “the last source (persisted)” (§4.3) | `radio_url` is RAM-only; `ctrl_play_from_idle()` always picks a **random** show | a new NVS key for the last source, and `ctrl_play_from_idle()` branches on it |
| 3 | hold = pause, idempotent (§4.3) | `audio_toggle_pause()` and `_radio_toggle_pause()` only toggle; resume is refused while WiFi is up ([`wifi_portal.h`](../src/services/wifi_portal.h:5235)) | pause-only wrappers for the SD player and the radio, plus removing the guard |
| 4 | §6.1 “polled STA state machine” | `wifi_enable()` blocks up to 10 s (40 × 250 ms) | package 3 is a rewrite of the connect path, not a rename of `wifi_enable()` |
| 5 | §6.6 “existing **Reboot** stays” | `/control` has no Reboot and no Power-off button; only the endpoints | both buttons are new |
| 6 | PROG 4 s powers off (§4.2) | nothing drives `latch` low; boot only drives it high | new code, plus a bench check: with USB attached the 5 V rail may bypass the PMOS latch, in which case “power off” only works on battery |
| 7 | §5 keeps the AP up when no network is found | `setup_wifi_mode()` falls back to **Bluetooth** | the fallback goes away, and with it a documented boot behaviour |
| 8 | lights off = brightness 0, saved level (§4.3) | `set_led_brightness()` persists to NVS | amended in §4.3 above: session-only override |

Decisions taken with the owner on 2026-11-27, now part of the map:

- **Lights-off is session-only.** `leds/bright` in NVS is never written by the
  gesture; a power cycle returns at the saved level. (§4.3)
- **One idle window: 5 minutes.** The 10-minute “page seen” window is removed.
  (§6.5)
- **Phase 1 lands first, on today's network stack**, and is bench-tested before
  the AP/`net_*` rewrite starts — so the wall gestures can be judged on the
  device while the portal still behaves as it does today.
- The WIP console/telemetry/release tree was committed as `f0d2aba` before v3
  work began, so the v3 diffs are reviewable on their own.

Anchors in §11 were re-checked against the tree in the same pass: `main.cpp:72`
was wrong (the latch is `main.cpp:25`, `buttons_begin()` `main.cpp:33`) and the
drift list was missing the volume commentary in `buttons.h` / `controls.h`.

### 8.5 Phase 1 bench pass (build 23)

What landed: the input layer (§3), the gesture map (§4) except the 4 s state
machine, pause-on-release, the fourth lights state, PROG 4 s power-off with the
light-sleep off state (§4.2), the TX cap on the wake path, and the portal-side
transport commands. The 4 s gesture still does the old "bring the radio back"
until phase 4.

Flash (UART only): `pio run -e echoes-v1-n4 -t upload --upload-port COM7`.
Confirm build 23 on the console (`/api/info`, `"build":23`) — 22 was the map
without the power fixes, so the number is the only way to tell them apart.

| # | do | expect |
|---|---|---|
| 1 | hold TOUCH1 through power-on, keep the finger down until it lets go | `[BTN] EXT ... PRESSED AT BOOT (ignored until release)`, `first poll at N ms (guard 2000 ms) — ...` (the boundary is the end of setup, ~3.7 s on the bench), then `release after boot press ... ignored`. **No pause, no blink.** |
| 2 | touch at ~1.5 s during boot and hold 6 s | same adoption: no `hold`, no pause at the module's 5 s release |
| 3 | click while a show plays | `[CTRL] next track`, 1 blue blink, `CUE_NEXT` |
| 4 | pause, then click | `[CTRL] resumed (SD player)` **with WiFi still up** — no `Resume blocked` line |
| 5 | click on a playing radio | `[CTRL] radio favourite N queued`, N blue blinks, `CUE_CONFIRM` |
| 6 | idle click → show, then let the radio play once, then idle click again | second idle click leaves `last source: radio` in play: it logs `idle click — restarting the radio (favourite N)`, not a random show |
| 7 | hold 1 s, release | `[CTRL] paused (SD player)`, 2 white blinks, `CUE_PAUSE` |
| 8 | hold 1 s on an already-paused source, release | silent: no blink, no `paused` line |
| 9 | hold 4.2 s (until the module releases) | `4 s` branch only (`restoring the radio` in WiFi, `denied` in Bluetooth); the release must **not** print `paused` |
| 10 | double ×4 | envelope (2 blinks) → fft (3) → off (4 blinks then dark) → on (1 blink, `none`). `/api/status` `bright` unchanged at the saved level; reboot comes back lit |
| 11 | PROG 4 s on battery | red fade → `power off — latch LOW, touch to wake if USB stays` → power gone. Touch: nothing (no rail). Reconnect USB: normal boot. The TP4056 should report end of charge without a load |
| 12 | PROG 4 s on USB | same fade and log, then `touch while off — latch re-asserted, restarting` on a touch, and a clean boot. No `rst:0x1` |
| 13 | let it idle 30 min, then touch to wake | `[WIFI] TX power capped at 11 dBm until connected` → `[WIFI] Reconnected: …` → full power restored. **A `rst:0x1 (POWERON_RESET)` here is the bug of §10.11, not a pass** |
| 14 | any hold | no volume change anywhere: no `[CTRL] volume` line except the boot one |

`-DBUTTON_TRACE=1` local env for the raw-edge pass: `first poll`, the adopted
press, REPEAT still emitted and ignored, PROG clicks logged as ignored.

---

## 9. Test matrix

| area | test |
|---|---|
| Boot | hold touch through power-on → ignored; first action after 2 s; latch holds through reset |
| First boot | WiFi mode, AP `Echoes`, `192.168.4.1`, no STA attempt |
| Saved net | STA connects; AP closes after grace; bad creds → AP; two slots fail over |
| AP idle | 5 min no user HTTP → AP off; touch → AP back; 30 min → light sleep; touch → wake |
| 4 s | STA up → standby; press during 3 s grace cancels; sleep; touch wakes; network restored; no playback |
| 4 s | AP up → standby; STA down + saved → reconnect/AP; no slots → AP; BT → deny |
| Map | idle click plays; paused click resumes **with WiFi connected**; playing click next (SD/radio/BT); hold pauses; release after 4 s does not pause |
| Lights | double cycles 1/2/3 blinks; 4th = dark; next press restores |
| Mode | triple toggles both directions; console “Switch to Bluetooth” reboots; BT triple returns to WiFi |
| Service | PROG 4 s powers off; console power-off with confirm; `BUTTON_TRACE` suppresses |
| Console in AP | file upload, manual clock, alarm; no OTA/stage-firmware; radio/NTP cards disabled |
| Heap | measure the nine points in §6.8 on the N4; AP+STA above `WIFI_MIN_HEAP_KB`; AP-only fallback if not |
| Reset | `POST /api/reboot` marker; monitor attaches only for the boot window; COM7 released |
| N4 firmware | `/api/stage-firmware` 501; `/firmware.bin` ignored; UART flash only |
| Hardware | measure 5 s release; triple/double reliability; touch wake from light sleep; AP+STA heap; AP range |

---

## 10. Risks and open items

1. **Triple-click is the only BT → WiFi path.** It works from boot after the
   2 s guard; test it on the touch module. If it is unreliable, the fallback
   has to be a PROG service gesture, because 4 s in BT is denied.
2. **Touch wake** — the module is battery powered, which resolves the power
   concern; still verify it drives the pin during light sleep and that the
   wake pulse is long enough.
3. **AP+STA coexistence** may not fit the heap; the AP-only fallback is
   accepted.
4. **Console login is deferred.** Until it exists, the WPA2 AP password is the
   only gate; the default `abcd1234` is weak and shared. Document it and plan a
   per-device password or login.
5. **AP grace policy** after a successful STA join (30 s, or until the last
   client leaves) is not settled; pick one and document it.
6. **2 s boot guard:** the first-poll `from_boot` check is mandatory, or a
   touch during the guard becomes a hold and pauses at release.
7. **1 s margin** between `VERY_LONG` (4 s) and the module release (5 s) is
   measured and accepted; revisit if the module changes.
8. **First boot WiFi** changes bench behaviour: a board that used to come up as
   a Bluetooth speaker now comes up as an AP console until configured or
   switched.
9. **400 ms click window** now applies to every user click (the only button).
   Acceptable for next/resume; tunable later if it feels slow.
10. **PROG 4 s power-off** is a service gesture on the boot-strap pin; holding
    it during reset still enters the ROM loader. The off state is light sleep
    with the latch low (§4.2): on USB a touch brings it back, on battery the rail
    is gone. The one thing it cannot survive is a USB-only board whose touch
    module stops driving the pin — there is no console and no timer in that
    state, so `TOUCH1` is the single way out. Worth a deliberate bench test.
11. **The wake path used to brown out.** Bench log, 2026-11-27 13:15: a 30-minute
    light-sleep wake restored the radio and the board took a `POWERON_RESET`
    (`boot:0x7` download, then `0x1f`) — i.e. the rail dropped far enough to
    reset the chip, at 4.18 V, at the moment the radio started. The boot path
    caps TX at `ECHOES_WIFI_TX_DBM` (11 dBm) for association; `wifi_enable()`,
    the wake path, did not. It now applies the same cap and restores 19.5 dBm on
    connect. **Not confirmed as the root cause** — the build that produced that
    log also contains a 1200 ms "soft-start" / rail-check streak that is not in
    this tree, so the two need reconciling before the next flash. Verify by
    waking from idle and watching for `rst:0x1` vs a clean `[WIFI] Reconnected`.
11. **N4 heap is unmeasured.** AP+STA+console may not fit without PSRAM;
    measure the nine points in §6.8 and take the AP-only fallback if the idle
    console falls below `WIFI_MIN_HEAP_KB`. The bench image also has
    `STRESS_TEST=1` and a 12-LED strip, so it does not represent the wall mask.
12. **No OTA on the N4.** Every iteration is a UART flash; the console cannot
    update this target (`/api/stage-firmware` returns 501) and a
    `/firmware.bin` on the card is ignored.

---

## 11. Appendix — code anchors and doc drift

Current anchors (pre-v3):

| item | location |
|---|---|
| latch drive + `buttons_begin()` | [`main.cpp`](../src/main.cpp:25) (latch), [`:33`](../src/main.cpp:33) (buttons) |
| gesture constants and wiring | [`buttons.h`](../src/services/buttons.h:86) |
| `from_boot` / poll | [`buttons.h`](../src/services/buttons.h:172) |
| current two-button map | [`controls.h`](../src/services/controls.h:419) |
| volume ramp to remove | [`controls.h`](../src/services/controls.h:101) |
| mode persistence / switch | [`mode_manager.h`](../src/services/mode_manager.h:31) |
| WiFiManager portal to remove | [`wifi_settings.h`](../src/services/wifi_settings.h:78) |
| portal start (STA-only) | [`wifi_portal.h`](../src/services/wifi_portal.h:5020) |
| `wifi_enable()` → `net_restore()` | [`wifi_portal.h`](../src/services/wifi_portal.h:5495) |
| standby constants / wake guard | [`power_saving.h`](../src/services/power_saving.h:37) |
| blink cap (4) | [`ui_feedback.h`](../src/services/ui_feedback.h:78) |

Known drift to fix while implementing:

- `mode_manager.h:19` and `buttons.h:90` still say “triple-click PROG” /
  “reboot-class hold”.
- `web-radio.md:129` documents double-click = reconnect and next/previous as
  logged no-ops; that belongs to an earlier single-button map and must not be
  carried into v3. In v3, radio advance is `click` and radio reconnect is the
  network/standby state machine.
- `two-button-ui.md:85` shows a PROG triple from the earlier map; the shipped
  map uses EXT triple.
- `two-button-ui.md` §3 says playback always needs WiFi down; the code now
  keeps it up for ≤56 LEDs and enough heap.
- `power-saving.md` describes the WiFiManager portal and the old button wake;
  it needs the AP console and 2 s guard notes.
- **The volume map is documented in more places than the table.** Checked
  against the tree on 2026-11-27, these all describe the ramp and must go with
  it: [`buttons.h`](../src/services/buttons.h:33) (the ladder walkthrough calls
  REPEAT “what a volume ramp runs on”) and [`:88`](../src/services/buttons.h:88)
  (“press-and-hold starts here (volume ramps)”);
  [`controls.h`](../src/services/controls.h:18) (the file header table) and
  [`:527`](../src/services/controls.h:527) (the `[CTRL] map:` lines printed at
  boot); `two-button-ui.md` §9 and `button-operating-summary.md` §4.
- **Default mode is still Bluetooth.** `mode_manager.h:48` defaults
  `load_mode()` to `MODE_BLUETOOTH` when there is no key; §5 makes first boot
  WiFi, so the default changes with the map, not with the docs.
