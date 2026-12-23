#if !defined(WIFI_PORTAL_H)
#define WIFI_PORTAL_H

//? ------------------------------------------------------------------------------------------
//*! WiFi portal — web server served over the local network in WiFi mode.
//*!
//*!  Routes:
//*!    GET  /              → Main window: now playing, volume, LED strip, alarm, SD card
//*!    GET  /control       → Control panel: status, diagnostics, logs, updates, technical
//*!    GET  /api/info      → JSON board/firmware identity and update capability
//*!    GET  /api/firmware  → JSON identity + staged image state (firmware card)
//*!    GET  /api/status    → JSON { ip, sd, playing, pos, dur, track, last_source,
//*!                           volume, radio, uptime_s, rail_mv, rssi, heap, ... }
//*!    GET  /api/files     → ?path=/Echoes[/...] → { path, parent, entries:[{name,path,isDir,size,playable}] }
//*!    POST /api/play      → body: path=<full SD path under /Echoes/>
//*!                           Answers immediately, then hands the track to the
//*!                           standalone player and drops Wi-Fi (see _play_standalone):
//*!                           playback cannot run with the radio up on a board
//*!                           without PSRAM, so this endpoint repurposes the same
//*!                           path the long-press show uses.
//*!    POST /api/play-last → start the last remembered source the same way an
//*!                           idle click does: the exact stream URL, or the exact
//*!                           SD file last played. 409 when nothing is remembered.
//*!    POST /api/stop      → stop playback
//*!    POST /api/pause     → toggle pause/resume; optional body: state=pause|resume
//*!    POST /api/next      → next track in current folder
//*!    POST /api/prev      → previous track in current folder
//*!    POST /api/volume    → body: v=<0-100>  (persisted to NVS, restored at boot)
//*!    POST /api/leds      → body: count=<1-200>, anim=<0|1|2>,
//*!                          layout=<0|1|2> and/or bright=<0-100>
//*!                          (all persisted; count/anim/layout applied live,
//*!                          brightness applied live even mid-show)
//*!    POST /api/leds/test → light the strip at the saved brightness for 1.5 s
//*!    POST /api/leds/layout-test → walk the 6 or 14 mirror pairs of Mask A/B
//*!    POST /api/delete    → body: path=<file under /Echoes/>
//*!    POST /api/rmdir     → body: path=<empty dir under /Echoes/>
//*!    POST /api/mkdir     → body: path=<new dir under /Echoes/>
//*!    POST /api/rename    → body: from=<...>&to=<...>
//*!    POST /api/upload    → multipart file upload to ?dir=/Echoes[/...] (field "file")
//*!    POST /api/stage-firmware → multipart upload (field "file") written to
//*!                           /firmware.bin with a /firmware.meta sidecar. Query:
//*!                           board, build, version, size, sha256 (all optional except
//*!                           board; sha256/size reject a bad or truncated image).
//*!                           Staging never flashes and never reboots.
//*!    POST /api/firmware/apply → verify the staged image, write /firmware.apply and
//*!                           reboot; updatefromSD() flashes it before WiFi starts.
//*!                           (N4 LITE: updatefromSD() hands it to the ota_1 updater.)
//*!    POST /api/firmware/force → write /firmware.force and reboot; skips metadata
//*!                           skips the metadata sidecar, still requires the image
//*!                           and board marker.
//*!    POST /api/reboot    → restart the board; does NOT apply a staged image
//*!    POST /api/power/sleep → quiet light sleep, touch to wake
//*!    POST /api/power/off → drive the 3V3 latch LOW (true off; external power to return)
//*!    GET  /api/clock     → JSON { epoch, local, source, synced, alarm:{...}, next_alarm }
//*!    POST /api/clock/sync → ask NTP for a fix (409 when Wi-Fi is down)
//*!    POST /api/clock/set  → manual time: year, month, day, hour, minute[, second]
//*!    GET  /api/alarm/sources → playable files under /Echoes for the alarm picker
//*!    POST /api/alarm      → enabled, hour, minute, source (one daily alarm)
//*!    POST /api/alarm/volume → body: v=<0-100>  (alarm-only level, persisted)
//*!    GET  /api/radio     → JSON { active, paused, url, station, title, error,
//*!                           heap, psram, favorites[3] }
//*!    POST /api/radio/play → body: url=http(s)://…  Queued, then connected
//*!                           from the main loop; unlike /api/play the radio
//*!                           stays UP, because the stream needs the network.
//*!    POST /api/radio/pause → toggle pause/resume of the current stream
//*!    POST /api/radio/stop  → stop the stream and free the decoder
//*!    POST /api/radio/favorite → body: slot=0..2&url=…  (empty url clears it)
//*!    POST /api/sdbench   → run the SD throughput check (Diagnostics card);
//*!                           409 while a decoder or show owns the SD bus
//? ------------------------------------------------------------------------------------------

// FTP is a build switch declared in shared/dependencies.h (PORTAL_ENABLE_FTP),
// so the FtpServer instance in library_objects.h is compiled out with it.
// Off by default: the portal covers file management, and FTP eats heap + SD
// bandwidth the audio path needs.

// Minimum free internal RAM before re-enabling WiFi. Measured on Echoes V1: a
// WiFi off/on cycle costs ~45 KB, and the portal + mDNS need slack on top.
// Below this the radio's own allocators fail (lwIP ERR_MEM / newlib lock init),
// which aborts and reboots rather than returning an error.
#define WIFI_MIN_HEAP_KB 70

#include "shared/dependencies.h"
#include "components/SDCARD/features/sd_benchmark.h"
#include <WebServer.h>
#include <vector>
#include <esp_sntp.h>
#include <sys/time.h>

static WebServer portal_server(80);

#include "services/radio_hold.h"
// Standby monitor hooks (services/power_saving.h is included after this file).
void power_saving_note_http();
void power_saving_note_page();
void power_saving_note_poll();
void power_saving_note_network_up();

// One shared rail/ADC sample (services/readings.h is included after this file,
// like telemetry.h, which declares the same prototype for its VOLT events).
// /api/status refreshes it so the Device Status card can show the live rail.
void adc_sample_battery();

// ---------------------------------------------------------------------------
// MP3 player state
// ---------------------------------------------------------------------------

// The ESP32-audioI2S `Audio` constructor installs I2S_NUM_0 immediately, which
// would clash with the A2DP sink's I2S_NUM_0 in Bluetooth mode. It is therefore
// created lazily, only when the portal (WiFi mode) starts.
static Audio *player = nullptr;
static bool portal_paused = false;  // explicit pause state (drives the lightshow playhead)
static bool portal_running = false; // portal server started (avoid double start)

static uint8_t player_volume = 21;          // 0..21 (ESP32-audioI2S volume steps)
static uint8_t player_volume_percent = 100; // authoritative 0..100 level (see _set_volume_percent)

// The alarm has its own persisted level, independent of the music volume: a
// silent queue with a loud wake-up is the point (music at 0%, alarm at 100%).
// Declared here because _play_path() picks it before the alarm block below.
static uint8_t alarm_volume_percent = 100;

// A low cell: the alarm keeps the amplifier and I2S alive, but the strip and the
// radio are dead weight. The owner's threshold (2026-12-08) is 3700 mV.
#ifndef POWER_ALARM_ONLY_MV
#define POWER_ALARM_ONLY_MV 3700
#endif
static bool alarm_audio_only = false; // current ring: speakers only
static std::vector<String> playlist;        // MP3 paths in the current folder
static size_t playlist_index = 0;
static String current_track = ""; // full SD path currently selected
static volatile bool player_eof = false;
// One `AUDIO ev=state` per track. The 10 s probe is serial-only, so a ring that
// decoded to eof and was never audible used to leave nothing on the card about
// the level the amplifier actually got.
static bool player_state_logged = false;
// The sample rate the I2S pins were last applied for; 0 = not applied yet.
static uint32_t pins_applied_rate = 0;

// ---------------------------------------------------------------------------
// Web radio state (experimental)
// ---------------------------------------------------------------------------
// A web stream is the one playback path that cannot drop the radio: the bytes
// arrive over Wi-Fi while the decoder feeds I2S. That is the opposite of the SD
// path (_play_standalone), so it gets its own queue instead of the pending_play
// one. The blocking TCP connect happens in the main loop, never in a handler, so
// the browser gets its reply and keeps polling /api/status.
//
// The favourite slots live in NVS namespace "radio" (fav0..fav2); they are the
// only persisted part. There are exactly three because the console shows three,
// and the array is what the API reads and writes.
#define RADIO_FAVORITE_COUNT 3
#define RADIO_URL_MAX_LEN 512
#define RADIO_PENDING_DELAY_MS 900  // let the 202 reply drain before connecting
#define RADIO_START_TIMEOUT_MS 6000 // "connected but no audio" verdict
#define RADIO_TLS_MIN_HEAP_KB 60    // mbedTLS handshake does not fit below this
#define RADIO_HTTP_MIN_HEAP_KB 18   // decoder + stream buffer headroom
// The stream input ring. 16 x 1600 = 25,600 B allocated, 1,600 B reserved tail,
// 24,000 B usable: ~1.5 s at 128 kbit/s and ~1.0 s at 192 kbit/s. The previous
// 12 x 1600 (17.6 KB usable) was ~1.1 s at 128 kbit/s; the field log showed the
// ring pinned full, so this extra 6.4 KB is burst/jitter margin, not a fix for a
// starved producer.
#define RADIO_STREAM_RING_BYTES (1600 * 16)
// A stream that has produced audio must keep advancing its playhead. isRunning()
// does not mean "audio is arriving": the library keeps m_f_running true while it
// retries a socket that is already gone, so a lost stream looks identical to a
// playing one and never reaches the timeout verdict below. Watch the playhead.
// One 10 s window is long enough to ride out a TCP retransmit and short enough
// that the mask does not sit silent for the rest of the evening.
#define RADIO_STALL_MS 10000         // no playhead progress = the stream is dead
#define RADIO_STALL_MAX_RETRIES 2    // automatic reopens before an error is reported
#define RADIO_STALL_REOPEN_MS 2500   // let the player teardown settle, then reopen
#define RADIO_STALL_RETRY_RESET_S 60 // this much continuous audio clears the retries
// Free heap at the first decoded second. Below this, lwIP cannot keep feeding a
// 128 kbit/s stream's TCP window while the console polls. Bench data (builds
// 26-28, gesture-map-v3.md §6.8) kept 18-24 KB while decoding; the field unit on
// 2026-11-28 ran at 12-14 KB and starved after 34 s. This is a warning line, not
// a refusal — a quiet, low-bitrate station may survive on less, and the stall
// watchdog is what actually acts.
#define RADIO_THIN_HEAP_KB 20
// Measured on Echoes V1 with the 8x512 I2S DMA patch (docs/webradio-memory-review.md):
//   new Audio()            ~30 KB   (16 KB DMA ring + object)
//   connecttohost()        ~29 KB   (25.6 KB input ring + TCP)
//   MP3 decoder buffers     22.7 KB (nine blocks, largest 8.7 KB)
// so a stream needs ~82 KB from the pre-player point, not the ~120 KB the
// 16x512 DMA version needed. These gates are that plus margin; they exist to
// refuse early with numbers, not to encode a hard hardware limit.
//
// Field measurement 2026-11-28 (V1, 12 LEDs, console open, AP+STA, build 51):
//   78 KB before the player -> 48 after new Audio() -> 38 connected -> 14 KB
//   once the MP3 decoder was up -> the stream starved at t=34 s. The same path
//   on the bench (builds 26-28) started at 89-90 KB, opened the stream at
//   47-56 KB and left 18-24 KB while decoding — so the field unit was roughly
//   10 KB short at the moment it mattered, not 14.
// The gates below cannot create RAM; what changed is that the 14 KB case is now
// reported as thin headroom and a stalled playhead is handled, not hung on.
#define RADIO_START_MIN_HEAP_KB 82  // before new Audio(): player + 25.6 KB ring + decoder + margin
#define RADIO_DECODE_MIN_HEAP_KB 52 // after new Audio(): 25.6 KB ring + decoder + margin

static bool radio_active = false; // a stream is loaded (playing or paused)
static bool radio_paused = false;
static bool radio_starting = false; // a queued/connecting stream
static String radio_url = "";       // last URL asked for (kept after a stop)
static String radio_station = "";   // ICY station name, when the server sends one
static String radio_title = "";     // ICY stream title / HTTP status line
static String radio_error = "";     // last failure, shown by the console
static uint32_t radio_started_ms = 0;
static uint32_t radio_open_heap_kb = 0; // free heap when the stream opened (for the OOM verdict)
static bool radio_eof_seen = false;     // audio_eof_stream() fired
static bool radio_running_seen = false; // first decoded second logged (not just isRunning())

// Playhead liveness. getAudioCurrentTime() is the only progress signal the
// library exposes for a webstream (getFilePos() stays 0 there). A frozen value
// while m_f_running is still true is the field "collapse": audio stops, the
// library keeps writing to a dead socket once a second, and the heap decays
// until the board reboots. See _radio_poll().
static uint32_t radio_playhead_s = 0;   // last getAudioCurrentTime() seen
static uint32_t radio_playhead_ms = 0;  // when it last changed
static uint8_t radio_stall_retries = 0; // automatic reopens since a user start

static bool radio_pending = false;
static String radio_pending_url = "";
static uint32_t radio_pending_at_ms = 0;

static String radio_favorites[RADIO_FAVORITE_COUNT];
static bool radio_favorites_loaded = false;

// Pending "play this now" request from POST /api/play. Playback needs the radio
// down (see _play_standalone), but the HTTP reply has to get out first, so the
// handler only queues the path and the main loop acts on it a moment later.
static String pending_play_path = "";
static uint32_t pending_play_at_ms = 0;

// POST /api/play-last for the SD branch. Radio is queued through radio_pending;
// the show branch has to scan the card and may tear Wi-Fi down, so it waits for
// the reply the same way a path play does.
static bool pending_play_last = false;
static uint32_t pending_play_last_at_ms = 0;

// How long POST /api/play waits before dropping the radio. The reply is a few
// bytes on a LAN, so this only has to cover one round trip.
#define PENDING_PLAY_DELAY_MS 900

// Forward declarations: the clock/alarm block sits above the player teardown
// and the Wi-Fi restore, so it can be declared before the definitions below.
// (The radio restore itself is net_restore(), declared in services/net_api.h.)
static void _release_audio();
static void _service_pending_play_last();
void audio_stop_all();
void trigger_standalone_show();
bool audio_play_last_sd();
bool audio_last_sd_available();
// Declared here because services/power_saving.h is included AFTER this file: the
// console's Sleep and Power off buttons reach functions the portal cannot otherwise see.
void power_saving_power_off();
void power_saving_power_off_latch();
void power_saving_enter_standby(const char *why);
bool clock_request_ntp(bool force);
void clock_set_manual_epoch(time_t epoch);
static void _alarm_start_playback(const String &source, bool repeat = true);
bool alarm_is_ringing();
bool alarm_is_enabled();
void alarm_armed_time(uint8_t &hour, uint8_t &minute);

// Called by ESP32-audioI2S when an MP3 finishes. Only set a flag here — the
// actual track advance happens after loop() returns, to avoid re-entrancy.
static void _telem_media(uint8_t kind, const char *ev, const String &path); // defined below

void audio_eof_mp3(const char *info)
{
    player_eof = true;
    if (telemetry_is_enabled())
        _telem_media(TELEM_AUDIO, "eof", current_track);
}

// Web-stream metadata. The library calls these from inside loop(), so they only
// copy into the radio state; nothing here may touch the decoder or the server.
// The strings are capped because ICY titles can be arbitrarily long and this is
// polled into /api/status.
void audio_showstation(const char *info)
{
    radio_station = info ? String(info).substring(0, 96) : "";
}

void audio_showstreamtitle(const char *info)
{
    radio_title = info ? String(info).substring(0, 120) : "";
}

// The library declares audio_info() weak and calls it WITHOUT a null check from a
// few paths — showCodecParams() for AAC/M4A (Audio.cpp:4003/4008/4012) and the
// WAV error path (:1275). The examples define it; this firmware did not, so the
// first AAC stream (antena1.newradio.it, ADIF) jumped to address 0:
// InstrFetchProhibited, PC 0x00000000, EXCVADDR 0x0, right after "first frame".
// Defining it makes those calls safe and puts the codec parameters in the log.
// Serial trace of the library's own messages (connection, buffer sizing, codec
// parameters, "slow stream" warnings). Off by default: several lines per
// connection, and the [RADIO] lines already carry the negotiated format. Build
// with -DECHOES_AUDIO_TRACE=1 when a stream misbehaves.
#ifndef ECHOES_AUDIO_TRACE
#define ECHOES_AUDIO_TRACE 0
#endif

void audio_info(const char *info)
{
#if ECHOES_AUDIO_TRACE
    if (info != nullptr && info[0] != '\0')
        LOG("[AUDIO] %s\n", info);
#else
    (void)info;
#endif
}

// A webstream came to an end: a dropped connection, or a finite file served as a
// stream. The poll turns this into a state change after player->loop() returns.
void audio_eof_stream(const char *info)
{
    (void)info;
    if (radio_active)
        radio_eof_seen = true;
    telemetry_event(TELEM_RADIO, "ev=eof");
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static String _json_escape(const String &s)
{
    String out;
    out.reserve(s.length() + 8);
    for (unsigned i = 0; i < s.length(); i++)
    {
        char c = s[i];
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20)
            {
                char b[8];
                snprintf(b, sizeof(b), "\\u%04x", (unsigned char)c);
                out += b;
            }
            else
                out += c;
        }
    }
    return out;
}

static String _base_name(const String &path)
{
    int slash = path.lastIndexOf('/');
    return slash < 0 ? path : path.substring(slash + 1);
}

// Media telemetry helpers. Basenames only (privacy D6): the directory says more
// about the owner than is needed to debug "wrong song"/"went silent".
static void _telem_media(uint8_t kind, const char *ev, const String &path)
{
    char kv[128];
    String name = path.length() > 0 ? _base_name(path) : String("-");
    snprintf(kv, sizeof(kv), "ev=%s,file=%s", ev, name.c_str());
    telemetry_event(kind, kv);
}

// Host only, no path or query: enough to identify the station server, nothing
// about the rest of the URL.
static String _url_host(const String &url)
{
    int s = url.indexOf("://");
    s = (s >= 0) ? s + 3 : 0;
    int e = url.indexOf('/', s);
    String host = (e >= 0) ? url.substring(s, e) : url.substring(s);
    return host.substring(0, 48);
}

// Log values must not contain commas.
static void _radio_telem_error(const String &error)
{
    char clean[72];
    size_t i = 0;
    for (; i < error.length() && i + 1 < sizeof(clean); i++)
        clean[i] = (error[i] == ',') ? ';' : error[i];
    clean[i] = '\0';
    char kv[96];
    snprintf(kv, sizeof(kv), "ev=fail,err=%s", clean);
    telemetry_event(TELEM_RADIO, kv);
}

static String _parent_path(const String &path)
{
    if (path == "/" || path == "/Echoes")
        return "/";
    int slash = path.lastIndexOf('/');
    if (slash <= 0)
        return "/";
    return path.substring(0, slash);
}

// A child of the SD card root (never the root itself).
static bool _valid_sd_child(const String &path)
{
    return path.length() > 1 && path.startsWith("/") &&
           path.indexOf("..") < 0 && path.indexOf("//") < 0;
}

static bool _valid_sd_path(const String &path)
{
    return path == "/" || _valid_sd_child(path);
}

static String _path_child(const String &dir, const String &name)
{
    return (dir == "/" ? String("/") : dir + "/") + name;
}

// True when `path` is `base` or inside it. Used to protect the app's folders and
// to find the played file when its folder is moved.
static bool _path_under(const String &path, const String &base)
{
    return path == base || path.startsWith(base + "/");
}

static String _path_moved(const String &path, const String &from, const String &to)
{
    if (path == from)
        return to;
    if (path.startsWith(from + "/"))
        return to + path.substring(from.length());
    return path;
}

// The app writes into these folders, so they cannot be deleted, renamed or moved
// away from the file browser.
static bool _protected_sd_path(const String &path)
{
    return path == "/Echoes" || path == "/Echoes/Music" ||
           path == "/Echoes/Lightshows" || path == "/Echoes/logs";
}

// Strictly a child of /Echoes (a file/dir inside it, never /Echoes itself).
static bool _valid_echoes_child(const String &path)
{
    return _valid_sd_child(path) && path.startsWith("/Echoes/");
}

// /Echoes or anything inside it (for directory navigation).
static bool _valid_echoes_path(const String &path)
{
    if (path == "/Echoes")
        return true;
    return _valid_echoes_child(path);
}

static bool _ends_with_ci(const String &name, const char *ext)
{
    int el = (int)strlen(ext);
    return name.length() >= (unsigned)el &&
           name.substring(name.length() - el).equalsIgnoreCase(ext);
}

// Formats the ESP32-audioI2S decoder can actually play back.
// NOTE: it has NO OPUS/OGG-Vorbis decoder — .opus and .ogg are not playable.
static bool _is_playable(const String &name)
{
    return _ends_with_ci(name, ".mp3") || _ends_with_ci(name, ".aac") ||
           _ends_with_ci(name, ".m4a") || _ends_with_ci(name, ".wav") ||
           _ends_with_ci(name, ".flac") || _ends_with_ci(name, ".raw");
}

// Audio formats the player can stream (and that belong in /Music)
static bool _is_audio(const String &name)
{
    return _ends_with_ci(name, ".mp3") || _ends_with_ci(name, ".wav") ||
           _ends_with_ci(name, ".flac") || _ends_with_ci(name, ".aac") ||
           _ends_with_ci(name, ".m4a") || _ends_with_ci(name, ".ogg") ||
           _ends_with_ci(name, ".opus");
}

// Lightshow scripts (text instructions for the LED engine)
static bool _is_lightshow(const String &name)
{
    return _ends_with_ci(name, ".echoes");
}

static uint8_t _volume_step(uint8_t percent)
{
    uint16_t step = ((uint16_t)percent * 21) / 100;
    if (step > 21)
        step = 21;
    return (uint8_t)step;
}

// The authoritative level, 0..100. NOT derived back from player_volume: that
// 0..21 step is too coarse to ramp on, because 61% and 66% both land on step 13
// (66 * 21 / 100 == 13), so a 5%-per-tick volume ramp that read its position back
// out of the step would stall at the first rounding boundary.
static uint8_t _volume_percent()
{
    return player_volume_percent;
}

// ---------------------------------------------------------------------------
// Volume persistence — NVS namespace "audio", key "volume" (0..100 percent).
// The percent is stored rather than the 0..21 player step so the saved level
// survives a change of the decoder's step range.
// ---------------------------------------------------------------------------

static uint8_t volume_persisted_percent = 0xFF; // sentinel: nothing written yet

static void _save_volume(uint8_t percent)
{
    if (percent == volume_persisted_percent)
        return; // skip redundant writes while the UI slider repeats a value
    internal_storage.begin("audio", false);
    internal_storage.putUChar("volume", percent);
    internal_storage.end();
    volume_persisted_percent = percent;
    LOG("[PORTAL] Volume saved to NVS: %u%%\n", (unsigned)percent);
}

// The single writer for the local player's volume. Both the portal's slider and
// the button ramp go through here, which is what stops them from fighting: the
// percent is stored, the decoder step is derived from it, and NVS is written
// once. Safe with no player alive — the percent is kept and _ensure_player()
// applies it when the next track starts.
//
// `persist` exists for the ramp. A hold re-levels every 150 ms
// (buttons.h BTN_REPEAT_MS), and writing NVS on every tick meant ~20 flash write
// cycles for one three-second hold — measured in the log as one
// "Volume saved to NVS" line per tick. The ramp therefore persists on its first
// tick and again when the finger comes up, and not in between.
static void _set_volume_percent(uint8_t percent, bool persist = true)
{
    if (percent > 100)
        percent = 100;
    player_volume_percent = percent;
    player_volume = _volume_step(percent);
    if (player != nullptr)
        player->setVolume(player_volume);
    if (persist)
        _save_volume(percent);
}

static uint8_t _load_volume_percent()
{
    internal_storage.begin("audio", true);
    uint8_t percent = internal_storage.getUChar("volume", _volume_percent());
    internal_storage.end();
    if (percent > 100)
        percent = 100;
    volume_persisted_percent = percent;
    _set_volume_percent(percent);
    LOG("[PORTAL] Volume loaded from NVS: %u%%\n", (unsigned)percent);
    return percent;
}

// ---------------------------------------------------------------------------
// Playlist
// ---------------------------------------------------------------------------

// Upper bound on how many paths one playlist may hold. Building it happens while
// the radio is down (~86 KB free), so the cap is not about the tight moment — it is
// there so a card with hundreds of projects cannot turn the list into tens of
// kilobytes of Strings for a walk that starts at the current track anyway.
// Reaching it is logged, never silent.
#define PLAYLIST_MAX_TRACKS 128

static void _sort_playlist()
{
    for (size_t i = 1; i < playlist.size(); i++)
    {
        String key = playlist[i];
        int j = (int)i - 1;
        while (j >= 0 && playlist[j] > key)
        {
            playlist[j + 1] = playlist[j];
            j--;
        }
        playlist[j + 1] = key;
    }
}

// The first playable file inside *dir* ("" when there is none).
//
// This is the shape of a Lightshows project: one audio file plus its .echoes, so
// "the project's song" is simply the first playable entry.
static String _first_playable_in(const String &dir)
{
    String found = "";
    if (!sdcard)
        return found;
    File d = SD_MMC.open(dir.c_str());
    if (!d || !d.isDirectory())
    {
        if (d)
            d.close();
        return found;
    }
    File f = d.openNextFile();
    while (f)
    {
        if (!f.isDirectory())
        {
            String path = String(f.path());
            if (_is_playable(_base_name(path)))
            {
                found = path;
                break;
            }
        }
        f = d.openNextFile();
    }
    d.close();
    return found;
}

// True for a directory that is itself a Lightshows project folder — a direct child
// of /Echoes/Lightshows, i.e. exactly the folder shape that holds one song.
static bool _is_lightshows_project_dir(const String &dir)
{
    const char *kBase = "/Echoes/Lightshows/";
    size_t base_len = strlen(kBase);
    if (!dir.startsWith(kBase) || dir.length() <= base_len)
        return false;
    return dir.indexOf('/', (unsigned)base_len) < 0;
}

// One track per Lightshows project, sorted by path.
//
// Why this exists: a project folder holds exactly ONE audio file, so a per-folder
// playlist is a one-entry list — and _play_next()/_play_prev() wrap a one-entry
// list straight back onto itself. That is the "next song restarts the same song"
// bug, and the same wrap is why every track looped forever at its natural end: the
// transport was right, the playlist it walked was too narrow. When the current
// folder IS a project folder, the playlist therefore becomes the collection.
static void _build_lightshows_playlist()
{
    playlist.clear();
    if (!sdcard)
        return;
    File root = SD_MMC.open("/Echoes/Lightshows");
    if (!root || !root.isDirectory())
    {
        if (root)
            root.close();
        return;
    }

    File d = root.openNextFile();
    while (d)
    {
        if (d.isDirectory())
        {
            String track = _first_playable_in(String(d.path()));
            if (track.length() > 0)
            {
                if (playlist.size() >= PLAYLIST_MAX_TRACKS)
                {
                    LOG("[PORTAL] Playlist capped at %u tracks — the rest of the collection is not walked\n",
                        (unsigned)PLAYLIST_MAX_TRACKS);
                    break;
                }
                playlist.push_back(track);
            }
        }
        d = root.openNextFile();
    }
    root.close();
    _sort_playlist();
}

static void _build_playlist(const String &dir)
{
    playlist.clear();
    if (!sdcard)
        return;

    File root = SD_MMC.open(dir.c_str());
    if (!root || !root.isDirectory())
    {
        if (root)
            root.close();
        return;
    }

    File f = root.openNextFile();
    while (f)
    {
        if (!f.isDirectory())
        {
            String path = String(f.path());
            if (_is_playable(_base_name(path)))
                playlist.push_back(path);
        }
        f = root.openNextFile();
    }
    root.close();

    // A single track in a project folder is not a playlist of one; it is one entry
    // of the Lightshows collection. Widen it so "next" has somewhere to go.
    if (playlist.size() <= 1 && _is_lightshows_project_dir(dir))
        _build_lightshows_playlist();
    else
        _sort_playlist();
}

// Forward declaration — defined below (attaches the lightshow for a track)
static void _sync_lightshow(const String &audio_path);

// Forward declaration — defined far below, once the WiFi teardown helpers exist.
static void _service_pending_play();

// Reads the file through the app's own SD handle, independently of the audio
// library, so a missing/empty/corrupt file can be told apart from the library
// failing to consume a good one. Also prints the first bytes: "ID3" or an MP3
// frame sync (0xFFEx) is what the library's parser looks for.
static void _log_sd_file(const char *path)
{
    File f = SD_MMC.open(path, FILE_READ);
    if (!f || f.isDirectory())
    {
        LOG("[AUDIO] SD open FAILED: %s\n", path);
        if (f)
            f.close();
        return;
    }

    uint8_t magic[4] = {0, 0, 0, 0};
    f.read(magic, sizeof(magic));
    bool id3 = (magic[0] == 'I' && magic[1] == 'D' && magic[2] == '3');
    bool sync = (magic[0] == 0xFF && (magic[1] & 0xE0) == 0xE0);
    LOG("[AUDIO] SD file %u bytes, first4=%02X %02X %02X %02X (ID3=%d MP3sync=%d)\n",
        (unsigned)f.size(), magic[0], magic[1], magic[2], magic[3], id3, sync);
    f.close();
}

