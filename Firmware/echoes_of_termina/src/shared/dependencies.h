//? ------------------------------------------------------------------------------------------
//*! This file contains all the common definitions and includes for the project.
//? ------------------------------------------------------------------------------------------

#ifndef PROJECT_GLOBAL_DEPENDENCIES
#define PROJECT_GLOBAL_DEPENDENCIES

#define FIRMWARE_BUILD 19

//? ---------------------- Feature switches --------------------------
// FTP server (SD file management over the network). Off by default: the portal
// covers file management, and the server costs ~3 KB of static RAM plus SD
// bandwidth the audio path needs. Enable with -DPORTAL_ENABLE_FTP=1.
// Declared here because library_objects.h (the FtpServer instance) and the
// dependency list are both compiled before wifi_portal.h reads it.
#ifndef PORTAL_ENABLE_FTP
#define PORTAL_ENABLE_FTP 0
#endif

//? ---------------------- Flash budget / OTA --------------------------
//* A 4 MB (N4) module cannot hold two app slots at this image size: the 0.8.0
//* build is ~2.08 MB and a dual-slot 4 MB table gives at most ~1.94 MB per
//* slot. The low-budget target therefore runs a single `factory` app partition
//* and sets -DECHOES_NO_OTA=1, which compiles out:
//*   • ArduinoOTA (update_firmware_ota.h),
//*   • the boot-time /firmware.bin drop-in update (components/SDCARD/setup.h),
//*   • POST /api/stage-firmware (services/wifi_portal.h).
//* Update.h itself has no inactive slot to write, so keeping any of those paths
//* would only fail at runtime. Such boards are flashed over UART; see
//* docs/four-mb-n4.md.
#if defined(ECHOES_NO_OTA) && ECHOES_NO_OTA
#define ECHOES_OTA 0
#else
#define ECHOES_OTA 1
#endif

//? ---------------------- Framework --------------------------
#include <Arduino.h>

//* ----------------------- SHARED ----------------------------
//* Constants
#include "constants.h"
//* Pinout
#include "pinout.h"

//* ---------------------- Libraries --------------------------
//* WiFi
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>
//* mDNS (so the portal is reachable at http://echoes.local)
#include <ESPmDNS.h>
//* Watchdog
#include <esp_task_wdt.h>
//* Non-volatile Storage
#include <Preferences.h>
#include <LittleFS.h>
//* SD Card
#include <SPI.h>
#include <FS.h>
#include <SD_MMC.h>
#if ECHOES_OTA
#include <Update.h>
#endif
//* FTP server (serves SD_MMC; storage type selected via build flags in platformio.ini)
#if PORTAL_ENABLE_FTP
#include <SimpleFTPServer.h>
#endif
//* Timezone
#include <time.h>
//* Bluetooth A2DP audio (sink)
#include <BluetoothA2DPSink.h>
//* MP3/AAC/FLAC decoder + I2S audio player (ESP32-audioI2S)
#include <Audio.h>
//* Fancy LED WS2812B
#include <Adafruit_NeoPixel.h>
//* I2C 0.96" Screen
#include <Wire.h>
//* Over the Air update — needs an inactive app slot, so the 4 MB build leaves
//* the library (and Update.h above) out entirely. See ECHOES_OTA.
#if ECHOES_OTA
#include <ArduinoOTA.h>
#endif

//* Library Objects
// After libraries, before functions
#include "library_objects.h"
//* Variables
#include "variables.h"

//* Serial log layer. Included here, before every component and service, so all
//* of their definitions see LOG()/logf(). It only needs Arduino.h and time.h,
//* both already included above. See services/log_serial.h for the format and
//* for why this is not a `#define Serial` shim.
#include "services/log_serial.h"

//* Telemetry API — the opt-in event log on the SD card. Declarations only: the
//* implementation is included after power_saving.h, because it reads the audio
//* and lightshow state to decide when a flush is safe. See services/telemetry.h.
#include "services/telemetry_api.h"

//* ---------------------- PROJECT FIRMWARE IMPLEMENTATIONS --------------------------
//* Utilities:
// If any
//* Components:
#include "components/ESP32/setup.h"
#include "components/SDCARD/setup.h"

//* Services:
#include "services/serial_outputs.h"
// Diagnostics for the boot-time heap corruption (temporary)
#include "services/heap_probe.h"
// The cue vocabulary (kinds + the two entry points) on its own, BEFORE the services
// that request a state cue: the WiFiManager portal callback lives in wifi_settings.h
// and mode_manager.h announces the Bluetooth state right after a2dp_sink.start(), and
// both of them are compiled before audio_cues.h can be. See audio_cues_api.h.
#include "services/audio_cues_api.h"
#include "services/wifi_settings.h"
#include "services/led_scripts.h"
// LED strip configuration (runtime count + brightness ceiling). Must precede
// lightshow.h, which walks the strip with the configured count.
#include "services/led_config.h"
// UI feedback overlay — the strip as the interface's answer. Before lightshow.h
// and led_animations.h on purpose: both of them stand down while the overlay owns
// the strip, so they need ui_feedback_active() above them.
#include "services/ui_feedback.h"
// Lightshow engine — must precede wifi_portal.h, which attaches shows to audio
#include "services/lightshow.h"
// Generated LED animations (PCM tap + envelope). After lightshow.h, which it
// yields to, and before wifi_portal.h, which pumps it.
#include "services/led_animations.h"
#include "services/wifi_portal.h"
#include "services/mode_manager.h"
// Button input (pin levels → gestures) and the action layer that binds gestures
// to features. buttons.h is the state machine, controls.h the interface; both
// come after wifi_portal.h and mode_manager.h because the actions they call live
// there.
#include "services/buttons.h"
// Standby monitor. After buttons.h so a light-sleep wake can re-arm the button
// state machine, and before controls.h, which consumes its wake guard.
#include "services/power_saving.h"
// Telemetry implementation. After power_saving.h (which phase 3 will instrument)
// and after wifi_portal.h / lightshow.h, whose audio and show state it reads to
// decide whether a flush is safe.
#include "services/telemetry.h"
// The two answer channels the interface uses: tones mixed into the Bluetooth
// stream (audio_cues.h) and the strip overlay (ui_feedback.h, included above the
// LED renderers so they can yield to it). Both are called by controls.h.
#include "services/audio_cues.h"
#include "services/controls.h"
#include "services/readings.h"

#endif