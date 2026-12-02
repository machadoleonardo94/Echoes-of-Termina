#if !defined(SERVICE_STRESS_TEST)
#define SERVICE_STRESS_TEST

#include "shared/dependencies.h"

#if STRESS_TEST

#include <driver/i2s.h>
#include <esp_system.h>
#include <math.h>

//? ------------------------------------------------------------------------------------------
//*! Power stress test — lights and audio, V_REG only.
//*!
//*  See docs/power-characterisation-v1-plan.md for the measurement rationale. In short:
//*    - the only sensor is V_REG (IO36, /4, 21 Hz), so the 3V3 rail and the load-side
//*      trace drops are invisible; a reset at a healthy V_REG is the evidence that the
//*      limit is downstream;
//*    - the strip count comes from the console's `leds/count` (28 default, 12 on the
//*      bench unit) and is never changed here;
//*    - lights and audio never run together; WiFi is dropped for the run and restored
//*      after the result is stored;
//*    - the step curve is written to NVS BEFORE the step is applied, the full report to
//*      the SD card after the rail is healthy, and one summary line to the daily
//*      telemetry log.
//? ------------------------------------------------------------------------------------------

#define STRESS_NVS_NS "stress"
#define STRESS_KEY_RUN "run"
#define STRESS_KEY_LOG "log"
#define STRESS_KEY_RES "res"
#define STRESS_KEY_CFG "cfg"
#define STRESS_REPORT_PATH "/Echoes/logs/stress_test.txt"
#define STRESS_REPORT_DIR "/Echoes/logs"
#define STRESS_TWO_PI 6.28318530718f
#define STRESS_AUDIO_RATE 48000
#define STRESS_AUDIO_CHUNK 512

struct StressCfg
{
    uint8_t version;
    uint8_t mode;
    uint8_t supply;
    uint16_t tone_hz;
    uint16_t step_ms;
    uint16_t floor_mv;
    uint8_t step_level;
};

static StressLog stress_log;
static StressResult stress_last;
static StressCfg stress_cfg;

static bool stress_have_last = false;
static bool stress_run_flag = false;
static bool stress_pending = false;
static uint32_t stress_pending_ms = 0;

static uint8_t stress_req_mode = STRESS_MODE_LIGHTS;
static uint16_t stress_req_tone = STRESS_TONE_DEFAULT_HZ;
static uint16_t stress_req_step = STRESS_STEP_FAST_MS;
static uint16_t stress_req_floor = STRESS_FLOOR_DEFAULT_MV;
static uint8_t stress_req_supply = STRESS_SUPPLY_AUTO;
static uint8_t stress_req_step_level = STRESS_STEP_LEVEL_DEFAULT;

static uint16_t stress_floor_mv = STRESS_FLOOR_DEFAULT_MV;
static uint32_t stress_run_start_ms = 0;

// Audio state. The tone is generated here, not by the decoder, so the amplitude is the
// test variable and the player/volume cannot change it.
static float stress_audio_phase = 0.0f;
static float stress_audio_step = 0.0f;
static uint8_t stress_audio_amp = 0;
static bool stress_audio_on = false;
static int16_t stress_audio_buf[STRESS_AUDIO_CHUNK * 2];

// ---------------------------------------------------------------------------
// NVS
// ---------------------------------------------------------------------------

static void stress_load()
{
    memset(&stress_log, 0, sizeof(stress_log));
    memset(&stress_last, 0, sizeof(stress_last));
    memset(&stress_cfg, 0, sizeof(stress_cfg));
    stress_have_last = false;

    // Read-write open: a namespace that has never been written would log
    // "nvs_open failed: NOT_FOUND" on every boot otherwise (same note as led_config.h).
    // isKey() before getBytesLength(): on a fresh board the missing blob keys would
    // otherwise print NVS errors at boot, which look like a fault and are not one.
    internal_storage.begin(STRESS_NVS_NS, false);
    stress_run_flag = internal_storage.getUChar(STRESS_KEY_RUN, 0) != 0;
    if (internal_storage.isKey(STRESS_KEY_LOG) &&
        internal_storage.getBytesLength(STRESS_KEY_LOG) == sizeof(stress_log))
        internal_storage.getBytes(STRESS_KEY_LOG, &stress_log, sizeof(stress_log));
    if (internal_storage.isKey(STRESS_KEY_RES) &&
        internal_storage.getBytesLength(STRESS_KEY_RES) == sizeof(stress_last))
        internal_storage.getBytes(STRESS_KEY_RES, &stress_last, sizeof(stress_last));
    if (internal_storage.isKey(STRESS_KEY_CFG) &&
        internal_storage.getBytesLength(STRESS_KEY_CFG) == sizeof(stress_cfg))
        internal_storage.getBytes(STRESS_KEY_CFG, &stress_cfg, sizeof(stress_cfg));
    internal_storage.end();

    if (stress_log.version != STRESS_VERSION)
        memset(&stress_log, 0, sizeof(stress_log));
    if (stress_last.version == STRESS_VERSION)
        stress_have_last = true;
    else
        memset(&stress_last, 0, sizeof(stress_last));
    if (stress_cfg.version != STRESS_VERSION)
        memset(&stress_cfg, 0, sizeof(stress_cfg));
}

static void stress_persist_log()
{
    //! Before the new load is applied. The previous step is still on, so this adds only
    //? the flash write to a rail that has already survived that step.
    internal_storage.begin(STRESS_NVS_NS, false);
    internal_storage.putBytes(STRESS_KEY_LOG, &stress_log, sizeof(stress_log));
    internal_storage.putUChar(STRESS_KEY_RUN, 1);
    internal_storage.end();
    stress_run_flag = true;
}

