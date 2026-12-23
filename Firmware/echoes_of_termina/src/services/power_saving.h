#if !defined(SERVICE_POWER_SAVING)
#define SERVICE_POWER_SAVING

#include "shared/dependencies.h"
#include "services/radio_hold.h"

#include <esp_sleep.h>
#include <esp_private/esp_clk.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <sys/time.h>

//? ------------------------------------------------------------------------------------------
//*! Power saving / standby.
//*!
//*  The board goes quiet when no HTTP request or Bluetooth client is active.
//*  A local track still allows the 5-minute radio teardown; it only holds sleep:
//*    5 min  : radios off (CPU 80 MHz and strip cleared when nothing plays)
//*    30 min : light sleep, wake on either button or a 10 s timer
//*!
//*  Light sleep (not deep sleep) is deliberate: it preserves RAM and the
//*  alarm/clock state, and GPIO wake keeps the two buttons usable. A 10 s timer
//*  bounds alarm lateness to ~10 s while keeping the CPU off.
//*!
//*  This is WiFi-mode only for now. Bluetooth mode owns the A2DP sink and needs
//*  its own teardown/restore sequence; do not sleep there yet.
//? ------------------------------------------------------------------------------------------

#ifndef POWER_SAVING_ENABLE
#define POWER_SAVING_ENABLE 1
#endif

// Radios drop after this long with no *user* activity. Background page polls
// (/api/status, /api/clock, /api/radio, /api/net) deliberately do not count.
//
// ONE window, five minutes (docs/gesture-map-v3.md §6.5). The ten-minute extension
// for "a page has been served" is gone: a wall mask must not stay awake for ten
// minutes because a tab was opened once, and the console is cheap to bring back —
// any press restores the AP. Keeping two windows also made the behaviour impossible
// to explain to a user watching the console go offline.
#define POWER_SAVING_RADIO_IDLE_MS (5UL * 60UL * 1000UL)
// The owner can keep the radio past that window: services/radio_hold.h.
// There is no separate sleep window: the radios-off cue and the light sleep
// follow in the same pass (see the "one transition, not two" note in
// power_saving()). The old 30-minute constant was vestigial and made the boot
// banner claim a schedule the code does not keep (field log 2026-11-28: "sleep
// at 30 min" then light sleep at idle 302 s).

// How long a housekeeping wake stays silent. One sleep cycle is 10 s; 2 s covers the
// pass that follows the wake (clock poll, alarm poll, the decision to go back down)
// without ever reaching the next gesture.
#define POWER_SAVING_TIMER_WAKE_QUIET_MS 2000UL
#define POWER_SAVING_SLEEP_US (10ULL * 1000ULL * 1000ULL)
#define POWER_SAVING_WAKE_GUARD_MS 1200UL
// How long the off state waits for the touch line to let go before it gives up
// and revives. The line that is HIGH when the gesture fires is not a wake
// request, and arming a high-level wake against it makes the sleep return
// immediately (measured 2026-11-27 14:00).
#define POWER_OFF_RELEASE_WAIT_MS 3000UL
// Console Power off: let the final log/telemetry reach the card and the HTTP
// reply drain before the rail goes. The cue plays after this window.
#define POWER_OFF_LATCH_DELAY_MS 5000UL
// The off state is also the battery monitor: one light sleep per hour, one VOLT
// record per wake, and the gate dropped below the floor.
#define POWER_OFF_MONITOR_US (3600ULL * 1000ULL * 1000ULL)
// Latch-off floor, in millivolts of the *resting* rail. Below this the gate is
// dropped for good: protecting the cell beats staying awake (owner's call,
// 2026-11-27, raised from 3100 to 3500 for long-term cell life; 3300 since
// 2026-12-01, with the brownout boot gate below as the flat-cell backstop).
//
// Deliberately separate from the awake/loaded floor below: 3300 mV is where a 1S
// cell is genuinely near empty, while 3550 mV is only where a *loaded* rail sags.
// Now the guard acts first, the load drops, and the resting sample here decides
// whether the cell is really empty.
//
// Overridable so the cutoff path can be exercised on a healthy bench cell:
// `pio run -e echoes-v1-n4 -t upload -DPOWER_OFF_CUTOFF_MV=4250` makes the first
// off gesture take it. Do not ship that.
#ifndef POWER_OFF_CUTOFF_MV
#define POWER_OFF_CUTOFF_MV 3300
#endif

// Awake/loaded floor: above the resting cutoff on purpose. The 2026-12-03 run
// browned out at 3516 mV under audio and 2026-12-08 at 3452 mV on a wake, while
// the cell still rested near 3.6 V; with the load off it gave 49 h below 3.6 V
// (2026-12-05), so POWER_OFF_CUTOFF_MV stays 3300. This floor is a loaded one.
//
// Overridable like the cutoff, so the guard can be exercised on a healthy bench
// rail: `-DPOWER_AWAKE_FLOOR_MV=4200` suspends the next track that starts.
#ifndef POWER_AWAKE_FLOOR_MV
#define POWER_AWAKE_FLOOR_MV 3550
#endif
// Consecutive 1 s samples under the floor before acting: one low sample can be a
// load transient, two is a rail that is not recovering.
#define POWER_AWAKE_FLOOR_SAMPLES 2

// Defined in services/readings.h, which is included after this file: the off-state
// monitor samples the cell without the main loop running.
void adc_sample_battery();

void power_saving_begin();
// Brownout-boot gate: if the last reset was a BROWNOUT and the cell is below
// POWER_OFF_CUTOFF_MV, record, flush and drop the latch instead of starting the
// radio. Called once from setup(), before the mode block. Does not return when it
// acts. See the definition for why the radio is the thing to skip.
void power_boot_guard();
void power_saving_note_http(); // user action: counts as activity
void power_saving_note_page(); // page served: counts as activity
void power_saving_note_poll(); // background poll: marks the page, not activity
void power_saving_note_network_up();
bool power_saving_handle_button();
// Console "Sleep" / PROG 4 s: quiet light sleep, hourly cell check, touch to wake.
void power_saving_power_off();
// Console "Power off": drive the latch LOW and stop. On battery the 3V3 rail goes
// away, so returning needs external power; on USB the rail may brown out/reset
// instead. There is no wake source.
void power_saving_power_off_latch();
// Enter standby now: radios off, CPU 80 MHz, strip dark, and the light sleep five
// minutes later (docs/gesture-map-v3.md §7). Used by the 4 s gesture after its
// cancelable grace.
//
// It does NOT sleep. The two events are separate messages because they are separate
// states: "standing by" now, "entering light sleep" five minutes later. The old version
// jumped straight to sleep, which made the second cue meaningless.
void power_saving_enter_standby(const char *why);
void power_saving();

