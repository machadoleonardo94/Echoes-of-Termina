#if !defined(SERVICE_NET_MANAGER)
#define SERVICE_NET_MANAGER

#include "shared/dependencies.h"

// readings.h is compiled after this file (shared/dependencies.h order), so the
// boot-time rail sample below needs its prototype here.
void adc_sample_battery();

//? ------------------------------------------------------------------------------------------
//*! net_manager — the radio: an AP that is always up, two saved networks, and a
//*!  station attempt that never blocks the loop.
//*!
//*  Replaces WiFiManager. Its autoConnect() blocked the boot behind a captive portal
//*  for up to a minute, which a wall mask cannot afford: the first touch has to work
//*  before any network exists, and a device that looks dead for a minute after every
//*  power cut is a device the user switches off at the wall. Here the AP is up in
//*  setup(), the portal is served from loop(), and association is a state machine
//*  with a deadline per slot.
//*!
//*  NVS namespace "net":
//*    ssid0/pass0, ssid1/pass1   two saved networks
//*    last                       the slot that worked last, tried first next boot
//*    ap_ssid/ap_pass            defaults "Echoes" / "abcd1234"
//*    migrated                   the one-time import below is done
//*  The old single "wifi"/ssid+password pair is imported into slot 0 once, so an
//*  already-configured device keeps its network across the upgrade.
//*!
//*  Why the AP is unconditional: it is the only way in for a fresh device, and its
//*  cost is paid once at boot. Playing the "configure me" cue is NOT unconditional —
//*  it only sounds when there is no saved network, or every boot would announce an
//*  AP nobody needs to touch.
//? ------------------------------------------------------------------------------------------

#define NET_NS "net"
// NET_SLOT_COUNT lives in net_api.h: the console validates against it.
#define NET_AP_SSID_DEFAULT "Echoes"
#define NET_AP_PASS_DEFAULT "abcd1234"

// Boot-time rail settling, immediately before the first radio start.
//
// The spike that can still brown this rail out is esp_wifi_start's PHY
// calibration, and it lands inside the first WiFi.mode()/softAP(). This delay
// does NOT reduce that spike — nothing in firmware can — it only guarantees that
// the SD mount, the telemetry folder scan and (bench build) a stress-report
// write have finished and the 3V3 bulk has recovered before the radio draws.
// 100 ms is the bench default; override from platformio.ini with
// -DNET_RADIO_SETTLE_MS=0 (measure the rate) or 300 (test a longer settle).
#ifndef NET_RADIO_SETTLE_MS
#define NET_RADIO_SETTLE_MS 100UL
#endif

// Let the AP be up and beaconing before the radio also starts a station attempt: the
// association current spike is the one that browns this rail out, and the two events
// landing together is what the old boot did.
#define NET_AP_SETTLE_MS 1500UL
// One slot's attempt. 15 s covers a slow DHCP lease without hiding a wrong password.
#define NET_ASSOC_TIMEOUT_MS 15000UL
// After a round of failures, back off before trying again: each association attempt
// is the current spike that browns this rail out, so a device whose saved network is
// simply out of range must not attempt it once a minute for ever. Doubles to
// NET_RETRY_MAX_MS and resets on a successful association.
#define NET_RETRY_MIN_MS 60000UL
#define NET_RETRY_MAX_MS (15UL * 60UL * 1000UL)

static NetState net_state = NET_DOWN;
static bool net_ap_running = false;
static uint8_t net_try_slot = 0xFF;
static uint8_t net_tried_mask = 0;
static uint32_t net_deadline_ms = 0;
static uint32_t net_retry_at_ms = 0;
static uint8_t net_last_slot = 0xFF;
static uint32_t net_backoff_ms = NET_RETRY_MIN_MS;
static char net_ap_ssid[33] = NET_AP_SSID_DEFAULT;
static char net_ap_pass[65] = NET_AP_PASS_DEFAULT;

bool net_pass_valid(const char *pass)
{
    if (pass == nullptr || pass[0] == '\0')
        return true; // open network, or "keep the current AP password"
    const size_t n = strlen(pass);
    if (n == 64)
    {
        for (size_t i = 0; i < 64; i++)
            if (!isxdigit((unsigned char)pass[i]))
                return false;
        return true;
    }
    if (n < 8 || n > 63)
        return false;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)pass[i] < 0x20 || (unsigned char)pass[i] > 0x7e)
            return false;
    return true;
}

