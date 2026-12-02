#if !defined(SD_BENCHMARK_H)
#define SD_BENCHMARK_H

//? ------------------------------------------------------------------------------------------
//*! microSD throughput check — on demand from the console's Diagnostics card.
//*!
//*  It began as a boot-time -DSD_BENCHMARK=1 build to back the 1-vs-4-bit bus
//*  decision for the N8R2 board. That decision is closed by the hardware: every board
//*  is 1-bit (V1 routes only D0; V2 gave D2/D3 to the DAC's I2S), so there is no
//*  bus to choose and nothing board-specific left to measure. What is still worth
//*  answering is per-card — "is this card fast enough, and is it what it claims" —
//*  and that is a question asked once, not on every boot.
//*!
//*  The console runs it from Diagnostics (POST /api/sdbench) and shows the numbers;
//*  the serial log keeps the same [SDBENCH] lines. It is refused while a decoder or
//*  a lightshow owns the SD bus.
//*!
//*  When logging is enabled it also writes one `SD ev=bench` telemetry record per
//*  run, so the numbers can be trended over months (a card wearing out, or one that
//*  never was as fast as it claimed) instead of being read once from a serial log.
//*  The record is flushed immediately: a benchmark is a deliberate, rare action and
//*  the user may power the board off right after it.
//*!
//*  Measures, in KB/s (bytes per millisecond):
//*    write      512 KB in 4 KB chunks      — portal uploads / any future recording
//*    read 4K    512 KB back in 4 KB chunks — what the decoder uses
//*    read 512B  the same file in 512 B chunks — worst case: one FATFS sector per call
//*    media      up to 4 MB of the largest file in /Echoes[/Music] — the real path
//*!
//*  Reference: a 320 kbps MP3 consumes 40 KB/s, uncompressed 44.1/16 stereo WAV 176 KB/s.
//*!
//*  The 4 KB buffer is allocated for the run and freed. It is deliberately not .bss:
//*  this is a diagnostic, and the release image should not pay 4 KB of heap for it.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

#define SDBENCH_PATH "/Echoes/sdbench.tmp"
#define SDBENCH_CHUNK 4096
#define SDBENCH_WRITE_CHUNKS 128 // 128 × 4 KB = 512 KB
#define SDBENCH_SMALL_CHUNK 512
#define SDBENCH_MEDIA_MAX (4UL * 1024UL * 1024UL)
#define SDBENCH_MP3_KBPS 320
// A card that is failing can make one 4 KB write/read take seconds. The run is
// synchronous, so cap the whole benchmark rather than let a bad card hold the
// loop forever. 30 s is ~14x the whole run on a healthy card (field log
// 2026-12-01: 545 ms write + 256 ms of reads + 1.3 s media = 2.2 s) and still
// lets the 4 MB media cap finish at 137 KB/s — 3.4x the 40 KB/s a 320 kbps
// stream needs. A card slower than that is worth failing: it times out with an
// error, which is a useful result in itself. It also stays under the 60 s task
// watchdog, so the bench always gets to report instead of the board rebooting
// mid-run.
#define SDBENCH_TIMEOUT_MS 30000UL

static bool sdbench_expired(uint32_t deadline_ms)
{
    return (int32_t)(millis() - deadline_ms) >= 0;
}

// Everything the endpoint and the serial line need. Zeroed by sd_benchmark().
struct SdBenchResult
{
    bool ok;                // write succeeded AND both core read tests produced data
    uint8_t card_type;      // SD_MMC.cardType()
    uint32_t card_mb;       // cardSize(), MB
    uint32_t write_kbps;
    uint32_t read4k_kbps;
    uint32_t read512_kbps;
    uint32_t media_kbps;
    uint32_t media_kb;      // bytes actually read from the media file, KB
    char media_name[64];    // basename only (privacy rule: no directories)
    char error[48];         // why it failed, when ok == false
};

