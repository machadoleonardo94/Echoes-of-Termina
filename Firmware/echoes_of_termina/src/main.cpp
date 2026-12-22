#include "shared/dependencies.h"
#include <driver/rtc_io.h>

/*--------------------------------------------------------------------------------------|
| Echoes of Termina firmware, 2026.                                                     |
| This project covers V1, V2 and V3 boards.                                             |
| Core features:                                                                        |
|  - Stereo audio playback via I2S DAC (MAX98357A)                                      |
|  - Audio capture via I2S ADC (INMP441)                                                |
|  - Ws2812 LED strip control with configurable animations                              |
|     - Envelope                                                                        |
|     - FFT                                                                             |
|     - Custom .echoes lighshow scripts                                                 |
|     - 60 FPS at 28 LEDs, ~18 FPS at 144 (8% of the loop)                              |
|     - Strip current budget (300 to 2000 mA)                                           |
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
|  - Memory-constrained; the strip gives up frame rate before the audio does            |
|  - No microphone support                                                              |
|  - No power source sense                                                              |
|  - No second button                                                                   |
|  - Time source depends on NTP, so cold boots have no valid time until Wi-Fi connects  |
|  - Bad SDcard may trip the AP2112K 3V3 regulator and prevent boot.                    |
|  - No power input limits, may trip weak charge ports                                  |
|  - System supply draws from TP4056 output. Missing battery limits the system to 500mA |
|  - Power mux and SS14 diode limit speakers to 1 A when USB present.                   |
|  - D4 SS14 diode should be bypassed, otherwise brownouts at 3.7V.                     |
|  - When the Touch module is present, BT3 cannot be detected.                          |
| V2 improvements:                                                                      |
|  - Power traces are thicker                                                           |
|  - Power path blocks battery drain when USB is present so charger reaches EoC         |
|  - PSRAM is available, so the firmware can use more memory                            |
|  - Microphone support added (opt-in)                                                  |
|  - Power source sense is added (the rail can be detected)                             |
|  - Second button added                                                                |
|  - Battery voltage sense added                                                        |
| V3 is just V2 in a different form factor                                              |
|                                                                                       |
|                                                                                       |
|  Author: Leonardo Machado de Aguiar                                                   |
| ->  Schematic                                                                         |
| ->  Layout                                                                            |
| ->  Fabrication                                                                       |
| ->  Firmware architecture                                                             |
| ->  Firmware features description                                                     |
| ->  Code revision                                                                     |
|  Amplified by: DeepSeek Harness Flash V4.1 1017                                       |
| ->  Code features implementation                                                      |
| ->  Tool generation                                                                   |
| ->  Revision                                                                          |
| ->  Benchmarks                                                                        |
| ->  LTSpice scripts                                                                   |
|                                                                                       |
|--------------------------------------------------------------------------------------*/

void setup()
{
  //* --- POWER LATCH, FIRST ---
  //* Before anything else or the rail drops out when button is released.
#if PINOUT_LATCH_RTC
  rtc_gpio_hold_dis((gpio_num_t)latch); // Release any hold from previous restart
#endif
  pinMode(latch, OUTPUT);
  digitalWrite(latch, HIGH); // Latch power on

  //* --- SERIAL ---
  log_begin(115200);

  LOG("\n---------------------------------------------------\n");
  LOG("------------------ Void Setup  --------------------\n");
  LOG("---------------------------------------------------\n");
  LOG("[FW] board=%s fw=%s build=%d layout=%s\n",
      ECHOES_BOARD_ID, ECHOES_FW_VERSION, FIRMWARE_BUILD, ECHOES_PARTITION_LAYOUT);

  //* Rail settle, bounded, so a held button cannot block the boot.
  delay(150);
  pinMode(button, INPUT_PULLDOWN);
  while (digitalRead(button) && millis() < 2000)
    delay(1);

  //* Reset reason and boot counter, buffered until the card exists.
  telemetry_boot_capture();

  //* Buttons — docs/gesture-map-v3.md §3.2.
  buttons_begin(on_button_event);
  delay(100);
  heap_probe("button+delay");

  setup_ESP32(); //* Watchdog, heap census, ADC calibration
  heap_probe("setup_ESP32");
  clock_begin();        //* TZ + last known time, before anything timestamps
  alarm_begin();        //* Persisted alarm
  power_saving_begin(); //* Standby monitor

  //* First battery sample while the radio and the strip are still quiet, so the
  //* console has a gauge value before the 60 s poll and the gauge starts from a
  //* resting sample instead of the first loaded one. See services/battery_gauge.h.
  adc_sample_battery();
  battery_gauge_note(battery_gauge_cell_mv(), BATT_SAMPLE_RESTING);

  majora.begin();
  //* The strip is darkened in _led_apply(), once the count is known: a latched
  //* frame from before the reset browns the rail out at radio start.

  //* Strip length + brightness from NVS. Must precede the first show().
  //* See services/led_config.h.
  apply_led_config();

  //* Which generated animation runs for songs with no .echoes show.
  apply_led_anim_config();

  Wire.begin(i2c_sda, i2c_scl);
  LOG("[I2C] initialized (SDA=%d, SCL=%d)\n", i2c_sda, i2c_scl);
  heap_probe("Wire.begin");

  setup_SDCARD(); //* SD card
  heap_probe("setup_SDCARD");
  telemetry_begin(); //* Log dir, enable flag, footprint (opt-in)
  //* Bench builds: finalise a stress run that a reset ended.
  stress_test_boot();

  //* Brownout protection.
  power_boot_guard();

  //* Staged, armed firmware image, applied before anything claims RAM.
  //* See updatefromSD() in components/SDCARD/setup.h.
  if (sdcard && SD_MMC.exists("/firmware.bin"))
    updatefromSD();

  //* Raw I2S self-test (enable with -DI2S_TEST_BEEP=1).
  i2s_output_test();

  //* --- MODE SELECTION ---
  active_mode = load_mode();
  heap_probe("load_mode");

  if (active_mode == MODE_BLUETOOTH)
    setup_bluetooth_mode();
  else
    setup_wifi_mode();

  heap_probe("mode setup done");

  //* Control layer, last: it needs the mode up.
  controls_begin();

  LOG("\n---------------------------------------------------\n");
  LOG("----------------  END OF SETUP --------------------\n");
  LOG("---------------------------------------------------\n");
  esp_task_wdt_reset();
}

