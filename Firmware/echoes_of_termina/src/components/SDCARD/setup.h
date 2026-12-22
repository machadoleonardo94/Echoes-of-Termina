#if !defined(SETUP_SDCARD)
#define SETUP_SDCARD

#include "shared/dependencies.h"
#include "components/SDCARD/features/sdcardFunctions.h"
#include "components/SDCARD/features/sd_benchmark.h"
#if ECHOES_SD_RECOVERY
#include <driver/rtc_io.h>
#endif

bool setup_SDCARD();
void updatefromSD();
void progresscallback(size_t currSize, size_t totalSize);

bool setup_SDCARD()
{

    LOG("[SD CARD] SETUP STARTED!\n");
    sdcard = false;

    // 1-bit SDMMC on both boards: Echoes V1 wires only D0, Echoes V2 wires
    // D0+D1 and no D2/D3 — so 4-bit was never available. 1-bit at 20 MHz is
    // ~2.5 MB/s, roughly two orders of magnitude above what FLAC playback plus
    // streamed lightshows need.
    //
    // MOUNTED ONCE, AT BOOT, AND NEVER AGAIN. The card sits on the lid connector
    // and the product rule is that power is removed before anyone touches it:
    // there is no hot-swap, no card-detect pin and no runtime unmount/remount by
    // design. A card missing here is a boot-time state — sdcard = false and the
    // SD features are off for this run — not a fault the loop is meant to
    // recover from. If it disappears later (a contact loss the rule says must
    // not happen), the FS calls fail and the only trace is the serial log: a
    // missing card cannot write a record saying it is missing, and the next boot
    // is what re-reads it. Do not add end()/begin() retries, a health probe or a
    // card-detect interrupt to support an action the product forbids.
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

    // The project's folder contract, created on every boot when absent:
    //   /Echoes/Music        plain audio library
    //   /Echoes/Lightshows   one project per folder (audio + .echoes)
    //   /Echoes/logs         opt-in telemetry (services/telemetry.h)
    //   /Echoes/Messages     voice packs for cues (services/audio_cues_api.h)
    // A missing Messages folder used to be silent until the first cue failed to
    // find its pack, so the whole set is checked here rather than where each
    // feature happens to need it. Names are the canonical capitalised ones the
    // rest of the firmware uses; FAT is case-insensitive, but keeping one spelling
    // avoids paths that only resolve on some cards.
    static const char *kProjectDirs[] = {
        "/Echoes",
        "/Echoes/Music",
        "/Echoes/Lightshows",
        "/Echoes/logs",
        "/Echoes/Messages",
    };
    for (const char *dir : kProjectDirs)
    {
        if (SD_MMC.exists(dir))
            continue;
        createDir(SD_MMC, dir);
        LOG(SD_MMC.exists(dir) ? "[SD CARD] Created %s\n"
                               : "[SD CARD] Could not create %s\n",
            dir);
    }

    // Unfinished uploads (".part") from a reset, a brownout or a phone that left
    // the transfer: dropped here, while nothing else is using the card. Silence
    // means the last run ended cleanly.
    removePartialUploads(SD_MMC);

    sdcard = true;
    LOG("[SD CARD] SETUP FINISHED!\n");
    return true;
}

// Flashes an armed /firmware.bin from the SD root into the inactive OTA slot and reboots
// into it. setup() calls this only when that file exists, so the ordinary boot path never
// touches flash.
//
// This is the update route that works with the radio OFF. A board playing a standalone
// show cannot be reached by espota at all — wifi_disable_for_show() leaves
// WiFi.mode(WIFI_OFF) — so the image is staged over the portal first
// (POST /api/stage-firmware) and armed explicitly from the console
// (POST /api/firmware/apply, which writes /firmware.apply and reboots). Staging alone
// never flashes: an accidental reboot between upload and "Install update" must not
// change the firmware.
//
// The risky part runs before WiFi, I2S or the decoder have claimed any RAM. The target
// slot comes from the partition table (ota_0/ota_1, 0x3F0000 each on partitions_8mb.csv).
// Safety:
//   • /firmware.meta must name this board and the exact byte count;
//   • its SHA-256 is verified against the file before Update.begin();
//   • the image must be app-only (merged images are UART factory images);
//   • /firmware.bin is renamed whatever the outcome, so a bad image cannot put the board
//     into a reflash-and-reboot loop.
// Success -> /firmware.bak (the previous backup is replaced only after a successful
// Update.end()); failure -> /firmware.bad, which this function ignores and which can be
// pulled off the card to inspect.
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

