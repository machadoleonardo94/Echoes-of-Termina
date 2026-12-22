# Firmware review and V2 trimming audit — 2026-12-14

> **Status:** current · verified 2026-12-14 · owner docs

**Scope.** Read-only audit of the current firmware and Echoes V2 hardware, using
Marajoara V3 as the frozen reference. V3 is hand-assembled, components are already
purchased, and no V3 changes are proposed. This report is the only file added for the
audit; no firmware, board, or build file was changed.

**Snapshot.** Commit `745744d` (working tree otherwise clean). The firmware evidence
is the source tree plus the existing V1-N4 ELF built 2026-12-12; the V1 production ELF
predates the current source and V2 has never been built. No build, flash, or hardware
test was run. A KiCad 10 CLI netlist/ERC pass was run on the current V2 schematic.
Vendor prices below are indicative search results, not quotes.

## Verdict

| Area | Verdict |
|---|---|
| Firmware | The daily-use path is stable and carefully hardened, but several failure-path and long-uptime bugs are real. The highest-value fixes are local; no DSP or network rewrite is justified. Orphan cleanup is source hygiene, not a flash win: most dead symbols are already dropped by the linker. |
| Echoes V2 | Already the budget derivative of V3 (107 BOM parts, no onboard WS2812B chain, no five mask DF13 ports, no discrete mux, one battery input/fuse). The safe trim tier removes ~14–16 more parts; the aggressive tier removes up to ~35. Keep the WROOM N8R2 module. Reject the bare-ESP32 QFN route. |
| Blocking hardware defect | V2 `D1` and `D10` zener clamps are open: the schematic symbols have pins 1/3, while the SOD-123 footprints have pads 1/2 and pad 2 has no net. Fix before layout. This is not a trim. |

## Fix first

| Order | Where | Finding | Why it is first |
|---|---|---|---|
| 1 | V2 hardware | `D1`/`D10` signal pins are missing on the PCB | Two input clamps are inert; V2 is about to be laid out. Fix the symbol/footprint mapping before routing. |
| 2 | Firmware | Invalid AP credentials can remove the provisioning AP | A bad AP password can be saved, fail to start, and persist across reboot. Recovery then needs UART/reflash. |
| 3 | Firmware | Failed SD playback after Wi-Fi teardown leaves the radio off | Missing/corrupt track, SD error, or OOM after the 202 reply can leave no audio, no console, and a stuck alarm. |
| 4 | Firmware | OTA trusts a browser-supplied board token and checks only two header bytes | A wrong ESP32 image or another Echoes board image can pass staging if the uploader supplies the requested board name. |
| 5 | Firmware | Blocking cue playback can race an A2DP stream | The main loop and the Bluetooth task can both write I2S; long recorded cues make the window long enough to matter. |
| 6 | Firmware | Malformed `.echoes` data can hang the loop or poison pixel state | An out-of-range address range loops ~10^9 times; a bad FADE value produces NaN; both are reachable from a card file. |
| 7 | Firmware | Low-battery path wakes to 240 MHz and stays awake ~5 minutes | After the first 10 s sleep the idle anchor is only 10 s old, so the guard that shed load no longer sleeps the board. |
| 8 | Firmware | 32-bit deadline sentinels return after ~24.8 days of uptime | `alarm_guard_until_ms`, `power_wake_guard_until_ms` and `telem_backoff_until` are never cleared; signed-diff tests treat them as active after the half-wrap. |

---

## 1. Firmware review

### 1.1 Failure-path correctness

**FW-1 — Invalid AP credentials can lock out the only setup AP (high).**
[wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h)
5081–5097, 5159–5180; [net_manager.h](../../../Firmware/echoes_of_termina/src/services/net_manager.h)
576–609. `_net_args_valid()` rejects only non-empty passwords shorter than 8
characters and has no upper bound or character check. The AP handler saves the new
SSID/password, sends `200`, then calls `net_ap_restart()`. That function returns
void, has no rollback, and only sets `net_state = NET_DOWN` when `_net_ap_start()`
fails. A 64-character non-hex passphrase—or a longer string silently cut to 64
bytes—is accepted and persisted; the soft AP then fails, and a reboot reloads the
same credentials. An AP-only device loses its only console.

Fix: accept 8–63 printable ASCII (or exactly 64 hex digits), reject or truncate
explicitly rather than silently, remember the previous credentials, and make
`net_ap_restart()` report failure so the request can return an error and restore the
old settings. Verify by posting a 64-character non-hex password and by rebooting
after a deliberately failed restart.

**FW-2 — Failed SD playback after Wi-Fi teardown leaves the radio down (high).**
[wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h)
4594–4616, 8095–8135, 8192–8202, 7210–7216. `/api/play` checks only the path prefix
and the filename extension; it does not check that the file exists or is not a
directory. `_play_standalone()` can call `wifi_disable_for_show()` before
`_ensure_player()` or `_play_path()` fail. `_service_pending_play()` ignores the
return value and never calls `net_restore()`. Alarm playback uses the same pending
path and leaves `alarm_ringing` set.

Fix: preflight `SD_MMC.exists()` and `!isDirectory()` before queueing; try to allocate
the player before committing to radio teardown where heap permits; on any failure
after Wi-Fi was dropped, call `net_restore()` and clear or retry alarm state. Test
with a missing file, a directory named like an audio file, a corrupt file, and a
low-heap board through both `/api/play` and `/api/alarm/test`.

**FW-3 — OTA image is not bound to the target board/chip (high update risk).**
[firmware_image.h](../../../Firmware/echoes_of_termina/src/shared/firmware_image.h)
248–261; [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h)
6131–6170, 6295–6305; [components/SDCARD/setup.h](../../../Firmware/echoes_of_termina/src/components/SDCARD/setup.h)
202–249. `echoes_fw_is_app_image()` checks only byte 0 == `0xE9` and the
`0xABCD5432` descriptor magic at offset `0x20`. The board comparison uses
`_stage_board`, copied from the request query; boot metadata therefore echoes the
browser's claim, not the image's identity. SHA-256 and size are checked when
supplied, but those bind the upload, not its target.

