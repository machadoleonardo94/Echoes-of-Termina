#include "shared/dependencies.h"
#include <driver/rtc_io.h>

/*--------------------------------------------------------------------------------------|
| Echoes of Termina firmware, 2026.                                                     |
| This project covers V1, V2 and V3 boards.                                             |
| Core features:                                                                        |
|  - Stereo audio playback via I2S DAC (MAX98357A)                                      |
|  - Audio capture via I2S ADC (INMP441)                                                |
|  - Ws2812 LED strip control with configurable animations (up to 200 LEDs)             |
|  - Bluetooth support for A2DP streaming                                               |
|  - Wi-Fi console for configuration and diagnostics                                    |
|  - microSD card for storage and logging                                               |
|  - Power management with PMOS latch and RTC hold                                      |
|  - Telemetry for debugging and performance monitoring (opt-in)                        |
|  - Alarm (when NTP timesource is available)                                           |
|  - Web radio                                                                          |
| Known V1 limitations:                                                                 |
|  - Power traces are too thin                                                          |
|  - No PSRAM, as I've messed up the pinout and used the 16/17 IOs for I2S speaker.     |
|  - Memory-constrained and streams may stutter                                         |
|  - No microphone support                                                              |
|  - No power source sense                                                              |
|  - No second button                                                                   |
|  - Time source depends on NTP, so cold boots have no valid time until Wi-Fi connects  |
|  - Bad SDcard may trip the AP2112K 3V3 regulator and prevent boot.                    |
|  - No power input limits, may trip weak charge ports                                  |
|  - System supply draws from TP4056 output. Missing battery limits the system to 500mA |
|  - Power mux and SS14 diode limit speakers to 1 A when USB present.                   |
|  - SS14 diode reduces AP2112K supply by 0.3 V, brownouts are common on low battery.   |
| V2 improvements:                                                                      |
|  - Power traces are thicker                                                           |
|  - Power path blocks battery drain when USB is present so charger reaches EoC         |
|  - PSRAM is available, so the firmware can use more memory                            |
|  - Microphone support is added (opt-in)                                               |
|  - Power source sense is added (the rail can be detected)                             |
|  - Second button is added                                                             |
|  - Battery voltage sense added                                                        |
| V3 is just V2 in a different form factor                                              |
|--------------------------------------------------------------------------------------*/

