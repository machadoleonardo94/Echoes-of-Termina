#if !defined(MODE_MANAGER_H)
#define MODE_MANAGER_H

//? ------------------------------------------------------------------------------------------
//*! Mode manager — persists and applies one of two operating modes.
//*!
//*!  WIFI mode (first boot default):
//*!    • The AP console is up immediately (SSID "Echoes"), non-blocking
//*!    • Two saved networks are tried in the background, last-good first
//*!    • Console at http://192.168.4.1/ on the AP, or the LAN address once associated
//*!    • No fallback: a device with no network stays on its own AP, because that is
//*!      the only way to configure it (docs/gesture-map-v3.md §5)
//*!
//*!  BLUETOOTH mode:
//*!    • WiFi radio disabled
//*!    • ESP32-A2DP sink started as "Echoes_of_Termina"
//*!    • I2S output routed to MAX98357A DAC
//*!    • Reconnects to the last paired device automatically
//*!    • No console in this mode: a triple-click is the only way back
//*!
//*!  Mode is saved to NVS ("device"/"mode") and read at every boot.
//*!  Triple-click of TOUCH1 (EXT) toggles the mode and restarts.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"
#include <driver/rtc_io.h>
#include <esp_bt.h>
#include <esp_heap_caps.h>

typedef enum
{
    MODE_BLUETOOTH = 0,
    MODE_WIFI = 1
} DeviceMode;

DeviceMode active_mode = MODE_BLUETOOTH;

// True only after esp_bt_mem_release() has succeeded in this boot. The release is
// irreversible: once set, no Bluetooth API may reach the controller until the next
// reset. switch_mode() already restarts, so a Wi-Fi boot can hand the entire BT
// reservation back to the heap and never pay for it again in that session.
bool bt_memory_released = false;

// ---------------------------------------------------------------------------
// NVS persistence
// ---------------------------------------------------------------------------

void save_mode(DeviceMode mode)
{
    internal_storage.begin("device", false);
    internal_storage.putUChar("mode", (uint8_t)mode);
    internal_storage.end();
    LOG("[MODE] Saved: %s\n", mode == MODE_WIFI ? "WiFi" : "Bluetooth");
}

DeviceMode load_mode()
{
    internal_storage.begin("device", true);
    // First boot is WiFi: a fresh device has to be configurable, and an AP console
    // is the only thing that can do it without a phone app or a cable. A board that
    // was switched to Bluetooth keeps that choice (docs/gesture-map-v3.md §5).
    uint8_t m = internal_storage.getUChar("mode", (uint8_t)MODE_WIFI);
    internal_storage.end();
    DeviceMode mode = (m == (uint8_t)MODE_BLUETOOTH) ? MODE_BLUETOOTH : MODE_WIFI;
    LOG("[MODE] Loaded: %s\n", mode == MODE_WIFI ? "WiFi" : "Bluetooth");
    return mode;
}

// ---------------------------------------------------------------------------
// Runtime mode switch — saves preference then restarts cleanly
// ---------------------------------------------------------------------------

void switch_mode(DeviceMode new_mode, const char *why = "gesture")
{
    LOG("[MODE] Switching to %s — restarting...\n", new_mode == MODE_WIFI ? "WiFi" : "Bluetooth");
    // The restart is 300 ms away: flush before it, or the event never lands.
    char kv[72];
    snprintf(kv, sizeof(kv), "from=%s,to=%s,why=%s",
             active_mode == MODE_WIFI ? "wifi" : "bluetooth",
             new_mode == MODE_WIFI ? "wifi" : "bluetooth", why);
    telemetry_event(TELEM_MODE, kv);
    telemetry_flush_now();
    save_mode(new_mode);
    delay(300);
    rtc_gpio_hold_en((gpio_num_t)latch); // Hold latch HIGH through CPU reset
    ESP.restart();
}

// services/mode_api.h: the console's "Switch to Bluetooth" button, which is compiled
// before this file and can see neither `active_mode` nor the enum.
void mode_request_switch(bool to_bluetooth)
{
    switch_mode(to_bluetooth ? MODE_BLUETOOTH : MODE_WIFI, "console");
}

// ---------------------------------------------------------------------------
// Bluetooth mode setup
// ---------------------------------------------------------------------------

