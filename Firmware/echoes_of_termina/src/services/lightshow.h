#if !defined(SERVICE_LIGHTSHOW)
#define SERVICE_LIGHTSHOW

//? ------------------------------------------------------------------------------------------
//*! Echoes lightshow engine — plays .echoes files synced to the audio playhead.
//*
//*  File format (one command per line), matching the Echoes editor
//*  (Executable/echoes/core/script_engine.py):
//*    M:SS[.mmm]  SET  R G B                  LED-SPEC
//*    M:SS[.mmm]  RAMP DURATION R0 G0 B0 R1 G1 B1  LED-SPEC
//*    M:SS[.mmm]  FADE R G B PERCENT           LED-SPEC
//*
//*  LED-SPEC: single "5", range "1-5", list "1,3,5", or wildcard "*".
//*
//*  TIME ORDER IS PART OF THE FORMAT: timestamps must be globally
//*  non-decreasing over the whole file. The editor merges its tracks on export,
//*  so a multi-track project arrives here already interleaved. Track headers
//*  ([Name]) and metadata (# @key value) lines are skipped, and only survive as
//*  comments for readability.
//*
//*  Why that matters: the parser streams a single cursor through the file and
//*  fires every command whose timestamp has passed. A legacy per-track file
//*  stores one whole track per block, so once the first block is exhausted
//*  every remaining command looks "due" and thousands of them fire at once.
//*  load_lightshow() validates the file up front and refuses an unsorted one.
//*
//*  Memory: commands are STREAMED from the SD card as the playhead advances
//*  (the ESP32 has too little RAM to hold a full show alongside the audio
//*  decoder + WiFi). Only one command lives in RAM at a time.
//*
//*  Timing: the engine follows an EXTERNAL playhead fed by the audio player
//*  (lightshow_set_playhead_ms) so the show stays locked to the song — pause
//*  freezes it, stop clears it, seeks re-sync it.
//*
//*  Frame rate: from a duty BUDGET, so it falls as the strip grows — 60 fps at 28
//*  LEDs, ~18 fps at 144, ~13 fps at 200 — with 60 fps as the ceiling. Driving the
//*  strip costs ~29 us per LED and Adafruit's ESP32 path blocks for the whole RMT
//*  transfer, so the strip's share of the loop is fps x cost. It is that share, not
//*  the frame period, that competes with the decoder; a 12-LED unit at 200 fps took
//*  4.3% out of the audio. See lightshow_frame_period_ms(). FADEs decay by REAL
//*  elapsed time, so how fast a fade fades does not depend on the rate.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"
#include <errno.h>

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------

// Frame rate: a duty BUDGET, not a fixed period and not a fixed fps.
//
// A WS2812 frame costs 24 bits x 1.2 us = 28.8 us per LED plus ~0.34 ms of fixed
// overhead, and Adafruit's ESP32 path blocks for the whole RMT transfer. So the
// share of the loop the strip takes is
//
//     duty = fps x (0.34 + 0.0288 x LEDs) ms
//
// and it is the DUTY, not the frame period, that competes with the decoder. This
// file used to derive the period from a 2.5x margin on the transfer time, which
// on a 12-LED unit allowed 200 fps: 13.7% of the loop, of which 4.3% came out of
// the audio as DMA underrun. Measured 2026-12-02 on the same 256 kbps track, read
// from the [AUDIO] probe (file bytes per 10 s against the 32 000 B/s the bitrate
// implies):
//
//   FFT animation at 200 fps   file advanced 5 826 816 B in 190.2 s = 95.7%
//   FFT animation off           file advanced 3 843 072 B in 120.1 s = 100.0%
//   FFT animation at 30 fps     file advanced 4 803 840 B in 150.1 s = 100.0%
//
// 100.0% with a 30 fps animation (2.1% duty) on the same file, same page: the
// strip had been the whole deficit. From the 200 fps point and the 95.7% it gave,
// the loop has roughly 13% of spare time on this board at 256 kbps; a 320 kbps
// track costs a few points more, so the budget below is 8%, which keeps a margin
// for the heavier files. Everything above that budget comes out of the audio.
//
// The consequence is the rate varying with the strip: a 28-LED mask gets the 60
// fps ceiling, a 144-LED strip gets ~18 fps, a 200-LED strip ~13 fps. That is the
// deliberate trade (owner, 2026-12-02): audio is the product, the strip is the
// decoration, and the rate is allowed to fall before the sound does. Both knobs
// are build flags so a bench strip can be walked up until the [AUDIO] `file` rate
// stops reading 100% (see LIGHTSHOW_STRIP_DUTY_PCT and LIGHTSHOW_MAX_FPS).
//
// FADEs decay by REAL elapsed time, RAMPs interpolate off the playhead and the
// envelope uses dt, so a lower rate costs smoothness only, never timing.
#define LIGHTSHOW_LED_US 28.8f
#define LIGHTSHOW_SHOW_OVERHEAD_MS 0.34f