void setup()
{
  //* --- POWER LATCH, FIRST ---
  //* The board is held on by a PMOS latch whose gate must be re-asserted as soon
  //* as the digital domain comes back, or the rail drops out from under a reset.
#if PINOUT_LATCH_RTC
  rtc_gpio_hold_dis((gpio_num_t)latch); // Release any hold from previous restart
#endif
  pinMode(latch, OUTPUT);
  digitalWrite(latch, HIGH); // Latch power on

  //* --- SERIAL BEGIN ---
  //* Begin serial communication with Serial Monitor.
  log_begin(115200);

  LOG("\n---------------------------------------------------\n");
  LOG("------------------ Void Setup  --------------------\n");
  LOG("---------------------------------------------------\n");

  //* When the device cold boots, wait for the supply rails to settle.
  //* Skip at 2s in case button isn't released
  delay(150); // Wait for the rail to settle before touching anything else
  pinMode(button, INPUT_PULLDOWN);
  while (digitalRead(button) && millis() < 2000)
    delay(1);

  //* Reset reason and boot counter, before anything else can reset the board.
  //* The record itself waits in RAM until the clock and the SD card exist.
  telemetry_boot_capture();

  //* Check docs/gesture-map-v3.md §3.2 and services/buttons.h.
  buttons_begin(on_button_event);
  delay(100);
  heap_probe("button+delay");

  setup_ESP32(); //* Enables watchdog
  heap_probe("setup_ESP32");
  clock_begin();        //* Restore TZ and the last known time before anything logs timestamps
  alarm_begin();        //* Load the persisted alarm (enabled, HH:MM, source)
  power_saving_begin(); //* Arm the standby monitor (5 min radios, 30 min light sleep)
  setup_GPIOs();        //* Configures GPIOs

  majora.begin();

  //* Strip length + brightness ceiling from NVS (falls back to the compile-time
  //* default). MUST run before the FIRST show() anywhere: Adafruit's ESP32 driver
  //* grows its RMT encoding buffer to the largest frame ever transmitted and never
  //* shrinks it (esp.c:54-61, ~96 bytes per LED), so one 200-LED frame permanently
  //* commits ~18.8 KB — and equally, a show() at the default length on a 28-LED
  //* mask would waste 13.5 KB. There is deliberately no show() before this line.
  //* See services/led_config.h.
  apply_led_config();

  //* Which generated animation (if any) runs for songs with no .echoes show.
  //* Off by default: with it off, the PCM tap costs nothing on the audio path.
  apply_led_anim_config();

  Wire.begin(i2c_sda, i2c_scl);
  LOG("[I2C] initialized (SDA=%d, SCL=%d)\n", i2c_sda, i2c_scl);
  heap_probe("Wire.begin");

  setup_SDCARD(); //* Initializes SD card
  heap_probe("setup_SDCARD");
  telemetry_begin(); //* /Echoes/logs dir, enable flag, footprint (opt-in)
  //* Finalise a power-stress run that a reset ended: the NVS curve is complete, so
  //* this writes the SD report and the daily STRESS line before the radio comes up.
  //* No-op unless a bench build (-DSTRESS_TEST=1) and a run flag were found.
  stress_test_boot();

  //* A brownout boot on a cell that is actually done stops here, before the radio.
  //* setup_SDCARD + telemetry_begin have run, so the record can be written; the
  //* mode block has not, so nothing has started the WiFi calibration spike that
  //* makes a flat cell brown out again. Does not return when the gate fires.
  power_boot_guard();

  //* A staged, armed firmware image is applied here, before WiFi, I2S or the
  //* decoder have claimed any RAM. "Armed" means the console wrote
  //* /firmware.apply; a bin that was only uploaded is left alone. Ignored when the
  //* file is absent, so the ordinary boot path never touches flash.
  //* See updatefromSD() in components/SDCARD/setup.h. The 4 MB build has no
  //* inactive slot, so that function only reports the file and sets it aside
  //* (see docs/four-mb-n4.md); the call site is the same on every board.
  // No card means no filesystem; asking SD_MMC here only logs a VFS error.
  if (sdcard && SD_MMC.exists("/firmware.bin"))
    updatefromSD();

  //* Raw I2S output self-test — must run before a mode claims I2S_NUM_0
  //* (enable with -DI2S_TEST_BEEP=1)
  i2s_output_test();

  //* --- MODE SELECTION ---
  //* Mode is read from NVS. Triple-click PROG at runtime to switch.
  active_mode = load_mode();
  heap_probe("load_mode");

  if (active_mode == MODE_BLUETOOTH)
    setup_bluetooth_mode();
  else
    setup_wifi_mode();

  heap_probe("mode setup done");

  //* Control layer: needs the mode to be up (it pushes the saved volume into
  //* whichever backend came up, and subscribes to the phone's transport state in
  //* Bluetooth mode). Gestures are meaningless before this runs, so it is the
  //* last thing setup() does.
  controls_begin();

  LOG("\n---------------------------------------------------\n");
  LOG("----------------  END OF SETUP --------------------\n");
  LOG("---------------------------------------------------\n");
  esp_task_wdt_reset();
}

// A loop pass is normally single-digit milliseconds. A stage that takes more
// than a second is the class of fault that starves the audio pump and made the
// 2026-11-28 log look like a radio stall: the stream froze, but the periodic
// [AUDIO] probe was missing for 27 s, i.e. the loop itself was not running.
// One line names the stage that blocked, which is the difference between "the
// library's retry is stuck" and "a console response is stuck in a send()".
//
// `exclude_ms` is for a stage that deliberately stops the CPU: the power stage
// arms a 10 s light sleep, and counting that as a block wrote one line per
// standby cycle (field log 2026-11-28 18:34-18:38). The sleep duration is
// subtracted; any real block around it still shows.
#define LOOP_STAGE_WARN_MS 1000UL

