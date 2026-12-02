#if !defined(SETUP_ESP32)
#define SETUP_ESP32

#include "shared/dependencies.h"
#include "components/ESP32/features/update_firmware_ota.h"
#include "driver/adc.h"
#include "esp_adc_cal.h"
#include "esp_heap_caps.h"
#include "components/ESP32/features/i2s_output_test.h"

esp_adc_cal_characteristics_t adc_cal;

// ── PSRAM: on or off, decided by the selected pinout ────────────────────────
// The module's 2 MB PSRAM chip is wired internally to GPIO16 (CS) and GPIO17
// (CLK). That is harmless when the board leaves those pins alone — the Echoes
// V2 map routes I2S and the microphone elsewhere — and fatal when a pinout
// claims them for I2S: the bit clock on GPIO17 becomes the PSRAM clock and every
// external RAM access comes back as garbage. That is exactly what the boot
// probes caught on Echoes V1: heap state healthy (TLSF handle 3F800014, 2045 KB
// free) right up to a2dp_sink.start(), then a garbage heap handle (0xFFFFFFFF)
// at bluedroid's first >4 KB malloc, i.e. inside BTE_InitStack.
//
// The board file's -DBOARD_HAS_PSRAM does NOT decide this: the prebuilt
// Arduino-ESP32 libraries always have CONFIG_SPIRAM=y, so initArduino() runs
// psramInit() on every ESP32 build. The core's only escape hatch is this weak
// hook (esp32-hal-psram.c line 42): returning false makes psramInit() bail out
// before it registers the external heap and before it enables "prefer external
// RAM above 4 KB". Where the pinout leaves GPIO16/17 alone we want stock
// behaviour, so the override only exists for the conflicting boards.
#if !PINOUT_PSRAM_AVAILABLE
extern "C" bool testSPIRAM(void) { return false; }
#endif

void setup_ESP32()
{
    LOG("[ESP32] SETUP STARTED!\n");

#if !PINOUT_PSRAM_AVAILABLE
    //* Belt and braces: with testSPIRAM() overridden, psramInit() never reaches
    //* heap_caps_malloc_extmem_enable(4096), so malloc already prefers internal
    //* RAM. Setting it explicitly means a >4 KB allocation can never be routed
    //* to the (unused) external heap by some other code path either.
    //* (size_t)-1 == MALLOC_DISABLE_EXTERNAL_ALLOCS.
    heap_caps_malloc_extmem_enable((size_t)-1);
#endif

    // The latch pin is the one line that decides whether the board stays powered
    // after the touch is released: a map that names the wrong GPIO leaves the PMOS
    // hold branch open and the board only runs while the button's diode feeds Q2.
    // The strip pin is the other one a revision mix-up silently breaks. Logging
    // both, plus the button, makes a mismatch visible in the first five lines of
    // every field log instead of looking like a power fault.
    LOG("[PINOUT] %s — PSRAM %s | latch IO%d, button IO%d, LED IO%d\n", PINOUT_NAME,
        PINOUT_PSRAM_AVAILABLE ? "enabled" : "disabled",
        (int)latch, (int)button, (int)Mask_output);

    //* Heap census — deliberately only calls that never dereference a TLSF
    //* control block, so this stays safe even if a heap handle is corrupt.
    LOG("[HEAP] malloc-visible %u KB | internal %u KB\n",
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_DEFAULT) / 1024),
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    LOG("[HEAP] spiram free %u KB of %u KB | psramFound=%d psramSize=%u KB\n",
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
        (unsigned)(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024),
        (int)psramFound(),
        (unsigned)(ESP.getPsramSize() / 1024));

    //* Setup Watchdog — 60 s, panic.
    //* The timeout is a STALL detector, not a duration limit. Every path that can
    //* legitimately spend longer than a few seconds feeds it as it goes: upload and
    //* download chunks, firmware staging, the SHA-256 read, the stress ramp, the SD
    //* benchmark. Nothing in the firmware is designed to hold the loop for more
    //* than ~10 s, so 60 s is six times the worst intended block.
    //* The case it exists for: a client that stops sending mid-upload without
    //* closing the socket. WebServer::_uploadReadByte() waits forever there
    //* ("while(!client.available() && client.connected()) delay(2)"), no other
    //* timer is running, and this is the only thing that gets the board back.
    //* It used to be 180 s — sized for the 2 MB firmware stage — which is far too
    //* long to leave the audio path and the buttons dead.
    esp_task_wdt_init(60, true);
    esp_task_wdt_add(NULL);

    //* OTA is NOT started here. This function runs before any WiFi init, and
    //* ArduinoOTA::begin() creates a lwIP socket, which asserts ("Invalid mbox")
    //* until esp_netif_init() has run — i.e. until WiFi.mode()/WiFi.begin().
    //* It is started from setup_wifi_mode(), once the board is actually
    //* connected. See components/ESP32/features/update_firmware_ota.h.

    adc1_config_width(ADC_WIDTH_BIT_12);
    adc1_config_channel_atten(ADC1_CHANNEL_0, ADC_ATTEN_DB_12);
    esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_12, ADC_WIDTH_BIT_12, 1100, &adc_cal);

    LOG("[ESP32] SETUP FINISHED!\n");
}

void setup_GPIOs()
{
    LOG("[GPIO] SETUP STARTED!\n");

    // prog_switch (GPIO 0) is configured in setup_button_interrupt()

    LOG("[GPIO] SETUP FINISHED!\n");
}

#endif // SETUP_ESP32