Fix: verify the image header's chip ID/target and preferably run the ESP-IDF image
verification before writing flash. Do not use a browser-supplied board token as
provenance; embed board/version identity or require a signed manifest. The original
`/api/firmware` status check also only inspects metadata, so it can say `ready:true`
for a file whose bytes have changed. Test with a valid wrong-chip image and a
different board's image using the current board token.

**FW-4 — Blocking cue playback can race an A2DP stream (high).**
[audio_cues.h](../../../Firmware/echoes_of_termina/src/services/audio_cues.h)
839–907, 917–964, 1024–1030. `cue_wire_free()` is tested only before a blocking cue
or asset starts; the long tone and asset loops never re-test it. In Bluetooth mode
the gate is "A2DP not started", while A2DP data is written from the Bluetooth task.
If the phone starts streaming during a cue (recorded cues can be up to 20 s), both
tasks write I2S and the PCM ring can get a second writer. The pinned A2DP library
itself warns that concurrent output activity can corrupt the legacy I2S driver.

Fix: re-check `cue_wire_free()` per chunk in both blocking loops; on loss of the wire,
stop the cue PTS/ring writes and release only a driver the cue owns. An explicit
wire generation or mutex is safer than repeated polling. A simpler product rule—do
not play blocking recorded cues while A2DP is connected—is acceptable for V2/V3.
Test with a phone connected but paused, then start playback during a long pack.

**FW-5 — Malformed `.echoes` data can hang the loop or poison pixel state.**
[lightshow.h](../../../Firmware/echoes_of_termina/src/services/lightshow.h).
The parser has three separate hazards:

- **Range loop (high):** `_lightshow_parse_addrs()` at 326–372 loops
  `for (i = first; i <= last && count < MAX_ADDR_PER_INSTR; i++)`, but increments
  `count` only for in-range addresses. A line containing `1000000000-2000000000`
  adds no addresses and the loop runs about 10^9 iterations; loading a corrupt card
  file can block the main loop until the 60 s task watchdog resets the unit.
- **FADE/NaN (medium):** the FADE percentage is `(uint8_t)atoi()` with no 0–99 check
  (448–457). The decay computes `powf(retention, fractional dt)` (559–563, 811–820)
  with a negative or >1 retention; a bad value produces NaN, which is cast into
  `uint8_t` pixel state and largely sticks.
- **Lenient tokens (low/medium):** `_lightshow_parse_time_ms()` returns 0 for any
  non-numeric timestamp, so a typo or UTF-8 BOM makes a command fire immediately;
  RGB fields are cast without range checks; long lines are truncated at 159
  characters without a refusal flag.

