#if !defined(SERVICE_LOG_SERIAL)
#define SERVICE_LOG_SERIAL

//? ------------------------------------------------------------------------------------------
//*! Serial log layer — every line carries a time, once.
//*!
//*  Output shape:
//*      [12:34:56.789] [POWER] light sleep (idle 1800 s), heap 118 KB
//*      [+000012.345] [SD] SETUP STARTED!          <- clock not valid yet
//*!
//*  WHY UPTIME INSTEAD OF "--:--:--"
//*  Between power-on and the first valid time there is no wall clock at all
//*  (clock_begin() has not restored the NVS epoch yet, and in Bluetooth mode NTP
//*  never runs). A bare "--:--:--" reads as a broken clock; "+000012.345" says
//*  "12.345 s after boot, before any time source", and keeps early lines
//*  orderable. The uptime is millis()-based, so it pauses across light sleep —
//*  that is the point: it is not a time source, it is a position in this run.
//*!
//*  WHY A FRESH FORMAT PER LINE, NO SHARED PREFIX CACHE
//*  Three contexts log: loop(), the audio/A2DP callbacks and the WiFi/HTTP
//*  task. A cached prefix would need a lock to stay un-torn, and the log rate is
//*  ~1 line/s in normal use — localtime_r() + one snprintf is a few microseconds
//*  and cannot produce a half-written stamp. The expensive part is the timestamp
//*  FORMAT, not the call: see the next note.
//*!
//*  WHY snprintf AND NEVER strftime
//*  wifi_portal.h's _clock_json() documents it: newlib's __strftime is ~2.8 KB
//*  of IRAM and the 8 MB build links past the IRAM limit with it. The three
//*  fixed layouts here (HH:MM:SS, mmm, uptime) do not need a locale formatter.
//*!
//*  ONE write() PER LINE
//*  The whole line is built in a stack buffer and handed to the UART in a single
//*  write, which the driver locks internally. A line from the audio task can
//*  therefore never be cut in half by a line from loop().
//*!
//*  MACROS
//*      LOG(fmt, ...)          timestamp only; the tag stays inline in fmt
//*                             ("[POWER] ...") — used by the bulk sweep, so the
//*                             existing text is reused verbatim.
//*      logf(tag, fmt, ...)    timestamp + [tag] for new code.
//*      logln(tag, msg)        same, for a finished string.
//*      log_raw(...)           NO timestamp: \r progress lines and byte dumps,
//*                             where a prefix would corrupt the output.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

#include <stdarg.h>
#include <sys/time.h>

// 2020-01-01T00:00:00Z. Same rule as services/wifi_portal.h's _clock_epoch_valid():
// anything earlier is the unset RTC (or a bad manual value), never real time.
#define LOG_EPOCH_MIN 1577836800L

// Message body. The longest existing lines are ~150 chars ([AUDIO] with a path);
// 192 leaves room for a tag and a 32-bit value. Lines longer than this are
// truncated on purpose — a log line is meant to be read, not parsed back.
#define LOG_MSG_MAX 192
#define LOG_LINE_MAX (LOG_MSG_MAX + 48)

static bool log_clock_valid(time_t t)
{
    return t > (time_t)LOG_EPOCH_MIN;
}

// Formats "[12:34:56.789] " or "[+000012.345] " into the caller's buffer.
static void log_stamp(char *out, size_t out_size)
{
    // One clock for the whole stamp. time() for the seconds plus millis() for the
    // milliseconds lets the two disagree at a second boundary, which shows up in
    // the field as a line that goes backwards (23.824 followed by 23.044, seen on
    // hardware). gettimeofday() supplies both halves from the same source.
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    if (log_clock_valid(tv.tv_sec))
    {
        struct tm t;
        localtime_r(&tv.tv_sec, &t);
        // snprintf, not strftime: see the IRAM note above.
        snprintf(out, out_size, "[%02d:%02d:%02d.%03lu] ",
                 t.tm_hour, t.tm_min, t.tm_sec,
                 (unsigned long)(tv.tv_usec / 1000));
    }
    else
    {
        snprintf(out, out_size, "[+%06lu.%03lu] ",
                 (unsigned long)(millis() / 1000UL),
                 (unsigned long)(millis() % 1000UL));
    }
}

static void log_emit(const char *tag, const char *fmt, va_list ap)
{
    char msg[LOG_MSG_MAX];
    int n = vsnprintf(msg, sizeof(msg), fmt, ap);
    if (n < 0)
        return;

    // A message that starts with blank lines ("\n\n----") means those newlines
    // are layout, not text. Flush them raw so the timestamp does not end up on a
    // line of its own.
    size_t start = 0;
    while (msg[start] == '\n' || msg[start] == '\r')
        Serial.write((uint8_t)msg[start++]);

    char stamp[24];
    log_stamp(stamp, sizeof(stamp));

    char line[LOG_LINE_MAX];
    int len;
    if (tag != nullptr)
        len = snprintf(line, sizeof(line), "%s[%s] %s", stamp, tag, msg + start);
    else
        len = snprintf(line, sizeof(line), "%s%s", stamp, msg + start);
    if (len <= 0)
        return;
    if (len >= (int)sizeof(line))
        len = (int)sizeof(line) - 1; // snprintf truncated; keep what fits

    // Finish the line. Existing formats sometimes end in "\n", sometimes in
    // "\n\r"; either counts as a finished line. A truncated line still gets
    // terminated, so the next message cannot start mid-line.
    char last = line[len - 1];
    if (last != '\n' && last != '\r')
    {
        if (len < (int)sizeof(line) - 1)
            line[len++] = '\n';
        else
            line[len - 1] = '\n';
    }

    Serial.write((const uint8_t *)line, (size_t)len);
}

static void log_writef(const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

static void log_writef(const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_emit(tag, fmt, ap);
    va_end(ap);
}

// Opens the port. Kept here so call sites never touch Serial.begin() and the
// baud rate lives in one place.
void log_begin(unsigned long baud = 115200)
{
    // Set the timezone before the first line. clock_begin() sets it too, but it
    // runs after ~10 lines; without TZ, localtime_r() reports UTC, so those lines
    // disagree with everything after the restore by the UTC offset (observed:
    // 01:10:01 on the lines before [CLOCK], 22:10:01 after it).
    setenv("TZ", ECHOES_TZ, 1);
    tzset();
    Serial.begin(baud);
}

// Timestamp only — the tag, when there is one, is already inside the format
// string. This is the form the bulk sweep produces.
#define LOG(fmt, ...) log_writef(nullptr, fmt, ##__VA_ARGS__)

// Timestamp + [tag] — for new lines that would otherwise repeat the tag.
#define logf(tag, fmt, ...) log_writef(tag, fmt, ##__VA_ARGS__)

// Same, for a finished string. Pass `s.c_str()` for a String.
#define logln(tag, msg) log_writef(tag, "%s", msg)

// No prefix: stderr-style \r progress and raw byte dumps, where a timestamp would
// corrupt the output.
#define log_raw(...) Serial.printf(__VA_ARGS__)

#endif // SERVICE_LOG_SERIAL