#if POWER_SAVING_ENABLE

// controls.h owns the action map; declared here because buttons_begin() needs a
// handler after a light-sleep wake resets the GPIO state.
void on_button_event(ButtonId id, ButtonEvent event, uint16_t held_ms);

static uint32_t power_last_activity_ms = 0;
static uint32_t power_idle_since_ms = 0;
static uint32_t power_wake_guard_until_ms = 0;
static bool power_networks_off = false;
static bool power_initialized = false;
static bool power_force_check = false;

// True once the radios are down — the state a sleeping board lives in. Instruments
// use it to stay quiet: the bench log showed the ADC writing one line a minute and
// the telemetry VOLT record opening the card every two minutes, for the whole of a
// standby session, which is neither quiet nor what §7 says the session costs.
bool power_saving_standby_active() { return power_networks_off; }

// The one "going quiet" cue is played once per standby session, at the radio-off
// transition — by the gesture path just before it asks for standby, or by
// _power_networks_off() when the idle timer got there first.
static bool power_standby_announced = false;
// The power-off cue likewise: played once, by whichever path asked for the shutdown.
static bool power_off_announced = false;

// Quiet period, for the wakes nobody asked for.
//
// Owner, 2026-11-27: cues are WELCOME when the device is touched — the reconnect that
// follows a touch is a reply, and the "connected" message is part of it. What must stay
// silent is the housekeeping that happens on its own: the 10 s timer wake that the sleep
// loop uses, and anything it may trigger on the way back down. A board in a bedroom must
// not speak because a timer elapsed; it may speak because someone touched it.
//
// So the window is opened by a TIMER wake (see _power_sleep) and never by a touch wake.
static uint32_t power_quiet_until_ms = 0;
bool power_saving_quiet_period()
{
    return power_quiet_until_ms != 0 && (int32_t)(millis() - power_quiet_until_ms) < 0;
}
void power_saving_note_quiet(uint32_t ms) { power_quiet_until_ms = millis() + ms; }

// The gesture path says its own "going quiet" line with the 3 s countdown; this marks the
// session so _power_networks_off() does not repeat it three seconds later.
void power_saving_note_standby_announced() { power_standby_announced = true; }

// Standby telemetry. Once asleep, the timer wakes the board every 10 s and it
// goes straight back down; logging each cycle would write ~17k lines/day and open
// the card every 10 s forever. So SLEEP is emitted once per standby session and
// WAKE is aggregated: emitted on a button wake, or as a ~10 min heartbeat.
#define POWER_WAKE_LOG_CYCLES 60
static bool power_sleep_logged = false;
static uint32_t power_sleep_cycles = 0;
static uint32_t power_sleep_accum_s = 0;
// What held the board awake on the previous pass: 0 none, 1 audio/show/alarm,
// 2 HTTP, 3 Bluetooth, 4 the radio setting. Only transitions are logged.
static uint8_t power_hold_reason = 0;

static RadioHold radio_hold = RADIO_HOLD_SAVE;
static bool radio_hold_loaded = false;

RadioHold power_radio_hold()
{
    if (!radio_hold_loaded)
    {
        radio_hold_loaded = true;
        internal_storage.begin("power", true);
        const uint8_t v = internal_storage.getUChar("radiohold", RADIO_HOLD_SAVE);
        internal_storage.end();
        radio_hold = v < RADIO_HOLD_COUNT ? (RadioHold)v : RADIO_HOLD_SAVE;
    }
    return radio_hold;
}

void power_set_radio_hold(RadioHold hold)
{
    if (hold >= RADIO_HOLD_COUNT || hold == power_radio_hold())
        return;
    radio_hold = hold;
    internal_storage.begin("power", false);
    internal_storage.putUChar("radiohold", (uint8_t)hold);
    internal_storage.end();
    LOG("[POWER] radio hold set to %u\n", (unsigned)hold);
}

// True while the owner's setting keeps the radio up. Called once a second.
//
// The deep-discharge cutoff runs at the sleep decision, and a held board never gets
// there. So a rail under the awake floor lifts the hold: the normal window runs, the
// radio drops and the sleep path protects the cell. The margin on the way back stops
// the hold from flapping as the load comes and goes.
#define RADIO_HOLD_RECOVER_MV (POWER_AWAKE_FLOOR_MV + 150)
static bool _power_radio_held()
{
    static bool cell_low = false;
    static uint8_t low_streak = 0;

    // Radios already down: an explicit Sleep, or a low cell. Never fight that.
    if (power_networks_off || power_radio_hold() == RADIO_HOLD_SAVE)
        return false;
    if (radio_hold == RADIO_HOLD_PLAYING && !audio_is_playing())
        return false;

    adc_sample_battery();
    if (adcVoltage > 0 && adcVoltage < POWER_AWAKE_FLOOR_MV)
    {
        if (low_streak < POWER_AWAKE_FLOOR_SAMPLES)
            low_streak++;
        if (low_streak >= POWER_AWAKE_FLOOR_SAMPLES && !cell_low)
        {
            cell_low = true;
            LOG("[POWER] rail %u mV — radio hold lifted\n", (unsigned)adcVoltage);
        }
    }
    else
    {
        low_streak = 0;
        if (adcVoltage >= RADIO_HOLD_RECOVER_MV)
            cell_low = false;
    }
    return !cell_low;
}

static bool _power_active()
{
    // A paused track still owns the decoder and its I2S buffers; do not tear
    // that down behind the user's back. A player that exists but has stopped is
    // not active: _power_networks_off() releases it.
    return audio_is_playing() || audio_is_paused() ||
           is_lightshow_playing() || alarm_is_ringing();
}

static void _power_cpu(uint32_t mhz)
{
    if (getCpuFrequencyMhz() == mhz)
        return;

    // Drain the UART BEFORE the divider changes. setCpuFrequencyMhz() re-divides
    // the UART clock, and whatever is still queued comes out as noise: the bench
    // log (2026-11-27 20:03 onwards) shows lines cut in half at exactly the two
    // moments per sleep cycle when the CPU moves 80 <-> 240 MHz —
    // `[BTN] EXT on GPIO4, activ<garbage>evel released`. It was never memory
    // corruption, just a baud rate change mid-line.
    Serial.flush();
    delay(20);
    setCpuFrequencyMhz(mhz);
}