// A pass is normally single-digit milliseconds. A stage over a second is the class
// of fault that starves the audio pump, so the line names the stage that blocked.
// `exclude_ms` subtracts a deliberate CPU stop (the 10 s light sleep) from it.
#define LOOP_STAGE_WARN_MS 1000UL

// The 32-bit guard deadlines flip active at the 0x80000000 half-wrap of
// millis(), 24.85 days. A scheduled restart clears them without widening every
// guard: from day 20 at the first moment nothing is playing, from day 24 even
// over playback. A ringing alarm always finishes first.
//
// There is no OTA or upload check on purpose: both transfers block the loop
// task until they end, so this line cannot run in the middle of one.
// ota_running() only says the server is listening, which on a networked N8 is
// all the time the radio is up.
#ifndef UPTIME_REBOOT_MS
#define UPTIME_REBOOT_MS (20UL * 24UL * 60UL * 60UL * 1000UL)
#endif
#ifndef UPTIME_REBOOT_MAX_MS
#define UPTIME_REBOOT_MAX_MS (24UL * 24UL * 60UL * 60UL * 1000UL)
#endif

// Audible or visible playback from any source: card, web radio, authored show, or
// a phone streaming over Bluetooth.
static bool playback_active()
{
  if (active_mode == MODE_BLUETOOTH)
    return a2dp_sink.get_audio_state() == ESP_A2D_AUDIO_STATE_STARTED;
  return audio_is_playing() || is_lightshow_playing();
}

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
  //* OTA, only while its server is listening (see stop_OTA()).
  uint32_t t_stage = millis();
#if ECHOES_OTA
  if (ota_running())
    ArduinoOTA.handle();
#endif
  loop_stage("ota", t_stage);

  //* Console HTTP, and an upload blocks for its whole transfer: subtract it.
  t_stage = millis();
  if (active_mode == MODE_WIFI)
    handle_wifi_portal();
  loop_stage("portal", t_stage, portal_upload_block_ms());

  //* Radio state machine. A cue written straight to I2S lands in this stage.
  t_stage = millis();
  if (active_mode == MODE_WIFI)
    net_poll();
  loop_stage("net", t_stage);

  //* Power bench run; blocks until over.
  t_stage = millis();
  stress_test_loop();
  loop_stage("stress", t_stage);

  //* Clock/alarm outside the radio path: they run with Wi-Fi down too.
  t_stage = millis();
  clock_poll();
  alarm_poll(active_mode == MODE_WIFI);
  loop_stage("clock", t_stage);

  //* After the clock, so a fix is visible in the same pass.
  t_stage = millis();
  telemetry_poll();
  loop_stage("telemetry", t_stage);

  //* Audio + lightshow, Wi-Fi up or down.
  t_stage = millis();
  run_audio_lightshow();
  loop_stage("audio", t_stage);

  //* Gestures, polled (see services/buttons.h).
  t_stage = millis();
  buttons_poll();

  //* The overlay owns the strip while it reports a gesture, hence after the show.
  ui_feedback_pump();

  //* Deferred gesture work; after the pump so it sees the overlay's final state.
  controls_poll();

  //* Cues posted from a callback: one DMA period per pass, never blocks.
  cue_wire_pump();
  // handle_led_scripts();
  read_adc();
  power_saving();
  //* power_saving() may light-sleep for 10 s; that is the design, not a block.
  loop_stage("power", t_stage, power_saving_last_sleep_ms());
  const uint32_t uptime_ms = millis();
  if (uptime_ms >= UPTIME_REBOOT_MS && !alarm_is_ringing() &&
      (uptime_ms >= UPTIME_REBOOT_MAX_MS || !playback_active()))
  {
    LOG("[POWER] uptime %lu s — scheduled reboot before the 32-bit deadline wrap\n",
        (unsigned long)(uptime_ms / 1000UL));
    telemetry_event(TELEM_FW, "ev=uptime_reboot");
    telemetry_flush_now();
    clock_store_now();
    delay(100);
    ESP.restart();
  }
  esp_task_wdt_reset();
}
