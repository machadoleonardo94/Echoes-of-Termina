#if !defined(SERVICE_CONTROLS)
#define SERVICE_CONTROLS

//? ------------------------------------------------------------------------------------------
//*! Controls — the action layer: what each gesture means.
//*!
//*!  services/buttons.h turns pin levels into gestures and knows nothing else.
//*!  This file is the only place that decides what a gesture MEANS, so the
//*!  interface can be argued about (and changed) without touching the state
//*!  machine.
//*!
//*!  ── The map ────────────────────────────────────────────────────────────────
//*!  The wall product (docs/gesture-map-v3.md §4). One reachable input, TOUCH1 on
//*!  `button`; PROG is the service button and appears nowhere in this table.
//*!
//*!    gesture          action
//*!    click            resume / play / next   (the "most useful thing" rule)
//*!    hold + release   pause — never resume
//*!    double           lights: none → envelope → fft → off
//*!    triple           switch mode (reboots)
//*!    4 s              network / standby state machine (§6.4)
//*!    PROG 4 s         power off (service gesture, §4.2)
//*!
//*!  There is no volume gesture any more: the level is console/phone only, and
//*!  the ramp that used to ride REPEAT was removed rather than left unbound
//*!  (§4.4). REPEAT is still emitted and logged by buttons.h; nothing here
//*!  consumes it, which is what keeps a long hold from doing anything at all
//*!  until it is released.
//*!
//*!  ── Why there is a mode branch in every action ───────────────────────────
//*!  The device has two playback backends and they are not interchangeable:
//*!    Bluetooth mode  — the phone is the transport. AVRCP passthrough commands
//*!                      (play/pause/next) are the only way in, and there is no
//*!                      local track, no playlist and no seek.
//*!    WiFi/standalone — the SD player or the radio is the transport: real
//*!                      playlist index, real pause, real favourites.
//*!  Same gesture, two backends. Keeping the branch in one visible place is the
//*!  point of this file.
//*!
//*!  ── Volume ────────────────────────────────────────────────────────────────
//*!  One model, owned by wifi_portal.h: a percent in NVS ("audio"/"volume"),
//*!  applied to whichever backend is live — a2dp_sink.set_volume(0..127) in
//*!  Bluetooth mode, player->setVolume(0..21) locally. No gesture touches it, so
//*!  all this file still does is push the saved level into the backend at boot.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

void on_button_event(ButtonId id, ButtonEvent event, uint16_t held_ms);
void controls_poll();
void controls_begin();

// Defined further down, next to the other playback actions; the click falls back
// to it when there is nothing loaded to resume or advance.
static void ctrl_play_from_idle();

// ---------------------------------------------------------------------------
// Gesture state that spans events
// ---------------------------------------------------------------------------
//
// There is none for the hold any more: it acts the moment it is recognised (600 ms).
// The old design committed the pause on RELEASE so that a hold which went on to 4 s
// would not pause on its way — see the note at BTN_EV_HOLD for why that was wrong.

// The lights-off state runs its four confirmation blinks FIRST and switches the
// strip off afterwards, because setBrightness() scales the ui_feedback overlay
// too — switching off now would make the confirmation invisible. controls_poll()
// closes that gap.
static bool ctrl_lights_off_pending = false;

// Standby grace (docs/gesture-map-v3.md §7): 0 = not counting down. A new raw press
// cancels; the press that made the 4 s gesture does not (it is already on the line).
#define CTRL_STANDBY_GRACE_MS 3000UL
static uint32_t ctrl_standby_at_ms = 0;
static uint8_t ctrl_standby_mask = 0; // raw press mask as of the previous pass

static const uint32_t CTRL_BLUE = 0x0000FF;   // majora.Color() packs NEO_RGB; see ctrl_lights()
static const uint32_t CTRL_WHITE = 0xFFFFFF;
static const uint32_t CTRL_RED = 0xFF0000;