// Sequential read of *path* in *chunk*-sized pieces (capped at *max_bytes*, 0 = whole file).
// Returns KB/s, or 0 if nothing could be read or the deadline expired.
static uint32_t sdbench_read(const char *path, size_t chunk, size_t max_bytes,
                             uint8_t *buf, size_t buf_size, size_t *bytes_out,
                             uint32_t deadline_ms, bool *timed_out)
{
    *bytes_out = 0;
    if (timed_out)
        *timed_out = false;

    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory())
    {
        if (f)
            f.close();
        return 0;
    }

    if (chunk > buf_size)
        chunk = buf_size;

    size_t total = 0;
    uint32_t t0 = micros();
    bool expired = false;
    int n;
    while ((max_bytes == 0 || total < max_bytes) &&
           (n = f.read(buf, chunk)) > 0)
    {
        total += (size_t)n;
        // A failing card turns one chunk into seconds; the run is allowed 60 s
        // (SDBENCH_TIMEOUT_MS), so it must not look like a stalled loop to the
        // task watchdog on the way to its own deadline.
        esp_task_wdt_reset();
        if (sdbench_expired(deadline_ms))
        {
            expired = true;
            break;
        }
    }
    uint32_t dt_us = micros() - t0;
    f.close();

    if (timed_out)
        *timed_out = expired;
    *bytes_out = total;
    if (expired || total == 0 || dt_us == 0)
        return 0;
    return (uint32_t)(((uint64_t)total * 1000ULL) / dt_us); // bytes/ms == KB/s
}

// Largest file in /Echoes/Music, else the largest in /Echoes. Empty string if none.
static void sdbench_pick_media(char *out, size_t out_len, size_t *size_out)
{
    static const char *dirs[] = {"/Echoes/Music", "/Echoes"};
    size_t best = 0;
    out[0] = '\0';

    for (unsigned d = 0; d < sizeof(dirs) / sizeof(dirs[0]); d++)
    {
        File dir = SD_MMC.open(dirs[d]);
        if (!dir || !dir.isDirectory())
        {
            if (dir)
                dir.close();
            continue;
        }
        for (File e = dir.openNextFile(); e;)
        {
            // Skip the benchmark's own temp file: on a fresh card it is the
            // largest thing in /Echoes and would be measured twice.
            if (!e.isDirectory() && e.size() > best && strcmp(e.path(), SDBENCH_PATH) != 0)
            {
                best = e.size();
                snprintf(out, out_len, "%s", e.path());
            }
            e = dir.openNextFile();
        }
        dir.close();
        if (best)
            break; // prefer /Music when it has anything
    }

    if (size_out)
        *size_out = best;
}

