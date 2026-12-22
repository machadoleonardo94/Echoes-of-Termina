#if !defined(SERVICE_NET_API)
#define SERVICE_NET_API

//? ------------------------------------------------------------------------------------------
//*! Network API — declarations only; the implementation is services/net_manager.h.
//*!
//*  Split the same way audio_cues_api.h and telemetry_api.h are: power_saving.h and
//*  controls.h need net_restore() while the translation unit is still far above the
//*  portal, and the implementation has to sit AFTER it (it starts the portal and asks
//*  for NTP). Declarations here, one definition each there.
//? ------------------------------------------------------------------------------------------

enum NetState : uint8_t
{
    NET_DOWN = 0, // radio off
    NET_AP,       // AP up, no station attempt running
    NET_ASSOC,    // a station attempt is in progress; the AP may be up too
    NET_STA,      // station associated
};

// Two saved networks. This is part of the interface, not the implementation: the
// console validates slot indices against it, and it is compiled before net_manager.h.
#define NET_SLOT_COUNT 2

// Boot path, WiFi mode: migrate the old credentials, start the AP, arm the first
// station attempt. Never blocks.
void net_begin();

// The state machine. Called from loop() every pass in WiFi mode.
void net_poll();

// Bring the radio back after a standby sleep, a standalone show or the idle
// timeout. Non-blocking: the AP comes up now, the station attempt follows.
void net_restore();

// The radio was torn down by something else (wifi_disable_for_show): the state
// machine must not believe an AP is still running.
void net_note_down();

bool net_sta_up();
bool net_ap_up();
// STA address when associated, AP address when only the AP is up, "0.0.0.0" down.
String net_ip();

// Two saved networks, NVS-backed. Slot 0 is tried first on a fresh device, then the
// last-good slot leads every later boot.
uint8_t net_slot_count();
bool net_slot_ssid(uint8_t slot, String &ssid);
void net_slot_save(uint8_t slot, const char *ssid, const char *pass);
void net_slot_forget(uint8_t slot);
void net_connect_slot(uint8_t slot);
uint8_t net_active_slot();

// AP credentials. The setter stores them; the caller restarts the AP to apply.
void net_ap_credentials(String &ssid, String &pass);
void net_ap_credentials_set(const char *ssid, const char *pass);
// WPA passphrase: empty (open), 8..63 printable ASCII, or exactly 64 hex digits.
bool net_pass_valid(const char *pass);
// Clients currently on the hotspot, for the console's Network card.
uint8_t net_ap_clients();
// Re-open the hotspot with the stored credentials. Drops every client.
bool net_ap_restart();
// One blocking scan as JSON: [{"ssid":"…","rssi":-55,"enc":true}, …]. Button-only.
void net_scan(String &json);

#endif // SERVICE_NET_API
