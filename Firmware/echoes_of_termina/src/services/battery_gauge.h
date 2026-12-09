#if !defined(SERVICE_BATTERY_GAUGE)
#define SERVICE_BATTERY_GAUGE

#include "shared/dependencies.h"

// User-facing state of charge for the cell.
//
// The gauge is trend based (owner's rule, 2026-12-08):
//
//   * keep the last 10 minutes of cell samples;
//   * at the window high, with a real range, the cell is charging;
//   * at the window low, with a real range, the cell is discharging;
//   * in between the state and the percentage hold. That is a dead band, not a
//     cap: the next higher high or lower low moves both.
//
// Charging lets the percentage rise with the curve. Discharging only lowers it,
// so a rebound cannot add points. A flat rail at 4.0 V or more for 30 minutes is
// full; a rail at 4.15 V or more for 30 minutes is full regardless of slope.
// These are the anchors in docs/battery-run-2026-12-08-findings.md §3.5.
//
// The input is the cell, never the USB rail. On V1 V_REG is the cell; V2/V3 have
// a separate cell divider.

#define BATT_GAUGE_MV_FLAT_FULL 4000  // flat here for 30 min is the practical full
#define BATT_GAUGE_MV_FULL 4150
#define BATT_GAUGE_MV_FULL_CLEAR 3950
#define BATT_GAUGE_FULL_MS (30UL * 60UL * 1000UL)
#define BATT_GAUGE_TREND_N 16         // ring slots, ~10 minutes at 40-60 s
#define BATT_GAUGE_TREND_MS (10UL * 60UL * 1000UL)
#define BATT_GAUGE_TREND_MV 10        // window range that counts as a trend
#define BATT_GAUGE_EDGE_MV 3          // how close to the high/low counts as its edge

enum batt_sample_class : uint8_t
{
    BATT_SAMPLE_RESTING = 0, // radios down, player released
    BATT_SAMPLE_BOUNDARY = 1, // the VOLT taken at a track eof/stop seam
    BATT_SAMPLE_LOADED = 2,  // the 2-minute poll
};

enum batt_state : uint8_t
{
    BATT_STATE_UNKNOWN = 0,
    BATT_STATE_DISCHARGING,
    BATT_STATE_CHARGING,
    BATT_STATE_FULL,
};

// The cell voltage for this board. V1 has one divider on V_REG; V2/V3 add the
// cell channel. Never the rail: on V2/V3 the rail can sit at 5 V.
static uint16_t battery_gauge_cell_mv()
{
#if defined(adc_cell)
    return (uint16_t)adcCellVoltage;
#else
    return (uint16_t)adcVoltage; // V1: V_REG is the cell
#endif
}

static uint32_t _bg_ms[BATT_GAUGE_TREND_N];
static uint16_t _bg_mv[BATT_GAUGE_TREND_N];
static uint8_t _bg_head = 0;
static uint8_t _bg_n = 0;
static int _bg_display = -1;
static uint8_t _bg_state = BATT_STATE_UNKNOWN;
static uint16_t _bg_win_min = 0;
static uint16_t _bg_win_max = 0;
static uint8_t _bg_win_n = 0;
static bool _bg_full = false;
static bool _bg_full_track = false;
static uint32_t _bg_full_since = 0;

// Short state code for the log: dis | chg | full | unk.
static const char *_bg_state_code(uint8_t state)
{
    switch (state)
    {
    case BATT_STATE_DISCHARGING:
        return "dis";
    case BATT_STATE_CHARGING:
        return "chg";
    case BATT_STATE_FULL:
        return "full";
    default:
        return "unk";
    }
}

// One line per transition, not per sample: the state story inside the serial
// capture. The seed line is the first value the console can show.
static void _bg_log_change(uint8_t old_state, int old_display, uint16_t mv,
                           uint16_t mn, uint16_t mx)
{
    if (old_display < 0 && _bg_display >= 0)
        LOG("[BATT] seed %u mV %d%%\n", (unsigned)mv, _bg_display);
    if (_bg_state != old_state)
        LOG("[BATT] %s -> %s at %u mV %d%% (win %u..%u)\n",
            _bg_state_code(old_state), _bg_state_code(_bg_state),
            (unsigned)mv, _bg_display, (unsigned)mn, (unsigned)mx);
}

// 3.30 V = 0 %, 3.60 V = 5 %, 4.00 V = 90 %, 4.15 V = 100 %. The 3.6-4.0 V band
// is the calibrated one; the ends are the anchors the field run supports.
static int _bg_pct_from_mv(uint32_t mv)
{
    if (mv >= 4150)
        return 100;
    if (mv >= 4000)
        return 90 + (int)((mv - 4000) * 10 / 150);
    if (mv >= 3600)
        return 5 + (int)((mv - 3600) * 85 / 400);
    if (mv >= 3300)
        return (int)((mv - 3300) * 5 / 300);
    return 0;
}

static void _bg_push(uint32_t now, uint16_t mv)
{
    _bg_ms[_bg_head] = now;
    _bg_mv[_bg_head] = mv;
    _bg_head = (uint8_t)((_bg_head + 1) % BATT_GAUGE_TREND_N);
    if (_bg_n < BATT_GAUGE_TREND_N)
        _bg_n++;
}