// ---------------------------------------------------------------------------
// Volume: boot-time application only
// ---------------------------------------------------------------------------
//
// The level itself is NOT cached here. wifi_portal.h owns it (percent + the
// decoder step derived from it, one NVS key, one writer) because the console's
// slider writes the same value; a copy in this file would go stale the moment
// the slider moves.

// Pushes the current level into whichever backend is live. The caller has already
// stored the percent — this is only the backend-specific half, and at boot it is
// what brings Bluetooth up at the saved level instead of full scale.
static void ctrl_volume_apply()
{
    uint8_t percent = audio_volume_percent();

    if (active_mode == MODE_BLUETOOTH)
    {
        // 0..127 is the sink's range, so 100% lands on the full-scale value
        // setup_bluetooth_mode() used to hard-code.
        uint8_t step = (uint8_t)(((uint16_t)percent * 127) / 100);
        a2dp_sink.set_volume(step);
        LOG("[CTRL] volume %u%% (A2DP step %u/127)\n", (unsigned)percent, (unsigned)step);
    }
    else
    {
        LOG("[CTRL] volume %u%% (player step %u/21)\n",
            (unsigned)percent, (unsigned)player_volume);
    }
}

// ---------------------------------------------------------------------------
// Destructive-action guard
// ---------------------------------------------------------------------------
//
// The diagnostic build (-DBUTTON_TRACE=1) exists to verify BUTTON INPUT. Three of
// the actions below would end that verification on the spot: a mode switch reboots
// the CPU (and, in WiFi mode, drops the link the test firmware arrived on), a
// standalone show can tear WiFi down, and a power-off ends the session. They are
// therefore logged and skipped there, so a misread gesture cannot cost the bench.
#if BUTTON_TRACE
#define CTRL_SUPPRESS_DESTRUCTIVE 1
#else
#define CTRL_SUPPRESS_DESTRUCTIVE 0
#endif

static bool ctrl_may_run(const char *what)
{
#if CTRL_SUPPRESS_DESTRUCTIVE
    LOG("[CTRL] %s — suppressed (diagnostic build; reboot/show/power-off disabled)\n", what);
    return false;
#else
    (void)what;
    return true;
#endif
}

// A synchronous cue needs the I2S wire, and a PAUSED player still holds it: the
// driver stays installed even while it produces no samples. Attempting the wire
// anyway makes the audio library log `E I2S: register I2S object to platform
// failed` and the cue is skipped (bench, 2026-11-27 14:11:58, right after a
// hold-pause). So anything loaded means the mixer, not the wire.
//
// In WiFi mode "the mixer" is nothing at all — the stream mixer is off — so a queued
// cue there is dropped by design; the strip answers instead (§4.5).
static void ctrl_cue(CueKind kind)
{
    if (audio_has_track() || is_lightshow_playing())
        cue_play(kind);
    else if (!cue_play_now(kind))
        cue_play(kind);
}

// One red blink + the falling buzz (docs/gesture-map-v3.md §4.5).
static void ctrl_deny(const char *why)
{
    LOG("[CTRL] denied: %s\n", why);
    ui_flash(1, CTRL_RED);
    ctrl_cue(CUE_DENY); // through the same chooser: WiFi idle has no queued sink
}

// ---------------------------------------------------------------------------
// Bluetooth transport state
// ---------------------------------------------------------------------------
//
// AVRCP absolute-volume/playback notifications are the only view of the phone's
// transport state. Until one arrives we assume the phone is playing, because that
// is the state in which someone reaches for the button — and a wrong guess costs
// one extra press, not a wrong action.
static esp_avrc_playback_stat_t bt_play_status = ESP_AVRC_PLAYBACK_PLAYING;
static bool bt_status_from_phone = false;

static void ctrl_on_bt_play_status(esp_avrc_playback_stat_t status)
{
    bt_play_status = status;
    bt_status_from_phone = true;
    LOG("[CTRL] phone playback status -> %d\n", (int)status);
}

