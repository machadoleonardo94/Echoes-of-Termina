#if !defined(SETUP_SDCARD)
#define SETUP_SDCARD

#include "shared/dependencies.h"
#include "components/SDCARD/features/sdcardFunctions.h"
#include "components/SDCARD/features/sd_benchmark.h"

bool setup_SDCARD();
void updatefromSD();
void progresscallback(size_t currSize, size_t totalSize);

bool setup_SDCARD()
{

    LOG("[SD CARD] SETUP STARTED!\n");
    sdcard = false;

    // 1-bit SDMMC on both boards: Echoes V1 wires only D0, Marajoara_V3 wires
    // D0+D1 and no D2/D3 — so 4-bit was never available. 1-bit at 20 MHz is
    // ~2.5 MB/s, roughly two orders of magnitude above what FLAC playback plus
    // streamed lightshows need.
    // SD_MMC.setPins(SDMMC_CLK, SDMMC_CMD, SDMMC_D0, SDMMC_D1, SDMMC_D2, SDMMC_D3);
    SD_MMC.setPins(SDMMC_CLK, SDMMC_CMD, SDMMC_D0);
    if (!SD_MMC.begin("/sdcard", true))
    {
        LOG("[SD CARD] Card mount failed\n");
        return false;
    }
    uint8_t cardType = SD_MMC.cardType();

    if (cardType == CARD_NONE)
    {
        LOG("[SD CARD] No readable SD card attached\n");
        return false;
    }

    uint64_t cardSize = SD_MMC.cardSize() / (1024 * 1024);
    LOG("[SD CARD] size %llu MB\n", cardSize);

    // Dedicated top-level folders for the media library. Idempotent: only
    // create when missing so the log stays clean on subsequent boots.
    if (!SD_MMC.exists("/Echoes"))
        createDir(SD_MMC, "/Echoes");
    if (!SD_MMC.exists("/Echoes/Music"))
        createDir(SD_MMC, "/Echoes/Music");
    if (!SD_MMC.exists("/Echoes/Lightshows"))
        createDir(SD_MMC, "/Echoes/Lightshows");
    // Diagnostics log folder (services/telemetry.h). Created unconditionally: it
    // stays empty until the user opts in, and the telemetry layer then never has
    // to branch on its absence.
    if (!SD_MMC.exists("/Echoes/logs"))
        createDir(SD_MMC, "/Echoes/logs");

    sdcard = true;
    LOG("[SD CARD] SETUP FINISHED!\n");
    return true;
}

// Flashes /firmware.bin from the SD root into the inactive OTA slot and reboots
// into it. setup() only calls this when that file exists, so the ordinary boot
// path never touches flash.
//
// This is the update route that works with the radio OFF. A board playing a
// standalone show cannot be reached by espota at all — wifi_disable_for_show()
// leaves WiFi.mode(WIFI_OFF) — so the image is staged over the portal first
// (POST /api/stage-firmware), and applied here on the next boot. The risky part
// then runs before WiFi, I2S or the decoder have claimed any RAM.
//
// The target slot comes from the partition table (ota_0/ota_1, 0x3F0000 each on
// partitions_8mb.csv). Safety: /firmware.bin is renamed whatever the outcome, so
// a bad image cannot put the board into a reflash-and-reboot loop. Success ->
// /firmware.bak (the previous backup is dropped at the start of the next
// attempt); failure -> /firmware.bad, which this function ignores and which can
// be pulled off the card to inspect.
// Log values must not contain commas; Update.errorString() sometimes does
// ("Magic byte is wrong, not 0xE9").
#if ECHOES_OTA
static void _fw_err_text(const char *s, char *out, size_t n)
{
    if (s == nullptr)
    {
        snprintf(out, n, "-");
        return;
    }
    size_t i = 0;
    for (; s[i] != '\0' && i + 1 < n; i++)
        out[i] = (s[i] == ',') ? ';' : s[i];
    out[i] = '\0';
}
#endif // ECHOES_OTA

