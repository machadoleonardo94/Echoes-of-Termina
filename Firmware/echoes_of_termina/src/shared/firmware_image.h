//? ------------------------------------------------------------------------------------------
//*! Firmware image helpers — shared by the portal (staging) and the boot-time updater.
//*!
//*  Paths:
//*    /firmware.bin    app-only image, staged by the console
//*    /firmware.meta   JSON sidecar written by the device at the end of a successful stage
//*    /firmware.apply  intent marker written by POST /api/firmware/apply; without it a
//*                     staged image is never flashed
//*    /firmware.force  manual recovery override: apply without metadata (bench/UART-less)
//*    /firmware.bak    the image that was replaced (one generation, for inspection)
//*    /firmware.bad    an image that failed verification; ignored on every boot
//*!
//*  The metadata is small, fixed JSON written by this firmware, so it is parsed with a
//*  targeted finder instead of pulling in a JSON library. Do not feed it untrusted JSON.
//? ------------------------------------------------------------------------------------------

#ifndef ECHOES_FIRMWARE_IMAGE_H
#define ECHOES_FIRMWARE_IMAGE_H

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <Arduino.h>
#include <FS.h>
#include <esp_task_wdt.h>
#include <mbedtls/sha256.h>
#include "firmware_identity.h"

#define ECHOES_FW_IMAGE_PATH "/firmware.bin"
#define ECHOES_FW_PART_PATH "/firmware.part"
#define ECHOES_FW_META_PATH "/firmware.meta"
#define ECHOES_FW_META_PART_PATH "/firmware.meta.part"
#define ECHOES_FW_ARM_PATH "/firmware.apply"
#define ECHOES_FW_FORCE_PATH "/firmware.force"
#define ECHOES_FW_BACKUP_PATH "/firmware.bak"
#define ECHOES_FW_BAD_PATH "/firmware.bad"

struct EchoesFwMeta
{
    bool present;   // /firmware.meta exists
    bool valid;     // board + bytes were readable
    char board[40];
    char version[32];
    uint32_t build;
    uint32_t bytes;
    char sha256[65]; // empty when the sidecar has no hash
};

// Locate `"key" :` and return a pointer just past the colon, or nullptr.
static const char *echoes_fw_json_value(const char *json, const char *key)
{
    if (json == nullptr || key == nullptr)
        return nullptr;

    char pattern[48];
    int n = snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    if (n <= 0 || (size_t)n >= sizeof(pattern))
        return nullptr;

    const char *p = strstr(json, pattern);
    if (p == nullptr)
        return nullptr;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != ':')
        return nullptr;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

static bool echoes_fw_json_string(const char *json, const char *key, char *out, size_t out_n)
{
    if (out == nullptr || out_n == 0)
        return false;
    out[0] = '\0';

    const char *p = echoes_fw_json_value(json, key);
    if (p == nullptr || *p != '"')
        return false;
    p++;
    const char *end = strchr(p, '"');
    if (end == nullptr)
        return false;

    size_t len = (size_t)(end - p);
    if (len >= out_n)
        len = out_n - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    return true;
}

static bool echoes_fw_json_uint(const char *json, const char *key, uint32_t &out)
{
    const char *p = echoes_fw_json_value(json, key);
    if (p == nullptr || !isdigit((unsigned char)*p))
        return false;

    char *end = nullptr;
    unsigned long value = strtoul(p, &end, 10);
    if (end == p)
        return false;
    out = (uint32_t)value;
    return true;
}

// Returns false when the file is absent or unreadable. `meta.present` still tells the
// caller which of the two happened.
static bool echoes_fw_meta_load(fs::FS &fs, EchoesFwMeta &meta)
{
    meta = EchoesFwMeta{};
    File file = fs.open(ECHOES_FW_META_PATH, FILE_READ);
    if (!file)
        return false;

    meta.present = true;
    char buf[512];
    size_t len = file.readBytes(buf, sizeof(buf) - 1);
    buf[len] = '\0';
    file.close();

    bool have_board = echoes_fw_json_string(buf, "board", meta.board, sizeof(meta.board));
    bool have_bytes = echoes_fw_json_uint(buf, "bytes", meta.bytes);
    echoes_fw_json_uint(buf, "build", meta.build);
    echoes_fw_json_string(buf, "version", meta.version, sizeof(meta.version));
    if (!echoes_fw_json_string(buf, "sha256", meta.sha256, sizeof(meta.sha256)))
        meta.sha256[0] = '\0';

    meta.valid = have_board && have_bytes && meta.bytes > 0 && meta.board[0] != '\0';
    return meta.valid;
}

static bool echoes_fw_meta_save_to(fs::FS &fs, const char *path, const EchoesFwMeta &meta)
{
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
                     "{\"schema\":1,\"board\":\"%s\",\"version\":\"%s\","
                     "\"build\":%lu,\"bytes\":%lu,\"sha256\":\"%s\"}\n",
                     meta.board, meta.version, (unsigned long)meta.build,
                     (unsigned long)meta.bytes, meta.sha256);
    if (n <= 0 || (size_t)n >= sizeof(buf))
        return false;

    File file = fs.open(path, FILE_WRITE);
    if (!file)
        return false;
    size_t written = file.write((const uint8_t *)buf, (size_t)n);
    file.close();
    return written == (size_t)n;
}