static void stress_store_cfg()
{
    internal_storage.begin(STRESS_NVS_NS, false);
    internal_storage.putBytes(STRESS_KEY_CFG, &stress_cfg, sizeof(stress_cfg));
    internal_storage.end();
}

static void stress_store_result(const StressResult &result)
{
    internal_storage.begin(STRESS_NVS_NS, false);
    internal_storage.putBytes(STRESS_KEY_RES, &result, sizeof(result));
    internal_storage.putUChar(STRESS_KEY_RUN, 0);
    internal_storage.end();

    stress_last = result;
    stress_have_last = true;
    stress_run_flag = false;
}

// ---------------------------------------------------------------------------
// Sensor, abort, timing
// ---------------------------------------------------------------------------

static uint16_t stress_sample()
{
    uint32_t raw = (uint32_t)analogRead(adc_rail);
    uint32_t mv = (uint32_t)(ADC_RAIL_SCALE * esp_adc_cal_raw_to_voltage(raw, &adc_cal));
    if (mv > 65535UL)
        mv = 65535UL;
    return (uint16_t)mv;
}

static uint16_t stress_sample_avg(uint8_t samples)
{
    uint32_t sum = 0;
    for (uint8_t i = 0; i < samples; i++)
    {
        sum += stress_sample();
        delay(2);
    }
    return (uint16_t)(sum / samples);
}

// Four reads, summed, shifted twice — the owner's suggestion (2026-11-27).
//
// The right instrument for this signal. The divider gives ~4 mV per ADC step, so at
// the bottom of a ramp a 32 mV sag is eight steps and one noisy sample moves the
// estimated resistance by 12%. Four samples halve the noise for two bits of
// arithmetic. No delay between reads on purpose: the ADC's own noise is what is being
// averaged, and the pin's RC (~7 ms on the 300k/100k/100nF divider) makes waiting
// pointless anyway.
static uint16_t stress_sample_avg4()
{
    uint32_t sum = (uint32_t)stress_sample();
    sum += (uint32_t)stress_sample();
    sum += (uint32_t)stress_sample();
    sum += (uint32_t)stress_sample();
    return (uint16_t)(sum >> 2);
}

//! PROG only. It is the hard button on the board and is already pulled up by
//? buttons_begin(); a 30 ms confirmation keeps a bounce from ending a run.
static bool stress_abort_requested()
{
    if (digitalRead(prog_switch) != LOW)
        return false;
    delay(30);
    return digitalRead(prog_switch) == LOW;
}

static bool stress_floor_crossed(uint16_t mv, uint32_t &below_since)
{
    if (stress_floor_mv == 0 || mv >= stress_floor_mv)
    {
        below_since = 0;
        return false;
    }
    if (below_since == 0)
        below_since = millis();
    // 60 ms margin: a 500 ms fast step ends at the same instant as the 500 ms guard, so
    // without it the last sample lands just short and a below-floor fast step reports
    // MAX (the 56-LED both run did exactly that at 3116 mV). The 2 s step is unaffected.
    return (millis() - below_since) >= (STRESS_FLOOR_MS - 60);
}

// Source-to-rail resistance at one step: (V_off - V_step) / model current. Model
// ohms, like every other current number here; it exists to eyeball linearity across
// the ramp, not to replace the report's least-squares R_fit.
static uint16_t stress_step_r_mohm(uint16_t v_off, uint16_t v_now, uint16_t load_ma)
{
    if (load_ma == 0 || v_now >= v_off)
        return 0;
    uint32_t r = ((uint32_t)(v_off - v_now) * 1000UL) / load_ma;
    return (uint16_t)(r > 65535UL ? 65535UL : r);
}