// ---------------------------------------------------------------------------
// Playback actions
// ---------------------------------------------------------------------------

// Hold-commit: pause, never resume. A hold on an already-paused source must be a
// no-op, which is why this calls the explicit pause and not a toggle.
static void ctrl_pause_now()
{
    if (active_mode == MODE_BLUETOOTH)
    {
        if (!a2dp_sink.is_connected())
        {
            ctrl_deny("pause: no Bluetooth source connected");
            return;
        }
        // AVRCP pause asks the PHONE to stop; it blocks this task for ~100 ms
        // (execute_avrc_command's PRESSED/delay/RELEASED), which is acceptable
        // once on the release of a deliberate long press.
        a2dp_sink.pause();
        bt_play_status = ESP_AVRC_PLAYBACK_PAUSED;
        ui_flash(2, CTRL_WHITE);
        cue_play(CUE_PAUSE);
        LOG("%s\n", "[CTRL] AVRCP pause");
        return;
    }

    if (!audio_pause_now())
    {
        // Nothing to pause: idle, or a stream that cannot pause yet. The map says
        // a hold in idle does nothing, so this is quiet on purpose.
        LOG("%s\n", "[CTRL] pause: nothing playing");
        return;
    }
    ui_flash(2, CTRL_WHITE);
    cue_play(CUE_PAUSE);
}

// Click. "The most useful thing a click can do, given what the device is doing":
// resume if paused, advance if playing, start if idle. One button, one rule.
static void ctrl_click()
{
    if (active_mode == MODE_BLUETOOTH)
    {
        if (!a2dp_sink.is_connected())
        {
            ctrl_deny("click: no Bluetooth source connected");
            return;
        }
        LOG("[CTRL] click: phone status %d (%s)\n", (int)bt_play_status,
            bt_status_from_phone ? "reported by phone" : "assumed");
        if (bt_play_status == ESP_AVRC_PLAYBACK_PAUSED)
        {
            a2dp_sink.play();
            bt_play_status = ESP_AVRC_PLAYBACK_PLAYING;
            cue_play(CUE_PLAY);
            LOG("%s\n", "[CTRL] AVRCP play");
        }
        else
        {
            a2dp_sink.next();
            cue_play(CUE_NEXT);
            LOG("%s\n", "[CTRL] AVRCP next");
        }
        return;
    }

    // Local playback, in the order the map's columns are read.
    if (!audio_has_track())
    {
        ctrl_play_from_idle();
        return;
    }

    if (audio_is_paused())
    {
        if (audio_resume_now())
            cue_play(CUE_PLAY);
        else
            ctrl_deny("resume failed");
        return;
    }

    if (audio_is_radio())
    {
        // A stream has no next track: its "next" is the next saved favourite, and
        // the blink count reports which one (docs/gesture-map-v3.md §4.5).
        int8_t fav = audio_next_favorite();
        if (fav < 0)
        {
            ctrl_deny("next: no other radio favourite");
            return;
        }
        ui_flash((uint8_t)(fav + 1), CTRL_BLUE);
        cue_play(CUE_CONFIRM);
        return;
    }

    audio_next_track();
    ui_flash(1, CTRL_BLUE);
    cue_play(CUE_NEXT);
    LOG("%s\n", "[CTRL] next track");
}

