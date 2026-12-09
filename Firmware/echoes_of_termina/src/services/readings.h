#if !defined(SERVICE_READINGS)
#define SERVICE_READINGS

#include "shared/dependencies.h"

void read_adc();
void adc_sample_battery();

/*
ADC1, 12 dB attenuation, eFuse-calibrated.
V1: one rail divider (0.25 x V), scale = 4.0.
V2/V3: rail and cell dividers (0.1852 x V), scale = 5.4.
The scale macros live in pinout.h so a board change is one edit.
*/

// The button service used to live here (setup_button_interrupt() + check_button()
// with a shared press counter). It now has its own file — services/buttons.h —
// because that counter had grown four meanings on one button (1 = pause,
// 2 = WiFi, 3 = mode switch, long = show) and could not carry a second button.
// This file keeps the analog input only.

// One power sample. Shared by read_adc() (serial, every 60 s) and telemetry.h
// (VOLT event, every 120 s) so there is exactly one ADC path, not two with
// slightly different calibration. V1 samples the rail only; V2/V3 also sample
// adc_cell when the pin is defined.
void adc_sample_battery()
{
    adcReading = analogRead(adc_rail);
    adcVoltage = (uint32_t)(ADC_RAIL_SCALE * esp_adc_cal_raw_to_voltage(adcReading, &adc_cal));
#if defined(adc_cell)
    adcCellReading = analogRead(adc_cell);
    adcCellVoltage = (uint32_t)(ADC_CELL_SCALE * esp_adc_cal_raw_to_voltage(adcCellReading, &adc_cal));
#endif
}

void read_adc()
{
    static uint32_t lastUpdate = 0;
    static uint16_t last_logged_mv = 0;
    if (millis() - lastUpdate < 60000)
        return;
    lastUpdate = millis();
    adc_sample_battery();
    // The 60 s line is the gauge's awake heartbeat: it runs with logging off too.
    // Standby samples are resting (radios down, player released); everything else
    // is loaded and only feeds the charge-direction slope.
    battery_gauge_note(battery_gauge_cell_mv(),
                       power_saving_standby_active() ? BATT_SAMPLE_RESTING
                                                     : BATT_SAMPLE_LOADED);

    // Silent while the radios are down. `millis()` keeps counting through light sleep
    // (the core advances the esp_timer by the sleep duration), so this line used to
    // fire once a minute for the entire standby session — 1440 lines a day for a
    // number that moves by tens of mV an hour. The telemetry VOLT record still
    // captures the trend; this line is for a human watching a bench.
    if (power_saving_standby_active())
        return;

    // And even awake, only when the reading actually moved: a stable rail repeating
    // the same value every minute is not information.
    if (last_logged_mv != 0 && abs((int)adcVoltage - (int)last_logged_mv) < 40)
        return;
    last_logged_mv = adcVoltage;
    LOG("[ADC] reading=%u voltage=%u mV\n",
        (unsigned)adcReading, (unsigned)adcVoltage);
}
#endif // SERVICE_READINGS
