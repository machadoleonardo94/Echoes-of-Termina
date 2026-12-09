#if !defined(SERVICE_TELEMETRY)
#define SERVICE_TELEMETRY

//? ------------------------------------------------------------------------------------------
//*! Telemetry log — one event per line, on the SD card, opt-in.
//*!
//*  File: /Echoes/logs/YYYY-MM-DD.txt (local date, one file per day).
//*  Line: HH:MM:SS,EVENT,key=value,key=value,up=<seconds since boot>
//*        --:--:--,...  when no time source is valid yet (0000-00-00.txt)
//*!
//*  OFF BY DEFAULT. The flag lives in NVS ("logs"/"enabled") and is toggled from
//*  the console's Diagnostics card. Disabled costs no SD I/O and no queue RAM —
//*  the record buffer is malloc'd on enable and freed on disable.
//*!
//*  WHY THE QUEUE EXISTS
//*  The SD bus is shared with the decoder (1-bit, 20 MHz). Writing every event
//*  immediately invites an audio underrun, so events are queued in RAM and
//*  flushed in one open/append/close: immediately for boot/time (nothing is
//*  playing yet), otherwise on a 5 s timer, when four records accumulate, or at
//*  idle. While audio or a lightshow is running the flush waits.
//*!
//*  THE MISSING-TIME PROBLEM
//*  The clock is often not valid at boot: clock_begin() restores the last known
//*  epoch (stale by the powered-off interval) and NTP may take a minute — and in
//*  Bluetooth mode it never runs. The BOOT record is therefore held in RAM until
//*  a valid time exists, then written once with the downtime computed from the
//*  previous log file's last line. If no time ever arrives, the record is written
//*  to 0000-00-00.txt after 60 s with --:--:-- and up=; nothing is lost, and the
//*  first TIME line later records that the boot record is undated.
//*!
//*  BUDGET
//*  16 MB is a reporting threshold, not a cap: a 32 GB card will not fill. The
//*  footprint is measured once at boot (when enabled) and then tracked by adding
//*  each write; crossing the threshold writes one LOGS,ev=budget line and changes
//*  nothing else. Trimming is deliberately somebody else's later session.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

#include <esp_system.h>
#include <stdlib.h>

#if ECHOES_TELEMETRY

// Implemented in services/readings.h, which is included after this file. One
// ADC sample shared by the serial readings and the VOLT event.
void adc_sample_battery();

#define TELEM_DIR "/Echoes/logs"
#define TELEM_UNDATED_PATH TELEM_DIR "/0000-00-00.txt"
#define TELEM_NVS_NS "logs"

#define TELEM_BUDGET_KB 16384UL      // reporting threshold, not an enforced cap
// Deep enough to outlast one track at the 120 s cadence (48 x 2 min = 96 min),
// because a flush cannot happen while the decoder owns the card. At 8 the queue
// held 16 minutes, so every playback session longer than that lost its head and
// only the last 8 records survived — the 4 h 25 m hole in
// docs/battery-24h-2026-12-02.md. telemetry_note_track_end() now flushes at each
// track boundary, so this is the safety margin, not the mechanism.
#define TELEM_QUEUE_LEN 48
#define TELEM_KV_MAX 140
#define TELEM_LINE_MAX 224
#define TELEM_FLUSH_MS 5000UL
#define TELEM_PLAYBACK_FLUSH_MS 600000UL // bound the ring while local audio holds the card
#define TELEM_VOLT_MS 120000UL       // battery event cadence, awake
#define TELEM_VOLT_MS_SLEEP 1800000UL // ... and while the radios are down (30 min)
#define TELEM_UNDATED_AFTER_MS 60000UL
#define TELEM_UNDATED_MAX_BYTES 65536UL
#define TELEM_BACKOFF_MS 60000UL
#define TELEM_FAIL_LIMIT 3

struct TelemetryRecord
{
    uint32_t up_s;
    time_t epoch; // 0 = no valid time: goes to the undated file
    uint8_t kind;
    char kv[TELEM_KV_MAX];
};

static TelemetryRecord *telem_queue = nullptr; // malloc on enable, free on disable
static uint8_t telem_head = 0;
static uint8_t telem_count = 0;
static bool telem_ready = false;
static bool telem_enabled = false;
static bool telem_boot_pending = true;
static bool telem_boot_undated = false;
static bool telem_time_first = false;
static bool telem_time_sync = false;
static bool telem_had_time_at_boot = false;
static bool telem_warned_sd = false;
static bool telem_budget_noted = false;
static uint8_t telem_fail_streak = 0;
static uint32_t telem_backoff_until = 0;
static uint32_t telem_last_flush_ms = 0;
static uint32_t telem_bytes_written = 0;
static uint32_t telem_footprint = 0;
static uint32_t telem_dropped = 0;
static uint32_t telem_boot_count = 0;
static uint32_t telem_last_volt_ms = 0;
static bool telem_volt_primed = false;
static uint32_t telem_last_heap_ms = 0;
static bool telem_heap_primed = false;
static uint32_t telem_last_pass_ms = 0;       // loop-stall detector; 0 = reset
static bool telem_boot_extras_done = false;   // PANIC / CRASHLOOP once per boot
static time_t telem_prev_epoch = 0; // last line of the previous run, once parsed
static esp_reset_reason_t telem_reset_reason = ESP_RST_UNKNOWN;
// "latch_off" when the previous run ended with the console's true Power off.
static char telem_boot_why[16] = "";

