#if !defined(PROJECT_GLOBAL_OBJECTS)
#define PROJECT_GLOBAL_OBJECTS

#include "shared/dependencies.h"
#include "pinout.h"

//* ---------------------- GLOBAL OBJECT INSTANCES ----------------------

// Bluetooth A2DP sink (receives audio from a paired device)
BluetoothA2DPSink a2dp_sink;

// FTP server (power-user file management over the network). Compiled out with
// PORTAL_ENABLE_FTP=0 (the default): the object alone costs ~3 KB of .bss even
// when it is never started. See shared/dependencies.h.
#if PORTAL_ENABLE_FTP
FtpServer ftpSrv;
#endif

//* Preferences (NVS)
Preferences internal_storage;

//* Addressable LEDs
//
// The strip length is a RUNTIME setting (see services/led_config.h), because the
// same firmware drives either the 28-LED Majora mask or a 28..200-LED strip. That
// splits the old single constant into three things:
//
//   MAJORA_MAX_LEDS          compile-time array bound. Every per-LED buffer is
//                            sized with this, so it can never be overrun by a
//                            configured count. NOT a transmit length.
//   MAJORA_LED_COUNT_DEFAULT boot default when NVS holds no setting; also the
//                            constructor argument below, which only seeds the
//                            initial allocation (updateLength() replaces it).
//                            28 is Majora, the product. The 144/200 strip is the
//                            special case and sets its count through NVS/UI: the
//                            boot self-test calls show() at this default, and
//                            Adafruit's RMT buffer never shrinks, so a 144
//                            default would commit 13.8 KB on every 28-LED unit.
//   majora_led_count         the live count (shared/variables.h). This is what
//                            every loop, bound check and wildcard must use.
//
// Why the NeoPixel object is not simply constructed at MAX: show() transmits
// numLEDs pixels, and a WS2812 frame costs ~29 us per LED (Adafruit's ESP32 path
// drives the RMT peripheral and blocks for the whole frame — esp.c:107). A
// 200-LED object would therefore spend ~6 ms per show() even for the 28-LED mask.
// updateLength() is called at boot with the configured count so the transmit
// length matches the hardware actually attached.
#define MAJORA_MAX_LEDS 200
#ifndef MAJORA_LED_COUNT_DEFAULT
#define MAJORA_LED_COUNT_DEFAULT 28
#endif
Adafruit_NeoPixel majora(MAJORA_LED_COUNT_DEFAULT, Mask_output, NEO_RGB + NEO_KHZ800); // 5mm PTH LEDs on Majora's Mask

#endif // PROJECT_GLOBAL_OBJECTS
