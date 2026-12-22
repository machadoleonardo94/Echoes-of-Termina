// N4 LITE SD updater.
//
// Runs from ota_1. The main app (ota_0) only selects this partition and reboots;
// this app reads /firmware.bin from the card, verifies it, and uses Update to
// write the inactive ota_0 slot. Update.end() validates the new image and
// selects ota_0, so the next boot is the new main app.
//
// This is deliberately not a general-purpose bootloader: no network, no audio,
// no UI. A failed write leaves ota_1 selected so the card can be retried; a
// bad image found before the erase is quarantined and the old main is booted.
//
// The V1 pins are mirrored here because this is a standalone app. Override the
// ECHOES_LITE_* macros when the same updater is ported to another product.
#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#include <Update.h>
#include <driver/rtc_io.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_task_wdt.h>
#include <mbedtls/sha256.h>

#ifndef ECHOES_BOARD_ID
#define ECHOES_BOARD_ID "echoes-v1-n4-lite"
#endif

#include "../../src/shared/firmware_image.h"

#ifndef ECHOES_LITE_LATCH_PIN
#define ECHOES_LITE_LATCH_PIN 13 // V1 latch
#endif
#ifndef ECHOES_LITE_SD_CLK
#define ECHOES_LITE_SD_CLK 14
#endif
#ifndef ECHOES_LITE_SD_CMD
#define ECHOES_LITE_SD_CMD 15
#endif
#ifndef ECHOES_LITE_SD_D0
#define ECHOES_LITE_SD_D0 2
#endif

static void latch_on_and_hold()
{
    // The main image also does this first; after a reset the gate would float.
    rtc_gpio_hold_dis((gpio_num_t)ECHOES_LITE_LATCH_PIN);
    pinMode(ECHOES_LITE_LATCH_PIN, OUTPUT);
    digitalWrite(ECHOES_LITE_LATCH_PIN, HIGH);
}

static void latch_hold_through_reset()
{
    digitalWrite(ECHOES_LITE_LATCH_PIN, HIGH);
    rtc_gpio_hold_en((gpio_num_t)ECHOES_LITE_LATCH_PIN);
}

static void progress_callback(size_t current, size_t total)
{
    static int last_bucket = -1;
    esp_task_wdt_reset();
    if (total == 0)
        return;
    const int bucket = (int)(100 * current / total) / 10;
    if (bucket != last_bucket)
    {
        last_bucket = bucket;
        Serial.printf("[N4-UPDATER] %d%%\n", bucket * 10);
    }
}

// A failure found before Update.begin() leaves ota_0 intact. Move the image out
// of the boot path and return to the old main app, matching the 8 MB behaviour.
static void quarantine_and_boot_main(const char *why)
{
    Update.abort();

    SD_MMC.remove(ECHOES_FW_BAD_PATH);
    bool moved = false;
    if (SD_MMC.exists(ECHOES_FW_IMAGE_PATH))
        moved = SD_MMC.rename(ECHOES_FW_IMAGE_PATH, ECHOES_FW_BAD_PATH);
    SD_MMC.remove(ECHOES_FW_META_PATH);
    SD_MMC.remove(ECHOES_FW_ARM_PATH);
    SD_MMC.remove(ECHOES_FW_FORCE_PATH);

    Serial.printf("[N4-UPDATER] Rejected (%s) — %s; booting ota_0\n",
                  why, moved ? "image moved to /firmware.bad" : "image removed");
}

static const esp_partition_t *find_main()
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    ESP_PARTITION_SUBTYPE_APP_OTA_0, "ota_0");
}

static void boot_main(const char *why)
{
    const esp_partition_t *main_app = find_main();
    if (main_app == nullptr)
    {
        Serial.println("[N4-UPDATER] no ota_0 main partition");
        return;
    }

    esp_err_t err = esp_ota_set_boot_partition(main_app);
    if (err != ESP_OK)
    {
        Serial.printf("[N4-UPDATER] ota_0 not bootable (%s); staying in updater\n",
                      esp_err_to_name(err));
        return;
    }

    Serial.printf("[N4-UPDATER] %s — rebooting into ota_0\n", why);
    latch_hold_through_reset();
    delay(100);
    ESP.restart();
}

