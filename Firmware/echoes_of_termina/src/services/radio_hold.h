#if !defined(SERVICE_RADIO_HOLD)
#define SERVICE_RADIO_HOLD

#include <stdint.h>

// Its own header because wifi_portal.h, which offers the setting, is included before
// power_saving.h, which implements it.
//
// The owner can keep the radio past the idle window (console and app, stored in NVS):
//   SAVE     the five-minute window in power_saving.h, the default
//   PLAYING  the window starts only once playback ends
//   ALWAYS   the radio stays up, and the board stays awake with it
// A low cell overrides it, and so does an explicit Sleep or Power off.
enum RadioHold : uint8_t
{
    RADIO_HOLD_SAVE = 0,
    RADIO_HOLD_PLAYING = 1,
    RADIO_HOLD_ALWAYS = 2,
    RADIO_HOLD_COUNT
};

RadioHold power_radio_hold();
void power_set_radio_hold(RadioHold hold);

#endif // SERVICE_RADIO_HOLD