// "Play" for this device: the exact last source; a standalone show only when no
// card source is remembered at all.
//
// The branch is chosen by the remembered KIND, not by Wi-Fi. If the last thing
// played was SD, the radio is never tried, even when Wi-Fi happens to be up. The
// card is only a fallback when the remembered source WAS the radio and the stream
// cannot start (no Wi-Fi, no remembered URL, no usable favourite).
static void ctrl_play_from_idle()
{
    if (active_mode != MODE_WIFI)
    {
        // Bluetooth mode has no local player to start: the Audio constructor
        // installs I2S_NUM_0, which the A2DP sink already owns.
        ctrl_deny("play: Bluetooth mode plays from the phone, not the card");
        return;
    }
    if (!ctrl_may_run("play from idle"))
        return;

    if (audio_last_source_is_radio())
    {
        // Last source = radio. Resume that stream; only if it cannot start does
        // the card become a fallback.
        if (WiFi.status() == WL_CONNECTED)
        {
            const int8_t fav = audio_radio_start_last();
            if (fav != -1) // >= 0: favourite slot; -2: exact remembered URL
            {
                if (fav >= 0)
                {
                    LOG("[CTRL] idle click — restarting the radio (favourite %u)\n",
                        (unsigned)(fav + 1));
                    ui_flash((uint8_t)(fav + 1), CTRL_BLUE);
                }
                else
                {
                    LOG("%s\n", "[CTRL] idle click — resuming the remembered stream");
                    ui_flash(1, CTRL_BLUE);
                }
                cue_play(CUE_PLAY);
                return;
            }
            LOG("%s\n", "[CTRL] remembered stream unavailable — trying the last SD source");
        }
        else
        {
            LOG("%s\n", "[CTRL] last source was radio but Wi-Fi is down — trying the last SD source");
        }
    }

    // Last source = SD (or the remembered radio could not start): resume the
    // exact card path. The radio is deliberately not tried here.
    if (!sdcard)
    {
        ctrl_deny("play: no SD card");
        return;
    }

    if (audio_last_sd_path()[0] != '\0')
    {
        LOG("[CTRL] idle click — resuming the last SD source: %s\n",
            audio_last_sd_path());
        cue_play(CUE_PLAY);
        ui_flash(1, CTRL_BLUE);
        if (audio_play_last_sd())
            return;
        // A remembered card source that failed is not replaced by a random
        // lightshow: that loses the folder the user was in. Deny and stay put.
        ctrl_deny("play: the last SD source could not start");
        return;
    }

    LOG("%s\n", "[CTRL] idle click — no last SD source, starting a standalone show");
    cue_play(CUE_PLAY);
    trigger_standalone_show();
}

// ---------------------------------------------------------------------------
// Lights
// ---------------------------------------------------------------------------
//
// The map cycles NONE → ENVELOPE → FFT → off. The fourth state is NOT an anim
// enum value: it is a session-only brightness override (led_config.h), so the
// saved level survives and the next boot comes up lit. See §4.3.
static void ctrl_cycle_lights()
{
    if (led_off_override_active())
    {
        // Back on. Restore the level BEFORE the confirmation blink: the overlay is
        // scaled by the same brightness, so restoring after it would hide it.
        set_led_off_override(false);
        set_led_anim_mode(LED_ANIM_NONE);
        ui_flash(1, CTRL_BLUE);
        cue_play(CUE_CONFIRM);
        LOG("%s\n", "[CTRL] lights on -> none");
        return;
    }

    const uint8_t anim = led_anim_mode_get();

    if (anim >= LED_ANIM_FFT)
    {
        // Fourth state: four blinks at the CURRENT brightness, then dark. The
        // switch-off itself is deferred to controls_poll(), because setBrightness(0)
        // would scale these very blinks away.
        ui_flash(4, CTRL_BLUE);
        cue_play(CUE_CONFIRM);
        ctrl_lights_off_pending = true;
        LOG("%s\n", "[CTRL] lights off after the four blinks");
        return;
    }

    // One blink per state landed on: 2 for envelope, 3 for fft (the count is the
    // state the user arrived at, not the one they left).
    const uint8_t next = (uint8_t)(anim + 1);
    set_led_anim_mode(next);
    ui_flash((uint8_t)(next + 1), CTRL_BLUE);
    cue_play(CUE_CONFIRM);
    LOG("[CTRL] lights -> %s\n", led_anim_mode_name());
}

