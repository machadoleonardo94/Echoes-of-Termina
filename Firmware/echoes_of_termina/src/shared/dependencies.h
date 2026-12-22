//? ------------------------------------------------------------------------------------------
//*! This file contains all the common definitions and includes for the project.
//? ------------------------------------------------------------------------------------------

#ifndef PROJECT_GLOBAL_DEPENDENCIES
#define PROJECT_GLOBAL_DEPENDENCIES

//? ---------------------- Firmware identity --------------------------
//* Board ID, version, build number and ECHOES_OTA. Included first because the feature
//* switches below and /api/info both need the OTA capability before any library is loaded.
#include "firmware_identity.h"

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
//* A 4 MB (N4) module cannot hold two app slots at this image size: the build is ~2.2 MB
//* and a dual-slot 4 MB table gives at most ~1.94 MB per slot. The low-budget target
//* therefore runs a single `factory` app partition and sets -DECHOES_NO_OTA=1, which
//* compiles out:
//*   • ArduinoOTA (update_firmware_ota.h),
//*   • the boot-time /firmware.bin drop-in update (components/SDCARD/setup.h),
//*   • POST /api/stage-firmware, POST /api/firmware/apply and GET /api/firmware's
//*     staged-image detail (services/wifi_portal.h).
//* Echoes V1 N8 and Echoes V2 keep the dual-slot path. ECHOES_OTA itself is
//* derived in firmware_identity.h, before this file needs it.
//* The N4 LITE build is a separate 4 MB layout with ota_0 as the main app and a
//* 512 KB ota_1 updater. It sets -DECHOES_SD_RECOVERY=1: the main app stages an
//* upload on SD, marks ota_1 bootable and restarts, and the updater does the
//* actual flash write.

//? ---------------------- Framework --------------------------
#include <Arduino.h>

//* ----------------------- SHARED ----------------------------
//* Constants
#include "constants.h"
//* Pinout
#include "pinout.h"

//* ---------------------- Libraries --------------------------
//* WiFi. No WiFiManager: services/net_manager.h owns the radio (AP from boot, polled
//* station attempt) — see docs/gesture-map-v3.md §8.1 package 3.
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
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
#include <mbedtls/sha256.h>
//* Firmware image helpers: paths, metadata JSON, SHA-256 and the app-image sanity check.
//* Header-only and only compiled when an inactive OTA slot exists.
#include "firmware_image.h"
#endif
//* LITE staging and recovery hand-off: the main app needs the shared image/meta/
//* SHA helpers and the partition API to select the updater, but not Update.h — it
//* still never writes flash itself.
#if ECHOES_SD_RECOVERY
#include <esp_err.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include "firmware_image.h"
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

//* Battery gauge — the held state of charge shown on the console. Early here
//* because wifi_portal.h, power_saving.h and telemetry.h all feed or read it.
//* See services/battery_gauge.h and docs/battery-run-2026-12-08-findings.md §3.5.
#include "services/battery_gauge.h"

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
// that request a state cue: net_manager.h announces the AP and the association, and
// mode_manager.h announces the Bluetooth state right after a2dp_sink.start(), both
// compiled before audio_cues.h can be. See audio_cues_api.h.
#include "services/audio_cues_api.h"
// The network's declarations, before everything that brings the radio back:
// power_saving.h (wake) and controls.h (4 s) call net_restore(), and the
// implementation can only live after the portal it starts. See net_api.h.
#include "services/net_api.h"
// The console's one request into mode_manager.h, which is compiled after the portal
// (the mode enum cannot be forward-declared). See mode_api.h.
#include "services/mode_api.h"
#include "services/led_scripts.h"
// LED strip configuration (runtime count + brightness ceiling). Must precede
// lightshow.h, which walks the strip with the configured count.
#include "services/led_config.h"
// 28- and 12-LED mask layout presets. Before ui_feedback.h, whose "Test layout"
// overlay walks the same band tables, and before led_animations.h, which applies
// them to the FFT. See services/led_layout.h.
#include "services/led_layout.h"
// UI feedback overlay — the strip as the interface's answer. Before lightshow.h
// and led_animations.h on purpose: both of them stand down while the overlay owns
// the strip, so they need ui_feedback_active() above them.
#include "services/ui_feedback.h"
// Lightshow engine — must precede wifi_portal.h, which attaches shows to audio
#include "services/lightshow.h"
// Generated LED animations (PCM tap + envelope). After lightshow.h, which it
// yields to, and before wifi_portal.h, which pumps it.
#include "services/led_animations.h"
// Power stress test: the interface is separate from the implementation, which needs
// readings.h/controls.h/telemetry.h and is included at the end. services/wifi_portal.h
// offers the bench card and calls the request; main.cpp calls the loop/boot hooks.
#include "services/stress_test_api.h"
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
// The network implementation. After the portal (it starts it) and after
// power_saving.h (whose wake path calls net_restore), and before controls.h, which
// calls net_restore from the 4 s gesture. Declarations live in net_api.h.
#include "services/net_manager.h"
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
// Power stress test implementation. After readings.h (ADC), controls.h (the button
// handler it re-arms), telemetry.h (the STRESS event) and net_manager.h
// (net_restore / wifi_disable_for_show / audio_stop_all). Compiles to stubs unless
// -DSTRESS_TEST=1.
#include "services/stress_test.h"

#endif
