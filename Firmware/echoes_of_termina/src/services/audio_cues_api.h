#if !defined(SERVICE_AUDIO_CUES_API)
#define SERVICE_AUDIO_CUES_API

//? ------------------------------------------------------------------------------------------
//*! Audio cues — the vocabulary, on its own.
//*!
//*!  This header exists for one reason: INCLUDE ORDER. The state cues are requested from
//*!  places that are compiled before the cue engine itself can be:
//*!
//*!      services/net_manager.h       AP up, associated, failed (the radio's answers)
//*!      services/mode_manager.h       right after a2dp_sink.start() (waiting for a source)
//*!      services/wifi_portal.h        the alarm's restore after it stops
//*!
//*!  All of them are pulled in by shared/dependencies.h *before* services/audio_cues.h,
//*!  because the engine needs `active_mode`, `a2dp_sink` and `player` to exist first. So
//*!  the enum and the two entry points live here, the engine implements them there, and
//*!  the early headers can call them without knowing anything about how they are played.
//*!
//*!  Two entry points, two intents — see audio_cues.h for the full explanation:
//*!      cue_play(kind)      request a cue; whoever can render it (stream mixer or I2S
//*!                         wire) picks it up on its next pass. Non-blocking, safe from
//*!                         an event callback.
//*!      cue_play_now(kind)  play it HERE and NOW, returning when it is over. For boot
//*!                         and mode-transition states, where nothing else is running
//*!                         and the code after the call needs the wire back.
//? ------------------------------------------------------------------------------------------

#include <stdint.h>

// Kinds, in the order the UI and the state machine use them.
//
// CUE_VOLUME_TICK must stay LAST: it is the only kind whose pitch is supplied by the
// caller (the volume ramp reports the level by pitch, 400 Hz .. 1400 Hz).
//
// The five state cues below it are the ones that answer "what is the board doing?".
// They are grouped and named after the state, not the sound, so the pattern table in
// audio_cues.h reads as the state machine it announces.
enum CueKind : uint8_t
{
    CUE_PLAY = 0,   // rising two-tone: "playing"
    CUE_PAUSE,      // falling two-tone: "paused"
    CUE_NEXT,       // single mid blip
    CUE_CONFIRM,    // rising two-tone, higher: animation / wifi restored
    CUE_DENY,       // falling buzz: nothing to act on
    CUE_MODE,       // three-note arpeggio: mode switch accepted (before the reboot)
    CUE_BT_WAIT,    // Bluetooth mode, no source: "on, and waiting" (once per boot)
    CUE_BT_PAIRED,  // Bluetooth mode, a source connected
    CUE_AP_UP,      // WiFi mode, config hotspot created: "phone, configure me"
    CUE_WIFI_OK,    // WiFi mode, associated and addressed
    CUE_WIFI_FAIL,  // WiFi mode, no network (portal timeout / reconnect failed)
    CUE_LOW_BATTERY,// rail sagging: playback suspended, entering standby
    CUE_POWER_OFF,  // the last thing the device says before it goes quiet
    CUE_STANDBY,    // radios off and going quiet: the one message for the transition
    CUE_STRESS_START,  // a power characterisation run just began
    CUE_STRESS_CLEAR,  // ... and finished without a reset
    CUE_BROWNOUT,   // boot after ESP_RST_BROWNOUT: the rail went away mid-run
    CUE_VOLUME_TICK,
    CUE_KIND_COUNT
};

// A cue is a short sequence of tones. Frequencies are in Hz, durations in ms;
// a duration with hz == 0 marks a silence gap.
#define CUE_MAX_TONES 4

struct CueTone
{
    uint16_t hz;
    uint16_t ms;
};

// Requests a cue without waiting for it. Never blocks; callable from an event callback
// (the A2DP connection callback does exactly that). Whoever can render it — the stream
// mixer while music plays, the I2S wire while it does not — picks it up on its next pass.
void cue_play(CueKind kind, uint8_t param = 0);

// Plays a cue to completion on the calling task and returns true when it was heard.
// Returns false when the output stage is busy (a stream is playing) or unavailable.
// Blocks for the length of the cue — ~0.3 s — so it is for boot and mode transitions,
// never for a gesture response. See audio_cues.h for the wire rules.
bool cue_play_now(CueKind kind);

// ── Voice packs (docs/gesture-map-v3.md §8.6) ──────────────────────────────
//
// Packs are DISCOVERED, not declared: every directory under CUE_SOUNDS_DIR is a pack,
// named by the directory, and the console lists whatever is actually on the card. The
// alternative — a hardcoded list of pack numbers — has to agree with the card by
// faith, and the first time it disagrees the symptom is "silent pack", which reads
// like a hardware fault. It did exactly that once.
//
// "" means the built-in tones, and it is the DEFAULT: a card with nothing in
// /Echoes/Messages behaves exactly like a build without any of this.
#define CUE_SOUNDS_DIR "/Echoes/Messages"
#define CUE_VOICE_MAX 8      // directories listed; more than a character set is a bug
#define CUE_VOICE_NAME_LEN 32

// The selected pack, or "" for tones.
const char *cue_voice_get();
// Selects a pack by directory name ("" = tones). False when that pack is not on the
// card, so the console can refuse instead of storing a name that will never resolve.
bool cue_voice_set(const char *name);
// Re-reads the directory. The console calls this on every Sounds request, so a folder
// dropped onto the card appears without a reboot.
void cue_voice_rescan();
uint8_t cue_voice_count();
const char *cue_voice_at(uint8_t index);

// Plays the cue whose ASSET name is `name` ("ap-up", "bt-paired", …). False when the
// name is not one of the recorded cues; the card's test button uses this so the
// console never needs to know the enum.
bool cue_play_named(const char *name);
// True when the active pack actually has that recording on the card.
bool cue_asset_present(const char *name);

// One short tick whose pitch rises with the level (volume ramp).
void cue_volume_tick(uint8_t percent);

// True when tones can be mixed into a live Bluetooth stream (the mid-stream path).
bool cues_available();

// Pumps the direct-to-I2S cue path. Called once per loop(); a no-op outside Bluetooth
// mode and while nothing is playing, so it costs one comparison in the common case.
void cue_wire_pump();

#endif // SERVICE_AUDIO_CUES_API