// ---------------------------------------------------------------------------
// Mode switch
// ---------------------------------------------------------------------------

static void ctrl_switch_mode()
{
    if (!ctrl_may_run("switch mode"))
        return;

    // switch_mode() reboots, so acknowledge the gesture first: three flashes and a
    // short arpeggio, then the device goes away for several seconds while the other
    // radio comes up. Without this the user cannot tell an accepted triple-click
    // from a missed one.
    //
    // cue_play_now() is the synchronous variant because everything after it blocks
    // or reboots, so the pump in loop() never gets a chance to render the arpeggio.
    // ctrl_cue() keeps it on the wire when the wire is free and on the mixer when a
    // player holds it. Blocks ~200 ms either way.
    ctrl_cue(CUE_MODE);
    delay(260);
    ui_flash_blocking(3, CTRL_WHITE);
    switch_mode(active_mode == MODE_BLUETOOTH ? MODE_WIFI : MODE_BLUETOOTH);
}

// ---------------------------------------------------------------------------
// Power off (PROG, service gesture)
// ---------------------------------------------------------------------------

static void ctrl_power_off()
{
    if (!ctrl_may_run("power off"))
        return;

    LOG("%s\n", "[CTRL] power off (PROG 4 s)");
    // If the lights were switched off by the gesture, put the level back for the
    // fade: the fade IS the acknowledgement, and a scaled-to-zero strip would
    // acknowledge the last action the device will ever do with silence.
    if (led_off_override_active())
        set_led_off_override(false);

    // The cue is not played here: power_saving_power_off() says "power off" itself, and
    // it is the single place that does. This gesture's acknowledgement is the red fade;
    // adding a second call site would need a flag to stop it doubling, and PROG is a
    // service button behind the case — the one path that does not need defending against
    // itself.

    // Red fade, ~0.5 s. Blocking on purpose: nothing else is going to run.
    for (int16_t s = 32; s >= 0; s--)
    {
        uint32_t c = majora.Color((uint8_t)((255 * s) / 32), 0, 0);
        for (uint16_t i = 0; i < majora_led_count; i++)
            majora.setPixelColor(i, c);
        majora.show();
        delay(15);
    }
    majora.clear();
    majora.show();

    power_saving_power_off(); // drives the latch low and does not return
}

// ---------------------------------------------------------------------------
// The 4 s gesture — network / standby (docs/gesture-map-v3.md §6.4)
// ---------------------------------------------------------------------------
//
// | state                                   | 4 s does                        |
// |-----------------------------------------|---------------------------------|
// | Bluetooth mode                          | deny (A2DP teardown is not built) |
// | station up, or AP up                    | standby, after a 3 s grace      |
// | radios down                             | bring the AP back and retry     |
//
// The "radios down, no saved slots" row is the same call: net_restore() starts the
// AP unconditionally and only then arms an attempt, which is the deliberate
// difference from the original table — a fresh device must be reachable at once,
// not after a failed association.
static void ctrl_standby_begin()
{
    // An alarm owns the device: it must not be silenced by a gesture meant for
    // later. A firmware update would be worse, but the N4 has no OTA slot, so
    // there is nothing to guard against here.
    if (alarm_is_ringing())
    {
        ctrl_deny("standby: the alarm is ringing");
        return;
    }

    // The cue first, the clock second. Arming the 3 s before playing the cue meant the
    // cue itself ate most of the window: with the Marionette pack the standby line is
    // 1.96 s, so the deadline had already run 2 s by the time the log line claimed "3 s"
    // (bench 2026-11-27 19:25:32 gesture, 19:25:34 cue finished, 19:25:36 sleep). The
    // countdown the user is told about is the countdown they should get.
    ctrl_cue(CUE_STANDBY);

    // The radio teardown three seconds from now is the same message; do not repeat it
    // there. The idle path has no one to announce to early, so it speaks from
    // _power_networks_off() instead — one gateway, two ways in.
    power_saving_note_standby_announced();

    // Re-read the mask after the cue: the finger that made the 4 s gesture may have
    // lifted while it played, so "already down" must mean down *now*.
    ctrl_standby_mask = buttons_pressed_mask();
    ctrl_standby_at_ms = millis() + CTRL_STANDBY_GRACE_MS;

    // Three blinks over the grace: the strip is the countdown, so the user can see
    // what is about to happen and cancel it.
    ui_flash(3, CTRL_BLUE);
    LOG("%s\n", "[CTRL] standby in 3 s — a new press cancels");
}