static void _power_clear_strip()
{
    majora.clear();
    majora.show();
}

// `keep_audio` is the local-playback path: the console goes after the same idle
// window, but the decoder, the 240 MHz clock and the strip keep running. Only the
// radio teardown is shared with the quiet standby.
//
// `why` is nullptr when the idle timeout is the reason. A requested standby (the
// console button, the 4 s gesture) passes its own word, because the idle window it
// inherits is a scheduling fiction: nothing idled, and the record must not say it
// did (owner, 2026-12-09).
static void _power_networks_off(bool keep_audio = false, const char *why = nullptr)
{
    uint32_t idle_s = (millis() - power_idle_since_ms) / 1000UL;
    if (why == nullptr)
        LOG("[POWER] idle %u s — radios off%s\n", (unsigned)idle_s,
            keep_audio ? ", playback continues" : ", CPU 80 MHz");
    else
        LOG("[POWER] %s — radios off%s\n", why,
            keep_audio ? ", playback continues" : ", CPU 80 MHz");
    if (why == nullptr)
    {
        char kv[48];
        snprintf(kv, sizeof(kv), "after_s=%lu,heap=%u", (unsigned long)idle_s,
                 (unsigned)(ESP.getFreeHeap() / 1024));
        telemetry_event(TELEM_IDLE, kv);
    }

    if (!keep_audio)
    {
        // A stopped-but-still-allocated player would keep the I2S DMA buffers and
        // the decoder heap for nothing. Paused players never reach this path.
        if (player != nullptr)
            audio_stop_all();

        // The one message for this transition — "radios off, going quiet" — while the
        // output stage and the 240 MHz clock are still there to say it. Owner,
        // 2026-11-27: the standby and the light sleep are one event to a person, so
        // one cue covers both, and the gateway used to be reachable only from the
        // gesture path: a device that timed out by itself went silent without a word.
        if (!power_standby_announced)
        {
            power_standby_announced = true;
            if (!cue_play_now(CUE_STANDBY))
                cue_play(CUE_STANDBY);
        }
    }

    // This also stops OTA, the portal and mDNS. It is the same teardown the
    // standalone player uses, so the heap path is already exercised.
    wifi_disable_for_show(keep_audio);
    if (!keep_audio)
    {
        _power_cpu(80);
        _power_clear_strip();
    }
    power_networks_off = true;
}

static void _power_restore()
{
    _power_cpu(240);
    power_wake_guard_until_ms = millis() + POWER_SAVING_WAKE_GUARD_MS;

    if (power_networks_off)
    {
        // Do not bring the radio up on a cell already at the awake floor. The
        // 2026-12-08 run browned out 36 s after exactly this wake, at 3452 mV.
        // Staying off leaves the next sleep decision to re-sample and cut or
        // sleep; the touch is swallowed rather than answered by a reset.
        adc_sample_battery();
        if (adcVoltage > 0 && adcVoltage < POWER_AWAKE_FLOOR_MV)
        {
            LOG("[POWER] wake rail %u mV below the %u mV awake floor — staying off\n",
                (unsigned)adcVoltage, (unsigned)POWER_AWAKE_FLOOR_MV);
            char kv[40];
            snprintf(kv, sizeof(kv), "ev=wake_block,rail=%lu",
                     (unsigned long)adcVoltage);
            telemetry_event(TELEM_VOLT, kv);
            telemetry_flush_now();
            power_idle_since_ms = millis() - POWER_SAVING_RADIO_IDLE_MS;
            return;
        }

        LOG("[POWER] button wake — restoring radios\n");
        power_networks_off = false;
        power_idle_since_ms = 0;
        power_last_activity_ms = millis();
        // A new session starts here: the next standby says its piece again.
        power_standby_announced = false;
        if (active_mode == MODE_WIFI)
            net_restore();
    }

    // net_restore() brings the AP up immediately and lets the station attempt run
    // from loop(); it returns without waiting for an address. Start the guard after
    // it anyway, so the wake press cannot also be a gesture while the radio settles.
    power_wake_guard_until_ms = millis() + POWER_SAVING_WAKE_GUARD_MS;
}

// Returns the sleep duration measured by the RTC, or 0 when it cannot be known.
// The value is also what the telemetry WAKE record reports as slept_s.
static uint32_t _power_fix_time(time_t before, uint64_t rtc_before)
{
    uint64_t rtc_after = esp_clk_rtc_time();
    if (before < 1600000000 || rtc_before == 0 || rtc_after <= rtc_before)
        return 0;

    uint32_t slept_s = (uint32_t)((rtc_after - rtc_before) / 1000000ULL);
    if (slept_s == 0)
        return 0;

    time_t expected = before + (time_t)slept_s;
    time_t now = time(nullptr);
    // If the core already compensated system time, leave it alone. If it did
    // not, put the RTC-measured duration back before clock_poll() sees it.
    if (now < expected - 3 || now > expected + 3)
    {
        struct timeval tv;
        tv.tv_sec = expected;
        tv.tv_usec = 0;
        settimeofday(&tv, nullptr);
        LOG("[POWER] time corrected +%us -> %ld\n",
            (unsigned)slept_s, (long)expected);
    }
    return slept_s;
}

// How long the most recent light sleep actually kept the CPU gated. The loop's
// stage timer subtracts this: a deliberate 10 s sleep is not a blocked stage,
// and counting it wrote one "[LOOP] power blocked 10045 ms" per standby cycle
// (field log 2026-11-28 18:34-18:38, a column of them).
static uint32_t power_last_sleep_ms = 0;

uint32_t power_saving_last_sleep_ms()
{
    return power_last_sleep_ms;
}

