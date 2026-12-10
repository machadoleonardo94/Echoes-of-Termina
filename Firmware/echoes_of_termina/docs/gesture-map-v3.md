# Gesture map v3 — wall product (TOUCH1 only)

> **Status:** current · verified 2026-11-27 · owner firmware

**Status:** **implemented** — build 38, 2026-11-27. Every package in §8.1 has
landed and, except the deferred items listed in §10, has been exercised on the
bench. The design sections below were written first and the "landed in build N"
notes were added as each package went in; where they disagree with an earlier
draft, the later note wins.
**Date:** 2026-11-27 (America/Sao_Paulo)
**Target:** `echoes-v1-n4` only — ESP32-WROOM-32 N4, 4 MB flash, no PSRAM,
no OTA, UART flashing. The 8 MB V2 build is **out of scope** for this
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
| PROG | service only: 4 s = off state (sleep); everything else ignored in `controls.h` |
| Click | resume / play / next |
| Hold | pause, at 600 ms |
| Double | lights: none → envelope → FFT → off |
| Triple | switch mode (reboot) |
| 4 s | network/standby state machine |
| Volume | no button gesture; console slider or phone |
| Standby | stop playback, 3 s cancelable grace, sleep; wake on touch |
| 4 s in Bluetooth mode | deny with cue |
| Sleep (standby) | console Sleep button, or TOUCH1 held 4 s |
| Off state (1 h monitor) | PROG held 4 s |
| Power off | console Power off button: latch LOW, true off |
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

The N4 uses the `echoes-v1` pinout; the V2 pin map is out of scope.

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
| **hold (600 ms)** | — | pause | — | pause | AVRCP pause |
| **double** | lights cycle | lights cycle | lights cycle | lights cycle | lights cycle |
| **triple** | switch mode | switch mode | switch mode | switch mode | switch mode |
| **4 s** | network/standby | network/standby | network/standby | network/standby | deny (cue) |

`TOUCH1` only; `PROG` never appears in this table.

### 4.2 PROG (service)

| event | action |
|---|---|
| 4 s | off state (sleep): acknowledge, red fade, audio/show/radio down, strip dark, **light sleep** (latch untouched), touch to wake |
| click / double / triple / hold / repeat | logged and ignored by `controls.h`; still visible in `BUTTON_TRACE` |

PROG is the boot-strap pin: holding it during reset enters the ROM loader.
The power-off gesture is only valid after boot.

**Power topology (confirmed by the owner, 2026-11-27).** The touch module drives the
load-enabler PMOS directly, and the firmware's `latch` output (GPIO13) is what
*keeps* it on once the board has booted. Two consequences the map depends on:

- the board powers up on a touch with no firmware involved, which is why `setup()`
  must drive `latch` HIGH before anything slow — if the finger lifts first, the
  board dies mid-boot;
- a touch also re-powers a board whose gate the firmware dropped, so the cutoff is
  "protected until touched", not a one-way trip. Dropping the gate is only truly
  final while nobody touches the mask.

**The off state (settled 2026-11-27, after two bench failures).** The latch is
also the **3V3 enable**: dropping its gate takes the regulator with it. Measured
twice (14:00 and 14:12, builds 23/24) — latch low produced
`Brownout detector was triggered` and `rst:0xc` on **USB as well as battery**.
There is no state where the chip is alive and the gate is low, so "drop the latch
and sleep" is not implementable in firmware; the earlier drafts (and the review
note that asked for it) are superseded by the split below.

Three different jobs share this area, split by voltage:

| condition | what happens |
|---|---|
| rail < **3550 mV under load** | **awake-floor guard** (§7.1): suspend audio and the show, `CUE_LOW_BATTERY`, three red blinks, then standby. Re-sampled 250 ms later with the load off. An alarm is exempt: under 3700 mV it goes audio-only (speakers; strip and radio off) instead. |
| resting rail ≥ `POWER_OFF_CUTOFF_MV` (3300) | the off state: audio/lightshow/radio down, strip dark, CPU 80 MHz, then light sleep in **one-hour steps**. Each wake writes exactly one `VOLT` event and goes straight back down — 24 points a day, the discharge curve of the cell across cycles. A touch on `TOUCH1` revives and restarts. The gate is held HIGH throughout. |
| resting rail < 3300 mV | the **cutoff**: gate dropped, no wake source, deep sleep. Evaluated at **every sleep decision** — the awake-floor standby, the 30-minute inactivity step, and the off state — and hourly while off. A touch re-powers the board through the PMOS, so this protects the cell until someone interacts; the firmware then boots, sees the cell is still under the floor at its next sleep decision, and cuts again. |

Details that are load-bearing:

- **Before arming the wake, wait for the touch line to be idle** (bounded, 3 s).
  A press already on the line is not a request — the same rule as the boot guard.
  If it is still held after the wait, "off" was not what the user asked for, so it
  revives with a boot instead of sitting dark under a finger.
- The hourly step is longer than the 180 s task watchdog, so the task leaves the
  watch for the duration (`esp_task_wdt_delete`) — it is not meaningful with the
  loop stopped.
- Only `TOUCH1` wakes it. PROG is still held when the gesture fires, so a
  low-level wake on it would fire immediately.
- The cutoff is checked at entry and at every hourly wake, so a cell that sags
  below the floor during storage is caught within the hour.

Consequences, recorded so nobody re-opens them as bugs: the TP4056 keeps
trickling into a sleeping board (no end-of-charge); a battery-only device drains
slowly rather than sitting at zero (accepted — the cell is 4000 mAh and the wall
mask is normally on power); the alarm does not fire while off (the only wake path
is the touch module, and "off" means the alarm is off too). The hourly monitor is
what makes the drainage visible instead of silent.

**No persisted cutoff state, deliberately (owner, 2026-11-27).** The floor is only
checked when the firmware is already deciding to sleep — and, with the awake-floor
guard, when the rail has just forced a suspension. If the cell discharges *during*
use, the load ends in a brownout reboot, which drops the current, and the board
then reaches the sleep decision where the gate is dropped. That is enough
protection without an NVS flag and a boot-time state machine.

Deep sleep was considered for the *off* state and rejected: it can hold the gate
high (`rtc_gpio_hold_en`), but it loses the RTC RAM that carries the clock and
alarm, and the alarm is the reason this board light-sleeps at all. It is used only
for the cutoff, where nothing is coming back without external help.

### 4.3 Semantics

- **Click = resume / play / next.** If paused, resume. If nothing is loaded,
  play the exact last source (persisted): the remembered stream URL, or the
  remembered SD file/folder. A cold boot therefore returns to the same station or
  song without the console. If the remembered source is unavailable, fall back to
  the card; only when no card source is remembered at all does it start a random
  standalone show. A remembered card source that fails to start is not replaced by
  a show — that would overwrite the folder the user was in. If playing, advance:
  next track, next radio favourite, or AVRCP next.
- **Hold = pause, at 600 ms, never resume.** `HOLD` pauses once, there and then;
  `REPEAT` is ignored. **Changed in build 40:** it used to pause on `RELEASE`, so that
  a hold which continued into the 4 s gesture would not pause on its way. That was
  wrong for the hand: at 600 ms nothing happened, so the hand kept holding, and at 4 s
  the network gesture took the press — bench 2026-11-27 19:01:33 shows `hold (600 ms)`
  followed by `very-long (4005 ms)` and a released audio path, i.e. the user could not
  stop the track they were holding to stop. The 4 s gesture now runs *after* a track
  that is already paused, which is coherent because both gestures mean "stop".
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
| standby | 3-blink countdown, fade | `CUE_STANDBY` |
| low battery | 3 red blinks | `CUE_LOW_BATTERY` (low, slow, falling) |
| wake | 1 blink | `CUE_WIFI_OK` or AP cue |
| power off | red fade | `CUE_POWER_OFF` |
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

