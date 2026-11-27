#if !defined(SERVICE_POWER_SAVING)
#define SERVICE_POWER_SAVING

#include "shared/dependencies.h"

#include <esp_sleep.h>
#include <esp_private/esp_clk.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <sys/time.h>

//? ------------------------------------------------------------------------------------------
//*! Power saving / standby.
//*!
//*  The board is idle when no SD player, lightshow, alarm, HTTP request or
//*  Bluetooth client is active. Two stages:
//*    5 min  : radios off, CPU 80 MHz, strip cleared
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
// (/api/status, /api/clock, /api/radio) deliberately do not count; a page that
// has actually been served — or is still polling — gets the longer window, so an
// open console is not killed mid-use but a forgotten tab cannot hold the board
// awake forever.
#define POWER_SAVING_RADIO_IDLE_MS (5UL * 60UL * 1000UL)
#define POWER_SAVING_RADIO_IDLE_PAGE_MS (10UL * 60UL * 1000UL)
#define POWER_SAVING_SLEEP_IDLE_MS (30UL * 60UL * 1000UL)
#define POWER_SAVING_SLEEP_US (10ULL * 1000ULL * 1000ULL)
#define POWER_SAVING_WAKE_GUARD_MS 1200UL

void power_saving_begin();
void power_saving_note_http();   // user action: counts as activity
void power_saving_note_page();   // page served: counts as activity
void power_saving_note_poll();   // background poll: marks the page, not activity
void power_saving_note_network_up();
bool power_saving_handle_button();
void power_saving_power_off();   // PROG 4 s / console: latch LOW, terminal
void power_saving();

#if POWER_SAVING_ENABLE

// controls.h owns the action map; declared here because buttons_begin() needs a
// handler after a light-sleep wake resets the GPIO state.
void on_button_event(ButtonId id, ButtonEvent event, uint16_t held_ms);

static uint32_t power_last_activity_ms = 0;
static uint32_t power_last_poll_ms = 0;
static uint32_t power_idle_since_ms = 0;
static uint32_t power_wake_guard_until_ms = 0;
static bool power_networks_off = false;
static bool power_page_seen = false;
static bool power_initialized = false;
static bool power_force_check = false;

// Standby telemetry. Once asleep, the timer wakes the board every 10 s and it
// goes straight back down; logging each cycle would write ~17k lines/day and open
// the card every 10 s forever. So SLEEP is emitted once per standby session and
// WAKE is aggregated: emitted on a button wake, or as a ~10 min heartbeat.
#define POWER_WAKE_LOG_CYCLES 60
static bool power_sleep_logged = false;
static uint32_t power_sleep_cycles = 0;
static uint32_t power_sleep_accum_s = 0;
// What held the board awake on the previous pass: 0 none, 1 audio/show/alarm,
// 2 HTTP, 3 Bluetooth. Only transitions are logged.
static uint8_t power_hold_reason = 0;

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
    if (getCpuFrequencyMhz() != mhz)
        setCpuFrequencyMhz(mhz);
}

static void _power_clear_strip()
{
    majora.clear();
    majora.show();
}

static void _power_networks_off()
{
    uint32_t idle_s = (millis() - power_idle_since_ms) / 1000UL;
    uint32_t window_min = power_page_seen ? 10 : 5;
    LOG("[POWER] idle %u min — radios off, CPU 80 MHz\n", (unsigned)window_min);
    char kv[48];
    snprintf(kv, sizeof(kv), "after_s=%lu,heap=%u", (unsigned long)idle_s,
             (unsigned)(ESP.getFreeHeap() / 1024));
    telemetry_event(TELEM_IDLE, kv);
    // A stopped-but-still-allocated player would keep the I2S DMA buffers and
    // the decoder heap for nothing. Paused players never reach this path.
    if (player != nullptr)
        audio_stop_all();
    // This also stops OTA, the portal and mDNS. It is the same teardown the
    // standalone player uses, so the heap path is already exercised.
    wifi_disable_for_show();
    _power_cpu(80);
    _power_clear_strip();
    power_networks_off = true;
    // The console cannot be in use with the radio off. A page that reconnects
    // afterwards will set this again on its first poll.
    power_page_seen = false;
}