// Runs the full check. Logs the [SDBENCH] block and fills *out* for the console.
// The caller must have verified that no decoder or show owns the bus.
bool sd_benchmark(SdBenchResult &out)
{
    memset(&out, 0, sizeof(out));

    if (!sdcard)
    {
        snprintf(out.error, sizeof(out.error), "no card mounted");
        LOG("%s\n", "[SDBENCH] no card mounted — skipped");
        return false;
    }

    out.card_type = SD_MMC.cardType();
    out.card_mb = (uint32_t)(SD_MMC.cardSize() / (1024ULL * 1024ULL));

    LOG("[SDBENCH] card type %d, %u MB — writing %u KB test file\n",
        (int)out.card_type, (unsigned)out.card_mb,
        (unsigned)(SDBENCH_WRITE_CHUNKS * SDBENCH_CHUNK / 1024));

    const uint32_t deadline_ms = millis() + SDBENCH_TIMEOUT_MS;

    // On demand, so the 4 KB is the run's cost and not the image's. The endpoint
    // refuses while audio is active, which is the only time the heap is tight.
    uint8_t *buf = (uint8_t *)malloc(SDBENCH_CHUNK);
    if (buf == nullptr)
    {
        snprintf(out.error, sizeof(out.error), "no memory for the 4 KB buffer");
        LOG("%s\n", "[SDBENCH] 4 KB buffer allocation failed");
        return false;
    }

    // ── write ───────────────────────────────────────────────────────────────
    memset(buf, 0xA5, SDBENCH_CHUNK);
    File f = SD_MMC.open(SDBENCH_PATH, FILE_WRITE);
    if (!f)
    {
        free(buf);
        snprintf(out.error, sizeof(out.error), "cannot open %s", SDBENCH_PATH);
        LOG("[SDBENCH] cannot open %s for writing — is the card write-protected?\n",
            SDBENCH_PATH);
        return false;
    }
    const size_t expected = (size_t)SDBENCH_WRITE_CHUNKS * SDBENCH_CHUNK;
    uint32_t t0 = micros();
    size_t written = 0;
    bool write_timeout = false;
    for (int i = 0; i < SDBENCH_WRITE_CHUNKS; i++)
    {
        // Same reason as the read loop: 512 KB on a struggling card can consume
        // most of SDBENCH_TIMEOUT_MS, and the watchdog must not cut it short.
        esp_task_wdt_reset();
        if (sdbench_expired(deadline_ms))
        {
            write_timeout = true;
            break;
        }
        written += f.write(buf, SDBENCH_CHUNK);
    }
    f.close();

    uint32_t dt_us = micros() - t0;
    out.write_kbps = dt_us ? (uint32_t)(((uint64_t)written * 1000ULL) / dt_us) : 0;
    LOG("[SDBENCH] write      %4u KB in %5u ms = %5u KB/s%s\n",
        (unsigned)(written / 1024), dt_us / 1000,
        (unsigned)out.write_kbps,
        write_timeout ? "  (TIMEOUT)" : (written == expected ? "" : "  (SHORT/FAILED)"));

    if (write_timeout)
    {
        SD_MMC.remove(SDBENCH_PATH);
        free(buf);
        snprintf(out.error, sizeof(out.error), "timed out after %u ms", (unsigned)SDBENCH_TIMEOUT_MS);
        return false;
    }
    if (written != expected)
    {
        SD_MMC.remove(SDBENCH_PATH);
        free(buf);
        snprintf(out.error, sizeof(out.error), "short write: %u of %u bytes",
                 (unsigned)written, (unsigned)expected);
        return false;
    }

    // ── reads ───────────────────────────────────────────────────────────────
    size_t n4k = 0, n512 = 0;
    bool read_timeout = false;
    out.read4k_kbps = sdbench_read(SDBENCH_PATH, SDBENCH_CHUNK, 0, buf, SDBENCH_CHUNK,
                                   &n4k, deadline_ms, &read_timeout);
    if (!read_timeout)
        out.read512_kbps = sdbench_read(SDBENCH_PATH, SDBENCH_SMALL_CHUNK, 0, buf,
                                        SDBENCH_CHUNK, &n512, deadline_ms, &read_timeout);

    LOG("[SDBENCH] read 4KB   %4u KB           = %5u KB/s\n",
        (unsigned)(n4k / 1024), (unsigned)out.read4k_kbps);
    LOG("[SDBENCH] read 512B  %4u KB           = %5u KB/s\n",
        (unsigned)(n512 / 1024), (unsigned)out.read512_kbps);

    if (read_timeout)
    {
        SD_MMC.remove(SDBENCH_PATH);
        free(buf);
        snprintf(out.error, sizeof(out.error), "timed out after %u ms", (unsigned)SDBENCH_TIMEOUT_MS);
        return false;
    }

    // ── real media file, if the card has one ────────────────────────────────
    char media[128];
    sdbench_pick_media(media, sizeof(media), nullptr);
    if (media[0])
    {
        size_t nm = 0;
        bool media_timeout = false;
        out.media_kbps = sdbench_read(media, SDBENCH_CHUNK, SDBENCH_MEDIA_MAX,
                                      buf, SDBENCH_CHUNK, &nm, deadline_ms, &media_timeout);
        out.media_kb = (uint32_t)(nm / 1024);
        const char *slash = strrchr(media, '/');
        snprintf(out.media_name, sizeof(out.media_name), "%s", slash ? slash + 1 : media);
        LOG("[SDBENCH] media      %4u KB (%s) = %5u KB/s%s\n",
            (unsigned)out.media_kb, out.media_name, (unsigned)out.media_kbps,
            media_timeout ? "  (TIMEOUT)" : "");
        if (media_timeout)
        {
            SD_MMC.remove(SDBENCH_PATH);
            free(buf);
            snprintf(out.error, sizeof(out.error), "timed out after %u ms", (unsigned)SDBENCH_TIMEOUT_MS);
            return false;
        }
    }
    else
    {
        LOG("%s\n", "[SDBENCH] media      no file found under /Echoes");
    }

    SD_MMC.remove(SDBENCH_PATH);
    free(buf);

    // ── verdict: headroom against the slowest measured read ─────────────────
    uint32_t slowest = out.read4k_kbps;
    if (out.read512_kbps && (!slowest || out.read512_kbps < slowest))
        slowest = out.read512_kbps;
    if (slowest)
        LOG("[SDBENCH] %u kbps MP3 needs %u KB/s — headroom %ux (slowest read %u KB/s)\n",
            (unsigned)SDBENCH_MP3_KBPS, (unsigned)(SDBENCH_MP3_KBPS / 8),
            (unsigned)(slowest / (SDBENCH_MP3_KBPS / 8)), (unsigned)slowest);
    else
        LOG("%s\n", "[SDBENCH] reads failed — no throughput figure");

    // `ok` means the card accepted the write and both core read tests returned
    // data. A zero read rate is a failed benchmark even if the write succeeded;
    // the media read is optional and does not change this verdict.
    out.ok = out.read4k_kbps > 0 && out.read512_kbps > 0;
    if (!out.ok)
        snprintf(out.error, sizeof(out.error), "read test failed");
    return out.ok;
}

#endif // SD_BENCHMARK_H