void setup()
{
    latch_on_and_hold();

    Serial.begin(115200);
    Serial.println();
    Serial.printf("[N4-UPDATER] board %s\n", ECHOES_BOARD_ID);

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running == nullptr ||
        running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1)
    {
        // This is the guard against flashing the updater at 0x10000 and letting
        // it overwrite its own running slot.
        Serial.println("[N4-UPDATER] refusing: not running from ota_1");
        return;
    }

    const esp_partition_t *main_app = find_main();
    if (main_app == nullptr)
    {
        Serial.println("[N4-UPDATER] no ota_0 main partition");
        return;
    }

    SD_MMC.setPins(ECHOES_LITE_SD_CLK, ECHOES_LITE_SD_CMD, ECHOES_LITE_SD_D0);
    if (!SD_MMC.begin("/sdcard", true))
    {
        Serial.println("[N4-UPDATER] SD mount failed");
        boot_main("no SD card");
        return;
    }

    if (!SD_MMC.exists(ECHOES_FW_IMAGE_PATH))
    {
        Serial.println("[N4-UPDATER] no /firmware.bin");
        boot_main("nothing to install");
        return;
    }

    const bool forced = SD_MMC.exists(ECHOES_FW_FORCE_PATH);
    const bool armed = SD_MMC.exists(ECHOES_FW_ARM_PATH);
    if (!forced && !armed)
    {
        Serial.println("[N4-UPDATER] not armed (add /firmware.force)");
        boot_main("not armed");
        return;
    }

    File image = SD_MMC.open(ECHOES_FW_IMAGE_PATH, FILE_READ);
    if (!image)
    {
        Serial.println("[N4-UPDATER] could not open /firmware.bin");
        quarantine_and_boot_main("open_failed");
        boot_main("image open failed");
        return;
    }
    const size_t size = image.size();
    image.close();

    if (size == 0)
    {
        quarantine_and_boot_main("empty");
        boot_main("empty image");
        return;
    }
    if (size > main_app->size)
    {
        Serial.printf("[N4-UPDATER] image is %u bytes; ota_0 holds %u\n",
                      (unsigned)size, (unsigned)main_app->size);
        quarantine_and_boot_main("too_large");
        boot_main("image too large");
        return;
    }
    if (!echoes_fw_is_app_image(SD_MMC, ECHOES_FW_IMAGE_PATH))
    {
        quarantine_and_boot_main("not_app_image");
        boot_main("not an app image");
        return;
    }
    if (!echoes_fw_has_board_marker(SD_MMC, ECHOES_FW_IMAGE_PATH))
    {
        Serial.printf("[N4-UPDATER] image has no board marker for %s\n", ECHOES_BOARD_ID);
        quarantine_and_boot_main("wrong_board_marker");
        boot_main("wrong board marker");
        return;
    }

    EchoesFwMeta meta = EchoesFwMeta{};
    if (!forced)
    {
        if (!echoes_fw_meta_load(SD_MMC, meta))
        {
            quarantine_and_boot_main("no_meta");
            boot_main("metadata missing");
            return;
        }
        if (strcmp(meta.board, ECHOES_BOARD_ID) != 0)
        {
            Serial.printf("[N4-UPDATER] image board %s, this board %s\n",
                          meta.board, ECHOES_BOARD_ID);
            quarantine_and_boot_main("wrong_board");
            boot_main("wrong board");
            return;
        }
        if ((size_t)meta.bytes != size)
        {
            quarantine_and_boot_main("size_mismatch");
            boot_main("size mismatch");
            return;
        }
        if (!echoes_fw_sha256_valid(meta.sha256))
        {
            quarantine_and_boot_main("no_sha");
            boot_main("metadata has no SHA-256");
            return;
        }

        char actual[65] = {0};
        Serial.println("[N4-UPDATER] verifying SHA-256");
        if (!echoes_fw_sha256_file(SD_MMC, ECHOES_FW_IMAGE_PATH, actual) ||
            !echoes_fw_sha256_equal(actual, meta.sha256))
        {
            Serial.printf("[N4-UPDATER] SHA-256 mismatch (expected %s, got %s)\n",
                          meta.sha256, actual);
            quarantine_and_boot_main("sha_mismatch");
            boot_main("SHA-256 mismatch");
            return;
        }
        Serial.println("[N4-UPDATER] SHA-256 OK");
    }
    else
    {
        Serial.println("[N4-UPDATER] /firmware.force present — skipping metadata board/size/SHA checks");
    }

    Serial.printf("[N4-UPDATER] writing %u bytes to ota_0 at 0x%x\n",
                  (unsigned)size, (unsigned)main_app->address);

    if (!Update.begin(size, U_FLASH))
    {
        Serial.printf("[N4-UPDATER] Update.begin failed: %s\n", Update.errorString());
        quarantine_and_boot_main("begin");
        boot_main("update begin failed");
        return;
    }

    Update.onProgress(progress_callback);
    image = SD_MMC.open(ECHOES_FW_IMAGE_PATH, FILE_READ);
    if (!image)
    {
        Update.abort();
        Serial.println("[N4-UPDATER] could not reopen /firmware.bin; staying in updater");
        return;
    }

    const size_t written = Update.writeStream(image);
    image.close();
    Serial.printf("[N4-UPDATER] wrote %u of %u bytes\n",
                  (unsigned)written, (unsigned)size);
    if (written != size)
    {
        // The old ota_0 image may already be partly erased. ota_1 remains the
        // selected boot partition, so a power cycle retries from the card.
        Serial.println("[N4-UPDATER] short write — staying in updater for a retry");
        return;
    }

    if (!Update.end())
    {
        Serial.printf("[N4-UPDATER] Update.end failed: %s; staying in updater\n",
                      Update.errorString());
        return;
    }

    // Update.end() validated ota_0 and selected it. Drop the one-shot markers
    // before the reset so the new main app does not immediately come back here.
    SD_MMC.remove(ECHOES_FW_ARM_PATH);
    SD_MMC.remove(ECHOES_FW_FORCE_PATH);
    SD_MMC.remove(ECHOES_FW_META_PATH);
    SD_MMC.remove(ECHOES_FW_BACKUP_PATH);
    if (SD_MMC.rename(ECHOES_FW_IMAGE_PATH, ECHOES_FW_BACKUP_PATH))
        Serial.println("[N4-UPDATER] previous image kept as /firmware.bak");
    else
        Serial.println("[N4-UPDATER] could not rename /firmware.bin to /firmware.bak");

    Serial.println("[N4-UPDATER] update finished — rebooting into ota_0");
    latch_hold_through_reset();
    delay(100);
    ESP.restart();
}

void loop() {}