// Reports the decoder's state right after a file was handed to it. The audio
// library logs its failures with log_e(), which CORE_DEBUG_LEVEL=0 compiles out,
// so when a decoder silently refuses to start this is the only visible trace:
// a decoder that never initialised keeps the library's defaults (16 kHz, mono
// bookkeeping) and isRunning() stays false.
//
// NOTE: those defaults on their own do NOT prove a failure. Measured on a
// successful play, the call right after connecttoFS() still reported
// rate=16000 dur=0 because the header had not been parsed yet; the probe 10 s
// later showed rate=48000 running=1 t=4. Judge by isRunning() and getFilePos().
static void _log_player_state(const char *tag)
{
    if (player == nullptr)
    {
        LOG("%s\n", "[AUDIO] player not created");
        return;
    }

    uint32_t heap_kb = ESP.getFreeHeap() / 1024;
    LOG("[AUDIO] %s -> running=%d rate=%u ch=%u bits=%u vol=%u/%u dur=%u s size=%u heap=%u KB\n",
        tag,
        player->isRunning() ? 1 : 0,
        (unsigned)player->getSampleRate(),
        (unsigned)player->getChannels(),
        (unsigned)player->getBitsPerSample(),
        (unsigned)player->getVolume(),
        (unsigned)player_volume,
        (unsigned)player->getAudioFileDuration(),
        (unsigned)player->getFileSize(),
        (unsigned)heap_kb);

    // The DecodePath needs ~32 KB of DMA-capable internal RAM for its I2S DMA
    // buffers alone (16 x 512 frames), plus the decoder's own buffers, and DMA
    // memory must come from internal RAM even when PSRAM is fitted. Measured
    // headroom: ~45 KB in the old configuration where the portal played with the
    // radio up (the one that produced no audio), 86 KB after wifi_disable_for_show().
    if (!player->isRunning() && heap_kb < 64)
        LOG("%s\n", ("[AUDIO] NOTE: only " + String(heap_kb) +
                     " KB internal RAM left — the I2S DMA + decoder buffers may not fit. "
                     "The play path should have torn WiFi down first; check the [MEM] lines.")
                        .c_str());
}

// Creates the player if it does not exist yet.
//
// The Audio constructor is the ONLY place ESP32-audioI2S installs I2S_NUM_0, and
// i2s_driver_install() is the only consumer of the DMA block. With the vendored
// 8x512 configuration that is 16 KB (see lib/ESP32-audioI2S), so the install fits
// alongside the portal: measured 92 -> 62 KB free with Wi-Fi up. The old
// 16x512 build needed a WiFi teardown for the same call.
//
// `for_stream` chooses the input ring. A web stream gets 16 x 1600 = 25.6 KB,
// of which 1.6 KB is the library's reserved tail, so the usable ring is 24.0 KB:
// ~1.5 s at 128 kbit/s and ~1.0 s at 192 kbit/s. The old 4.8 KB ring was a
// 14 KB-heap compromise; with the BT reservation released (mode_manager.h) the
// stream has ~91 KB left at the decoder without SD and ~63 KB with it. SD files
// keep the 4.8 KB ring: a card read does not need network jitter margin, and the
// show path needs the heap more. Must happen before the first connecttohost() —
// the library refuses a resize after the audio path is initialised.
static void _ensure_player(bool for_stream = false)
{
    if (player != nullptr)
        return;

    player = new Audio();
    if (player == nullptr)
    {
        LOG("%s\n", "[AUDIO] could not allocate the player");
        return;
    }
    player->setBufsize(for_stream ? RADIO_STREAM_RING_BYTES : (1600 * 4), -1);
    if (!player->setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT))
        LOG("%s\n", "[AUDIO] I2S pinout refused — nothing can reach the amplifier");
    // An alarm has its own level, and _play_path() applies it before connecttoFS.
    // Seeding the music level here would print "Volume loaded from NVS: 33%" in the
    // middle of a ring (2026-12-09), hand the decoder the wrong level for a beat,
    // and rewrite the music level in NVS just as the flash gets busy.
    if (!alarm_is_ringing())
    {
        _load_volume_percent();
        player->setVolume(player_volume);
    }
}

// ---------------------------------------------------------------------------
// Web radio — persistence, open/stop/pause, polling and handlers
// ---------------------------------------------------------------------------

static String _radio_fav_key(uint8_t slot)
{
    return String("fav") + String((unsigned)slot);
}

static void _radio_save_favorite(uint8_t slot)
{
    if (slot >= RADIO_FAVORITE_COUNT)
        return;
    internal_storage.begin("radio", false);
    internal_storage.putString(_radio_fav_key(slot).c_str(), radio_favorites[slot]);
    internal_storage.end();
    LOG("[RADIO] Favorite %u saved: %s\n", (unsigned)(slot + 1),
        radio_favorites[slot].c_str());
}

// Loads the three slots once. On the very first boot only, it seeds one working
// stream plus the two URLs the bench asked to test. Those two are web pages, not
// streams; they are here so the console can demonstrate what happens, and are
// meant to be overwritten. `seeded` makes this a one-time act: clearing all three
// slots later must stay cleared.
static void _radio_load_favorites()
{
    if (radio_favorites_loaded)
        return;
    radio_favorites_loaded = true;

    internal_storage.begin("radio", true);
    bool seeded = internal_storage.getBool("seeded", false);
    for (uint8_t i = 0; i < RADIO_FAVORITE_COUNT; i++)
        radio_favorites[i] = internal_storage.getString(_radio_fav_key(i).c_str(), "");
    internal_storage.end();

    if (seeded)
        return;

    radio_favorites[0] = "http://stream.laut.fm/lofi";
    radio_favorites[1] = "https://lofi.radio/";
    radio_favorites[2] = "https://studio.lofigirl.com/projects/medieval-lofi";
    for (uint8_t i = 0; i < RADIO_FAVORITE_COUNT; i++)
        _radio_save_favorite(i);

    internal_storage.begin("radio", false);
    internal_storage.putBool("seeded", true);
    internal_storage.end();
}

static bool _radio_url_valid(const String &url)
{
    return url.startsWith("http://") || url.startsWith("https://");
}

static void _radio_set_error(const String &error)
{
    radio_error = error;
    _radio_telem_error(error);
    LOG("[RADIO] %s\n", error.c_str());
}

// Stops the stream and releases the decoder. radio_url survives so the console
// can show what was being played; the error does too, unless cleared here.
static void _radio_stop(bool clear_error = true)
{
    // A stream never reaches eof, so this is its only terminal event. Emit it
    // while radio_active still describes what stopped.
    if ((radio_active || radio_starting) && telemetry_is_enabled())
        telemetry_event(TELEM_RADIO, "ev=stop");
    radio_pending = false;
    radio_pending_url = "";
    radio_active = false;
    radio_paused = false;
    radio_starting = false;
    radio_eof_seen = false;
    radio_station = "";
    radio_title = "";
    if (clear_error)
        radio_error = "";
    _release_audio();
}

// ---------------------------------------------------------------------------
// Last source — what a click from idle starts (docs/gesture-map-v3.md §4.3)
// ---------------------------------------------------------------------------
//
// "Play the last source" is why the wall product needs no menu: a mask that is
// used the same way every evening should come back to the same thing. The KIND and
// the actual path are both persisted, so a cold boot returns to the same stream or
// the same SD file instead of a random show. The radio URL and the SD path are
// separate keys: losing Wi-Fi must still leave the last card source playable, and
// leaving the card unplugged must not erase the last station.
//
// The values are cached in RAM as well: /api/status reports the kind on every poll,
// and an NVS read per poll is pointless for values only this file writes.
static String _last_source_kind;
static String _last_radio_url;
static String _last_sd_path;
static bool _last_source_kind_loaded = false;

static void _last_source_kind_load()
{
    if (_last_source_kind_loaded)
        return;
    _last_source_kind_loaded = true;
    // Read-WRITE on purpose: a namespace that has never been written does not
    // exist, and a read-only open logs nvs_open NOT_FOUND on the first boot.
    internal_storage.begin("audio", false);
    // isKey() before getString(): reading a key that does not exist makes
    // Preferences log `[E] getString(): nvs_get_str len fail: last NOT_FOUND` on
    // every first boot and every play (bench, 2026-11-27 14:11).
    _last_source_kind = internal_storage.isKey("last")
                            ? internal_storage.getString("last", "")
                            : String();
    _last_radio_url = internal_storage.isKey("url")
                          ? internal_storage.getString("url", "")
                          : String();
    _last_sd_path = internal_storage.isKey("path")
                        ? internal_storage.getString("path", "")
                        : String();
    internal_storage.end();
}

// "" when the device has never played anything, else "radio" or "show".
const char *audio_last_source_kind()
{
    _last_source_kind_load();
    return _last_source_kind.c_str();
}

// The exact stream last opened, or the exact SD file last started. Either may be
// empty independently — a device that only ever played the card has no URL.
const char *audio_last_radio_url()
{
    _last_source_kind_load();
    return _last_radio_url.c_str();
}

const char *audio_last_sd_path()
{
    _last_source_kind_load();
    return _last_sd_path.c_str();
}

static void _save_last_source(const char *kind, const String &path)
{
    _last_source_kind_load();
    const bool radio = (strcmp(kind, "radio") == 0);
    String &slot = radio ? _last_radio_url : _last_sd_path;
    if (_last_source_kind == kind && slot == path)
        return; // play/stop loops must not wear flash on every press

    _last_source_kind = kind;
    slot = path;
    internal_storage.begin("audio", false);
    internal_storage.putString("last", kind);
    internal_storage.putString(radio ? "url" : "path", path);
    internal_storage.end();
    LOG("[CTRL] last source: %s %s\n", kind, path.c_str());
}

bool audio_last_source_is_radio()
{
    return strcmp(audio_last_source_kind(), "radio") == 0;
}

// True when the remembered SD file (or a playable file inside the remembered
// folder) is still on the card. Used by the console before it promises a start.
bool audio_last_sd_available()
{
    _last_source_kind_load();
    if (!sdcard || _last_sd_path.length() == 0)
        return false;

    File f = SD_MMC.open(_last_sd_path.c_str());
    if (!f)
    {
        // The file was renamed or removed: the folder it lived in is the last
        // surviving trace of the source, so try that before giving up.
        const String dir = _parent_path(_last_sd_path);
        return dir.length() > 0 && _first_playable_in(dir).length() > 0;
    }
    const bool is_dir = f.isDirectory();
    f.close();

    if (!is_dir)
        return _is_playable(_base_name(_last_sd_path));
    return _first_playable_in(_last_sd_path).length() > 0;
}

// Queues any valid URL. Never connects from here: _radio_open() talks to the host
// for seconds, and this is reached from a button handler.
static int8_t _radio_queue_url(const String &url)
{
    if (!_radio_url_valid(url))
        return -1;
    // A person asking for a station is a fresh start: the stall budget resets.
    radio_stall_retries = 0;
    radio_pending = true;
    radio_pending_url = url;
    radio_pending_at_ms = millis() + RADIO_PENDING_DELAY_MS;
    LOG("[CTRL] radio queued: %s\n", url.c_str());
    return 0;
}

static int8_t _radio_queue_favorite(int8_t slot)
{
    if (slot < 0 || slot >= RADIO_FAVORITE_COUNT)
        return -1;
    if (_radio_queue_url(radio_favorites[(uint8_t)slot]) < 0)
        return -1;
    LOG("[CTRL] radio favourite %u queued: %s\n",
        (unsigned)(slot + 1), radio_favorites[(uint8_t)slot].c_str());
    return slot;
}

// The stream that was opened last, else the first usable favourite.
static int8_t _radio_last_or_first_favorite()
{
    _radio_load_favorites();
    if (_radio_url_valid(radio_url))
        for (uint8_t i = 0; i < RADIO_FAVORITE_COUNT; i++)
            if (radio_favorites[i] == radio_url)
                return (int8_t)i;
    for (uint8_t i = 0; i < RADIO_FAVORITE_COUNT; i++)
        if (_radio_url_valid(radio_favorites[i]))
            return (int8_t)i;
    return -1;
}

// Starts the remembered stream, or a favourite when the remembered URL is gone.
//
// Returns the queued favourite index (0-based), -2 when the exact remembered URL
// was queued but is not one of the favourites, or -1 when nothing could be queued.
// Callers must treat both non-negative and -2 as success.
int8_t audio_radio_start_last()
{
    _last_source_kind_load();
    _radio_load_favorites();

    if (_radio_url_valid(_last_radio_url) && _radio_queue_url(_last_radio_url) >= 0)
    {
        for (uint8_t i = 0; i < RADIO_FAVORITE_COUNT; i++)
            if (radio_favorites[i] == _last_radio_url)
                return (int8_t)i;
        return -2;
    }

    return _radio_queue_favorite(_radio_last_or_first_favorite());
}

// Advances to the next usable favourite, wrapping. Returns the queued index, or
// -1 when there is nowhere to advance to (no stream active, or a single
// favourite — the caller reports that as a deny rather than a no-op).
int8_t audio_next_favorite()
{
    if (!radio_active)
        return -1;
    _radio_load_favorites();

    int8_t start = -1;
    for (uint8_t i = 0; i < RADIO_FAVORITE_COUNT; i++)
        if (radio_favorites[i] == radio_url)
        {
            start = (int8_t)i;
            break;
        }

    for (uint8_t step = 1; step <= RADIO_FAVORITE_COUNT; step++)
    {
        uint8_t slot = (uint8_t)(((int)start + 1 + (int)step - 1) % RADIO_FAVORITE_COUNT);
        if ((int8_t)slot == start)
            continue; // lands back on the stream already playing
        if (_radio_queue_favorite((int8_t)slot) >= 0)
            return (int8_t)slot;
    }
    return -1;
}

// Opens *url* with the radio already up. Returns with radio_active set when the
// TCP connection was established; silence after that is caught by _radio_poll().
static void _radio_open(const String &url)
{
    radio_pending = false;
    radio_pending_url = "";
    radio_eof_seen = false;
    radio_station = "";
    radio_title = "";
    radio_error = "";

    // The SD player and the stream share one decoder + I2S port. Drop whatever
    // was loaded — including a paused SD track — before building the stream.
    _release_audio();
    radio_url = url;
    radio_active = false;
    radio_starting = true;
    radio_playhead_s = 0;
    radio_playhead_ms = millis();

    // Preflight the whole radio budget before touching the heap. With the
    // 8x512 DMA patch, new Audio() costs ~30 KB (16 KB of it the DMA ring),
    // connecttohost() adds ~29 KB (25.6 KB input ring + TCP) and the helix MP3
    // decoder needs 22.7 KB in nine blocks (largest 8.7 KB) — ~82 KB from here.
    // With the portal up a V1 sits at ~95 KB; the gate keeps margin and refuses
    // with numbers instead of spending the heap and reporting "not a playable
    // stream" six seconds later.
    uint32_t heap_kb = ESP.getFreeHeap() / 1024;
    if (heap_kb < RADIO_START_MIN_HEAP_KB)
    {
        radio_starting = false;
        _radio_set_error("only " + String(heap_kb) + " KB free — a stream needs ~" +
                         String((unsigned)RADIO_START_MIN_HEAP_KB) +
                         " KB for the player, input ring and decoder; play from the card instead");
        return;
    }

    _ensure_player(true);
    if (player == nullptr)
    {
        radio_starting = false;
        _radio_set_error("could not create the audio player (out of RAM)");
        return;
    }

    heap_kb = ESP.getFreeHeap() / 1024;
    if (heap_kb < RADIO_DECODE_MIN_HEAP_KB)
    {
        radio_starting = false;
        _radio_set_error("only " + String(heap_kb) + " KB left after the audio ring — the decode path needs ~" +
                         String((unsigned)RADIO_DECODE_MIN_HEAP_KB) + " KB (input buffer + decoder)" +
                         (url.startsWith("https://")
                              ? " (https needs ~" + String((unsigned)RADIO_TLS_MIN_HEAP_KB) + " KB on top)"
                              : ""));
        _release_audio();
        return;
    }
    radio_open_heap_kb = heap_kb;

    LOG("[RADIO] Opening %s (heap %u KB, psram %u KB)\n", url.c_str(),
        (unsigned)heap_kb, (unsigned)(ESP.getPsramSize() / 1024));
    radio_running_seen = false;
    if (!player->connecttohost(url.c_str()))
    {
        radio_starting = false;
        _radio_set_error("connect failed — DNS, port or timeout");
        _release_audio();
        return;
    }

    // TCP is up. Whether there is audio behind it is decided by the header parse
    // in player->loop() and visible as isRunning() == false soon after. The timer
    // starts after the blocking connect so a slow handshake is not counted as
    // "connected but silent".
    radio_started_ms = millis();
    radio_active = true;
    radio_starting = false;
    radio_paused = false;
    portal_paused = false;
    _save_last_source("radio", url);
    LOG("[RADIO] Stream connected (free heap %u KB)\n",
        (unsigned)(ESP.getFreeHeap() / 1024));
    {
        char kv[80];
        snprintf(kv, sizeof(kv), "ev=connected,host=%s", _url_host(radio_url).c_str());
        telemetry_event(TELEM_RADIO, kv);
    }
}

// Runs a queued /api/radio/play after its reply has drained, like _service_pending_play.
static void _service_pending_radio()
{
    if (!radio_pending)
        return;
    if ((int32_t)(millis() - radio_pending_at_ms) < 0)
        return;

    String url = radio_pending_url;
    radio_pending = false;
    radio_pending_url = "";
    _radio_open(url);
}

// Watches a connected stream: detects a URL that returned a web page, a dropped
// connection, and a decoder that never started. Deletes the player on failure so
// the heap goes back to the portal instead of being held by a dead stream.
static void _radio_poll()
{
    if (!radio_active && !radio_starting)
        return;

    static uint32_t last_ms = 0;
    uint32_t now = millis();
    if (now - last_ms < 500)
        return;
    last_ms = now;

    if (radio_starting || player == nullptr)
        return;

    if (radio_eof_seen)
    {
        radio_eof_seen = false;
        radio_active = false;
        _radio_set_error(radio_title.length() ? radio_title : "stream ended");
        _release_audio();
        return;
    }

    if (radio_paused)
        return;

    // -- playhead liveness ----------------------------------------------------
    // The one thing that separates "playing" from "wedged": a live stream moves
    // getAudioCurrentTime() forward every second. The library keeps isRunning()
    // true while it retries a dead socket, so without this check a lost stream is
    // indistinguishable from a playing one and the mask stays silent until the
    // heap runs out (field log 2026-11-28: t frozen at 34 s, one
    // "write(): fail ... errno: 11" per second, heap 9 -> 8 KB).
    if (player->isRunning())
    {
        const uint32_t pos = player->getAudioCurrentTime();

        if (pos != radio_playhead_s)
        {
            // The first *decoded* second is the first moment the format is real.
            // Right after connecttohost() isRunning() is already true but the
            // library still reports its 16 kHz/mono defaults, so the old probe
            // here printed a rate the stream did not actually use.
            if (!radio_running_seen && pos > 0)
            {
                radio_running_seen = true;
                const uint32_t kb = ESP.getFreeHeap() / 1024;
                LOG("[RADIO] decoder running: rate=%u ch=%u bits=%u (heap %u KB)\n",
                    (unsigned)player->getSampleRate(),
                    (unsigned)player->getChannels(),
                    (unsigned)player->getBitsPerSample(),
                    (unsigned)kb);
                // Numbers, not a refusal: a quiet low-bitrate station can live on
                // less, and the watchdog below is what actually acts.
                if (kb < RADIO_THIN_HEAP_KB)
                    LOG("[RADIO] thin headroom: %u KB free while decoding, ~%u KB needed for the "
                        "TCP window + console — a stall is likely (the console is the other user of "
                        "this heap; a PSRAM board has the headroom)\n",
                        (unsigned)kb, (unsigned)RADIO_THIN_HEAP_KB);
            }
            radio_playhead_s = pos;
            radio_playhead_ms = now;
            // Continuous playback is the only thing that clears the reopen budget.
            if (pos >= RADIO_STALL_RETRY_RESET_S && radio_stall_retries)
                radio_stall_retries = 0;
            return;
        }

        // A stream that never reports a position cannot be watched this way; the
        // 6 s "no audio" verdict below is what catches those.
        if (radio_playhead_s == 0)
            return;

        if (now - radio_playhead_ms < RADIO_STALL_MS)
            return;

        // Stalled. Release first: deleting the player is what stops the library's
        // own retry loop (the 1 Hz write failures in the log) and hands the whole
        // audio footprint back before the reopen.
        const uint32_t stuck_s = (now - radio_playhead_ms) / 1000UL;
        const uint32_t heap_kb = ESP.getFreeHeap() / 1024;
        LOG("[RADIO] stalled at t=%u s — no progress for %u s (heap %u KB), releasing the player\n",
            (unsigned)radio_playhead_s, (unsigned)stuck_s, (unsigned)heap_kb);
        telemetry_event(TELEM_RADIO, "ev=stall");

        String stalled_url = radio_url;
        _release_audio();

        radio_stall_retries++;
        if (radio_stall_retries <= RADIO_STALL_MAX_RETRIES)
        {
            // Reopen behind the loop, exactly like a console Play, so the status
            // polls keep answering while the player is rebuilt.
            radio_error = "stream stalled — reconnecting (" +
                          String((unsigned)radio_stall_retries) + "/" +
                          String((unsigned)RADIO_STALL_MAX_RETRIES) + ")";
            radio_pending = true;
            radio_pending_url = stalled_url;
            radio_pending_at_ms = millis() + RADIO_STALL_REOPEN_MS;
            LOG("[RADIO] reopen %u/%u queued in %u ms\n",
                (unsigned)radio_stall_retries, (unsigned)RADIO_STALL_MAX_RETRIES,
                (unsigned)RADIO_STALL_REOPEN_MS);
        }
        else
        {
            _radio_set_error("stream stalled — no audio for " + String((unsigned)stuck_s) +
                             " s at " + String((unsigned)heap_kb) + " KB free; stopped after " +
                             String((unsigned)RADIO_STALL_MAX_RETRIES) + " reconnects");
        }
        return;
    }

    if (now - radio_started_ms < RADIO_START_TIMEOUT_MS)
        return;

    radio_active = false;
    if (radio_title.startsWith("HTTP/"))
        _radio_set_error("server answered " + radio_title);
    else if (radio_open_heap_kb < RADIO_DECODE_MIN_HEAP_KB ||
             ESP.getFreeHeap() / 1024 < RADIO_HTTP_MIN_HEAP_KB)
        _radio_set_error("no audio — the decoder could not allocate its buffers (" +
                         String((unsigned)radio_open_heap_kb) + " KB free when the stream opened, ~" +
                         String((unsigned)RADIO_DECODE_MIN_HEAP_KB) + " KB needed)");
    else
        _radio_set_error("no audio — no decodable frames (a web page, or a codec the stream does not announce)");
    _release_audio();
}

static bool _radio_toggle_pause()
{
    if (!radio_active || player == nullptr)
        return false;
    if (!player->pauseResume())
        return false;
    radio_paused = !radio_paused;
    // The lightshow playhead and the standby monitor both read portal_paused.
    portal_paused = radio_paused;
    // A pause freezes the playhead on purpose. Re-arm the watchdog clock on the
    // resume, or the first poll after a long pause would see a 10 s "stall".
    radio_playhead_ms = millis();
    LOG("[RADIO] %s\n", radio_paused ? "Paused" : "Resumed");
    return true;
}

// Idempotent pause / resume, for the button map's hold and click
// (docs/gesture-map-v3.md §4.3). The map needs "pause, never resume" and
// "resume, never pause"; the toggle above cannot express either, which is why
// these exist rather than a second caller of it.
//
// Both report whether they CHANGED the state: an already-paused stream is a
// no-op, and the map says a hold on a paused source must be silent, not a second
// confirmation blink.
static bool _radio_pause()
{
    if (!radio_active || player == nullptr || radio_paused)
        return false;
    return _radio_toggle_pause();
}

static bool _radio_resume()
{
    if (!radio_active || player == nullptr || !radio_paused)
        return false;
    return _radio_toggle_pause();
}

// Live input-ring figures for the console. The library default for a RAM-only
// build is 5 x 1600 = 8 KB, but _ensure_player() raises streams to 16 x 1600 =
// 25.6 KB (24.0 KB usable after the 1.6 KB reserved tail). The console must
// report that ring, not the library default.
//
// Only call this while a stream is loaded: before InBuff::init() the pointers
// are null, and freeSpace() would underflow to 0xFFFFFFFF.
static void _json_radio_buffer(String &json)
{
    if (player == nullptr || !radio_active)
    {
        json += ",\"buf_filled\":0,\"buf_free\":0,\"buf_size\":0";
        return;
    }
    const uint32_t filled = player->inBufferFilled();
    const uint32_t free_bytes = player->inBufferFree();
    json += ",\"buf_filled\":" + String(filled);
    json += ",\"buf_free\":" + String(free_bytes);
    // freeSpace() already subtracts the sentinel byte, so this is the usable ring.
    json += ",\"buf_size\":" + String(filled + free_bytes + 1);
}

static void _json_radio(String &json)
{
    json += ",\"radio\":{\"active\":";
    json += radio_active ? "true" : "false";
    json += ",\"paused\":";
    json += radio_paused ? "true" : "false";
    json += ",\"starting\":";
    json += (radio_starting || radio_pending) ? "true" : "false";
    json += ",\"url\":\"" + _json_escape(radio_url) + "\"";
    json += ",\"station\":\"" + _json_escape(radio_station) + "\"";
    json += ",\"title\":\"" + _json_escape(radio_title) + "\"";
    json += ",\"error\":\"" + _json_escape(radio_error) + "\"";
    _json_radio_buffer(json);
    json += "}";
}

static void _play_index(int idx)
{
    int n = (int)playlist.size();
    if (n == 0 || player == nullptr)
        return;
    if (idx < 0)
        idx = n - 1;
    if (idx >= n)
        idx = 0;
    playlist_index = (size_t)idx;
    current_track = playlist[playlist_index];
    portal_paused = false;
    player_state_logged = false;
    pins_applied_rate = 0;
    // Keep the remembered source in step with auto-advance and next/previous, not
    // just with an explicit play: after a playlist has moved on, "the last played
    // path" is this track, and a cold boot should resume it rather than track 1.
    if (!alarm_is_ringing() && SD_MMC.exists(current_track.c_str()))
        _save_last_source("show", current_track);
    _log_sd_file(current_track.c_str());
    if (!player->connecttoFS(SD_MMC, current_track.c_str()))
        LOG("[AUDIO] connecttoFS FAILED for %s\n", current_track.c_str());
    // The same event an explicit play writes. Without it an auto-advanced track
    // produces an `eof` and no `start`, so a playlist reads as a run of endpoints
    // with no beginnings — every track after the first is invisible to playtime
    // analysis (2026-12-02 18:59:52: Katzenjammer ends, Astronomia runs 3 minutes
    // and is only ever seen as an eof).
    _telem_media(TELEM_AUDIO, player->isRunning() ? "start" : "error", current_track);
    player->setVolume(player_volume);
    LOG("[PORTAL] Playing: %s  (track %u/%u)\n", current_track.c_str(),
        (unsigned)(playlist_index + 1), (unsigned)playlist.size());
    _log_player_state("play_index");
    _sync_lightshow(current_track);
}

static void _play_next()
{
    if (playlist.empty())
        return;
    _play_index((int)playlist_index + 1);
}

static void _play_prev()
{
    if (playlist.empty())
        return;
    _play_index((int)playlist_index - 1);
}

static bool _play_path(const String &path)
{
    if (player == nullptr)
        return false;
    _build_playlist(_parent_path(path));
    playlist_index = 0;
    for (size_t i = 0; i < playlist.size(); i++)
    {
        if (playlist[i] == path)
        {
            playlist_index = i;
            break;
        }
    }
    current_track = path;
    portal_paused = false;
    player_state_logged = false;
    pins_applied_rate = 0;
    _log_sd_file(path.c_str());
    // Track-start memory watermark (work order §3.1): one serial line per start.
    // Deliberately not a key on the AUDIO telemetry record — the bench tools
    // parse that line by position.
    LOG("[AUDIO] start free=%u KB max=%u KB\n",
        (unsigned)(ESP.getFreeHeap() / 1024),
        (unsigned)(ESP.getMaxAllocHeap() / 1024));
    // Before connecttoFS so the first sample is already at the right level: an
    // alarm must not begin at the music level (possibly 0%) for a few ms.
    // The alarm has its own level; music keeps the Volume card's setting.
    player->setVolume(alarm_is_ringing() ? _volume_step(alarm_volume_percent)
                                         : player_volume);
    if (!player->connecttoFS(SD_MMC, path.c_str()))
    {
        LOG("[AUDIO] connecttoFS FAILED for %s\n", path.c_str());
        _telem_media(TELEM_AUDIO, "error", path);
        _log_player_state("play_path");
        return false;
    }
    _telem_media(TELEM_AUDIO, player->isRunning() ? "start" : "error", path);
    LOG("[PORTAL] Playing: %s  (track %u/%u)\n", path.c_str(),
        (unsigned)(playlist_index + 1), (unsigned)playlist.size());
    _log_player_state("play_path");
    _sync_lightshow(path);
    return true;
}