void setup_bluetooth_mode()
{
    LOG("[BT] ---- Bluetooth Mode ----\n");
    heap_probe("bt: entry");

    WiFi.mode(WIFI_OFF);
    delay(100);
    heap_probe("bt: wifi off");

    // Route A2DP audio to the MAX98357A DAC over the legacy I2S driver
    // (A2DP_LEGACY_I2S_SUPPORT=1 is set in platformio.ini for ESP-IDF 5.x).
    i2s_pin_config_t pin_cfg;
    pin_cfg.mck_io_num = I2S_PIN_NO_CHANGE;
    pin_cfg.bck_io_num = I2S_BCLK;
    pin_cfg.ws_io_num = I2S_LRC;
    pin_cfg.data_out_num = I2S_DOUT;
    pin_cfg.data_in_num = I2S_PIN_NO_CHANGE;
    a2dp_sink.set_pin_config(pin_cfg);
    heap_probe("bt: pin config");

    // PCM tap for the Bluetooth-mode animations (see led_animations.h).
    // set_raw_stream_reader() does NOT assign `is_output` — unlike
    // set_stream_reader(), which would silence the DAC if handed the wrong second
    // argument — and it fires before volume control, so the level it sees is
    // independent of the volume set here. Registered before start() so no audio
    // block is missed.
    a2dp_sink.set_raw_stream_reader(led_audio_bt_stream);
    LOG("[BT] Raw stream reader registered (LED animation tap)\n");

    // Reconnect to the last paired device (a few attempts) and start the sink.
    a2dp_sink.set_auto_reconnect(true, 3);
    heap_probe("bt: autoreconnect");
    a2dp_sink.start("Echoes_of_Termina");
    heap_probe("bt: start() returned");

    // Announce the state out loud, once per boot.
    //
    // This is the state the device spends most of its life in and the one it used to
    // report nowhere at all: the strip is dark, the speaker is silent, and a user standing
    // in front of it cannot tell "waiting for a phone" from "hung". The cue is
    // SYNCHRONOUS on purpose — it plays on the I2S driver the sink just installed, and it
    // returns with the wire released, so the reconnect attempts that follow cannot be
    // corrupted by a tone still writing the DMA.
    //
    // Deliberately ONCE. A repeating "I am waiting" beacon would answer "is it on?" better,
    // but it is also the sound that would be hated by day two; the change of state (the
    // connection) is what gets announced from here on, by cue_on_bt_connection_state().
    cue_play_now(CUE_BT_WAIT);
    // Volume is NOT set here any more. One persisted percent drives both
    // backends, and it is applied by controls_begin() once the mode is known —
    // for Bluetooth that is set_volume(percent * 127 / 100), i.e. the same full
    // scale this used to hard-code at boot. See services/controls.h.
    heap_probe("bt: volume deferred to controls_begin");

    LOG("[BT] Ready — pair with: Echoes_of_Termina\n");
}

// ---------------------------------------------------------------------------
// WiFi mode setup
// ---------------------------------------------------------------------------

// Give the BT controller/host reservation back to the heap. This is the ~56 KB
// linker hole plus the BT BSS/data, and it is pure waste in Wi-Fi mode: the
// controller is never initialised here, and the only way back to Bluetooth is
// switch_mode(), which restarts the CPU. Called before net_begin() so the whole
// Wi-Fi/portal/radio sequence can allocate from the enlarged heap.
//
// The A2DP object itself lives in the application's .bss, outside the released
// sections; is_connected() only reads its cached member. Every other A2DP call is
// already gated on active_mode == MODE_BLUETOOTH. bt_memory_released is the guard
// for the one unguarded Wi-Fi-mode read in power_saving.h.
static void _release_bt_memory_for_wifi()
{
    const uint32_t heap_before = ESP.getFreeHeap();
    const uint32_t largest_before = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);

    const esp_err_t err = esp_bt_mem_release(ESP_BT_MODE_BTDM);
    bt_memory_released = (err == ESP_OK);

    const uint32_t heap_after = ESP.getFreeHeap();
    const uint32_t largest_after = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);

    LOG("[MEM] BT release: err=%d, heap %u -> %u KB, largest %u -> %u KB\n",
        (int)err,
        (unsigned)(heap_before / 1024), (unsigned)(heap_after / 1024),
        (unsigned)(largest_before / 1024), (unsigned)(largest_after / 1024));

    if (err != ESP_OK)
        LOG("%s\n", "[MEM] BT release failed; Bluetooth memory stays reserved");
}

void setup_wifi_mode()
{
    LOG("[WIFI] ---- WiFi Mode ----\n");

    _release_bt_memory_for_wifi();

    // A brownout recovery with an alarm armed: the radio is the load that would
    // brown out again before the alarm. Stay off; the alarm rings on the speakers
    // and any button press can restore the console later.
    if (power_boot_radio_off)
    {
        LOG("%s\n", "[WIFI] radio held off — brownout recovery with an alarm armed");
        return;
    }

    // The AP first, and it never waits for a network: a fresh device has no station
    // to join, and its console is the only way to give it one. net_begin() starts
    // the AP and arms the first attempt; nothing here blocks (docs/gesture-map-v3.md
    // §6.1).
    net_begin();

    // Routes, mDNS and the console itself. It is served from loop(), so it answers
    // on the AP from the first pass and on the LAN once the attempt succeeds.
    start_wifi_portal();

    // OTA is deliberately NOT started here: at this point the station attempt has
    // not run, so WiFi.status() is not connected and setup_OTA() would skip — and
    // never be retried (field log 2026-11-29: "[OTA] Skipped — WiFi not
    // connected" three seconds before "[NET] associated"). net_manager.h starts it
    // from _net_on_connected(), which also covers a reconnect and a standby wake.
    // The 4 MB build's setup_OTA() is a no-op stub (docs/four-mb-n4.md).
}

#endif // MODE_MANAGER_H