// Min and max of the samples inside the trend window, newest first. Stops at the
// first sample older than the window.
static void _bg_window(uint32_t now, uint16_t *mn, uint16_t *mx, uint8_t *count)
{
    *mn = 0xFFFF;
    *mx = 0;
    *count = 0;
    for (uint8_t i = 0; i < _bg_n; i++)
    {
        uint8_t idx = (uint8_t)((_bg_head + BATT_GAUGE_TREND_N - 1 - i) % BATT_GAUGE_TREND_N);
        if ((int32_t)(now - _bg_ms[idx]) > (int32_t)BATT_GAUGE_TREND_MS)
            break;
        if (_bg_mv[idx] < *mn)
            *mn = _bg_mv[idx];
        if (_bg_mv[idx] > *mx)
            *mx = _bg_mv[idx];
        (*count)++;
    }
}

static void _bg_full_update(uint32_t now, uint16_t mv, bool flat)
{
    if (_bg_full)
    {
        if (mv < BATT_GAUGE_MV_FULL_CLEAR)
        {
            _bg_full = false;
            _bg_full_track = false;
            _bg_state = BATT_STATE_UNKNOWN;
            _bg_display = _bg_pct_from_mv(mv);
        }
        return;
    }

    bool fullish = (mv >= BATT_GAUGE_MV_FULL) ||
                   (flat && mv >= BATT_GAUGE_MV_FLAT_FULL);
    if (!fullish)
    {
        _bg_full_track = false;
        return;
    }
    if (!_bg_full_track)
    {
        _bg_full_track = true;
        _bg_full_since = now;
        return;
    }
    if ((int32_t)(now - _bg_full_since) >= (int32_t)BATT_GAUGE_FULL_MS)
        _bg_full = true;
}

// One cell sample. Every sample feeds the trend; the class is kept for the
// telemetry record's at=eof tag, not for the gauge.
void battery_gauge_note(uint16_t mv, uint8_t sample_class)
{
    (void)sample_class;
    if (mv == 0)
        return;

    uint32_t now = millis();
    uint8_t old_state = _bg_state;
    int old_display = _bg_display;
    _bg_push(now, mv);

    uint16_t mn, mx;
    uint8_t count;
    _bg_window(now, &mn, &mx, &count);
    _bg_win_min = mn;
    _bg_win_max = mx;
    _bg_win_n = count;
    bool trend = (count >= 3 && (uint16_t)(mx - mn) >= BATT_GAUGE_TREND_MV);
    bool flat = (count >= 3 && (uint16_t)(mx - mn) < BATT_GAUGE_TREND_MV);

    _bg_full_update(now, mv, flat);
    if (_bg_full)
    {
        _bg_state = BATT_STATE_FULL;
        _bg_display = 100;
        _bg_log_change(old_state, old_display, mv, mn, mx);
        return;
    }

    int instant = _bg_pct_from_mv(mv);
    if (_bg_display < 0)
        _bg_display = instant;

    if (trend)
    {
        if (mv >= mx - BATT_GAUGE_EDGE_MV)
        {
            // Higher high: charging, and the percentage may rise.
            _bg_state = BATT_STATE_CHARGING;
            _bg_display = instant;
        }
        else if (mv <= mn + BATT_GAUGE_EDGE_MV)
        {
            // Lower low: discharging, keep the lowest value.
            _bg_state = BATT_STATE_DISCHARGING;
            if (instant < _bg_display)
                _bg_display = instant;
        }
        // In the middle of the window: hold the state and the percentage.
    }
    else if (flat)
    {
        // No trend for a full window: the state ends, the percentage holds. This
        // is what stops a single end-of-track rebound from claiming "charging"
        // for the rest of the session.
        _bg_state = BATT_STATE_UNKNOWN;
    }

    _bg_log_change(old_state, old_display, mv, mn, mx);
}

// Held display value, -1 until the first sample.
int battery_gauge_percent()
{
    return _bg_display;
}

// "unknown" | "discharging" | "charging" | "full"
const char *battery_gauge_state()
{
    switch (_bg_state)
    {
    case BATT_STATE_DISCHARGING:
        return "discharging";
    case BATT_STATE_CHARGING:
        return "charging";
    case BATT_STATE_FULL:
        return "full";
    default:
        return "unknown";
    }
}

// Short code for the telemetry record: dis | chg | full | unk.
const char *battery_gauge_state_code()
{
    return _bg_state_code(_bg_state);
}

// Range of the 10 minute trend window, 0 until three samples are in it.
uint16_t battery_gauge_window_mv()
{
    return (_bg_win_n >= 3) ? (uint16_t)(_bg_win_max - _bg_win_min) : 0;
}

// Instant value from one sample, for the telemetry `soc=` field. No trend and no
// hold: the log wants the sample, the page wants the held value.
int battery_gauge_soc(uint32_t mv)
{
    return _bg_pct_from_mv(mv);
}

#endif // SERVICE_BATTERY_GAUGE