**Implemented (build 28) in [`net_manager.h`](../src/services/net_manager.h):**

- `net_begin()` starts the AP and arms the first attempt; `net_poll()` runs the
  state machine from `loop()` and never waits.
- The first attempt waits `NET_AP_SETTLE_MS` (1.5 s) after the AP: the association
  current spike is the one that browns this rail out, and the old boot fired both
  at the same instant.
- One slot gets `NET_ASSOC_TIMEOUT_MS` (15 s) before the next is tried; a failed
  round backs off from 60 s, doubling to 15 min, resets on success. Without the
  backoff, a device whose network is out of range would spike the rail every
  minute for ever.
- The AP stays up next to the station (`WIFI_AP_STA`), so the console address the
  user was given keeps working through the attempt. The AP grace policy after a
  successful join is still open (§10.5) — this is the interim answer.
- `net_restore()` replaces the old blocking `wifi_enable()`: it frees the decoder's
  RAM, restarts the AP and returns; the station attempt follows from `loop()`.

If AP+STA coexistence does not fit the heap, use the **AP-only fallback**:
stop the AP, run the STA attempt, restart the AP on failure. The console
blips for a few seconds; that is acceptable. **Measured on build 28: it fits, so
the fallback is not needed.** AP up with the portal and mDNS: 90 KB free; one
second later, associated: 89 KB (§6.8). Removing WiFiManager paid for the AP.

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

**Implemented (build 28):** the migration runs once under a `migrated` flag (a
device that never had WiFi does not keep probing a namespace that will never
exist), and only writes slot 0 when it is still empty, so it can never overwrite a
slot the console has since set. Every NVS read goes through `isKey()` first —
`Preferences` logs `[E] nvs_get_str len fail` for a missing key, and a fresh
device is missing all of them. The slot accessors
(`net_slot_count/_ssid/_save/_forget`, `net_connect_slot`, `net_ap_credentials*`)
exist now; the console that drives them is phase 3.

### 6.3 AP console

- Address: **`192.168.4.1`**. Do not depend on `echoes.local` on the AP; mDNS
  may not resolve from the phone. Publish the IP in the docs and in the console.
- **mDNS starts on STA association, not at AP-up** (2026-11-29). The ESPmDNS
  wrapper in this core has its system-event hook commented out, so a responder
  started while only the AP exists never learns about the station netif;
  `echoes.local` then answers with the AP identity or not at all while
  `192.168.0.12` is reachable. `start_wifi_portal()` therefore leaves mDNS off,
  `_net_on_connected()` calls `portal_mdns_refresh()` after the association cue
  and OTA start, and a station drop calls `portal_mdns_stop()`. AP-only remains
  IP-based (`192.168.4.1`), which is the documented fallback.
- WPA2, SSID `Echoes`, password `abcd1234` by default; changeable in the
  console and stored in NVS. Never an open AP: the console has no login yet, so
  the AP password is the only gate to audio, files and firmware.
- AP start is non-blocking and plays `CUE_AP_UP`.
  **As implemented (build 28):** the AP comes up on *every* boot, so the cue is
  played only when there is **no saved network** — otherwise a device with a known
  network would announce a hotspot nobody needs, then announce the association.
- The portal is AP-aware: the address it logs and `/api/status` reports come from
  `net_ip()` (STA when associated, AP otherwise), and `clock_on_network_connected()`
  returns early without a station, so no NTP request is made over the AP.

### 6.4 4 s state machine — implemented in build 31

| state | 4 s action |
|---|---|
| Bluetooth mode | deny (cue) |
| station up | **standby** (§7): 3 s grace, then sleep |
| AP up (with or without an attempt running) | **standby** (§7) |
| radios down, saved slots or none | bring the AP back and arm the attempt (`net_restore()`); the success/failure branch is the state machine's job from then on |
| radios off / asleep | wake; first press swallowed until release |

Two deliberate differences from the original table:

- **The AP comes up first, always.** The table wanted "reconnect, and only create the
  AP on failure". `net_restore()` starts the AP immediately and arms the attempt
  behind it, because a device whose console is unreachable is a device the user
  cannot fix — and the AP costs ~2 KB (§6.8). The reconnect still happens; it just
  no longer gates the console.
- **Standby wins whenever the AP is up**, even mid-attempt. "Up" is what the user
  can see; an association in flight does not make the console unavailable.

The AP-up row is deliberate: without it, 4 s would be a no-op in the state a
fresh device lives in, and there would be no button path to standby from AP.

### 6.5 Inactivity and power saving

- **5 minutes without user HTTP activity** (background polls do not count) →
  AP/STA radio off. When nothing plays, CPU 80 MHz and the strip clear too; when
  a local track plays, the decoder, 240 MHz and the strip keep running and only
  the console goes. A web stream keeps the radio, because the stream needs it.
  - **One window, 5 minutes — done in build 29.** The ten-minute extension for
    “a page has been served” (`POWER_SAVING_RADIO_IDLE_PAGE_MS`) is gone, and with
    it the `power_page_seen` flag: a background poll is not activity and no longer
    selects a window at all. A wall mask must not stay awake because a tab was
    opened once, and the console is cheap to bring back (any press restores the AP).
- **30 minutes** → light sleep, 10 s timer + GPIO wake on TOUCH1.
- **Wake and open are the same path:** after an idle timeout or standby, any
  press restores the network — AP if no STA, STA if a saved network is
  available — and the press is swallowed. The 4 s gesture is the explicit
  opener while awake with AP/STA down. Because the AP is non-blocking, the wake
  press can start it immediately; do **not** require a 4 s hold to bring the
  console back.
- `net_restore()` is the single "bring the radio back" entry point: the power-saving
  wake path, the 4 s gesture, the alarm finish and the stress test all call it, and
  it never waits for an address.
- AP start resets the idle timer; AP up must not be reported as “network up”
  in the STA sense.

### 6.6 Console additions — landed in build 29

| surface | state |
|---|---|
| **Network card** | **done.** Slots 0/1 with connect/forget, SSID + password with a slot selector, scan (button, blocks ~2 s), hotspot name/password with an explicit confirm, AP and STA IP, RSSI, active/last-good slot. Endpoints: `GET /api/net`, `POST /api/net/slot`, `/forget`, `/connect`, `/ap`, `/scan`. |
| **Mode card** | **done.** “Switch to Bluetooth” → confirm → reply → 3 white flashes → save + reboot. One direction only: there is no console in Bluetooth mode, so the way back stays the triple-click. |
| **Power card** | **done.** Three buttons: **Reboot** (`POST /api/reboot`, `[PORTAL] Reboot requested`), **Sleep** (`POST /api/power/sleep`, the alarm-aware standby state), and **Power off** (`POST /api/power/off`, latch LOW; `[PORTAL] Power off (latch) requested`). If an alarm is armed, `/api/power/off` answers 409 with the alarm time; only `force=1` drops the latch. No cue test here; the Sounds card tests a pack. |
| **Status** | **done.** `/api/status` reports the address plus `net` (`sta`/`ap`/`down`), so both pages know which interface they are on. |
| **Login** | still **not** in this version; the Network card now carries the warning (“the hotspot password is the only gate, so change it before the mask goes on a wall”). |

Two design points the implementation settled:

- **The hotspot password is never returned to the page.** The card prefills the
  hotspot *name* only; setting a password is write-only, and an empty field means
  “keep the current one” — an empty field must never open the AP, because the AP
  password is the only gate to a console with no login.
- **Validation lives on the board.** A 1–7 character password is rejected with a
  reason instead of failing as “no association” 15 s later; slot indices are bounded
  against `NET_SLOT_COUNT`, which is why that constant lives in `net_api.h` and not
  in the implementation.

### 6.7 Degraded / offline mode — landed in build 29

- No STA → no NTP: the clock stays on its restored/manual value and the alarm still
  works from the card. `clock_on_network_connected()` now returns early without a
  station, so nothing waits for an NTP reply that cannot arrive.