static void loop_stage(const char *name, uint32_t t0, uint32_t exclude_ms = 0)
{
  uint32_t dt = millis() - t0;
  dt = (dt > exclude_ms) ? (dt - exclude_ms) : 0;
  if (dt >= LOOP_STAGE_WARN_MS)
    LOG("[LOOP] %s blocked %u ms (heap %u KB)\n", name, (unsigned)dt,
        (unsigned)(ESP.getFreeHeap() / 1024));
}

void loop()
{
  uint32_t t_stage = millis();
  // Only pump OTA while its server is actually listening: in Bluetooth mode the
  // radio is off and ArduinoOTA was never started, and after a standalone show
  // tears WiFi down the UDP socket is gone (see stop_OTA()).
  // The 4 MB build has no OTA slot at all, so the library is not even included
  // (ECHOES_OTA, shared/dependencies.h) — see docs/four-mb-n4.md.
#if ECHOES_OTA
  if (ota_running())
    ArduinoOTA.handle();
#endif
  loop_stage("ota", t_stage);

  t_stage = millis();
  if (active_mode == MODE_WIFI)
    handle_wifi_portal();
  // A file upload runs inside the portal handler for its whole length (a 15 MB
  // track took 92 s on 2026-12-01). That is a transfer, not a stall, so its
  // duration is subtracted the way the power stage subtracts its light sleep.
  loop_stage("portal", t_stage, portal_upload_block_ms());

  t_stage = millis();
  if (active_mode == MODE_WIFI)
  {
    // The radio's state machine: polled association, drops and retries. Never
    // blocks, so the console keeps answering while the station attempt runs.
    // One exception: a state cue is written straight to I2S and blocks for its
    // length. That shows up as a "net" line, not as a "portal" one — the two
    // were merged until the 2026-11-28 log blamed a 2 s cue on the HTTP server.
    net_poll();
  }
  loop_stage("net", t_stage);

  // Power stress test. A pending run starts here, after the HTTP reply has had its
  // 300 ms to drain; the run drops the radio and blocks until it is over. The console
  // reconnects afterwards and polls the result. No-op in a release build.
  t_stage = millis();
  stress_test_loop();
  loop_stage("stress", t_stage);

  // Time/alarm run outside the radio path: the clock keeps running while a
  // standalone show has Wi-Fi down, and the alarm can interrupt a normal track.
  t_stage = millis();
  clock_poll();
  alarm_poll(active_mode == MODE_WIFI);
  loop_stage("clock", t_stage);

  // Telemetry after the clock so a fix is visible in the same pass: writes the
  // one BOOT record of this run and flushes whatever else is queued.
  t_stage = millis();
  telemetry_poll();
  loop_stage("telemetry", t_stage);

  // Audio + lightshow pump — runs regardless of WiFi state, so a standalone
  // show keeps going after WiFi is torn down.
  t_stage = millis();
  run_audio_lightshow();
  loop_stage("audio", t_stage);

  // Button gestures. Polled (not interrupt-driven) — see services/buttons.h for
  // why GPIO0's node cannot be trusted with an edge ISR.
  t_stage = millis();
  buttons_poll();

  // The strip overlay (services/ui_feedback.h) owns the strip while it reports a
  // gesture; run_lightshow()/run_led_animation() stand down while it does, so this
  // runs after them and never draws a second frame on top of a live show.
  ui_feedback_pump();

  // Deferred gesture work that must not block the handler: today the lights-off
  // state, which can only be applied once its confirmation blinks have finished
  // (setBrightness() scales the overlay too). Runs after the pump so it sees the
  // overlay's final state for this pass. See services/controls.h.
  controls_poll();

  // State cues that were posted from an event callback rather than played on the spot
  // (the Bluetooth connection cue). One DMA period per pass, so this never blocks the
  // loop: the I2S transmit buffer absorbs the jitter between passes.
  cue_wire_pump();
  // handle_led_scripts();
  read_adc();
  power_saving();
  // power_saving() may light-sleep for 10 s; that is the design, not a block.
  loop_stage("power", t_stage, power_saving_last_sleep_ms());
  esp_task_wdt_reset();
}