// Share of the loop the strip may hold, transfer only (analysis is a fraction of
// it at these rates: ~0.2 ms per FFT frame).
#ifndef LIGHTSHOW_STRIP_DUTY_PCT
#define LIGHTSHOW_STRIP_DUTY_PCT 8
#endif

// Ceiling on the refresh rate, whatever the strip length. 60 fps is the target for
// the short strips; the budget above is what binds on a long one.
#ifndef LIGHTSHOW_MAX_FPS
#define LIGHTSHOW_MAX_FPS 60
#endif

// Transfer time of one frame for *leds* (ms).
static inline float _lightshow_frame_cost_ms(uint16_t leds)
{
    return LIGHTSHOW_SHOW_OVERHEAD_MS + LIGHTSHOW_LED_US * (float)leds / 1000.0f;
}

// Not static: services/ui_feedback.h is included above this file (the renderers
// yield to the overlay, so the overlay has to be declared first) and paces its own
// frames with this. Same translation unit, so this is the only caller-facing change.
uint16_t lightshow_frame_period_ms()
{
    // The slowest of the two limits: the budget (which binds on a long strip) and
    // the rate ceiling (which binds on a short one).
    float budget_ms = _lightshow_frame_cost_ms(majora_led_count) *
                      100.0f / (float)LIGHTSHOW_STRIP_DUTY_PCT;
    float ceiling_ms = 1000.0f / (float)LIGHTSHOW_MAX_FPS;
    float period = (budget_ms > ceiling_ms) ? budget_ms : ceiling_ms;
    return (uint16_t)(period + 0.5f);
}

// The duty the current strip actually spends, in tenths of a percent (41 = 4.1%).
// Reported at boot so a bench strip's chosen rate explains itself in the log.
uint16_t lightshow_frame_duty_x10()
{
    float cost_ms = _lightshow_frame_cost_ms(majora_led_count);
    float period_ms = (float)lightshow_frame_period_ms();
    if (period_ms <= 0.0f)
        return 0;
    return (uint16_t)(cost_ms * 1000.0f / period_ms + 0.5f);
}

// A stall longer than this is not a frame; decaying by the full gap would nuke
// every fade at once. Seeks are handled separately by the playhead re-sync.
#define LIGHTSHOW_MAX_FRAME_DT_S 0.5f

// How far the playhead must move BACKWARDS before it counts as a seek (see
// lightshow_set_playhead_ms). Only backward moves are seeks: a forward move is
// what the streaming cursor catches up on, and re-syncing it instead is what
// turned a single slow pass into a permanent stall (field log 2026-12-02).
//
// The value is the playhead's own resolution. getAudioCurrentTime() reports
// whole seconds and _audio_position_ms() adds at most one second of
// interpolation, so two consecutive readings may differ by up to a second with
// no seek involved.
#define LIGHTSHOW_SEEK_BACK_MS 1000

#define MAX_ADDR_PER_INSTR 8     // explicit addresses per line (wildcard uses the all flag)
#define LIGHTSHOW_LINE_LEN 160   // max parsed line length (long lines are refused)
// How far a timestamp may go backwards before the file counts as unsorted.
// The export is an exact merge, so this only absorbs hand-edited jitter; the
// legacy per-track layout breaks order by whole tracks (seconds), not by ms.
#define LIGHTSHOW_BACKSTEP_TOLERANCE_MS 1000

#define INSTR_SET 0
#define INSTR_FADE 1
#define INSTR_RAMP 2

// ---------------------------------------------------------------------------
// Data structures
// ---------------------------------------------------------------------------

typedef struct
{
    uint32_t time_ms;                 // absolute playback time in ms
    uint8_t type;                     // INSTR_SET / INSTR_FADE / INSTR_RAMP
    uint8_t r, g, b;                  // SET / FADE target colour
    uint8_t fade;                     // FADE decay % per second
    uint8_t r0, g0, b0, r1, g1, b1;   // RAMP start / end colours
    uint32_t dur_ms;                  // RAMP duration
    bool all;                         // wildcard: apply to every LED
    uint8_t addr[MAX_ADDR_PER_INSTR]; // 0-indexed LED addresses
    uint8_t addr_count;
} lightshow_instr_t;

typedef struct
{
    float red = 0.0f, green = 0.0f, blue = 0.0f;
    // Per-SECOND colour retention (1.0 = no decay, used by SET and RAMP). The
    // per-frame decay factor is derived from this and the real elapsed time in
    // run_lightshow(). Storing a per-frame factor here instead — as this used to —
    // ties every FADE's speed to the frame period, which is now strip-dependent.
    float retention = 1.0f;
    bool  ramp_active = false;
    float ramp_r0 = 0.0f, ramp_g0 = 0.0f, ramp_b0 = 0.0f;
    float ramp_r1 = 0.0f, ramp_g1 = 0.0f, ramp_b1 = 0.0f;
    uint32_t ramp_start_ms = 0, ramp_end_ms = 0;
} wellerman_pixel_t;