// Integer square root, for the fit residual. No libm on this path: the number is
// reported, not used in arithmetic, and a few LSB of error on an RMS in millivolts is
// below what the ADC can resolve anyway.
static uint32_t stress_isqrt(uint32_t v)
{
    uint32_t r = 0;
    uint32_t bit = 1UL << 30;
    while (bit > v)
        bit >>= 2;
    while (bit != 0)
    {
        if (v >= r + bit)
        {
            v -= r + bit;
            r = (r >> 1) + bit;
        }
        else
        {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

// ── Least-squares rail resistance over the ramp's linear region ─────────────
//
// One probe is a single noisy point, and a ramp gives dozens: the sag is proportional
// to current while the strip still tracks the model, so the slope of sag against
// current over that stretch IS the source resistance. Owner's window (2026-11-27):
// at least 300 mA, because below that the sag is a handful of ADC steps and the slope
// is mostly quantisation; up to 2200 mA, because above it the WS2812 drivers run out of
// headroom, the current stops tracking the model and the line bends.
#define STRESS_FIT_MIN_MA 300UL
#define STRESS_FIT_MAX_MA 2200UL
#define STRESS_FIT_MIN_POINTS 3

typedef struct
{
    uint16_t r_mohm;
    uint16_t rms_mv;   // residual around the line: how straight the region actually was
    uint16_t lo_ma;
    uint16_t hi_ma;
    uint8_t points;
} StressFit;

static bool stress_fit_rail(uint16_t v_off, StressFit &fit)
{
    int64_t sx = 0, sy = 0, sxx = 0, sxy = 0;
    uint16_t n = 0, lo = 0xFFFF, hi = 0;

    for (uint8_t i = 0; i < stress_log.count; i++)
    {
        const StressStep &s = stress_log.steps[i];
        if (s.phase != STRESS_PHASE_RAMP || s.est_ma < STRESS_FIT_MIN_MA ||
            s.est_ma > STRESS_FIT_MAX_MA)
            continue;
        if (s.v_reg == 0 || s.v_reg >= v_off)
            continue;

        const int64_t x = (int64_t)s.est_ma;            // mA
        const int64_t y = (int64_t)(v_off - s.v_reg);   // mV of sag
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
        n++;
        if (s.est_ma < lo)
            lo = s.est_ma;
        if (s.est_ma > hi)
            hi = s.est_ma;
    }

    if (n < STRESS_FIT_MIN_POINTS)
        return false;

    const int64_t den = (int64_t)n * sxx - sx * sx;
    if (den <= 0)
        return false;

    // mV per mA is ohms; x1000 makes it milliohms.
    const int64_t slope_mohm = (((int64_t)n * sxy - sx * sy) * 1000) / den;
    if (slope_mohm <= 0 || slope_mohm > 65535)
        return false;

    // Residual around y = a + b·x, with everything kept in thousandths of a mV so the
    // milliohm slope never gets truncated.
    const int64_t a_mv_x1000 = (sy * 1000 - slope_mohm * sx) / (int64_t)n;
    int64_t ss = 0;
    for (uint8_t i = 0; i < stress_log.count; i++)
    {
        const StressStep &s = stress_log.steps[i];
        if (s.phase != STRESS_PHASE_RAMP || s.est_ma < STRESS_FIT_MIN_MA ||
            s.est_ma > STRESS_FIT_MAX_MA || s.v_reg == 0 || s.v_reg >= v_off)
            continue;
        const int64_t pred_x1000 = a_mv_x1000 + slope_mohm * (int64_t)s.est_ma;
        const int64_t diff_x1000 = (int64_t)(v_off - s.v_reg) * 1000 - pred_x1000;
        ss += (diff_x1000 * diff_x1000) / 1000000; // mV²
    }

    fit.r_mohm = (uint16_t)slope_mohm;
    fit.points = (uint8_t)n;
    fit.lo_ma = lo;
    fit.hi_ma = hi;
    fit.rms_mv = (uint16_t)stress_isqrt((uint32_t)(ss / (int64_t)n));
    return true;
}

static bool stress_add_step(uint8_t phase, uint8_t level, uint16_t est_ma){
    if (stress_log.count >= STRESS_MAX_STEPS)
        return false;
    StressStep &s = stress_log.steps[stress_log.count];
    s.phase = phase;
    s.level = level;
    s.v_reg = 0;
    s.est_ma = est_ma;
    stress_log.count++;
    stress_persist_log();
    return true;
}

// ---------------------------------------------------------------------------
// Loads
// ---------------------------------------------------------------------------

static void stress_blank()
{
    majora.setBrightness(255); // 255 = no scaling; the clear below paints zeros
    majora.clear();
    majora.show();
}

static void stress_lights_fill(uint8_t level)
{
    majora.setBrightness(level);
    majora.clear();
    for (uint16_t i = 0; i < majora_led_count; i++)
        majora.setPixelColor(i, majora.Color(255, 255, 255));
    majora.show();
}

static bool stress_audio_begin(uint16_t tone_hz)
{
    const i2s_config_t cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = STRESS_AUDIO_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = (i2s_comm_format_t)I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = 0,
        .dma_buf_count = 8,
        .dma_buf_len = 64,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0};

    const i2s_pin_config_t pins = {
        .mck_io_num = I2S_PIN_NO_CHANGE,
        .bck_io_num = I2S_BCLK,
        .ws_io_num = I2S_LRC,
        .data_out_num = I2S_DOUT,
        .data_in_num = I2S_PIN_NO_CHANGE};

    esp_err_t err = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (err != ESP_OK)
    {
        LOG("[STRESS] i2s_driver_install failed: %s\n", esp_err_to_name(err));
        return false;
    }
    err = i2s_set_pin(I2S_NUM_0, &pins);
    if (err != ESP_OK)
    {
        LOG("[STRESS] i2s_set_pin failed: %s\n", esp_err_to_name(err));
        i2s_driver_uninstall(I2S_NUM_0);
        return false;
    }

    stress_audio_phase = 0.0f;
    stress_audio_step = STRESS_TWO_PI * (float)tone_hz / (float)STRESS_AUDIO_RATE;
    stress_audio_amp = 0;
    stress_audio_on = true;
    return true;
}

static void stress_audio_end()
{
    if (!stress_audio_on)
        return;
    i2s_zero_dma_buffer(I2S_NUM_0);
    i2s_driver_uninstall(I2S_NUM_0);
    stress_audio_on = false;
}

static void stress_audio_chunk()
{
    const float scale = 32767.0f * (float)stress_audio_amp / 100.0f;
    for (uint16_t i = 0; i < STRESS_AUDIO_CHUNK; i++)
    {
        int16_t s = (int16_t)(sinf(stress_audio_phase) * scale);
        stress_audio_phase += stress_audio_step;
        if (stress_audio_phase >= STRESS_TWO_PI)
            stress_audio_phase -= STRESS_TWO_PI;
        stress_audio_buf[i * 2] = s;
        stress_audio_buf[i * 2 + 1] = s;
    }
    size_t written = 0;
    i2s_write(I2S_NUM_0, stress_audio_buf, sizeof(stress_audio_buf), &written, portMAX_DELAY);
}

static void stress_audio_feed(uint32_t ms)
{
    uint32_t began = millis();
    do
    {
        stress_audio_chunk();
        esp_task_wdt_reset();
    } while (millis() - began < ms);
}

// Samples while a constant load is applied. Fills the step's V_min and returns the
// result code (NONE while the step survives).
static uint8_t stress_lights_window(uint32_t ms, StressStep &step)
{
    uint32_t began = millis();
    uint32_t below_since = 0;
    uint16_t v_min = 0xFFFF;

    while (millis() - began < ms)
    {
        esp_task_wdt_reset();
        if (stress_abort_requested())
        {
            step.v_reg = (v_min == 0xFFFF) ? stress_sample() : v_min;
            return STRESS_RESULT_ABORT;
        }

        // Averaged, not one read: this loop takes the MINIMUM, and a min over single
        // noisy samples is biased low — the sag values on the bench scattered by a
        // whole ADC step at the bottom of the ramp (2026-11-27).
        uint16_t mv = stress_sample_avg4();
        if (mv < v_min)
            v_min = mv;
        if (stress_floor_crossed(mv, below_since))
        {
            step.v_reg = v_min;
            return STRESS_RESULT_FLOOR;
        }
        if (millis() - stress_run_start_ms > STRESS_TIMEOUT_MS)
        {
            step.v_reg = v_min;
            return STRESS_RESULT_TIMEOUT;
        }
        delay(20);
    }

    step.v_reg = (v_min == 0xFFFF) ? stress_sample() : v_min;
    return STRESS_RESULT_NONE;
}

static uint8_t stress_audio_window(uint32_t ms, StressStep &step)
{
    uint32_t began = millis();
    uint32_t below_since = 0;
    uint16_t v_min = 0xFFFF;

    while (millis() - began < ms)
    {
        stress_audio_chunk(); // blocks while the DMA is full, so the amp stays loaded
        esp_task_wdt_reset();

        if (stress_abort_requested())
        {
            step.v_reg = (v_min == 0xFFFF) ? stress_sample() : v_min;
            return STRESS_RESULT_ABORT;
        }

        // Averaged, not one read: this loop takes the MINIMUM, and a min over single
        // noisy samples is biased low — the sag values on the bench scattered by a
        // whole ADC step at the bottom of the ramp (2026-11-27).
        uint16_t mv = stress_sample_avg4();
        if (mv < v_min)
            v_min = mv;
        if (stress_floor_crossed(mv, below_since))
        {
            step.v_reg = v_min;
            return STRESS_RESULT_FLOOR;
        }
        if (millis() - stress_run_start_ms > STRESS_TIMEOUT_MS)
        {
            step.v_reg = v_min;
            return STRESS_RESULT_TIMEOUT;
        }
    }

    step.v_reg = (v_min == 0xFFFF) ? stress_sample() : v_min;
    return STRESS_RESULT_NONE;
}

// ---------------------------------------------------------------------------
// The run
// ---------------------------------------------------------------------------

static uint16_t stress_min_of_log()
{
    uint16_t v_min = 0;
    for (uint16_t i = 0; i < stress_log.count; i++)
    {
        uint16_t v = stress_log.steps[i].v_reg;
        if (v != 0 && (v_min == 0 || v < v_min))
            v_min = v;
    }
    return v_min;
}

static uint8_t stress_last_level()
{
    if (stress_log.count == 0)
        return 0;
    return stress_log.steps[stress_log.count - 1].level;
}

static uint16_t stress_ramp_count()
{
    uint16_t count = 0;
    for (uint16_t i = 0; i < stress_log.count; i++)
        if (stress_log.steps[i].phase == STRESS_PHASE_RAMP)
            count++;
    return count;
}

static void stress_run_lights(StressResult &result)
{
    if (stress_log.leds == 0)
    {
        result.result = STRESS_RESULT_ABORT;
        return;
    }

    stress_blank();
    if (!stress_add_step(STRESS_PHASE_STATIC, 0, 0))
        return;

    delay(2000);
    uint16_t v_off = stress_sample_avg(8);
    stress_log.v_off = v_off;
    stress_log.steps[0].v_reg = v_off;
    LOG("[STRESS] V_off %u mV\n", (unsigned)v_off);

    // No pre-probe: it would add a load before the ramp and can only fail the run
    // early. The ramp's V_REG/current curve is the resistance measurement.
    uint8_t outcome = STRESS_RESULT_NONE;
    // Reference for the saturation flag: latched at the first step that is out of the
    // ADC's quantisation noise (see the ramp loop). A plain local — it used to be a
    // function-local static inside the loop, which survived into the next run in the
    // same boot, so a second run compared against the previous cell's resistance.
    uint16_t r_ref_mohm = 0;
    for (uint16_t level = stress_log.step_level;; level += stress_log.step_level)
    {
        if (level > 255)
            level = 255;

        uint32_t est = ((uint32_t)stress_log.leds * STRESS_LED_MA * level) / 255UL;
        if (!stress_add_step(STRESS_PHASE_RAMP, (uint8_t)level, (uint16_t)est))
        {
            outcome = STRESS_RESULT_ABORT;
            break;
        }

        stress_lights_fill((uint8_t)level);
        delay(100); // the divider needs ~50 ms to settle; 100 ms is 13 tau
        StressStep &step = stress_log.steps[stress_log.count - 1];
        outcome = stress_lights_window(stress_log.step_ms, step);
        // UART progress: with WiFi down this is the only live view of the ramp.
        uint16_t sag = (v_off > step.v_reg) ? (uint16_t)(v_off - step.v_reg) : 0;
        uint16_t r_mohm = stress_step_r_mohm(v_off, step.v_reg, step.est_ma);

        // Reference r from the linear part of the ramp, then a saturation flag.
        //
        // The model current is `leds x 60 mA x level`, which assumes every LED is
        // driven at full current. That stops being true once the rail sags far enough
        // that the WS2812's own regulator drops out: the strip then draws LESS than the
        // model, sag stops growing with it, and r = sag / I_model falls — which reads as
        // "the source resistance improved", when what actually happened is that the
        // model stopped describing the load (bench 2026-11-27 21:33, 144 LEDs: r fell
        // 190 -> 127 mOhm above ~2 A while the rail dropped to 3.28 V).
        //
        // The reference is latched at the first step at or above 600 mA, and a flag
        // needs a real sag as well. Both guards exist because one low-current step is
        // mostly quantisation: at 141 mA the sag is ~7 ADC LSB, which is ±30 mOhm on
        // a single reading (field log 2026-12-01 20:10, USB, 12 LEDs: the 141 mA step
        // read 191 mOhm against a fitted 145, and that inflated value then flagged the
        // accurate 600-720 mA points as "saturating"). Below ~200 mV of sag the strip
        // is still tracking the model, so a dip in r there is measurement, not a bend.
        if (r_ref_mohm == 0 && step.est_ma >= 600)
            r_ref_mohm = r_mohm;
        const bool saturating = (r_ref_mohm != 0) && sag >= 200 &&
                                ((uint32_t)r_mohm * 10UL < (uint32_t)r_ref_mohm * 7UL);

        LOG("[STRESS] b=%u: rail %u mV, load %u mA (model), sag %u mV, source to rail %u mR%s\n",
            (unsigned)level, (unsigned)step.v_reg, (unsigned)step.est_ma,
            (unsigned)sag, (unsigned)r_mohm,
            saturating ? "  <-- SATURATING: model current no longer real" : "");
        if (outcome != STRESS_RESULT_NONE || level >= 255)
            break;
    }

    if (outcome == STRESS_RESULT_NONE)
        outcome = STRESS_RESULT_MAX;
    result.result = outcome;
}

static void stress_run_audio(StressResult &result)
{
    if (!stress_audio_begin(stress_log.tone_hz))
    {
        result.result = STRESS_RESULT_ABORT;
        return;
    }

    stress_blank();
    stress_audio_amp = 0;
    if (!stress_add_step(STRESS_PHASE_STATIC, 0, 0))
    {
        stress_audio_end();
        return;
    }

    stress_audio_feed(2000);
    uint16_t v_off = stress_sample_avg(8);
    stress_log.v_off = v_off;
    stress_log.steps[0].v_reg = v_off;
    LOG("[STRESS] V_off %u mV\n", (unsigned)v_off);

    uint8_t outcome = STRESS_RESULT_NONE;
    for (uint16_t amp = stress_log.step_level; amp <= 100; amp += stress_log.step_level)
    {
        if (!stress_add_step(STRESS_PHASE_RAMP, (uint8_t)amp, 0))
        {
            outcome = STRESS_RESULT_ABORT;
            break;
        }

        stress_audio_amp = (uint8_t)amp;
        stress_audio_feed(100); // flush the previous amplitude out of the DMA
        StressStep &step = stress_log.steps[stress_log.count - 1];
        outcome = stress_audio_window(stress_log.step_ms, step);
        // Audio current is not modelled; the amplitude is the load axis.
        uint16_t sag = (v_off > step.v_reg) ? (uint16_t)(v_off - step.v_reg) : 0;
        LOG("[STRESS] a=%u: rail %u mV, sag %u mV\n",
            (unsigned)amp, (unsigned)step.v_reg, (unsigned)sag);
        if (outcome != STRESS_RESULT_NONE)
            break;
    }

    stress_audio_amp = 0;
    stress_audio_feed(50);
    stress_audio_end();

    if (outcome == STRESS_RESULT_NONE)
        outcome = STRESS_RESULT_MAX;
    result.result = outcome;
}

// Lights and audio together: the maximum-stress row. The audio is on V_REG on battery
// (5 V on USB), the mask on V_REG, so this is the load the product never actually
// asks for, but it is how the rail's true limit is found.
static void stress_run_both(StressResult &result)
{
    if (stress_log.leds == 0)
    {
        result.result = STRESS_RESULT_ABORT;
        return;
    }
    if (!stress_audio_begin(stress_log.tone_hz))
    {
        result.result = STRESS_RESULT_ABORT;
        return;
    }

    stress_blank();
    stress_audio_amp = 0;
    if (!stress_add_step(STRESS_PHASE_STATIC, 0, 0))
    {
        stress_audio_end();
        return;
    }

    stress_audio_feed(2000);
    uint16_t v_off = stress_sample_avg(8);
    stress_log.v_off = v_off;
    stress_log.steps[0].v_reg = v_off;
    LOG("[STRESS] V_off %u mV\n", (unsigned)v_off);

    // No pre-probe (see stress_run_lights): the combined ramp is the measurement.
    uint8_t outcome = STRESS_RESULT_NONE;
    for (uint16_t level = stress_log.step_level;; level += stress_log.step_level)
    {
        if (level > 255)
            level = 255;

        uint8_t amp = (uint8_t)(((uint32_t)level * 100UL) / 255UL);
        uint32_t est = ((uint32_t)stress_log.leds * STRESS_LED_MA * level) / 255UL;
        if (!stress_add_step(STRESS_PHASE_RAMP, (uint8_t)level, (uint16_t)est))
        {
            outcome = STRESS_RESULT_ABORT;
            break;
        }

        stress_lights_fill((uint8_t)level);
        stress_audio_amp = amp;
        stress_audio_feed(100); // settle both loads before the sample window
        StressStep &step = stress_log.steps[stress_log.count - 1];
        outcome = stress_audio_window(stress_log.step_ms, step);
        uint16_t sag = (v_off > step.v_reg) ? (uint16_t)(v_off - step.v_reg) : 0;
        uint16_t r_mohm = stress_step_r_mohm(v_off, step.v_reg, step.est_ma);
        // `both` has NO usable resistance: the model current counts the lights only,
        // while the audio path is drawing an unmeasured load on top. Dividing one sag by
        // half the current is how the first write-up produced 433 mOhm for a source the
        // lights-only ramp puts near 190 (bench 2026-11-27). Print the sag, and say the
        // resistance is not modelled rather than printing a number that cannot be one.
        (void)r_mohm;
        LOG("[STRESS] both b=%u a=%u: rail %u mV, lights model %u mA, sag %u mV, "
            "source to rail - (audio not modelled)\n",
            (unsigned)level, (unsigned)amp, (unsigned)step.v_reg, (unsigned)step.est_ma,
            (unsigned)sag);
        if (outcome != STRESS_RESULT_NONE || level >= 255)
            break;
    }

    stress_audio_amp = 0;
    stress_audio_feed(50);
    stress_audio_end();

    if (outcome == STRESS_RESULT_NONE)
        outcome = STRESS_RESULT_MAX;
    result.result = outcome;
}

// ---------------------------------------------------------------------------
// Report, daily log
// ---------------------------------------------------------------------------

static void stress_report_timestamp(char *out, size_t n)
{
    out[0] = '\0';
    time_t now = time(nullptr);
    if (now < 1600000000)
    {
        snprintf(out, n, "--");
        return;
    }
    struct tm tmv;
    localtime_r(&now, &tmv);
    // NOT strftime: it drags ~3.2 KB of libc into .iram0.text on this core, which is
    // precisely the headroom the IRAM guard exists to protect. snprintf is already
    // linked and produces the same ISO shape.
    snprintf(out, n, "%04d-%02d-%02dT%02d:%02d:%02d",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
}

static void stress_write_report(const StressResult &result)
{
    if (!sdcard)
    {
        LOG("%s\n", "[STRESS] SD not mounted — report not written");
        return;
    }
    if (!SD_MMC.exists(STRESS_REPORT_DIR))
        SD_MMC.mkdir(STRESS_REPORT_DIR);

    File file = SD_MMC.open(STRESS_REPORT_PATH, FILE_APPEND);
    if (!file)
    {
        LOG("%s\n", "[STRESS] could not open the report");
        return;
    }

    char when[32];
    stress_report_timestamp(when, sizeof(when));

    file.printf("[%s]\n", when);
    file.printf("mode=%s supply=%s fw=%s build=%d leds=%u tone=%u size=%u\n",
                stress_mode_name(result.mode), stress_supply_name(result.supply),
                ECHOES_FW_VERSION, (int)ECHOES_BUILD_ID, (unsigned)result.leds,
                (unsigned)result.tone_hz, (unsigned)result.step_level);
    file.printf("v_off=%u v_min=%u sag=%u steps=%u last=%u\n",
                (unsigned)result.v_off, (unsigned)result.v_min, (unsigned)result.sag,
                (unsigned)result.steps, (unsigned)result.last);
    file.printf("result=%s reset=%u end=%s\n",
                stress_result_name(result.result), (unsigned)result.reset,
                stress_end_name(result.end));

    for (uint16_t i = 0; i < stress_log.count; i++)
    {
        const StressStep &s = stress_log.steps[i];
        if (s.phase != STRESS_PHASE_RAMP)
            continue;
        uint16_t sag = (result.v_off > s.v_reg) ? (uint16_t)(result.v_off - s.v_reg) : 0;
        uint16_t r_mohm = stress_step_r_mohm(result.v_off, s.v_reg, s.est_ma);
        if (result.mode == STRESS_MODE_AUDIO)
            file.printf("  a=%u v=%u i=0 sag=%u\n", (unsigned)s.level,
                        (unsigned)s.v_reg, (unsigned)sag);
        else if (result.mode == STRESS_MODE_BOTH)
            file.printf("  b=%u a=%u v=%u i=%u sag=%u r=%u\n", (unsigned)s.level,
                        (unsigned)(((uint32_t)s.level * 100UL) / 255UL),
                        (unsigned)s.v_reg, (unsigned)s.est_ma,
                        (unsigned)sag, (unsigned)r_mohm);
        else
            file.printf("  b=%u v=%u i=%u sag=%u r=%u\n", (unsigned)s.level,
                        (unsigned)s.v_reg, (unsigned)s.est_ma,
                        (unsigned)sag, (unsigned)r_mohm);
    }
    file.printf("\n");
    file.close();
}

static void stress_emit_telemetry(const StressResult &result)
{
    char kv[140];
    snprintf(kv, sizeof(kv),
             "mode=%s,supply=%s,leds=%u,tone=%u,size=%u,v_off=%u,v_min=%u,sag=%u,last=%u,result=%s,end=%s",
             stress_mode_name(result.mode), stress_supply_name(result.supply),
             (unsigned)result.leds, (unsigned)result.tone_hz, (unsigned)result.step_level,
             (unsigned)result.v_off, (unsigned)result.v_min, (unsigned)result.sag,
             (unsigned)result.last,
             stress_result_name(result.result), stress_end_name(result.end));
    telemetry_event(TELEM_STRESS, kv);
    telemetry_flush_now();
}

// ---------------------------------------------------------------------------
// Entry points
// ---------------------------------------------------------------------------

bool stress_test_available() { return true; }
bool stress_test_pending() { return stress_pending; }
bool stress_test_running() { return stress_pending || stress_run_flag; }
bool stress_test_last(StressResult &out)
{
    if (!stress_have_last)
        return false;
    out = stress_last;
    return true;
}

bool stress_test_request(uint8_t mode, uint16_t tone_hz, uint16_t step_ms, uint16_t floor_mv, uint8_t supply, uint8_t step_level)
{
    if (stress_pending || stress_run_flag || mode > STRESS_MODE_BOTH)
        return false;
    if (tone_hz != STRESS_TONE_LOW_HZ && tone_hz != STRESS_TONE_HIGH_HZ)
        return false;
    if (step_ms != STRESS_STEP_FAST_MS && step_ms != STRESS_STEP_PRECISE_MS)
        return false;
    if (floor_mv != 0 && (floor_mv < STRESS_FLOOR_MIN_MV || floor_mv > STRESS_FLOOR_MAX_MV))
        return false;
    if (supply > STRESS_SUPPLY_BATTERY)
        return false;
    if (step_level != STRESS_STEP_LEVEL_MIN && step_level != STRESS_STEP_LEVEL_MAX)
        return false;

    stress_req_mode = mode;
    stress_req_tone = tone_hz;
    stress_req_step = step_ms;
    stress_req_floor = floor_mv;
    stress_req_supply = supply;
    stress_req_step_level = step_level;
    stress_pending_ms = millis();
    stress_pending = true;

    stress_cfg.version = STRESS_VERSION;
    stress_cfg.mode = mode;
    stress_cfg.supply = supply;
    stress_cfg.tone_hz = tone_hz;
    stress_cfg.step_ms = step_ms;
    stress_cfg.floor_mv = floor_mv;
    stress_cfg.step_level = step_level;
    stress_store_cfg();

    LOG("[STRESS] queued: mode=%s tone=%u step=%u size=%u floor=%u supply=%u\n",
        stress_mode_name(mode), (unsigned)tone_hz, (unsigned)step_ms,
        (unsigned)step_level, (unsigned)floor_mv, (unsigned)supply);
    return true;
}

static void stress_run()
{
    stress_floor_mv = stress_req_floor;

    // Stop anything that owns I2S or the strip before the radio goes: a player would
    // keep the decoder buffers and fight the test for the wire.
    audio_stop_all();
    wifi_disable_for_show();

    majora.setBrightness(255);
    majora.clear();
    majora.show();

    // The unplug window. The console dropped with the radio; the page warned before it
    // posted, and PROG still aborts.
    for (uint16_t i = 0; i < (STRESS_UNPLUG_MS / 100); i++)
    {
        esp_task_wdt_reset();
        if (stress_abort_requested())
        {
            LOG("%s\n", "[STRESS] aborted in the unplug window");
            buttons_begin(on_button_event);
            net_restore(); // the run took the radio down (services/net_api.h)
            return;
        }
        delay(100);
    }

    uint16_t v_rest = stress_sample_avg(8);
    uint8_t supply = stress_req_supply;
    if (supply == STRESS_SUPPLY_AUTO)
        supply = (v_rest > 4450) ? STRESS_SUPPLY_USB : STRESS_SUPPLY_BATTERY;

    memset(&stress_log, 0, sizeof(stress_log));
    stress_log.version = STRESS_VERSION;
    stress_log.mode = stress_req_mode;
    stress_log.supply = supply;
    stress_log.leds = (uint8_t)(majora_led_count > 200 ? 200 : majora_led_count);
    stress_log.step_level = stress_req_step_level;
    stress_log.tone_hz = (stress_req_mode == STRESS_MODE_LIGHTS) ? 0 : stress_req_tone;
    stress_log.step_ms = stress_req_step;
    stress_log.floor_mv = stress_req_floor;
    stress_log.count = 0;

    StressResult result;
    memset(&result, 0, sizeof(result));
    result.version = STRESS_VERSION;
    result.mode = stress_req_mode;
    result.supply = supply;
    result.leds = stress_log.leds;
    result.step_level = stress_log.step_level;
    result.tone_hz = stress_log.tone_hz;
    result.reset = (uint8_t)esp_reset_reason();

    stress_run_start_ms = millis();
    LOG("[STRESS] start: mode=%s supply=%s leds=%u tone=%u step=%u size=%u floor=%u\n",
        stress_mode_name(result.mode), stress_supply_name(supply), (unsigned)result.leds,
        (unsigned)result.tone_hz, (unsigned)stress_log.step_ms, (unsigned)result.step_level,
        (unsigned)stress_floor_mv);

    // The run is about to drive the rail into a corner, and the radio is already down, so
    // the wire is free — say so before it starts. From here the sequence is either
    // start -> clear -> (radio back) or start -> reset -> CUE_BROWNOUT on the next boot.
    if (!cue_play_now(CUE_STRESS_START))
        cue_play(CUE_STRESS_START);

    if (result.mode == STRESS_MODE_LIGHTS)
        stress_run_lights(result);
    else if (result.mode == STRESS_MODE_AUDIO)
        stress_run_audio(result);
    else
        stress_run_both(result);

    result.elapsed_ms = millis() - stress_run_start_ms;
    result.steps = stress_ramp_count();
    result.last = stress_last_level();
    result.v_off = stress_log.v_off;
    result.v_min = stress_min_of_log();
    result.sag = (result.v_off > result.v_min) ? (uint16_t)(result.v_off - result.v_min) : 0;
    result.end = STRESS_END_NORMAL;

    // The rail is unloaded now; persist the final V_min, then the result.
    majora.setBrightness(led_effective_brightness());
    majora.clear();
    majora.show();

    stress_persist_log();
    stress_store_result(result);
    stress_write_report(result);
    stress_emit_telemetry(result);

    // Hand the measurement to the strip budget, from the FIT rather than from one
    // point: the ramp already walks the linear region, and a single probe is a single
    // noisy sample of a slope. Persisting it means the console can suggest a budget on
    // the next boot without re-running anything.
    StressFit fit;
    memset(&fit, 0, sizeof(fit));
    if (stress_fit_rail(result.v_off, fit))
    {
        LOG("[STRESS] fit: R %u mOhm over %u points (%u..%u mA), rms %u mV\n",
            (unsigned)fit.r_mohm, (unsigned)fit.points, (unsigned)fit.lo_ma,
            (unsigned)fit.hi_ma, (unsigned)fit.rms_mv);
        led_note_rail_measurement(result.v_off, fit.r_mohm);
    }
    else if (stress_log.count > 0)
    {
        // Not enough points in the window (a short strip cannot reach 300 mA, or the
        // run ended early). Fall back to the best single point rather than storing
        // nothing, and say which it was.
        uint16_t r_best = 0;
        for (uint8_t i = 0; i < stress_log.count; i++)
        {
            const StressStep &step = stress_log.steps[i];
            const uint16_t r = stress_step_r_mohm(result.v_off, step.v_reg, step.est_ma);
            if (step.est_ma >= 100 && r > r_best && r < 2000)
                r_best = r;
        }
        if (r_best != 0)
        {
            LOG("[STRESS] fit: too few points in 300..2200 mA, using one point (%u mOhm)\n",
                (unsigned)r_best);
            led_note_rail_measurement(result.v_off, r_best);
        }
    }

    LOG("[STRESS] done: %s %s v_off=%u v_min=%u sag=%u last=%u end=%s\n",
        stress_mode_name(result.mode), stress_result_name(result.result),
        (unsigned)result.v_off, (unsigned)result.v_min, (unsigned)result.sag,
        (unsigned)result.last, stress_end_name(result.end));

    // "Test clear": the run finished with the board still alive. A run that ended in a
    // reset never gets here — that boot says CUE_BROWNOUT instead, which is the whole
    // point of the pair. Skipped for an aborted run: the operator stopped it with a PROG
    // press, and that press is its own feedback.
    if (result.result != STRESS_RESULT_ABORT)
    {
        if (!cue_play_now(CUE_STRESS_CLEAR))
            cue_play(CUE_STRESS_CLEAR);
    }

    // The PROG press that ended an aborted run must not be replayed as a gesture.
    buttons_begin(on_button_event);
    net_restore(); // the run took the radio down (services/net_api.h)
}

void stress_test_loop()
{
    if (!stress_pending)
        return;
    // Let the HTTP reply drain: the run closes the portal, and a reply that has not
    // left the socket yet would be lost with it.
    if (millis() - stress_pending_ms < 300)
        return;

    stress_pending = false;
    if (active_mode != MODE_WIFI)
        return;

    stress_run();
}

void stress_test_boot()
{
    stress_load();
    if (!stress_run_flag)
        return;

    StressResult result;
    memset(&result, 0, sizeof(result));
    result.version = STRESS_VERSION;
    result.mode = stress_log.mode;
    result.supply = stress_log.supply;
    result.leds = stress_log.leds;
    result.step_level = stress_log.step_level;
    result.tone_hz = stress_log.tone_hz;
    result.v_off = stress_log.v_off;
    result.v_min = stress_min_of_log();
    result.sag = (result.v_off > result.v_min) ? (uint16_t)(result.v_off - result.v_min) : 0;
    result.steps = stress_ramp_count();
    result.last = stress_last_level();
    result.result = STRESS_RESULT_NONE;
    result.reset = (uint8_t)esp_reset_reason();

    if (result.reset == ESP_RST_BROWNOUT)
        result.end = STRESS_END_BOD;
    else if (result.reset == ESP_RST_POWERON && result.supply == STRESS_SUPPLY_BATTERY)
        result.end = STRESS_END_LATCH_OFF;
    else
        result.end = STRESS_END_INTERRUPTED;

    stress_store_result(result);
    stress_write_report(result);
    stress_emit_telemetry(result);

    LOG("[STRESS] previous run ended %s at step %u (v_off=%u v_min=%u)\n",
        stress_end_name(result.end), (unsigned)result.last,
        (unsigned)result.v_off, (unsigned)result.v_min);
}

#else // !STRESS_TEST

bool stress_test_available() { return false; }
bool stress_test_request(uint8_t, uint16_t, uint16_t, uint16_t, uint8_t, uint8_t) { return false; }
bool stress_test_running() { return false; }
bool stress_test_pending() { return false; }
bool stress_test_last(StressResult &) { return false; }
void stress_test_loop() {}
void stress_test_boot() {}

#endif // STRESS_TEST

#endif // SERVICE_STRESS_TEST