// ---------------------------------------------------------------------------
// Formatting
// ---------------------------------------------------------------------------

static const char *_telem_token(uint8_t kind)
{
    switch (kind)
    {
    case TELEM_BOOT: return "BOOT";
    case TELEM_TIME: return "TIME";
    case TELEM_ENABLED: return "ENABLED";
    case TELEM_DISABLED: return "DISABLED";
    case TELEM_DROP: return "DROP";
    case TELEM_LOGS: return "LOGS";
    case TELEM_SD: return "SD";
    case TELEM_MODE: return "MODE";
    case TELEM_IDLE: return "IDLE";
    case TELEM_SLEEP: return "SLEEP";
    case TELEM_WAKE: return "WAKE";
    case TELEM_VOLT: return "VOLT";
    case TELEM_WIFI: return "WIFI";
    case TELEM_FW: return "FW";
    case TELEM_HEAP: return "HEAP";
    case TELEM_ENV: return "ENV";
    case TELEM_AUDIO: return "AUDIO";
    case TELEM_ALARM: return "ALARM";
    case TELEM_RADIO: return "RADIO";
    case TELEM_PANIC: return "PANIC";
    case TELEM_WDT: return "WDT";
    case TELEM_CRASHLOOP: return "CRASHLOOP";
    case TELEM_NTP: return "NTP";
    case TELEM_STRESS: return "STRESS";
    default: return "?";
    }
}

static const char *_telem_reason_name(esp_reset_reason_t r)
{
    switch (r)
    {
    case ESP_RST_POWERON: return "POWERON";
    case ESP_RST_EXT: return "EXT";
    case ESP_RST_SW: return "SW";
    case ESP_RST_PANIC: return "PANIC";
    case ESP_RST_INT_WDT: return "INT_WDT";
    case ESP_RST_TASK_WDT: return "TASK_WDT";
    case ESP_RST_WDT: return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SDIO: return "SDIO";
    default: return "UNKNOWN";
    }
}

// Coarse 1S Li-ion curve: 4.20 V full, 3.30 V empty. Enough to see a trend; not a
// fuel gauge, and the ADC is not calibrated per cell.
static int _telem_battery_pct(uint32_t mv)
{
    if (mv >= 4200)
        return 100;
    if (mv <= 3300)
        return 0;
    return (int)(((mv - 3300) * 100U) / 900U);
}

// The VOLT record. `pct` stays the linear field the existing tools and
// docs/battery-24h-2026-12-02.md quote; `soc` is the gauge curve's instant value
// from the same sample, and `at=eof` marks the track-boundary sample class.
// `mv` is the rail (V_REG on V1, where rail and cell are the same node); `soc`
// always comes from the cell reading.
static void _telem_volt_event(uint32_t mv, bool at_eof)
{
    int soc = battery_gauge_soc(battery_gauge_cell_mv());
    char kv[48];
    if (at_eof)
        snprintf(kv, sizeof(kv), "mv=%lu,pct=%d,soc=%d,st=%s,win=%u,at=eof",
                 (unsigned long)mv, _telem_battery_pct(mv), soc,
                 battery_gauge_state_code(), (unsigned)battery_gauge_window_mv());
    else
        snprintf(kv, sizeof(kv), "mv=%lu,pct=%d,soc=%d,st=%s,win=%u",
                 (unsigned long)mv, _telem_battery_pct(mv), soc,
                 battery_gauge_state_code(), (unsigned)battery_gauge_window_mv());
    telemetry_event(TELEM_VOLT, kv);
}

// One battery record, now. Shared by the 2-minute poll below and by the off-state
// monitor in power_saving.h, which wakes hourly with the main loop stopped.
void telemetry_note_volt(bool resting)
{
    adc_sample_battery();
    battery_gauge_note(battery_gauge_cell_mv(),
                       resting ? BATT_SAMPLE_RESTING : BATT_SAMPLE_LOADED);
    _telem_volt_event(adcVoltage, false);
}