- No internet → the radio card shows **“The hotspot has no internet… join a network
  in the control panel first”** and disables Play, instead of failing at the button.
  Driven by `net` in `/api/status`, so it also clears itself the moment the station
  associates. True “no internet while associated” is not detectable without a probe
  and is not attempted.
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
`SD_KEEP_WIFI_AUDIO_KB` 70, `SD_KEEP_WIFI_SHOW_KB` 85. Acceptance: the AP
console + STA + idle must stay above the WiFi gate with margin; if not, take the
AP-only fallback and record the number. Add the measured figures to this document
before changing the map.

#### Measured on the 12-LED bench unit, 2026-11-27 (builds 26-28)

| point | free heap | source |
|---|---|---|
| end of `setup_ESP32()` | 182-185 KB internal | `[PROBE] setup_ESP32` |
| after SD mount | 154-156 KB | `[PROBE] setup_SDCARD` |
| **AP up** (`softAP` returns, portal not yet built) | **102 KB** | `[NET] AP up … heap 102 KB` |
| **AP + portal + mDNS + STA associated** | **89-90 KB** | `mode setup done` / `[NET] associated … heap 89 KB` |
| STA only, portal + mDNS (build 26, no AP) | 91 KB | `[PROBE] mode setup done` |
| player created, track open | 26 KB | `[AUDIO] play_path … heap=26` |
| **SD show streaming, WiFi up** | **12 KB** | `[Lightshow] Streaming … heap 12 KB free` |
| radio open (connection held) | 56 → 47 KB, then 18-24 KB while decoding | `[RADIO] Opening … / [AUDIO] … heap` |
| before the radio goes off at standby | 83 KB (after the player was released) | `[MEM] Free heap before WiFi off` |
| after the radio is off | 127 KB | `[MEM] Free heap after WiFi off` |
| standby wake: AP up → associated | 90 KB → 88-89 KB after build 32 (77 KB before the route-leak fix, §10.16) | `[NET] AP up … / [NET] associated …` |

The headline: **the AP is effectively free.** AP+STA with the portal sits at 89 KB,
one kilobyte *below* the old STA-only figure (91 KB) — dropping WiFiManager paid
for the second radio and then some. The AP-only fallback (§6.1) is not needed, and
phase 3 can build the console against an AP-console assumption.

Three conclusions that shape phase 3 and 4:

1. **The console cannot serve requests during playback — but the AP itself is
   nearly free.** AP+STA+portal+mDNS+STA costs 89 KB; the same build without the
   AP (build 26) cost 91 KB, so the second radio is worth about 2 KB. What does
   not fit is a *request*: a show runs at 12 KB free, and a page load or an upload
   needs more than that. The map's model — console when idle, playback when not —
   is a budget statement about serving, not about the radio being up.
2. **The show gate was being applied to the wrong number.** `_play_standalone()`
   used `SD_KEEP_WIFI_SHOW_KB` only when it was handed an explicit show path, but
   `_play_path()` attaches a sibling `.echoes` anyway (the alarm and the portal's
   Play both pass `nullptr`). That run passed the 70 KB audio gate at 87 KB free
   and then ran a show down to 12 KB. Fixed: the gate now asks
   `_find_lightshow_for()` whether a show exists. Whether 85 is the right figure
   is still open — it passed here, but with only ~12 KB left afterwards.
3. **10-20 KB is this firmware's normal steady state, not a fault.** The radio
   passed its then-45 KB gate at 47 KB and then settled at 18-24 KB while decoding,
   for minutes, without trouble. The show's 12 KB is the low end of that band.
   The gates are pre-flight checks, not reserves — so do not read a low steady
   number as a bug, and do not add a "minimum free" check behind the decoder that
   the working radio would fail.

### 6.9 Bench workflow for the next agent

- Device: N4 on **COM7**, STA console at `http://192.168.2.143` or
  `http://echoes.local`; AP console at `http://192.168.4.1` (SSID `Echoes`,
  pass `abcd1234`).
- Flashing is the owner's: `pio run -e echoes-v1-n4 -t upload --upload-port COM7`.
  No OTA; budget a UART flash for every iteration.
- **Reset command:** `POST /api/reboot` already exists
  ([`wifi_portal.h`](../src/services/wifi_portal.h:4175)). It is the
  “Reboot” button on `/control`; document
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

Triggered by 4 s in the states listed in §6.4. **Implemented in build 31** —
`ctrl_standby_begin()` / `ctrl_standby_cancel()` in `controls.h`, counted down in
`controls_poll()`, entered through `power_saving_sleep_now()`.

### 7.0 Three ways to go quiet — and they are not the same

The owner asked which one logs cells hourly (2026-11-27), and the answer is that only
the *off* state does:

