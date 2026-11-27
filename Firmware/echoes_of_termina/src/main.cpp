#include "shared/dependencies.h"
#include <driver/rtc_io.h>

void setup()
{
  //* --- POWER LATCH, FIRST ---
  //* The board is held on by a PMOS latch whose gate must be re-asserted as soon
  //* as the digital domain comes back, or the rail drops out from under a reset.
  //* Deliberately before serial, the strip self-test, the SD mount and any
  //* firmware apply: everything below can take seconds.
  rtc_gpio_hold_dis((gpio_num_t)latch); // Release any hold from previous restart
  pinMode(latch, OUTPUT);
  digitalWrite(latch, HIGH); // Latch power on

  //* --- SERIAL BEGIN ---
  //* Begin serial communication with Serial Monitor.
  log_begin(115200);

  LOG("\n---------------------------------------------------\n");
  LOG("------------------ Void Setup  --------------------\n");
  LOG("---------------------------------------------------\n");

  //* Reset reason and boot counter, before anything else can reset the board.
  //* The record itself waits in RAM until the clock and the SD card exist.
  telemetry_boot_capture();

  //* --- BUTTON INPUT, SECOND ONLY TO THE LATCH ---
  //* buttons_begin() samples both pins once, and a pin already pressed here is
  //* the press that powered the board on (or woke it): it is flagged `from_boot`
  //* and swallowed until release. Arming this before the first slow step of boot
  //* is what makes that flag meaningful. buttons_poll() then stays silent until
  //* BTN_BOOT_GUARD_MS and adopts whatever is down at that boundary — see
  //* docs/gesture-map-v3.md §3.2 and services/buttons.h.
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

#if !STRESS_TEST
  // ── Strip self-test (diagnostics — remove once the mask is verified) ──────
  // Flashes the whole strip red/green/blue so a dead strip is visible in
  // seconds, independent of the lightshow engine or network.
  // Skipped in the bench build: on a 144-LED strip these three 15/255 frames add
  // ~0.5 A to the same boot instant as the WiFi calibration spike, which is exactly
  // how the long-strip unit was tripping before the console could even come up.
  for (int i = 0; i < (int)majora_led_count; i++)
    majora.setPixelColor(i, majora.Color(15, 0, 0));
  majora.show();
  delay(200);
  for (int i = 0; i < (int)majora_led_count; i++)
    majora.setPixelColor(i, majora.Color(0, 15, 0));
  majora.show();
  delay(200);
  for (int i = 0; i < (int)majora_led_count; i++)
    majora.setPixelColor(i, majora.Color(0, 0, 15));
  majora.show();
  delay(200);
  for (int i = 0; i < (int)majora_led_count; i++)
    majora.setPixelColor(i, 0);
  majora.show();
  LOG("[Boot] Strip self-test done on %u LEDs — free heap %u KB\n",
      (unsigned)majora_led_count,
      (unsigned)(ESP.getFreeHeap() / 1024));
  heap_probe("strip test");
#endif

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

  //* A staged, armed firmware image is applied here, before WiFi, I2S or the
  //* decoder have claimed any RAM (and before the ~1 s SD benchmark, which would be
  //* wasted work on the way to a reboot). "Armed" means the console wrote
  //* /firmware.apply; a bin that was only uploaded is left alone. Ignored when the
  //* file is absent, so the ordinary boot path never touches flash.
  //* See updatefromSD() in components/SDCARD/setup.h. The 4 MB build has no
  //* inactive slot, so that function only reports the file and sets it aside
  //* (see docs/four-mb-n4.md); the call site is the same on every board.
  if (SD_MMC.exists("/firmware.bin"))
    updatefromSD();

  //* Raw I2S output self-test — must run before a mode claims I2S_NUM_0
  //* (enable with -DI2S_TEST_BEEP=1)
  i2s_output_test();

  //* One-shot microSD throughput measurement (enable with -DSD_BENCHMARK=1)
  sd_benchmark();

  // load_lightshow("/storms.echoes");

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

void loop()
{
  // Only pump OTA while its server is actually listening: in Bluetooth mode the
  // radio is off and ArduinoOTA was never started, and after a standalone show
  // tears WiFi down the UDP socket is gone (see stop_OTA()).
  // The 4 MB build has no OTA slot at all, so the library is not even included
  // (ECHOES_OTA, shared/dependencies.h) — see docs/four-mb-n4.md.
#if ECHOES_OTA
  if (ota_running())
    ArduinoOTA.handle();
#endif

  if (active_mode == MODE_WIFI)
  {
    handle_wifi_portal();
    // The radio's state machine: polled association, drops and retries. Never
    // blocks, so the console keeps answering while the station attempt runs.
    net_poll();
  }

  // Power stress test. A pending run starts here, after the HTTP reply has had its
  // 300 ms to drain; the run drops the radio and blocks until it is over. The console
  // reconnects afterwards and polls the result. No-op in a release build.
  stress_test_loop();

  // Time/alarm run outside the radio path: the clock keeps running while a
  // standalone show has Wi-Fi down, and the alarm can interrupt a normal track.
  clock_poll();
  alarm_poll(active_mode == MODE_WIFI);

  // Telemetry after the clock so a fix is visible in the same pass: writes the
  // one BOOT record of this run and flushes whatever else is queued.
  telemetry_poll();

  // Audio + lightshow pump — runs regardless of WiFi state, so a standalone
  // show keeps going after WiFi is torn down.
  run_audio_lightshow();

  // Button gestures. Polled (not interrupt-driven) — see services/buttons.h for
  // why GPIO0's node cannot be trusted with an edge ISR.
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
  esp_task_wdt_reset();
}