static void _telem_hhmmss(time_t t, char *out, size_t n)
{
    if (!log_clock_valid(t))
    {
        snprintf(out, n, "--:--:--");
        return;
    }
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(out, n, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
}

static void _telem_date(time_t t, char *out, size_t n)
{
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(out, n, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

// ---------------------------------------------------------------------------
// Queue
// ---------------------------------------------------------------------------

static bool _telem_alloc()
{
    if (telem_queue == nullptr)
    {
        telem_queue = (TelemetryRecord *)malloc(sizeof(TelemetryRecord) * TELEM_QUEUE_LEN);
        telem_head = 0;
        telem_count = 0;
    }
    return telem_queue != nullptr;
}

static void _telem_free()
{
    if (telem_queue != nullptr)
        free(telem_queue);
    telem_queue = nullptr;
    telem_head = 0;
    telem_count = 0;
}

// Explicit epoch: the BOOT fallback must stay undated even though a (stale)
// clock may have appeared by the time it is queued.
static void _telem_push(uint8_t kind, const char *kv, time_t epoch)
{
    if (!telem_ready || !telem_enabled || telem_queue == nullptr)
        return;

    if (telem_count >= TELEM_QUEUE_LEN)
    {
        telem_head = (telem_head + 1) % TELEM_QUEUE_LEN;
        telem_count--;
        telem_dropped++;
    }

    TelemetryRecord &r = telem_queue[(telem_head + telem_count) % TELEM_QUEUE_LEN];
    r.up_s = millis() / 1000UL;
    r.epoch = (epoch != 0 && log_clock_valid(epoch)) ? epoch : 0;
    r.kind = kind;
    strncpy(r.kv, kv != nullptr ? kv : "", sizeof(r.kv) - 1);
    r.kv[sizeof(r.kv) - 1] = '\0';
    telem_count++;
}

void telemetry_event(uint8_t kind, const char *kv)
{
    _telem_push(kind, kv, time(nullptr));
}

// ---------------------------------------------------------------------------
// Footprint / previous boot
// ---------------------------------------------------------------------------

static void _telem_measure(uint32_t *files, uint32_t *bytes, char *oldest, size_t oldest_n)
{
    if (files != nullptr)
        *files = 0;
    if (bytes != nullptr)
        *bytes = 0;
    if (oldest != nullptr && oldest_n > 0)
        oldest[0] = '\0';
    if (!sdcard)
        return;

    File dir = SD_MMC.open(TELEM_DIR);
    if (!dir || !dir.isDirectory())
    {
        if (dir)
            dir.close();
        return;
    }

    File entry = dir.openNextFile();
    while (entry)
    {
        if (!entry.isDirectory())
        {
            String name = String(entry.name());
            int slash = name.lastIndexOf('/');
            if (slash >= 0)
                name = name.substring(slash + 1);
            if (name.endsWith(".txt"))
            {
                if (files != nullptr)
                    (*files)++;
                if (bytes != nullptr)
                    *bytes += (uint32_t)entry.size();
                if (oldest != nullptr && oldest_n > 6 && name != "0000-00-00.txt")
                {
                    String day = name.substring(0, name.length() - 4); // strip ".txt"
                    if (oldest[0] == '\0' || day < String(oldest))
                    {
                        strncpy(oldest, day.c_str(), oldest_n - 1);
                        oldest[oldest_n - 1] = '\0';
                    }
                }
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();
}

static bool _telem_newest_file(char *out, size_t n)
{
    out[0] = '\0';
    if (!sdcard)
        return false;

    File dir = SD_MMC.open(TELEM_DIR);
    if (!dir || !dir.isDirectory())
    {
        if (dir)
            dir.close();
        return false;
    }

    File entry = dir.openNextFile();
    while (entry)
    {
        if (!entry.isDirectory())
        {
            String name = String(entry.name());
            int slash = name.lastIndexOf('/');
            if (slash >= 0)
                name = name.substring(slash + 1);
            if (name.endsWith(".txt") && name != "0000-00-00.txt" &&
                name.length() < n && (out[0] == '\0' || name > String(out)))
            {
                strncpy(out, name.c_str(), n - 1);
                out[n - 1] = '\0';
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();
    return out[0] != '\0';
}

// Reads the last complete line of a file without loading the whole file.
static bool _telem_read_tail(const char *path, char *line, size_t n)
{
    File f = SD_MMC.open(path, FILE_READ);
    if (!f)
        return false;
    size_t size = f.size();
    if (size == 0)
    {
        f.close();
        return false;
    }

    size_t want = size > 240 ? 240 : size;
    char buf[241];
    if (!f.seek(size - want))
    {
        f.close();
        return false;
    }
    int got = f.read((uint8_t *)buf, want);
    f.close();
    if (got <= 0)
        return false;
    buf[got] = '\0';

    int end = got;
    while (end > 0 && (buf[end - 1] == '\n' || buf[end - 1] == '\r'))
        end--;
    int start = end;
    while (start > 0 && buf[start - 1] != '\n' && buf[start - 1] != '\r')
        start--;
    size_t len = (size_t)(end - start);
    if (len == 0 || len >= n)
        return false;
    memcpy(line, buf + start, len);
    line[len] = '\0';
    return true;
}

// Downtime from the previous run: the last dated log line gives both when the
// board was last alive and where that was in the file. No NVS wear.
//
// `prev_epoch` is returned even when the gap cannot be computed yet, because on a
// cold boot it usually cannot: NVS stores the clock at the NTP fix, while the
// file keeps growing until power-off, so the restored epoch is almost always
// OLDER than the last line. `boot_downtime()` uses prev_epoch later, once a live
// fix has made "now" trustworthy.
static void _telem_prev_boot(time_t now, char *iso, size_t iso_n, long *down_s,
                             time_t *prev_epoch)
{
    *down_s = -1;
    iso[0] = '\0';
    if (prev_epoch != nullptr)
        *prev_epoch = 0;

    char name[32];
    if (!_telem_newest_file(name, sizeof(name)))
        return;

    int y, mo, d;
    if (sscanf(name, "%4d-%2d-%2d", &y, &mo, &d) != 3)
        return;
    if (y < 2020 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31)
        return;

    char path[64];
    snprintf(path, sizeof(path), TELEM_DIR "/%s", name);
    char tail[241];
    if (!_telem_read_tail(path, tail, sizeof(tail)))
        return;

    int hh, mm, ss;
    if (sscanf(tail, "%2d:%2d:%2d", &hh, &mm, &ss) != 3)
        return;
    if (hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 59)
        return;

    struct tm t = {};
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = hh;
    t.tm_min = mm;
    t.tm_sec = ss;
    t.tm_isdst = -1; // mktime is already linked for the alarm; no new cost
    time_t prev = mktime(&t);
    if (!log_clock_valid(prev))
        return;

    snprintf(iso, iso_n, "%04d-%02d-%02dT%02d:%02d:%02d", y, mo, d, hh, mm, ss);
    if (prev_epoch != nullptr)
        *prev_epoch = prev;

    if (now <= prev)
        return; // stale restored clock: the real gap comes from boot_downtime()

    long delta = (long)(now - prev);
    if (delta > 315360000L) // more than ten years: the clock is lying
        return;
    *down_s = delta;
}

// Gap between the previous run's last line and THIS boot, measured only once a
// live clock exists. boot_epoch = now - uptime, so it does not matter whether the
// BOOT record was queued at boot or on a late enable.
static long _telem_boot_downtime()
{
    if (telem_prev_epoch == 0)
        return -1;
    time_t boot_epoch = time(nullptr) - (time_t)(millis() / 1000UL);
    long d = (long)(boot_epoch - telem_prev_epoch);
    if (d <= 0 || d > 315360000L)
        return -1;
    return d;
}

// ---------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------

static bool _telem_undated_too_big()
{
    File f = SD_MMC.open(TELEM_UNDATED_PATH, FILE_READ);
    if (!f)
        return false;
    bool big = f.size() >= TELEM_UNDATED_MAX_BYTES;
    f.close();
    return big;
}

// Returns true only when every queued record reached the card.
static bool _telem_write_all()
{
    if (!sdcard || telem_count == 0 || telem_queue == nullptr)
        return true;

    uint8_t before = telem_count;
    uint8_t written = 0;
    File f;
    char path[64] = "";

    for (uint8_t i = 0; i < telem_count; i++)
    {
        TelemetryRecord &r = telem_queue[(telem_head + i) % TELEM_QUEUE_LEN];

        char target[64];
        if (r.epoch != 0)
        {
            char date[16];
            _telem_date(r.epoch, date, sizeof(date));
            snprintf(target, sizeof(target), TELEM_DIR "/%s.txt", date);
        }
        else
        {
            snprintf(target, sizeof(target), "%s", TELEM_UNDATED_PATH);
        }

        if (path[0] == '\0' || strcmp(path, target) != 0)
        {
            if (f)
                f.close();
            // The undated file only holds pre-time-fix lines; once it is large
            // enough, start it over rather than growing it forever.
            if (strcmp(target, TELEM_UNDATED_PATH) == 0 && _telem_undated_too_big())
                SD_MMC.remove(TELEM_UNDATED_PATH);
            f = SD_MMC.open(target, FILE_APPEND);
            if (!f)
                break;
            snprintf(path, sizeof(path), "%s", target);
        }

        char hh[12];
        _telem_hhmmss(r.epoch, hh, sizeof(hh));
        char line[TELEM_LINE_MAX];
        int n = snprintf(line, sizeof(line), "%s,%s,%s,up=%lu\n",
                         hh, _telem_token(r.kind), r.kv, (unsigned long)r.up_s);
        if (n <= 0 || n >= (int)sizeof(line))
            continue;
        if (f.write((const uint8_t *)line, (size_t)n) != (size_t)n)
            break;

        // The card is the record, the serial is the live view. `log_raw` because
        // the line already carries its own HH:MM:SS. Skip when the TX buffer
        // cannot take the whole line: a burst must never stall the loop, and the
        // card already has it.
        if (Serial.availableForWrite() >= n)
            log_raw("%s", line);

        telem_bytes_written += (uint32_t)n;
        written++;
    }
    if (f)
        f.close();

    if (written > 0)
    {
        telem_head = (uint8_t)((telem_head + written) % TELEM_QUEUE_LEN);
        telem_count = (uint8_t)(telem_count - written);
    }
    return written == before;
}

static bool _telem_busy()
{
    // The SD bus is shared with the decoder, but only for local playback: a web
    // stream arrives over Wi-Fi while the decoder feeds I2S, so the card is free
    // and a radio session logs at the normal cadence. Treating "audio is playing"
    // as "the card is busy" kept the whole radio path dark for no reason.
    return (audio_is_playing() && !audio_is_radio()) || is_lightshow_playing();
}

// How many ordinary flushes the card deferral has swallowed. Climbing while a
// local track plays is the proof that the deferral is real; flat, and the logger
// is writing during playback whether it means to or not. Reported on the [AUDIO]
// serial line and in /api/status.
static uint32_t telem_deferred = 0;

uint32_t telemetry_deferred_count() { return telem_deferred; }

static void _telem_flush(bool force)
{
    if (telem_count == 0 || telem_queue == nullptr)
        return;
    if (!telem_enabled && !force)
        return;
    if (!sdcard)
    {
        if (!telem_warned_sd)
        {
            telem_warned_sd = true;
            LOG("[TELEM] SD absent — records held in RAM\n");
        }
        return;
    }
    if (!force)
    {
        if (_telem_busy())
        {
            telem_deferred++;
            return;
        }
        if ((int32_t)(millis() - telem_backoff_until) < 0)
            return;
    }

    if (_telem_write_all())
    {
        telem_fail_streak = 0;
        telem_last_flush_ms = millis();
        // Report drops once, after a successful flush, without going through
        // _telem_push() (which could drop again and recurse).
        if (telem_dropped > 0 && telem_count < TELEM_QUEUE_LEN)
        {
            TelemetryRecord &r = telem_queue[(telem_head + telem_count) % TELEM_QUEUE_LEN];
            r.up_s = millis() / 1000UL;
            r.epoch = log_clock_valid(time(nullptr)) ? time(nullptr) : 0;
            r.kind = TELEM_DROP;
            snprintf(r.kv, sizeof(r.kv), "n=%lu", (unsigned long)telem_dropped);
            telem_count++;
            telem_dropped = 0;
        }
    }
    else
    {
        if (telem_fail_streak < 255)
            telem_fail_streak++;
        if (telem_fail_streak >= TELEM_FAIL_LIMIT)
        {
            telem_fail_streak = 0;
            telem_backoff_until = millis() + TELEM_BACKOFF_MS;
            LOG("[TELEM] write failing — pausing 60 s\n");
        }
    }
}

static void _telem_budget_check()
{
    if (telem_budget_noted)
        return;
    uint32_t total = telem_footprint + telem_bytes_written;
    if (total < TELEM_BUDGET_KB * 1024UL)
        return;
    telem_budget_noted = true;
    char kv[48];
    snprintf(kv, sizeof(kv), "ev=budget,kb=%lu", (unsigned long)(total / 1024UL));
    telemetry_event(TELEM_LOGS, kv);
}

// ---------------------------------------------------------------------------
// Boot record
// ---------------------------------------------------------------------------

static void _telem_queue_boot(time_t now)
{
    char prev_iso[24];
    long down_s;
    _telem_prev_boot(now, prev_iso, sizeof(prev_iso), &down_s, &telem_prev_epoch);

    char kv[TELEM_KV_MAX];
    snprintf(kv, sizeof(kv),
             "reason=%s,build=%d,boot=%lu,src=%s,synced=%d,heap=%u,sd=%d,prev=%s,downtime=%ld,why=%s",
             _telem_reason_name(telem_reset_reason), FIRMWARE_BUILD,
             (unsigned long)telem_boot_count, clock_source_name(),
             clock_synced_now() ? 1 : 0,
             (unsigned)(ESP.getFreeHeap() / 1024), sdcard ? 1 : 0,
             prev_iso[0] ? prev_iso : "-", down_s,
             telem_boot_why[0] ? telem_boot_why : "-");
    _telem_push(TELEM_BOOT, kv, now);
}

static void _telem_queue_boot_undated()
{
    telem_prev_epoch = 0; // no date to compare against yet
    char kv[TELEM_KV_MAX];
    snprintf(kv, sizeof(kv),
             "reason=%s,build=%d,boot=%lu,src=none,synced=0,heap=%u,sd=%d,prev=-,downtime=-1,why=%s",
             _telem_reason_name(telem_reset_reason), FIRMWARE_BUILD,
             (unsigned long)telem_boot_count,
             (unsigned)(ESP.getFreeHeap() / 1024), sdcard ? 1 : 0,
             telem_boot_why[0] ? telem_boot_why : "-");
    _telem_push(TELEM_BOOT, kv, 0);
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void telemetry_boot_capture()
{
    telem_reset_reason = esp_reset_reason();
    // One NVS write per boot: the counter is what makes a crash loop visible.
    internal_storage.begin(TELEM_NVS_NS, false);
    telem_boot_count = internal_storage.getUInt("boots", 0) + 1;
    internal_storage.putUInt("boots", telem_boot_count);
    telem_enabled = internal_storage.getBool("enabled", false);
    internal_storage.end();

    // A console Power off writes this marker just before the latch drops. It
    // survives the USB backfeed reboot and labels that reset as intentional.
    internal_storage.begin("power", false);
    if (internal_storage.getBool("latch_off", false))
    {
        internal_storage.putBool("latch_off", false);
        snprintf(telem_boot_why, sizeof(telem_boot_why), "latch_off");
    }
    internal_storage.end();

    // Serial is the only place this is visible for a boot that dies before the SD
    // mount: a brownout at 0.9 s never reaches the log file, so the gap in the
    // counter (boot 7 -> boot 11 in the 2026-11-25 capture) is the only record of
    // those resets. Printing it makes each boot self-describing from the first
    // second.
    LOG("[TELEM] boot #%lu, reason=%s, logging %s\n",
        (unsigned long)telem_boot_count, _telem_reason_name(telem_reset_reason),
        telem_enabled ? "on" : "off");
    if (telem_boot_why[0])
        LOG("%s\n", "[TELEM] previous run ended by console Power off (latch) — intentional, not a fault");
}

void telemetry_begin()
{
    telem_ready = true;
    telem_last_flush_ms = millis();
    telem_had_time_at_boot = log_clock_valid(time(nullptr));

    if (!sdcard)
    {
        if (telem_enabled)
            LOG("[TELEM] enabled but no SD card — nothing will be written\n");
        return;
    }
    if (!SD_MMC.exists(TELEM_DIR))
        createDir(SD_MMC, TELEM_DIR);

    if (!telem_enabled)
        return;

    if (!_telem_alloc())
    {
        LOG("[TELEM] no RAM for the record queue — logging disabled\n");
        telem_enabled = false;
        return;
    }

    uint32_t files = 0, bytes = 0;
    _telem_measure(&files, &bytes, nullptr, 0);
    telem_footprint = bytes;

    // Queue the boot record here rather than in the first poll: a staged firmware
    // image is applied during setup(), and that path can queue FW events and
    // reboot before loop() ever runs — the file should still start with BOOT.
    time_t now = time(nullptr);
    if (sdcard && log_clock_valid(now))
    {
        _telem_queue_boot(now);
        telem_boot_pending = false;
    }

    // Card state at boot. A card that mounts but is nearly full is worth knowing
    // before the first write fails.
    if (sdcard)
    {
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=mount,ok=1,mb=%lu,free_mb=%lu",
                 (unsigned long)(SD_MMC.cardSize() / (1024ULL * 1024ULL)),
                 (unsigned long)((SD_MMC.totalBytes() - SD_MMC.usedBytes()) /
                                 (1024ULL * 1024ULL)));
        telemetry_event(TELEM_SD, kv);
    }

    if (bytes < 1024)
        LOG("[TELEM] enabled — %lu file(s), %lu B\n",
            (unsigned long)files, (unsigned long)bytes);
    else
        LOG("[TELEM] enabled — %lu file(s), %lu KB\n",
            (unsigned long)files, (unsigned long)(bytes / 1024UL));
}

// One-shot records that need a trustworthy clock: a panic/WDT reason with the
// heap it came back with, and a crash-loop verdict.
static void _telem_boot_extras(time_t now)
{
    if (telem_reset_reason == ESP_RST_PANIC || telem_reset_reason == ESP_RST_INT_WDT ||
        telem_reset_reason == ESP_RST_TASK_WDT || telem_reset_reason == ESP_RST_WDT)
    {
        char kv[80];
        snprintf(kv, sizeof(kv), "reason=%s,boot=%lu,min_heap=%u",
                 _telem_reason_name(telem_reset_reason),
                 (unsigned long)telem_boot_count,
                 (unsigned)(ESP.getMinFreeHeap() / 1024));
        telemetry_event(TELEM_PANIC, kv);
    }

    // Three boots inside a minute is a crash loop, not three reboots. The
    // counter deliberately survives a factory reset of the log files.
    internal_storage.begin(TELEM_NVS_NS, false);
    uint32_t last = internal_storage.getUInt("lastboot", 0);
    uint8_t fast = internal_storage.getUChar("fastboots", 0);
    if (last > 0 && now > (time_t)last && (now - (time_t)last) < 60)
        fast = (fast < 255) ? (uint8_t)(fast + 1) : fast;
    else
        fast = 0;
    internal_storage.putUInt("lastboot", (uint32_t)now);
    internal_storage.putUChar("fastboots", fast);
    internal_storage.end();

    if (fast >= 3)
    {
        char kv[48];
        snprintf(kv, sizeof(kv), "boots=%u,window_s=60", (unsigned)fast);
        telemetry_event(TELEM_CRASHLOOP, kv);
    }
}

void telemetry_poll()
{
    static uint32_t last_ms = 0;
    uint32_t now_ms = millis();

    // A loop pass that took seconds means the main task blocked. The hardware
    // task watchdog only fires at 180 s, so this is the early warning; 5 s is
    // above the worst legitimate stall (a flash/OTA write) and far below the
    // watchdog. The baseline resets after a sleep wake, where the gap is normal.
    if (telem_last_pass_ms != 0 && (now_ms - telem_last_pass_ms) > 5000UL && telem_enabled)
    {
        char kv[48];
        snprintf(kv, sizeof(kv), "stall_ms=%lu,heap=%u",
                 (unsigned long)(now_ms - telem_last_pass_ms),
                 (unsigned)(ESP.getFreeHeap() / 1024));
        telemetry_event(TELEM_WDT, kv);
    }
    telem_last_pass_ms = now_ms;

    if (now_ms - last_ms < 1000)
        return;
    last_ms = now_ms;

    if (!telem_ready || !telem_enabled)
        return;

    time_t now = time(nullptr);
    bool valid = log_clock_valid(now);

    if (valid && !telem_boot_extras_done)
    {
        telem_boot_extras_done = true;
        _telem_boot_extras(now);
    }

    // BOOT first, so it is the first line of the run in the file.
    bool boot_queued = false;
    if (telem_boot_pending)
    {
        if (valid && sdcard)
        {
            _telem_queue_boot(now);
            telem_boot_pending = false;
            boot_queued = true;
        }
        else if (sdcard && now_ms >= TELEM_UNDATED_AFTER_MS)
        {
            _telem_queue_boot_undated();
            telem_boot_pending = false;
            telem_boot_undated = true;
            boot_queued = true;
        }
        else if (!sdcard && !telem_warned_sd)
        {
            telem_warned_sd = true;
            LOG("[TELEM] SD absent — boot record held in RAM\n");
        }
    }
    // Write the boot record at once instead of on the next timer tick: the whole
    // point of this line is to survive the next reset.
    if (boot_queued)
        _telem_flush(false);

    // The first time a clock exists at all (skip when it was already valid at
    // boot: that value is the restored, stale one — the fix is the next line).
    if (!telem_had_time_at_boot && !telem_time_first && valid)
    {
        telem_time_first = true;
        long boot_down = _telem_boot_downtime();
        char kv[96];
        if (boot_down >= 0)
            snprintf(kv, sizeof(kv), "ev=first,src=%s,undated=%d,boot_downtime=%ld",
                     clock_source_name(), telem_boot_undated ? 1 : 0, boot_down);
        else
            snprintf(kv, sizeof(kv), "ev=first,src=%s,undated=%d",
                     clock_source_name(), telem_boot_undated ? 1 : 0);
        telemetry_event(TELEM_TIME, kv);
    }

    // The first live NTP fix of the run, even when a stale epoch existed at boot.
    // Two numbers travel with it:
    //   jumped        — the correction the fix applied (clock diagnostics)
    //   boot_downtime — the real gap since the previous run's last line, which
    //                   BOOT could not know when the restored epoch was stale
    if (!telem_time_sync && clock_synced_now())
    {
        telem_time_sync = true;
        long boot_down = _telem_boot_downtime();
        char kv[96];
        if (boot_down >= 0)
            snprintf(kv, sizeof(kv), "ev=sync,src=ntp,jumped=%ld,boot_downtime=%ld",
                     clock_last_sync_jump(), boot_down);
        else
            snprintf(kv, sizeof(kv), "ev=sync,src=ntp,jumped=%ld",
                     clock_last_sync_jump());
        telemetry_event(TELEM_TIME, kv);
    }

    // Battery every 2 minutes while the board is awake and working, plus one early
    // sample so a fresh file has a baseline. The sample itself is shared with
    // readings.h — one ADC path.
    //
    // While the radios are down the cadence stretches to 30 minutes: `millis()`
    // advances through light sleep, so the 2-minute rule was opening the card every
    // two minutes for the whole of a standby session — 15 writes in half an hour for
    // a discharge curve that moves by tens of mV. §7 says a session costs one SLEEP
    // record; this keeps that true.
    const uint32_t volt_every_ms = power_saving_standby_active() ? TELEM_VOLT_MS_SLEEP
                                                                : TELEM_VOLT_MS;
    if (!telem_volt_primed || now_ms - telem_last_volt_ms >= volt_every_ms)
    {
        telem_volt_primed = true;
        telem_last_volt_ms = now_ms;
        telemetry_note_volt(power_saving_standby_active());
    }

    // Hourly memory and thermal state: the board's most common failure mode is
    // memory, and a temperature trend is free from the on-die sensor.
    if (!telem_heap_primed || now_ms - telem_last_heap_ms >= 3600000UL)
    {
        telem_heap_primed = true;
        telem_last_heap_ms = now_ms;
        char kv[96];
        snprintf(kv, sizeof(kv), "free=%u,min=%u,max=%u,psram=%u",
                 (unsigned)(ESP.getFreeHeap() / 1024),
                 (unsigned)(ESP.getMinFreeHeap() / 1024),
                 (unsigned)(ESP.getMaxAllocHeap() / 1024),
                 (unsigned)(ESP.getFreePsram() / 1024));
        telemetry_event(TELEM_HEAP, kv);
        snprintf(kv, sizeof(kv), "temp_c=%d,cpu=%u",
                 (int)(temperatureRead() + 0.5f),
                 (unsigned)getCpuFrequencyMhz());
        telemetry_event(TELEM_ENV, kv);
    }

    if (telem_count >= 4 || (telem_count > 0 && now_ms - telem_last_flush_ms >= TELEM_FLUSH_MS))
        _telem_flush(false);

    // A track longer than the queue (48 x 2 min = 96 min) never reaches a track
    // boundary, so force a small batch every 10 min: one short append while the
    // decoder reads is cheaper than losing the head of a 2 h track to the ring.
    if (telem_count > 0 && _telem_busy() &&
        (int32_t)(now_ms - telem_backoff_until) >= 0 &&
        now_ms - telem_last_flush_ms >= TELEM_PLAYBACK_FLUSH_MS)
        _telem_flush(true);

    _telem_budget_check();
}

// Forces the queue onto the card. For events that precede a state the board
// cannot come back from: mode switch, firmware update, light sleep.
void telemetry_flush_now()
{
    _telem_flush(true);
}

// One battery record plus a forced flush, taken at a track boundary.
//
// This is the only instant in a playback session where the SD bus is free: the
// decoder has read the current file to its end and the next connecttoFS() has
// not opened anything yet. The I2S DMA still holds ~85 ms of audio (8 x 512 at
// 48 kHz), so the append lands in the gap that already exists between tracks
// rather than cutting into one.
//
// Called from the eof seam in wifi_portal.h, before the track advances, and from
// audio_stop_all() so a user stop does not lose the tail either. Without it a
// playback session is invisible to the log for as long as it lasts: _telem_busy()
// defers every ordinary flush while the decoder runs.
void telemetry_note_track_end()
{
    // The gauge wants the boundary sample even when logging is off: it is the
    // best frequent class in a playback session.
    adc_sample_battery();
    battery_gauge_note(battery_gauge_cell_mv(), BATT_SAMPLE_BOUNDARY);

    if (!telem_ready || !telem_enabled || telem_queue == nullptr)
        return;
    _telem_volt_event(adcVoltage, true);
    _telem_flush(true);
}

void telemetry_note_sleep_gap()
{
    telem_last_pass_ms = 0;
}

void telemetry_note_wake(uint32_t slept_s, const char *cause, uint32_t cycles)
{
    if (!telem_ready || !telem_enabled || telem_queue == nullptr)
        return;

    // The loop was not running during the sleep: that gap is not a stall.
    telem_last_pass_ms = 0;

    // Light sleep is documented as a risk for the SD state, so probe the folder
    // instead of trusting the mount flag that was set before the sleep.
    bool sd_ok = sdcard && SD_MMC.exists(TELEM_DIR);

    char kv[96];
    snprintf(kv, sizeof(kv), "cause=%s,slept_s=%lu,cycles=%lu,heap=%u,sd=%d",
             cause != nullptr ? cause : "?",
             (unsigned long)slept_s, (unsigned long)cycles,
             (unsigned)(ESP.getFreeHeap() / 1024), sd_ok ? 1 : 0);
    _telem_push(TELEM_WAKE, kv, time(nullptr));
    _telem_flush(true);
}

// ---------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------

bool telemetry_is_enabled()
{
    return telem_enabled;
}

static void _telem_save_flag(bool on)
{
    internal_storage.begin(TELEM_NVS_NS, false);
    internal_storage.putBool("enabled", on);
    internal_storage.end();
}

void telemetry_set_enabled(bool on)
{
    if (!telem_ready || on == telem_enabled)
        return;

    if (on)
    {
        if (!_telem_alloc())
        {
            LOG("[TELEM] no RAM for the record queue\n");
            return;
        }
        telem_enabled = true;
        _telem_save_flag(true);
        telem_bytes_written = 0;
        telem_budget_noted = false;
        uint32_t files = 0, bytes = 0;
        _telem_measure(&files, &bytes, nullptr, 0);
        telem_footprint = bytes;

        // Signals that were already true before the user opted in are not
        // re-reported as if they had just happened. Without this, enabling after
        // an NTP fix wrote a TIME,ev=sync line stamped "now" for a fix that
        // happened minutes earlier (seen on hardware).
        time_t now = time(nullptr);
        if (log_clock_valid(now))
            telem_time_first = true;
        if (clock_synced_now())
            telem_time_sync = true;

        // BOOT before ENABLED: the previous run's last line is still the tail of
        // the file, so prev=/downtime= are real. Writing ENABLED first made the
        // boot record point at the ENABLED line (or lose prev entirely).
        //
        // Also rewrite it when today's file does not exist — first enable, or
        // right after Erase logs — so a fresh file still begins with BOOT. Its
        // `up=` is large in that case, which is honest: the run began earlier.
        bool today_exists = false;
        if (sdcard && log_clock_valid(now))
        {
            char date[16], path[64];
            _telem_date(now, date, sizeof(date));
            snprintf(path, sizeof(path), TELEM_DIR "/%s.txt", date);
            today_exists = SD_MMC.exists(path);
        }
        if (sdcard && log_clock_valid(now) && (telem_boot_pending || !today_exists))
        {
            _telem_queue_boot(now);
            telem_boot_pending = false;
        }

        _telem_push(TELEM_ENABLED, "ev=on,src=console", now);
        _telem_flush(true);
        if (bytes < 1024)
            LOG("[TELEM] logging enabled — %lu file(s), %lu B\n",
                (unsigned long)files, (unsigned long)bytes);
        else
            LOG("[TELEM] logging enabled — %lu file(s), %lu KB\n",
                (unsigned long)files, (unsigned long)(bytes / 1024UL));
    }
    else
    {
        _telem_push(TELEM_DISABLED, "ev=off,src=console", time(nullptr));
        _telem_flush(true);
        telem_enabled = false;
        _telem_save_flag(false);
        _telem_free();
        LOG("[TELEM] logging disabled\n");
    }
}

String telemetry_status_json()
{
    uint32_t files = 0, bytes = 0;
    char oldest[12] = "";
    _telem_measure(&files, &bytes, oldest, sizeof(oldest));

    uint32_t free_kb = 0;
    if (sdcard)
        free_kb = (uint32_t)((SD_MMC.totalBytes() - SD_MMC.usedBytes()) / 1024ULL);

    String json;
    json.reserve(160);
    json += "{\"enabled\":";
    json += telem_enabled ? "true" : "false";
    json += ",\"files\":";
    json += String((unsigned long)files);
    json += ",\"bytes\":";
    json += String((unsigned long)bytes);
    json += ",\"kb\":";
    json += String((unsigned long)(bytes / 1024UL));
    json += ",\"oldest\":\"";
    json += oldest;
    json += "\",\"free_kb\":";
    json += String((unsigned long)free_kb);
    json += "}";
    return json;
}

uint32_t telemetry_erase_all()
{
    if (!sdcard)
        return 0;

    String names[32];
    int n = 0;
    File dir = SD_MMC.open(TELEM_DIR);
    if (dir && dir.isDirectory())
    {
        File entry = dir.openNextFile();
        while (entry && n < 32)
        {
            if (!entry.isDirectory())
            {
                String name = String(entry.name());
                int slash = name.lastIndexOf('/');
                if (slash >= 0)
                    name = name.substring(slash + 1);
                if (name.endsWith(".txt"))
                    names[n++] = name;
            }
            entry.close();
            entry = dir.openNextFile();
        }
    }
    if (dir)
        dir.close();

    uint32_t freed = 0;
    for (int i = 0; i < n; i++)
    {
        char path[64];
        snprintf(path, sizeof(path), TELEM_DIR "/%s", names[i].c_str());
        File f = SD_MMC.open(path, FILE_READ);
        if (f)
        {
            freed += (uint32_t)f.size();
            f.close();
        }
        SD_MMC.remove(path);
    }

    telem_footprint = 0;
    telem_bytes_written = 0;
    telem_budget_noted = false;
    LOG("[TELEM] erased %d file(s), %lu KB\n", n, (unsigned long)(freed / 1024UL));
    return freed;
}

#endif // ECHOES_TELEMETRY

#endif // SERVICE_TELEMETRY