// ---------------------------------------------------------------------------
// Lightshow <-> audio sync
// ---------------------------------------------------------------------------

// Returns a best-effort ms position of the audio player. getAudioCurrentTime()
// only reports whole seconds, so the value is interpolated with millis() to
// sub-second resolution. Freezes while paused/stopped (portal_paused).
static uint32_t _audio_position_ms()
{
    static uint32_t last_sec = 0xFFFFFFFF; // sentinel: no reading taken yet
    static uint32_t last_at_ms = 0;
    static uint32_t frozen_pos_ms = 0;
    if (player == nullptr)
        return frozen_pos_ms;
    if (portal_paused || !player->isRunning())
        return frozen_pos_ms; // frozen playhead while paused / stopped
    uint32_t sec = player->getAudioCurrentTime();
    if (sec != last_sec)
    {
        last_sec = sec;
        last_at_ms = millis();
        frozen_pos_ms = sec * 1000UL;
    }
    else
    {
        // Interpolate, but only briefly. If the decoder stops advancing —
        // stalled, seeking, or never started — the playhead must FREEZE, not
        // run away with millis(). The old unbounded version did exactly that:
        // getAudioCurrentTime() sat at 0, and because last_sec started at 0 the
        // first comparison matched, so the playhead became raw uptime (1,032,234 ms
        // in the log). The engine then fired the entire show at once.
        uint32_t since = millis() - last_at_ms;
        if (since < 1000)
            frozen_pos_ms = sec * 1000UL + since;
    }
    return frozen_pos_ms;
}

// Finds the .echoes lightshow that belongs to an audio file in a Lightshows
// project folder. Prefers a stem match (Beethoven.mp3 -> Beethoven.echoes),
// then the folder's .echoes only when it is unambiguous.
static String _find_lightshow_for(const String &audio_path)
{
    if (!sdcard || !audio_path.startsWith("/Echoes/Lightshows/"))
        return "";
    String dir = _parent_path(audio_path);
    String stem = _base_name(audio_path);
    int dot = stem.lastIndexOf('.');
    if (dot > 0)
        stem = stem.substring(0, dot);

    String candidate = dir + "/" + stem + ".echoes";
    if (SD_MMC.exists(candidate.c_str()))
        return candidate;

    String found = "";
    File d = SD_MMC.open(dir.c_str());
    if (d && d.isDirectory())
    {
        File f = d.openNextFile();
        while (f)
        {
            String name = _base_name(f.name());
            if (!f.isDirectory() && _is_lightshow(name))
            {
                if (found.length() == 0)
                    found = dir + "/" + name;
                else
                {
                    found = ""; // ambiguous — do not guess
                    break;
                }
            }
            f = d.openNextFile();
        }
        d.close();
    }
    return found;
}

// Loads and attaches the lightshow for *audio_path* (or stops any running one).
//
// ONLY a Lightshows project can have a show. Everything else — the plain-audio
// library under /Echoes/Music included — must not even look: no card access, and
// no "[Lightshow] No .echoes found" line per track. That line read as "the
// firmware went hunting on the card for this song", which it never did, and the
// rule it was standing in for is worth stating once: the show lives next to the
// audio file, and only /Echoes/Lightshows/<project>/ has that shape.
static void _sync_lightshow(const String &audio_path)
{
    // A low-cell alarm is speakers only: no authored show, no generated frames.
    if (alarm_audio_only)
    {
        lightshow_stop();
        return;
    }
    if (!audio_path.startsWith("/Echoes/Lightshows/"))
    {
        lightshow_stop();
        return;
    }
    String show = _find_lightshow_for(audio_path);
    if (show.length() == 0)
    {
        LOG("[Lightshow] No .echoes found for %s\n", audio_path.c_str());
        lightshow_stop();
        return;
    }
    LOG("[Lightshow] Attaching %s\n", show.c_str());
    if (load_lightshow(show.c_str()))
        lightshow_play();
    else
        lightshow_stop();
}

// ---------------------------------------------------------------------------
// Embedded HTML pages
// ---------------------------------------------------------------------------
// The console is split in two so the everyday page stays about the mask and the
// maintenance surface stays out of the way:
//   /         Main window   — now playing, volume, LED strip, alarm, SD card
//   /control  Control panel — device status, diagnostics, logs, updates, technical
// The readable sources are web/portal.html and web/control.html.
// tools/build_web.py is a pre-build step: it removes the file:// preview mock,
// strips full-line JS comments and indentation, and writes the gzip arrays to
// generated/web_pages.h. The firmware serves those arrays from .rodata.
#include "generated/web_pages.h"



// ---------------------------------------------------------------------------
// Page handlers
// ---------------------------------------------------------------------------

// A console page used to go out as ONE 32 KB write. On a slow client that write
// blocked the main loop for 1.5-2.2 s even with a healthy heap, and for 10-19 s
// once the decoder had left only 9-11 KB and lwIP could not allocate the TX pbuf
// chain. The I2S DMA is 93 ms, so every console reload during a stream starved
// the decoder and looked like a radio stall (field log 2026-11-28:
// [LOOP] portal blocked 18918 ms, then [RADIO] stalled).
//
// The gzip payload is ~8.5 KB (/) and ~14.2 KB (/control): small enough that the
// browser decompresses it, and short enough that the remaining 1 KB chunks keep
// the decoder pumped. Keep the chunking: _radio_poll() may release the player on
// a stall, and the console must not be held hostage by the radio.
#define PORTAL_PAGE_CHUNK 1024

// `total` is the compressed length and MUST be passed explicitly: gzip data
// contains NUL bytes, so strlen_P on this array would truncate the page.
static void _portal_send_page_gz(const uint8_t *page, size_t total)
{
    portal_server.sendHeader("Content-Encoding", "gzip");
    portal_server.setContentLength(total);
    portal_server.send(200, "text/html", ""); // headers only; body follows

    while (total > 0)
    {
        const size_t n = (total > PORTAL_PAGE_CHUNK) ? PORTAL_PAGE_CHUNK : total;
        portal_server.sendContent_P((PGM_P)page, n);
        page += n;
        total -= n;

        // A client that stops reading makes each send() wait out its socket
        // timeout; 14 chunks of that is over a minute, which is a slow page load
        // rather than a stalled loop.
        esp_task_wdt_reset();

        if (player != nullptr)
        {
            player->loop();
            _radio_poll();
        }
    }
}

// A reload answers 304 and sends no body, which is the cheapest possible page
// load. Cache-Control: no-cache means "keep it, but revalidate every time"; the
// ETag is what makes that revalidation a header exchange instead of a page body.
// The generated header derives the tag from the minified content hash, so a page
// edit invalidates the cache even if ECHOES_BUILD_ID was not bumped.
static bool _portal_not_modified(const char *etag)
{
    if (portal_server.header("If-None-Match") != etag)
        return false;
    portal_server.send(304);
    return true;
}

static void _portal_root()
{
    power_saving_note_page();

    portal_server.sendHeader("Cache-Control", "no-cache");
    portal_server.sendHeader("Vary", "Accept-Encoding");
    portal_server.sendHeader("ETag", PORTAL_HTML_GZ_ETAG);
    if (_portal_not_modified(PORTAL_HTML_GZ_ETAG))
        return;

    _portal_send_page_gz(PORTAL_HTML_GZ, sizeof(PORTAL_HTML_GZ));
}

static void _portal_control()
{
    power_saving_note_page();

    portal_server.sendHeader("Cache-Control", "no-cache");
    portal_server.sendHeader("Vary", "Accept-Encoding");
    portal_server.sendHeader("ETag", CONTROL_HTML_GZ_ETAG);
    if (_portal_not_modified(CONTROL_HTML_GZ_ETAG))
        return;

    _portal_send_page_gz(CONTROL_HTML_GZ, sizeof(CONTROL_HTML_GZ));
}

static void _portal_status()
{
    // The page's own 3 s timer. It proves a console exists (longer quiet window)
    // but is not user activity — see power_saving.h.
    power_saving_note_poll();

    uint32_t now_ms = millis();

    // Name the client every five minutes at most, so an unexpected poller (a
    // forgotten tab on another device) can be identified from the serial log.
    {
        static uint32_t last_client_log = 0;
        if (now_ms - last_client_log > 300000)
        {
            last_client_log = now_ms;
            LOG("[HTTP] /api/status from %s\n",
                portal_server.client().remoteIP().toString().c_str());
        }
    }

    // Rail voltage for the status card. The cached sample is refreshed at most
    // once a second: the card polls every 3 s and wants the rail under the
    // current LED/radio load, but a tab left open (or three of them) must not
    // turn the ADC into a busy loop. The sample goes through readings.h's single
    // ADC path so the ×4 divider and calibration stay in one place.
    static uint32_t rail_sampled_ms = 0;
    static bool rail_sampled = false;
    if (!rail_sampled || now_ms - rail_sampled_ms >= 1000)
    {
        rail_sampled = true;
        rail_sampled_ms = now_ms;
        adc_sample_battery();
    }

    // RSSI is only meaningful while associated. The portal is also reachable on
    // the provisioning soft AP, where there is no station signal to report.
    int rssi = (WiFi.status() == WL_CONNECTED) ? (int)WiFi.RSSI() : 0;

    bool running = (player != nullptr) && player->isRunning();
    uint32_t pos = 0, dur = 0;
    if (player != nullptr)
    {
        pos = player->getAudioCurrentTime();  // seconds
        dur = player->getAudioFileDuration(); // seconds
    }
    // The address the console is being read over: the station's when associated,
    // the AP's when only the hotspot is up (a fresh device, or after a drop).
    String json = "{\"ip\":\"" + net_ip() + "\""
                                            // Which interface that address belongs to. The pages use it for the
                                            // degraded note: on the hotspot there is no uplink, so the radio card
                                            // says why instead of failing at Play (§6.7).
                                            ",\"net\":\"" +
                  (net_sta_up() ? "sta" : (net_ap_up() ? "ap" : "down")) + "\""
                                                                           ",\"sd\":" +
                  (sdcard ? "true" : "false") +
                  ",\"playing\":" + (running ? "true" : "false") +
                  ",\"show\":" + (is_lightshow_playing() ? "true" : "false") +
                  ",\"pos\":" + String(pos) +
                  ",\"dur\":" + String(dur) +
                  ",\"heap\":" + String(ESP.getFreeHeap()) +
                  // Largest allocatable block, for the playback heap watermark
                  // (work order §3.1). Bytes, like heap.
                  ",\"max_block\":" + String(ESP.getMaxAllocHeap()) +
                  // Device-status telemetry. uptime_s is millis()/1000 (it stops
                  // across light sleep, like the serial log's uptime stamp);
                  // rail_mv is the rail node after the board's divider.
                  ",\"uptime_s\":" + String(now_ms / 1000UL) +
                  ",\"rail_mv\":" + String((unsigned long)adcVoltage) +
                  // Held state of charge and its state. `batt_mv` is the cell:
                  // V_REG on V1, the cell divider on V2/V3. -1 until sampled.
                  // See services/battery_gauge.h.
                  ",\"batt_mv\":" + String(battery_gauge_cell_mv()) +
                  ",\"batt_pct\":" + String(battery_gauge_percent()) +
                  ",\"batt_state\":\"" + String(battery_gauge_state()) + "\"" +
                  ",\"rssi\":" + String(rssi) +
                  ",\"track\":\"" + _json_escape(current_track) + "\"" +
                  // What the deck's Play button starts from idle. Empty until
                  // the device has played something at least once.
                  ",\"last_source\":\"" + _json_escape(audio_last_source_kind()) + "\"" +
                  ",\"volume\":" + String(_volume_percent()) +
                  // The alarm level is separate by design (a silent queue must still
                  // wake the room), so `volume` above stays the music control; these
                  // two say what a ring is actually using.
                  ",\"alarm_ringing\":" + String(alarm_is_ringing() ? "true" : "false") +
                  ",\"alarm_volume\":" + String((unsigned)alarm_volume_percent) +
                  // LED strip state. `cap` is the per-count safety ceiling and
                  // `bright` the user level (percent of that ceiling); `eff` is the
                  // value actually handed to setBrightness. `ma` is the worst-case
                  // current at `eff`, so the UI can show what brightness costs.
                  ",\"leds\":" + String((unsigned)majora_led_count) +
                  ",\"anim\":" + String((unsigned)led_anim_mode_get()) +
                  // 0=strip/no remap, 1=Mask A, 2=Mask B. The FFT reads the band
                  // table; the envelope reads the shared height order. See
                  // docs/led-mask-layout.md.
                  ",\"layout\":" + String((unsigned)led_layout_get()) +
                  ",\"bright\":" + String((unsigned)led_brightness_percent()) +
                  ",\"cap\":" + String((unsigned)led_brightness_ceiling()) +
                  ",\"eff\":" + String((unsigned)led_effective_brightness()) +
                  ",\"ma\":" + String((unsigned)led_worst_case_ma()) +
                  // Current budget (strip white current, 60 mA/LED) and what the
                  // last rail measurement implies. See services/led_config.h.
                  ",\"budget\":" + String((unsigned)led_budget_milliamps()) +
                  ",\"budget_min\":" + String((unsigned)LED_BUDGET_MIN_MA) +
                  ",\"budget_max\":" + String((unsigned)LED_BUDGET_MAX_MA) +
                  ",\"suggest\":" + String((unsigned)led_suggested_budget_ma()) +
                  // Diagnostics flag only. The card's numbers (files, KB, free
                  // space) come from /api/logs on demand: walking the directory
                  // on every one-second status poll would be silly.
                  ",\"logs\":{\"enabled\":" + String(telemetry_is_enabled() ? "true" : "false") +
                  ",\"deferred\":" + String((unsigned long)telemetry_deferred_count()) + "}";
    _json_radio(json);
    json += "}";
    portal_server.send(200, "application/json", json);
}

// ---------------------------------------------------------------------------
// Firmware identity and staged-image state
// ---------------------------------------------------------------------------

// Fields shared by /api/info and /api/firmware. Kept in one place so the console's
// board/version comparison cannot drift between the two endpoints.
static String _firmware_identity_fields()
{
    String json = "\"board\":\"" + _json_escape(ECHOES_BOARD_ID) + "\"";
    json += ",\"board_name\":\"" + _json_escape(echoes_board_name()) + "\"";
    json += ",\"chip\":\"ESP32\"";
    json += ",\"flash_mb\":" + String((unsigned)ECHOES_FLASH_MB);
    json += ",\"psram\":" + String(ESP.getPsramSize() > 0 ? "true" : "false");
    json += ",\"ota\":" + String(ECHOES_OTA ? "true" : "false");
    json += ",\"sd_update\":" + String(ECHOES_SD_RECOVERY ? "true" : "false");
    json += ",\"partition\":\"" + _json_escape(ECHOES_PARTITION_LAYOUT) + "\"";
    json += ",\"fw\":\"" + _json_escape(ECHOES_FW_VERSION) + "\"";
    json += ",\"build\":" + String(FIRMWARE_BUILD);
    json += ",\"built\":\"" + _json_escape(String(__DATE__) + " " + String(__TIME__)) + "\"";
    return json;
}

static void _portal_info()
{
    power_saving_note_poll();
    String json = "{\"schema\":1,\"device\":\"echoes-of-termina\",\"protocol\":1,";
    json += _firmware_identity_fields();
    json += ",\"mac\":\"" + _json_escape(WiFi.macAddress()) + "\"";
    json += ",\"hostname\":\"echoes\"";
    json += ",\"features\":[\"wifi\",\"bt\",\"sd\",\"led\"";
#if ECHOES_OTA
    json += ",\"ota\"";
#endif
    json += "]";
    json += ",\"max_leds\":" + String((unsigned)MAJORA_MAX_LEDS);
    json += ",\"manifest_url\":\"" + _json_escape(String(ECHOES_UPDATE_MANIFEST_URL)) + "\"";
    json += "}";
    portal_server.send(200, "application/json", json);
}

static void _portal_firmware()
{
    power_saving_note_poll();
    String json = "{" + _firmware_identity_fields();
    json += ",\"sd\":" + String(sdcard ? "true" : "false");

    if (sdcard)
    {
        uint64_t total = SD_MMC.totalBytes();
        uint64_t used = SD_MMC.usedBytes();
        uint64_t free_bytes = (total > used) ? (total - used) : 0;
        json += ",\"sd_total_kb\":" + String((unsigned long)(total / 1024));
        json += ",\"sd_free_kb\":" + String((unsigned long)(free_bytes / 1024));
    }

#if ECHOES_FW_STAGE
    bool present = sdcard && SD_MMC.exists(ECHOES_FW_IMAGE_PATH);
    bool armed = present &&
                 (SD_MMC.exists(ECHOES_FW_ARM_PATH) || SD_MMC.exists(ECHOES_FW_FORCE_PATH));
    EchoesFwMeta meta = EchoesFwMeta{};
    bool meta_ok = false;
    if (sdcard)
        meta_ok = echoes_fw_meta_load(SD_MMC, meta);

    uint32_t bytes = 0;
    bool ready = false;
    const char *reason = "";
    if (present)
    {
        File image = SD_MMC.open(ECHOES_FW_IMAGE_PATH, FILE_READ);
        if (image)
        {
            bytes = (uint32_t)image.size();
            image.close();
        }
        if (!meta_ok)
            reason = meta.present ? "invalid_meta" : "missing_meta";
        else if (strcmp(meta.board, ECHOES_BOARD_ID) != 0)
            reason = "wrong_board";
        else if (meta.bytes != bytes)
            reason = "size_mismatch";
        else if (!echoes_fw_sha256_valid(meta.sha256))
            reason = "missing_sha256";
        else
            ready = true;
    }

    json += ",\"staged\":{\"present\":";
    json += present ? "true" : "false";
    json += ",\"ready\":";
    json += ready ? "true" : "false";
    json += ",\"armed\":";
    json += armed ? "true" : "false";
    json += ",\"bytes\":" + String((unsigned long)bytes);
    json += ",\"build\":" + String((unsigned long)(meta_ok ? meta.build : 0));
    json += ",\"version\":\"" + _json_escape(meta_ok ? String(meta.version) : String("")) + "\"";
    json += ",\"sha256\":\"" + _json_escape(meta_ok ? String(meta.sha256) : String("")) + "\"";
    json += ",\"reason\":\"" + _json_escape(String(reason)) + "\"}";
#else
    json += ",\"staged\":{\"present\":false,\"ready\":false,\"armed\":false,"
            "\"bytes\":0,\"build\":0,\"version\":\"\",\"sha256\":\"\","
            "\"reason\":\"no_ota_slot\"}";
#endif

    json += ",\"manifest_url\":\"" + _json_escape(String(ECHOES_UPDATE_MANIFEST_URL)) + "\"";
    json += "}";
    portal_server.send(200, "application/json", json);
}

// POST /api/firmware/apply — verify the staged image now (so a corrupt file fails
// before the reboot), write /firmware.apply, and restart. updatefromSD() performs the
// flash before WiFi/I2S exist, and re-checks the hash there.
static void _portal_firmware_apply()
{
    power_saving_note_http();
#if ECHOES_FW_STAGE
    if (!sdcard)
    {
        portal_server.send(503, "application/json",
                           "{\"ok\":false,\"error\":\"no_sd\",\"detail\":\"SD card is not mounted\"}");
        return;
    }
    if (player != nullptr && player->isRunning())
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"playing\",\"detail\":\"Stop playback before installing\"}");
        return;
    }
    if (!SD_MMC.exists(ECHOES_FW_IMAGE_PATH))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"not_staged\",\"detail\":\"No /firmware.bin on the card\"}");
        return;
    }

    EchoesFwMeta meta;
    if (!echoes_fw_meta_load(SD_MMC, meta))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"bad_meta\",\"detail\":\"Missing or invalid /firmware.meta\"}");
        return;
    }
    if (strcmp(meta.board, ECHOES_BOARD_ID) != 0)
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"wrong_board\",\"detail\":\"Image is for another board\"}");
        return;
    }
    if (!echoes_fw_sha256_valid(meta.sha256))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"no_sha256\",\"detail\":\"Staged image has no SHA-256\"}");
        return;
    }
    if (!echoes_fw_is_app_image(SD_MMC, ECHOES_FW_IMAGE_PATH))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"not_app_image\",\"detail\":\"Not an app-only ESP32 image\"}");
        return;
    }
    if (!echoes_fw_has_board_marker(SD_MMC, ECHOES_FW_IMAGE_PATH))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"wrong_board\",\"detail\":"
                           "\"Image does not carry this board's marker\"}");
        return;
    }

    File image = SD_MMC.open(ECHOES_FW_IMAGE_PATH, FILE_READ);
    if (!image)
    {
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"open_failed\",\"detail\":\"Could not open /firmware.bin\"}");
        return;
    }
    size_t size = image.size();
    image.close();
    if ((size_t)meta.bytes != size)
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"size_mismatch\",\"detail\":\"Metadata and file size differ\"}");
        return;
    }

    char actual[65] = {0};
    if (!echoes_fw_sha256_file(SD_MMC, ECHOES_FW_IMAGE_PATH, actual) ||
        !echoes_fw_sha256_equal(actual, meta.sha256))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"sha_mismatch\",\"detail\":\"Staged file does not match its SHA-256\"}");
        return;
    }

    // Normal install is a metadata-gated action; a leftover manual force marker
    // must not silently turn it into a metadata-skipping flash.
    SD_MMC.remove(ECHOES_FW_FORCE_PATH);
    File arm = SD_MMC.open(ECHOES_FW_ARM_PATH, FILE_WRITE);
    if (!arm)
    {
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"arm_failed\",\"detail\":\"Could not write /firmware.apply\"}");
        return;
    }
    char line[80];
    int n = snprintf(line, sizeof(line), "%s build %lu\n", ECHOES_BOARD_ID,
                     (unsigned long)meta.build);
    size_t marker_written = arm.write((const uint8_t *)line, (size_t)n);
    arm.close();
    if (marker_written != (size_t)n)
    {
        SD_MMC.remove(ECHOES_FW_ARM_PATH);
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"arm_failed\",\"detail\":\"Could not write /firmware.apply\"}");
        return;
    }

    LOG("[PORTAL] Firmware armed: board=%s build=%lu bytes=%lu\n",
        ECHOES_BOARD_ID, (unsigned long)meta.build, (unsigned long)size);
    char kv[96];
    snprintf(kv, sizeof(kv), "ev=armed,board=%s,build=%lu",
             ECHOES_BOARD_ID, (unsigned long)meta.build);
    telemetry_event(TELEM_FW, kv);
    telemetry_flush_now();

    String reply = "{\"ok\":true,\"board\":\"" + _json_escape(ECHOES_BOARD_ID) +
                   "\",\"build\":" + String((unsigned long)meta.build) +
                   ",\"bytes\":" + String((unsigned long)size) +
                   ",\"reboot\":true}";
    portal_server.send(200, "application/json", reply);
    delay(800); // let the reply drain before the reset kills the radio
    ESP.restart();
#else
    telemetry_event(TELEM_FW, "ev=refused,why=no_ota_slot");
    telemetry_flush_now();
    portal_server.send(501, "application/json",
                       "{\"ok\":false,\"error\":\"no_ota_slot\",\"detail\":"
                       "\"This build has one app partition; use UART\"}");
#endif
}

// POST /api/firmware/force — recovery for every staging board. Writes
// /firmware.force so the boot update skips /firmware.meta (board/size/SHA).
// The boot path still requires an app-only image that fits the slot and carries
// this board's compiled marker.
static void _portal_firmware_force()
{
    power_saving_note_http();
#if ECHOES_FW_STAGE
    if (!sdcard)
    {
        portal_server.send(503, "application/json",
                           "{\"ok\":false,\"error\":\"no_sd\",\"detail\":\"SD card is not mounted\"}");
        return;
    }
    if (player != nullptr && player->isRunning())
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"playing\",\"detail\":\"Stop playback before forcing an update\"}");
        return;
    }
    if (!SD_MMC.exists(ECHOES_FW_IMAGE_PATH))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"not_staged\",\"detail\":\"No /firmware.bin on the card\"}");
        return;
    }
    if (!echoes_fw_is_app_image(SD_MMC, ECHOES_FW_IMAGE_PATH) ||
        !echoes_fw_has_board_marker(SD_MMC, ECHOES_FW_IMAGE_PATH))
    {
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"wrong_image\",\"detail\":"
                           "\"Not an app image for this board\"}");
        return;
    }

    File marker = SD_MMC.open(ECHOES_FW_FORCE_PATH, FILE_WRITE);
    if (!marker)
    {
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"force_failed\",\"detail\":\"Could not write /firmware.force\"}");
        return;
    }
    char line[96];
    const int n = snprintf(line, sizeof(line), "force %s build %d\n",
                           ECHOES_BOARD_ID, FIRMWARE_BUILD);
    const size_t written = marker.write((const uint8_t *)line, (size_t)n);
    marker.close();
    if (written != (size_t)n)
    {
        SD_MMC.remove(ECHOES_FW_FORCE_PATH);
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"force_failed\",\"detail\":\"Could not write /firmware.force\"}");
        return;
    }
    // Force owns the next boot; drop a prior normal-arm marker.
    SD_MMC.remove(ECHOES_FW_ARM_PATH);

    LOG("[PORTAL] Forced recovery armed for /firmware.bin\n");
    telemetry_event(TELEM_FW, "ev=force");
    telemetry_flush_now();
    portal_server.send(200, "application/json",
                       "{\"ok\":true,\"force\":true,\"reboot\":true}");
    delay(800); // let the reply drain before the reset kills the radio
    ESP.restart();
#else
    telemetry_event(TELEM_FW, "ev=refused,why=no_force");
    telemetry_flush_now();
    portal_server.send(501, "application/json",
                       "{\"ok\":false,\"error\":\"no_force\",\"detail\":"
                       "\"Force recovery is not available on this build\"}");
#endif
}

// ---------------------------------------------------------------------------
// Web radio handlers
// ---------------------------------------------------------------------------

static void _portal_radio()
{
    // Polled by the page every 5 s: not activity.
    power_saving_note_poll();
    _radio_load_favorites();

    String json = "{\"active\":";
    json += radio_active ? "true" : "false";
    json += ",\"paused\":";
    json += radio_paused ? "true" : "false";
    json += ",\"starting\":";
    json += (radio_starting || radio_pending) ? "true" : "false";
    json += ",\"url\":\"" + _json_escape(radio_url) + "\"";
    json += ",\"station\":\"" + _json_escape(radio_station) + "\"";
    json += ",\"title\":\"" + _json_escape(radio_title) + "\"";
    json += ",\"error\":\"" + _json_escape(radio_error) + "\"";
    json += ",\"heap\":" + String(ESP.getFreeHeap());
    json += ",\"psram\":" + String(ESP.getPsramSize() > 0 ? "true" : "false");
    _json_radio_buffer(json);
    json += ",\"favorites\":[";
    for (uint8_t i = 0; i < RADIO_FAVORITE_COUNT; i++)
    {
        if (i)
            json += ",";
        json += "\"" + _json_escape(radio_favorites[i]) + "\"";
    }
    json += "]}";
    portal_server.send(200, "application/json", json);
}

static void _portal_radio_play()
{
    power_saving_note_http();
    if (WiFi.status() != WL_CONNECTED)
    {
        portal_server.send(409, "text/plain", "Wi-Fi is down");
        return;
    }

    String url = portal_server.arg("url");
    url.trim();
    if (url.length() == 0)
    {
        portal_server.send(400, "text/plain", "url required");
        return;
    }
    if (url.length() > RADIO_URL_MAX_LEN)
    {
        portal_server.send(400, "text/plain", "url too long");
        return;
    }
    if (!_radio_url_valid(url))
    {
        portal_server.send(400, "text/plain", "url must start with http:// or https://");
        return;
    }

    radio_error = "";
    // Explicit Play from the console is a user start: the stall budget resets.
    radio_stall_retries = 0;
    radio_pending = true;
    radio_pending_url = url;
    radio_pending_at_ms = millis() + RADIO_PENDING_DELAY_MS;

    {
        char kv[80];
        snprintf(kv, sizeof(kv), "ev=start,host=%s", _url_host(url).c_str());
        telemetry_event(TELEM_RADIO, kv);
    }

    String json = "{\"queued\":true,\"url\":\"" + _json_escape(url) + "\"}";
    portal_server.send(202, "application/json", json);
}

static void _portal_radio_pause()
{
    power_saving_note_http();
    if (!radio_active)
    {
        portal_server.send(409, "text/plain", "no stream loaded");
        return;
    }
    if (!_radio_toggle_pause())
    {
        portal_server.send(409, "text/plain", "the stream cannot be paused yet");
        return;
    }
    portal_server.send(200, "application/json",
                       String("{\"paused\":") + (radio_paused ? "true" : "false") + "}");
}

