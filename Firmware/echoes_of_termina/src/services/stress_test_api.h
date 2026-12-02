#if !defined(SERVICE_STRESS_TEST_API)
#define SERVICE_STRESS_TEST_API

//? ------------------------------------------------------------------------------------------
//*! Power stress test — the interface, on its own.
//*!
//*!  This header keeps the types and entry points separate from the implementation, which
//*!  needs readings.h, controls.h, buttons.h and telemetry.h and is included at the end
//*!  of shared/dependencies.h. services/wifi_portal.h offers the card and calls
//*!  stress_test_request(); main.cpp calls the loop/boot hooks.
//*!
//*!  What the test is: two loads, one at a time, with the radio dropped for the run.
//*!      LIGHTS  the mask at the device's LED count, brightness 0..255, no audio
//*      AUDIO   2 x 4 ohm, a fixed 100 or 1000 Hz tone, amplitude 0..100 %, no lights
//*!
//*!  It senses V_REG only (IO36, /4), with no board modification. The 3V3 rail, the LDO
//*!  and the load-side trace drops are not visible; see docs/power-characterisation-v1-plan.md.
//*!
//*!  A run is a blocking sequence: the console POST replies, then the run drops WiFi,
//*!  blanks the load, waits for the unplug window, ramps, stores the result, writes the
//*!  SD report and the daily STRESS line, and finally reconnects WiFi. The page polls
//*!  after the reconnect. It is compiled only with -DSTRESS_TEST=1 (the
//*!  echoes-v1-bench env); a release build gets the stubs below and no card.
//? ------------------------------------------------------------------------------------------

#include <stdint.h>

#ifndef STRESS_TEST
#define STRESS_TEST 0
#endif

// One NVS blob holds the whole curve, so the limit is the ramp length:
// lights 0..255 in +5 steps = 51, plus the static and probe rows; audio 0..100 in
// +5 steps = 20, plus one. 64 leaves headroom for a finer step later.
#define STRESS_MAX_STEPS 64
#define STRESS_VERSION 3

#define STRESS_TONE_DEFAULT_HZ 1000
#define STRESS_TONE_LOW_HZ 100
#define STRESS_TONE_HIGH_HZ 1000
#define STRESS_STEP_FAST_MS 500
#define STRESS_STEP_PRECISE_MS 2000
#define STRESS_STEP_LEVEL_MIN 5
#define STRESS_STEP_LEVEL_MAX 25
#define STRESS_STEP_LEVEL_DEFAULT 5
#define STRESS_FLOOR_MS 500
#define STRESS_FLOOR_DEFAULT_MV 3300
#define STRESS_FLOOR_MIN_MV 3000
#define STRESS_FLOOR_MAX_MV 3800
#define STRESS_UNPLUG_MS 5000
#define STRESS_TIMEOUT_MS 180000UL
// No pre-probe. A fixed load before the ramp can only brown the board out before the
// measurement starts, and once the ramp runs its V_REG/model-current curve is a
// better resistance estimate than any single probe point (Tools/Bench/stress_report.py
// fits it as R_fit). The static V_off is still taken, for sag.
#define STRESS_LED_MA 60 // WS2812 white, 5 V; an upper-bound model, never a measurement

enum StressMode : uint8_t
{
    STRESS_MODE_LIGHTS = 0,
    STRESS_MODE_AUDIO = 1,
    STRESS_MODE_BOTH = 2 // lights + audio together, the maximum-stress row
};

enum StressStepPhase : uint8_t
{
    STRESS_PHASE_STATIC = 1,
    STRESS_PHASE_RAMP = 2
};

enum StressResultCode : uint8_t
{
    STRESS_RESULT_NONE = 0,
    STRESS_RESULT_MAX,
    STRESS_RESULT_FLOOR,
    STRESS_RESULT_ABORT,
    STRESS_RESULT_TIMEOUT
};