// ---------------------------------------------------------------------------
// NVS
// ---------------------------------------------------------------------------

// Preferences logs `[E] getString(): nvs_get_str len fail` for a missing key, and
// on a fresh device every one of these is missing. Ask first.
static String _net_get(const char *key, const char *fallback)
{
    return internal_storage.isKey(key) ? internal_storage.getString(key, fallback)
                                       : String(fallback);
}

static String _net_slot_key(uint8_t slot, const char *what)
{
    char key[12];
    snprintf(key, sizeof(key), "%s%u", what, (unsigned)slot);
    return String(key);
}

static bool _net_slot_read(uint8_t slot, char *ssid, size_t ssid_n, char *pass, size_t pass_n)
{
    if (slot >= NET_SLOT_COUNT)
        return false;
    internal_storage.begin(NET_NS, false);
    String s = _net_get(_net_slot_key(slot, "ssid").c_str(), "");
    String p = _net_get(_net_slot_key(slot, "pass").c_str(), "");
    internal_storage.end();

    strlcpy(ssid, s.c_str(), ssid_n);
    strlcpy(pass, p.c_str(), pass_n);
    return s.length() > 0;
}

static void _net_load_ap_creds()
{
    internal_storage.begin(NET_NS, false);
    strlcpy(net_ap_ssid, _net_get("ap_ssid", NET_AP_SSID_DEFAULT).c_str(), sizeof(net_ap_ssid));
    strlcpy(net_ap_pass, _net_get("ap_pass", NET_AP_PASS_DEFAULT).c_str(), sizeof(net_ap_pass));
    internal_storage.end();
    if (net_ap_ssid[0] == '\0')
        strlcpy(net_ap_ssid, NET_AP_SSID_DEFAULT, sizeof(net_ap_ssid));
    if (!net_pass_valid(net_ap_pass))
    {
        LOG("[NET] stored AP password is invalid; using the default\n");
        strlcpy(net_ap_pass, NET_AP_PASS_DEFAULT, sizeof(net_ap_pass));
    }
}

// One-time import of the pre-net_manager credentials. Written only when the old key
// exists, and marked done either way so a device that never had WiFi does not keep
// looking for a namespace that will never appear.
static void _net_migrate_legacy()
{
    internal_storage.begin(NET_NS, false);
    bool done = internal_storage.isKey("migrated") && internal_storage.getBool("migrated", false);
    internal_storage.end();
    if (done)
        return;

    String old_ssid;
    String old_pass;
    // Read-WRITE: a namespace that was never created stops nvs_open with NOT_FOUND,
    // which Preferences reports at [E] level on every fresh device's first boot.
    internal_storage.begin("wifi", false);
    if (internal_storage.isKey("ssid"))
        old_ssid = internal_storage.getString("ssid", "");
    if (internal_storage.isKey("password"))
        old_pass = internal_storage.getString("password", "");
    internal_storage.end();

    internal_storage.begin(NET_NS, false);
    if (old_ssid.length() > 0 && !internal_storage.isKey("ssid0"))
    {
        internal_storage.putString("ssid0", old_ssid);
        internal_storage.putString("pass0", old_pass);
        LOG("[NET] migrated the saved network into slot 1: %s\n", old_ssid.c_str());
    }
    internal_storage.putBool("migrated", true);
    internal_storage.end();
}

// ---------------------------------------------------------------------------
// AP
// ---------------------------------------------------------------------------

static bool _net_ap_start()
{
    if (net_ap_running)
        return true;

    // AP_STA when a station attempt is (or will be) running next to the AP.
    WiFi.mode(WIFI_AP_STA);
#if defined(ECHOES_WIFI_TX_DBM) && (ECHOES_WIFI_TX_DBM > 0)
    // Cap BEFORE softAP() starts the radio. This is the same bench knob the
    // station path already uses; the AP start is the first radio event of the
    // boot and was previously uncapped. The PHY calibration still runs inside
    // esp_wifi_start, so if a boot still browns out with this in place, the spike
    // is the calibration — not the beacons or the association bursts.
    WiFi.setTxPower((wifi_power_t)(ECHOES_WIFI_TX_DBM * 4));
#endif
    if (!WiFi.softAP(net_ap_ssid, net_ap_pass))
    {
        LOG("[NET] softAP failed for \"%s\"\n", net_ap_ssid);
        return false;
    }
    net_ap_running = true;
    LOG("[NET] AP up: %s at %s (heap %u KB)\n",
        net_ap_ssid, WiFi.softAPIP().toString().c_str(),
        (unsigned)(ESP.getFreeHeap() / 1024));
    return true;
}