static void _portal_radio_stop()
{
    power_saving_note_http();
    _radio_stop();
    portal_server.send(200, "application/json", "{\"active\":false}");
    LOG("[PORTAL] /api/radio/stop\n");
}

static void _portal_radio_favorite()
{
    power_saving_note_http();
    _radio_load_favorites();

    if (!portal_server.hasArg("slot"))
    {
        portal_server.send(400, "text/plain", "slot required");
        return;
    }
    int slot = portal_server.arg("slot").toInt();
    if (slot < 0 || slot >= RADIO_FAVORITE_COUNT)
    {
        portal_server.send(400, "text/plain", "slot must be 0..2");
        return;
    }

    String url = portal_server.arg("url");
    url.trim();
    if (url.length() > RADIO_URL_MAX_LEN)
    {
        portal_server.send(400, "text/plain", "url too long");
        return;
    }
    if (url.length() > 0 && !_radio_url_valid(url))
    {
        portal_server.send(400, "text/plain", "url must start with http:// or https://");
        return;
    }

    radio_favorites[slot] = url;
    _radio_save_favorite((uint8_t)slot);

    String json = "{\"slot\":" + String(slot) + ",\"url\":\"" + _json_escape(url) + "\"}";
    portal_server.send(200, "application/json", json);
}

static void _portal_files()
{
    power_saving_note_http();
    if (!sdcard)
    {
        // Answer in the shape the page expects; a VFS open() with no mounted
        // filesystem only floods the log and tells the browser nothing.
        portal_server.send(503, "application/json",
                           "{\"path\":\"/\",\"entries\":[],\"error\":\"no_sd\"}");
        return;
    }
    String path = portal_server.hasArg("path") ? portal_server.arg("path") : String("/");
    if (!_valid_sd_path(path))
    {
        portal_server.send(403, "text/plain", "Forbidden");
        return;
    }

    File root = SD_MMC.open(path.c_str());
    if (!root || !root.isDirectory())
    {
        if (root)
            root.close();
        portal_server.send(404, "text/plain", "Not a directory");
        return;
    }

    String json = "{\"path\":\"" + _json_escape(path) + "\","
                                                        "\"parent\":\"" +
                  _json_escape(_parent_path(path)) + "\","
                                                     "\"entries\":[";
    bool first = true;
    File f = root.openNextFile();
    while (f)
    {
        String fpath = String(f.path());
        String name = _base_name(fpath);
        if (name.length() == 0)
        {
            f = root.openNextFile();
            continue;
        }
        bool isDir = f.isDirectory();
        if (!first)
            json += ",";
        json += "{\"name\":\"" + _json_escape(name) + "\"";
        json += ",\"path\":\"" + _json_escape(fpath) + "\"";
        json += ",\"isDir\":" + String(isDir ? "true" : "false");
        json += ",\"size\":" + String(isDir ? 0 : f.size());
        bool playable = !isDir && _valid_echoes_child(fpath) && _is_playable(name);
        json += ",\"playable\":" + String(playable ? "true" : "false");
        json += ",\"locked\":" + String(_protected_sd_path(fpath) ? "true" : "false");
        json += "}";
        first = false;
        f = root.openNextFile();
    }
    root.close();
    json += "]}";
    portal_server.send(200, "application/json", json);
}

// Answers the request, then hands the track to the standalone player.
//
// Playback cannot start here: the I2S DMA buffers only fit once the radio has
// given its heap back (see _play_standalone), and that teardown closes the very
// socket this reply is travelling on. The path is therefore queued and the main
// loop acts on it ~1 s from now — long enough for the browser to receive the
// response, short enough to feel immediate.
static void _portal_play()
{
    power_saving_note_http();
    if (!portal_server.hasArg("path"))
    {
        portal_server.send(400, "text/plain", "Missing path");
        return;
    }
    String path = portal_server.arg("path");
    if (!_valid_echoes_child(path) || !_is_playable(_base_name(path)))
    {
        portal_server.send(403, "text/plain", "Forbidden");
        return;
    }
    if (!sdcard)
    {
        portal_server.send(503, "text/plain", "SD card not mounted");
        return;
    }
    File probe = SD_MMC.open(path.c_str(), FILE_READ);
    if (!probe || probe.isDirectory())
    {
        if (probe)
            probe.close();
        portal_server.send(404, "text/plain", "Audio file not found");
        return;
    }
    probe.close();

    pending_play_path = path;
    pending_play_at_ms = millis() + PENDING_PLAY_DELAY_MS;

    portal_server.send(200, "text/plain",
                       "Starting playback - handing over to the card player");
    LOG("[PORTAL] /api/play queued: %s (handing over in %d ms)\n",
        path.c_str(), PENDING_PLAY_DELAY_MS);
}

// POST /api/play-last — the console's Play button from idle.
//
// This is deliberately the same decision the idle click makes (see
// ctrl_play_from_idle in controls.h): the remembered stream URL, or the exact SD
// file last played. The one difference is the fallback: the wall gesture starts a
// random show when nothing usable is remembered, while a button labelled Play must
// not start something the user did not choose, so this answers 409 and leaves the
// deck idle.
static void _portal_play_last()
{
    power_saving_note_http();

    if (pending_play_path.length() > 0 || pending_play_last)
    {
        portal_server.send(409, "text/plain", "playback is already starting");
        return;
    }
    if (radio_active || radio_starting || radio_pending)
    {
        portal_server.send(409, "text/plain", "a stream is already active");
        return;
    }
    if (player != nullptr && (current_track.length() > 0 || portal_paused))
    {
        portal_server.send(409, "text/plain", "the card player is already loaded");
        return;
    }

    const char *kind = audio_last_source_kind();
    if (kind[0] == '\0')
    {
        portal_server.send(409, "text/plain",
                           "no source has been selected yet - play a file or a radio station first");
        return;
    }

    if (strcmp(kind, "radio") == 0)
    {
        if (WiFi.status() != WL_CONNECTED)
        {
            portal_server.send(409, "text/plain",
                               "the last source was the radio, but Wi-Fi is down");
            return;
        }
        radio_error = "";
        radio_stall_retries = 0;
        int8_t fav = audio_radio_start_last();
        if (fav == -1)
        {
            portal_server.send(409, "text/plain",
                               "the last source was the radio, but no stream is remembered or saved");
            return;
        }
        String json = "{\"queued\":true,\"source\":\"radio\"";
        if (fav >= 0)
        {
            json += ",\"favorite\":" + String((int)fav);
            LOG("[PORTAL] /api/play-last: radio favourite %u queued\n", (unsigned)(fav + 1));
        }
        else
        {
            json += ",\"path\":\"" + _json_escape(audio_last_radio_url()) + "\"";
            LOG("[PORTAL] /api/play-last: remembered stream queued\n");
        }
        json += "}";
        portal_server.send(202, "application/json", json);
        return;
    }

    if (strcmp(kind, "show") == 0)
    {
        if (!sdcard)
        {
            portal_server.send(409, "text/plain",
                               "the last source was the card, but no SD card is present");
            return;
        }
        if (!audio_last_sd_available())
        {
            portal_server.send(409, "text/plain",
                               "the last card source is no longer on the card");
            return;
        }
        pending_play_last = true;
        pending_play_last_at_ms = millis() + PENDING_PLAY_DELAY_MS;
        portal_server.send(202, "application/json", "{\"queued\":true,\"source\":\"show\"}");
        LOG("[PORTAL] /api/play-last: last SD source queued: %s\n",
            audio_last_sd_path());
        return;
    }

    portal_server.send(409, "text/plain", "unknown last source");
}

// True while the decoder is actually producing audio. Because playback is routed
// through _play_standalone, this is false whenever the portal is reachable — so
// the transport endpoints below report that instead of answering a silent OK.
static bool _playback_live()
{
    return player != nullptr && player->isRunning();
}

static const char PORTAL_IDLE_MSG[] =
    "No playback session - the portal is idle. Press Play on the deck to start the last source.";

static void _portal_stop()
{
    power_saving_note_http();
    // Cancel a play that is still waiting for its reply to drain. Without this a
    // Stop clicked in the ~1 s window would be overwritten by the queued start.
    pending_play_path = "";
    pending_play_last = false;
    // A stream is stopped by the radio path, which owns its decoder and the
    // heap release; stopSong() alone would leave the TCP client allocated.
    if (radio_active || radio_starting || radio_pending)
    {
        _radio_stop();
        portal_server.send(200, "text/plain", "OK");
        return;
    }
    if (player != nullptr)
        player->stopSong();
    current_track = "";
    portal_paused = false;
    lightshow_stop();
    portal_server.send(200, "text/plain", "OK");
}

// Byte position captured at pause — restored on resume so the decoder
// restarts cleanly (the library's plain pauseResume leaves the stream choppy).
static uint32_t _pause_file_pos = 0;

// Both the console (/api/pause) and the gesture layer come through these two, so
// the log lives here and the wrappers below do not repeat it.
//
// It has to log at all: a paused SD player freezes the playhead while the wall
// clock keeps going, so in the [AUDIO] timeline a user pause looks exactly like a
// stall (2026-12-02 14:28: one 10 s window advanced 3 s of playhead and 235 KB of
// file, which is a ~5 s pause, not a fault). Only the button path used to log.
static void _audio_pause()
{
    if (player == nullptr)
        return;
    _pause_file_pos = player->getFilePos();
    player->pauseResume();
    portal_paused = true;
    // pauseResume() drops m_f_running, so the decoder stops reading the card and
    // this becomes the same free window as a track boundary. Record the pause and
    // flush while the samples are still in RAM: a pause can last hours, the cell
    // keeps draining through it, and without the record the log cannot tell a
    // paused board from a stalled one (only the serial line above knows).
    if (telemetry_is_enabled())
        _telem_media(TELEM_AUDIO, "pause", current_track);
    telemetry_note_track_end();
    LOG("[CTRL] paused (SD player) at file %u B, t=%u s\n",
        (unsigned)_pause_file_pos, (unsigned)player->getAudioCurrentTime());
}

static void _audio_resume()
{
    if (player == nullptr)
        return;
    // Re-seek to the paused byte: setFilePos() frame-aligns and re-syncs the
    // decoder (see processLocalFile's m_resumeFilePos handling). The playhead is
    // recomputed from that byte, so it can land a second or two either side of
    // where the pause happened on a VBR file — hence the log below.
    if (_pause_file_pos > 0)
        player->setFilePos(_pause_file_pos);
    // Still paused here, so the card is free and the cell has had the whole pause
    // to relax: this is the closest thing to an open-circuit reading the log ever
    // gets, and it has to be taken before pauseResume() reopens the tap.
    if (telemetry_is_enabled())
        _telem_media(TELEM_AUDIO, "resume", current_track);
    telemetry_note_track_end();
    player->pauseResume();
    portal_paused = false;
    LOG("[CTRL] resumed (SD player) from file %u B\n", (unsigned)_pause_file_pos);
}

static void _portal_pause()
{
    power_saving_note_http();
    // Streams use pauseResume() in place. The SD path below re-seeks to a byte
    // offset, which is meaningless for a live stream.
    if (radio_active)
    {
        if (_radio_toggle_pause())
            portal_server.send(200, "text/plain", "OK");
        else
            portal_server.send(409, "text/plain", "the stream cannot be paused yet");
        return;
    }
    // A paused SD player has isRunning() == false (pauseResume() clears the
    // flag), so it is not "live" — but it is still loaded, and the deck's Play
    // button must be able to resume it. Resuming needs the track, not a running
    // decoder.
    if (!_playback_live() &&
        !(portal_paused && player != nullptr && current_track.length() > 0))
    {
        portal_server.send(409, "text/plain", PORTAL_IDLE_MSG);
        return;
    }
    // Optional ?state=pause|resume for explicit control; without it, toggle
    // (backwards compatible with the portal UI which used the toggle).
    String state = portal_server.hasArg("state") ? portal_server.arg("state") : "";
    bool running = (player != nullptr) && player->isRunning();
    if (state == "pause")
    {
        if (running)
            _audio_pause();
        else
            portal_paused = true;
    }
    else if (state == "resume")
    {
        if (!running && current_track.length() > 0)
            _audio_resume();
        else
            portal_paused = false;
    }
    else
    {
        if (portal_paused)
            _audio_resume();
        else
            _audio_pause();
    }
    portal_server.send(200, "text/plain", "OK");
}

static void _portal_next()
{
    power_saving_note_http();
    if (radio_active)
    {
        portal_server.send(409, "text/plain", "a live stream has no next track");
        return;
    }
    if (!_playback_live())
    {
        portal_server.send(409, "text/plain", PORTAL_IDLE_MSG);
        return;
    }
    _play_next();
    portal_server.send(200, "text/plain", "OK");
}

static void _portal_prev()
{
    power_saving_note_http();
    if (radio_active)
    {
        portal_server.send(409, "text/plain", "a live stream has no previous track");
        return;
    }
    if (!_playback_live())
    {
        portal_server.send(409, "text/plain", PORTAL_IDLE_MSG);
        return;
    }
    _play_prev();
    portal_server.send(200, "text/plain", "OK");
}

static void _portal_volume()
{
    power_saving_note_http();
    if (!portal_server.hasArg("v"))
    {
        portal_server.send(400, "text/plain", "Missing v");
        return;
    }
    int v = portal_server.arg("v").toInt();
    if (v < 0)
        v = 0;
    if (v > 100)
        v = 100;
    // Same writer the button ramp uses, so a slider move and a button hold can
    // never leave two different ideas of the current level behind.
    _set_volume_percent((uint8_t)v);
    LOG("[PORTAL] Volume set to %d%%\n", v);
    portal_server.send(200, "text/plain", "OK");
}

// POST /api/leds — body: count=<1-200>, anim=<0|1|2>, layout=<0|1|2>,
// bright=<0-100> and/or budget=<300-2000> (mA, device current).
//
// All values are validated, persisted to NVS and applied immediately (the strip is
// resized and the ceiling recomputed on the spot; the layout only changes which
// physical zone the FFT paints). Wi-Fi usually stays up during playback (see
// SD_KEEP_WIFI_* in wifi_portal.h), so a change here normally lands without
// interrupting the song; when the heap forces the radio down it takes effect from
// the NEXT Play.
static void _portal_leds()
{
    power_saving_note_http();
    // Numeric settings CLAMP rather than reject: each setter already clamps to its
    // own range, and a stale page or a hand-typed request should end up on the
    // nearest allowed value, not on an error the user cannot act on. The two enums
    // below are still rejected, because "nearest" is meaningless for a mode index
    // and silently applying a different animation would be worse than refusing.
    bool changed = false;

    if (portal_server.hasArg("count"))
    {
        // The show buffer is sized by the LED count now, so a running show has to
        // end before the strip is resized; it would otherwise draw into a buffer
        // sized for the old count.
        if (is_lightshow_playing())
            lightshow_stop();
        set_led_count((uint16_t)portal_server.arg("count").toInt());
        changed = true;
    }

    if (portal_server.hasArg("anim"))
    {
        int a = portal_server.arg("anim").toInt();
        if (a < 0 || a > (int)LED_ANIM_FFT)
        {
            portal_server.send(400, "text/plain", "anim must be 0..2");
            return;
        }
        set_led_anim_mode((uint8_t)a);
        changed = true;
    }

    if (portal_server.hasArg("layout"))
    {
        int l = portal_server.arg("layout").toInt();
        if (l < 0 || l > (int)LED_LAYOUT_MASK_B)
        {
            portal_server.send(400, "text/plain", "layout must be 0..2");
            return;
        }
        // Safe mid-show and safe on a non-mask strip: the setter only records the
        // preference. The FFT asks for the table each frame and gets nullptr unless
        // the strip is a 12- or 28-LED mask.
        set_led_layout((uint8_t)l);
        changed = true;
    }

    if (portal_server.hasArg("bright"))
    {
        // set_led_brightness() clamps to 0..100.
        set_led_brightness((uint8_t)portal_server.arg("bright").toInt());
        changed = true;
    }

    if (portal_server.hasArg("budget"))
    {
        // Safe mid-show, same as brightness: it re-derives the ceiling behind
        // setBrightness() and touches neither the geometry nor any buffer.
        // set_led_budget() clamps to LED_BUDGET_MIN_MA..LED_BUDGET_MAX_MA.
        set_led_budget((uint16_t)portal_server.arg("budget").toInt());
        changed = true;
    }

    if (!changed)
    {
        portal_server.send(400, "text/plain", "Missing count, anim, layout, bright or budget");
        return;
    }

    LOG("[PORTAL] LEDs: count=%u anim=%s layout=%s bright=%u%% budget=%u mA (eff %u/255, ceiling %u/255, ~%u mA)\n",
        (unsigned)majora_led_count, led_anim_mode_name(), led_layout_name(),
        (unsigned)led_brightness_percent(), (unsigned)led_budget_milliamps(),
        (unsigned)led_effective_brightness(),
        (unsigned)led_brightness_ceiling(),
        (unsigned)led_worst_case_ma());
    portal_server.send(200, "text/plain", "OK");
}

// POST /api/leds/test — steady white at the saved brightness for 1.5 s.
//
// A request, not a setting: nothing is persisted. It exists so the console can
// answer "is the light working?" and let the user judge the brightness on the
// actual strip, including when no song is playing (otherwise the strip is dark by
// design unless a show or an animation is running).
static void _portal_leds_test()
{
    power_saving_note_http();
    ui_preview(majora.Color(255, 255, 255), 1500);
    LOG("[PORTAL] LED test: bright=%u%% (eff %u/255, ~%u mA worst case)\n",
        (unsigned)led_brightness_percent(),
        (unsigned)led_effective_brightness(),
        (unsigned)led_worst_case_ma());
    portal_server.send(200, "text/plain", "OK");
}

// POST /api/leds/layout-test — walk the 6 or 14 mirror pairs of the selected mask.
//
// A request, not a setting. It returns immediately; the pair walk runs in the
// ui_feedback overlay at 300 ms per pair, so the HTTP handler is not blocked for
// the whole walk and the show/animation renderers stand down while it runs.
static void _portal_led_layout_test()
{
    power_saving_note_http();
    if (led_layout_table() == nullptr)
    {
        portal_server.send(400, "text/plain",
                           "select Mask A or Mask B on a 12- or 28-LED mask first");
        return;
    }
    ui_layout_test_start();
    LOG("[PORTAL] LED layout test: %s\n", led_layout_name());
    portal_server.send(200, "text/plain", "OK");
}

// ---------------------------------------------------------------------------
// Network console (/api/net) — docs/gesture-map-v3.md §6.6
// ---------------------------------------------------------------------------
//
// One GET for everything the Network card shows, and small POSTs for the things it
// does. The hotspot password is deliberately never returned: the console has no
// login, and a credential the board already holds does not need to be readable back
// into a page. The user can replace it without ever seeing it.

static const char *const RADIO_HOLD_NAMES[RADIO_HOLD_COUNT] = {"save", "playing", "always"};

static void _portal_net()
{
    power_saving_note_poll();

    String ap_ssid, ap_pass;
    net_ap_credentials(ap_ssid, ap_pass);
    const bool ap_up = net_ap_up();
    const bool sta_up = net_sta_up();
    const uint8_t active = net_active_slot();

    String json = "{\"state\":\"";
    json += sta_up ? "sta" : (ap_up ? "ap" : "down");
    json += "\"";

    json += ",\"ap\":{\"up\":" + String(ap_up ? "true" : "false") +
            ",\"ssid\":\"" + _json_escape(ap_ssid) + "\"" +
            ",\"ip\":\"" + _json_escape(ap_up ? WiFi.softAPIP().toString() : String("")) + "\"" +
            ",\"clients\":" + String((unsigned)net_ap_clients()) +
            ",\"pass_set\":" + String(ap_pass.length() ? "true" : "false") + "}";

    json += ",\"sta\":{\"up\":" + String(sta_up ? "true" : "false") +
            ",\"ssid\":\"" + _json_escape(sta_up ? WiFi.SSID() : String("")) + "\"" +
            ",\"ip\":\"" + _json_escape(sta_up ? WiFi.localIP().toString() : String("")) + "\"" +
            ",\"rssi\":" + String(sta_up ? (int)WiFi.RSSI() : 0) + "}";

    // -1 = no slot has worked yet, otherwise 0/1.
    json += ",\"active\":" + String(active < NET_SLOT_COUNT ? (int)active : -1);

    json += ",\"radio_hold\":\"" + String(RADIO_HOLD_NAMES[power_radio_hold()]) + "\"";

    json += ",\"slots\":[";
    for (uint8_t i = 0; i < NET_SLOT_COUNT; i++)
    {
        String ssid;
        net_slot_ssid(i, ssid);
        if (i)
            json += ",";
        json += "{\"n\":" + String((unsigned)i + 1) +
                ",\"ssid\":\"" + _json_escape(ssid) + "\"}";
    }
    json += "]}";

    portal_server.send(200, "application/json", json);
}

// Shared validation for a slot's credentials. WPA2 wants 8..63 characters, and an
// empty password is a deliberate open network — but a 1..7 character one is always
// a mistake, and letting it through would fail as "no association" 15 s later.
static bool _net_args_valid(bool require_ssid)
{
    String ssid = portal_server.hasArg("ssid") ? portal_server.arg("ssid") : String("");
    String pass = portal_server.hasArg("pass") ? portal_server.arg("pass") : String("");
    if (require_ssid && (ssid.length() == 0 || ssid.length() > 32))
    {
        portal_server.send(400, "text/plain", "the network name must be 1..32 characters");
        return false;
    }
    if (!net_pass_valid(pass.c_str()))
    {
        portal_server.send(400, "text/plain",
                           "the password must be 8..63 printable characters, a 64-digit hex key, "
                           "or empty for an open network");
        return false;
    }
    return true;
}

// POST /api/net/radio?hold=save|playing|always — how long the radio stays up.
static void _portal_net_radio()
{
    power_saving_note_http();
    const String want = portal_server.arg("hold");
    for (uint8_t i = 0; i < RADIO_HOLD_COUNT; i++)
    {
        if (want == RADIO_HOLD_NAMES[i])
        {
            power_set_radio_hold((RadioHold)i);
            portal_server.send(200, "application/json",
                               String("{\"ok\":true,\"radio_hold\":\"") + RADIO_HOLD_NAMES[i] + "\"}");
            return;
        }
    }
    portal_server.send(400, "text/plain", "hold must be save, playing or always");
}

static void _portal_net_slot()
{
    power_saving_note_http();
    if (!portal_server.hasArg("slot"))
    {
        portal_server.send(400, "text/plain", "slot is required");
        return;
    }
    int slot = portal_server.arg("slot").toInt();
    if (slot < 0 || slot >= NET_SLOT_COUNT)
    {
        portal_server.send(400, "text/plain", "slot must be 0 or 1");
        return;
    }
    if (!_net_args_valid(true))
        return;

    String pass = portal_server.hasArg("pass") ? portal_server.arg("pass") : String("");
    net_slot_save((uint8_t)slot, portal_server.arg("ssid").c_str(), pass.c_str());
    portal_server.send(200, "text/plain", "OK");
}

static void _portal_net_forget()
{
    power_saving_note_http();
    if (!portal_server.hasArg("slot"))
    {
        portal_server.send(400, "text/plain", "slot is required");
        return;
    }
    int slot = portal_server.arg("slot").toInt();
    if (slot < 0 || slot >= NET_SLOT_COUNT)
    {
        portal_server.send(400, "text/plain", "slot must be 0 or 1");
        return;
    }
    net_slot_forget((uint8_t)slot);
    portal_server.send(200, "text/plain", "OK");
}

static void _portal_net_connect()
{
    power_saving_note_http();
    if (!portal_server.hasArg("slot"))
    {
        portal_server.send(400, "text/plain", "slot is required");
        return;
    }
    int slot = portal_server.arg("slot").toInt();
    if (slot < 0 || slot >= NET_SLOT_COUNT)
    {
        portal_server.send(400, "text/plain", "slot must be 0 or 1");
        return;
    }
    // The attempt is queued by net_manager and reported by /api/net: the reply does
    // not wait for an address, which may be 15 s away.
    net_connect_slot((uint8_t)slot);
    portal_server.send(200, "text/plain", "OK");
}

static void _portal_net_ap()
{
    power_saving_note_http();
    if (!_net_args_valid(true))
        return;

    String ssid = portal_server.arg("ssid");
    String pass = portal_server.hasArg("pass") ? portal_server.arg("pass") : String("");
    if (pass.length() == 0)
    {
        // An empty field means "keep the current password", never "open the AP": the
        // console has no login, so the password is the only gate (§6.3).
        String cur_ssid, cur_pass;
        net_ap_credentials(cur_ssid, cur_pass);
        pass = cur_pass;
    }

    String old_ssid, old_pass;
    net_ap_credentials(old_ssid, old_pass);
    net_ap_credentials_set(ssid.c_str(), pass.c_str());
    if (!net_ap_restart())
    {
        net_ap_credentials_set(old_ssid.c_str(), old_pass.c_str());
        net_ap_restart();
        portal_server.send(409, "text/plain",
                           "the hotspot could not start with those credentials; the previous ones were restored");
        return;
    }
    portal_server.send(200, "text/plain", "OK");
}

static void _portal_net_scan()
{
    // A scan blocks the loop for a second or two, so it counts as a user action and
    // is only ever triggered by a button (§6.6).
    power_saving_note_http();
    String json;
    net_scan(json);
    portal_server.send(200, "application/json", json);
}

// ---------------------------------------------------------------------------
// Mode and power (/api/mode, /api/power/off)
// ---------------------------------------------------------------------------
//
// The console's half of the two service actions: a user standing at the desk should
// not have to hold a button whose meaning they cannot see. The gestures remain the
// only way to do either from the mask itself.

static void _portal_mode()
{
    power_saving_note_http();
    String want = portal_server.hasArg("mode") ? portal_server.arg("mode") : String("");

    // One direction only. The reverse (Bluetooth -> WiFi) has no console to ask from:
    // the triple-click is the documented way back (§5).
    if (want != "bluetooth")
    {
        portal_server.send(400, "text/plain",
                           "only mode=bluetooth is available here: a triple-click on the mask returns to WiFi");
        return;
    }

    // Reply first, then acknowledge on the strip: mode_request_switch() saves, waits
    // 300 ms and restarts, so nothing after it will be sent anywhere.
    portal_server.send(200, "text/plain", "Switching — the board restarts");
    delay(250);
    LOG("%s\n", "[PORTAL] Mode switch requested from the console -> Bluetooth");
    ui_flash_blocking(3, majora.Color(255, 255, 255));
    mode_request_switch(true); // does not return
}

// Sleep from the console: the alarm-aware standby state (the TOUCH1 4 s
// gesture), not the 1 h off state. Audio, radios and lights stop; touch wakes;
// an armed alarm still rings from the 10 s timer wake.
static void _portal_power_sleep()
{
    power_saving_note_http();
    if (alarm_is_ringing())
    {
        portal_server.send(409, "text/plain",
                           "The alarm is ringing — press a button to stop it first");
        return;
    }
    LOG("%s\n", "[PORTAL] Sleep requested from the console");
    portal_server.send(200, "text/plain",
                       "Sleeping — touch the mask to wake it; an armed alarm will still ring");
    delay(250);       // let the reply drain before the radio goes
    audio_stop_all(); // the 4 s gesture's contract: no player across the sleep
    power_saving_enter_standby("console"); // returns after a wake cycle; the loop resumes
}

// Power off from the console: a real power cut, not the off-state light sleep.
// The latch is the 3V3 enable; on battery the rail goes away, so the answer to
// "how do I turn it back on" is "external power", not "touch the mask".
static void _portal_power_off_latch()
{
    power_saving_note_http();

    // A latched-off board cannot wake itself, so an armed alarm is lost. Refuse
    // once and let the console ask again with force=1.
    if (alarm_is_enabled() && portal_server.arg("force") != "1")
    {
        char msg[192];
        if (alarm_is_ringing())
            snprintf(msg, sizeof(msg),
                     "The alarm is ringing. Power off drops the latch and it will not "
                     "ring again.");
        else
        {
            uint8_t hour = 0, minute = 0;
            alarm_armed_time(hour, minute);
            snprintf(msg, sizeof(msg),
                     "An alarm is armed for %02u:%02u. Power off drops the latch and "
                     "the alarm will not ring.",
                     (unsigned)hour, (unsigned)minute);
        }
        LOG("%s\n", "[PORTAL] Power off (latch) refused — an alarm is armed");
        portal_server.send(409, "text/plain", msg);
        return;
    }

    LOG("%s\n", "[PORTAL] Power off (latch) requested from the console");
    portal_server.send(200, "text/plain",
                       "Powering off — the latch drops in 5 s; press the button to power it back on");
    delay(250);
    power_saving_power_off_latch(); // does not return
}

// POST /api/cue — play one cue now.
//
// A bench tool, not a feature: it answers "can this board be heard?" without walking
// through a gesture and a reboot. With `kind=<asset name>` it plays that specific cue,
// which is how the Sounds card tests a voice pack. The reply says which sink took it,
// and the cue itself logs the frame count it pushed to the wire.
static void _portal_cue()
{
    power_saving_note_http();
    bool ok;
    if (portal_server.hasArg("kind"))
        ok = cue_play_named(portal_server.arg("kind").c_str());
    else
        ok = cue_play_now(CUE_CONFIRM);
    portal_server.send(ok ? 200 : 409, "text/plain",
                       ok ? "Played on the I2S wire"
                          : "No wire: the decoder or the stream owns I2S right now");
}