// ---------------------------------------------------------------------------
// State (file-scoped)
// ---------------------------------------------------------------------------

static File show_file;                     // open .echoes file (streamed)
static lightshow_instr_t show_next;        // the next not-yet-fired command
static bool show_has_next = false;
static uint32_t show_fired_count = 0;      // commands fired so far (diagnostics)
static uint16_t show_current_index = 0;    // placeholder kept for API symmetry
static uint32_t show_playhead_ms = 0;
static uint32_t show_last_pos_ms = 0;
static bool show_playing = false;
// Timestamp of the last rendered frame. File-scope (not function-static) so that
// lightshow_play() can anchor it: otherwise the first frame of a new show would
// measure its dt from the PREVIOUS show's last frame — clamped to the 0.5 s
// ceiling, which would over-decay a FADE fired on that very first frame.
static uint32_t show_last_frame_ms = 0;
// Per-LED working buffer, allocated LAZILY by lightshow_play() and released by
// lightshow_stop().
//
// Sized by majora_led_count, not MAJORA_MAX_LEDS: at 52 B per LED the maximum
// was ~10.4 KB, while a 12-LED mask needs 624 B and the 28-LED product 1.5 KB.
// That is most of the difference between "a show fits with Wi-Fi up" and "the
// radio has to be dropped". It is still not a static array: a .echoes show can
// only run when the SD player is up, so in Bluetooth mode — where the reactive
// animations need the RAM — it must not be resident.
static wellerman_pixel_t *w_pixels = nullptr;
static uint16_t w_pixels_count = 0; // LEDs the buffer was sized for

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

// Chunk buffer for the line reader.
//
// The first version of this function asked show_file.available() and
// show_file.read() once per BYTE. In this core both are whole-stack calls:
// available() is `size() - position()`, and position() is an lseek through the
// VFS into FATFS, while read() enters the same stack for one byte. Per-byte cost
// is therefore a per-byte round trip, and the cost of walking a show is linear
// in a way that is invisible at 3.4 MB/s and brutal once the filesystem is busy
// or slow: the 2026-12-02 field log spends 1.7 s between "Attaching" and
// "Streaming" on a show that parses to zero commands, and the same walk inside
// _lightshow_resync() costs 4.5 s at t=180 s of a song (with the decoder waiting
// for the SD lock). The MP3 does not have this problem because the library reads
// it in 16 KB chunks.
//
// One 256-byte read per chunk removes the per-byte overhead: the same walk is a
// couple of milliseconds, and the decoder never notices a seek.
//
// The buffer is invalidated on every seek/re-open (they are all "go to byte 0"
// today, but _lightshow_buf_reset() is separate so a future seek can use it).
static uint8_t show_read_chunk[256];
static size_t show_read_len = 0;
static size_t show_read_pos = 0;
static bool show_line_truncated = false;

static void _lightshow_buf_reset()
{
    show_read_len = 0;
    show_read_pos = 0;
}

static void _lightshow_seek0()
{
    show_file.seek(0);
    _lightshow_buf_reset();
}

// Reads one text line (no trailing CR/LF) into *buf* without heap allocation.
// Returns true if any byte was consumed (a final line without a newline is
// returned once, then the next call reports end of file).
static bool _lightshow_read_line(char *buf, size_t buflen)
{
    size_t i = 0;
    bool any = false;
    show_line_truncated = false;
    for (;;)
    {
        if (show_read_pos >= show_read_len)
        {
            size_t n = show_file.read(show_read_chunk, sizeof(show_read_chunk));
            // 0 is end of file. A closed/invalid File returns (size_t)-1 from
            // FS::File::read(), which the size check catches instead of setting
            // show_read_len to a huge value.
            if (n == 0 || n > sizeof(show_read_chunk))
                break;
            show_read_len = n;
            show_read_pos = 0;
        }
        any = true;
        char c = (char)show_read_chunk[show_read_pos++];
        if (c == '\n')
            break;
        // Over-long lines are still consumed to the newline, but they are
        // refused by the parser instead of being silently truncated.
        if (c != '\r')
        {
            if (i + 1 < buflen)
                buf[i++] = c;
            else
                show_line_truncated = true;
        }
    }
    buf[i] = '\0';
    return any;
}

static bool _lightshow_parse_long(const char *s, long min, long max, long &out)
{
    if (s == nullptr || *s == '\0')
        return false;
    char *end = nullptr;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v < min || v > max)
        return false;
    out = v;
    return true;
}