static void _power_restore()
{
    _power_cpu(240);
    power_wake_guard_until_ms = millis() + POWER_SAVING_WAKE_GUARD_MS;

    if (power_networks_off)
    {
        LOG("[POWER] button wake — restoring radios\n");
        power_networks_off = false;
        power_idle_since_ms = 0;
        power_last_activity_ms = millis();
        if (active_mode == MODE_WIFI)
            wifi_enable();
    }

    // wifi_enable() can block for several seconds while it re-associates.
    // Start the guard after it returns so the wake click cannot also play.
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

static void _power_sleep()
{
    uint32_t idle_s = (millis() - power_idle_since_ms) / 1000UL;
    uint32_t heap_kb = (uint32_t)(ESP.getFreeHeap() / 1024);
    LOG("[POWER] light sleep (idle %lu s), heap %u KB\n",
        (unsigned long)idle_s, (unsigned)heap_kb);

    // Must reach the card before the CPU stops: nothing runs until the wake. One
    // line per standby session, not per 10 s sleep cycle.
    char kv[48];
    snprintf(kv, sizeof(kv), "after_s=%lu,heap=%u",
             (unsigned long)idle_s, heap_kb);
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

    esp_light_sleep_start();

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
    if (cause == ESP_SLEEP_WAKEUP_TIMER)
    {
        clock_poll(true);
        alarm_poll(active_mode == MODE_WIFI, true);
    }

    LOG("[POWER] wake cause=%d, time=%ld, heap=%u KB\n",
        (int)cause, (long)time(nullptr),
        (unsigned)(ESP.getFreeHeap() / 1024));

    // Record the wake for the file. telemetry_note_wake() re-probes the card
    // first: light sleep is documented as a risk for the SD state on this board.
    // Timer wakes are aggregated into the accumulator; a button wake reports the
    // whole session immediately.
    const char *wake_name = (cause == ESP_SLEEP_WAKEUP_GPIO) ? "gpio"
                          : (cause == ESP_SLEEP_WAKEUP_TIMER) ? "timer" : "other";
    power_sleep_accum_s += slept_s;
    power_sleep_cycles++;
    if (cause == ESP_SLEEP_WAKEUP_GPIO || power_sleep_cycles >= POWER_WAKE_LOG_CYCLES)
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
    power_last_poll_ms = 0;
    power_idle_since_ms = 0;
    power_wake_guard_until_ms = 0;
    power_networks_off = false;
    power_page_seen = false;
    power_initialized = true;
    _power_cpu(240);
    LOG("[POWER] standby monitor armed (5 min radios, 10 min with the console open)\n");
}

// ---------------------------------------------------------------------------
// Power off — the PROG service gesture (docs/gesture-map-v3.md §4.2)
// ---------------------------------------------------------------------------
//
// The board is held on by a PMOS latch, so driving its gate LOW removes power.
// What happens next depends on how the board is powered, and the design covers
// both cases with one state:
//
//   battery only  the rail collapses as the gate drops, so the chip dies here and
//                 nothing below runs. The load is gone, which is what lets the
//                 TP4056 reach its end-of-charge state. The device is off.
//   USB attached  the 5 V path keeps the rail up, so the board survives in LIGHT
//                 SLEEP with the gate low — the "off" state. A touch wakes it,
//                 the gate is re-asserted and the board restarts. Nothing else
//                 brings it back: the radio is off and there is no timer.
//
// Light sleep rather than deep sleep is the whole point: deep sleep has no way to
// re-assert the latch, so with USB plugged the device would be unrecoverable
// without unplugging it. A timer is deliberately NOT armed — "off" must not wake
// on its own.
//
// EXT only as a wake source. PROG is the button still being held when this runs,
// and a low-level wake on it would fire immediately.
//
// The telemetry record goes out as SLEEP with reason=power_off: it is the same
// event to the log reader (the board going down) with a different cause.
void power_saving_power_off()
{
    LOG("%s\n", "[POWER] power off — latch LOW, touch to wake if USB stays");
    telemetry_event(TELEM_SLEEP, "reason=power_off");
    telemetry_flush_now();

    // Nothing keeps running behind a low latch: a decoder left mid-stream would
    // hold the I2S DMA and keep drawing on USB, and an associated radio in light
    // sleep defeats the point of the state.
    audio_stop_all();
    wifi_disable_for_show();
    _power_cpu(80);
    _power_clear_strip();

    // Drive the gate low FIRST and only then hold it: rtc_gpio_hold_en() freezes
    // the pad at the level it has when the hold is armed, so arming it before the
    // write would freeze the gate high — the board would stay powered.
    digitalWrite(latch, LOW);
    delay(50); // let the gate settle
    rtc_gpio_hold_en((gpio_num_t)latch);

    gpio_wakeup_enable((gpio_num_t)button, GPIO_INTR_HIGH_LEVEL);
    esp_sleep_enable_gpio_wakeup();

    esp_light_sleep_start();
    // On battery the rail is already gone and this is never reached.

    // USB case: a touch woke us. The latch goes back up before anything else, or
    // the board drops again the moment it stops drawing.
    rtc_gpio_hold_dis((gpio_num_t)latch);
    digitalWrite(latch, HIGH);
    delay(50);
    rtc_gpio_hold_en((gpio_num_t)latch); // survive the restart below, like switch_mode()

    gpio_wakeup_disable((gpio_num_t)button);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    // GPIO wake routed the pad through the RTC IO mux, and the RTC domain survives
    // a CPU reset — so hand the pin back to the digital domain before restarting,
    // or the next boot's buttons_begin() would configure a pad the RTC still owns.
    // Same reason _power_sleep() does this.
    rtc_gpio_deinit((gpio_num_t)button);

    // Restart rather than resume: the radio, the decoder and the player were all
    // torn down for the off state, and the boot sequence is the honest way back.
    LOG("%s\n", "[POWER] touch while off — latch re-asserted, restarting");
    ESP.restart();
}

// A user action — a POST, opening a file, loading the page. Counts as activity
// and marks the console as seen, which selects the longer quiet window.
void power_saving_note_http()
{
    power_page_seen = true;
    power_last_activity_ms = millis();
    power_idle_since_ms = 0;
}

void power_saving_note_page()
{
    power_page_seen = true;
    power_last_activity_ms = millis();
    power_idle_since_ms = 0;
}

// The page's own timers: /api/status every 3 s, /api/clock and /api/radio every
// 5 s. They prove a console exists (and select the 10 min window) but are NOT
// activity: otherwise a forgotten tab holds the board awake forever, which is
// exactly what the 2026-11-25 capture showed.
void power_saving_note_poll()
{
    power_page_seen = true;
    power_last_poll_ms = millis();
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
    if (power_idle_since_ms == 0)
    {
        power_sleep_logged = false;
        power_sleep_cycles = 0;
        power_sleep_accum_s = 0;
    }

    if (active_mode != MODE_WIFI)
        return;

    bool active = _power_active();
    bool bt_client = a2dp_sink.is_connected();
    uint32_t quiet_ms = power_page_seen ? POWER_SAVING_RADIO_IDLE_PAGE_MS
                                        : POWER_SAVING_RADIO_IDLE_MS;
    bool quiet = (now - power_last_activity_ms) >= quiet_ms;

    // Say out loud what is holding the board awake. Without this, the only
    // symptom of a forgotten browser tab polling /api/status is "it never
    // sleeps", which is indistinguishable from a firmware bug. Transitions only,
    // so a background poll does not flood the port.
    uint8_t reason = active ? 1 : (!quiet ? 2 : (bt_client ? 3 : 0));
    if (reason != power_hold_reason)
    {
        power_hold_reason = reason;
        if (reason == 1)
            LOG("[POWER] standby held: audio/show/alarm active\n");
        else if (reason == 2)
            LOG("[POWER] standby held: HTTP activity (%u min window)\n",
                (unsigned)(quiet_ms / 60000UL));
        else if (reason == 3)
            LOG("[POWER] standby held: Bluetooth client connected\n");
    }

    if (active)
    {
        // An alarm can fire while the radio is already off. Give the decoder
        // its 240 MHz back; wifi_enable() happens from the alarm finish path.
        if (power_networks_off)
            _power_cpu(240);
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

    if (power_networks_off && idle_ms >= POWER_SAVING_SLEEP_IDLE_MS)
        _power_sleep();
}

#else // !POWER_SAVING_ENABLE

void power_saving_begin() {}
void power_saving_note_http() {}
void power_saving_note_page() {}
void power_saving_note_poll() {}
void power_saving_note_network_up() {}
bool power_saving_handle_button() { return false; }
void power_saving_power_off() {}
void power_saving() {}

#endif // POWER_SAVING_ENABLE

#endif // SERVICE_POWER_SAVING