// ---------------------------------------------------------------------------
// Sounds: the voice packs (docs/gesture-map-v3.md §8.6)
// ---------------------------------------------------------------------------
//
// Packs are whatever directories exist under CUE_SOUNDS_DIR — this endpoint never
// invents a name. That is the whole point: the console reports the card, instead of
// offering options that have to match it by faith.

static const char *const _sounds_cues[] = {
    "ap-up", "bt-paired", "wifi-ok", "wifi-fail", "standby", "low-battery", "power-off", "brownout", "stress-start", "stress-clear"};

static void _portal_sounds()
{
    power_saving_note_poll();
    cue_voice_rescan(); // a folder dropped on the card shows up without a reboot

    String json = "{\"voice\":\"" + _json_escape(String(cue_voice_get())) + "\",\"dir\":\"" +
                  _json_escape(String(CUE_SOUNDS_DIR)) + "\",\"sd\":" + (sdcard ? "true" : "false") +
                  ",\"voices\":[";
    const uint8_t voices = cue_voice_count();
    for (uint8_t v = 0; v < voices; v++)
    {
        if (v)
            json += ",";
        json += "\"" + _json_escape(String(cue_voice_at(v))) + "\"";
    }
    json += "],\"cues\":[";
    for (size_t i = 0; i < sizeof(_sounds_cues) / sizeof(_sounds_cues[0]); i++)
    {
        if (i)
            json += ",";
        json += "{\"name\":\"" + _json_escape(String(_sounds_cues[i])) + "\",\"present\":" +
                (cue_asset_present(_sounds_cues[i]) ? "true" : "false") + "}";
    }
    json += "]}";
    portal_server.send(200, "application/json", json);
}

static void _portal_sounds_set()
{
    power_saving_note_http();
    // No argument, or an empty one, means the built-in tones. That is also the default,
    // so a device with nothing in /Echoes/Messages can never be left silent by mistake.
    //
    // The name is COPIED, not held as a pointer into the request: arg() returns a
    // String by value, and taking .c_str() from it left `name` dangling past the end of
    // the declaration statement. cue_voice_rescan() then allocated and reused that
    // memory, so the setter received recycled bytes — the bench saw "no pack called
    // /Echoes/Messages/Distorted_Echo" (a path the scan itself had just built) and
    // "no pack called <garbage>", and the click silently did nothing.
    String want = portal_server.hasArg("voice") ? portal_server.arg("voice") : String();
    cue_voice_rescan();
    if (!cue_voice_set(want.c_str()))
    {
        portal_server.send(404, "text/plain", "No such pack on the card");
        return;
    }
    portal_server.send(200, "text/plain", *cue_voice_get() ? cue_voice_get() : "None (tones)");
}

// ---------------------------------------------------------------------------
// Diagnostics logs (/api/logs)
// ---------------------------------------------------------------------------
// The feature itself lives in services/telemetry.h. This endpoint is the whole
// console surface: read the summary, toggle the flag, erase the folder. The
// files are ordinary entries under /Echoes, so browsing, downloading and
// deleting a single day are the media browser's job.

static void _portal_logs()
{
    power_saving_note_http();
    if (portal_server.hasArg("enabled"))
    {
        String v = portal_server.arg("enabled");
        bool on = (v == "1" || v.equalsIgnoreCase("true") || v.equalsIgnoreCase("on"));
        telemetry_set_enabled(on);
    }
    portal_server.send(200, "application/json", telemetry_status_json());
}

static void _portal_logs_erase()
{
    power_saving_note_http();
    uint32_t freed = telemetry_erase_all();
    String json = "{\"freed_kb\":" + String((unsigned long)(freed / 1024UL)) + "}";
    portal_server.send(200, "application/json", json);
}

// SD throughput on demand (Diagnostics card). This used to be a boot-time
// -DSD_BENCHMARK=1 build aimed at a bus-width decision the hardware has already
// settled — every board is 1-bit now — so the remaining question is per-card:
// "is this card fast enough, and is it what it claims". That question is asked
// once, from the console, not on every boot (see sd_benchmark.h).
//
// Refused while the decoder or a lightshow owns the SD bus: the write test would
// starve a track, and a paused player still holds the decoder's buffers.
//
// "Owns the bus" means the decoder is running or paused on something, NOT that
// an Audio object exists. Stop on the deck calls stopSong(), which closes the
// card file but keeps the object allocated for the next play. Testing
// `player != nullptr` therefore answered 409 to a Stop the user had just pressed,
// and the only release path left was the five-minute standby — which drops Wi-Fi
// and the console with it, so the button could never be reached again. The
// internet radio is different: _radio_stop() releases the object outright.
static void _portal_sdbench()
{
    power_saving_note_http();
    const bool decoder_on_card =
        player != nullptr && (player->isRunning() || portal_paused);
    if (decoder_on_card || is_lightshow_playing() ||
        radio_active || radio_starting || radio_pending)
    {
        // Say which "radio": the internet stream, not the Wi-Fi the console
        // arrived on. Turning Wi-Fi off would close the page that hosts this
        // button, which is exactly the reading the old wording invited.
        portal_server.send(409, "application/json",
                           "{\"ok\":false,\"error\":\"stop the SD track, the internet radio or the lightshow first\"}");
        return;
    }

    SdBenchResult r;
    const bool ok = sd_benchmark(r);

    String json = "{\"ok\":";
    json += ok ? "true" : "false";
    json += ",\"card_mb\":" + String((unsigned long)r.card_mb);
    json += ",\"card_type\":" + String((unsigned)r.card_type);
    json += ",\"write_kbps\":" + String((unsigned long)r.write_kbps);
    json += ",\"read4k_kbps\":" + String((unsigned long)r.read4k_kbps);
    json += ",\"read512_kbps\":" + String((unsigned long)r.read512_kbps);
    json += ",\"media_kbps\":" + String((unsigned long)r.media_kbps);
    json += ",\"media_kb\":" + String((unsigned long)r.media_kb);
    json += ",\"media\":\"" + _json_escape(String(r.media_name)) + "\"";
    json += ",\"error\":\"" + _json_escape(String(r.error)) + "\"}";
    portal_server.send(200, "application/json", json);

    // One telemetry record per press, when logging is enabled: the point of an
    // on-demand check is the trend over months (a card that is wearing out, or
    // one that was never as fast as it claimed), not the single number. Short
    // keys: mb = card size, w/r4k/r512/media = KB/s, mkb = media bytes read.
    // Written after the reply so the SD flush never delays the console.
    if (telemetry_is_enabled())
    {
        char kv[160];
        snprintf(kv, sizeof(kv),
                 "ev=bench,ok=%d,mb=%lu,w=%lu,r4k=%lu,r512=%lu,media=%lu,mkb=%lu",
                 ok ? 1 : 0, (unsigned long)r.card_mb,
                 (unsigned long)r.write_kbps, (unsigned long)r.read4k_kbps,
                 (unsigned long)r.read512_kbps, (unsigned long)r.media_kbps,
                 (unsigned long)r.media_kb);
        telemetry_event(TELEM_SD, kv);
        telemetry_flush_now();
    }
}

// ---------------------------------------------------------------------------
// Power stress test (/api/stress)
// ---------------------------------------------------------------------------
// The run lives in services/stress_test.h. POST only queues it: the loop starts it
// ~300 ms later, after this reply has drained, because the run closes the portal when
// it drops WiFi. GET is what the card polls after the reconnect; it is also how a
// build without -DSTRESS_TEST=1 tells the page to hide the card.
static void _portal_stress()
{
    if (portal_server.method() == HTTP_POST)
    {
        power_saving_note_http();
        if (!stress_test_available())
        {
            portal_server.send(404, "application/json", "{\"ok\":false,\"error\":\"not in this build\"}");
            return;
        }
        if (!portal_server.hasArg("mode"))
        {
            portal_server.send(400, "application/json", "{\"ok\":false,\"error\":\"missing mode\"}");
            return;
        }

        uint8_t mode = (uint8_t)portal_server.arg("mode").toInt();
        uint16_t tone = portal_server.hasArg("tone")
                            ? (uint16_t)portal_server.arg("tone").toInt()
                            : STRESS_TONE_DEFAULT_HZ;
        uint16_t step = portal_server.hasArg("step")
                            ? (uint16_t)portal_server.arg("step").toInt()
                            : STRESS_STEP_FAST_MS;
        uint16_t floor_mv = portal_server.hasArg("floor")
                                ? (uint16_t)portal_server.arg("floor").toInt()
                                : STRESS_FLOOR_DEFAULT_MV;
        uint8_t supply = portal_server.hasArg("supply")
                             ? (uint8_t)portal_server.arg("supply").toInt()
                             : STRESS_SUPPLY_AUTO;
        uint8_t size = portal_server.hasArg("size")
                           ? (uint8_t)portal_server.arg("size").toInt()
                           : STRESS_STEP_LEVEL_DEFAULT;

        if (!stress_test_request(mode, tone, step, floor_mv, supply, size))
        {
            portal_server.send(409, "application/json", "{\"ok\":false,\"error\":\"busy or invalid\"}");
            return;
        }
        portal_server.send(202, "application/json", "{\"ok\":true}");
        return;
    }

    power_saving_note_poll();

    String json = "{\"enabled\":";
    json += stress_test_available() ? "true" : "false";
    json += ",\"running\":";
    json += stress_test_running() ? "true" : "false";
    json += ",\"pending\":";
    json += stress_test_pending() ? "true" : "false";
    json += ",\"leds\":";
    json += String((unsigned)majora_led_count);

    StressResult result;
    if (stress_test_last(result))
    {
        json += ",\"result\":{";
        json += "\"mode\":\"" + String(stress_mode_name(result.mode)) + "\"";
        json += ",\"supply\":\"" + String(stress_supply_name(result.supply)) + "\"";
        json += ",\"leds\":" + String((unsigned)result.leds);
        json += ",\"step_level\":" + String((unsigned)result.step_level);
        json += ",\"tone\":" + String((unsigned)result.tone_hz);
        json += ",\"v_off\":" + String((unsigned)result.v_off);
        json += ",\"v_min\":" + String((unsigned)result.v_min);
        json += ",\"sag\":" + String((unsigned)result.sag);
        json += ",\"steps\":" + String((unsigned)result.steps);
        json += ",\"last\":" + String((unsigned)result.last);
        json += ",\"result\":\"" + String(stress_result_name(result.result)) + "\"";
        json += ",\"end\":\"" + String(stress_end_name(result.end)) + "\"";
        json += ",\"reset\":" + String((unsigned)result.reset);
        json += ",\"elapsed_ms\":" + String((unsigned long)result.elapsed_ms);
        json += "}";
    }
    json += "}";

    portal_server.send(200, "application/json", json);
}

// Every SD-mutating handler goes through here. With no card the VFS would only
// log "File system is not mounted" and still return a confusing failure; answer
// once, in the shape the page understands.
static bool _portal_sd_ready()
{
    if (sdcard)
        return true;
    portal_server.send(503, "text/plain", "SD card not mounted");
    return false;
}

// A move or delete below the currently playing file must stop it first: the
// decoder holds the path open, and its lightshow is attached to that path.
static void _sd_stop_playback_for(const String &path)
{
    if (_path_under(current_track, path))
    {
        if (player != nullptr)
            player->stopSong();
        current_track = "";
        portal_paused = false;
        lightshow_stop();
    }
    if (_path_under(pending_play_path, path))
        pending_play_path = "";
}

static void _portal_delete()
{
    power_saving_note_http();
    if (!_portal_sd_ready())
        return;
    if (!portal_server.hasArg("path"))
    {
        portal_server.send(400, "text/plain", "Missing path");
        return;
    }
    String path = portal_server.arg("path");
    if (!_valid_sd_child(path) || _protected_sd_path(path))
    {
        portal_server.send(403, "text/plain", "Forbidden");
        return;
    }
    _sd_stop_playback_for(path);
    if (SD_MMC.remove(path.c_str()))
    {
        LOG("[PORTAL] Deleted: %s\n", path.c_str());
        portal_server.send(200, "text/plain", "OK");
    }
    else
    {
        portal_server.send(500, "text/plain", "Delete failed");
    }
}

static void _portal_rmdir()
{
    power_saving_note_http();
    if (!_portal_sd_ready())
        return;
    if (!portal_server.hasArg("path"))
    {
        portal_server.send(400, "text/plain", "Missing path");
        return;
    }
    String path = portal_server.arg("path");
    if (!_valid_sd_child(path) || _protected_sd_path(path))
    {
        portal_server.send(403, "text/plain", "Forbidden");
        return;
    }
    _sd_stop_playback_for(path);
    if (SD_MMC.rmdir(path.c_str()))
    {
        LOG("[PORTAL] Removed dir: %s\n", path.c_str());
        portal_server.send(200, "text/plain", "OK");
    }
    else
    {
        portal_server.send(500, "text/plain", "Remove failed (folder not empty?)");
    }
}

static void _portal_mkdir()
{
    power_saving_note_http();
    if (!_portal_sd_ready())
        return;
    if (!portal_server.hasArg("path"))
    {
        portal_server.send(400, "text/plain", "Missing path");
        return;
    }
    String path = portal_server.arg("path");
    if (!_valid_sd_child(path))
    {
        portal_server.send(403, "text/plain", "Forbidden");
        return;
    }
    if (SD_MMC.mkdir(path.c_str()))
    {
        LOG("[PORTAL] Created dir: %s\n", path.c_str());
        portal_server.send(200, "text/plain", "OK");
    }
    else
    {
        portal_server.send(500, "text/plain", "mkdir failed");
    }
}

static void _alarm_sd_path_moved(const String &from, const String &to);

static void _portal_rename()
{
    power_saving_note_http();
    if (!_portal_sd_ready())
        return;
    if (!portal_server.hasArg("from") || !portal_server.hasArg("to"))
    {
        portal_server.send(400, "text/plain", "Missing from/to");
        return;
    }
    String from = portal_server.arg("from");
    String to = portal_server.arg("to");
    if (!_valid_sd_child(from) || !_valid_sd_child(to) ||
        _protected_sd_path(from) || _protected_sd_path(to))
    {
        portal_server.send(403, "text/plain", "Forbidden");
        return;
    }
    if (from == to)
    {
        portal_server.send(200, "text/plain", "OK");
        return;
    }
    if (to.startsWith(from + "/"))
    {
        portal_server.send(400, "text/plain", "Cannot move a folder into itself");
        return;
    }
    if (!SD_MMC.exists(from.c_str()))
    {
        portal_server.send(404, "text/plain", "Source not found");
        return;
    }
    if (SD_MMC.exists(to.c_str()) && !to.equalsIgnoreCase(from))
    {
        portal_server.send(409, "text/plain", "Destination already exists");
        return;
    }
    File dest_dir = SD_MMC.open(_parent_path(to).c_str());
    const bool dest_ok = dest_dir && dest_dir.isDirectory();
    if (dest_dir)
        dest_dir.close();
    if (!dest_ok)
    {
        portal_server.send(409, "text/plain", "Destination folder not found");
        return;
    }
    _sd_stop_playback_for(from);
    if (SD_MMC.rename(from.c_str(), to.c_str()))
    {
        _last_source_kind_load();
        if (_path_under(_last_sd_path, from))
        {
            _last_sd_path = _path_moved(_last_sd_path, from, to);
            internal_storage.begin("audio", false);
            internal_storage.putString("path", _last_sd_path);
            internal_storage.end();
        }
        _alarm_sd_path_moved(from, to);
        LOG("[PORTAL] Moved %s -> %s\n", from.c_str(), to.c_str());
        portal_server.send(200, "text/plain", "OK");
    }
    else
    {
        portal_server.send(500, "text/plain", "Rename failed");
    }
}

static void _portal_download()
{
    power_saving_note_http();
    if (!sdcard)
    {
        portal_server.send(503, "text/plain", "SD card not mounted");
        return;
    }
    if (!portal_server.hasArg("path"))
    {
        portal_server.send(400, "text/plain", "Missing path");
        return;
    }
    String path = portal_server.arg("path");
    if (!_valid_sd_child(path))
    {
        portal_server.send(403, "text/plain", "Forbidden");
        return;
    }

    File file = SD_MMC.open(path.c_str(), FILE_READ);
    if (!file || file.isDirectory())
    {
        if (file)
            file.close();
        portal_server.send(404, "text/plain", "Not found");
        return;
    }

    LOG("[PORTAL] Download: %s (%u bytes)\n", path.c_str(), (unsigned)file.size());

    portal_server.sendHeader("Content-Disposition", "attachment; filename=\"" + _base_name(path) + "\"");
    portal_server.setContentLength(file.size());
    portal_server.send(200, "application/octet-stream", "");

    uint8_t buf[1024];
    while (file.available())
    {
        size_t n = file.read(buf, sizeof(buf));
        portal_server.client().write(buf, n);
        esp_task_wdt_reset();
    }
    file.close();
}

// ---------------------------------------------------------------------------
// File upload
// ---------------------------------------------------------------------------
//
// The upload owns the main loop for its whole length: the WebServer parses the
// multipart body inside one handleClient() call, so an 8 MB track at ~300 KB/s
// stops audio, buttons, the status endpoint and the ADC for ~30 s (that is the
// [LOOP] portal blocked line in main.cpp). Nothing else in the firmware runs
// while this handler is in here, which is why it reports its own progress: a
// transfer that stalls, aborts or dies with the rail used to leave no record
// between the POST starting and the next boot.
//
// Bytes go to "<name>.part" and are renamed only after the last one, so a reset
// in the middle of an upload leaves a .part file rather than a truncated track
// that the library, the lightshow lookup and the alarm source list would all
// offer to play. UPLOAD_FILE_ABORTED closes and removes it: the final handler is
// not called on an aborted body, which is the same reason the staging endpoint
// below handles that state explicitly.
//
// The page posts ?size= and ?name=. size is the only way to know the total
// before the last chunk (upload.totalSize stays 0 until END), so it drives the
// percentage, the free-space check and the end-of-transfer size check. name is
// only a fallback for a client that sends no filename in the part header.

static File _upload_file;
static String _upload_path; // final name: what the library and the alarm see
static String _upload_part; // "<final>.part": what is actually being written
static bool _upload_active = false;
static bool _upload_ok = false;
static bool _upload_failed = false;
static uint32_t _upload_bytes = 0;
static uint32_t _upload_declared = 0;
static uint32_t _upload_t0 = 0;
static uint32_t _upload_last_log_ms = 0;
static uint32_t _upload_last_log_bytes = 0;
static uint32_t _upload_next_log_bytes = 0;
static uint32_t _upload_rail_min = 0;
static uint32_t _upload_block_ms = 0;
static bool _upload_block_ready = false;
static char _upload_reason[64] = {0};

// One progress line per 512 KB or 2 s, whichever comes first: a 8 MB track at
// 300 KB/s gives ~16 lines, enough to see a stall and few enough to read.
#define UPLOAD_PROGRESS_BYTES (512UL * 1024UL)
#define UPLOAD_PROGRESS_MS 2000UL
// The same headroom the staging endpoint reserves: never fill the card to the byte.
#define UPLOAD_SPACE_SLACK (256UL * 1024UL)

static void _upload_fail(const char *reason)
{
    _upload_failed = true;
    _upload_ok = false;
    snprintf(_upload_reason, sizeof(_upload_reason), "%s", reason);
}

// The rail is sampled here rather than by read_adc(): the loop is blocked for the
// whole transfer, so this is the only place the ADC runs while the card write and
// the radio are loading the rail together. That is the measurement the brownout
// needs and the serial log previously could not have.
static void _upload_progress_log()
{
    const uint32_t now = millis();

    adc_sample_battery();
    if (_upload_rail_min == 0 || adcVoltage < _upload_rail_min)
        _upload_rail_min = adcVoltage;

    // Rate over the interval since the previous line, not since the start: the
    // 2026-12-01 log averaged 159 KB/s over a transfer that ran at 230 KB/s for
    // the first half and 120 KB/s for the second, and a cumulative figure hides
    // exactly the slowdown worth seeing. The done line carries the average.
    const uint32_t dbytes = _upload_bytes - _upload_last_log_bytes;
    const uint32_t dms = now - _upload_last_log_ms;
    const uint32_t kbps = (dms > 0) ? (uint32_t)((uint64_t)dbytes * 1000ULL / dms / 1024ULL) : 0;

    _upload_last_log_ms = now;
    _upload_last_log_bytes = _upload_bytes;
    _upload_next_log_bytes = (_upload_bytes / UPLOAD_PROGRESS_BYTES + 1) * UPLOAD_PROGRESS_BYTES;

    const unsigned heap = (unsigned)(ESP.getFreeHeap() / 1024);
    const unsigned big = (unsigned)(ESP.getMaxAllocHeap() / 1024);

    if (_upload_declared > 0)
    {
        const unsigned pct = (unsigned)((uint64_t)_upload_bytes * 100ULL / _upload_declared);
        LOG("[PORTAL] Upload %lu/%lu KB %u%% %lu KB/s heap %uK (big %uK) rail %u mV\n",
            (unsigned long)(_upload_bytes / 1024), (unsigned long)(_upload_declared / 1024), pct,
            (unsigned long)kbps, heap, big, (unsigned)adcVoltage);
    }
    else
    {
        LOG("[PORTAL] Upload %lu KB %lu KB/s heap %uK (big %uK) rail %u mV\n",
            (unsigned long)(_upload_bytes / 1024), (unsigned long)kbps,
            heap, big, (unsigned)adcVoltage);
    }
}

static void _portal_upload_handler()
{
    power_saving_note_http();
    HTTPUpload &upload = portal_server.upload();

    if (upload.status == UPLOAD_FILE_START)
    {
        String dir = portal_server.hasArg("dir") ? portal_server.arg("dir") : String("/");
        if (!_valid_sd_path(dir))
            dir = "/";

        String fname = upload.filename;
        if (fname.length() == 0 && portal_server.hasArg("name"))
            fname = portal_server.arg("name"); // client sent no part filename
        int cut = -1;
        int slash = fname.lastIndexOf('/');
        int bslash = fname.lastIndexOf('\\');
        if (slash > cut)
            cut = slash;
        if (bslash > cut)
            cut = bslash;
        if (cut >= 0)
            fname = fname.substring(cut + 1);
        if (fname.length() == 0 || fname.indexOf("..") >= 0)
            fname = "upload.bin";

        // Route files into dedicated folders when uploading from the top level
        // or the collection root. (In a subfolder, the file stays there.)
        if (dir == "/" || dir == "/Echoes")
        {
            if (_is_lightshow(fname))
                dir = "/Echoes/Lightshows";
            else if (_is_audio(fname))
                dir = "/Echoes/Music";
        }

        if (_upload_file)
            _upload_file.close();

        _upload_bytes = 0;
        _upload_declared = 0;
        _upload_active = true;
        _upload_ok = false;
        _upload_failed = false;
        _upload_reason[0] = '\0';
        _upload_t0 = millis();
        _upload_last_log_ms = _upload_t0;
        _upload_last_log_bytes = 0;
        _upload_next_log_bytes = UPLOAD_PROGRESS_BYTES;

        if (portal_server.hasArg("size"))
        {
            const long declared = portal_server.arg("size").toInt();
            if (declared > 0)
                _upload_declared = (uint32_t)declared;
        }

        // The name is stored exactly as sent. The console cuts it for display only
        // (shortName() in web/portal.html): a .echoes or a saved alarm path
        // can reference the real name, and renaming a file on arrival would break
        // that reference for nothing the page cannot do with a label.
        _upload_path = _path_child(dir, fname);
        _upload_part = _upload_path + ".part";

        uint64_t free_bytes = 0;
        if (sdcard)
        {
            const uint64_t total = SD_MMC.totalBytes();
            const uint64_t used = SD_MMC.usedBytes();
            free_bytes = (total > used) ? (total - used) : 0;
        }

        // Refuse before writing rather than after filling the card (the staging
        // endpoint does the same). The body still arrives; it is just not stored.
        if (!sdcard)
        {
            _upload_fail("no SD card");
        }
        else if (player != nullptr && player->isRunning())
        {
            _upload_fail("stop playback before writing to the card");
        }
        else if (_upload_declared > 0 && free_bytes < (uint64_t)_upload_declared + UPLOAD_SPACE_SLACK)
        {
            char why[64];
            snprintf(why, sizeof(why), "no space (%lu KB free, %lu KB needed)",
                     (unsigned long)(free_bytes / 1024), (unsigned long)(_upload_declared / 1024));
            _upload_fail(why);
        }
        else
        {
            _upload_file = SD_MMC.open(_upload_part.c_str(), FILE_WRITE);
            if (!_upload_file)
                _upload_fail("could not open the target on the card");
        }

        adc_sample_battery();
        _upload_rail_min = adcVoltage;

        char declared[24];
        if (_upload_declared > 0)
            snprintf(declared, sizeof(declared), "%lu B", (unsigned long)_upload_declared);
        else
            snprintf(declared, sizeof(declared), "size unknown");
        LOG("[PORTAL] Upload start %s %s, free %lu MB, heap %uK (big %uK), rail %u mV\n",
            _upload_path.c_str(), declared, (unsigned long)(free_bytes / (1024ULL * 1024ULL)),
            (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getMaxAllocHeap() / 1024),
            (unsigned)adcVoltage);

        if (_upload_failed)
            LOG("[PORTAL] Upload refused %s - %s\n", _upload_path.c_str(), _upload_reason);
    }
    else if (upload.status == UPLOAD_FILE_WRITE)
    {
        if (!_upload_active)
            return;
        if (!_upload_failed && _upload_file)
        {
            const size_t written = _upload_file.write(upload.buf, upload.currentSize);
            if (written != upload.currentSize)
            {
                // A short write used to be discarded, which turned a failing card
                // into "Uploaded: ... (N bytes)" and a 200. Stop and say so.
                char why[64];
                snprintf(why, sizeof(why), "write returned %u of %u at %lu B",
                         (unsigned)written, (unsigned)upload.currentSize,
                         (unsigned long)_upload_bytes);
                _upload_fail(why);
                LOG("[PORTAL] Upload failed %s at %lu B - %s\n", _upload_path.c_str(),
                    (unsigned long)_upload_bytes, _upload_reason);
            }
            else
            {
                _upload_bytes += upload.currentSize;
                const uint32_t now = millis();
                if (_upload_bytes >= _upload_next_log_bytes ||
                    now - _upload_last_log_ms >= UPLOAD_PROGRESS_MS)
                    _upload_progress_log();
            }
        }
        esp_task_wdt_reset();
    }
    else if (upload.status == UPLOAD_FILE_END)
    {
        if (!_upload_active)
            return;
        _upload_active = false;

        const uint32_t ms = millis() - _upload_t0;
        if (_upload_file)
            _upload_file.close();

        // The client's declared length is the only total the device has; a body
        // that ends at a different length is not the file the page promised.
        if (!_upload_failed && _upload_declared > 0 && _upload_bytes != _upload_declared)
        {
            char why[64];
            snprintf(why, sizeof(why), "expected %lu B, received %lu B",
                     (unsigned long)_upload_declared, (unsigned long)_upload_bytes);
            _upload_fail(why);
        }

        if (!_upload_failed)
        {
            if (SD_MMC.exists(_upload_path.c_str()))
                SD_MMC.remove(_upload_path.c_str());
            if (!SD_MMC.rename(_upload_part.c_str(), _upload_path.c_str()))
                _upload_fail("could not rename .part into place");
            else
                _upload_ok = true;
        }

        if (_upload_ok)
        {
            const uint32_t kbps =
                (ms > 0) ? (uint32_t)((uint64_t)_upload_bytes * 1000ULL / ms / 1024ULL) : 0;
            LOG("[PORTAL] Upload done %s %lu B in %lu.%01lu s (%lu KB/s), rail min %u mV\n",
                _upload_path.c_str(), (unsigned long)_upload_bytes,
                (unsigned long)(ms / 1000), (unsigned long)((ms % 1000) / 100),
                (unsigned long)kbps, (unsigned)_upload_rail_min);
        }
        else
        {
            SD_MMC.remove(_upload_part.c_str());
            // A refusal at START (no card, no space) already named the reason;
            // do not repeat it as an end-of-transfer failure at 0 B.
            if (_upload_bytes > 0)
                LOG("[PORTAL] Upload failed %s at %lu B - %s\n", _upload_path.c_str(),
                    (unsigned long)_upload_bytes, _upload_reason);
        }

        _upload_block_ms = ms;
        _upload_block_ready = true;
    }
    else if (upload.status == UPLOAD_FILE_ABORTED)
    {
        // The final handler is not called on an aborted multipart body, so this
        // is the only place the partial file and the open handle can be dropped.
        if (!_upload_active)
            return;
        _upload_active = false;
        _upload_ok = false;
        _upload_failed = true;

        const uint32_t ms = millis() - _upload_t0;
        if (_upload_file)
        {
            _upload_file.close();
            _upload_file = File();
        }
        SD_MMC.remove(_upload_part.c_str());
        snprintf(_upload_reason, sizeof(_upload_reason), "%s", "aborted by the client");
        LOG("[PORTAL] Upload aborted %s after %lu B (%lu.%01lu s) - partial removed\n",
            _upload_path.c_str(), (unsigned long)_upload_bytes,
            (unsigned long)(ms / 1000), (unsigned long)((ms % 1000) / 100));

        _upload_block_ms = ms;
        _upload_block_ready = true;
    }
}