// Parses "M:SS[.mmm]" into milliseconds, requiring the whole token.
static bool _lightshow_parse_time_ms(const char *s, uint32_t &out)
{
    if (s == nullptr)
        return false;
    char *end = nullptr;
    errno = 0;
    unsigned long min = strtoul(s, &end, 10);
    if (end == s || *end != ':' || errno == ERANGE || min > 1000000UL)
        return false;
    const char *sec_start = end + 1;
    errno = 0;
    unsigned long sec = strtoul(sec_start, &end, 10);
    if (end == sec_start || errno == ERANGE || sec > 59)
        return false;
    unsigned long ms = 0;
    if (*end == '.')
    {
        const char *ms_start = end + 1;
        errno = 0;
        ms = strtoul(ms_start, &end, 10);
        if (end == ms_start || errno == ERANGE)
            return false;
        // Normalise to exactly 3 digits (milliseconds)
        size_t digits = (size_t)(end - ms_start);
        while (digits < 3)
        {
            ms *= 10;
            digits++;
        }
        while (digits > 3)
        {
            ms /= 10;
            digits--;
        }
    }
    if (*end != '\0')
        return false;
    const uint64_t total = (uint64_t)min * 60000ULL + (uint64_t)sec * 1000ULL + ms;
    if (total > 0xFFFFFFFFULL)
        return false;
    out = (uint32_t)total;
    return true;
}

// Parses an LED-SPEC token into 0-indexed addresses; returns the count.
// Supports comma-separated values ("3,12"), inclusive dash ranges ("7-8"),
// mixed forms ("3,7-9,12") and the wildcard "*" (sets out->all).
//
// Addresses beyond the configured strip length are dropped rather than clamped: a
// show authored for a 200-LED strip played on a 28-LED one simply does not reach
// the missing LEDs. The wildcard is the case that must NOT be filtered here — it
// is expanded against majora_led_count at apply time, so "*" always covers exactly
// the strip that is attached.
static bool _lightshow_parse_addrs(const char *addr_str, lightshow_instr_t *out)
{
    out->all = false;
    out->addr_count = 0;
    if (strcmp(addr_str, "*") == 0)
    {
        out->all = true;
        return true;
    }

    uint8_t count = 0;
    char buf[64];
    if (strlen(addr_str) >= sizeof(buf))
        return false;
    strncpy(buf, addr_str, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    char *tok = strtok(buf, ",");
    while (tok)
    {
        char *dash = strchr(tok, '-');
        if (dash)
        {
            // Range notation: "7-8" -> physical LEDs 7 through 8 (1-indexed)
            *dash = '\0';
            long first = 0, last = 0;
            if (!_lightshow_parse_long(tok, 0, 1000000000L, first) ||
                !_lightshow_parse_long(dash + 1, 0, 1000000000L, last))
                return false;
            if (first > last)
            {
                long tmp = first;
                first = last;
                last = tmp;
            }
            const long max_addr = (long)majora_led_count;
            if (first < 1)
                first = 1;
            if (last > max_addr)
                last = max_addr;
            for (long i = first; i <= last && count < MAX_ADDR_PER_INSTR; i++)
            {
                out->addr[count++] = (uint8_t)(i - 1);
            }
        }
        else
        {
            long addr = 0;
            if (!_lightshow_parse_long(tok, 0, 1000000000L, addr))
                return false;
            addr--;
            if (addr >= 0 && addr < (long)majora_led_count && count < MAX_ADDR_PER_INSTR)
                out->addr[count++] = (uint8_t)addr;
        }
        tok = strtok(NULL, ",");
    }
    out->addr_count = count;
    return count > 0;
}

// Parses a single text line into a lightshow_instr_t.
// Returns true if the line is a valid command.
static bool _lightshow_parse_line(const char *line, lightshow_instr_t *out)
{
    if (show_line_truncated)
        return false;
    char buf[LIGHTSHOW_LINE_LEN];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    // Skip blank lines, comments and track-section headers
    const char *p = buf;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '\0' || *p == '#' || *p == '/' || *p == '-' || *p == '<' ||
        *p == '*' || *p == '[')
        return false;

    char work[LIGHTSHOW_LINE_LEN];
    strncpy(work, p, sizeof(work) - 1);
    work[sizeof(work) - 1] = '\0';

    char *time_tok = strtok(work, " \t");
    if (!time_tok)
        return false;
    char *type_tok = strtok(NULL, " \t");
    if (!type_tok)
        return false;

    if (strcmp(type_tok, "SET") == 0)
        out->type = INSTR_SET;
    else if (strcmp(type_tok, "FADE") == 0)
        out->type = INSTR_FADE;
    else if (strcmp(type_tok, "RAMP") == 0)
        out->type = INSTR_RAMP;
    else
        return false;

    if (out->type == INSTR_RAMP)
    {
        // RAMP DURATION R0 G0 B0 R1 G1 B1 LED-SPEC
        char *dur_tok = strtok(NULL, " \t");
        char *r0 = strtok(NULL, " \t");
        char *g0 = strtok(NULL, " \t");
        char *b0 = strtok(NULL, " \t");
        char *r1 = strtok(NULL, " \t");
        char *g1 = strtok(NULL, " \t");
        char *b1 = strtok(NULL, " \t");
        char *addr_tok = strtok(NULL, " \t");
        if (!dur_tok || !r0 || !g0 || !b0 || !r1 || !g1 || !b1 || !addr_tok)
            return false;
        if (!_lightshow_parse_time_ms(dur_tok, out->dur_ms))
            return false;
        long v0 = 0, v1 = 0, v2 = 0;
        if (!_lightshow_parse_long(r0, 0, 255, v0) ||
            !_lightshow_parse_long(g0, 0, 255, v1) ||
            !_lightshow_parse_long(b0, 0, 255, v2))
            return false;
        out->r0 = (uint8_t)v0;
        out->g0 = (uint8_t)v1;
        out->b0 = (uint8_t)v2;
        if (!_lightshow_parse_long(r1, 0, 255, v0) ||
            !_lightshow_parse_long(g1, 0, 255, v1) ||
            !_lightshow_parse_long(b1, 0, 255, v2))
            return false;
        out->r1 = (uint8_t)v0;
        out->g1 = (uint8_t)v1;
        out->b1 = (uint8_t)v2;
        out->r = out->r0;
        out->g = out->g0;
        out->b = out->b0;
        if (!_lightshow_parse_addrs(addr_tok, out))
            return false;
    }
    else
    {
        // SET R G B LED-SPEC   /   FADE R G B PERCENT LED-SPEC
        char *r_tok = strtok(NULL, " \t");
        char *g_tok = strtok(NULL, " \t");
        char *b_tok = strtok(NULL, " \t");
        if (!r_tok || !g_tok || !b_tok)
            return false;
        long rv = 0, gv = 0, bv = 0;
        if (!_lightshow_parse_long(r_tok, 0, 255, rv) ||
            !_lightshow_parse_long(g_tok, 0, 255, gv) ||
            !_lightshow_parse_long(b_tok, 0, 255, bv))
            return false;
        out->r = (uint8_t)rv;
        out->g = (uint8_t)gv;
        out->b = (uint8_t)bv;

        char *next_tok = strtok(NULL, " \t");
        if (!next_tok)
            return false;
        if (out->type == INSTR_FADE)
        {
            long fade = 0;
            if (!_lightshow_parse_long(next_tok, 0, 99, fade))
                return false;
            out->fade = (uint8_t)fade;
            next_tok = strtok(NULL, " \t");
            if (!next_tok)
                return false;
        }
        else
        {
            out->fade = 0;
        }
        if (!_lightshow_parse_addrs(next_tok, out))
            return false;
    }

    return _lightshow_parse_time_ms(time_tok, out->time_ms);
}