static void ctrl_standby_cancel()
{
    ctrl_standby_at_ms = 0;
    ui_flash(1, CTRL_WHITE);
    ctrl_cue(CUE_DENY); // falling: "not now"
    LOG("%s\n", "[CTRL] standby cancelled");
}

static void ctrl_four_second()
{
    if (active_mode == MODE_BLUETOOTH)
    {
        // A2DP teardown/restore is not implemented, and a deny is the documented
        // answer rather than a silent no-op.
        ctrl_deny("4 s: no network or standby in Bluetooth mode");
        return;
    }

    if (net_sta_up() || net_ap_up())
    {
        ctrl_standby_begin();
        return;
    }

    // Radios down: this is the explicit opener. It brings the AP up and arms the
    // station attempt; both are polled, so this returns immediately.
    LOG("%s\n", "[CTRL] 4 s — radios down, bringing the console back");
    ctrl_cue(CUE_CONFIRM);
    ui_flash_blocking(2, majora.Color(0, 255, 0));
    net_restore();
}

// ---------------------------------------------------------------------------
// Gesture → action
// ---------------------------------------------------------------------------

static void ctrl_hold_release()
{
    // Nothing to do: the pause already happened at BTN_EV_HOLD. Kept as the named
    // place for RELEASE so the event table reads complete.
}

void on_button_event(ButtonId id, ButtonEvent event, uint16_t held_ms)
{
    (void)held_ms;

    // Alarm dismissal owns the whole gesture. One press stops the alarm, and
    // the next 2 s of events are swallowed so the same press cannot also
    // play/pause or change the lights. See alarm_exit().
    if (alarm_handle_button(active_mode == MODE_WIFI))
        return;

    // A press that wakes the board from radio-off/light-sleep is a wake press,
    // not a gesture. Sleep only with the guard, never act on the same click.
    if (power_saving_handle_button())
        return;

    // ── PROG: service button ──────────────────────────────────────────────────
    // Not part of the user map. A 4 s hold is the power-off gesture; everything
    // else is logged and ignored, and stays visible in a BUTTON_TRACE build.
    if (id == BTN_PROG)
    {
        if (event == BTN_EV_VERY_LONG)
        {
            ctrl_power_off();
            return;
        }
        // REPEAT is the state machine's own tick: logging it put ~27 lines in the
        // port for a single 4 s PROG hold (bench, 2026-11-27 13:59). One line per
        // deliberate event is enough to prove the service button is inert.
        if (event != BTN_EV_REPEAT)
            LOG("[CTRL] PROG %s ignored (service button; 4 s = power off)\n",
                button_event_name(event));
        return;
    }

    switch (event)
    {
    case BTN_EV_CLICK:
        ctrl_click();
        break;

    case BTN_EV_DOUBLE:
        ctrl_cycle_lights();
        break;

    case BTN_EV_TRIPLE:
        ctrl_switch_mode();
        break;

    case BTN_EV_HOLD:
        // Pause NOW, not on release.
        //
        // Release-based pause looked safer — a hold that continued to 4 s would not
        // pause on its way there — but it makes the one thing a hand actually reaches
        // for feel broken: at 600 ms nothing happens, so the hand keeps holding, and at
        // 4 s the network gesture takes the press instead. Bench 2026-11-27 19:01:33:
        // `EXT hold (600 ms)` produced nothing, `very-long (4005 ms)` then restored the
        // radio and released the audio path, killing the track. Reported as "could not
        // stop a song". 600 ms IS the gesture. A 4 s hold now pauses first and still
        // does its own job on a track that is already stopped, which is coherent: both
        // mean "stop".
        ctrl_pause_now();
        break;

    case BTN_EV_REPEAT:
        // Emitted and logged by buttons.h, deliberately unused: the volume ramp
        // was the only consumer and volume is not a gesture any more (§4.4).
        break;

    case BTN_EV_VERY_LONG:
        ctrl_four_second();
        break;

    case BTN_EV_RELEASE:
        ctrl_hold_release();
        break;
    }
}