Fix: clamp or reject addresses outside 1..`majora_led_count` before looping; validate
and clamp FADE to 0–99 (or the editor's 1–99); require full-token parsing for time,
RGB, duration and fade; refuse truncated lines. Test the malformed cases with the
show loader and `/api/play`; a bad file must return in milliseconds, not reset.

**FW-6 — Low-battery path keeps the board awake at 240 MHz.** 
[power_saving.h](../../../Firmware/echoes_of_termina/src/services/power_saving.h)
728–733; compare the correct anchor in `power_saving_enter_standby()` at 527–540.
`_power_low_battery()` calls `_power_networks_off()`, sets
`power_last_activity_ms = millis()`, then calls `_power_sleep()`. After the 10 s
sleep the board returns to 240 MHz; the next pass sees only ~10 s of quiet and
returns at the quiet gate (1045–1058). It then stays awake for the full five-minute
window, which is exactly the load the guard tried to shed. The logs also report
time-since-boot as idle time when `power_idle_since_ms` is 0.

Fix: mirror the standby path (`power_last_activity_ms = power_idle_since_ms =
millis() - POWER_SAVING_RADIO_IDLE_MS` before `_power_sleep()`), and pass a
low-battery reason so the sleep record is honest. Verify with
`-DPOWER_AWAKE_FLOOR_MV=4200`: sleep cycles must continue, not one sleep followed
by five minutes awake.

**FW-7 — 32-bit deadline sentinels make guards active after ~24.85 days.** 
[wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h)
6423, 7179–7182; [power_saving.h](../../../Firmware/echoes_of_termina/src/services/power_saving.h)
134, 911–919; [telemetry.h](../../../Firmware/echoes_of_termina/src/services/telemetry.h)
93, 610–611. These guards test `(int32_t)(millis() - deadline) < 0` against a
`uint32_t` deadline that starts at 0 and is not cleared when it expires. At
`millis() >= 0x80000000` an unset `alarm_guard_until_ms` reads as active, swallowing
every button event before the alarm-ringing branch; a stale wake guard or telemetry
backoff can likewise become active again. On a continuously powered unit this is
reachable in normal operation; most units reboot or power down sooner, so this is
high impact and low-to-moderate likelihood.

Fix: use a 64-bit monotonic deadline (or an explicit armed/expired boolean cleared on
expiry), not a 32-bit sentinel. Adding `deadline != 0` alone does not fix a
previously-set stale deadline. Verify by forcing each deadline just past
`0x7FFFFFFF` and checking button events, alarm dismissal, wake guard, and telemetry
writes.

### 1.2 Secondary correctness and robustness findings

These are real but lower-frequency or area-specific. They are worth scheduling only
when the owning subsystem is already being touched.

| Area | Finding | Location / suggested action |
|---|---|---|
| Network state | Arduino Wi-Fi auto-reconnect can rejoin while the service state machine has moved to `NET_AP`; mDNS and OTA stay stopped until the retry timer. | [net_manager.h](../../../Firmware/echoes_of_termina/src/services/net_manager.h) 397–426. Handle `WL_CONNECTED` in `NET_AP` or disable auto-reconnect and own all attempts. |
| Web/server | `/api/files` has no entry/byte limit; `/api/alarm/sources` caps entry count but not path length. Both build large `String`s on a small heap. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 4528–4584, 6910–6964. Paginate or enforce an entry/byte budget. |
| Web/SD | Upload size is optional and free-space checking only runs when `size` is declared; upload/download do not check active playback or lightshow. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 5702–5722, 5859–5893. Require a size/cap, continuous free-space checks, and reject or queue transfers while the SD bus is in use. |
| Telemetry | Console enable/disable/erase force SD writes and are not guarded by the playback deferral; erase caps at 32 filenames and can leave files. Retention is advisory, not enforced. | [telemetry.h](../../../Firmware/echoes_of_termina/src/services/telemetry.h) 1046–1192. Defer writes, loop erase, implement or clearly defer retention. |
| SD layout | Reserved `/Echoes/Music`, `/Echoes/Lightshows`, `/Echoes/logs` folders can be deleted/renamed through the file API; upload routing and logging then fail until reboot. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 5550–5665. Protect reserved top-level paths and/or recreate required dirs lazily. |
| Alarm | The music-volume endpoint writes the player volume while an alarm rings, overriding the separate alarm level. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 4882–4899, 508–518, 1465–1466. Skip the player-volume write while `alarm_is_ringing()` and disable the music slider in the UI. |
| Audio/Bluetooth | Recorded cue assets assume the A2DP sink has an 8×512 DMA ring; the installed A2DP uses 8×64 (11.6 ms). The asset is 44.1 kHz and is not resampled to a negotiated 48 kHz sink rate. | [audio_cues.h](../../../Firmware/echoes_of_termina/src/services/audio_cues.h) 118–124, 675–683, 851–878. Use the actual 64-frame period for BT and resample/refuse mismatched rates. |
| Audio/Bluetooth | The recorded `bt-paired` cue is reachable only through the console/direct path; the normal queued connection event never selects it. | [audio_cues.h](../../../Firmware/echoes_of_termina/src/services/audio_cues.h) 651–666, 1001–1022, 1052–1069. Make the deferred pump asset-capable or add a loop-side recorded request. |
| Audio/boot | The selected cue pack is loaded in `controls_begin()`, after mode setup already fires boot/AP/BT cues; the first sound uses tones. | [main.cpp](../../../Firmware/echoes_of_termina/src/main.cpp) 143–151; [audio_cues.h](../../../Firmware/echoes_of_termina/src/services/audio_cues.h) 1083–1087. Load the pack after the SD mount and before mode setup. |
| LED/audio | The Bluetooth LED tap is fixed at 44.1 kHz stereo; 48 kHz phones mis-scale FFT bands and mono SBC sources are treated as stereo. | [led_animations.h](../../../Firmware/echoes_of_termina/src/services/led_animations.h) 96–115, 235–244. Update the tap format from the A2DP sink and split frames by its channel count. |
| Lightshow timing | FADEs continue decaying while the audio is paused, but freeze under a UI overlay because `run_lightshow()` returns before decay. | [lightshow.h](../../../Firmware/echoes_of_termina/src/services/lightshow.h) 834–837, 902–912; `ui_feedback_active()` early return. Drive decay from the playhead/time and keep command state advancing under overlays. |
| Lightshow/playback | Deleting the current track stops the player but not its lightshow; the frozen show keeps blocking generated animations. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 5550–5581 versus 4723–4744. Stop the show and release audio before deleting the file. |
| Power cue | The power-off cue is attempted before local audio is released, so it is dropped during WiFi/local playback. | [power_saving.h](../../../Firmware/echoes_of_termina/src/services/power_saving.h) 766–786. Stop audio before the cue or add a short stop/cue/latch sequence. |
| Audio ownership | WiFi cue gate treats a stopped player object as free, but the decoder's I2S driver stays installed until destruction; cues can fail with `i2s_driver_install` after a track was stopped. | [audio_cues.h](../../../Firmware/echoes_of_termina/src/services/audio_cues.h) 497–505; [controls.h](../../../Firmware/echoes_of_termina/src/services/controls.h) 146–152. Treat a non-null player as owning I2S, or release/reclaim explicitly. |
| LED count | Increasing the runtime LED count has no heap preflight; Adafruit allocation failure can freeze the strip or set `numLEDs=0`, while the requested count is still persisted. | [led_config.h](../../../Firmware/echoes_of_termina/src/services/led_config.h) 328–359, 380–387. Preflight allocation, verify `numPixels()` after `updateLength()`, and persist only after success. |
| Audio queue | `cue_play()` writes payload fields and increments `cue_seq` outside the critical section while `cue_claim()` reads them under the mutex; the Bluetooth callback is a second writer. | [audio_cues.h](../../../Firmware/echoes_of_termina/src/services/audio_cues.h) 367–415, 1052–1069. Wrap payload plus sequence in the existing critical section. |
| Lightshow/overlay | After a long `ui_preview`, missing commands fire in one catch-up burst; dense shows can stall the loop. | [lightshow.h](../../../Firmware/echoes_of_termina/src/services/lightshow.h) 834–874. Advance command state under the overlay or bound commands per frame. |
| Diagnostics | `audio_process_extern()` samples every eighth *frame*, not every eighth sample of both channels; the peak diagnostic sees only part of the left channel. | [led_animations.h](../../../Firmware/echoes_of_termina/src/services/led_animations.h) 166–198. Scan frames times channel count. |
| Console parsing | Several handlers cast `toInt()` to narrow unsigned types before clamping (`count=-1` becomes 200 LEDs), and a 400 response can leave earlier parameters applied. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 4921–4973, 4882–4899, 6811–6818, 5477–5492. Parse signed values fully, validate all parameters before applying any, and reject malformed tokens. |
| Staging | Re-staging truncates an existing good image immediately; a failed upload removes it. A leftover `/firmware.force` bypasses the staged/armed boundary. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 6089–6104, 6177–6194; [components/SDCARD/setup.h](../../../Firmware/echoes_of_termina/src/components/SDCARD/setup.h) 174–185, 252–255. Stage to `.part` and swap on success; remove `firmware.force` at START. |
| Telemetry/reboot | `/api/reboot` resets without flushing queued telemetry (up to 48 records); `/api/firmware/apply` does flush. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 6369–6383 versus 4369–4370. Flush and persist clock state before restart. |
| Telemetry tokens | Legal filenames containing commas break the documented `file=%s` format; the `oldest` JSON field is emitted unescaped. | [telemetry.h](../../../Firmware/echoes_of_termina/src/services/telemetry.h) 370–376, 1117–1142, 7227–7233. Escape or encode fields. |
| Web GET/POST | `GET /api/logs?enabled=...` changes state, so prefetch/CSRF can toggle logging. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 5367–5376, 7508–7509. Move mutation to POST only. |
| Web reply | `/api/net/connect` calls `net_connect_slot()` before sending its reply; the call disconnects Wi-Fi and marks the requested slot last-good before association succeeds. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 5139–5156; [net_manager.h](../../../Firmware/echoes_of_termina/src/services/net_manager.h) 552–563. Queue the switch after the reply and commit last-good only on success. |
| Downloads | `Content-Disposition` uses the raw base filename without RFC 5987 fallback or CR/LF/quote stripping. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 5698. Sanitize and add `filename*=UTF-8''...`. |
| Logging | Full radio URLs, including any `user:pass@` userinfo, are written to serial/telemetry. | [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 848–851, 991–1000, 1137. Redact userinfo/query. |

### 1.3 Orphaned functions and variables

The compiled translation unit is reachable from `main.cpp` through
[shared/dependencies.h](../../../Firmware/echoes_of_termina/src/shared/dependencies.h).
`record_audio_i2s.h` and `webpage_old.h` are not included. The list below is
compiled-code dead weight that has been cross-checked against the N4 ELF; absent
symbols are already discarded by the linker, so most cleanup is source hygiene, not
flash saving.

| Identifier | Where | Notes |
|---|---|---|
| `serial_outputs()`, `loopTimer`, `loopCounter`, `macAdress` | [services/serial_outputs.h](../../../Firmware/echoes_of_termina/src/services/serial_outputs.h) 6–26; [shared/variables.h](../../../Firmware/echoes_of_termina/src/shared/variables.h) 11, 13, 39 | Included at `dependencies.h:118` but never called. `macAdress` is never assigned anywhere. Remove the function, its include, and the three globals together. |
| `setup_GPIOs()` | [components/ESP32/setup.h](../../../Firmware/echoes_of_termina/src/components/ESP32/setup.h) 96–103 | Log-only body, no caller. |
| `listDir`, `removeDir`, `readFile`, `writeFile`, `appendFile`, `renameFile`, `deleteFile`, `testFileIO` | [components/SDCARD/features/sdcardFunctions.h](../../../Firmware/echoes_of_termina/src/components/SDCARD/features/sdcardFunctions.h) 6–39, 140–288 | Arduino example helpers. Only `createDir` (used by telemetry) and `removePartialUploads` (used at boot) are live. |
| `run_majoras()`, `update_onboard_LED` prototype, `update_strip` prototype | [services/led_scripts.h](../../../Firmware/echoes_of_termina/src/services/led_scripts.h) 6–61 | The only `handle_led_scripts()` call is commented out at [main.cpp](../../../Firmware/echoes_of_termina/src/main.cpp) 228; no definition exists. The file is legacy. Delete it or wire a real handler. |
| `led_rail_resistance_mohm()` | [services/led_config.h](../../../Firmware/echoes_of_termina/src/services/led_config.h) 149–153 | No caller; `led_suggested_budget_ma()` remains live. |
| `lightshow_loaded_count()` | [services/lightshow.h](../../../Firmware/echoes_of_termina/src/services/lightshow.h) 769 | No caller; `show_fired_count` remains live in logs. |
| `audio_set_volume_percent()`, `audio_prev_track()`, `audio_restart_track()` | [services/wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h) 7898–7955 | Public facade functions with no caller and no route table reference; their underlying helpers are live. |
| `show_current_index` | [services/lightshow.h](../../../Firmware/echoes_of_termina/src/services/lightshow.h) 195, 728, 872 | Write-only placeholder: reset and incremented, never read. Remove or use it. |
| `server_certificate` | [shared/constants.h](../../../Firmware/echoes_of_termina/src/shared/constants.h) 19–22 | Zero references. |
| `display_started`, `globalTimer`, `debugWifi` | [shared/variables.h](../../../Firmware/echoes_of_termina/src/shared/variables.h) 7, 12, 30 | Zero references; the display variable is the remainder of the removed OLED/display path. |
| Unused macros | `CUE_ASSET_TAIL_FRAMES` ([audio_cues.h](../../../Firmware/echoes_of_termina/src/services/audio_cues.h) 124), `POWER_DRAIN_MAX_MA` ([led_config.h](../../../Firmware/echoes_of_termina/src/services/led_config.h) 92), `MAX_ADC_SAMPLES`/`OVERSAMPLING_RESOLUTION` ([variables.h](../../../Firmware/echoes_of_termina/src/shared/variables.h) 23–24), `one_second_in_microseconds` ([constants.h](../../../Firmware/echoes_of_termina/src/shared/constants.h) 5), `PINOUT_BUTTON_RTC`/`PINOUT_BUTTON2_RTC` ([pinout.h](../../../Firmware/echoes_of_termina/src/shared/pinout.h) 57, 113–114) | Delete or use in a real guard; `POWER_DRAIN_MAX_MA` is also cited in the power-characterisation doc. |
| Generated length constants | `PORTAL_HTML_GZ_LEN`, `CONTROL_HTML_GZ_LEN` | [generated/web_pages.h](../../../Firmware/echoes_of_termina/src/generated/web_pages.h) 696, 1620. Handlers use `sizeof()`; fix `tools/build_web.py` rather than hand-editing the generated file. |
| Unused libraries | `Adafruit BusIO`, `Adafruit GFX Library`, `Adafruit SSD1306`; `<LittleFS.h>`; SimpleFTPServer/FTP code (disabled by `PORTAL_ENABLE_FTP=0`) | [platformio.ini](../../../Firmware/echoes_of_termina/platformio.ini) 52–55; `dependencies.h:56`. Removing the display libs also matches dropping the V2 I2C/OLED path. Keep the FTP flag and library together if the feature is wanted. |

**Not orphans—do not delete.** `setup()`/`loop()` are Arduino entry points;
`testSPIRAM()` is the weak PSRAM override; the five weak audio callbacks in
[wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h)
265–318 and the two weak `audio_process_*` hooks in
[led_animations.h](../../../Firmware/echoes_of_termina/src/services/led_animations.h)
166–204 are called by the vendor library; every `_portal_*` handler is referenced by
the `portal_server.on()` table at `wifi_portal.h:7471–7536`; `cue_mix`,
`led_audio_bt_stream`, `on_button_event` and the A2DP/clock callbacks are registered
function pointers.

**Not compiled.** [record_audio_i2s.h](../../../Firmware/echoes_of_termina/src/components/ESP32/features/record_audio_i2s.h)
is not included anywhere. It is microphone scaffolding; if retained, note that it
hard-codes the left slot while the V2 board default is the right slot.
[webpage_old.h](../../../Firmware/echoes_of_termina/src/services/webpage_old.h) is
the documented legacy page archive and should not be treated as dead runtime code.

**Variant-only symbols.** The stage-image state at `wifi_portal.h:6069–6079` is only
used by the `ECHOES_OTA` path; N4 leaves most of it unused. `ota_running()` and
`progresscallback()` are OTA-only (live in release builds, unused in the N4 bench
build); `led_note_rail_measurement()` is called only by the `STRESS_TEST` bench
build. `adcCellReading`/`adcCellVoltage` are V2-only; the V2-only `Strip_output`,
`button2` and `pwr_src` appear only in compile-time pin invariants and have no
runtime reader. Do not delete these while trying to make one build warning-clean;
guard them by build capability if cluttering is the goal.

### 1.4 Build and maintenance traps

- **A2DP dependency is not pinned.** [platformio.ini](../../../Firmware/echoes_of_termina/platformio.ini)
  line 50 uses `ESP32-A2DP.git#main`. The DMA-ring and concurrent-I2S findings above
  were checked against the `.pio/libdeps` snapshot; a future `main` can change them.
  Pin a commit for reproducible firmware.
- **The draft portal is behind the installed page.** [webpage2/portal.html](../../../Firmware/echoes_of_termina/webpage2/portal.html)
  still says “28-LED mask only” (line 133) and disables the layout test unless
  `d.leds===28` (617–618); the installed literal in
  [wifi_portal.h](../../../Firmware/echoes_of_termina/src/services/wifi_portal.h)
  1744/2228 supports 12 LEDs. Running
  `install_firmware.py` (removed in build 65)
  would overwrite the installed literal with the older draft and regress the
  12-LED UI. Treat the literals in `wifi_portal.h` as the served source of truth
  until the draft is caught up.
- **Single-TU include order is load-bearing.** Cross-service constants live in the
  header that happens to precede their user (`POWER_ALARM_ONLY_MV` in `wifi_portal.h`
  used by `power_saving.h`; `WIFI_MIN_HEAP_KB` similarly). Do not reorder includes
  casually. If touching this area, move shared thresholds and the `on_button_event`
  prototype into a small shared API header; no need to split the translation unit.
- **Stale comments and docs.** Several comments still say 180 s watchdog (actual 60 s
  at `components/ESP32/setup.h:80–81`), 30-minute idle/late sleep (actual single
  five-minute window), `power_saving_sleep_now()` (actual
  `power_saving_enter_standby()`), and “V2 probe/DO NOT BUILD” (V2's map is now
  synced). Update them with the code or docs changes; they will mislead the next
  agent.
- **Do not expand the huge single translation unit.** The header-only include order
  is unusual but deliberate and stable. Splitting it, adding dynamic allocation in
  hot paths, or changing the FFT/audio ownership model is a much larger risk than
  the localized bug fixes above.
- **Prefer explicit state over timestamp sentinels.** A small `armed` flag beside a
  deadline, or a `wire_owner` enum, is easier to reason about than a zero timestamp
  plus a signed difference. The same applies to voltage checks: one
  `adc_voltage_valid()` helper would keep the zero-reading guard consistent at all
  cutoff sites instead of the four separate checks that currently disagree.
- **Make the V2 trim compile-time explicit.** If the mic, I2C port or strip channel
  is removed, gate their `pinout.h` defines and dead source with the existing
  `#if defined(...)` / feature-flag style rather than leaving comments. That keeps
  the firmware honest for the budget board and prevents an accidental future enable.
- **Keep one table per vocabulary.** Cue names are restated in `cue_asset_name()`,
  `cue_patterns[]`, `_sounds_cues[]` and the tooling; `led_envelope_12_b` duplicates
  `led_layout_mask_12`. Derive these from one table or alias them before adding more
  variants. This is behavior-preserving and reduces drift.

### 1.5 Field-log signal worth chasing

The [2026-12-12 bench log](../../../Tools/Bench/Collected%20logs/2026-12-12.txt)
contains four `WDT` records: `stall_ms=10017` at 13:46:46, `10015` at 13:49:52,
`10013` at 16:07:03, and `476683` at 16:18:03. The record name is misleading: it is
the telemetry loop-gap detector in [telemetry.h](../../../Firmware/echoes_of_termina/src/services/telemetry.h)
828–840 that logs any gap over 5 s, not a hardware watchdog reset. The 10 s entries
may be legitimate long cues or another blocking path (documented recorded cues can
last up to 20 s, which the detector currently mislabels as WDT). The 476 s entry is
not explained by any known legitimate block, and a 60 s task watchdog should have
reset a genuinely blocked main loop; that inconsistency deserves a dedicated serial
trace before the firmware is called fully stable. The 40 s entry after the 12-10
stress test is expected from the blocking bench test and should not be mixed in.

### 1.6 Verified safe / do not re-check

The 12-LED and 28-LED layout tables are complete permutations with correct mirror
pairs and guarded indexing; the FFT/envelope hot paths allocate no per-frame heap
memory; the vendored audio library's IIR-history, dropped-frame and
`playI2Sremains()` clamp patches are present; decoder and lightshow share the same
main-loop task and the SD bus has no second writer in normal mode; the WebServer is
synchronous and does not race the renderers; path traversal is rejected at the
`/Echoes` boundary; upload `.part` cleanup and route registration are deliberate;
OTA SHA/size verification is present (its gap is target identity, not the hash
mechanics); the AP password is not returned by `/api/net`.

---

## 2. Echoes V2 hardware trimming

### 2.1 Current V2 baseline

The [V2 schematic](../../../Hardware/PCBs/Echoes_V2/Echoes_V2.kicad_sch) has 114
non-power symbols: 107 BOM parts, three solder jumpers (JP1–JP3), and four
mounting holes. The [V2 PCB](../../../Hardware/PCBs/Echoes_V2/Echoes_V2.kicad_pcb)
has the same 114 references, 160 tracked segments and 92 vias, but 64 of the 114
footprints sit outside its 99.0 × 59.5 mm outline. There is no `production/`
directory (no BOM, CPL or gerbers), and the V2 PDF predates the latest edits. The
12-09 [Schematic review.md](../../../Hardware/PCBs/Echoes_V2/Docs/Schematic%20review.md)
predates the 12-10 JLC substitutions and the board update; its “115 components / 105
footprints” counts and parity table are stale. This audit's KiCad ERC pass reported
63 violations (mostly library/field/power-flag noise); the review's recorded 70 is
also stale.

**New blocking defect — D1/D10 clamps are open.** The 12-10 substitution changed
`D1` and `D10` to `BZT52C3V3` / `Diode_SMD:D_SOD-123` / `C19077396`, but left the
three-pin `ALeoExpress:BZV55B3V0` symbol (A = pin 1, K = pin 3). The SOD-123
footprint has pads 1 and 2 only. On the PCB, D1 and D10 pad 1 is GND and pad 2 has no
net; the intended signal pin (D1 RX0 / D10 Button_GPIO) is absent. The clamps are
electrically inert. ERC does not catch this because the symbol pin is connected in
the schematic. Fix the symbol/footprint pin mapping (use a verified two-pin zener
symbol with the SOD-123 part, or revert to the BZX84C3V3/SOT-23 pair after checking
sourcing) before layout. Do not simply delete `D1`/`D10`.

Evidence: the V2 schematic's D1 symbol is at lines 18871–18895 and D10 at 27835–27862;
its PCB pads are at 20338–20348 and 1012–1022 respectively. Netlist export shows
D1.3 on `RX0` and D10.3 on `Button_GPIO`, with no node on either pad 2.

V2 already omits V3's 10-pixel WS2812B chain, its five DF13 mask-chain ports, the
discrete Q3/Q4 4 A mux, the module-style amp alternates, the second battery
input/fuse, the alternative 5 V input, V3's SS34 input diode and 220 mΩ
charger-input resistor, the PWR_SRC divider and fiducials. It already uses
JLC-friendly substitutions (`C15850` 10 µF, `C16581` TP4056, `C81598` 1N4148W,
`C20069135` BC847, `C8545` 2N7002, `C19077396` zener) instead of several of V3's
codes. Keep those; do not blindly copy V3's BOM codes.

### 2.2 What the firmware actually uses

| V2 feature | Firmware reality | Trim implication |
|---|---|---|
| Microphone `U6`/`R10`/`JP3` | `record_audio_i2s.h` is not included anywhere; the board default is the right slot while that file hard-codes left. | Safe to cut for V2 if the mic is not on the roadmap; the code is currently dead. |
| `TOUCH2`/`button2` | `button2` appears only in pinout/invariants; `buttons.h` has only PROG and EXT. | Safe to cut; keep TOUCH1, the whole user map and wake source. |
| `Strip_output`/`J2`/`R21` | Defined only in `pinout.h`; only the mask NeoPixel channel is driven. | Safe to cut for V2; it also reduces the 2.5 A load. |
| `pwr_src` | Defined only in `pinout.h`; never read. | Not worth cutting for one resistor; leave as future scaffolding. |
| I²C/OLED `PORT2`/`R26`/`R27` | `Wire.begin()` runs once; no device code; Adafruit display libraries are unused. | Cut for V2 and remove/guard `Wire.begin()`; lose the expansion path. |
| Second amp `U7` | Both amps share I2S0; channel is set by a hardware strap, not a GPIO. | A feature cut, not an unused circuit. Mono is an aggressive option only. |
| CH340C `U9` + auto-reset | UART0-based; OTA/flashing path uses the module. | Removable only with a proven factory UART/pogo path; see below. |
| TP4056, battery, F1, U10, latch, LDO, SD, D8/R31 | `adc_cell` and rail ADC are live; TP4056/battery are fixed constraints; D8 is required for download mode even without CH340. | Keep. |

### 2.3 Ranked options

Reference designators below are V2 only; V2/V3 designators collide.

| # | Trim | Refs | Firmware change | Indicative saving / risk |
|---|---|---|---|---|
| 1 | Microphone | `U6`, `R10`, `JP3` | None required; optionally remove/guard the orphan file and comments. | 2 BOM parts + jumper footprint; module price unverified; ~1.4 mA always-on; largest safe BOM cut. Low risk unless mic is on the roadmap. |
| 2 | Green rail LEDs | `D4`, `D5`, `D6`, `R11`, `R22`, `R5` | None. | 6 parts; removes quiescent LED drain. Keep charger LEDs D2/D3/R1. Low risk. |
| 3 | TOUCH2 | `TOUCH2`, `R8`, `R44` | None; optionally remove `button2` define/invariants. | 3 parts + external module/wiring. Low; frees GPIO32. |
| 4 | I²C/OLED port | `PORT2`, `R26`, `R27` | Remove/guard `Wire.begin()`; drop unused display libs. | 3 parts + DF13. Low; loses expansion. |
| 5 | Strip port | `J2`, `R21` | None; optionally remove `Strip_output` define. | 2 parts + terminal block. Low–medium; loses V3 strip parity. |
| 6 | Charger LEDs | `D2`, `D3`, `R1` | None. | 3 parts; loses visible charge indication. Low. |
| 7 | UART expansion port `PORT1` | `PORT1` | Keep while CH340 stays; with CH340 removed keep it or add pogo pads. | Tiny saving, high option value. Keep in the safe tier. |
| 8 | Second amp → mono | `U7`, `J6`, `R25`, `R23`, `JP1`, `C13`, `C14`; change `R37` 10 k → ~680 k | None if the remaining amp U4 is strapped to `(L+R)/2`; no pinout change. | 6 parts + jumper; ~$1.1–1.4; loses stereo; new strap value needs bench verification. |
| 9 | CH340C + USB auto-reset/USB data | `U9`, `Q6`, `Q7`, `R48`, `R49`, `R36`, `R45`, `R16`, `R17`, `C26` | No code change; keep UART0 `Serial`, OTA, `D8/R31`, `R19`; flash UART0 via PORT1/pogo with manual PROG/RESET. | 10 parts; ~$0.4–0.65 plus 10 placements/5–10 min hand work. Loses USB console/auto-reset; requires a proven programming fixture. |
| 10 | WROOM N8R2 → N4 | `U3` | New V2 4 MB single-slot env (`ECHOES_HAS_PSRAM=0`, `ECHOES_FLASH_MB=4`, `4mb-single`, likely `ECHOES_NO_OTA=1`) and memory review. | ~$0.8–1.0 at 100 pcs; loses PSRAM and OTA for the current V2 image (~2.17 MB). High risk; recommend keeping N8R2. |
| 11 | WROOM module → bare ESP32 QFN | Replace `U3` | New flash, crystal, RF matching/antenna, external PSRAM and certification. | Bare ESP32 ~$2.0–2.9 versus WROOM ~$3.6–4.4, but added parts, QFN hand assembly, RF layout, test and certification erase the saving. Reject for this product stage. |
| 12 | Battery/charger | `BATT1`, `F1`, `U1`, `R2` | None. | Already one battery/fuse; must stay per owner constraint. Optional `R2` 2.2 k → 2.7 k if a 500 mA USB contract must be respected. |

Indicative LCSC/listing ranges seen on 2026-12-14: ESP32-WROOM-32E-N8R2
[C5361945](https://www.lcsc.com/product-detail/C5361945.html) ~$3.6–4.4;
ESP32-WROOM-32E-N4 [C701341](https://www.lcsc.com/product-detail/C701341.html)
~$2.5–3.8; bare ESP32-D0WD-V3
[C967021](https://www.lcsc.com/product-detail/C967021.html) ~$2.0–2.9; CH340C
[C84681](https://www.lcsc.com/product-detail/USB-ICs_WCH-Jiangsu-Qin-Heng-CH340C_C84681.html)
~$0.31–0.55; MAX98357AETE+T [C910544](https://www.lcsc.com/product-detail/C910544.html)
~$0.77–1.17; LM66200DRLR
[C3235556](https://www.lcsc.com/product-detail/ORing-Controllers_Texas-Instruments-LM66200DRLR_C3235556.html)
~$0.24–0.40; TP4056 [C16581](https://www.lcsc.com/product-image/C16581.html) ~$0.09;
microSD
[C7529392](https://www.lcsc.com/product-detail/SD-Card-Memory-Card-Connector_SHOU-HAN-TF-CARD-XG8P-H1-5_C7529392.html)
~$0.07–0.12. The INMP441 module has no LCSC code on either board, so its cost must be
quoted separately. Treat all of these as non-binding snapshots.

### 2.4 Recommended tiers

**Tier 1 — recommended safe trim.** Remove the mic, TOUCH2, I2C/OLED port, and green
rail LEDs; optionally remove the strip port. Keep CH340C, stereo amps, PORT1, mask
output, N8R2, TP4056/BATT1/F1, U10, latch, LDO, SD, D8/R31 and D1/D10 (fixed). The
result is about 93 BOM parts (91 with the strip cut), with only `Wire.begin()`/unused
lib adjustments in firmware and no new environment. This is the best cost/risk
balance.

**Tier 2 — aggressive budget.** Add the strip port, mono conversion, the CH340C
block, optional charger LEDs, and optional PORT1 removal if a pogo fixture exists.
The result is roughly 72 BOM parts and a further ~$2–2.5 BOM saving, but it requires
a factory flashing path, loses stereo/USB serial, and needs more bench work. The
2.5 A LM66200 ceiling is still fixed; fixing the firmware's dead
`POWER_DRAIN_MAX_MA 4000` and documenting a total LED+audio budget is separate.

**Do not trim.** `U1` TP4056, `BATT1`, `F1`; `U10` LM66200 (V2 has no discrete
alternate); `Q1/Q2` latch and BT5; LDO/bulk `C25`; SD and `D8/R31`; ADC dividers and
`adc_cell`; USB-C and the CC pull-downs; mask output `J5/R14`; at least one
amp/speaker path; TOUCH1. Keep the module antenna keepout. Do not remove the clamps
`D1/D10`—fix them.

### 2.5 The named trim questions

**Remove CH340C?** It is not a huge BOM item; the 10-part block saves roughly $0.4–
0.65 and about 10 hand placements/5–10 minutes. The real cost is the loss of the USB
serial console, automatic DTR/RTS reset, and plug-in programming convenience. The
product can still use OTA and SD firmware update, and `PORT1`/pogo plus PROG/RESET
remains a manual recovery path. `D8/R31` must stay: V3's own
[Staleness check.md](../../../Hardware/PCBs/Marajoara_V3/Docs/Staleness%20check.md)
104–115 says download mode is lost without D8 even when CH340 is absent. Make this
Tier 2, not the default, and only after the UART fixture is proven.

**Replace the WROOM with a bare QFN ESP32 plus basic parts?** Reject. The module
includes flash, PSRAM (on N8R2), crystal, RF matching, antenna, shielding and
modular certification; a bare ESP32 needs all of those plus a much harder QFN
assembly and RF test/certification. The raw module price gap (~$3.6–4.4 versus
~$2.0–2.9 for the SoC) is smaller than the added parts and engineering. V3 already
uses the module and its parts are purchased; commonality is worth more than the
nominal saving at this volume.

**N8R2 vs N4?** Keep N8R2. N4 has no PSRAM, and the current V2 env assumes it; the
app image is ~2.17 MB and does not fit a 4 MB dual-slot OTA layout, so dropping to
N4 also drops OTA and needs a memory re-baseline. Any 4 MB module variant would need
a new environment and a V2 build/test pass; not a budget drop-in today.

### 2.6 Open decisions

- Is the microphone on the V2 roadmap? If not, cut it (Tier 1). If yes, fix the
  uncompiled scaffold's left/right-slot mismatch and provide an acoustic path.
- Is V2 allowed to be mono and/or one LED channel? If not, keep both amps and the
  strip; that is still a coherent budget board.
- Keep USB serial/CH340, or accept a UART/pogo factory fixture plus OTA for the
  initial flash?
- Confirm N8R2 cost/stock and PSRAM/OTA requirement; current recommendation is
  N8R2.
- Fix `D1/D10` with a verified two-pin symbol for `BZT52C3V3`/SOD-123, or revert to
  BZX84C3V3/SOT-23 and check the JLC library/stock.
- Document `PORT1` as the 3-wire UART (V2's UART port) rather than adding a 3.3 V
  pin; the V3 PORT2 precedent is deliberate. E4: confirm the 2.5 A V2 ceiling and
  remove or correct the dead 4 A constant. E6: accept the simpler V1-style 5 V front
  end or add V3's protection.
- Single pack and ~545 mA charge current, or lower `R2` to ~2.7 k for the 500 mA USB
  default tier?

### 2.7 V2 handoff checklist

1. **Fix the schematic first:** D1/D10 symbol/pad mapping; then delete the chosen
   trim references and update the PCB from schematic. Remove the old 160 segments/
   92 vias rather than trying to preserve partially placed legacy routing.
2. **Re-export and validate:** netlist, ERC, BOM/CPL, DRC; verify every D1/D10
   signal pin has a net and no single-pad nets remain (also check USB D+/D- if
   CH340 is removed); confirm module naming and all LCSC codes.
3. **Update the docs with the schematic:** the V2 review (new D1/D10 regression,
   current counts/board state, E3/E4/E6/E8–E11, JLC substitutions), the Hardware
   README's V2/feature/pin-map text, the stale V2 comments in `pinout.h` and
   `platformio.ini`, and the firmware's `Wire.begin()`/mic/second-button/strip
   descriptions.
4. **Prove the board:** no V2 build exists. After the decisions, run the V2 env
   (not in this audit), verify PSRAM/partition/OTA behavior, flash via UART, test SD
   mount, audio, mask output, OTA/SD update, and the D8 download-mode ROM banner with
   an SD card inserted. If CH340 is removed, repeat the manual flash through
   PORT1/pogo. If mono, measure the new SD_MODE divider on the bench.
5. **Update docs/price assumptions at order time.** The V2 kit is not in
   `production/`; generate it after the trim decision and record the actual BOM.

**V3.** No changes recommended. It is the frozen full board; keep TP4056, battery
input, U10, D8/R31 and the verified production package. V2 is the only trimming
target.

---

## Audit limitations

- No firmware build, flash, or hardware test was performed; compiler warnings and
  runtime behavior remain unverified. V2 has never been built.
- Orphan checks are static plus the N4 ELF; the V1 production ELF is older than
  current source.
- The bench-log stall entries are symptoms, not a diagnosis; the 476 s entry needs a
  dedicated capture.
- Prices are indicative 2026-12-14 snapshots and do not include assembly, tax,
  shipping, or the V2 PCB.
