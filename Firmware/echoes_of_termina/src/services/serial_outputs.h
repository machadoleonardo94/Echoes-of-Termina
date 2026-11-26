#if !defined(SERVICE_SERIAL_READINGS)
#define SERVICE_SERIAL_READINGS

#include "shared/dependencies.h"

void serial_outputs()
{
    loopCounter++;

    if (millis() - loopTimer > 10000)
    {
        LOG("[LOOP] %ld main loops in 10 s\n", (long)loopCounter);
        loopTimer = millis();
        loopCounter = 0;

        String tempIP = WiFi.localIP().toString();
        int8_t wifi_rssi = WiFi.RSSI();

        char macBuf[18];
        snprintf(macBuf, sizeof(macBuf), "%02X:%02X:%02X:%02X:%02X:%02X",
                 macAdress[0], macAdress[1], macAdress[2],
                 macAdress[3], macAdress[4], macAdress[5]);

        LOG("[HARDWARE] ip=%s mac=%s rssi=%d\n", tempIP.c_str(), macBuf, (int)wifi_rssi);
    }
}

#endif // SERVICE_SERIAL_READINGS