// The whole transfer happens inside handle_wifi_portal(), so the loop-stage timer
// in main.cpp reports a healthy 92 s upload as "[LOOP] portal blocked 92532 ms".
// Hand that duration back exactly once, the way the power stage subtracts its
// light sleep, so [LOOP] keeps meaning "something stalled".
uint32_t portal_upload_block_ms()
{
    if (!_upload_block_ready)
        return 0;
    _upload_block_ready = false;
    return _upload_block_ms;
}

static void _portal_upload_done()
{
    power_saving_note_http();
    // 200 only for a file that was written, length-checked and renamed into place.
    // Everything else (no space, open failure, short write, abort, size mismatch)
    // carries the reason back to the page so it can name the file that failed.
    if (_upload_ok)
    {
        portal_server.send(200, "text/plain", "OK");
        return;
    }
    char reply[160];
    snprintf(reply, sizeof(reply), "Upload failed: %s",
             _upload_reason[0] ? _upload_reason : "not started");
    portal_server.send(500, "text/plain", reply);
}

// ---------------------------------------------------------------------------
// Firmware staging — put an app image on the SD root, verified, without flashing
// ---------------------------------------------------------------------------
//
// POST /api/stage-firmware?board=…&build=…&version=…&size=…&sha256=…
// (multipart, field "file") writes /firmware.bin and, on success, /firmware.meta.
// Nothing here reboots or writes flash: "Install update" is a separate, explicit
// action (POST /api/firmware/apply). An interrupted upload leaves no metadata, and
// the boot path refuses a bin without metadata anyway.
//
// The query arguments are the browser's claim about the image. The device checks
// them against the stream it actually received: board must match ECHOES_BOARD_ID,
// size must match the byte count, and sha256 is computed while writing. A mismatch
// removes the partial image and returns JSON the console can display.
static File _stage_file;
static bool _stage_opened = false;
static size_t _stage_bytes = 0;
static bool _stage_refused = false;
static char _stage_reason[32] = {0};
static char _stage_board[40] = {0};
static char _stage_version[32] = {0};
static char _stage_sha_expected[65] = {0};
static uint32_t _stage_build = 0;
static uint32_t _stage_size_expected = 0;
static uint8_t _stage_first_byte = 0;
#if ECHOES_FW_STAGE
static EchoesFwSha256 _stage_sha;

static void _stage_refuse(const char *reason)
{
    _stage_refused = true;
    echoes_fw_copy_token(_stage_reason, sizeof(_stage_reason), reason);
}

static void _stage_discard_partial()
{
    _stage_sha.abort();
    if (_stage_file)
    {
        _stage_file.close();
        _stage_file = File();
    }
    if (_stage_opened)
    {
        SD_MMC.remove(ECHOES_FW_PART_PATH);
        SD_MMC.remove(ECHOES_FW_META_PART_PATH);
    }
    _stage_opened = false;
}
#endif

static void _portal_stage_fw_handler()
{
    power_saving_note_http();
    HTTPUpload &upload = portal_server.upload();

#if ECHOES_FW_STAGE
    if (upload.status == UPLOAD_FILE_START)
    {
        _stage_bytes = 0;
        _stage_refused = false;
        _stage_reason[0] = '\0';
        _stage_board[0] = '\0';
        _stage_version[0] = '\0';
        _stage_sha_expected[0] = '\0';
        _stage_build = 0;
        _stage_size_expected = 0;
        _stage_first_byte = 0;
        _stage_opened = false;
        if (_stage_file)
        {
            _stage_file.close();
            _stage_file = File();
        }

        String board = portal_server.arg("board");
        board.trim();
        echoes_fw_copy_token(_stage_board, sizeof(_stage_board), board.c_str());

        String version = portal_server.arg("version");
        echoes_fw_copy_token(_stage_version, sizeof(_stage_version), version.c_str());

        long requested_build = portal_server.arg("build").toInt();
        if (requested_build > 0)
            _stage_build = (uint32_t)requested_build;

        long requested_size = portal_server.arg("size").toInt();
        if (requested_size > 0)
            _stage_size_expected = (uint32_t)requested_size;
        else if (requested_size < 0)
            _stage_refuse("bad_size");

        String sha = portal_server.arg("sha256");
        sha.trim();
        if (sha.length() > 0)
        {
            if (sha.length() == 64 && echoes_fw_sha256_valid(sha.c_str()))
                strncpy(_stage_sha_expected, sha.c_str(), 64);
            else
                _stage_refuse("bad_sha256");
        }

        if (_stage_board[0] == '\0')
            _stage_refuse("board_required");
        else if (strcmp(_stage_board, ECHOES_BOARD_ID) != 0)
            _stage_refuse("wrong_board");
        else if (!sdcard)
            _stage_refuse("no_sd");
        else if (player != nullptr && player->isRunning())
            _stage_refuse("playing");
        else if (_stage_size_expected > (8u * 1024u * 1024u))
            _stage_refuse("too_large");
        else if (_stage_size_expected > 0)
        {
            uint64_t total = SD_MMC.totalBytes();
            uint64_t used = SD_MMC.usedBytes();
            uint64_t free_bytes = (total > used) ? (total - used) : 0;
            if ((uint64_t)_stage_size_expected + 262144ULL > free_bytes)
                _stage_refuse("no_space");
        }

        if (!_stage_refused)
        {
            // A new upload cancels any previous "armed" state. The current image and
            // metadata stay until the new upload has been verified and swapped in.
            SD_MMC.remove(ECHOES_FW_ARM_PATH);
            SD_MMC.remove(ECHOES_FW_FORCE_PATH);
            SD_MMC.remove(ECHOES_FW_META_PART_PATH);
            _stage_file = SD_MMC.open(ECHOES_FW_PART_PATH, FILE_WRITE);
            if (!_stage_file)
            {
                _stage_refuse("open_failed");
            }
            else
            {
                _stage_opened = true;
                _stage_sha.abort();
                _stage_sha.begin();
            }
        }

        if (_stage_refused)
            LOG("[PORTAL] Firmware staging refused: %s\n", _stage_reason);
        else
            LOG("[PORTAL] Staging firmware for %s (%lu bytes expected)\n",
                ECHOES_BOARD_ID, (unsigned long)_stage_size_expected);
    }
    else if (upload.status == UPLOAD_FILE_WRITE)
    {
        if (_stage_file && !_stage_refused)
        {
            if (_stage_bytes + upload.currentSize > (8u * 1024u * 1024u))
            {
                _stage_refuse("too_large");
            }
            else
            {
                if (_stage_bytes == 0 && upload.currentSize > 0)
                    _stage_first_byte = upload.buf[0];

                size_t written = _stage_file.write(upload.buf, upload.currentSize);
                if (written != upload.currentSize)
                {
                    _stage_refuse("write_failed");
                }
                else
                {
                    _stage_sha.update(upload.buf, upload.currentSize);
                    _stage_bytes += upload.currentSize;
                }
            }
        }
        esp_task_wdt_reset(); // a 2 MB upload must not look like a hung loop
    }
    else if (upload.status == UPLOAD_FILE_END)
    {
        if (_stage_file)
        {
            _stage_file.close();
            _stage_file = File();
        }
    }
    else if (upload.status == UPLOAD_FILE_ABORTED)
    {
        // The final handler is not called on an aborted multipart body, so close
        // and remove here rather than leaving a handle and a partial bin behind.
        _stage_refuse("aborted");
        _stage_discard_partial();
        LOG("%s\n", "[PORTAL] Firmware upload aborted — partial image removed");
    }
#else
    // 4 MB build (-DECHOES_NO_OTA=1): no inactive slot exists, so don't write a
    // 2 MB image onto the card that could never be applied. The chunks are
    // drained (the handler still runs) and the refusal is sent in ..._done().
    if (upload.status == UPLOAD_FILE_START)
        LOG("%s\n", "[PORTAL] Firmware staging refused — 4 MB build has no OTA slot");
#endif // ECHOES_FW_STAGE
}

static void _portal_stage_fw_done()
{
    power_saving_note_http();
#if ECHOES_FW_STAGE
    // A refusal before the file was opened (wrong board, no SD, bad query) leaves
    // any previously staged image untouched.
    if (!_stage_opened)
    {
        _stage_discard_partial();
        if (_stage_reason[0] == '\0')
            _stage_refuse("not_started");
        char reply[160];
        snprintf(reply, sizeof(reply),
                 "{\"ok\":false,\"error\":\"%s\",\"detail\":\"Upload was not accepted\"}",
                 _stage_reason);
        LOG("[PORTAL] Firmware staging failed: %s\n", _stage_reason);
        portal_server.send(400, "application/json", reply);
        return;
    }

    if (_stage_refused)
    {
        _stage_discard_partial();
        char reply[160];
        snprintf(reply, sizeof(reply),
                 "{\"ok\":false,\"error\":\"%s\",\"detail\":\"Image removed\"}",
                 _stage_reason);
        LOG("[PORTAL] Firmware staging failed: %s (%u bytes)\n",
            _stage_reason, (unsigned)_stage_bytes);
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=refused,why=%s", _stage_reason);
        telemetry_event(TELEM_FW, kv);
        telemetry_flush_now();
        portal_server.send(400, "application/json", reply);
        return;
    }

    char actual[65] = {0};
    if (!_stage_sha.finish(actual))
        _stage_refuse("sha_failed");
    if (_stage_first_byte != 0xE9)
        _stage_refuse("not_esp_image");
    if (_stage_bytes < 262144)
        _stage_refuse("too_small");
    if (_stage_size_expected > 0 && _stage_bytes != _stage_size_expected)
        _stage_refuse("size_mismatch");
    if (_stage_sha_expected[0] != '\0' && !echoes_fw_sha256_equal(actual, _stage_sha_expected))
        _stage_refuse("sha_mismatch");

    if (!_stage_refused && !echoes_fw_is_app_image(SD_MMC, ECHOES_FW_PART_PATH))
        _stage_refuse("not_app_image");
    if (!_stage_refused && !echoes_fw_has_board_marker(SD_MMC, ECHOES_FW_PART_PATH))
        _stage_refuse("wrong_board_marker");

    if (_stage_refused)
    {
        _stage_discard_partial();
        char reply[160];
        snprintf(reply, sizeof(reply),
                 "{\"ok\":false,\"error\":\"%s\",\"detail\":\"Image removed\"}",
                 _stage_reason);
        LOG("[PORTAL] Firmware staging failed: %s (%u bytes)\n",
            _stage_reason, (unsigned)_stage_bytes);
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=refused,why=%s", _stage_reason);
        telemetry_event(TELEM_FW, kv);
        telemetry_flush_now();
        portal_server.send(400, "application/json", reply);
        return;
    }

    EchoesFwMeta meta = EchoesFwMeta{};
    echoes_fw_copy_token(meta.board, sizeof(meta.board), ECHOES_BOARD_ID);
    echoes_fw_copy_token(meta.version, sizeof(meta.version), _stage_version);
    meta.build = _stage_build;
    meta.bytes = (uint32_t)_stage_bytes;
    strncpy(meta.sha256, actual, sizeof(meta.sha256) - 1);

    if (!echoes_fw_meta_save_to(SD_MMC, ECHOES_FW_META_PART_PATH, meta))
    {
        _stage_refuse("meta_failed");
        _stage_discard_partial();
        LOG("[PORTAL] Firmware staged but metadata could not be written; the old image stays\n");
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"meta_failed\",\"detail\":\"Image removed\"}");
        return;
    }
    if (!SD_MMC.rename(ECHOES_FW_PART_PATH, ECHOES_FW_IMAGE_PATH))
    {
        _stage_refuse("swap_failed");
        _stage_discard_partial();
        LOG("[PORTAL] Firmware staged but the image swap failed; the old image stays\n");
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"swap_failed\",\"detail\":\"Image removed\"}");
        return;
    }
    _stage_opened = false;
    SD_MMC.remove(ECHOES_FW_META_PATH);
    if (!SD_MMC.rename(ECHOES_FW_META_PART_PATH, ECHOES_FW_META_PATH) &&
        !echoes_fw_meta_save(SD_MMC, meta))
    {
        SD_MMC.remove(ECHOES_FW_IMAGE_PATH);
        SD_MMC.remove(ECHOES_FW_META_PART_PATH);
        LOG("[PORTAL] Firmware meta swap failed; the staged image was removed\n");
        portal_server.send(500, "application/json",
                           "{\"ok\":false,\"error\":\"meta_failed\",\"detail\":\"Image removed\"}");
        return;
    }
    SD_MMC.remove(ECHOES_FW_META_PART_PATH);
    SD_MMC.remove(ECHOES_FW_BAD_PATH);

    char kv[96];
    snprintf(kv, sizeof(kv), "ev=staged,board=%s,build=%lu,bytes=%lu",
             ECHOES_BOARD_ID, (unsigned long)meta.build, (unsigned long)_stage_bytes);
    telemetry_event(TELEM_FW, kv);
    telemetry_flush_now();

    String reply = "{\"ok\":true,\"board\":\"" + _json_escape(ECHOES_BOARD_ID) +
                   "\",\"build\":" + String((unsigned long)meta.build) +
                   ",\"version\":\"" + _json_escape(String(meta.version)) +
                   "\",\"bytes\":" + String((unsigned long)_stage_bytes) +
                   ",\"sha256\":\"" + String(actual) +
                   "\",\"armed\":false}";
    LOG("[PORTAL] Firmware staged: %u bytes, sha256=%s\n",
        (unsigned)_stage_bytes, actual);
    portal_server.send(200, "application/json", reply);
    _stage_opened = false;
#else
    telemetry_event(TELEM_FW, "ev=refused,why=no_ota_slot");
    telemetry_flush_now();
    portal_server.send(501, "application/json",
                       "{\"ok\":false,\"error\":\"no_ota_slot\",\"detail\":"
                       "\"This build has one app partition (4 MB flash) and no OTA slot. "
                       "Flash over UART instead — see docs/four-mb-n4.md.\"}");
#endif // ECHOES_FW_STAGE
}

void clock_store_now();

// Restarts the board. A staged image is only applied when it was armed through
// POST /api/firmware/apply; a plain reboot leaves it on the card.
static void _portal_reboot()
{
    power_saving_note_http();
    LOG("%s\n", "[PORTAL] Reboot requested");
#if ECHOES_FW_STAGE
    portal_server.send(200, "text/plain",
                       "Rebooting - staged images are only applied when armed via "
                       "POST /api/firmware/apply");
#else
    portal_server.send(200, "text/plain",
                       "Rebooting - this 4 MB build has no OTA slot, so /firmware.bin is ignored");
#endif
    telemetry_flush_now();
    clock_store_now();
    delay(750); // let the reply drain; the reset is about to kill the radio
    ESP.restart();
}

// ---------------------------------------------------------------------------
// Clock and alarm
// ---------------------------------------------------------------------------
//
// Time is kept in the ESP32's system clock (UTC epoch) and displayed through the
// compile-time TZ. It is set from one of two sources:
//   • NTP on every Wi-Fi association, then once a day while associated;
//   • manual time from the console, persisted so a reboot without Wi-Fi still
//     has a usable clock (stale by the downtime — the console labels it).
//
// The alarm is a single daily HH:MM with one audio file. It plays through the
// same standalone path as POST /api/play, so it takes the radio down; pressing
// either button stops it and silently ignores button events for two seconds.

enum ClockSource : uint8_t
{
    CLOCK_NONE = 0,
    CLOCK_MANUAL = 1,
    CLOCK_NTP = 2
};

static ClockSource clock_source = CLOCK_NONE;
static bool clock_synced = false;          // true only after a live NTP fix
static long clock_last_jump_s = 0;         // correction the last fix applied
static uint32_t clock_last_sync_epoch = 0;  // wall-clock epoch of the last fix
static uint32_t clock_last_store_epoch = 0; // wall-clock epoch of the last NVS write
static bool clock_ntp_pending = false;
static uint32_t clock_ntp_requested_ms = 0;
static uint32_t clock_last_attempt_ms = 0;
static volatile bool clock_ntp_flag = false;
static bool clock_wifi_was_connected = false;

static bool alarm_enabled = false;
static uint8_t alarm_hour = 7;
static uint8_t alarm_minute = 0;
static String alarm_source = "";
static uint32_t alarm_last_minute = 0; // epoch/60 of the last trigger
static bool alarm_ringing = false;
static uint32_t alarm_guard_until_ms = 0; // suppress events after exit

// An ignored alarm (the file ended, nobody pressed a button) rings again after
// this long, and keeps doing so until a button dismisses it.
#define ALARM_REPEAT_S (10UL * 60UL)
static uint32_t alarm_repeat_epoch = 0; // 0 = no re-ring pending
static bool alarm_repeat_enabled = true; // false for the console's Test button
static bool alarm_recover_ring = false; // persisted ring survived a reset

static bool _clock_epoch_valid(time_t t)
{
    // Anything before 2020 is the unset RTC (or a bad manual value).
    return t > 1577836800;
}

static void _clock_ntp_cb(struct timeval *tv)
{
    (void)tv;
    clock_ntp_flag = true;
}

static void _clock_set_tz()
{
    setenv("TZ", ECHOES_TZ, 1);
    tzset();
}

static const char *_clock_source_name()
{
    switch (clock_source)
    {
    case CLOCK_NTP:
        return "ntp";
    case CLOCK_MANUAL:
        return "manual";
    default:
        return "none";
    }
}

static void _clock_store()
{
    time_t now = time(nullptr);
    clock_last_store_epoch = _clock_epoch_valid(now) ? (uint32_t)now : 0;
    internal_storage.begin("clock", false);
    internal_storage.putULong("epoch", _clock_epoch_valid(now) ? (uint32_t)now : 0);
    internal_storage.putUChar("source", (uint8_t)clock_source);
    internal_storage.putULong("last_sync", clock_last_sync_epoch);
    internal_storage.end();
}

// Applies the persisted epoch when it is actually better than what the running
// clock already has. Returns true when the stored value was applied.
//
// Why not always restore: a software reset (mode switch, OTA) does NOT clear the
// system clock — the new image starts with the previous session's time, which can
// be minutes newer than the last epoch written to NVS (written only on an NTP fix
// or a manual set). Restoring the older value moves time BACKWARDS: the boot log
// jumps back, and the telemetry boot record's downtime comes out negative. The
// captured 2026-11-25 log shows exactly that: boot printed 22:10:01, the restore
// forced it to 22:08:18, and NTP then jumped +121 s.
static bool _clock_load()
{
    clock_source = CLOCK_NONE;
    clock_synced = false;
    clock_last_sync_epoch = 0;

    internal_storage.begin("clock", false);
    uint32_t epoch = internal_storage.getULong("epoch", 0);
    uint8_t source = internal_storage.getUChar("source", 0);
    uint32_t last = internal_storage.getULong("last_sync", 0);
    internal_storage.end();

    if (!_clock_epoch_valid((time_t)epoch))
        return false;

    // A stored NTP fix is useful time, but it is not a live sync; the console
    // says "NTP (stale)" until the network fixes it again.
    clock_source = (source == CLOCK_NTP) ? CLOCK_NTP : CLOCK_MANUAL;
    clock_last_sync_epoch = last;

    time_t current = time(nullptr);
    if (_clock_epoch_valid(current) && (time_t)epoch <= current)
        return false; // the running clock is already newer; keep it

    struct timeval tv;
    tv.tv_sec = (time_t)epoch;
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
    return true;
}

// Force the epoch into NVS. The power-off gesture stops the loop and can leave
// the RTC unpowered for days, so the hourly write cannot run there.
void clock_store_now()
{
    _clock_store();
}

void clock_begin()
{
    _clock_set_tz();
    bool restored = _clock_load();
    // Either way this is last-known time, NOT verified time: it is stale by the
    // powered-off interval until clock_poll() sees a live NTP fix. Every stamp
    // printed in between is shifted by that amount, so the line says so — the
    // serial log is the only place a reader can notice before the fix arrives.
    if (restored)
        LOG("[CLOCK] restored, %s (stale until a live fix)\n", _clock_source_name());
    else if (_clock_epoch_valid(time(nullptr)))
        LOG("[CLOCK] kept the running clock, %s (unverified until a live fix)\n", _clock_source_name());
    else
        LOG("[CLOCK] not set, no time source\n");
}

static bool _alarm_source_ok(const String &path)
{
    if (path.length() == 0)
        return false;
    if (!path.startsWith("/Echoes/") || path.indexOf("..") >= 0)
        return false;
    return _is_playable(_base_name(path));
}

static void _alarm_store()
{
    internal_storage.begin("alarm", false);
    internal_storage.putBool("enabled", alarm_enabled);
    internal_storage.putUChar("hour", alarm_hour);
    internal_storage.putUChar("minute", alarm_minute);
    internal_storage.putString("source", alarm_source);
    internal_storage.putUChar("volume", alarm_volume_percent);
    internal_storage.putULong("last", alarm_last_minute);
    internal_storage.putULong("repeat", alarm_repeat_epoch);
    internal_storage.putUChar("ringing", alarm_ringing ? 1 : 0);
    internal_storage.end();
}

static void _alarm_sd_path_moved(const String &from, const String &to)
{
    if (!_path_under(alarm_source, from))
        return;
    alarm_source = _path_moved(alarm_source, from, to);
    _alarm_store();
    LOG("[PORTAL] Alarm source moved to %s\n", alarm_source.c_str());
}

// Start-of-ring write only: the handled minute must NOT go to NVS here, or a
// brownout would look like a clean finish and skip the re-trigger. The ringing
// flag is the recovery marker; the old repeat is cleared because this ring owns it.
static void _alarm_store_ringing()
{
    internal_storage.begin("alarm", false);
    internal_storage.putUChar("ringing", 1);
    internal_storage.putULong("repeat", 0);
    internal_storage.end();
}

void alarm_begin()
{
    // Open read-write so a blank device does not print
    // "nvs_open failed: NOT_FOUND" for the not-yet-created namespace.
    internal_storage.begin("alarm", false);
    alarm_enabled = internal_storage.getBool("enabled", false);
    alarm_hour = internal_storage.getUChar("hour", 7);
    alarm_minute = internal_storage.getUChar("minute", 0);
    alarm_source = internal_storage.getString("source", "");
    alarm_volume_percent = internal_storage.getUChar("volume", 100);
    alarm_last_minute = internal_storage.getULong("last", 0);
    alarm_repeat_epoch = internal_storage.getULong("repeat", 0);
    alarm_recover_ring = internal_storage.getUChar("ringing", 0) != 0;
    internal_storage.end();

    if (alarm_hour > 23)
        alarm_hour = 7;
    if (alarm_minute > 59)
        alarm_minute = 0;
    if (alarm_volume_percent > 100)
        alarm_volume_percent = 100;
    // A pending re-ring survives a reboot, but only inside the recovery window:
    // a repeat from a previous day must not ring on a cold boot.
    time_t now = time(nullptr);
    if (alarm_repeat_epoch != 0 &&
        (!_clock_epoch_valid(now) || (uint32_t)now > alarm_repeat_epoch + 3600UL))
        alarm_repeat_epoch = 0;
    // A ring that was disabled before the reset is not recovered.
    if (!alarm_enabled && alarm_recover_ring)
    {
        alarm_recover_ring = false;
        _alarm_store();
    }
    LOG("[ALARM] %s at %02u:%02u, source=%s\n",
        alarm_enabled ? "enabled" : "disabled",
        (unsigned)alarm_hour, (unsigned)alarm_minute,
        alarm_source.length() ? alarm_source.c_str() : "(none)");
}

static bool _alarm_find_first_playable(const String &dir, int depth, String &out)
{
    if (depth > 4 || out.length() > 0)
        return out.length() > 0;

    File d = SD_MMC.open(dir.c_str());
    if (!d || !d.isDirectory())
        return false;

    File f = d.openNextFile();
    while (f)
    {
        String path = String(f.path());
        String name = _base_name(path);
        if (name.length() == 0)
        {
            f = d.openNextFile();
            continue;
        }
        if (f.isDirectory())
        {
            // The diagnostics folder is never a music library: an audio file
            // dropped in /Echoes/logs must not become the alarm source.
            if (name == "logs")
            {
                f = d.openNextFile();
                continue;
            }
            if (name[0] != '.' && _alarm_find_first_playable(path, depth + 1, out))
                break;
        }
        else if (_is_playable(name))
        {
            out = path;
            break;
        }
        f = d.openNextFile();
    }
    d.close();
    return out.length() > 0;
}

// The selected file, or a sensible fallback if it was deleted from the card.
static bool _alarm_pick_source(String &out)
{
    out = "";
    if (_alarm_source_ok(alarm_source) && SD_MMC.exists(alarm_source.c_str()))
    {
        out = alarm_source;
        return true;
    }

    // The chosen file is gone. Find something playable rather than ringing
    // silently; the log records why.
    LOG("[ALARM] Source missing (%s) — falling back\n",
        alarm_source.length() ? alarm_source.c_str() : "(none)");
    if (_alarm_find_first_playable("/Echoes/Music", 0, out))
        return true;
    if (_alarm_find_first_playable("/Echoes/Lightshows", 0, out))
        return true;
    return false;
}

static uint32_t _clock_next_alarm_epoch()
{
    if (!alarm_enabled)
        return 0;
    time_t now = time(nullptr);
    if (!_clock_epoch_valid(now))
        return 0;

    struct tm t;
    localtime_r(&now, &t);
    t.tm_hour = alarm_hour;
    t.tm_min = alarm_minute;
    t.tm_sec = 0;
    t.tm_isdst = -1;
    time_t next = mktime(&t);
    if (next <= now)
    {
        t.tm_mday += 1;
        next = mktime(&t);
    }
    return next > 0 ? (uint32_t)next : 0;
}

static String _clock_json()
{
    time_t now = time(nullptr);
    bool valid = _clock_epoch_valid(now);

    char local[32] = "";
    char date[16] = "";
    char time_only[16] = "";
    if (valid)
    {
        struct tm t;
        localtime_r(&now, &t);
        // NOT strftime(): newlib's __strftime is ~2.8 KB of IRAM, and the 8 MB
        // build links ~2.8 KB past the IRAM limit because of it. These three
        // fixed layouts do not need a locale-aware formatter.
        snprintf(local, sizeof(local), "%04d-%02d-%02d %02d:%02d:%02d",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                 t.tm_hour, t.tm_min, t.tm_sec);
        snprintf(date, sizeof(date), "%04d-%02d-%02d",
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
        snprintf(time_only, sizeof(time_only), "%02d:%02d:%02d",
                 t.tm_hour, t.tm_min, t.tm_sec);
    }

    String json;
    json.reserve(640);
    json += "{\"epoch\":" + String(valid ? (uint32_t)now : 0);
    json += ",\"valid\":" + String(valid ? "true" : "false");
    json += ",\"local\":\"" + String(local) + "\"";
    json += ",\"date\":\"" + String(date) + "\"";
    json += ",\"time\":\"" + String(time_only) + "\"";
    json += ",\"source\":\"" + String(_clock_source_name()) + "\"";
    json += ",\"synced\":" + String(clock_synced ? "true" : "false");
    json += ",\"last_sync\":" + String(clock_last_sync_epoch);
    json += ",\"tz\":\"" + _json_escape(String(ECHOES_TZ)) + "\"";
    json += ",\"tz_name\":\"" + _json_escape(String(ECHOES_TZ_NAME)) + "\"";
    // A pending re-ring is the real next alarm even though the daily clock has
    // not come round again; the card would otherwise say "tomorrow" mid-snooze.
    uint32_t next_alarm = _clock_next_alarm_epoch();
    if (alarm_repeat_epoch != 0 && (next_alarm == 0 || alarm_repeat_epoch < next_alarm))
        next_alarm = alarm_repeat_epoch;
    json += ",\"next_alarm\":" + String(next_alarm);
    json += ",\"alarm\":{\"enabled\":" + String(alarm_enabled ? "true" : "false");
    json += ",\"hour\":" + String((unsigned)alarm_hour);
    json += ",\"minute\":" + String((unsigned)alarm_minute);
    json += ",\"source\":\"" + _json_escape(alarm_source) + "\"";
    json += ",\"volume\":" + String((unsigned)alarm_volume_percent);
    json += ",\"ringing\":" + String(alarm_ringing ? "true" : "false");
    json += ",\"last\":" + String(alarm_last_minute) + "}}";
    return json;
}

static void _portal_clock()
{
    // Polled by the page every 5 s: not activity. POST /api/clock/* still counts.
    power_saving_note_poll();
    portal_server.send(200, "application/json", _clock_json());
}

static void _portal_clock_sync()
{
    power_saving_note_http();
    if (WiFi.status() != WL_CONNECTED)
    {
        portal_server.send(409, "text/plain", "No Wi-Fi connection to sync from");
        return;
    }
    if (!clock_request_ntp(true))
    {
        portal_server.send(503, "text/plain", "Could not start NTP");
        return;
    }
    portal_server.send(200, "text/plain", "NTP sync requested");
}

static void _portal_clock_set()
{
    power_saving_note_http();
    int year = portal_server.arg("year").toInt();
    int month = portal_server.arg("month").toInt();
    int day = portal_server.arg("day").toInt();
    int hour = portal_server.arg("hour").toInt();
    int minute = portal_server.arg("minute").toInt();
    int second = portal_server.hasArg("second") ? portal_server.arg("second").toInt() : 0;

    if (year < 2020 || year > 2100 || month < 1 || month > 12 ||
        day < 1 || day > 31 || hour < 0 || hour > 23 ||
        minute < 0 || minute > 59 || second < 0 || second > 59)
    {
        portal_server.send(400, "text/plain", "Invalid date or time");
        return;
    }

    struct tm t = {};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = second;
    t.tm_isdst = -1;
    time_t epoch = mktime(&t);
    if (!_clock_epoch_valid(epoch))
    {
        portal_server.send(400, "text/plain", "That date is not valid");
        return;
    }

    clock_set_manual_epoch(epoch);
    portal_server.send(200, "application/json", _clock_json());
}

static void _portal_alarm()
{
    power_saving_note_http();
    String en = portal_server.arg("enabled");
    bool enabled = (en == "1" || en.equalsIgnoreCase("true") || en.equalsIgnoreCase("on"));
    int hour = portal_server.arg("hour").toInt();
    int minute = portal_server.arg("minute").toInt();
    String source = portal_server.arg("source");

    if (hour < 0 || hour > 23 || minute < 0 || minute > 59)
    {
        portal_server.send(400, "text/plain", "Alarm time must be HH:MM");
        return;
    }
    if (enabled &&
        (!_alarm_source_ok(source) || !SD_MMC.exists(source.c_str())))
    {
        portal_server.send(400, "text/plain",
                           "Choose a playable audio file under /Echoes");
        return;
    }

    alarm_enabled = enabled;
    alarm_hour = (uint8_t)hour;
    alarm_minute = (uint8_t)minute;
    alarm_source = source;
    alarm_repeat_epoch = 0; // a new schedule supersedes any pending re-ring
    if (!enabled)
        alarm_recover_ring = false; // a disabled ring must not recover on boot
    _alarm_store();

    {
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=%s,hour=%u,minute=%u",
                 alarm_enabled ? "armed" : "disarmed",
                 (unsigned)alarm_hour, (unsigned)alarm_minute);
        telemetry_event(TELEM_ALARM, kv);
    }

    LOG("[ALARM] %s at %02u:%02u, source=%s\n",
        alarm_enabled ? "enabled" : "disabled",
        (unsigned)alarm_hour, (unsigned)alarm_minute,
        alarm_source.length() ? alarm_source.c_str() : "(none)");
    portal_server.send(200, "application/json", _clock_json());
}