// Reads ahead to the next valid command; stores it in show_next.
static void _lightshow_advance()
{
    char line[LIGHTSHOW_LINE_LEN];
    while (_lightshow_read_line(line, sizeof(line)))
    {
        if (_lightshow_parse_line(line, &show_next))
        {
            show_has_next = true;
            return;
        }
    }
    show_has_next = false;
}

// Rewinds the stream and primes show_next with the first command.
static void _lightshow_rewind()
{
    _lightshow_seek0();
    show_fired_count = 0;
    _lightshow_advance();
}

// Reads the whole file once to check the format invariant the streamed parser
// depends on: timestamps must be non-decreasing from start to end.
//
// A legacy per-track file (one contiguous block per [track]) violates this at
// every block boundary, and the parser would answer the jump by firing the rest
// of the file in one burst. Better to refuse it at load and say why.
//
// Costs one full pass over the file (a 135 KB show is ~40 ms at the measured
// ~3.4 MB/s), which is paid once, at load, not per frame.
static bool _lightshow_validate(uint32_t *cmd_count, uint16_t *track_count, uint32_t *last_ms)
{
    char line[LIGHTSHOW_LINE_LEN];
    lightshow_instr_t ins;
    uint32_t count = 0;
    uint32_t prev_ms = 0;
    uint32_t total_ms = 0;
    uint16_t tracks = 0;
    bool have_prev = false;
    bool sorted = true;

    _lightshow_seek0();
    while (_lightshow_read_line(line, sizeof(line)))
    {
        const char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '[')
        {
            tracks++;
            continue;
        }
        if (!_lightshow_parse_line(line, &ins))
            continue;

        if (have_prev && ins.time_ms + LIGHTSHOW_BACKSTEP_TOLERANCE_MS < prev_ms)
        {
            LOG("[Lightshow] NOT time-sorted at command %u: %u ms follows %u ms\n",
                          count + 1, ins.time_ms, prev_ms);
            sorted = false;
            break;
        }
        prev_ms = ins.time_ms;
        total_ms = ins.time_ms;
        have_prev = true;
        count++;
    }
    _lightshow_seek0();

    if (cmd_count)
        *cmd_count = count;
    if (track_count)
        *track_count = tracks;
    if (last_ms)
        *last_ms = total_ms;
    return sorted;
}