static bool echoes_fw_meta_save(fs::FS &fs, const EchoesFwMeta &meta)
{
    return echoes_fw_meta_save_to(fs, ECHOES_FW_META_PATH, meta);
}

// Incremental SHA-256 for the upload handler and the boot-time verifier. The ESP32
// mbedTLS implementation uses the hardware SHA accelerator, so a 2 MB image is cheap.
struct EchoesFwSha256
{
    mbedtls_sha256_context ctx;
    bool active = false;

    void begin()
    {
        mbedtls_sha256_init(&ctx);
        mbedtls_sha256_starts_ret(&ctx, 0);
        active = true;
    }

    void update(const uint8_t *data, size_t len)
    {
        if (active && data != nullptr && len > 0)
            mbedtls_sha256_update_ret(&ctx, data, len);
    }

    void abort()
    {
        if (active)
        {
            mbedtls_sha256_free(&ctx);
            active = false;
        }
    }

    bool finish(char out[65])
    {
        if (!active)
            return false;
        uint8_t digest[32];
        int rc = mbedtls_sha256_finish_ret(&ctx, digest);
        mbedtls_sha256_free(&ctx);
        active = false;
        if (rc != 0)
            return false;
        for (size_t i = 0; i < sizeof(digest); i++)
            snprintf(out + (i * 2), 3, "%02x", digest[i]);
        out[64] = '\0';
        return true;
    }
};

static bool echoes_fw_sha256_valid(const char *hex)
{
    if (hex == nullptr || strlen(hex) != 64)
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!isxdigit((unsigned char)hex[i]))
            return false;
    return true;
}

static bool echoes_fw_sha256_equal(const char *a, const char *b)
{
    if (!echoes_fw_sha256_valid(a) || !echoes_fw_sha256_valid(b))
        return false;
    for (size_t i = 0; i < 64; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    return true;
}

// Hash a file already on the SD card. Used to verify a staged image before arming it and
// again at boot, so corruption between the two cannot reach the flash.
static bool echoes_fw_sha256_file(fs::FS &fs, const char *path, char out[65])
{
    File file = fs.open(path, FILE_READ);
    if (!file)
        return false;

    EchoesFwSha256 sha;
    sha.begin();
    uint8_t buf[1024];
    size_t total = 0;
    for (;;)
    {
        size_t n = file.read(buf, sizeof(buf));
        if (n == 0)
            break;
        sha.update(buf, n);
        total += n;
        if ((total & 0xFFFF) == 0)
            esp_task_wdt_reset();
    }
    file.close();
    return total > 0 && sha.finish(out);
}

// An ESP32 app-only image starts with the 0xE9 magic, names the ESP32 chip at
// offset 12, and carries the application descriptor at 0x20 (magic 0xABCD5432,
// little-endian). A merged image starts with the bootloader instead, so rejecting
// it here prevents installing it into an app slot.
static bool echoes_fw_is_app_image(fs::FS &fs, const char *path)
{
    File file = fs.open(path, FILE_READ);
    if (!file)
        return false;
    uint8_t header[0x24];
    size_t n = file.read(header, sizeof(header));
    file.close();
    if (n < sizeof(header))
        return false;
    return header[0] == 0xE9 &&
           header[12] == 0x00 && header[13] == 0x00 &&
           header[0x20] == 0x32 && header[0x21] == 0x54 &&
           header[0x22] == 0xCD && header[0x23] == 0xAB;
}

// The app image carries its board ID as a literal, so recovery can verify the
// target without trusting /firmware.meta (which came from the browser).
static bool echoes_fw_has_board_marker(fs::FS &fs, const char *path)
{
    static const char kMarker[] = ECHOES_FW_BOARD_MARKER;
    const size_t marker_len = sizeof(kMarker) - 1;
    File image = fs.open(path, FILE_READ);
    if (!image)
        return false;

    char buf[1024 + sizeof(kMarker) - 1];
    size_t carry = 0;
    bool found = false;
    for (;;)
    {
        const size_t n = image.read((uint8_t *)buf + carry, sizeof(buf) - carry);
        if (n == 0)
            break;

        const size_t total = carry + n;
        for (size_t i = 0; i + marker_len <= total; i++)
        {
            if (memcmp(buf + i, kMarker, marker_len) == 0)
            {
                found = true;
                break;
            }
        }
        if (found)
            break;

        if (total < marker_len - 1)
        {
            carry = total;
            continue;
        }
        carry = marker_len - 1;
        memmove(buf, buf + total - carry, carry);
    }
    image.close();
    return found;
}

// Keep a metadata token safe for the fixed JSON writer: version strings come from a
// manifest, which is input, and a stray quote must not corrupt /firmware.meta.
static void echoes_fw_copy_token(char *dst, size_t dst_n, const char *src)
{
    if (dst == nullptr || dst_n == 0)
        return;
    size_t j = 0;
    for (size_t i = 0; src != nullptr && src[i] != '\0' && j + 1 < dst_n; i++)
    {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '.' || c == '-' || c == '_' || c == '+')
            dst[j++] = (char)c;
    }
    dst[j] = '\0';
}

#endif // ECHOES_FIRMWARE_IMAGE_H