// ---------------------------------------------------------------------------
// Deferred work
// ---------------------------------------------------------------------------

// Called from loop() after ui_feedback_pump(), so it can see the overlay end.
void controls_poll()
{
    if (ctrl_lights_off_pending && !ui_feedback_active())
    {
        ctrl_lights_off_pending = false;
        set_led_off_override(true);
    }

    if (ctrl_standby_at_ms == 0)
        return;

    // Cancel on a NEW raw press, not on the burst events: a CLICK is only emitted
    // after the 400 ms window, so a press at 2.9 s would otherwise be confirmed
    // after the board had already slept. The mask is compared against the previous
    // pass, so the 4 s gesture's own finger (already down at the start) does not
    // cancel, but lifting and pressing again does.
    const uint8_t mask = buttons_pressed_mask();
    if (mask & (uint8_t)~ctrl_standby_mask)
    {
        ctrl_standby_cancel();
        return;
    }
    ctrl_standby_mask = mask;

    if ((int32_t)(millis() - ctrl_standby_at_ms) >= 0)
    {
        ctrl_standby_at_ms = 0;
        LOG("%s\n", "[CTRL] standby — audio off, radios off, sleep");
        audio_stop_all();
        power_saving_enter_standby("gesture"); // radios off + the cue, then light sleep
    }
}

// ---------------------------------------------------------------------------
// Boot
// ---------------------------------------------------------------------------

// Called from setup() AFTER the mode setup, so the A2DP sink is started and
// a2dp_sink.set_volume() has something to talk to.
void controls_begin()
{
    if (active_mode == MODE_BLUETOOTH)
    {
        a2dp_sink.set_avrc_rn_playstatus_callback(ctrl_on_bt_play_status);
        // The one transport-level event the user cannot otherwise perceive: a phone
        // connecting or dropping. The callback only posts a cue request — it runs on
        // the Bluetooth application task, which must not be blocked for the ~300 ms a
        // tone takes — and cue_wire_pump() plays it from loop().
        //
        // Registered here rather than in setup_bluetooth_mode() because that function is
        // compiled before audio_cues.h exists. The window this leaves open (start() to
        // controls_begin()) is a few milliseconds, while the sink's own auto-reconnect
        // waits reconnect_delay_ms before it even tries.
        a2dp_sink.set_on_connection_state_changed(cue_on_bt_connection_state);
    }

    // Seed the level from NVS (the single stored value, shared by both backends)
    // and push it into whichever backend came up.
    audio_load_volume_percent();
    ctrl_volume_apply();

    // Tones go into the Bluetooth stream only; the strip answers in both modes.
    cues_begin();

    LOG("[CTRL] ready — mode %s, volume %u%%, cues %s\n",
        active_mode == MODE_BLUETOOTH ? "Bluetooth" : "WiFi",
        (unsigned)audio_volume_percent(),
        cues_available() ? "on" : "off (strip only)");
    LOG("%s\n", "[CTRL] map: click=resume/play/next hold=pause double=lights triple=mode 4s=network/standby");
    LOG("%s\n", "[CTRL] map: PROG 4s=power off (service); volume is console-only");
}

#endif // SERVICE_CONTROLS