// Applies a single command to the w_pixels working buffer.
// *scale* (0..1) dims SET/FADE colours — used when re-syncing a FADE that
// started before the current playhead position.
static void _lightshow_apply_instr(const lightshow_instr_t *instr, float scale = 1.0f)
{
    if (w_pixels == nullptr)
        return;

    // Per-second retention (see wellerman_pixel_t). SET and RAMP do not decay.
    float retention = 1.0f;
    if (instr->type == INSTR_FADE)
    {
        // Exponential decay: per-second retention = (100 - fade%) / 100
        retention = (100.0f - (float)instr->fade) / 100.0f;
    }

    uint8_t count = instr->all ? (uint8_t)majora_led_count : instr->addr_count;
    for (uint8_t a = 0; a < count; a++)
    {
        uint8_t idx = instr->all ? a : instr->addr[a];
        if (idx >= majora_led_count)
            continue;
        wellerman_pixel_t &px = w_pixels[idx];

        if (instr->type == INSTR_RAMP)
        {
            px.red = instr->r0;
            px.green = instr->g0;
            px.blue = instr->b0;
            px.ramp_r0 = instr->r0;
            px.ramp_g0 = instr->g0;
            px.ramp_b0 = instr->b0;
            px.ramp_r1 = instr->r1;
            px.ramp_g1 = instr->g1;
            px.ramp_b1 = instr->b1;
            px.ramp_start_ms = instr->time_ms;
            px.ramp_end_ms = instr->time_ms + instr->dur_ms;
            px.ramp_active = true;
            px.retention = 1.0f;
        }
        else
        {
            px.red = (float)instr->r * scale;
            px.green = (float)instr->g * scale;
            px.blue = (float)instr->b * scale;
            px.retention = retention;
            px.ramp_active = false;
        }
    }
}