// ---------------------------------------------------------------------------
// Station attempts
// ---------------------------------------------------------------------------

// Cue helper for the radio's state changes.
//
// WiFi mode has NO queued sink: cue_play() drops the request there (audio_cues.h says
// so explicitly), which is why a state cue must be played where it happens. Bluetooth
// is the opposite — cue_play_now() declines while the sink's DMA has a writer, and the
// mixer picks the request up instead. Doing this in one place keeps both right.
//
// One veto: a housekeeping wake. `power_saving_quiet_period()` is open for 2 s after a
// TIMER wake, because the sleep loop's own housekeeping must not speak (owner,
// 2026-11-27). A touch wake never opens it — the reconnect that follows is a reply to
// the person who touched the mask, and its "connected" message is wanted.
static void _net_cue(CueKind kind)
{
    if (power_saving_quiet_period())
    {
        LOG("%s\n", "[NET] cue suppressed — wake quiet period");
        return;
    }
    if (!cue_play_now(kind))
        cue_play(kind);
}

// Picks the next slot worth trying: the last-good one first, then the other, and
// skips empty slots without spending a timeout on them.
static void _net_try_next()
{
    // A device that has never been given a network has nothing to retry: stay on the
    // AP and say so once, rather than logging a failed round every minute for ever.
    if (net_slot_count() == 0)
    {
        net_try_slot = 0xFF;
        net_state = net_ap_running ? NET_AP : NET_DOWN;
        net_retry_at_ms = 0;
        LOG("%s\n", "[NET] no saved networks — AP only until one is saved");
        return;
    }

    for (uint8_t k = 0; k < NET_SLOT_COUNT; k++)
    {
        uint8_t slot = (net_last_slot < NET_SLOT_COUNT)
                           ? (uint8_t)((net_last_slot + k) % NET_SLOT_COUNT)
                           : k;
        if (net_tried_mask & (1u << slot))
            continue;
        net_tried_mask |= (uint8_t)(1u << slot);

        char ssid[33] = "", pass[65] = "";
        if (!_net_slot_read(slot, ssid, sizeof(ssid), pass, sizeof(pass)))
            continue; // empty slot: free to skip, no timeout spent

        net_try_slot = slot;
        net_deadline_ms = millis() + NET_ASSOC_TIMEOUT_MS;

        // AP next to the station: the console must stay reachable while the attempt
        // runs, because the address it is at is the AP's.
        WiFi.mode(WIFI_AP_STA);
#if defined(ECHOES_WIFI_TX_DBM) && (ECHOES_WIFI_TX_DBM > 0)
        // Same cap as the boot path: association is the sustained-current part, and
        // this rail browns out when the radio starts at full power.
        WiFi.setTxPower((wifi_power_t)(ECHOES_WIFI_TX_DBM * 4));
#endif
        WiFi.begin(ssid, pass);
        net_state = NET_ASSOC;
        LOG("[NET] trying slot %u: %s (heap %u KB)\n",
            (unsigned)slot + 1, ssid, (unsigned)(ESP.getFreeHeap() / 1024));
        return;
    }

    // Out of slots.
    net_try_slot = 0xFF;
    net_state = net_ap_running ? NET_AP : NET_DOWN;
    net_retry_at_ms = millis() + net_backoff_ms;
    LOG("[NET] no saved network answered — staying on the AP (retry in %u s)\n",
        (unsigned)(net_backoff_ms / 1000UL));
    net_backoff_ms = (net_backoff_ms >= NET_RETRY_MAX_MS / 2) ? NET_RETRY_MAX_MS
                                                              : net_backoff_ms * 2;
    if (!net_ap_running)
        _net_cue(CUE_WIFI_FAIL);
}