static void _power_sleep(const char *why = nullptr)
{
    uint32_t idle_s = (millis() - power_idle_since_ms) / 1000UL;
    uint32_t heap_kb = (uint32_t)(ESP.getFreeHeap() / 1024);

    // One line per standby SESSION, not per 10 s sleep cycle. A sleeping board that
    // re-enters every 10 s wrote this line 6 times a minute, all day; the bench log
    // from 2026-11-27 20:03 is a column of them.
    if (!power_sleep_logged)
    {
        if (why == nullptr)
            LOG("[POWER] light sleep (idle %lu s), heap %u KB\n",
                (unsigned long)idle_s, (unsigned)heap_kb);
        else
            LOG("[POWER] light sleep (%s), heap %u KB\n", why, (unsigned)heap_kb);
    }

    // Silent on purpose. The message for this transition was played five minutes ago,
    // when the radios went off: to a person that was the moment the device went quiet,
    // and saying it twice would be one message per event too many (owner, 2026-11-27).

    // Must reach the card before the CPU stops: nothing runs until the wake. One
    // line per standby session, not per 10 s sleep cycle.
    char kv[48];
    if (why == nullptr)
        snprintf(kv, sizeof(kv), "after_s=%lu,heap=%u",
                 (unsigned long)idle_s, heap_kb);
    else
        snprintf(kv, sizeof(kv), "reason=%s,heap=%u", why, heap_kb);
    if (!power_sleep_logged)
    {
        power_sleep_logged = true;
        telemetry_event(TELEM_SLEEP, kv);
        telemetry_flush_now();
    }

    _power_cpu(80);
    _power_clear_strip();
    esp_task_wdt_reset();

    time_t before = time(nullptr);
    uint64_t rtc_before = esp_clk_rtc_time();

    // Per-pin levels: PROG is active LOW, EXT is active HIGH. gpio_wakeup
    // supports a different level per pin, unlike a single ext1 configuration.
    gpio_wakeup_enable((gpio_num_t)prog_switch, GPIO_INTR_LOW_LEVEL);
    gpio_wakeup_enable((gpio_num_t)button, GPIO_INTR_HIGH_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_sleep_enable_timer_wakeup(POWER_SAVING_SLEEP_US);

    // The board is held on by a PMOS latch. Its gate must stay high while the
    // digital domain is clock-gated, or the board powers itself off in sleep.
    rtc_gpio_hold_en((gpio_num_t)latch);

    const uint32_t sleep_t0 = millis();
    esp_light_sleep_start();
    power_last_sleep_ms = millis() - sleep_t0;

    // The loop did not run while the digital domain was asleep. Reset the stall
    // baseline on EVERY cycle: the WAKE record is only written once per outer
    // window, so without this the stall detector logs a false WDT every 10 s.
    telemetry_note_sleep_gap();

    rtc_gpio_hold_dis((gpio_num_t)latch);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    gpio_wakeup_disable((gpio_num_t)prog_switch);
    gpio_wakeup_disable((gpio_num_t)button);

    // GPIO wake routes the pads through the RTC IO mux. Release them before the
    // normal digital button layer reads the pins again.
    rtc_gpio_deinit((gpio_num_t)prog_switch);
    rtc_gpio_deinit((gpio_num_t)button);
    buttons_begin(on_button_event);

    _power_cpu(240);
    uint32_t slept_s = _power_fix_time(before, rtc_before);

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();

    // Safety net for a timer wake when neither gettimeofday nor the RTC helper
    // advanced: at least add the known sleep interval so the alarm minute is not
    // silently skipped. Button wake has no known interval and relies on NTP
    // after Wi-Fi comes back.
    if (cause == ESP_SLEEP_WAKEUP_TIMER && before > 1600000000 &&
        time(nullptr) < before + (time_t)(POWER_SAVING_SLEEP_US / 2000000ULL))
    {
        struct timeval tv;
        tv.tv_sec = before + (time_t)(POWER_SAVING_SLEEP_US / 1000000ULL);
        tv.tv_usec = 0;
        settimeofday(&tv, nullptr);
    }

    // A timer wake must check the clock even if millis() stopped during sleep
    // and the normal 1 s throttles would otherwise skip this pass.
    bool alarm_wake = false;
    if (cause == ESP_SLEEP_WAKEUP_TIMER)
    {
        // Housekeeping wakes are silent by construction: close the cue path for the
        // length of this pass. Anything the clock or the alarm poll tries to say on its
        // own is dropped by _net_cue()/the cue gate, while the alarm itself is untouched
        // — it plays a file through the player, not a state cue.
        power_saving_note_quiet(POWER_SAVING_TIMER_WAKE_QUIET_MS);
        clock_poll(true);
        const bool was_ringing = alarm_is_ringing();
        alarm_poll(active_mode == MODE_WIFI, true);
        // The wake that matters is one the user would name: the alarm, not the
        // timer that happened to check for it. Log it as such (telemetry too).
        alarm_wake = !was_ringing && alarm_is_ringing();
        if (alarm_wake)
            LOG("[POWER] wake cause=alarm, time=%ld, heap=%u KB\n",
                (long)time(nullptr), (unsigned)(ESP.getFreeHeap() / 1024));
    }

    // A 10 s timer wake is housekeeping, not news: the board goes straight back to
    // sleep. Logging one line per timer wake was half the flood (6 a minute, all day),
    // so only a real wake is reported — a touch, or anything unexpected.
    //
    // UNDEF (cause 0 — the IDF enum value, not exported by this core's
    // esp_sleep.h) means the light sleep did not take at all: a wake source was
    // already asserted when it was armed, which on this product means a finger
    // still on the touch. The 2026-11-28 17:20 log shows that state logging once
    // per ~30 ms for as long as the button was held. It is neither a wake nor news.
    if (!alarm_wake && cause != ESP_SLEEP_WAKEUP_TIMER && (int)cause != 0)
        LOG("[POWER] wake cause=%d, time=%ld, heap=%u KB\n",
            (int)cause, (long)time(nullptr),
            (unsigned)(ESP.getFreeHeap() / 1024));

    // Record the wake for the file. telemetry_note_wake() re-probes the card
    // first: light sleep is documented as a risk for the SD state on this board.
    // Timer wakes are aggregated into the accumulator; a button wake and an alarm
    // ring report the whole session immediately, because both are events a reader
    // looks for by name.
    const char *wake_name = alarm_wake                          ? "alarm"
                            : (cause == ESP_SLEEP_WAKEUP_GPIO)  ? "gpio"
                            : (cause == ESP_SLEEP_WAKEUP_TIMER) ? "timer"
                                                                : "other";
    power_sleep_accum_s += slept_s;
    power_sleep_cycles++;
    if (alarm_wake || cause == ESP_SLEEP_WAKEUP_GPIO ||
        power_sleep_cycles >= POWER_WAKE_LOG_CYCLES)
    {
        telemetry_note_wake(power_sleep_accum_s, wake_name, power_sleep_cycles);
        power_sleep_accum_s = 0;
        power_sleep_cycles = 0;
    }

    if (cause == ESP_SLEEP_WAKEUP_GPIO)
        _power_restore();
    else
        // If millis() stopped during light sleep, the normal 1 s throttle in
        // power_saving() could keep the loop awake until real time catches up.
        // Force one pass so a timer wake goes straight back to sleep.
        power_force_check = true;
    // A timer wake returns to loop(): clock_poll()/alarm_poll() get a chance to
    // run, and if nothing is due the next power_saving() sleep re-enters.
}

void power_saving_begin()
{
    power_last_activity_ms = millis();
    power_idle_since_ms = 0;
    power_wake_guard_until_ms = 0;
    power_networks_off = false;
    power_standby_announced = false;
    power_initialized = true;
    _power_cpu(240);
    LOG("%s\n", "[POWER] standby monitor armed (radios off and light sleep after 5 min quiet)");
}

// Standby on demand — the console's Sleep and the 4 s gesture. This is the same
// state the 30-minute inactivity timeout reaches; the only difference is who asked,
// which is `why`.
//
// The idle anchor is moved into the past instead of being reset: `power_saving()`
// re-enters `_power_sleep()` only while the idle window is already full, so a 10 s
// timer wake would otherwise leave the board awake for another 30 minutes.
void power_saving_enter_standby(const char *why)
{
    // Anchor first: _power_networks_off() logs the idle window and would otherwise
    // report "idle 240 s" on a board that has just booted.
    power_idle_since_ms = millis() - POWER_SAVING_RADIO_IDLE_MS;
    // A request is not activity. The HTTP call that asked for sleep has already
    // stamped power_last_activity_ms, and that stamp is what the quiet test reads:
    // left alone, the console's Sleep slept exactly one 10 s cycle and then kept the
    // board awake with the radio off for five minutes (2026-12-09 11:12:30).
    power_last_activity_ms = millis() - POWER_SAVING_RADIO_IDLE_MS;
    if (!power_networks_off)
        _power_networks_off(false, why); // radios off, the one cue, CPU 80 MHz, strip dark
    LOG("[POWER] standby (%s) — light sleep until a touch or the alarm\n", why);
    _power_sleep(why); // one pass; returns after the wake cycle
}

// ---------------------------------------------------------------------------
// Deep-discharge floor
// ---------------------------------------------------------------------------
//
// At this voltage the cell is the priority: drop the gate and stop for good. No
// wake source is armed — a touch must not restart the drain — and recovery is
// external (USB power plus a reset), which is the mechanism the owner described
// for forcing a latch off.
//
// What the hold does and does not guarantee: the gate is kept low by the RTC
// domain, so it stays low only while the rail survives. On battery the rail goes
// away with it, which is the protection itself. If USB keeps the board alive, it
// sits in deep sleep at the lowest current the chip can draw while holding the pad.
// The physical power cut: gate low, held through deep sleep. Shared by the
// low-cell cutoff and the console's Power off. Does not return.
static void _power_latch_drop()
{
    _power_clear_strip();
    digitalWrite(latch, LOW);
    delay(50); // let the gate settle before the CPU stops
#if PINOUT_LATCH_RTC
    rtc_gpio_hold_en((gpio_num_t)latch);
#endif

    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start(); // does not return
}

static void _power_off_cutoff(uint32_t mv)
{
    LOG("[POWER] cell at %u mV (floor %u) — latch off, deep-discharge protection\n",
        (unsigned)mv, (unsigned)POWER_OFF_CUTOFF_MV);

    char kv[40];
    snprintf(kv, sizeof(kv), "reason=cutoff,mv=%lu", (unsigned long)mv);
    telemetry_event(TELEM_SLEEP, kv);
    telemetry_flush_now();

    // It says "power off". This is the device turning itself off, and from the other side
    // of the room a silent latch drop is indistinguishable from a crash — the person gets
    // no answer at all (owner, 2026-11-27). The cue is short and the rail is already
    // going; what it costs is a couple of seconds of amplifier, and what it buys is the
    // difference between "it stopped" and "it broke".
    if (!power_off_announced)
    {
        power_off_announced = true;
        if (!cue_play_now(CUE_POWER_OFF))
            cue_play(CUE_POWER_OFF);
    }

    _power_latch_drop();
}

// Console "Power off": the same physical drop, on purpose. No wake source is
// armed. Cutting Q1 starves U2 on USB as well as battery; the brownout-detector
// message is expected, the rail stays down, and the board stays off. Pressing the
// button re-powers Q1 in its active region, which is the way back.
void power_saving_power_off_latch()
{
    // Log and persist BEFORE the cue and the latch, so a capture starts with the
    // intent and the next boot can label itself instead of leaving "Brownout
    // detector was triggered" as the only story.
    LOG("%s\n", "[POWER] power off — intentional latch drop, not a fault; press the button to return");
    telemetry_event(TELEM_SLEEP, "reason=latch_off");
    clock_store_now(); // the hourly writer stops with the loop

    // The next boot reads this and labels the run. It survives an off that lasts
    // days, which is exactly the case where the marker is needed.
    internal_storage.begin("power", false);
    internal_storage.putBool("latch_off", true);
    internal_storage.end();

    telemetry_flush_now();

    // 5 s of quiet before the rail goes: the card gets its last writes, the page
    // gets its reply, and the cue is the last thing heard rather than a race.
    audio_stop_all();
    _power_clear_strip(); // dark at the request, not five seconds later
    LOG("[POWER] latch drops in %u s\n", (unsigned)(POWER_OFF_LATCH_DELAY_MS / 1000UL));
    delay(POWER_OFF_LATCH_DELAY_MS);

    if (!power_off_announced)
    {
        power_off_announced = true;
        if (!cue_play_now(CUE_POWER_OFF))
            cue_play(CUE_POWER_OFF);
    }

    // The rail is about to collapse; let the cue's log line leave the UART
    // instead of being cut mid-character by the brownout.
    Serial.flush();
    _power_latch_drop();
}

// ---------------------------------------------------------------------------
// Boot guard — a brownout that ended the run on a cell that is actually done
// ---------------------------------------------------------------------------
//
// A BROWNOUT reset says the 3V3 rail collapsed, not that the cell is empty: the
// rail recovers the moment the load goes away. That is what turns a flat cell into
// a boot loop — the 2026-12-01 17:28 log has four boots in seventy seconds, each
// one replaying the brownout cue and starting the radio, because esp_wifi_start is
// the heaviest load this board applies and the boot path reaches it before
// anything has measured the cell.
//
// This runs after the card and telemetry are up and before the mode block, so the
// ADC reads the resting voltage with no radio, no decoder and a dark strip. Under
// POWER_OFF_CUTOFF_MV it takes the same exit as the sleep path: record, flush,
// latch low. Above it, it says so and gets out of the way — that line is how a log
// reader tells "the gate fired" from "the gate was not needed".
void power_boot_guard()
{
    if (esp_reset_reason() != ESP_RST_BROWNOUT)
        return;

    adc_sample_battery();
    if (adcVoltage == 0)
        return; // no usable reading: never act on a zero
    if (adcVoltage < POWER_OFF_CUTOFF_MV)
    {
        // _power_off_cutoff() announces itself with the power-off cue. That is right
        // from the gesture path, where someone is standing there; here the amplifier
        // is the last thing a cell that just refused to carry the radio should spend
        // energy on. The BOOT record, the serial line and the reason=cutoff VOLT
        // entry are the announcement.
        power_off_announced = true;
        _power_off_cutoff(adcVoltage); // does not return
    }

    // A brownout during an alarm is recoverable: keep the radio off and let the
    // alarm ring on the speakers. Starting WiFi here is the load that would
    // brown out again before the user is woken.
    if (adcVoltage < POWER_ALARM_ONLY_MV &&
        (alarm_recovery_pending() || (alarm_is_enabled() && clock_time_valid())))
    {
        power_boot_radio_off = true;
        power_networks_off = true;
        LOG("[POWER] brownout boot at %u mV — alarm recovery: radio held off\n",
            (unsigned)adcVoltage);
        return;
    }

    LOG("[POWER] brownout boot at %u mV — above the %u mV floor, continuing\n",
        (unsigned)adcVoltage, (unsigned)POWER_OFF_CUTOFF_MV);
}

// ---------------------------------------------------------------------------
// Awake-floor guard — POWER_AWAKE_FLOOR_MV under load
// ---------------------------------------------------------------------------
//
// The rail sags under the decoder, the lightshow and the radio. At POWER_AWAKE_FLOOR_MV
// the firmware stops being clever and suspends the load: audio and the show go, the
// user gets the low-battery cue and three red blinks, and the board drops into
// standby. That is also what protects the boot: without it a sag deepens until the
// brownout detector resets the chip mid-track.
//
// What happens next is the owner's split (2026-11-27): the load is gone, so the
// rail recovers to the cell's resting voltage. Above the POWER_OFF_CUTOFF_MV floor
// that was a sag, and the board sleeps in standby; below it the cell really is flat
// and the gate is dropped for good. The re-sample below is what tells the two apart.
static void _power_low_battery()
{
    LOG("[POWER] rail %u mV under load — suspending playback\n", (unsigned)adcVoltage);

    char kv[48];
    snprintf(kv, sizeof(kv), "ev=low,rail=%lu", (unsigned long)adcVoltage);
    telemetry_event(TELEM_VOLT, kv);
    telemetry_flush_now();

    // Drop the load first: the decoder and the show are the two biggest draws after
    // the radio, and the cue below needs the wire they are holding.
    audio_stop_all();
    if (!cue_play_now(CUE_LOW_BATTERY))
        cue_play(CUE_LOW_BATTERY);
    ui_flash_blocking(3, majora.Color(255, 0, 0)); // ~720 ms: the strip's answer
    majora.clear();
    majora.show();

    // Let the rail recover before judging the cell: with the load off, what the ADC
    // reads is the resting voltage the cutoff is calibrated for.
    delay(250);
    adc_sample_battery();
    if (adcVoltage < POWER_OFF_CUTOFF_MV)
        _power_off_cutoff(adcVoltage); // does not return

    // A sag, not a flat cell: radios off with the one cue, then straight down — the cell
    // is the reason to stop drawing, so there is nothing to wait for.
    LOG("[POWER] rail recovered to %u mV — standby\n", (unsigned)adcVoltage);
    _power_networks_off();
    // A 10 s timer wake must not leave the idle anchor only 10 s old: the quiet
    // gate would then keep the board at 240 MHz for the whole five-minute window.
    power_idle_since_ms = millis() - POWER_SAVING_RADIO_IDLE_MS;
    power_last_activity_ms = power_idle_since_ms;
    _power_sleep("low-battery");
}

// ---------------------------------------------------------------------------
// Power off — the PROG service gesture (docs/gesture-map-v3.md §4.2)
// ---------------------------------------------------------------------------
//
// **The latch is the 3V3 enable, and firmware cannot use it for power.** Measured
// twice on the bench (2026-11-27 14:00 and 14:12): dropping the gate takes the
// regulator with it, the board browns out and resets with `rst:0xc` — on USB as
// well as on battery. There is no state in which the chip is alive and the gate is
// low, so "latch off" is not a sleep mode; it is a power cut.
//
// Two different jobs therefore share this gesture, and they are split by voltage:
//
//   cell above POWER_OFF_CUTOFF_MV  the off state: everything silent, the radio
//                                   down, the strip dark, CPU 80 MHz, then LIGHT
//                                   SLEEP in one-hour steps. Each wake records one
//                                   VOLT event, so the log carries the discharge
//                                   curve of the cell across cycles. A touch on
//                                   TOUCH1 revives and restarts.
//   cell below the cutoff           the gate is dropped and the board stops for
//                                   good: protecting the cell beats staying awake.
//
// Light sleep, not deep sleep, because the latch has to stay driven HIGH through
// the sleep (the RTC hold does that) and the RAM state — clock, alarm, lightshow —
// is what a wake would otherwise rebuild.
//
// EXT only as a wake source. PROG is still held when this runs, so a low-level
// wake on it would fire immediately.
//
// The telemetry record goes out as SLEEP with reason=power_off: the same event to
// the log reader (the board going down) with a different cause.
void power_saving_power_off()
{
    // The ONE place the shutdown is announced. The PROG gesture fades the strip and hands
    // over to this; the console button comes straight here. Either way the device says
    // "power off" once, because there is only one caller that speaks.
    if (!power_off_announced)
    {
        power_off_announced = true;
        if (!cue_play_now(CUE_POWER_OFF))
            cue_play(CUE_POWER_OFF);
    }

    LOG("%s\n", "[POWER] sleep (off state) — quiet light sleep, hourly cell check, touch to wake");
    telemetry_event(TELEM_SLEEP, "reason=power_off");
    clock_store_now(); // the hourly writer stops with the loop
    telemetry_flush_now();

    // Silence first: audio, the lightshow and the radio all go, so the state is
    // dark and quiet before the CPU stops.
    audio_stop_all();
    wifi_disable_for_show();
    // Let the last line drain before the CPU clock changes: setCpuFrequencyMhz()
    // re-divides the UART and truncates whatever is still in flight, which is the
    // `[MEM] ...after WiFi off` line that comes out garbled in the bench logs.
    delay(20);
    _power_cpu(80);
    _power_clear_strip();

    // Hold the gate HIGH through the sleep. It is already high; the hold is what
    // stops it floating while the digital domain is clock-gated — the same reason
    // _power_sleep() arms it. All supported boards (V1 IO13, V2/V3 IO4) have an
    // RTC latch; the guard remains for a future board that does not.
#if PINOUT_LATCH_RTC
    rtc_gpio_hold_en((gpio_num_t)latch);
#endif

    // ── The line that is HIGH right now is not a wake request ───────────────
    // It is the finger that made the gesture, or a module that has not let go.
    // Arming a high-level wake against it makes esp_light_sleep_start() return on
    // the next instruction: the 2026-11-27 14:00 log shows exactly that — `power
    // off` at 14:00:01.529, the wake path at 14:00:01.871 and `rst:0xc` instead of
    // an off state. Same rule as the boot guard: wait for it to let go.
    //
    // Bounded. If it is still down after the wait, "off" was not what the user
    // asked for (a finger is on the mask), so revive with a boot rather than sit
    // in a dark state that the finger keeps holding.
    const uint32_t released_by = millis() + POWER_OFF_RELEASE_WAIT_MS;
    while (digitalRead(button) == HIGH && (int32_t)(millis() - released_by) < 0)
    {
        delay(20);
        esp_task_wdt_reset();
    }
    if (digitalRead(button) == HIGH)
    {
        LOG("%s\n", "[POWER] touch held through the wait — reviving instead of sleeping");
#if PINOUT_LATCH_RTC
        rtc_gpio_hold_dis((gpio_num_t)latch);
#endif
        ESP.restart();
    }

    // Protection before the first hour: a cell already under the floor does not
    // get to spend an hour of monitor current.
    adc_sample_battery();
    if (adcVoltage < POWER_OFF_CUTOFF_MV)
        _power_off_cutoff(adcVoltage);

    // A 1 h step is longer than the 180 s task watchdog, and the watchdog is not
    // meaningful while the loop is stopped: leave the watch for the duration.
    esp_task_wdt_delete(NULL);

    gpio_wakeup_enable((gpio_num_t)button, GPIO_INTR_HIGH_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_sleep_enable_timer_wakeup(POWER_OFF_MONITOR_US);

    for (;;)
    {
        esp_light_sleep_start();

        if (digitalRead(button) == HIGH)
            break; // a touch: revive

        // Timer wake: exactly one battery record, then straight back down. This is
        // the discharge curve the owner wants to plot across cycles — 24 points a
        // day, one flash write each, nothing else running. It is also the gauge's
        // best sample class: radios down, player released.
        telemetry_note_volt(true);
        telemetry_flush_now();
        LOG("[POWER] off monitor: %u mV\n", (unsigned)adcVoltage);

        if (adcVoltage < POWER_OFF_CUTOFF_MV)
            _power_off_cutoff(adcVoltage);
    }

    gpio_wakeup_disable((gpio_num_t)button);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    // GPIO wake routed the pad through the RTC IO mux, and the RTC domain survives
    // a CPU reset — so hand the pin back to the digital domain before restarting,
    // or the next boot's buttons_begin() would configure a pad the RTC still owns.
    // Same reason _power_sleep() does this.
    rtc_gpio_deinit((gpio_num_t)button);
    // The gate stays high the whole time (it is the supply, not a power button);
    // only the RTC hold is released, so setup() owns the pad again.
#if PINOUT_LATCH_RTC
    rtc_gpio_hold_dis((gpio_num_t)latch);
#endif

    // Restart rather than resume: the radio, the decoder and the player were all
    // torn down for the off state, and the boot sequence is the honest way back.
    LOG("%s\n", "[POWER] touch while off — restarting");
    ESP.restart();
}

// A user action — a POST, opening a file, loading the page. Counts as activity.
void power_saving_note_http()
{
    power_last_activity_ms = millis();
    power_idle_since_ms = 0;
}

void power_saving_note_page()
{
    power_last_activity_ms = millis();
    power_idle_since_ms = 0;
}

// The page's own timers: /api/status every 3 s, /api/clock, /api/radio and
// /api/net at their own beats. They are NOT activity — a forgotten tab must not
// hold the board awake — and since §6.5 removed the ten-minute page window they no
// longer select anything either. Kept as an explicit no-op so the call sites stay
// honest about what a poll means.
void power_saving_note_poll()
{
}

void power_saving_note_network_up()
{
    // Called from start_wifi_portal(), including after an alarm or a button
    // wake. A live portal means this is no longer a standby state.
    power_networks_off = false;
    power_idle_since_ms = 0;
    power_last_activity_ms = millis();
    _power_cpu(240);
}

bool power_saving_handle_button()
{
    if ((int32_t)(millis() - power_wake_guard_until_ms) < 0)
        return true;

    if (power_networks_off)
    {
        _power_restore();
        return true;
    }

    // Any deliberate button event postpones standby even when radios are still
    // on. Otherwise a user poking at a paused/idle device could have the radio
    // disappear under the gesture.
    power_last_activity_ms = millis();
    power_idle_since_ms = 0;
    return false;
}

void power_saving()
{
    if (!power_initialized)
        power_saving_begin();

    static uint32_t last_check_ms = 0;
    uint32_t now = millis();
    if (!power_force_check && now - last_check_ms < 1000)
        return;
    power_force_check = false;
    last_check_ms = now;

    // Idle tracking reset means this is no longer the standby session that was
    // logged: the next sleep gets its own SLEEP line.
    //
    // NOT the standby cue, though — that flag must survive until the session actually
    // ends. This block runs on every pass while the board is ACTIVE (idle is 0 then), so
    // clearing it here wiped the gesture's own announcement milliseconds after it was
    // made, and the teardown said "Disengaging" a second time (bench 2026-11-27 22:43:51
    // cue, 22:43:56 cue again). The cue flag is cleared in _power_restore(), where a
    // session genuinely ends.
    if (power_idle_since_ms == 0)
    {
        power_sleep_logged = false;
        power_sleep_cycles = 0;
        power_sleep_accum_s = 0;
    }

    if (active_mode != MODE_WIFI)
        return;

    bool active = _power_active();
    // In Wi-Fi mode the BT controller/host memory has been released back to the
    // heap (mode_manager.h), so the cached connection flag is all that is left.
    // Do not let a stale member call reach the released stack.
    bool bt_client = bt_memory_released ? false : a2dp_sink.is_connected();

    // One quiet window, five minutes (§6.5). Background polls are not activity, so
    // this is measured from the last POST / page load and nothing else.
    const uint32_t quiet_ms = POWER_SAVING_RADIO_IDLE_MS;
    // A held radio counts as activity, so the full window follows once the hold ends:
    // the gap between two tracks must not drop the console.
    const bool held = _power_radio_held();
    if (held)
        power_last_activity_ms = now;
    bool quiet = (now - power_last_activity_ms) >= quiet_ms;

    // ── Under-load rail guard ───────────────────────────────────────────────
    // Only while something is drawing: with the load off, the ADC reads the cell's
    // resting voltage and the awake-floor at the sleep decision owns that case.
    // One sample a second costs ~100 µs; a sag that matters lasts longer than that.
    if (active)
    {
        static uint8_t low_streak = 0;
        adc_sample_battery();
        if (alarm_is_ringing())
        {
            // The wake-up is the point: never cut it with the floor guard. Under
            // 3700 mV it drops to speakers only instead, and accepts a brownout.
            if (!alarm_audio_only && adcVoltage > 0 && adcVoltage < POWER_ALARM_ONLY_MV)
                _alarm_audio_only_begin();
            low_streak = 0;
        }
        else if (adcVoltage > 0 && adcVoltage < POWER_AWAKE_FLOOR_MV)
        {
            if (++low_streak >= POWER_AWAKE_FLOOR_SAMPLES)
            {
                low_streak = 0;
                _power_low_battery();
                return; // it either slept, cut, or set standby up for the next pass
            }
        }
        else
        {
            low_streak = 0;
        }
    }

    // Say out loud what is holding the board awake. Without this, the only
    // symptom of a forgotten browser tab polling /api/status is "it never
    // sleeps", which is indistinguishable from a firmware bug. Transitions only,
    // so a background poll does not flood the port.
    uint8_t reason = active ? 1 : (held ? 4 : (!quiet ? 2 : (bt_client ? 3 : 0)));
    if (reason != power_hold_reason)
    {
        power_hold_reason = reason;
        if (reason == 1)
            LOG("[POWER] standby held: audio/show/alarm active\n");
        else if (reason == 2)
            LOG("[POWER] standby held: user activity in the last %u min\n",
                (unsigned)(quiet_ms / 60000UL));
        else if (reason == 3)
            LOG("[POWER] standby held: Bluetooth client connected\n");
        else if (reason == 4)
            LOG("[POWER] standby held: radio kept on by the setting\n");
    }

    if (active)
    {
        // An alarm can fire while the radio is already off. Give the decoder
        // its 240 MHz back; net_restore() happens from the alarm finish path.
        if (power_networks_off)
            _power_cpu(240);

        // A low-cell alarm sheds the radio immediately, even with user activity
        // in the window: the amplifier alone is the load worth keeping.
        if (alarm_audio_only && !power_networks_off)
        {
            power_idle_since_ms = power_last_activity_ms;
            _power_networks_off(true);
        }

        // A local track no longer holds the radio up after the same five idle
        // minutes: the decoder and the strip keep running, only the console goes.
        // A web stream cannot do this — the radio is the source.
        if (audio_is_playing() && !audio_is_radio() && !alarm_is_ringing() &&
            quiet && !bt_client)
        {
            if (!power_networks_off)
            {
                // IDLE's after_s is the user idle window, not a stale anchor.
                power_idle_since_ms = power_last_activity_ms;
                _power_networks_off(true);
            }
            power_idle_since_ms = 0;
            return;
        }

        power_idle_since_ms = 0;
        return;
    }

    if (!quiet || bt_client)
    {
        power_idle_since_ms = 0;
        return;
    }

    // Anchor the idle timer at the last real activity, not at the moment the
    // quiet window expired: "5 min / 10 min" means since the user last did
    // something, and IDLE's after_s then reports the window that was used.
    if (power_idle_since_ms == 0)
        power_idle_since_ms = power_last_activity_ms;

    uint32_t idle_ms = now - power_idle_since_ms;
    if (!power_networks_off && idle_ms >= quiet_ms)
        _power_networks_off();

    // One transition, not two: the cue plays in _power_networks_off(), and the sleep
    // follows in the same pass. A separate standby window was only ever there to make
    // room for a second message, and a user who wants the device back touches the mask —
    // which already wakes it from light sleep (owner, 2026-11-27).
    if (power_networks_off)
    {
        // ── Deep-discharge protection at the sleep decision ─────────────────
        // The cutoff is evaluated HERE as well as in the PROG gesture, because
        // this is the other place the firmware decides to go quiet: a cell that
        // drained during use does not need a persisted state, it needs the gate
        // dropped the next time the board would sleep. Between now and then the
        // load ends in a brownout reboot, which is its own protection — the cell
        // is not held awake by anything the firmware does.
        //
        // Sampled here rather than reusing adcVoltage: that one is only refreshed
        // when telemetry is enabled, and reading a stale 0 would cut a healthy
        // device.
        adc_sample_battery();
        if (adcVoltage < POWER_OFF_CUTOFF_MV)
            _power_off_cutoff(adcVoltage); // does not return

        _power_sleep();
    }
}

#else // !POWER_SAVING_ENABLE

void power_saving_begin() {}
void power_boot_guard() {}
void power_saving_note_http() {}
void power_saving_note_page() {}
void power_saving_note_poll() {}
void power_saving_note_network_up() {}
RadioHold power_radio_hold() { return RADIO_HOLD_ALWAYS; }
void power_set_radio_hold(RadioHold) {}
bool power_saving_handle_button() { return false; }
void power_saving_power_off() {}
void power_saving_power_off_latch() {}
void power_saving_enter_standby(const char *) {}
void power_saving() {}

#endif // POWER_SAVING_ENABLE

#endif // SERVICE_POWER_SAVING