// Re-syncs the engine to an arbitrary playhead position (after a seek).
// Rewinds the stream, re-applies every command that should be active, and
// primes the next command after *ms*.
static void _lightshow_resync(uint32_t ms)
{
    if (w_pixels == nullptr)
        return;

    // The whole buffer, not just the current command's targets: a resync replays
    // every command up to *ms*, and stale entries from before a seek would show.
    for (int i = 0; i < (int)w_pixels_count; i++)
        w_pixels[i] = wellerman_pixel_t();

    _lightshow_seek0();
    show_fired_count = 0;

    char line[LIGHTSHOW_LINE_LEN];
    while (_lightshow_read_line(line, sizeof(line)))
    {
        lightshow_instr_t ins;
        if (!_lightshow_parse_line(line, &ins))
            continue;
        if (ins.time_ms > ms)
        {
            show_next = ins;
            show_has_next = true;
            return;
        }
        show_fired_count++;

        if (ins.type == INSTR_FADE && ms > ins.time_ms)
        {
            // Approximate the decayed brightness at the current position
            float retention_per_sec = (100.0f - (float)ins.fade) / 100.0f;
            float k = powf(retention_per_sec, (float)(ms - ins.time_ms) / 1000.0f);
            _lightshow_apply_instr(&ins, k);
        }
        else
        {
            _lightshow_apply_instr(&ins);
        }
    }
    show_has_next = false;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

// Opens a .echoes file on the SD card for streaming. Call once before
// lightshow_play(). Returns true if at least one command was found.
bool load_lightshow(const char *filepath)
{
    if (!sdcard)
    {
        LOG("%s\n", "[Lightshow] No SD card — cannot load lightshow");
        return false;
    }
    if (show_file)
        show_file.close();

    show_file = SD_MMC.open(filepath, "r");
    if (!show_file)
    {
        LOG("[Lightshow] Cannot open %s\n", filepath);
        return false;
    }
    // Drop whatever the previous show left in the chunk buffer: the new file is
    // a different stream at position 0.
    _lightshow_buf_reset();

    // Validate before playing: an unsorted file would dump its remaining
    // commands in one burst mid-song (see the format note at the top).
    uint32_t cmd_count = 0, last_ms = 0;
    uint16_t track_count = 0;
    if (!_lightshow_validate(&cmd_count, &track_count, &last_ms))
    {
        LOG("%s\n", "[Lightshow] Refusing to play: re-export the project so the tracks are merged in time order");
        show_file.close();
        show_has_next = false;
        return false;
    }
    LOG("[Lightshow] %s: %u commands, %u track header(s), last at %u ms\n",
                  filepath, (unsigned)cmd_count, (unsigned)track_count, (unsigned)last_ms);

    _lightshow_rewind();
    LOG("[Lightshow] Streaming %s  (first command at %u ms, heap %u KB free)\n",
                  filepath,
                  show_has_next ? show_next.time_ms : 0,
                  (unsigned)(esp_get_free_heap_size() / 1024));
    return show_has_next;
}

// Starts playback, following the external playhead (audio position).
void lightshow_play()
{
    // Re-allocate when the strip length changed since the last show: the buffer
    // is sized by count now, and a stale, smaller allocation would be overrun by
    // the frame loop. _portal_leds() stops a running show before changing the
    // count, so this only reallocates between shows.
    if (w_pixels != nullptr && w_pixels_count != majora_led_count)
    {
        free(w_pixels);
        w_pixels = nullptr;
        w_pixels_count = 0;
    }

    if (w_pixels == nullptr)
    {
        const size_t bytes = (size_t)majora_led_count * sizeof(wellerman_pixel_t);
        w_pixels = (wellerman_pixel_t *)malloc(bytes);
        if (w_pixels == nullptr)
        {
            LOG("[Lightshow] Cannot allocate the pixel buffer (%u bytes) — %u KB free\n",
                          (unsigned)bytes,
                          (unsigned)(ESP.getFreeHeap() / 1024));
            return; // leave show_playing false: the engine never ran
        }
        w_pixels_count = majora_led_count;
        LOG("[Lightshow] Pixel buffer allocated: %u bytes for %u LEDs\n",
                      (unsigned)bytes, (unsigned)majora_led_count);
    }

    for (int i = 0; i < (int)w_pixels_count; i++)
        w_pixels[i] = wellerman_pixel_t();
    show_playhead_ms = 0;
    show_last_pos_ms = 0;
    show_fired_count = 0;
    show_current_index = 0;
    // Anchor the frame clock to now, so the first frame's dt is one loop
    // iteration rather than however long ago the last show ended.
    show_last_frame_ms = millis();
    _lightshow_rewind();
    show_playing = true;
    LOG("[Lightshow] Playback attached (first command at %u ms)\n",
                  show_has_next ? show_next.time_ms : 0);
}

// Stops playback, closes the stream and clears the strip.
void lightshow_stop()
{
    if (!show_playing && !show_file)
        return;
    show_playing = false;
    if (show_file)
    {
        show_file.close();
        show_file = File();
    }
    show_has_next = false;

    // Release the pixel buffer so the RAM is back for the reactive animations
    // (and for the audio path). _sync_lightshow() does NOT stop between tracks
    // that both have shows — it goes straight to load + play — so this does not
    // churn a 10.4 KB malloc on every track change.
    if (w_pixels != nullptr)
    {
        free(w_pixels);
        w_pixels = nullptr;
        w_pixels_count = 0;
    }

    for (int i = 0; i < (int)majora_led_count; i++)
        majora.setPixelColor(i, 0);
    majora.show();
    LOG("%s\n", "[Lightshow] Playback stopped");
}

bool is_lightshow_playing() { return show_playing; }
uint16_t lightshow_loaded_count() { return show_fired_count; }

// Feeds the engine with the current audio position (ms).
//
// Only a BACKWARD move is a seek. A forward move needs no rewind: the cursor is
// behind the playhead by definition, and run_lightshow()'s catch-up loop fires
// exactly the commands in between, in order, with their real timestamps — which
// is also better for RAMPs than replaying them at one instant. The one thing a
// catch-up cannot know is how long a caught-up FADE has already been decaying
// (a re-sync approximates that with powf); it lands at full brightness and then
// decays. That is a cosmetic difference for the sub-second jumps this path
// actually sees, and it is the price of not stalling the decoder.
//
// This used to call anything beyond 150 ms a seek, in both directions. That
// turned a stalled loop into a trap (field log 2026-12-02, V1/N4, 12 LEDs):
// resuming a paused track mid-song moved the playhead by one whole second
// (getAudioCurrentTime() has 1 s granularity, and _audio_position_ms() stops
// interpolating once a pass is slower than 1 s), so the resume re-synced the
// show. The re-sync walks the .echoes file from byte 0, which cost seconds by
// two minutes into a song — which starved the decoder, so the NEXT pass also
// advanced the playhead by more than 150 ms and re-synced again. The cost grows
// with the playhead, so it never recovers: [LOOP] audio blocked 3472 ms at
// t=133 s, 4511 ms at t=180 s, playback at ~1/4.7 real time, and the stutter
// ended only when the track changed to one whose .echoes has no commands.
//
// The 1 s of slack is the playhead's own resolution: it can only be reported in
// whole seconds, so two consecutive readings may differ by up to a second
// without anything having seeked. See LIGHTSHOW_SEEK_BACK_MS.
void lightshow_set_playhead_ms(uint32_t ms)
{
    if (!show_playing)
        return;
    if (ms + LIGHTSHOW_SEEK_BACK_MS < show_last_pos_ms)
        _lightshow_resync(ms);
    show_playhead_ms = ms;
    show_last_pos_ms = ms;
}

// One-entry memo for the fade decay factor. Consecutive fading pixels almost
// always share a FADE percentage and every pixel shares the frame's dt, so this
// turns a powf per pixel per frame into one per frame — worth having because the
// cost would otherwise scale with the strip length (200 LEDs at 30 fps).
static float _lightshow_decay(float retention, float dt_s)
{
    static float c_ret = -1.0f, c_dt = -1.0f, c_decay = 1.0f;
    if (retention != c_ret || dt_s != c_dt)
    {
        c_ret = retention;
        c_dt = dt_s;
        c_decay = powf(retention, dt_s);
    }
    return c_decay;
}

// Frame update — call every loop iteration.
// Fires due commands, advances ramps, decays fades, pushes to the strip.
void run_lightshow()
{
    if (!show_playing || w_pixels == nullptr)
        return;

    // The UI overlay owns the strip while it reports a gesture
    // (services/ui_feedback.h). Skip drawing, but keep the show's own state
    // advancing: the playhead and the decay are driven from the audio position and
    // millis(), so the show is exactly where it should be when the overlay lets go.
    if (ui_feedback_active())
    {
        show_last_frame_ms = millis();
        return;
    }

    uint16_t period = lightshow_frame_period_ms();
    uint32_t now = millis();
    uint32_t since = now - show_last_frame_ms;
    if (since < period)
        return;
    show_last_frame_ms = now;

    // Decay by the time that ACTUALLY passed, not the nominal period. The loop can
    // overrun (a long SD read, an HTTP request, a stall), and using the nominal
    // period would make fades drift slow exactly when the system is busy.
    float dt_s = (float)since / 1000.0f;
    if (dt_s > LIGHTSHOW_MAX_FRAME_DT_S)
        dt_s = LIGHTSHOW_MAX_FRAME_DT_S;

    uint32_t elapsed = show_playhead_ms;

    // 1 Hz heartbeat — proves the engine is alive and shows where it is
    static uint32_t last_beat = 0xFFFFFFFFUL;
    if (elapsed / 1000 != last_beat)
    {
        last_beat = elapsed / 1000;
        LOG("[Lightshow] t=%u ms  fired=%u  next=%u ms  period=%u ms  leds=%u\n",
                      elapsed, show_fired_count,
                      show_has_next ? show_next.time_ms : 0,
                      (unsigned)period, (unsigned)majora_led_count);
    }

    // Fire all commands whose timestamp has passed (streamed from the SD)
    while (show_has_next && show_next.time_ms <= elapsed)
    {
        _lightshow_apply_instr(&show_next);
        show_fired_count++;
        show_current_index++;
        _lightshow_advance();
    }

    // Update pixels: lerp active ramps, decay fades, keep SETs
    for (int i = 0; i < (int)majora_led_count; i++)
    {
        wellerman_pixel_t &px = w_pixels[i];

        if (px.ramp_active)
        {
            if (elapsed >= px.ramp_end_ms)
            {
                px.red = px.ramp_r1;
                px.green = px.ramp_g1;
                px.blue = px.ramp_b1;
                px.ramp_active = false;
                px.retention = 1.0f;
            }
            else
            {
                float span = (float)(px.ramp_end_ms - px.ramp_start_ms);
                float t = span > 0 ? (float)(elapsed - px.ramp_start_ms) / span : 1.0f;
                if (t < 0.0f)
                    t = 0.0f;
                px.red = px.ramp_r0 + (px.ramp_r1 - px.ramp_r0) * t;
                px.green = px.ramp_g0 + (px.ramp_g1 - px.ramp_g0) * t;
                px.blue = px.ramp_b0 + (px.ramp_b1 - px.ramp_b0) * t;
            }
        }
        else if (px.retention < 1.0f &&
                 (px.red > 0.5f || px.green > 0.5f || px.blue > 0.5f))
        {
            // FADE: decay by real elapsed time. SETs and finished RAMPs carry
            // retention == 1.0 and are skipped entirely (the old code multiplied
            // them by a 1.0 factor every frame).
            float decay = _lightshow_decay(px.retention, dt_s);
            px.red *= decay;
            px.green *= decay;
            px.blue *= decay;
        }

        majora.setPixelColor(i, majora.Color(
                                     (uint8_t)px.red,
                                     (uint8_t)px.green,
                                     (uint8_t)px.blue));
    }
    majora.show();
}

#endif // SERVICE_LIGHTSHOW
