#if !defined(SERVICE_TELEMETRY_API)
#define SERVICE_TELEMETRY_API

//? ------------------------------------------------------------------------------------------
//*! Telemetry API — the opt-in event log on the SD card (`/Echoes/logs`).
//*!
//*  Split from the implementation on purpose, the same way audio_cues_api.h is
//*  split from audio_cues.h: the function definitions live in
//*  services/telemetry.h, which is included AFTER power_saving.h (it needs
//*  audio_is_playing() / is_lightshow_playing()), while main.cpp and the web
//*  portal call into it from earlier in the file. Declarations here, code there.
//*!
//*  The API is deliberately narrow:
//*    - the lifecycle calls (capture → begin → poll) are made by main.cpp;
//*    - telemetry_event() is the one producer entry point, and it takes an
//*      already-formatted `key=value,key=value` string. Formatting stays at the
//*      call site so every event's fields are visible where it is raised.
//*    - the console calls set_enabled(), status_json() and erase_all().
//*!
//*  Phase 2 emits BOOT, PREV_BOOT, TIME, ENABLED, DISABLED, LOGS and SD. The
//*  remaining enum values are reserved for phase 3 (power, voltage, WiFi, ...);
//*  the number is internal only — the file always carries the token.
//? ------------------------------------------------------------------------------------------

#include "shared/dependencies.h"

// Compile-time kill switch for a release image that must not carry the feature.
#ifndef ECHOES_TELEMETRY
#define ECHOES_TELEMETRY 1
#endif

enum TelemetryEvent : uint8_t
{
    TELEM_BOOT = 0,   // once per boot, after the first valid time (or undated)
    TELEM_PREV_BOOT,  // reserved: folded into BOOT as prev=/downtime=
    TELEM_TIME,       // first valid time / first live NTP fix
    TELEM_ENABLED,    // toggle on
    TELEM_DISABLED,   // toggle off
    TELEM_DROP,       // queue overflow while writes were deferred
    TELEM_LOGS,       // budget notice, erase
    TELEM_SD,         // card state at boot, write failures, on-demand throughput
    // Phase 3+ producers. Declared now so later phases do not renumber.
    TELEM_MODE,
    TELEM_IDLE,
    TELEM_SLEEP,
    TELEM_WAKE,
    TELEM_VOLT,
    TELEM_WIFI,
    TELEM_FW,
    TELEM_HEAP,
    TELEM_ENV,
    TELEM_AUDIO,
    TELEM_ALARM,
    TELEM_RADIO,
    TELEM_PANIC,
    TELEM_WDT,
    TELEM_CRASHLOOP,
    TELEM_NTP,
    TELEM_STRESS, // one power-bench summary line per run (bench build only)
    TELEM_COUNT
};

#if ECHOES_TELEMETRY

// Called first in setup(), before the clock and the SD card exist: records the
// reset reason, the boot counter and the persisted enable flag.
void telemetry_boot_capture();

// Called after setup_SDCARD(): fixes the "time at boot" fact, creates the log
// directory and measures the current footprint when logging is enabled.
void telemetry_begin();

// Called from loop() after clock_poll(): emits BOOT/TIME once and flushes.
void telemetry_poll();

bool telemetry_is_enabled();
void telemetry_set_enabled(bool on);

// Producer entry point. `kv` is "key=value,key=value" with no commas in values.
void telemetry_event(uint8_t kind, const char *kv);

// Forces whatever is queued onto the card immediately. Used before states the
// board cannot come back from: mode switch, firmware update, light sleep.
void telemetry_flush_now();

// Post-light-sleep: re-probes the card, records WAKE with cause/slept_s/cycles/sd
// and flushes. `slept_s` is 0 when the duration could not be measured; `cycles`
// is how many 10 s sleep cycles the record aggregates (1 for a button or alarm
// wake, which is reported at once, with cause=alarm when it started a ring).
void telemetry_note_wake(uint32_t slept_s, const char *cause, uint32_t cycles);

// One battery sample recorded NOW, as a VOLT event (mv + pct + soc). Shared by the
// 2-minute poll and by the off-state monitor, which wakes once an hour while the
// main loop is not running and has to make its own record. `resting` marks the
// sample the gauge can trust: radios down and the player released.
void telemetry_note_volt(bool resting = false);

// One battery sample plus a forced flush, at a track boundary. The only moment in
// a playback session where the SD bus is free, and therefore the only way a long
// session reaches the card at all: an ordinary flush is deferred while the
// decoder owns the bus.
void telemetry_note_track_end();

// Called after EVERY light-sleep cycle, not just the aggregated WAKE. Resets the
// loop-stall baseline without writing a record: telemetry_note_wake() only
// reports once per outer window (POWER_WAKE_LOG_CYCLES), but each 10 s cycle
// still leaves a millis() gap that the stall detector would otherwise log as a
// WDT event — 2,823 false records in one 8 h standby, one every 10 s.
void telemetry_note_sleep_gap();

// How many ordinary (non-forced) flushes were skipped because the card was busy.
// A counter that climbs during local playback is the evidence that the deferral
// is actually engaging, rather than the write path being unguarded.
uint32_t telemetry_deferred_count();

// Console: JSON summary and a full erase (returns bytes freed).
String telemetry_status_json();
uint32_t telemetry_erase_all();

#else // !ECHOES_TELEMETRY

inline void telemetry_boot_capture() {}
inline void telemetry_begin() {}
inline void telemetry_poll() {}
inline bool telemetry_is_enabled() { return false; }
inline void telemetry_set_enabled(bool) {}
inline void telemetry_event(uint8_t, const char *) {}
inline void telemetry_flush_now() {}
inline void telemetry_note_wake(uint32_t, const char *, uint32_t) {}
inline void telemetry_note_volt(bool = false) {}
inline void telemetry_note_track_end() {}
inline void telemetry_note_sleep_gap() {}
inline uint32_t telemetry_deferred_count() { return 0; }
inline String telemetry_status_json() { return String("{\"enabled\":false,\"files\":0,\"bytes\":0,\"kb\":0,\"oldest\":\"\",\"free_kb\":0}"); }
inline uint32_t telemetry_erase_all() { return 0; }

#endif // ECHOES_TELEMETRY

#endif // SERVICE_TELEMETRY_API