// POST /api/alarm/volume — body: v=<0-100>. Applies live while an alarm rings;
// the music level in the Volume card is never touched.
static void _portal_alarm_volume()
{
    power_saving_note_http();
    if (!portal_server.hasArg("v"))
    {
        portal_server.send(400, "text/plain", "Missing v");
        return;
    }
    int v = portal_server.arg("v").toInt();
    if (v < 0)
        v = 0;
    if (v > 100)
        v = 100;
    alarm_volume_percent = (uint8_t)v;
    _alarm_store();
    if (alarm_ringing && player != nullptr)
        player->setVolume(_volume_step(alarm_volume_percent));
    LOG("[ALARM] Volume set to %d%%\n", v);
    portal_server.send(200, "text/plain", "OK");
}

// Plays the current alarm source immediately, without waiting for HH:MM. This
// exists to isolate "the alarm does not play" from "the selected file/output
// does not play": the same path, the same button dismissal, no schedule.
static void _portal_alarm_test()
{
    power_saving_note_http();
    if (alarm_ringing || pending_play_path.length() > 0)
    {
        portal_server.send(409, "text/plain", "Playback already in progress");
        return;
    }

    String source = portal_server.hasArg("source") ? portal_server.arg("source") : "";
    if (source.length() > 0)
    {
        File probe = SD_MMC.open(source.c_str(), FILE_READ);
        const bool is_file = probe && !probe.isDirectory();
        if (probe)
            probe.close();
        if (!_alarm_source_ok(source) || !is_file)
        {
            portal_server.send(400, "text/plain", "Selected file is not playable");
            return;
        }
    }
    else if (!_alarm_pick_source(source))
    {
        portal_server.send(400, "text/plain", "No playable alarm source under /Echoes");
        return;
    }

    _alarm_start_playback(source, false); // a test must not re-ring in 10 min
    portal_server.send(200, "text/plain",
                       "Alarm test starting - press a button to stop");
}

static void _alarm_scan_sources(const String &dir, int depth, String &json, int &count)
{
    if (depth > 5 || count >= 100)
        return;

    File d = SD_MMC.open(dir.c_str());
    if (!d || !d.isDirectory())
        return;

    File f = d.openNextFile();
    while (f && count < 100)
    {
        String path = String(f.path());
        String name = _base_name(path);
        if (name.length() == 0)
        {
            f = d.openNextFile();
            continue;
        }
        if (f.isDirectory())
        {
            // Same reason as _alarm_find_first_playable(): keep the log folder
            // out of the alarm picker.
            if (name == "logs")
            {
                f = d.openNextFile();
                continue;
            }
            if (name[0] != '.')
                _alarm_scan_sources(path, depth + 1, json, count);
        }
        else if (_is_playable(name))
        {
            if (count > 0)
                json += ",";
            json += "{\"path\":\"" + _json_escape(path) + "\"";
            json += ",\"name\":\"" + _json_escape(name) + "\"";
            json += ",\"dir\":\"" + _json_escape(_parent_path(path)) + "\"}";
            count++;
        }
        f = d.openNextFile();
    }
    d.close();
}

static void _portal_alarm_sources()
{
    power_saving_note_http();
    String json = "{\"sources\":[";
    json.reserve(4096);
    int count = 0;
    if (sdcard)
        _alarm_scan_sources("/Echoes", 0, json, count);
    json += "]}";
    portal_server.send(200, "application/json", json);
}

bool clock_request_ntp(bool force)
{
    if (WiFi.status() != WL_CONNECTED)
    {
        LOG("[CLOCK] NTP requested without Wi-Fi — ignored\n");
        return false;
    }
    if (clock_ntp_pending && !force)
        return false;

    _clock_set_tz();
    clock_ntp_flag = false; // a stale callback from the previous request must not count
    sntp_set_time_sync_notification_cb(_clock_ntp_cb);
    // The user asked for a once-a-day refresh; set the interval before the
    // service starts so it is the one in force from the first packet.
    sntp_set_sync_interval(24UL * 60UL * 60UL * 1000UL);
    configTzTime(ECHOES_TZ, "pool.ntp.org", "time.nist.gov");

    clock_ntp_pending = true;
    clock_ntp_requested_ms = millis();
    clock_last_attempt_ms = millis();
    LOG("[CLOCK] NTP sync requested\n");
    return true;
}

// One WIFI event per association: the RSSI a support reader needs, plus channel
// and address. Called from clock_on_network_connected() (portal start) and from
// clock_poll()'s reconnect path, which is why it must stay idempotent per
// association rather than per loop pass.
static uint32_t wifi_up_ms = 0; // association time, for WIFI ev=down's up_s

static void _telemetry_wifi_up()
{
    if (WiFi.status() != WL_CONNECTED)
        return;
    wifi_up_ms = millis();
    char kv[96];
    snprintf(kv, sizeof(kv), "ev=up,rssi=%d,ch=%u,ip=%s",
             (int)WiFi.RSSI(), (unsigned)WiFi.channel(),
             WiFi.localIP().toString().c_str());
    telemetry_event(TELEM_WIFI, kv);
}

void clock_on_network_connected()
{
    // Only a station has a time source. The AP is a console, not a route to the
    // internet, so an NTP request sent from it would just wait for a reply that
    // cannot arrive (docs/gesture-map-v3.md §6.7).
    if (WiFi.status() != WL_CONNECTED)
        return;
    // Association is the trigger, not just boot: a board that roams or rejoins
    // must not keep yesterday's time.
    clock_wifi_was_connected = true;
    _telemetry_wifi_up();
    clock_request_ntp(true);
}

void clock_set_manual_epoch(time_t epoch)
{
    // The correction the user is applying, for the log line at the end.
    time_t before = time(nullptr);

    _clock_set_tz();
    struct timeval tv;
    tv.tv_sec = epoch;
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);

    clock_source = CLOCK_MANUAL;
    clock_synced = false;
    clock_last_sync_epoch = 0;
    clock_ntp_pending = false;
    clock_ntp_flag = false;
    // A manual set is an explicit override: stop a pending SNTP fix from
    // replacing it a second later. The next association (or Sync now) restarts
    // NTP through clock_request_ntp().
    if (sntp_enabled())
        sntp_stop();
    _clock_store();

    struct tm t;
    localtime_r(&epoch, &t);
    char buf[32];
    // snprintf, not strftime: see _clock_json() for the IRAM budget note.
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
             t.tm_hour, t.tm_min, t.tm_sec);
    LOG("[CLOCK] manual time set: %s (jumped %+ld s at +%lu s uptime)\n", buf,
        _clock_epoch_valid(before) ? (long)(epoch - before) : 0L,
        (unsigned long)(millis() / 1000UL));
}

void clock_poll(bool force = false)
{
    static uint32_t last_poll_ms = 0;
    // Last epoch seen by the previous poll. SNTP applies the fix before this
    // function runs, so the difference between this and `now` is the correction
    // the clock just took — useful in the log, and the seed for the TIME
    // telemetry event planned in phase 3.
    static time_t clock_last_seen = 0;
    uint32_t now_ms = millis();
    if (!force && now_ms - last_poll_ms < 1000)
        return;
    last_poll_ms = now_ms;

    time_t now = time(nullptr);

    // Catch a reconnect that happened without start_wifi_portal() (router
    // reboot, DHCP renewal, driver re-association): association is the trigger.
    bool wifi_connected = (WiFi.status() == WL_CONNECTED);
    if (wifi_connected && !clock_wifi_was_connected)
    {
        clock_wifi_was_connected = true;
        _telemetry_wifi_up(); // re-association that never went through the portal
        clock_request_ntp(true);
    }
    else if (!wifi_connected)
    {
        clock_wifi_was_connected = false;
    }

    bool fixed = clock_ntp_pending &&
                 (clock_ntp_flag ||
                  sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED);
    if (fixed)
    {
        clock_ntp_flag = false;
        clock_ntp_pending = false;
        if (_clock_epoch_valid(now))
        {
            clock_source = CLOCK_NTP;
            clock_synced = true;
            clock_last_sync_epoch = (uint32_t)now;
            _clock_store();
            char buf[32];
            struct tm t;
            localtime_r(&now, &t);
            // snprintf, not strftime: see _clock_json() for the IRAM budget note.
            snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                     t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                     t.tm_hour, t.tm_min, t.tm_sec);
            long jump = _clock_epoch_valid(clock_last_seen)
                            ? (long)(now - clock_last_seen)
                            : 0L;
            clock_last_jump_s = jump;
            LOG("[CLOCK] NTP synced -> %s (jumped %+ld s at +%lu s uptime)\n", buf,
                jump, (unsigned long)(now_ms / 1000UL));
        }
    }

    if (clock_ntp_pending && now_ms - clock_ntp_requested_ms > 60000)
    {
        clock_ntp_pending = false;
        LOG("[CLOCK] NTP sync timed out\n");
    }

    // The daily refresh. SNTP's own interval is set to 24 h as well; this check
    // is the belt-and-braces path after a long uptime or a failed first attempt.
    if (WiFi.status() == WL_CONNECTED && clock_source == CLOCK_NTP &&
        clock_synced && clock_last_sync_epoch > 0 &&
        _clock_epoch_valid(now) &&
        (uint32_t)now >= clock_last_sync_epoch + 86400UL &&
        !clock_ntp_pending &&
        (millis() - clock_last_attempt_ms) > 3600000UL)
    {
        clock_request_ntp(false);
    }

    // Bounded persistence: a brownout that takes the RTC otherwise re-bases the
    // clock to the last NTP fix (2026-12-08: 2 h 37 m stale). One write an hour
    // while awake bounds that; NTP/manual sets still write immediately.
    if (_clock_epoch_valid(now) &&
        ((uint32_t)now < clock_last_store_epoch ||
         (uint32_t)now - clock_last_store_epoch >= 3600UL))
        _clock_store();

    clock_last_seen = now;
}

// Read-only clock facts for the telemetry layer (services/telemetry.h is
// included after this file). The clock internals stay static; only what a log
// line needs is exposed.
bool clock_synced_now() { return clock_synced; }
bool clock_time_valid() { return _clock_epoch_valid(time(nullptr)); }
const char *clock_source_name() { return _clock_source_name(); }
// Seconds the last live fix moved the clock. The telemetry boot record may have
// been written before that fix, against the stale restored epoch; the sync line
// carries this value so the gap can be reconstructed: downtime + jumped.
long clock_last_sync_jump() { return clock_last_jump_s; }

bool alarm_is_ringing()
{
    return alarm_ringing;
}

bool alarm_is_enabled()
{
    return alarm_enabled;
}

void alarm_armed_time(uint8_t &hour, uint8_t &minute)
{
    hour = alarm_hour;
    minute = alarm_minute;
}

// The previous run died with the alarm ringing (a brownout or a power cut).
bool alarm_recovery_pending()
{
    return alarm_recover_ring;
}

bool alarm_guard_active()
{
    return (int32_t)(millis() - alarm_guard_until_ms) < 0;
}

// A low cell: keep the amplifier and I2S, drop the strip and the radio. The
// radio teardown itself is done by power_saving(), which can call the same
// keep_audio path without stopping the ring.
static void _alarm_audio_only_begin()
{
    if (alarm_audio_only)
        return;
    alarm_audio_only = true;
    lightshow_stop();
    majora.clear();
    majora.show();
    LOG("%s\n", "[ALARM] low cell — speakers only (LEDs and radio off)");
}

static void _alarm_start_playback(const String &source, bool repeat)
{
    // Standby may have dropped the CPU to 80 MHz. The decoder and I2S path run
    // at normal speed.
    setCpuFrequencyMhz(240);

    alarm_repeat_epoch = 0;    // this ring supersedes a pending one
    alarm_repeat_enabled = repeat; // Test finishes for good
    alarm_audio_only = false;
    adc_sample_battery();
    if (adcVoltage > 0 && adcVoltage < POWER_ALARM_ONLY_MV)
        _alarm_audio_only_begin();
    alarm_ringing = true;
    // Persist the ring for a reset recovery; Test is deliberately not durable.
    if (repeat)
        _alarm_store_ringing();
    pending_play_path = source;
    pending_play_at_ms = millis() + PENDING_PLAY_DELAY_MS;

    // _play_path() applies the alarm level when it builds the player; the music
    // level is never touched, so a silent queue still wakes the room.
    LOG("[ALARM] Ringing (volume %u%%%s): %s\n",
        (unsigned)alarm_volume_percent,
        alarm_audio_only ? ", speakers only" : "", source.c_str());
    {
        // vol/step/mv make a silent ring readable from the card alone: step 0 is
        // absolute silence (the library's Gain() multiplies by m_vol >> 6), and
        // _volume_step() also lands a 4% level on step 0. Numerics come before
        // `file` so a long basename cannot truncate a value out of the record.
        char kv[140];
        snprintf(kv, sizeof(kv), "ev=ring,hour=%u,minute=%u,vol=%u,step=%u,mv=%lu,audio_only=%d,file=%s",
                 (unsigned)alarm_hour, (unsigned)alarm_minute,
                 (unsigned)alarm_volume_percent, (unsigned)_volume_step(alarm_volume_percent),
                 (unsigned long)adcVoltage, alarm_audio_only ? 1 : 0,
                 _base_name(source).c_str());
        telemetry_event(TELEM_ALARM, kv);
    }
}

void alarm_poll(bool wifi_mode, bool force = false)
{
    if (!alarm_enabled)
        return;

    // Once a second is enough for a minute-resolution alarm; this runs from the
    // main loop, so localtime_r()/mktime() must not run on every pass.
    static uint32_t last_poll_ms = 0;
    uint32_t now_ms = millis();
    if (!force && now_ms - last_poll_ms < 1000)
        return;
    last_poll_ms = now_ms;

    if (alarm_ringing)
        return;

    // The previous run died mid-ring. Re-ring before any clock test: a brownout
    // may have re-based the RTC, and the wake-up must not wait for NTP.
    if (alarm_recover_ring)
    {
        if (!wifi_mode)
            return; // keep the flag for the next WiFi run
        alarm_recover_ring = false;
        String source;
        if (!_alarm_pick_source(source))
        {
            _alarm_store(); // clears the persisted ringing flag
            LOG("%s\n", "[ALARM] recovery ring skipped — no playable source");
            return;
        }
        LOG("[ALARM] recovery ring after reset: %s\n", source.c_str());
        _alarm_start_playback(source);
        return;
    }

    time_t now = time(nullptr);
    if (!_clock_epoch_valid(now))
        return;

    bool repeat = false;
    if (alarm_repeat_epoch != 0)
    {
        if ((uint32_t)now < alarm_repeat_epoch)
            return;
        repeat = true;
    }
    else
    {
        struct tm t;
        localtime_r(&now, &t);
        if (t.tm_hour != alarm_hour || t.tm_min != alarm_minute)
            return;
        if ((uint32_t)(now / 60) == alarm_last_minute)
            return;
    }

    if (!wifi_mode)
    {
        // The SD player cannot share I2S with the A2DP sink, so an alarm in
        // Bluetooth mode has no local audio path. Say it once per hour.
        alarm_repeat_epoch = 0; // a re-ring cannot wait for days in BT mode
        static uint32_t warned_hour = 0;
        uint32_t hour = (uint32_t)(now / 3600);
        if (warned_hour != hour)
        {
            warned_hour = hour;
            LOG("%s\n", "[ALARM] Due, but the board is in Bluetooth mode — "
                        "switch to Wi-Fi mode for the SD alarm");
        }
        return;
    }

    String source;
    if (!_alarm_pick_source(source))
    {
        // Mark the daily minute as handled so a missing card does not retry
        // once a second; a repeat has no minute to mark.
        if (!repeat)
        {
            alarm_last_minute = (uint32_t)(now / 60);
            _alarm_store();
        }
        alarm_repeat_epoch = 0;
        LOG("%s\n", "[ALARM] No playable file under /Echoes — alarm skipped");
        return;
    }

    if (!repeat)
    {
        // Keep the handled minute in RAM only. If the ring browns out before it
        // is dismissed/finished, NVS still holds the previous value and the boot
        // re-triggers the alarm instead of silently skipping it.
        alarm_last_minute = (uint32_t)(now / 60);
    }
    else
    {
        alarm_repeat_epoch = 0;
        LOG("%s\n", "[ALARM] Ignored alarm — ringing again");
    }
    _alarm_start_playback(source);
}

static void _alarm_finish(bool by_button, bool wifi_mode)
{
    if (!alarm_ringing && pending_play_path.length() == 0)
        return;

    const bool audio_only = alarm_audio_only;
    alarm_ringing = false;
    alarm_audio_only = false;
    alarm_recover_ring = false;
    pending_play_path = "";
    audio_stop_all();

    if (by_button)
    {
        alarm_repeat_epoch = 0;
        telemetry_event(TELEM_ALARM, "ev=dismiss");
        alarm_guard_until_ms = millis() + 2000;
        LOG("%s\n", "[ALARM] Stopped by button — ignoring events for 2 s");
    }
    else
    {
        // Nobody stopped it. Ring again in ten minutes instead of going quiet;
        // a 0 timeout means the clock went invalid or the alarm is off (Test).
        time_t now = time(nullptr);
        alarm_repeat_epoch = (alarm_enabled && alarm_repeat_enabled &&
                              _clock_epoch_valid(now))
                                 ? (uint32_t)now + ALARM_REPEAT_S
                                 : 0;
        char kv[64];
        snprintf(kv, sizeof(kv), "ev=finished,repeat_s=%lu",
                 alarm_repeat_epoch ? (unsigned long)ALARM_REPEAT_S : 0UL);
        telemetry_event(TELEM_ALARM, kv);
        LOG("[ALARM] Finished — %s\n",
            alarm_repeat_epoch ? "ignored, ringing again in 10 min"
                               : "re-enabling WiFi");
    }

    // The handled minute is persisted only after a clean end. A brownout before
    // this point leaves the previous value in NVS, so the next boot re-triggers
    // the alarm — the recovery the low-cell ring exists for.
    _alarm_store();

    if (wifi_mode && !audio_only)
        net_restore();
    else if (wifi_mode)
        LOG("%s\n", "[ALARM] radio stays off — low cell");
}

void alarm_exit(bool wifi_mode)
{
    _alarm_finish(true, wifi_mode);
}