static void _net_on_connected()
{
    const uint8_t slot = net_try_slot;

    net_state = NET_STA;
    net_try_slot = 0xFF;
    net_backoff_ms = NET_RETRY_MIN_MS; // the next failure starts its ladder over

    // Persist the last-good slot only when it changes: a station that reconnects
    // every few minutes must not wear flash for a value it already holds.
    if (slot != net_last_slot)
    {
        net_last_slot = slot;
        internal_storage.begin(NET_NS, false);
        internal_storage.putUChar("last", net_last_slot);
        internal_storage.end();
    }

    // The console is polled every few seconds over this link; modem sleep adds
    // hundreds of ms of latency to exactly the requests a phone makes.
    WiFi.setSleep(false);

#if defined(ECHOES_WIFI_TX_DBM) && (ECHOES_WIFI_TX_DBM > 0)
    WiFi.setTxPower(WIFI_POWER_19_5dBm); // association is over
#endif

    LOG("[NET] associated: %s, slot %u, ip %s (heap %u KB)\n",
        WiFi.SSID().c_str(), (unsigned)slot + 1,
        WiFi.localIP().toString().c_str(), (unsigned)(ESP.getFreeHeap() / 1024));

    // The LAN is the time source; the AP alone has none (docs/gesture-map-v3.md §6.7).
    clock_on_network_connected();
    // Played here, not queued: WiFi mode has no sink to render a queued cue, which is
    // why the association used to complete in silence (bench, 2026-11-27).
    _net_cue(CUE_WIFI_OK);

    // OTA can only open its UDP socket once the station has an IP. This is the
    // one place that is true at boot, after a reconnect and after a standby wake;
    // setup_wifi_mode() cannot do it because it runs before the station attempt.
    // Start it after the cue: the cue installs and uninstalls I2S, and keeping the
    // OTA socket allocation out of that same heap moment makes the teardown path
    // independent of it.
    setup_OTA();

    // The responder was started on the AP address; move it to the station netif
    // now that the LAN address exists. Without this, echoes.local can answer with
    // the AP identity or not at all while the IP itself is reachable. Done last so
    // its free/alloc cycle cannot disturb the cue's I2S teardown.
    portal_mdns_refresh();
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void net_begin()
{
    net_state = NET_DOWN;
    net_ap_running = false;
    net_try_slot = 0xFF;
    net_tried_mask = 0;
    net_retry_at_ms = 0;

    _net_migrate_legacy();
    _net_load_ap_creds();

    internal_storage.begin(NET_NS, false);
    net_last_slot = internal_storage.isKey("last") ? internal_storage.getUChar("last", 0xFF) : 0xFF;
    internal_storage.end();
    if (net_last_slot >= NET_SLOT_COUNT)
        net_last_slot = 0xFF;

    uint8_t slots = net_slot_count();
    LOG("[NET] %u saved network(s), last-good %s; AP \"%s\"\n", (unsigned)slots,
        (net_last_slot < NET_SLOT_COUNT) ? String((unsigned)net_last_slot + 1).c_str() : "none",
        net_ap_ssid);

    // Everything before this line — SD mount, telemetry folder scan, a stress
    // report write on the boot after a bench run — is done. Give the 3V3 bulk a
    // moment before the radio's calibration spike asks the AP2112K for its
    // current. See NET_RADIO_SETTLE_MS.
    LOG("[NET] 3V3 settle %u ms before the radio start\n", (unsigned)NET_RADIO_SETTLE_MS);
    delay(NET_RADIO_SETTLE_MS);

    // Pair the radio start with the rail it starts from. The ADC sees V_REG (the
    // source, upstream of the LDO), not the 3V3 node, but a low cell here is what
    // separates "the AP2112K had no dropout left" from "the source was fine and
    // the 3V3 load collapsed". One line per boot; compare it with the boots that
    // brown out. The 3V3 node itself needs a scope.
    adc_sample_battery();
    LOG("[NET] radio start: cell %u mV\n", (unsigned)adcVoltage);

    if (!_net_ap_start())
    {
        net_state = NET_DOWN;
        _net_cue(CUE_WIFI_FAIL);
        return;
    }
    net_state = NET_AP;

    // A fresh device announces itself (this is the cue that means "configure me");
    // a device with a saved network goes straight to the attempt, and the cue it
    // earns is WIFI_OK.
    if (slots == 0)
        _net_cue(CUE_AP_UP);

    net_retry_at_ms = millis() + NET_AP_SETTLE_MS;
}

void net_poll()
{
    if (active_mode != MODE_WIFI)
        return;

    switch (net_state)
    {
    case NET_ASSOC:
        if (WiFi.status() == WL_CONNECTED)
        {
            _net_on_connected();
            return;
        }
        if ((int32_t)(millis() - net_deadline_ms) >= 0)
        {
            LOG("[NET] slot %u did not associate\n", (unsigned)net_try_slot + 1);
            net_try_slot = 0xFF;
            WiFi.disconnect(false, false);
            _net_try_next();
        }
        return;

    case NET_STA:
        if (WiFi.status() != WL_CONNECTED)
        {
            LOG("[NET] station dropped — AP only, retry in %u s\n",
                (unsigned)(net_backoff_ms / 1000UL));
            // The OTA UDP socket lives on the station netif that just went away.
            // Close it now; _net_on_connected() starts a fresh one after the next
            // association.
            stop_OTA();
            // The station address is gone. Stop the responder rather than moving
            // it to the AP: an AP-only responder is exactly the stale identity
            // that made echoes.local intermittent.
            portal_mdns_stop();
            net_state = net_ap_running ? NET_AP : NET_DOWN;
            net_tried_mask = 0;
            net_retry_at_ms = millis() + net_backoff_ms;
            net_backoff_ms = (net_backoff_ms >= NET_RETRY_MAX_MS / 2) ? NET_RETRY_MAX_MS
                                                                      : net_backoff_ms * 2;
            _net_cue(CUE_WIFI_FAIL);
        }
        return;

    case NET_AP:
        // The settle window after boot, or the back-off after a failed round.
        if (net_retry_at_ms != 0 && (int32_t)(millis() - net_retry_at_ms) >= 0)
        {
            net_retry_at_ms = 0;
            net_tried_mask = 0;
            _net_try_next();
        }
        return;

    default:
        return;
    }
}

void net_restore()
{
    if (net_ap_running || WiFi.status() == WL_CONNECTED)
    {
        LOG("%s\n", "[NET] already up");
        return;
    }

    // Give the radio back the RAM the decoder is holding: this is the path a
    // standalone show, an alarm and the wake from standby all take, and the radio
    // will not initialise with a few KB free (it aborts inside lwIP).
    audio_stop_all();

    uint32_t heap_kb = ESP.getFreeHeap() / 1024;
    if (heap_kb < WIFI_MIN_HEAP_KB)
    {
        LOG("[NET] only %u KB free (need ~%u) — not bringing the radio back\n",
            (unsigned)heap_kb, (unsigned)WIFI_MIN_HEAP_KB);
        return;
    }

    net_tried_mask = 0;
    net_try_slot = 0xFF;
    if (!_net_ap_start())
    {
        net_state = NET_DOWN;
        return;
    }
    net_state = NET_AP;
    net_retry_at_ms = millis() + NET_AP_SETTLE_MS;

    // Routes and mDNS died with the radio; the station attempt that follows is the
    // state machine's job. Guard on portal_running: registering every handler twice
    // would double-claim them.
    if (!portal_running)
        start_wifi_portal();
}

void net_note_down()
{
    net_state = NET_DOWN;
    net_ap_running = false;
    net_try_slot = 0xFF;
    net_tried_mask = 0;
    net_retry_at_ms = 0;
}

bool net_sta_up()
{
    return WiFi.status() == WL_CONNECTED;
}

bool net_ap_up()
{
    return net_ap_running;
}

String net_ip()
{
    if (WiFi.status() == WL_CONNECTED)
        return WiFi.localIP().toString();
    if (net_ap_running)
        return WiFi.softAPIP().toString();
    return String("0.0.0.0");
}

// ---------------------------------------------------------------------------
// Slots and AP credentials (the console's data layer, phase 3)
// ---------------------------------------------------------------------------

uint8_t net_slot_count()
{
    uint8_t n = 0;
    for (uint8_t slot = 0; slot < NET_SLOT_COUNT; slot++)
    {
        char ssid[33] = "", pass[65] = "";
        if (_net_slot_read(slot, ssid, sizeof(ssid), pass, sizeof(pass)))
            n++;
    }
    return n;
}

bool net_slot_ssid(uint8_t slot, String &ssid)
{
    char s[33] = "", p[65] = "";
    if (!_net_slot_read(slot, s, sizeof(s), p, sizeof(p)))
        return false;
    ssid = String(s);
    return true;
}

void net_slot_save(uint8_t slot, const char *ssid, const char *pass)
{
    if (slot >= NET_SLOT_COUNT || ssid == nullptr)
        return;
    internal_storage.begin(NET_NS, false);
    internal_storage.putString(_net_slot_key(slot, "ssid").c_str(), ssid);
    internal_storage.putString(_net_slot_key(slot, "pass").c_str(), pass != nullptr ? pass : "");
    internal_storage.end();
    LOG("[NET] slot %u saved: %s\n", (unsigned)slot + 1, ssid);
}

void net_slot_forget(uint8_t slot)
{
    if (slot >= NET_SLOT_COUNT)
        return;
    internal_storage.begin(NET_NS, false);
    internal_storage.remove(_net_slot_key(slot, "ssid").c_str());
    internal_storage.remove(_net_slot_key(slot, "pass").c_str());
    if (net_last_slot == slot)
    {
        internal_storage.remove("last");
        net_last_slot = 0xFF;
    }
    internal_storage.end();
    LOG("[NET] slot %u forgotten\n", (unsigned)slot + 1);
}

void net_connect_slot(uint8_t slot)
{
    if (slot >= NET_SLOT_COUNT)
        return;
    // Whatever is associated now is the thing being replaced.
    net_last_slot = slot;
    net_tried_mask = 0;
    net_try_slot = 0xFF;
    stop_OTA(); // the old station netif is about to be replaced
    WiFi.disconnect(false, false);
    _net_try_next();
}

uint8_t net_active_slot()
{
    return net_last_slot;
}

void net_ap_credentials(String &ssid, String &pass)
{
    ssid = String(net_ap_ssid);
    pass = String(net_ap_pass);
}

void net_ap_credentials_set(const char *ssid, const char *pass)
{
    if (ssid == nullptr || ssid[0] == '\0')
        return;
    strlcpy(net_ap_ssid, ssid, sizeof(net_ap_ssid));
    strlcpy(net_ap_pass, (pass != nullptr) ? pass : "", sizeof(net_ap_pass));
    internal_storage.begin(NET_NS, false);
    internal_storage.putString("ap_ssid", net_ap_ssid);
    internal_storage.putString("ap_pass", net_ap_pass);
    internal_storage.end();
    LOG("[NET] AP credentials saved: %s (restart or re-open the AP to apply)\n", net_ap_ssid);
}

// How many phones/laptops are on the hotspot right now. The console shows it so a
// user can tell "nobody can reach me" from "the address is wrong".
uint8_t net_ap_clients()
{
    return net_ap_running ? (uint8_t)WiFi.softAPgetStationNum() : 0;
}

// Applies the stored AP credentials now. This drops every client on the hotspot —
// it is a deliberate user action from the console, so the page says so first.
bool net_ap_restart()
{
    if (net_ap_running)
    {
        LOG("[NET] restarting the AP with the saved credentials: %s\n", net_ap_ssid);
        WiFi.softAPdisconnect(true);
        net_ap_running = false;
    }
    const bool started = _net_ap_start();
    if (!started && net_state == NET_AP)
        net_state = NET_DOWN;
    else if (started && net_state == NET_DOWN)
        net_state = NET_AP;
    return started;
}

// One scan, as JSON: [{"ssid":"…","rssi":-55,"enc":true}, …]
//
// Blocking, by nature of the radio — 1-2 s, during which the loop stalls and the
// page waits. That is why it is a button and not part of /api/net. Scanning from
// AP_STA also makes the station skip a beacon, so never call it on a timer.
void net_scan(String &json)
{
    json = "[";
    int n = WiFi.scanNetworks(false, false);
    bool first = true;
    for (int i = 0; i < n; i++)
    {
        String ssid = WiFi.SSID(i);
        if (ssid.length() == 0)
            continue; // hidden networks carry nothing a user can pick
        if (!first)
            json += ",";
        first = false;
        json += "{\"ssid\":\"" + _json_escape(ssid) + "\""
                ",\"rssi\":" + String((int)WiFi.RSSI(i)) +
                ",\"enc\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? "true" : "false") +
                "}";
    }
    json += "]";
    WiFi.scanDelete();
    LOG("[NET] scan: %d network(s)\n", n);
}

#endif // SERVICE_NET_MANAGER
