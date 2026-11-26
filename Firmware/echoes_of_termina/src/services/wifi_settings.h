#if !defined(CONNECT_WIFI)
#define CONNECT_WIFI

#include "shared/dependencies.h"

#include "shared/constants.h"

WiFiClientSecure wifi_client;

void saveCredentials(const char *ssid, const char *password);
void loadCredentials(char *ssid, char *password);
void get_saved_wifi();
bool setup_WIFI(bool portal_enabled = true);

void saveCredentials(const char *ssid, const char *password)
{
    internal_storage.begin("wifi", false);
    internal_storage.putString("ssid", ssid);
    internal_storage.putString("password", password);
    internal_storage.end();
}

void loadCredentials(char *ssid = nullptr, char *password = nullptr)
{
    internal_storage.begin("wifi", true);

    if (ssid != nullptr)
    {
        String savedSSID = internal_storage.getString("ssid", "");
        strncpy(ssid, savedSSID.c_str(), 32);
        ssid[32] = '\0';
    }
    if (password != nullptr)
    {
        String savedPassword = internal_storage.getString("password", "");
        strncpy(password, savedPassword.c_str(), 32);
        password[32] = '\0';
    }
    internal_storage.end();
}

void get_saved_wifi()
{
    char *ssid;
    char *password;

    // Gets saved values on preferences
    LOG("[WIFI] getting saved credentials\n");

    // Tries to connect to saved network
    WiFi.setSleep(false);
    WiFi.mode(WIFI_AP_STA);
    // A line under construction: raw dots, then one stamped line that closes it.
    // log_raw() exists for exactly this — a prefix in the middle of the progress
    // would break the "still trying" display.
    log_raw("[WIFI] connecting to saved network ..");
    int dropCounter = 0;
    while (WiFi.status() != WL_CONNECTED)
    {
        log_raw(".");
        dropCounter++;
        delay(500);
        if (dropCounter > 8)
            break;
    }
    if (WiFi.status() == WL_CONNECTED)
    {
        LOG("\n[WIFI] connected, ip %s\n", WiFi.localIP().toString().c_str());
        return;
    }
    else
    {
        WiFi.mode(WIFI_OFF);
    }
    return;
}

bool setup_WIFI(bool portal_enabled)
{
    bool connected = false;

    // STA first, not AP_STA. The AP radio exists only for the configuration
    // portal; starting it at boot adds beacon traffic to the same instant as the
    // Wi-Fi calibration spike, which is where the V1 rail browns out. If the
    // portal is actually needed, WiFiManager switches to AP_STA itself.
    WiFi.mode(WIFI_STA);

#if defined(ECHOES_WIFI_TX_DBM) && (ECHOES_WIFI_TX_DBM > 0)
    // Bring-up knob (platformio.ini, N4 env). The driver's start calibration has
    // already happened, but scan/associate/TX are the sustained part of the
    // current draw; capping them for the association phase is what this buys.
    // Full power is restored once connected.
    WiFi.setTxPower((wifi_power_t)(ECHOES_WIFI_TX_DBM * 4));
    LOG("[WIFI] TX power capped at %d dBm until connected\n", (int)ECHOES_WIFI_TX_DBM);
#endif

    { // Scoped block so WiFiManager is destroyed before we start our own web server
        WiFiManager wifiManager;

        wifiManager.setAPCallback([](WiFiManager *myWiFiManager)
                                  {
            LOG("[WIFI] config portal up — ssid=%s ip=%s\n",
                myWiFiManager->getConfigPortalSSID().c_str(),
                WiFi.softAPIP().toString().c_str());
            // The hotspot only exists when there is nothing to connect to, which is
            // exactly the state a user cannot see: the board looks dead, and the phone
            // in their hand is the thing that would fix it. A repeating two-note beacon
            // says "come and configure me" without a screen. Played here rather than
            // from setup_WIFI()'s return, because autoConnect() blocks for up to a
            // minute and a cue after it would arrive a minute too late.
            cue_play_now(CUE_AP_UP); });

        wifiManager.setSaveConfigCallback([]()
                                          { LOG("[WIFI] credentials saved by the config portal\n"); });

        wifiManager.setConfigPortalTimeout(portal_enabled ? 60 : 1);

        // STA hostname (appears in the router's DHCP client list). Keep it
        // DNS-clean — no spaces — so it also shows up correctly on the network.
        wifiManager.setHostname("echoes");

        // Config-portal AP name shown when the device needs initial WiFi setup.
        if (!wifiManager.autoConnect("Echoes of Termina"))
        {
            LOG("[WIFI] no network — config portal timed out\n");
            connected = false;
        }
        else
        {
            connected = (WiFi.status() == WL_CONNECTED);
        }
        // wifiManager goes out of scope (its internal web server on port 80 stops here)
    }

    if (!connected)
    {
        // No network: announce it before mode_manager falls back to Bluetooth. The
        // fallback then plays "bt-wait" straight after, so the user hears the whole
        // story — "no WiFi" falling, then "I am a speaker now, waiting" rising.
        cue_play_now(CUE_WIFI_FAIL);
        return false;
    }

    LOG("[WIFI] connected, ip %s\n", WiFi.localIP().toString().c_str());
#if defined(ECHOES_WIFI_TX_DBM) && (ECHOES_WIFI_TX_DBM > 0)
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
#endif
    // The board is reachable now, which is the one piece of information the portal
    // address on a screen would have carried.
    cue_play_now(CUE_WIFI_OK);

    // Save credentials
    saveCredentials(WiFi.SSID().c_str(), WiFi.psk().c_str());

    // Start our persistent device portal (available at http://<localIP>/ )
    // startWebPortal();

    return true;
}

#endif // CONNECT_WIFI