void updatefromSD()
{
#if !ECHOES_OTA
    // 4 MB / N4 build: partitions_4mb.csv has one `factory` app partition, so
    // Update.h has no inactive slot to write. Report rather than attempt (the
    // attempt would fail with "no OTA partition" and rename the image anyway),
    // and move the file aside so the message is printed once, not every boot.
    LOG("[SD-UPDATE] Ignored — this build has one app partition (4 MB flash)\n");
    LOG("[SD-UPDATE] Flash over UART; see docs/four-mb-n4.md\n");
    SD_MMC.rename("/firmware.bin", "/firmware.bad");
    telemetry_event(TELEM_FW, "ev=refused,why=no_ota_slot");
    telemetry_flush_now();
    return;
#else
    LOG("[SD-UPDATE] Current firmware build: %d\n", FIRMWARE_BUILD);

    File firmware = SD_MMC.open("/firmware.bin", FILE_READ);
    if (!firmware)
    {
        LOG("[SD-UPDATE] No /firmware.bin on the SD card\n");
        return;
    }

    size_t size = firmware.size();
    LOG("[SD-UPDATE] Found /firmware.bin: %u bytes\n", (unsigned)size);
    if (size == 0)
    {
        firmware.close();
        LOG("[SD-UPDATE] Empty image — ignoring\n");
        SD_MMC.rename("/firmware.bin", "/firmware.bad");
        telemetry_event(TELEM_FW, "ev=failed,step=empty");
        telemetry_flush_now();
        return;
    }

    {
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=start,from=%d,bytes=%lu",
                 FIRMWARE_BUILD, (unsigned long)size);
        telemetry_event(TELEM_FW, kv);
    }

    // Keep exactly one generation of backup.
    if (SD_MMC.remove("/firmware.bak"))
        LOG("[SD-UPDATE] Old /firmware.bak removed\n");

    if (!Update.begin(size, U_FLASH))
    {
        // Usual causes: the image is bigger than the target OTA slot, or the
        // partition table has no inactive slot to write.
        LOG("[SD-UPDATE] Update.begin failed: %s\n", Update.errorString());
        firmware.close();
        SD_MMC.rename("/firmware.bin", "/firmware.bad");
        LOG("[SD-UPDATE] Left as /firmware.bad — continuing to boot the current image\n");
        char err[48], kv[96];
        _fw_err_text(Update.errorString(), err, sizeof(err));
        snprintf(kv, sizeof(kv), "ev=failed,step=begin,err=%s", err);
        telemetry_event(TELEM_FW, kv);
        telemetry_flush_now();
        return;
    }

    Update.onProgress(progresscallback);
    size_t written = Update.writeStream(firmware);
    firmware.close();
    LOG("[SD-UPDATE] Wrote %u of %u bytes\n", (unsigned)written, (unsigned)size);

    if (!Update.end())
    {
        LOG("[SD-UPDATE] Update.end failed: %s\n", Update.errorString());
        SD_MMC.rename("/firmware.bin", "/firmware.bad");
        LOG("[SD-UPDATE] Left as /firmware.bad — NOT rebooting\n");
        char err[48], kv[96];
        _fw_err_text(Update.errorString(), err, sizeof(err));
        snprintf(kv, sizeof(kv), "ev=failed,step=end,err=%s", err);
        telemetry_event(TELEM_FW, kv);
        telemetry_flush_now();
        return;
    }

    SD_MMC.rename("/firmware.bin", "/firmware.bak");
    LOG("[SD-UPDATE] Update finished — rebooting into the new image\n");
    {
        // The next BOOT line (new image) carries the new build number; this line
        // records which build performed the flash.
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=applied,from=%d", FIRMWARE_BUILD);
        telemetry_event(TELEM_FW, kv);
        telemetry_flush_now();
    }
    delay(100); // let the serial lines above drain before the reset
    ESP.restart();
#endif // ECHOES_OTA
}

// Update.onProgress fires per chunk, which would be hundreds of lines for a 2 MB
// image. Print one line per 10% instead.
void progresscallback(size_t currSize, size_t totalSize)
{
    static int last_bucket = -1;
    if (totalSize == 0)
        return;
    int bucket = (int)(100 * currSize / totalSize) / 10;
    if (bucket != last_bucket)
    {
        last_bucket = bucket;
        LOG("[SD-UPDATE] %d%%\n", bucket * 10);
    }
}
#endif // SETUP_SDCARD