| how to get there | what runs | telemetry it writes |
|---|---|---|
| **4 s on TOUCH1** (or the console's **Sleep**, or 30 min idle) | standby: radios off, CPU 80 MHz, strip dark, **light sleep** on a 10 s timer, touch wakes, network restored, playback not resumed; the alarm poll still runs | one `SLEEP` record per session and one `WAKE` on return; the 2-minute battery cadence effectively stops, because `millis()` stalls while the CPU is gated |
| **PROG 4 s** | the off state: same silence, then `_power_off_sleep()` — light sleep with a **1 h** timer, one battery sample per wake, touch revives with a full boot | **one `VOLT` per hour**, which is the discharge curve; plus one `SLEEP` with `reason=power_off` |
| **console Power off** | the 3V3 latch is driven LOW and the CPU deep-sleeps; on battery and USB the rail collapses and the board stays off. Cutting Q1 starves U2, so the brownout-detector line is expected; Q3 blocks the 5 V backfeed. Press the button to re-power | one `SLEEP` with `reason=latch_off`; the button boot carries `BOOT why=latch_off`; no hourly monitor |
| **do nothing, radios up** | awake at 240 MHz with the console polling | a `VOLT` every **2 minutes** (`TELEM_VOLT_MS`), an hourly heap/thermal record, and a stall detector |

So: leaving it idle awake gives *more* battery records than hourly; leaving it in
standby gives almost none; the hourly curve belongs to the off state. If a
discharge-vs-time log is the goal, power it off (PROG 4 s) rather than letting it idle.

| t | event |
|---|---|
| 0 s | 4 s gesture fires; `CUE_STANDBY` plays in full first |
| 0 s + cue | **then** the 3 s timer is armed and the three blue blinks start |
| 0–3 s after the blink starts | any **new raw press** cancels (one white blink + `CUE_DENY`); playback and radios unchanged |
| +3 s | `audio_stop_all()`, then `power_saving_sleep_now()`: radios off, CPU 80 MHz, strip dark |
| then | `_power_sleep()`: light sleep, 10 s timer, GPIO wake on TOUCH1, latch held |
| wake | first press swallowed; `net_restore()` (AP or STA); **do not resume playback**; wake cue |

The timer starts **after** the cue, not before it (fixed build 41). Arming it first meant
the cue ate the window: the Marionette pack's standby line is 1.96 s, so the board slept
~3.9 s after the gesture while the log claimed a 3 s countdown, and the cancel window was
mostly spent inside a blocking cue (bench 2026-11-27 19:25:32 → 19:25:36).

One remaining exposure, accepted: a state cue that fires *inside* the grace — typically
`wifi-ok` when an association completes just then — blocks the loop for its length, and a
press during it is only seen afterwards. With a long voice pack the cancel window can
therefore be unobservable even though the countdown is honest.

Rules, and how each one is actually met:

- Cancel on a **new raw press**, not on the burst events, because a `CLICK` is only
  emitted after the 400 ms window — a press at 2.9 s would otherwise be confirmed
  after the board had already slept. `controls_poll()` compares
  `buttons_pressed_mask()` against the previous pass, so the 4 s gesture's own
  finger (already down when the grace starts) never cancels, while lifting and
  pressing again does. `REPEAT` and the hold's own `RELEASE` cannot cancel either.
- **An alarm is never interrupted:** `ctrl_standby_begin()` denies while
  `alarm_is_ringing()`. There is no firmware-update guard to add on the N4 — it has
  no OTA slot.
- **Bluetooth mode denies** (A2DP teardown/restore is not implemented).
- **Sleep stays a loop:** `power_saving_sleep_now()` moves the idle anchor into the
  past rather than resetting it, because `power_saving()` re-enters `_power_sleep()`
  only while that window is already full — resetting it would have left the board
  awake for another 30 minutes after the first 10 s timer wake.
- The battery-powered touch module keeps driving the pin during light sleep, and
  the alarm's 10 s timer wake still runs, so a due alarm follows the alarm path
  with the radio off.

### 7.1 Awake-floor guard (3550 mV under load)

Added 2026-11-27 on the owner's spec, and **decoupled from the cutoff the same day**:
the guard acts on a *loaded* rail, the latch drop on a *resting* one. The
2026-12-03 and 2026-12-08 runs browned out at 3516 and 3452 mV while the cell
still rested near 3.6 V, so the loaded floor is 3550 mV and the cutoff stays
3300 mV of a resting rail. Conflating the two readings cut healthy cells that
merely sagged under the decoder, and let tired cells sit below 3.5 V for days.
Now the guard acts first, the load drops, and the resting sample decides.

| condition | action |
|---|---|
| rail < 3550 mV on two consecutive 1 s samples, **while audio or a show is playing** | `audio_stop_all()`, `CUE_LOW_BATTERY`, three red blinks (~720 ms, blocking), then re-sample after 250 ms with the load off |
| re-sample ≥ 3300 mV | a sag, not a flat cell: radios off (`_power_networks_off`), idle timer set past the quiet window, so the next pass sleeps in standby |
| re-sample < 3300 mV | the cell is genuinely flat: `_power_off_cutoff()` — gate dropped, deep sleep (§4.2) |
| **alarm ringing** under 3700 mV | **audio-only**: strip dark, radio off, decoder/amplifier keep running. The 3550 guard never cuts an alarm; a brownout is accepted |

Rules:

- The sample runs at 1 Hz **only while `_power_active()`** — audio, show or alarm.
  Audio/show use it for the 3550 guard; an alarm uses it for the 3700 audio-only
  decision. With the load off, the ADC reads the resting voltage, and the 3300 mV
  cutoff at the sleep decision owns that case.
- **An alarm is exempt from the floor guard.** The wake-up is the point; it is
  allowed to brown out. Under 3700 mV it sheds the strip and the radio and keeps
  the speakers. The BROWNOUT boot holds the radio off when an alarm is armed, and
  a persisted `ringing` flag re-rings before any clock test, so a reset mid-ring
  or a stale RTC still wakes the user. The handled minute is persisted only on a
  clean finish/dismiss, and a pending 10-minute repeat is in NVS.
- Two consecutive samples, not one: a single low reading can be a load transient,
  and suspending playback on a transient is worse than missing one.
- The 250 ms re-sample is the whole point of the guard: the two decisions need
  different loads on the rail. Measuring the cell while the decoder is still
  running would cut a healthy battery that only sagged under load.
- `adcVoltage == 0` is treated as "no reading", never as an empty cell.
- **A user can still start playback on a low cell.** Nothing checks the voltage at
  play time: the guard reacts to the rail once the load is on, which is the only
  moment the voltage means anything. The protection is that the warning, the
  standby and the cutoff follow, not that the button refuses.
- **A touch wake is the exception.** Below 3550 mV the radio is not restored: the
  touch is swallowed, the reading is logged as `VOLT ev=wake_block`, and the next
  sleep decision re-samples and cuts or sleeps. The 2026-12-08 brownout happened
  36 s after a wake at 3452 mV, so bringing the radio up there is not allowed.

---

## 8. Implementation plan

### 8.1 Work packages

| # | package | files |
|---|---|---|
| 0 | Latch + `buttons_begin()` at the top; `BTN_BOOT_GUARD_MS` 2000; first-poll `from_boot`; REPEAT diagnostic | `main.cpp`, `buttons.h` |
| 1 | New map; pause-on-release; remove volume ramps; PROG 4 s power off; lights-off 4th state; `buttons_pressed_mask()` for the standby cancel | `controls.h`, `buttons.h`, `ui_feedback.h` |
| 2 | First boot WiFi; console “Switch to Bluetooth”; keep triple; fix stale comments | `mode_manager.h`, `wifi_portal.h` |
| 3 | Remove WiFiManager; `net_begin`/`net_restore`/`net_poll`; two slots + migration; AP on boot; AP-only fallback | **landed build 28:** `net_api.h` + `net_manager.h` (new), `mode_manager.h`, `power_saving.h` |
| 4 | AP-aware portal; network card/API; AP IP/mDNS; degraded cards; 5 min inactivity | **landed build 29:** `wifi_portal.h` (cards + `/api/net*`, `/api/mode`, `/api/power/sleep`, `/api/power/off`), `power_saving.h` (one window) |
| 5 | Standby: 3 s cancelable grace; `power_saving_sleep_now()`; wake on touch; restore network, not playback | **landed build 31:** `controls.h` (grace + 4 s table), `power_saving.h` (`power_saving_sleep_now`) |
| 6 | Console power-off, mode and **reset** endpoints/buttons; red fade; pre-reset marker | **landed build 29:** `wifi_portal.h` (Power + Mode cards), `mode_api.h` + `mode_manager.h` (`mode_request_switch`) |
| 7 | Cues: AP_UP on `ap_start`, WIFI_OK/FAIL, standby countdown, pause/lights | **landed builds 28-31:** `net_manager.h` (AP_UP when unconfigured, WIFI_OK on association, WIFI_FAIL on a failed round), `controls.h` (standby countdown, pause, lights, `CUE_LOW_BATTERY`), `audio_cues.h` (new pattern + the 60 ms wire lead-in that made WiFi-mode cues audible) |
| 8 | Docs: rewrite the two gesture docs, update radio/power/console notes, fix drift | **landed build 32:** `two-button-ui.md` and `button-operating-summary.md` marked historical with a what-changed summary, `web-radio.md` §3.2 rewritten to the v3 map, `power-saving.md` updated to the AP console, one 5-minute window and the off state |
| 9 | N4 heap instrumentation and measurement (boot, AP, AP+STA, player, show, idle) | **landed builds 26-32:** measured figures in §6.8; the nine points are covered except a fresh post-route-leak-fix standby wake |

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
| 6 | PROG 4 s enters the off state (§4.2) | boot drives `latch` high; the console now has **Sleep** and a true **Power off** that drives it low | the latch path is `_power_latch_drop()`; cutting Q1 starves U2 on battery and USB, so the board stays off and the button re-powers it; Q3 blocks the 5 V backfeed |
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
transport commands. (The 4 s state machine arrived in build 31, §6.4/§7.)

All of it has since been exercised on the bench — every gesture, the off state,
the console power-off, both mode directions and the console cards. The results are
in the log excerpts summarised under §8.4 and §10; the one measurement still
outstanding is the standby wake cycle (§6.8, "idle teardown / standby wake").

Flash (UART only): `pio run -e echoes-v1-n4 -t upload --upload-port COM7`.
Confirm build 23 on the console (`/api/info`, `"build":23`) — 22 was the map
without the power fixes, so the number is the only way to tell them apart.

Flashed 2026-11-27 13:17 (boot #167). The `first poll at 3776 ms (guard 2000 ms)`
line is build 23's wording, so that image is on the device; the two `POWERON_RESET`
lines ahead of it are the UART download-mode entry and the reset that ends it,
not a fault.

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
| 11 | PROG 4 s | red fade → `sleep (off state) — quiet light sleep, hourly cell check, touch to wake` → silence and dark. **No `Brownout`, no `rst:` line**; the console drops because the radio is down, which is expected |
| 12 | touch TOUCH1 while off | `touch while off — restarting`, then a normal boot; the reviving press is swallowed by the boot guard. Reviving on its own, or a `Brownout` at the gesture, means the latch is being touched again — it must not be (§4.2) |
| 13 | leave it off for over an hour | one `[POWER] off monitor: N mV` line per hour in the serial log, and one `VOLT` record per hour in `/Echoes/logs`. That is the discharge curve; nothing else runs |
| 13 | let it idle 30 min, then touch to wake **on USB** | `TX power capped at 11 dBm…` → `Reconnected` → full power restored. A `rst:0x1` here is the parked rail item of §10.11, not a phase-1 failure — record it and move on |
| 14 | any hold | no volume change anywhere: no `[CTRL] volume` line except the boot one |

`-DBUTTON_TRACE=1` local env for the raw-edge pass: `first poll`, the adopted
press, REPEAT still emitted and ignored, PROG clicks logged as ignored.

### 8.6 Cue sounds — voice packs on the card (implemented, build 33-38)

Three recorded packs, an empty default, and the built-in tones. Packs are **discovered**
from the card (`/Echoes/Messages/<Character>/<cue>.pcm`), selected in the console's
**Sounds** card, and remembered as `audio/cue_pack` — a directory name, or empty for
tones. Nothing in the firmware names a character. (`cue_voice` was the old byte-valued
key; `cue_pack` is the string one, because NVS refuses a string write on a key that
holds another type.)

#### Format — and why not MP3

The cue path writes samples straight into the I2S DMA and has **no decoder**, which
is why a cue works in both modes and over a playing track. A decoder there would
fight the A2DP sink in Bluetooth and the SD player in WiFi. So the card carries:

- **44.1 kHz**, not 16 kHz — it is the A2DP sink's rate. A 16 kHz file would play
  2.75× fast on the borrowed Bluetooth wire, where `bt-paired` and `power-off` are
  heard.
- **mono 16-bit little-endian** — the writer duplicates the sample to both
  channels; stereo would only double the bytes.
- **peak −6 dBFS** — a cue is *mixed into* a live Bluetooth stream after volume
  control, so a hot cue clips against loud music.
- **1.1–2.4 s typical, up to a 20 s hard cap** (`CUE_ASSET_MAX_MS`). The character packs
  fit in a couple of seconds; Silvio Santos runs to 14 s and is meant to (§8.6, "long
  cues"). A cue *blocks* for its whole duration, which is the accepted trade for a line
  that is worth hearing in full.

#### Layout — and how packs are found (build 37)

```text
/Echoes/Messages/<pack>/<cue>.pcm
/Echoes/Messages/Demon King/wifi-fail.pcm
```

**Every directory under `/Echoes/Messages/` is a pack, and its name is the pack.** The
console lists what it finds there; nothing in the firmware enumerates characters, and
adding one is a folder copy, not a rebuild. The first version of this had a hardcoded
list of numbered voices, which has to agree with the card *by faith* — and when it
disagreed, the symptom was "one pack plays, two are silent", which reads like a card
fault. Discovery removes the class of bug: the firmware can only ever use a directory
it has listed.

The selection is stored as `audio/cue_voice`, a **string** (the directory name), and
**empty is the default**: a device with an empty `Messages` folder behaves exactly
like a build without any of this. A saved pack that has since been deleted from the
card falls back to tones at boot, with a log line saying so, rather than holding a
name that resolves to nothing.

The Sounds card re-reads the directory on every request, so a pack copied onto the
card appears without a reboot.

**Migrating from the earlier layout:** files under `/Echoes/Sounds/<slug>/` are not
found any more. Rename the folder on the card — `/Echoes/Sounds` → `/Echoes/Messages`,
and `distorted-echo` → `Distorted Echo`, `demon-king` → `Demon King` — or re-run the
conversion tool, which now writes the `Messages` tree directly.

The seven cues the owner recorded (build 34 adds `wifi-ok`), and what each one
replaces:

| asset | cue | fires when |
|---|---|---|
| `ap-up` | `CUE_AP_UP` | fresh device, no saved network: "configure me". Its tone is a two-beep beacon, which as of build 36 really is two beeps (see §10.17) |
| `bt-paired` | `CUE_BT_PAIRED` | a phone connects |
| `wifi-ok` | `CUE_WIFI_OK` | station associated — **and on every standby wake**, see below |
| `wifi-fail` | `CUE_WIFI_FAIL` | a saved-network round failed, or the station dropped |
| `standby` | `CUE_STANDBY` | 4 s gesture, 3 s countdown starts |
| `low-battery` | `CUE_LOW_BATTERY` | rail under load < 3550 mV, playback suspended |
| `power-off` | `CUE_POWER_OFF` | PROG 4 s, console Sleep, or console Power off |

**`wifi-ok` also speaks on every wake**, because a wake restores the radio and the
association is what reports it (§4.5, "wake | 1 blink | `CUE_WIFI_OK` or AP cue").
With a tone that is a blip; with a 1.7–2.0 s recording, touching the mask to pause
something means listening to a phrase first. Nothing is broken — but if it turns
out to annoy, the fix is to drop the cue from the wake path and keep the blink,
not to shorten the recording.

`power-off` and `standby` are new `CueKind`s (build 33): they used to borrow
`confirm`, which made "the lights changed" and "the device is going to shut down"
the same sound.

#### Two limits, both deliberate for now

1. **Recorded cues play on the wire path only** — boot, association, the awake-floor
   guard, shutdown. A cue *mixed into* a live Bluetooth stream (the A2DP callback)
   cannot read the card: a blocking SD read there would stall the audio, so those
   cues stay synthesised. That is why `bt-paired` is recorded but is only heard
   when the sink's wire is idle at the moment of connection.
2. **A partial pack is normal.** Any cue without a recording falls back to the
   tone, per cue, so the seven recorded moments live next to the seven tone-only
   ones (`play`, `pause`, `next`, `confirm`, `deny`, `mode`, `bt-wait` — the owner
   chose to skip recording those; they are the ones a hand hears most often, so the
   mix is deliberate and reversible one file at a time).

#### Tooling

[`tools/make_cue_assets.py`](../tools/make_cue_assets.py) converts the masters in
`assets/` into the tree above, normalising each to −6 dBFS and printing the
duration and size so a too-long cue is visible before it reaches the card:

```text
python tools/make_cue_assets.py               # into build/sounds/Echoes/Messages/ (git-ignored)
python tools/make_cue_assets.py --out D:/card # straight onto a mounted card
python tools/make_cue_assets.py --check       # measure only
```

Masters are found recursively and named `[Pack]Cue name.mp3` — the bracketed name is the
pack, or, for a file without one, the folder it sits in. **There is no roster in the
tool either**: any pack name is accepted, made FAT-safe, and used verbatim as the
directory, because a tool with its own list would disagree with the card exactly the way
the firmware used to. The cue half of the stem is matched after normalising separators
(`Bluetooth_connected` and `Bluetooth connected` are the same cue) against one table at
the top of the script, which must stay in step with `cue_asset_name()` in
`audio_cues.h`. Two naming quirks the three packs already have, both handled there:

- `Disengaging` (Distorted Echo, Sandrone) and `Standing by` (Demon King) are the
  same moment — the standby countdown — and both map to `standby`. The owner has a
  separate `Power off`, so the only state left for it is the countdown.
- `[Demon King]Device connected` has **no cue**: the vocabulary has one "a phone
  connected" moment and that pack has two recordings for it, so
  `Bluetooth_connected` is the one that plays. The extra file is listed under
  `IGNORED_STEMS` and the tool prints it as "skipped by design" rather than failing,
  which keeps a pack usable while it carries material the firmware has no slot for.

The tool prints a warning for any cue longer than 3 s. Demon King's `wifi-fail` is
**3.27 s**, the longest of the three character packs: under the 4 s hard cap, so it plays
whole, but it blocks the loop for that long when a round of slots fails — the console page
stalls with it. Shortening that one master is worth considering; the alternative is a
shorter recording per failure, and nobody needs a long apology for a dead access point.

The **Silvio Santos** pack is the reason the cap moved. Its cues run 4.3–14.1 s
(`bt-paired` 14.1 s, `power-off` 13.1 s, `wifi-ok` 13.4 s), which the old 4 s limit cut
mid-sentence. The owner's call (2026-11-27) is that a frozen device is acceptable while
a line plays — so `CUE_ASSET_MAX_MS` is now 20 s, above the longest recording in any
pack, and it exists only to stop a DMA or card fault hanging the loop forever.

Two consequences, both intended:

- **The console and the gestures are dead for the length of a long cue.** No HTTP, no
  button polling, no station retry. `wifi-ok` speaking for 13 s at boot therefore delays
  the console by 13 s on that pack. Accepted, not accidental.
- **The strip follows the cue.** Each block written to I2S is also pushed into the same
  PCM tap the SD player and the A2DP sink feed, and `run_led_animation()` is pumped from
  the cue loop. So the envelope and FFT modes animate the recording with no special case
  in the renderer, and the bar falls back to silence once the cue ends because the tap
  goes quiet. A 15 s joke on a dark mask would read as a crash; on a lit one it reads as
  a performance.

The honest downside: a long cue cannot be cancelled. A press during it is only seen
after it finishes, so it lands as the next gesture. If that turns out to matter, the fix
is to poll the buttons inside the cue loop and abort on a press — the plumbing is already
there (`buttons_pressed_mask()`).
point.

Total for the three packs, twenty-one files: **3.5 MB**, which is nothing on a card
and is why PCM quality was not traded away for size.

Cues fire before the card is mounted on some paths (`CUE_BT_WAIT` in
`setup_bluetooth_mode()`), and `cue_asset_play()` returns false when `sdcard` is
false, so that case is covered by the tone fallback.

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
| Map | idle click plays; paused click resumes **with WiFi connected**; playing click next (SD/radio/BT); hold pauses at 600 ms **without lifting**; a 4 s hold pauses first, then runs the network/standby action |
| Lights | double cycles 1/2/3 blinks; 4th = dark; next press restores |
| Mode | triple toggles both directions; console “Switch to Bluetooth” reboots; BT triple returns to WiFi |
| Service | PROG 4 s powers off; console power-off with confirm; `BUTTON_TRACE` suppresses |
| Console in AP | file upload, manual clock, alarm; no OTA/stage-firmware; radio/NTP cards disabled |
| Heap | measure the nine points in §6.8 on the N4; AP+STA above `WIFI_MIN_HEAP_KB`; AP-only fallback if not |
| Reset | `POST /api/reboot` marker; monitor attaches only for the boot window; COM7 released |
| N4 firmware | `/api/stage-firmware` 501; `/firmware.bin` ignored; UART flash only |
| Hardware | measure 5 s release; triple/double reliability; touch wake from light sleep; AP+STA heap; AP range |

**Outstanding as of build 38** — the honest list, so none of it reads as "verified" by
omission:

| what | why it is not done |
|---|---|
| alarm due **during standby** | the only test that needs the clock to reach the alarm; owner is checking it when it next fires |
| awake-floor guard on a cell that actually sags | the thresholds were exercised with `-DPOWER_AWAKE_FLOOR_MV` / `-DPOWER_OFF_CUTOFF_MV` overrides on USB, never on a real discharge |
| off state **on battery** (latch released, rail gone) | same reason: on USB the rail cannot go away |
| AP range from the wall | needs the mask in its final enclosure |
| SD-log review (hourly `VOLT`, unexercised rows) | the card has to be read by the owner; the firmware does not ship a log viewer that works without the console |

Everything else in this table has been exercised on the N4 bench at least once, and the
log line that proves it is quoted next to the relevant section.

---

## 10. Risks and open items

1. **Triple-click is the only BT → WiFi path.** It works from boot after the
   2 s guard; test it on the touch module. If it is unreliable, the fallback
   has to be a PROG service gesture, because 4 s in BT is denied.
2. **Touch wake** — the module is battery powered, which resolves the power
   concern; still verify it drives the pin during light sleep and that the
   wake pulse is long enough.
3. **AP+STA coexistence** fits: 89 KB with the AP, the portal, mDNS and an
   association (build 28), which is *below* the old STA-only 91 KB — dropping
   WiFiManager paid for the second radio. The AP-only fallback (§6.1) stays in the
   document as the contingency if a later build spends that margin; it is not
   needed now.
4. **Console login is deferred.** Until it exists, the WPA2 AP password is the
   only gate; the default `abcd1234` is weak and shared. Document it and plan a
   per-device password or login.
5. **AP grace policy** after a successful STA join (30 s, or until the last
   client leaves) is not settled; pick one and document it. Interim: the AP stays
   up next to the station, so `192.168.4.1` keeps working after the LAN address
   appears.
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
11. **Rail sag is a hardware item, parked (2026-11-27).** Bench evidence: the
    board browns out at a ~3800 mV rail when it is *not* USB-powered; on USB it
    resists, which masks the symptom. The 13:15 wake showed the severe end of it
    — `rst:0x1 (POWERON_RESET)` with `boot:0x7`, i.e. the rail went away, GPIO0
    floated low and the ROM loader answered. A "soft-start" attempt (settle, rail
    check, brownout streak) was built around 01:00 that night from a tree that
    left no trace in this repo or its history; **do not reimplement it blind.**
    What stays is the cheap, symmetric half: the wake path now applies the same
    `ECHOES_WIFI_TX_DBM` cap as boot. It is not claimed to fix the rail. Chase
    this with [`power-characterisation-v1-plan.md`](power-characterisation-v1-plan.md),
    not with the gesture map.
12. **No OTA on the N4.** Every iteration is a UART flash; the console cannot
    update this target (`/api/stage-firmware` returns 501) and a
    `/firmware.bin` on the card is ignored.
13. **Sleep and Power off are separate controls now.** The console's **Sleep** is
    the alarm-aware standby (same as the TOUCH1 4 s gesture); PROG 4 s is the quiet
    1 h off state (hourly cell record, touch to wake, no alarm poll). The console's
    **Power off** drives the 3V3 latch LOW — a true supply cut. On battery and USB
    the 3V3 rail collapses and the board stays off; cutting Q1 starves U2, so the
    brownout-detector line at the cut is expected, and Q3 blocks the 5 V backfeed.
    Pressing the button re-powers Q1, and that boot carries `BOOT why=latch_off`.
    The
    low-cell cutoff is the other latch drop, a protection rather than a control —
    and because the touch module drives the same PMOS, a touch re-powers the board
    even after a cut, so the protection lasts until someone interacts. If the
    product needs a true zero-draw off that a user can toggle, that is a hardware
    change and it should be decided before the wall enclosure is closed.
14. **Cues are silent in WiFi mode (bench, 2026-11-27) — fixed in build 30.**
    The same cue was audible in Bluetooth and inaudible in WiFi. Cause: WiFi
    installs I2S per cue and removes it after, while Bluetooth's A2DP sink keeps
    the clocks running from boot, so the MAX98357A was still waking up over a 45 ms
    blip. Fixed with a 60 ms silent lead-in whenever the cue installs the
    peripheral itself; verified (`[CUE] confirm (44100 Hz, 4224 frames on the
    wire)` with sound). The frame count stays in the log because it separates
    "driver never wrote" from "amp/level" in one line.
15. **A state cue must never be *queued* in WiFi mode (regression, fixed build
    32).** `net_manager` announced the association with `cue_play(CUE_WIFI_OK)`,
    which `audio_cues.h` documents as a no-op outside Bluetooth (there is no
    mixer and `cue_wire_pump()` is Bluetooth-only) — so every WiFi association
    after phase 2 completed in silence. `net_manager` now uses one helper,
    `_net_cue()`, that plays immediately and falls back to the queue only in
    Bluetooth, where the wire is busy by definition. Earlier build 28 was audible
    because `setup_WIFI()` had used `cue_play_now()` directly.
16. **Route registration leaked one handler set per wake (fixed build 32).**
    `start_wifi_portal()` runs again on every radio restore, and
    `WebServer::on()` appends to its handler list rather than replacing it;
    `close()` only closes the socket. Each standby wake therefore leaked ~45
    handlers (bench: 89 KB free at boot, 77 KB after one wake). Registration is
    now guarded by a one-per-boot flag; `begin()` still re-listens on every start.
17. **A cue tone after a silence never played (fixed build 36).** Found by the frame
    count the asset work added, not by listening: `_net_cue(CUE_AP_UP)` fell back to
    the tone and logged **6,656 frames**, where the pattern is 240 ms — 10,584
    frames. `cue_voice_render()` only advanced to the next pattern entry when a
    *tone* ended, so the middle gap (`beep - 60 ms - beep`) was rendered as silence
    and then the voice went idle: the "configure me" beacon had been a single beep
    followed by silence since the pattern was written. The gap now advances the
    index when it expires. Nothing else in the vocabulary had a mid-pattern gap, so
    nothing else was affected — and it is a reminder that a cue's *frame count* is
    the cheapest correctness check this path has.
18. **A pack selection read freed memory (fixed build 38).** `_portal_sounds_set()`
    wrote `const char *name = portal_server.arg("voice").c_str()` — but `arg()`
    returns a `String` **by value**, so the pointer dangled past the declaration
    statement, and `cue_voice_rescan()` then allocated and reused that memory before
    the setter read it. The bench saw `no pack called /Echoes/Messages/Distorted_Echo`
    (a path the scan had just built) and `no pack called <garbage>`; the click did
    nothing, because the setter rejected the name and kept the previous selection. It
    failed *safely*, which is exactly why it read as a flaky UI instead of corruption
    — and why it took a log line quoting the offending name to see it. Lesson: in this
    codebase `.arg(...)` results are copied into a `String` before any later call that
    allocates. The length check in `cue_voice_set()` is the second line of defence.
19. **The authored lightshows on the card contain no commands.** `lost_woods.echoes`,
    `wisdom.echoes`, `Storms.echoes` and (build 39 test) `Bagpipe_dance.echoes` each
    parse as `0 commands, 0 track header(s)`, so `[SHOW] Lightshow load failed` and the
    mask runs dark for the whole track. This
    is card **content**, not firmware: the player and the streaming path are measured
    working (a show streams at 12 KB free, §6.8), and the alarm path is unaffected
    because it plays the audio only. Whoever authored those files — or the tool that
    exported them — needs to produce a non-empty command list before any wall track
    has a lightshow. Worth checking the exporter first: four unrelated tracks failing
    identically points at the writer, not the material.
20. **The hold did not stop a song (fixed build 40).** Bench 2026-11-27 19:01:33, a
    show playing with the radios off: `EXT hold (600 ms)` produced no action at all,
    and `very-long (4005 ms)` then ran the network gesture, which released the audio
    path — the track died as a side effect of the radio coming back, four seconds after
    the hand asked it to stop. Cause: the pause was committed on RELEASE (so a hold
    that became a 4 s gesture would not pause first), but a hand that sees nothing at
    600 ms simply keeps holding. The pause now fires on `HOLD`, and a 4 s hold pauses
    first and then does its own job — redundant rather than wrong, since both mean
    "stop". This is the second time a "safer on release" rule has cost the primary
    gesture; the general lesson is that on a single-input device the first 600 ms must
    do something visible or the user assumes the press was missed.
21. **Serial "gibberish" from the sleep cycle (fixed build 42).** Two unrelated things
    that read as one symptom.
    *Corruption*: bytes turned to junk mid-line at exactly the two moments per cycle when
    the CPU moves 80 ↔ 240 MHz, because `setCpuFrequencyMhz()` re-divides the UART and
    was called with output still queued (`[BTN] EXT on GPIO4, activ<garbage>evel
    released`). `_power_cpu()` now flushes and waits 20 ms before changing frequency —
    the sleep/wake path had no such guard at all, only the power-off path did.
    *Volume*: a 10 s timer wake logged the button banner twice, the light-sleep line, the
    wake-cause line and the envelope telemetry line — six lines, ten times a minute, all
    day, which is what made a forty-minute standby fill a screen. The banner is now once
    per boot (and again whenever a pin is actually down), the light-sleep line once per
    session, the wake line only for a real wake, and `LED_ENV_TELEMETRY` defaults off
    because it is a calibration instrument rather than a status line.
    The lesson: a sleep loop logs per *event*, never per *cycle*. Any per-cycle line
    becomes a flood the moment something sleeps more often than it used to.
22. **A resume mid-song put the lightshow into a re-sync loop and the SD playback
    never recovered (fixed build 53).** Field log 2026-12-02, V1/N4, 12 LEDs: the
    board was paused during a stress run, left idle, and resumed hours later; the
    track then stuttered for the rest of its length, `[LOOP] audio blocked 3472 ms`
    at `t=133 s` growing to `4511 ms` at `t=180 s`, with `[AUDIO]` showing the
    playhead advancing ~1 s per 4.7 s of wall clock and the input ring pinned at
    `buf=4415/4800`. Changing track cleared it, and the new track's `.echoes`
    parses as 0 commands — i.e. no show was attached.
    Cause: `lightshow_set_playhead_ms()` called any playhead move beyond 150 ms a
    seek, in *both* directions, and a seek runs `_lightshow_resync()`, which walks
    the `.echoes` file from byte 0. Two things compound. (a) The resume moves the
    playhead by a whole second, because `getAudioCurrentTime()` has 1 s granularity
    and `_audio_position_ms()` stops interpolating once a pass is slower than 1 s.
    (b) That re-sync costs seconds by two minutes into a show — and the reason is
    the reader: `_lightshow_read_line()` called `show_file.available()` and
    `show_file.read()` once per **byte**, and in this core both are whole-stack
    calls (`available()` is `size() - position()`, and `position()` is an lseek
    through the VFS into FATFS; `read()` takes the same path for one byte). The
    MP3 never has this problem because the library reads it in 16 KB chunks.
    Measured cost: 1.7 s to walk a show at load, 4.5 s at `t=180 s`.
    Starving the decoder for 3.5 s makes the next pass advance the
    playhead by >150 ms again, so every pass re-syncs, the cost grows with the
    playhead, and nothing can break the loop until the show is torn down.
    Fix: only a BACKWARD move is a seek (`LIGHTSHOW_SEEK_BACK_MS`); a forward move
    is caught up by the engine's normal loop, which fires the commands in between
    in order. The reader now reads 256-byte chunks, so a real seek re-sync is a
    couple of milliseconds instead of seconds (and show load drops from ~1.7 s to
    ~ms). The heap was never involved: it sat flat at 58 KB throughout, and the
    `(heap 58 KB)` in the `[LOOP]` line is context, not a diagnosis — the closest
    number to a cause here is the *stage* name and the growth of the duration.
    Lesson: a re-sync whose cost is proportional to the playhead must never be
    reachable from a routine per-pass event. Distinguish "the playhead moved" from
    "the playhead moved backward", which is the only case the stream cursor cannot
    follow by reading forward.
23. **The LED animation was taking 4.3% of the audio pipeline (fixed build 54).**
    Field log 2026-12-02, V1/N4, 12 LEDs, `/Echoes/Music/_ElectroSwing … .mp3` at
    256 kbps: `drop=0` and the playhead real-time, yet the track "stuttered a
    little". The meter that showed it was `file` bytes against the wall clock —
    bytes are exact, so `file` per 10 s versus the 32 000 B/s the bitrate implies
    is the throughput of the whole pipeline. It read 5 826 816 B in 190.2 s =
    **95.7%**, and 4.3% of the audio was silence inserted by DMA underrun, which no
    write-failure counter can see (`tx_desc_auto_clear` makes the port play zeros,
    not fail). Turning the generated animation off in the console and replaying the
    same file gave 3 843 072 B in 120.1 s = **100.0%**. The animation was the whole
    deficit; the console's polling cost nothing measurable in either run (a page
    reload still costs one gap, which is accepted).
    Cause: `lightshow_frame_period_ms()` budgeted the *duration* of one frame
    (2.5x the RMT transfer) but had no ceiling on how often a frame may happen. At
    12 LEDs that is 5 ms — **200 fps** of a blocking `show()`, 15-20% of the loop
    driving the strip while the decoder needed it.
    Interim fix (build 54): `LIGHTSHOW_MIN_FRAME_MS` floored the period at 33 ms,
    and the same file replayed at **100.0%** (4 803 840 B in 150.1 s) with the FFT
    animation on — so the cap was the whole answer, not a partial one.
    Fix (build 55): the floor was replaced by a duty BUDGET, because a fixed rate
    cannot suit both a 12-LED bench and a 200-LED mask: the strip may hold
    `LIGHTSHOW_STRIP_DUTY_PCT` (8%) of the loop, with `LIGHTSHOW_MAX_FPS` (60) as
    the ceiling, and the period is the slower of the two. The rate now follows the
    strip length — 12/28 LEDs run at the ceiling (~59 fps, 4-7%), 96 at ~26 fps,
    144 at ~18 fps, 200 at ~13 fps — which is the deliberate trade: audio is the
    product, the strip is the decoration, and the rate falls before the sound does.
    Both knobs are build flags, so a bench strip can be walked up until the
    `[AUDIO]` `file` rate stops reading 100%. It covers the authored show, the
    generated animations and the gesture overlay, because all three pace from that
    one function, and it costs smoothness only: FADEs decay by real elapsed time,
    RAMPs interpolate off the playhead, the envelope uses dt. `apply_led_anim_config()`
    prints `[LED] frame plan: N LEDs -> R fps (P ms/frame, D% of the loop, budget B%)`
    so a long-strip test says which rate it chose and why.
    Lesson: for a periodic cost, budget the RATE, not only the duration of one
    iteration — "2.5x margin on 5 ms" still spends a fifth of the CPU. And when the
    budget has to depend on the load, make the *share of the loop* the constant and
    let the frequency fall out of it; a fixed fps is only right at one strip length.
24. **The strip length took the console away (fixed build 57).** Field log
    2026-12-02, 144 LEDs: `[PLAY] Wi-Fi off: free 123 KB (need 70, audio only),
    144 LEDs` — the heap gate *passed* at 123 KB against 70, and the only reason the
    radio went down was `SD_KEEP_WIFI_MAX_LEDS 56`, a leftover from when a long strip
    meant a 200 fps RMT frame. It had become a pure console killer, and it does not
    come back afterwards: `net_restore()` is called by the alarm finish path, the 4 s
    network gesture and the standby wake, not by the end of a show (a standalone show
    loops its playlist), so the page is dead until a gesture or a reboot.
    Owner's rule the same day: keep Wi-Fi, keep smooth audio, accept a lower frame
    rate on a long strip — the rate already falls with the strip (item 23). The gate
    is now the heap alone; the RMT encoding buffer (~96 B per LED) is committed by the
    time Play is pressed, so the free figure already excludes it.
    **Open:** on 144 LEDs the speaker is silent and the loop stops 40-45 s into the
    track, on both silent runs, while 12/28/56 LEDs play at 100.0% throughput. The
    correlation with the removed Wi-Fi-off branch is exact (4 runs, 4/4) but the
    mechanism is not proven — the counters say the I2S port is fed at exactly 48 kHz
    with `drop=0`, which puts the fault downstream of the buffer (pads or amp). The
    task WDT is armed at 60 s with panic, so the next silent run's panic backtrace is
    the datum to read before touching anything else.
25. **A strip left lit by the previous boot browned the rail out (fixed build 61).**
    Field log 2026-12-02: a 144-LED strip at the 38/255 ceiling, `cell 3360 mV` at
    `[NET] radio start` and four brownout resets in a row before one boot got through
    at 3572 mV. A WS2812 latches its last frame and keeps showing it while the MCU
    resets — the LEDs are powered independently — so a board that reset with a lit
    strip starts the next boot with that load on the rail, and the radio start is the
    heaviest thing this board does. The strip is now darkened on the way up, but it
    has to be `clear()` **and `show()`**, after `_led_apply()` has set the persisted
    count: a bare `clear()` only zeroes the RAM buffer, and a `show()` before
    `updateLength()` transmits the constructor's default length and leaves the rest of
    a longer strip lit. This does not remove the underlying sag — at 3360 mV the
    radio start alone is marginal — it removes one avoidable contributor.

---

## 11. Appendix — code anchors and doc drift

Anchors as of build 28 (post-v3 implementation):

| item | location |
|---|---|
| latch drive + `buttons_begin()` | [`main.cpp`](../src/main.cpp:25) (latch), [`:33`](../src/main.cpp:33) (buttons) |
| gesture constants and wiring | [`buttons.h`](../src/services/buttons.h:94) |
| `from_boot` / poll / boot guard | [`buttons.h`](../src/services/buttons.h:172) |
| the gesture map (new) | [`controls.h`](../src/services/controls.h:419) |
| mode persistence / switch | [`mode_manager.h`](../src/services/mode_manager.h:31) |
| the network core (replaces WiFiManager) | [`net_manager.h`](../src/services/net_manager.h) + [`net_api.h`](../src/services/net_api.h) |
| portal start (AP-aware) | [`wifi_portal.h`](../src/services/wifi_portal.h:5144) |
| `net_restore()` (replaces `wifi_enable()`) | [`net_manager.h`](../src/services/net_manager.h) |
| radio teardown (single path) | [`wifi_portal.h`](../src/services/wifi_portal.h:5331) |
| standby / off state / awake-floor guard / cutoff | [`power_saving.h`](../src/services/power_saving.h:37) |
| blink cap (4) | [`ui_feedback.h`](../src/services/ui_feedback.h:78) |

Known drift — **all of it resolved in build 32**; kept as the record of what the
docs had wrong before the implementation:

- `mode_manager.h` no longer says “triple-click PROG” or describes the
  WiFiManager fallback; the file header, `load_mode()` default and
  `setup_wifi_mode()` all match §5. (build 28)
- `web-radio.md` §3.2 documented double-click = reconnect and next/previous as
  logged no-ops. Rewritten to the v3 map: click advances favourites, hold pauses,
  4 s is the network/standby state machine. (build 32)
- `two-button-ui.md` showed a PROG triple and a PROG/EXT volume ramp. The note is
  now marked historical with a one-line-per-change table at the top. (build 32)
- `two-button-ui.md` §3 said playback always needs WiFi down; the code keeps it up
  for ≤56 LEDs and enough heap, and §6.8 has the measurement.
- `power-saving.md` described the WiFiManager portal, a 10-minute page window and
  the old two-button wake. Updated to the AP console, one 5-minute window, TOUCH1
  as the only wake source, and the on-demand standby. (build 32)
- The volume map was documented in more places than the table — the
  `buttons.h` ladder walkthrough, the `controls.h` header and boot log lines,
  `two-button-ui.md` §9, `button-operating-summary.md` §4. All rewritten with the
  removal, not just unbound. (builds 26/32)
- **Default mode is now WiFi.** `load_mode()` defaults to `MODE_WIFI` when there
  is no key, matching §5. (build 28)