// Move the image out of the boot path, keep it as /firmware.bad for inspection, and drop
// the intent/metadata so the next boot tries nothing. Never touches /firmware.bak.
static void _fw_quarantine(const char *why)
{
    Update.abort(); // no-op if Update.begin() never ran

    SD_MMC.remove(ECHOES_FW_BAD_PATH);
    bool moved = false;
    if (SD_MMC.exists(ECHOES_FW_IMAGE_PATH))
        moved = SD_MMC.rename(ECHOES_FW_IMAGE_PATH, ECHOES_FW_BAD_PATH);

    SD_MMC.remove(ECHOES_FW_META_PATH);
    SD_MMC.remove(ECHOES_FW_ARM_PATH);
    SD_MMC.remove(ECHOES_FW_FORCE_PATH);

    LOG("[SD-UPDATE] Failed (%s) — %s; booting the current image\n",
        why, moved ? "left as /firmware.bad" : "image removed");
    char kv[96];
    snprintf(kv, sizeof(kv), "ev=failed,why=%s", why);
    telemetry_event(TELEM_FW, kv);
    telemetry_flush_now();
}
#endif // ECHOES_OTA

void updatefromSD()
{
#if ECHOES_SD_RECOVERY
    // N4 LITE: the main app lives in ota_0 and must not overwrite itself. A
    // /firmware.bin plus /firmware.apply (or /firmware.force) is only a request
    // to boot the small updater in ota_1; the updater verifies and writes ota_0.
    // /firmware.force is the manual card path; a failed validation there is
    // handled by the updater, not here.
    // The marker is folded into this reachable log so it stays in the image;
    // the updater scans for it before touching flash.
    LOG("[SD-UPDATE] LITE image marker %s\n", ECHOES_FW_BOARD_MARKER);
    const bool forced = SD_MMC.exists(ECHOES_FW_FORCE_PATH);
    const bool armed = SD_MMC.exists(ECHOES_FW_ARM_PATH);
    if (!forced && !armed)
    {
        LOG("[SD-UPDATE] LITE: /firmware.bin is present but not armed (add /firmware.force)\n");
        return;
    }

    const esp_partition_t *updater = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, "ota_1");
    if (updater == nullptr)
    {
        LOG("[SD-UPDATE] LITE: no ota_1 updater partition in this build\n");
        return;
    }

    esp_err_t err = esp_ota_set_boot_partition(updater);
    if (err != ESP_OK)
    {
        LOG("[SD-UPDATE] LITE: updater image missing or invalid (%s); staying on the current image\n",
            esp_err_to_name(err));
        return;
    }

    LOG("[SD-UPDATE] LITE: handing /firmware.bin to the ota_1 updater — rebooting\n");
    // This function runs after majora.begin()/apply_led_config(), so this is the
    // point where the strip can be darkened. A latched frame would otherwise ride
    // the rail through the reset and into the updater.
    majora.clear();
    majora.show();
#if PINOUT_LATCH_RTC
    // Keep the PMOS gate high while the reset releases the GPIO, exactly as the
    // mode switch does; the updater releases and re-asserts it at its own boot.
    rtc_gpio_hold_en((gpio_num_t)latch);
#endif
    delay(100);
    ESP.restart();