// Returns true when the event belonged to the alarm and must not reach the
// normal gesture map.
bool alarm_handle_button(bool wifi_mode)
{
    if (alarm_guard_active())
    {
        LOG("%s\n", "[ALARM] Button event ignored (post-alarm guard)");
        return true;
    }
    if (alarm_ringing)
    {
        alarm_exit(wifi_mode);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

// mDNS has to be restarted when the active interface changes. It is started while
// the AP is the only address (192.168.4.1), before the station attempt; if it is
// left there, a LAN browser resolving echoes.local can get the AP identity or no
// answer at all even though 192.168.0.12 is reachable. The same applies in reverse
// when the station drops: the name must go back to the AP address.
static bool portal_mdns_up = false;

void portal_mdns_stop()
{
    if (!portal_mdns_up)
        return;
    MDNS.end();
    portal_mdns_up = false;
}

void portal_mdns_refresh()
{
    portal_mdns_stop();

    if (!MDNS.begin("echoes"))
    {
        LOG("%s\n", "[PORTAL] mDNS failed — use the IP address");
        return;
    }
    MDNS.addService("http", "tcp", 80);
    portal_mdns_up = true;

    const String ip = (WiFi.status() == WL_CONNECTED)
                          ? WiFi.localIP().toString()
                          : WiFi.softAPIP().toString();
    LOG("[PORTAL] mDNS ready: http://echoes.local (%s)\n", ip.c_str());
}

void start_wifi_portal()
{
    // NOTE: no player is created here. It used to be, purely so /api/status and the
    // volume slider had something to talk to, and it cost ~46 KB of DMA-capable
    // internal RAM to sit idle (measured: 105 KB free before it, 59 KB after, with
    // the radio already up). Playback goes through _play_standalone, which builds
    // its own player once the radio is down — so an idle one bought nothing and
    // left the whole portal on a 45 KB budget.
    //
    // Restore the saved volume here rather than in _ensure_player(): the player no
    // longer exists while the portal idles, but /api/status must still report the
    // stored level or the slider would snap back to 100% on every page load.
    player_volume = _volume_step(_load_volume_percent());
    _radio_load_favorites();

    // Routes are registered ONCE per boot. This function runs again on every radio
    // restore — standby wake, 4 s with the radios down, alarm finish — and
    // WebServer::on() APPENDS to its handler list rather than replacing, so
    // re-registering leaked a full set of ~45 handlers on each wake (bench
    // 2026-11-27: 89 KB free at boot, 77 KB after one wake cycle). close() only
    // closes the socket; it does not clear the list, and begin() re-listens.
    static bool routes_registered = false;
    if (!routes_registered)
    {
        routes_registered = true;
        portal_server.on("/", HTTP_GET, _portal_root);
        portal_server.on("/control", HTTP_GET, _portal_control);
        portal_server.on("/control/", HTTP_GET, _portal_control);
        // Browsers ask for this unprompted; without a handler every page load logs
        // "request handler not found" at [E] level.
        portal_server.on("/favicon.ico", HTTP_GET, []()
                         { portal_server.send(204); });
        portal_server.on("/api/status", HTTP_GET, _portal_status);
        portal_server.on("/api/info", HTTP_GET, _portal_info);
        portal_server.on("/api/firmware", HTTP_GET, _portal_firmware);
        portal_server.on("/api/firmware/apply", HTTP_POST, _portal_firmware_apply);
        portal_server.on("/api/firmware/force", HTTP_POST, _portal_firmware_force);
        portal_server.on("/api/files", HTTP_GET, _portal_files);
        portal_server.on("/api/play", HTTP_POST, _portal_play);
        portal_server.on("/api/play-last", HTTP_POST, _portal_play_last);
        portal_server.on("/api/stop", HTTP_POST, _portal_stop);
        portal_server.on("/api/pause", HTTP_POST, _portal_pause);
        portal_server.on("/api/next", HTTP_POST, _portal_next);
        portal_server.on("/api/prev", HTTP_POST, _portal_prev);
        portal_server.on("/api/volume", HTTP_POST, _portal_volume);
        portal_server.on("/api/leds", HTTP_POST, _portal_leds);
        portal_server.on("/api/leds/test", HTTP_POST, _portal_leds_test);
        portal_server.on("/api/leds/layout-test", HTTP_POST, _portal_led_layout_test);
        // Network card (docs/gesture-map-v3.md §6.6). The scan is a POST because it holds
        // the loop for a second or two and must never be triggered by a page load.
        portal_server.on("/api/net", HTTP_GET, _portal_net);
        portal_server.on("/api/net/radio", HTTP_POST, _portal_net_radio);
        portal_server.on("/api/net/slot", HTTP_POST, _portal_net_slot);
        portal_server.on("/api/net/forget", HTTP_POST, _portal_net_forget);
        portal_server.on("/api/net/connect", HTTP_POST, _portal_net_connect);
        portal_server.on("/api/net/ap", HTTP_POST, _portal_net_ap);
        portal_server.on("/api/net/scan", HTTP_POST, _portal_net_scan);
        // Mode and power: the console's half of the two service actions.
        portal_server.on("/api/mode", HTTP_POST, _portal_mode);
        portal_server.on("/api/power/sleep", HTTP_POST, _portal_power_sleep);
        portal_server.on("/api/power/off", HTTP_POST, _portal_power_off_latch);
        portal_server.on("/api/cue", HTTP_POST, _portal_cue);
        portal_server.on("/api/sounds", HTTP_GET, _portal_sounds);
        portal_server.on("/api/sounds", HTTP_POST, _portal_sounds_set);
        portal_server.on("/api/logs", HTTP_GET, _portal_logs);
        portal_server.on("/api/logs", HTTP_POST, _portal_logs);
        portal_server.on("/api/logs/erase", HTTP_POST, _portal_logs_erase);
        portal_server.on("/api/sdbench", HTTP_POST, _portal_sdbench);
        // Bench build: the card hides itself when /api/stress says enabled=false, so a
        // release image keeps the endpoints but never shows the panel.
        portal_server.on("/api/stress", HTTP_GET, _portal_stress);
        portal_server.on("/api/stress", HTTP_POST, _portal_stress);
        portal_server.on("/api/delete", HTTP_POST, _portal_delete);
        portal_server.on("/api/rmdir", HTTP_POST, _portal_rmdir);
        portal_server.on("/api/mkdir", HTTP_POST, _portal_mkdir);
        portal_server.on("/api/rename", HTTP_POST, _portal_rename);
        portal_server.on("/api/download", HTTP_GET, _portal_download);
        portal_server.on("/api/upload", HTTP_POST, _portal_upload_done, _portal_upload_handler);
        portal_server.on("/api/stage-firmware", HTTP_POST, _portal_stage_fw_done, _portal_stage_fw_handler);
        portal_server.on("/api/reboot", HTTP_POST, _portal_reboot);
        portal_server.on("/api/clock", HTTP_GET, _portal_clock);
        portal_server.on("/api/clock/sync", HTTP_POST, _portal_clock_sync);
        portal_server.on("/api/clock/set", HTTP_POST, _portal_clock_set);
        portal_server.on("/api/alarm", HTTP_POST, _portal_alarm);
        portal_server.on("/api/alarm/volume", HTTP_POST, _portal_alarm_volume);
        portal_server.on("/api/alarm/test", HTTP_POST, _portal_alarm_test);
        portal_server.on("/api/alarm/sources", HTTP_GET, _portal_alarm_sources);
        portal_server.on("/api/radio", HTTP_GET, _portal_radio);
        portal_server.on("/api/radio/play", HTTP_POST, _portal_radio_play);
        portal_server.on("/api/radio/pause", HTTP_POST, _portal_radio_pause);
        portal_server.on("/api/radio/stop", HTTP_POST, _portal_radio_stop);
        portal_server.on("/api/radio/favorite", HTTP_POST, _portal_radio_favorite);
    } // end: routes registered once per boot

    portal_server.begin();

    // Do NOT start mDNS here. In this core the ESPmDNS system-event hook is
    // commented out, so a responder started while only the AP exists never learns
    // about the station netif; echoes.local then answers with the AP identity or
    // not at all while 192.168.0.12 is reachable. _net_on_connected() starts it
    // once the station has an IP; an AP-only console uses the printed address.
    portal_mdns_stop();
    LOG("[PORTAL] started at http://%s/ (mDNS starts on STA association)\n",
        net_ip().c_str());

    // The LAN is the time source: without a station there is no NTP to ask, and the
    // clock card says so (manual clock, alarm still works from the card). With a
    // station the association path also calls this, which is what makes a late
    // association get a fix without restarting the portal.
    if (net_sta_up())
        clock_on_network_connected();

    // FTP server for power-user file management (serves the SD card).
    // Disabled by default: the portal covers file management, and FTP eats
    // heap + SD bandwidth that the audio path needs. Enable with
    // -DPORTAL_ENABLE_FTP=1 in platformio.ini build_flags.
#if PORTAL_ENABLE_FTP
    if (sdcard)
    {
        ftpSrv.begin("echoes", "termina");
        LOG("[FTP] started on port 21 — user: echoes, pass: termina\n");
    }
#endif
    portal_running = true;
    power_saving_note_network_up();
}

void handle_wifi_portal()
{
    // A brownout recovery with an alarm armed boots WiFi mode with the radio
    // never started; there is no listening socket to service.
    if (!portal_running)
        return;
    portal_server.handleClient();
#if PORTAL_ENABLE_FTP
    if (sdcard)
        ftpSrv.handleFTP();
#endif
}

// ---------------------------------------------------------------------------
// Standalone show — WiFi off (memory-test workaround)
// ---------------------------------------------------------------------------

// Audio + lightshow pump, independent of the portal/WiFi state. Called from
// the main loop so a show keeps running even after WiFi is torn down.
void run_audio_lightshow()
{
    // A queued POST /api/play is acted on here, outside the request handler, so
    // the Wi-Fi teardown happens after the HTTP reply has drained.
    _service_pending_play();
    // The same hand-over for POST /api/play-last's standalone-show branch.
    _service_pending_play_last();
    // A queued POST /api/radio/play, for the same reason — but this one keeps the
    // radio up, and the blocking TCP connect happens here rather than in lwIP's
    // request context.
    _service_pending_radio();

    if (player != nullptr)
    {
        // Keep the animation tap's view of the stream format current. The library
        // hook only receives the buffer and a frame count, so it cannot work out
        // how the samples are interleaved on its own.
        led_pcm_set_format(player->getChannels(), player->getBitsPerSample(),
                           player->getSampleRate());
        player->loop();
        // The decoder re-clocks I2S from the constructor's 16 kHz to the file's rate on
        // the first frame, and that happens AFTER _ensure_player() set the pins. Re-apply
        // the pins as soon as the real rate lands, and say whether the driver took it.
        // 2026-12-09: added for the silent post-sleep ring and it did not fix it — the
        // pins and the driver rate are both correct while that ring is silent. Kept as
        // one line of evidence, because a FAILED here would silence everything.
        if (player->getSampleRate() != pins_applied_rate)
        {
            pins_applied_rate = player->getSampleRate();
            const bool pins_ok = player->setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
            LOG("[AUDIO] pinout re-applied for %u Hz: %s, driver rate %u Hz\n",
                (unsigned)pins_applied_rate, pins_ok ? "ok" : "FAILED",
                (unsigned)i2s_get_clk(I2S_NUM_0));
        }
        if (player_eof)
        {
            player_eof = false;
            // The card is idle for this instant: the file was read to its end and
            // the next connecttoFS() has not run. This is the only chance a long
            // playback session gets to reach the log, so take the sample and flush
            // before the track advances.
            telemetry_note_track_end();
            // An alarm is one song: no next track, no loop. Finish here, which
            // stops the show, restores volume and re-enables WiFi.
            if (alarm_is_ringing())
                _alarm_finish(false, true);
            else
                _play_next();
        }
        // Drive the lightshow from the audio playhead
        if (is_lightshow_playing())
            lightshow_set_playhead_ms(_audio_position_ms());

        // Periodic audio-info probe — confirms the decoder configured the
        // I2S output (rate/channels/bits) and how much RAM is left.
        static uint32_t last_info = 0;
        if (millis() - last_info > 10000)
        {
            last_info = millis();
            // t = the decoder's own position in whole seconds; file = bytes read.
            // Both freeze if the decode/I2S pipeline stalls, whereas the lightshow
            // playhead keeps moving either way because it interpolates with millis().
            //
            // buf is the input-ring fill/total. For a NETWORK stream it is a jitter
            // buffer, so a value well below total is healthy and a value pinned at
            // total is the choppiness signal. For a LOCAL FILE it is the opposite:
            // processLocalFile() reads greedily, so a full ring only means the
            // reader is ahead and says nothing about playback. Do not read this
            // field as a symptom on the SD path — use drop= for that.
            const uint32_t in_filled = player->inBufferFilled();
            const uint32_t in_total = in_filled + player->inBufferFree() + 1;
            // kbps = the decoder's average bitrate, which is what the CPU has to
            // decode. A 320 kbps file costs several times a 128 kbps one, so this
            // is the first thing to check when only SOME tracks glitch. Falls back
            // to the current frame's bitrate before the average exists (the first
            // probe of a fresh track can land at 0).
            //
            // drop = sample frames the I2S port refused, cumulative for the current
            // player (it restarts at 0 when the player is rebuilt: stop, radio,
            // alarm). Read it as a DELTA between two lines: 0 over a 10 s window
            // means the wire never starved, so a glitch that is still audible came
            // from somewhere else. A burst (a few hundred) is one click — 48 frames
            // is 1 ms at 48 kHz.
            const uint32_t kbps = (player->getBitRate(true) ? player->getBitRate(true)
                                                           : player->getBitRate(false)) /
                                  1000;
            const uint32_t dropped = player->getDroppedFrames();
            // The rail belongs in this line. It is the only periodic sample that
            // keeps running while audio loads the board, and a brownout is read from
            // the last line printed: [ADC] is every 60 s and gated by a 40 mV
            // deadband, so on its own it can be minutes stale. Same single ADC path
            // the status card uses (readings.h).
            // defer = ordinary flushes the busy check swallowed, cumulative since
            // boot. It has to climb while a local track plays, or the deferral is
            // not engaging and every 5 s tick is writing to the card mid-decode.
            adc_sample_battery();
            // peak = written/decoded, both cleared by this read. `written` is the word
            // handed to i2s_write(), `decoded` the codec's own output (led_animations.h):
            // 0/0 no audio was decoded, 0/x the gain or the write path lost it, x/0 the
            // wire carried it and nobody heard it. `frames` says the write path ran and
            // `drop` says I2S took every frame — neither can answer "was it silent".
            uint16_t peak_out = 0, peak_dec = 0;
            led_pcm_peak_take(peak_out, peak_dec);
            LOG("[AUDIO] rate=%u ch=%u bits=%u running=%d t=%u s file=%u kbps=%u heap=%u KB buf=%u/%u vol=%u drop=%u frames=%u peak=%u/%u cpu=%u drv=%u defer=%u rail=%u mV\n",
                player->getSampleRate(),
                player->getChannels(),
                player->getBitsPerSample(),
                player->isRunning() ? 1 : 0,
                (unsigned)player->getAudioCurrentTime(),
                (unsigned)player->getFilePos(),
                (unsigned)kbps,
                (unsigned)(ESP.getFreeHeap() / 1024),
                (unsigned)in_filled, (unsigned)in_total,
                // The live level, not the one play_path() set a second earlier: a
                // ring that writes frames it never hears is a zeroed m_vol until
                // this line says otherwise.
                (unsigned)player->getVolume(),
                (unsigned)dropped,
                (unsigned)player->getFramesWritten(),
                (unsigned)peak_out, (unsigned)peak_dec,
                (unsigned)getCpuFrequencyMhz(),
                // The driver's own idea of the rate. i2s_get_clk() is declared `float`
                // and returns the configured sample rate in Hz — not a clock — so it
                // can only disagree with `rate=` (a set_clk that did not take), never
                // judge the bit clock. The `frames` delta is what judges that.
                (unsigned)i2s_get_clk(I2S_NUM_0),
                (unsigned)telemetry_deferred_count(),
                (unsigned)adcVoltage);

            // The same figures on the card, once per track: the line above is
            // serial-only, so "played to eof and was never audible" left nothing
            // behind to compare. `vol` is the step the amplifier is really getting
            // (0 = silence), `drop` the frames I2S refused, `t` the decoder's own
            // playhead. Flushed at the next free window, since the busy check
            // defers writes while the decoder owns the card.
            if (!player_state_logged)
            {
                player_state_logged = true;
                char kv[140];
                snprintf(kv, sizeof(kv),
                         "ev=state,running=%d,rate=%u,ch=%u,bits=%u,vol=%u,drop=%u,frames=%u,t=%u,rail=%u,file=%s",
                         player->isRunning() ? 1 : 0,
                         (unsigned)player->getSampleRate(),
                         (unsigned)player->getChannels(),
                         (unsigned)player->getBitsPerSample(),
                         (unsigned)player->getVolume(),
                         (unsigned)dropped,
                         (unsigned)player->getFramesWritten(),
                         (unsigned)player->getAudioCurrentTime(),
                         (unsigned)adcVoltage,
                         current_track.length() ? _base_name(current_track).c_str() : "-");
                telemetry_event(TELEM_AUDIO, kv);
            }
        }
    }
    // After player->loop(): detects a stream that never produced audio, or one
    // that ended, and releases the decoder so the portal gets its heap back.
    _radio_poll();
    // A low-cell alarm is speakers only: the strip stays dark for the whole ring.
    if (!alarm_audio_only)
        run_lightshow();

    // Generated animations. They yield to an authored show (checked inside) and
    // detect audio from the PCM tap rather than from the player object, so this
    // needs no SD/Bluetooth split — in Bluetooth mode the A2DP stream reader is
    // filling the same ring buffer.
    if (!alarm_audio_only)
        run_led_animation();
}

// Frees the WiFi stack's heap so the audio path can allocate what it needs.
// This is the single radio teardown: standby, the off state, the low-rail guard and
// a standalone show all come through here. The network state machine has to be told,
// or it would still believe its AP is running and never start another attempt.
void wifi_disable_for_show(bool keep_audio = false)
{
    LOG("[MEM] Free heap before WiFi off: %u KB\n",
        (unsigned)(ESP.getFreeHeap() / 1024));
    // OTA's UDP socket lives on the netif that is about to disappear. Close it
    // first — handle() would otherwise poll a socket with no TCP/IP stack
    // behind it, which is the "Invalid mbox" assert all over again.
    stop_OTA();
    portal_server.close();
    portal_running = false;
    portal_mdns_stop();

    // The console going away is a real event; without it the log only ever shows
    // WIFI ev=up. Sample RSSI before the stack goes; skip a radio already down.
    if (WiFi.status() == WL_CONNECTED || net_ap_up())
    {
        char kv[64];
        unsigned long up_s = wifi_up_ms ? (millis() - wifi_up_ms) / 1000UL : 0;
        snprintf(kv, sizeof(kv), "ev=down,rssi_last=%d,up_s=%lu",
                 (int)WiFi.RSSI(), up_s);
        telemetry_event(TELEM_WIFI, kv);
    }

    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    net_note_down();

    // The 300 ms settle would underrun the 85 ms I2S DMA. When a local track is
    // running, keep calling the decoder instead; the radio is already gone.
    if (keep_audio && player != nullptr)
    {
        for (uint8_t i = 0; i < 15; i++)
        {
            player->loop();
            delay(20);
        }
    }
    else
    {
        delay(300);
    }
    LOG("[MEM] Free heap after WiFi off: %u KB\n",
        (unsigned)(ESP.getFreeHeap() / 1024));
}

// ---------------------------------------------------------------------------
// Transport commands for the button map
// ---------------------------------------------------------------------------
//
// Pause and resume are EXPLICIT here because the wall map needs "pause, never
// resume" (a hold) and "resume, never pause" (a click on a paused source). The
// old audio_toggle_pause() could not express either, and it also refused to
// resume while WiFi was up — a rule that no longer holds now that a standalone
// show keeps the radio up when the heap allows it (_play_standalone's keep_wifi).
// The console's own /api/pause still uses the toggle path; that is a user
// asking for "the other state", which is a different intent.

// Pauses the live source. Returns false when nothing was paused — including when
// it is already paused, so the caller can stay silent (the map's "hold never
// resumes" rule, applied to the no-op case).
bool audio_pause_now()
{
    if (radio_active)
        return _radio_pause();
    if (player == nullptr || portal_paused || !player->isRunning())
        return false;
    _audio_pause(); // logs, with the resume byte
    return true;
}

// Resumes the paused live source. Returns false when nothing was resumed.
bool audio_resume_now()
{
    if (radio_active)
        return _radio_resume();
    if (player == nullptr || !portal_paused)
        return false;
    _audio_resume(); // logs
    return true;
}

// ---------------------------------------------------------------------------
// Control facade — the small surface the button UI (services/controls.h) drives.
//
// Everything here is about the LOCAL SD PLAYER only. Mode-specific branching
// (Bluetooth AVRCP vs this player) belongs in controls.h, because this header is
// compiled before mode_manager.h and cannot see `active_mode`.
// ---------------------------------------------------------------------------

// True once a track is loaded in the local player (playing or paused). False in
// Bluetooth mode, and false in WiFi mode while the portal idles with no track.
// A live stream counts as loaded even though it has no SD path: otherwise the
// button layer would treat a radio session as idle and start a random show.
bool audio_has_track()
{
    return player != nullptr && (current_track.length() > 0 || radio_active);
}

// True while a live stream owns the decoder (playing or paused). The button map
// branches on this: a radio "next" is a favourite advance, an SD "next" is the
// playlist (docs/gesture-map-v3.md §4.1).
bool audio_is_radio()
{
    return radio_active;
}

// True while the decoder is actually producing audio (not paused, not stopped).
bool audio_is_playing()
{
    return player != nullptr && player->isRunning();
}

// True while a track is loaded and explicitly paused. A player that exists but
// has stopped (e.g. a finished track, or the portal's Stop) is not paused; the
// standby monitor may release it.
bool audio_is_paused()
{
    return player != nullptr && portal_paused;
}

uint8_t audio_volume_percent()
{
    return _volume_percent();
}

// The persisted percent from NVS (also seeds _save_volume's redundant-write guard).
uint8_t audio_load_volume_percent()
{
    return _load_volume_percent();
}

// Sets and persists the local player volume (percent, 0..100). Safe with no
// player: the value is stored and _ensure_player() picks it up on the next play.
// persist=false is for the middle of a ramp — see _set_volume_percent.
void audio_set_volume_percent(uint8_t percent, bool persist = true)
{
    _set_volume_percent(percent, persist);
}

void audio_next_track()
{
    if (radio_active)
    {
        LOG("%s\n", "[CTRL] next: a live stream has no next track");
        return;
    }
    if (playlist.empty())
    {
        LOG("%s\n", "[CTRL] next: no playlist loaded");
        return;
    }
    _play_next();
}

void audio_prev_track()
{
    if (radio_active)
    {
        LOG("%s\n", "[CTRL] previous: a live stream has no previous track");
        return;
    }
    if (playlist.empty())
    {
        LOG("%s\n", "[CTRL] previous: no playlist loaded");
        return;
    }
    _play_prev();
}

// Starts the current track again from the top (a re-connect, which is the only
// restart the decoder handles cleanly — setFilePos(0) leaves the stream choppy).
void audio_restart_track()
{
    if (radio_active)
    {
        // Same idea for a stream: reconnect, do not seek. Queued so the button
        // handler never blocks on a TCP connect. This is a user-requested
        // restart, so it gets a fresh stall budget just like console Play.
        radio_stall_retries = 0;
        radio_pending = true;
        radio_pending_url = radio_url;
        radio_pending_at_ms = millis() + RADIO_PENDING_DELAY_MS;
        LOG("%s\n", "[CTRL] radio: reconnect queued");
        return;
    }
    if (player == nullptr || playlist.empty())
    {
        LOG("%s\n", "[CTRL] restart: no playlist loaded");
        return;
    }
    _play_index((int)playlist_index);
}

// Tears the MP3 player down completely and hands its internal RAM back.
//
// This is the only thing that releases the decoder's footprint — ~35 KB measured
// (16 x 512-frame I2S DMA buffers + the decoder state). Pausing is not enough:
// pauseResume() just stops feeding samples and keeps every buffer. Audio's
// destructor is what frees them (Audio.cpp:301-317: i2s_driver_uninstall() and
// MP3Decoder_FreeBuffers()).
//
// Needed because the radio and the decoder cannot both fit: on Echoes V1 the
// portal + WiFi leave ~44 KB, and a WiFi off/on cycle is worth ~45 KB. Bringing
// WiFi back with the player still alive left 6 KB free, at which point lwIP
// could not allocate ("No more processes") and newlib could not create a stream
// lock — abort() inside the mDNS task, then a reboot.
static void _release_audio()
{
    // Stop the show even when the player is already gone: the alarm exits
    // through this path, and a half-torn-down lightshow must not keep drawing.
    lightshow_stop();
    // Audio is over, so drop the analysis history too: otherwise the PCM ring
    // keeps the last block and the [ENV] line reports a stale level forever.
    led_pcm_reset();
    player_eof = false;
    portal_paused = false;
    // Every teardown path lands here — playlist replaced, the standby monitor
    // releasing a stopped player, the alarm exit, a switch to radio — so the stop
    // belongs here and not in each caller. Without it a session can play a track
    // and end with no terminal event at all (2026-12-02: start 19:03:54, SLEEP
    // 19:04:18, nothing in between). The card is free at this point: the decoder
    // is about to be deleted.
    if (current_track.length() > 0)
    {
        _telem_media(TELEM_AUDIO, "stop", current_track);
        telemetry_note_track_end();
    }
    current_track = "";
    playlist.clear();
    radio_active = false;
    radio_paused = false;
    radio_starting = false;
    radio_eof_seen = false;
    radio_running_seen = false;
    // The playhead belongs to the player that is about to be deleted; a new
    // stream starts its own. radio_stall_retries is deliberately NOT reset here:
    // the stall path calls this function and counts the reopen after it.
    radio_playhead_s = 0;
    radio_playhead_ms = 0;

    if (player == nullptr)
        return;

    uint32_t before_kb = ESP.getFreeHeap() / 1024;

    delete player; // ~Audio(): frees the I2S DMA buffers and the decoder
    player = nullptr;

    delay(50); // let the I2S/decoder teardown settle before the radio comes back

    LOG("[MEM] Audio path released: %u KB -> %u KB free\n",
        (unsigned)before_kb, (unsigned)(ESP.getFreeHeap() / 1024));
}

// Public "stop everything now" for the alarm exit. _release_audio() is static
// and also used by the radio re-enable path; this is the intentional name for a
// gesture that must leave no audio running.
void audio_stop_all()
{
    // _release_audio() writes the stop and flushes the sample; a second event here
    // would double it.
    _release_audio();
}

// ---------------------------------------------------------------------------
// Standalone playback — the only playback path that works without PSRAM
// ---------------------------------------------------------------------------

// Keep-Wi-Fi thresholds for standalone (SD) playback.
//
// With the vendored 8x512 DMA the player is ~30 KB, the MP3 decoder ~23 KB, the
// input ring 4.8 KB and a .echoes show 1.5 KB (28 LEDs) to 10.4 KB (200). That
// fits with the portal up on a 28-LED mask, which is why the old unconditional
// teardown is now a decision. What a long strip adds is its RMT encoding buffer
// (~96 B per LED, 13.8 KB at 144), which is already committed by the time Play is
// pressed — so the free-heap figure below is the honest one and there is no
// separate strip-length gate.
//
// There used to be a third, `SD_KEEP_WIFI_MAX_LEDS 56`: above 56 LEDs the radio
// was dropped during playback regardless of heap. It went on 2026-12-02 because it
// took the console away on a 144-LED strip that had 123 KB free, and the owner's
// rule is that losing the console is worse than losing frame rate — the frame rate
// already falls with the strip (lightshow.h). Both raw thresholds stay overridable
// for a bench build; nothing else decides this.
#ifndef SD_KEEP_WIFI_AUDIO_KB
#define SD_KEEP_WIFI_AUDIO_KB 70 // pre-player free, no show attached
#endif
#ifndef SD_KEEP_WIFI_SHOW_KB
#define SD_KEEP_WIFI_SHOW_KB 85 // pre-player free, .echoes show attached
#endif

// Plays *path*, optionally attaching a specific lightshow.
//
// The radio (if one was live) is stopped first: a stream owns the decoder. What
// changed with the DMA patch is that the SD path no longer needs the Wi-Fi stack
// gone — with the player rebuilt against the current heap, a 28-LED show fits
// alongside the portal. Keeping Wi-Fi up means the console stays reachable
// during playback; dropping it is still the fallback for long strips and tight
// heaps, and still hands ~40 KB back.
static bool _play_standalone(const String &path, const char *show_path)
{
    LOG("[PLAY] Standalone: %s\n", path.c_str());

    if (radio_active || radio_starting || radio_pending)
        _radio_stop(false); // frees the stream player

    // Release before measuring: dropping a paused player first is what makes the
    // free figure below the one the rebuild will actually see.
    _release_audio();

    const bool explicit_show = (show_path != nullptr && show_path[0] != '\0');

    // _play_path() always calls _sync_lightshow(), so a sibling .echoes is attached
    // even when no show path was passed — which is how the alarm and the portal's
    // Play button call this (show_path == nullptr). Gating on the audio-only figure
    // (70 KB) while a show then runs is what left 12 KB free on the bench
    // (2026-11-27 15:13, alarm playback). Ask the same lookup _sync_lightshow uses:
    // if a show exists, the show figure is the one that applies.
    const bool show_expected = explicit_show || _find_lightshow_for(path).length() > 0;

    const uint32_t free_kb = ESP.getFreeHeap() / 1024;
    const uint32_t need_kb = show_expected ? SD_KEEP_WIFI_SHOW_KB : SD_KEEP_WIFI_AUDIO_KB;
    // Heap only. The strip length used to be a second gate (SD_KEEP_WIFI_MAX_LEDS,
    // 56), and on 2026-12-02 it dropped the console on a 144-LED strip at 123 KB
    // free — the heap rule alone would have kept the radio up. Owner's rule the same
    // day: losing the console is worse than losing frame rate, and the frame rate
    // already falls with the strip (lightshow.h), so the strip length is the wrong
    // thing to gate on. What actually consumes the heap at a long strip is the RMT
    // encoding buffer (~96 B per LED), and by the time Play is pressed the strip has
    // already drawn frames at that length, so `free_kb` excludes it — the figure
    // below is the one the player will really see.
    const bool keep_wifi = (free_kb >= need_kb);
    bool wifi_dropped = false;

    if (keep_wifi)
    {
        LOG("[PLAY] Wi-Fi %s: free %u KB (need %u, %s), %u LEDs\n",
            (WiFi.status() == WL_CONNECTED) ? "stays up" : "already off",
            (unsigned)free_kb, (unsigned)need_kb,
            show_expected ? "show" : "audio only", (unsigned)majora_led_count);
    }
    else
    {
        LOG("[PLAY] Wi-Fi off: free %u KB (need %u, %s), %u LEDs\n",
            (unsigned)free_kb, (unsigned)need_kb,
            show_expected ? "show" : "audio only", (unsigned)majora_led_count);
        const bool had_radio = net_sta_up() || net_ap_up();
        wifi_disable_for_show();
        wifi_dropped = had_radio;
    }

    // A ring that starts on a timer wake has been silent on this board while every
    // other path plays (2026-12-09). Priming the output stage with
    // cue_play_now(CUE_CONFIRM) here was tried and logged `4 224 frames on the wire`
    // with the ring still silent, so the amplifier is not waiting for a peripheral it
    // never got; see docs/power-saving.md §5 before adding a second workaround of that
    // shape. What the log does show is the wire carrying audio: peak, frames, drop.
    _ensure_player();
    if (player == nullptr)
    {
        LOG("%s\n", "[PLAY] could not allocate the audio player");
        if (wifi_dropped)
            net_restore();
        return false;
    }

    // Remembered for the idle click (docs/gesture-map-v3.md §4.3). The alarm is
    // deliberately excluded: a 07:00 ring must not overwrite the source the user
    // chose last night. Written BEFORE playback starts — NVS is flash, and a write
    // while the decoder owns I2S is a dropout for nothing. Written only when it
    // changes, so repeats cost no flash. A path that is not on the card is not
    // remembered, or the next idle click would chase a file that never existed.
    if (!alarm_is_ringing() && SD_MMC.exists(path.c_str()))
        _save_last_source("show", path);

    if (!_play_path(path))
    {
        if (wifi_dropped)
            net_restore();
        return false;
    }

    if (explicit_show && !is_lightshow_playing())
    {
        if (load_lightshow(show_path))
            lightshow_play();
        else
            LOG("%s\n", "[SHOW] Lightshow load failed");
    }
    // Accepted, not necessarily decoding yet: connecttoFS() succeeds before the
    // decoder reports isRunning(). Callers use this to decide a fallback, and a
    // one-second lag must not make them replace the user's track with a show.
    return true;
}

// Starts the remembered SD source — the exact file last played, or the first
// playable file in the remembered folder when only the folder survived. Returns
// false when there is nothing usable, so the caller can fall back to its own
// default instead of pretending something started.
bool audio_play_last_sd()
{
    // Do not gate on audio_last_sd_available(): it opens the card, and a
    // transient busy SD (a flush, a track change) would look like "gone" and
    // replace the remembered source with the show fallback. Try the path; the
    // open/folder fallback below is the real availability test.
    if (!sdcard || _last_sd_path.length() == 0)
        return false;

    String path = _last_sd_path;
    File f = SD_MMC.open(path.c_str());
    const bool had_file = (bool)f;
    bool is_dir = (had_file && f.isDirectory());
    if (!had_file)
    {
        // The file is gone; the folder it lived in is the fallback.
        path = _parent_path(path);
        File d = SD_MMC.open(path.c_str());
        is_dir = (d && d.isDirectory());
        if (d)
            d.close();
    }
    if (f)
        f.close();

    if (!is_dir && !had_file)
        return false; // neither the file nor its folder is openable

    const String audio = is_dir ? _first_playable_in(path) : path;
    if (audio.length() == 0)
        return false;

    LOG("[CTRL] resuming last SD source: %s\n", audio.c_str());
    return _play_standalone(audio, nullptr);
}

// Runs a queued POST /api/play once its HTTP reply has had time to drain.
// Called from the main loop, so the teardown never happens inside a request.
static void _service_pending_play()
{
    if (pending_play_path.length() == 0)
        return;
    if ((int32_t)(millis() - pending_play_at_ms) < 0)
        return; // still letting the reply reach the browser

    String path = pending_play_path;
    pending_play_path = "";
    if (!_play_standalone(path, nullptr))
    {
        LOG("[PLAY] queued playback failed: %s\n", path.c_str());
        if (alarm_ringing)
            _alarm_finish(false, true);
    }
}

// Runs a queued POST /api/play-last for the SD branch once its HTTP reply has
// had time to drain. The radio branch is queued through radio_pending instead.
static void _service_pending_play_last()
{
    if (!pending_play_last)
        return;
    if ((int32_t)(millis() - pending_play_last_at_ms) < 0)
        return; // still letting the reply reach the browser

    pending_play_last = false;
    if (!audio_play_last_sd())
        LOG("%s\n", "[PORTAL] last SD source disappeared before it could start");
}

// Re-enables WiFi + the portal after a standalone show, so uploads resume
// without rebooting.
//
// The blocking waiter that used to live here (WiFi.begin() then 40 × 250 ms) is
// gone: net_restore() in services/net_manager.h brings the AP up immediately and
// lets the station attempt run from loop(). Only call it in WiFi mode — in
// Bluetooth mode the radio belongs to the A2DP stack (the callers guard it).

// Long-press trigger: picks a random Lightshows project, tears WiFi down and
// plays its audio with the synced lightshow — all from the SD card.
void trigger_standalone_show()
{
    if (!sdcard)
    {
        LOG("%s\n", "[SHOW] No SD card");
        return;
    }

    // 1) Collect Lightshow project folders
    std::vector<String> projects;
    File root = SD_MMC.open("/Echoes/Lightshows");
    if (root && root.isDirectory())
    {
        File d = root.openNextFile();
        while (d)
        {
            if (d.isDirectory())
                projects.push_back(String(d.path()));
            d = root.openNextFile();
        }
        root.close();
    }
    if (projects.empty())
    {
        LOG("%s\n", "[SHOW] No projects in /Echoes/Lightshows");
        return;
    }
    String dir = projects[esp_random() % projects.size()];

    // 2) Pick the project's audio and .echoes
    String audio = "", show = "";
    File pf = SD_MMC.open(dir.c_str());
    if (pf && pf.isDirectory())
    {
        File f = pf.openNextFile();
        while (f)
        {
            String name = _base_name(f.name());
            if (!f.isDirectory())
            {
                if (_is_playable(name) && audio.length() == 0)
                    audio = String(f.path());
                else if (_is_lightshow(name) && show.length() == 0)
                    show = String(f.path());
            }
            f = pf.openNextFile();
        }
        pf.close();
    }
    if (audio.length() == 0 || show.length() == 0)
    {
        LOG("[SHOW] Project %s needs an audio file and a .echoes\n",
            dir.c_str());
        return;
    }

    // 3) Free RAM, rebuild the player against the whole heap, then play the audio
    //    with its lightshow (SD only). Same path the portal's Play button uses.
    LOG("[SHOW] Standalone: %s  +  %s\n", audio.c_str(), show.c_str());
    _play_standalone(audio, show.c_str());
}

#endif // WIFI_PORTAL_H