enum StressEndCode : uint8_t
{
    STRESS_END_NORMAL = 0,
    STRESS_END_BOD,        // ESP_RST_BROWNOUT, only trustworthy on USB
    STRESS_END_LATCH_OFF,  // battery: the reset released the power latch
    STRESS_END_INTERRUPTED,// panic/WDT or a cable pull
    STRESS_END_DEAD        // never booted; operator note, not firmware
};

enum StressSupply : uint8_t
{
    STRESS_SUPPLY_AUTO = 0,
    STRESS_SUPPLY_USB = 1,
    STRESS_SUPPLY_BATTERY = 2
};

// One applied step. `v_reg` is the sustained minimum measured while it was applied; it
// is filled in after the step and therefore persisted by the NEXT step's write (the
// failing step's own minimum is the one value a brownout loses).
struct StressStep
{
    uint8_t phase;
    uint8_t level; // brightness 0..255, or amplitude 0..100
    uint16_t v_reg;
    uint16_t est_ma;
};

// The in-flight record: header + the curve. Rewritten before every step.
struct StressLog
{
    uint8_t version;
    uint8_t mode;
    uint8_t supply; // actual, not the request
    uint8_t leds;
    uint8_t step_level; // 5 or 25
    uint16_t tone_hz;
    uint16_t step_ms;
    uint16_t floor_mv;
    uint16_t v_off;
    uint16_t count;
    StressStep steps[STRESS_MAX_STEPS];
};

// What the console card reads and the SD report keeps.
struct StressResult
{
    uint8_t version;
    uint8_t mode;
    uint8_t supply;
    uint8_t leds;
    uint8_t step_level;
    uint16_t tone_hz;
    uint16_t v_off;
    uint16_t v_min;
    uint16_t sag;
    uint16_t steps;
    uint8_t last;   // final brightness / amplitude
    uint8_t result; // StressResultCode
    uint8_t end;    // StressEndCode
    uint8_t reset;  // esp_reset_reason_t of the boot that reports it
    uint32_t elapsed_ms;
};

inline const char *stress_mode_name(uint8_t mode)
{
    if (mode == STRESS_MODE_AUDIO)
        return "audio";
    if (mode == STRESS_MODE_BOTH)
        return "both";
    return "lights";
}

inline const char *stress_supply_name(uint8_t supply)
{
    if (supply == STRESS_SUPPLY_USB)
        return "usb";
    if (supply == STRESS_SUPPLY_BATTERY)
        return "battery";
    return "unknown";
}

inline const char *stress_result_name(uint8_t code)
{
    switch (code)
    {
    case STRESS_RESULT_MAX: return "MAX";
    case STRESS_RESULT_FLOOR: return "FLOOR";
    case STRESS_RESULT_ABORT: return "ABORT";
    case STRESS_RESULT_TIMEOUT: return "TIMEOUT";
    default: return "NONE";
    }
}

inline const char *stress_end_name(uint8_t code)
{
    switch (code)
    {
    case STRESS_END_BOD: return "BOD";
    case STRESS_END_LATCH_OFF: return "LATCH_OFF";
    case STRESS_END_INTERRUPTED: return "INTERRUPTED";
    case STRESS_END_DEAD: return "DEAD";
    default: return "NORMAL";
    }
}

// True only in the -DSTRESS_TEST=1 build. A release image has no card.
bool stress_test_available();

// Queue a run. Returns false when a run is already pending or in flight, or the
// configuration is invalid. `step_level` is the brightness/amplitude increment, 5 or
// 25. The console POST replies before the run starts.
bool stress_test_request(uint8_t mode, uint16_t tone_hz, uint16_t step_ms, uint16_t floor_mv, uint8_t supply, uint8_t step_level);

bool stress_test_running();
bool stress_test_pending();

// The last finished or recovered run, if any (version-checked).
bool stress_test_last(StressResult &out);

// Called once per loop(): starts a pending run. Blocks for the whole run (~30 s).
void stress_test_loop();

// Called once in setup() after telemetry_begin(): finalises a run a reset ended.
void stress_test_boot();

#endif // SERVICE_STRESS_TEST_API