#elif !ECHOES_OTA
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
    LOG("[SD-UPDATE] Current firmware %s build %d (board %s)\n",
        ECHOES_FW_VERSION, FIRMWARE_BUILD, ECHOES_BOARD_ID);

    if (!SD_MMC.exists(ECHOES_FW_IMAGE_PATH))
    {
        LOG("[SD-UPDATE] No /firmware.bin on the SD card\n");
        return;
    }

    // /firmware.force is the manual recovery path: a bin dropped on the card by hand,
    // without metadata, for a board that cannot reach the console. It also counts as
    // the apply intent, so a bench recovery needs only two files.
    const bool forced = SD_MMC.exists(ECHOES_FW_FORCE_PATH);
    if (!forced && !SD_MMC.exists(ECHOES_FW_ARM_PATH))
    {
        LOG("[SD-UPDATE] /firmware.bin is staged but not armed — press Install update in the console\n");
        return;
    }

    File firmware = SD_MMC.open(ECHOES_FW_IMAGE_PATH, FILE_READ);
    if (!firmware)
    {
        LOG("[SD-UPDATE] Could not open /firmware.bin\n");
        return;
    }
    size_t size = firmware.size();
    firmware.close();

    LOG("[SD-UPDATE] Found /firmware.bin: %u bytes\n", (unsigned)size);
    if (size == 0)
    {
        _fw_quarantine("empty");
        return;
    }

    // A merged factory image starts with the bootloader, not an app header. Writing it
    // into an app slot would boot nothing useful; it belongs at 0x0 over UART.
    if (!echoes_fw_is_app_image(SD_MMC, ECHOES_FW_IMAGE_PATH))
    {
        LOG("[SD-UPDATE] Not an app-only image (merged images go to 0x0 over UART)\n");
        _fw_quarantine("not_app_image");
        return;
    }
    if (!echoes_fw_has_board_marker(SD_MMC, ECHOES_FW_IMAGE_PATH))
    {
        LOG("[SD-UPDATE] Image does not carry the %s board marker\n", ECHOES_BOARD_ID);
        _fw_quarantine("wrong_board_marker");
        return;
    }

    EchoesFwMeta meta;
    bool have_meta = echoes_fw_meta_load(SD_MMC, meta);
    if (!forced)
    {
        if (!have_meta)
        {
            LOG("[SD-UPDATE] No valid /firmware.meta — refusing (use /firmware.force for recovery)\n");
            _fw_quarantine("no_meta");
            return;
        }
        if (strcmp(meta.board, ECHOES_BOARD_ID) != 0)
        {
            LOG("[SD-UPDATE] Image is for board %s, this board is %s\n",
                meta.board, ECHOES_BOARD_ID);
            _fw_quarantine("wrong_board");
            return;
        }
        if ((size_t)meta.bytes != size)
        {
            LOG("[SD-UPDATE] Metadata says %lu bytes, file is %u bytes\n",
                (unsigned long)meta.bytes, (unsigned)size);
            _fw_quarantine("size_mismatch");
            return;
        }
        if (meta.sha256[0] == '\0')
        {
            LOG("[SD-UPDATE] Metadata has no SHA-256 — refusing\n");
            _fw_quarantine("no_sha");
            return;
        }

        char actual[65] = {0};
        LOG("[SD-UPDATE] Verifying SHA-256...\n");
        if (!echoes_fw_sha256_file(SD_MMC, ECHOES_FW_IMAGE_PATH, actual) ||
            !echoes_fw_sha256_equal(actual, meta.sha256))
        {
            LOG("[SD-UPDATE] SHA-256 mismatch (expected %s, got %s)\n",
                meta.sha256, actual);
            _fw_quarantine("sha_mismatch");
            return;
        }
        LOG("[SD-UPDATE] SHA-256 OK\n");
    }
    else
    {
        LOG("[SD-UPDATE] /firmware.force present — skipping board/size/SHA checks\n");
    }

    {
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=start,from=%d,bytes=%lu",
                 FIRMWARE_BUILD, (unsigned long)size);
        telemetry_event(TELEM_FW, kv);
    }

    // Keep exactly one generation of backup. Do not drop the previous one until
    // the new image has completed Update.end(): a failed attempt must leave the
    // last good backup on the card.
    if (!Update.begin(size, U_FLASH))
    {
        // Usual causes: the image is bigger than the target OTA slot, or the
        // partition table has no inactive slot to write.
        LOG("[SD-UPDATE] Update.begin failed: %s\n", Update.errorString());
        char err[48], kv[96];
        _fw_err_text(Update.errorString(), err, sizeof(err));
        snprintf(kv, sizeof(kv), "ev=failed,step=begin,err=%s", err);
        telemetry_event(TELEM_FW, kv);
        telemetry_flush_now();
        _fw_quarantine("begin");
        return;
    }

    Update.onProgress(progresscallback);
    firmware = SD_MMC.open(ECHOES_FW_IMAGE_PATH, FILE_READ);
    if (!firmware)
    {
        LOG("[SD-UPDATE] Could not reopen /firmware.bin\n");
        _fw_quarantine("reopen");
        return;
    }
    size_t written = Update.writeStream(firmware);
    firmware.close();
    LOG("[SD-UPDATE] Wrote %u of %u bytes\n", (unsigned)written, (unsigned)size);

    if (written != size)
    {
        LOG("[SD-UPDATE] Short write — refusing to switch slots\n");
        _fw_quarantine("short_write");
        return;
    }

    if (!Update.end())
    {
        LOG("[SD-UPDATE] Update.end failed: %s\n", Update.errorString());
        char err[48], kv[96];
        _fw_err_text(Update.errorString(), err, sizeof(err));
        snprintf(kv, sizeof(kv), "ev=failed,step=end,err=%s", err);
        telemetry_event(TELEM_FW, kv);
        telemetry_flush_now();
        _fw_quarantine("end");
        return;
    }

    SD_MMC.remove(ECHOES_FW_ARM_PATH);
    SD_MMC.remove(ECHOES_FW_META_PATH);
    SD_MMC.remove(ECHOES_FW_FORCE_PATH);
    if (SD_MMC.remove(ECHOES_FW_BACKUP_PATH))
        LOG("[SD-UPDATE] Old /firmware.bak removed\n");
    if (SD_MMC.rename(ECHOES_FW_IMAGE_PATH, ECHOES_FW_BACKUP_PATH))
        LOG("[SD-UPDATE] Previous image kept as /firmware.bak\n");
    else
        LOG("[SD-UPDATE] Could not rename /firmware.bin to /firmware.bak\n");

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
