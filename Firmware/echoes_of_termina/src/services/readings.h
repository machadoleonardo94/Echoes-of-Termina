#if !defined(SERVICE_READINGS)
#define SERVICE_READINGS

#include "shared/dependencies.h"

void read_adc();
void adc_sample_battery();

/*
ADC_ATTEN_DB_2_5
V(ADC)<1050mV
V_reg(max) = 4.2V
V(ADC)/V_reg <= 0.25
*/

// The button service used to live here (setup_button_interrupt() + check_button()
// with a shared press counter). It now has its own file — services/buttons.h —
// because that counter had grown four meanings on one button (1 = pause,
// 2 = WiFi, 3 = mode switch, long = show) and could not carry a second button.
// This file keeps the analog input only.

// One battery sample. Shared by read_adc() (serial, every 60 s) and telemetry.h
// (VOLT event, every 120 s) so there is exactly one ADC path, not two with
// slightly different calibration.
void adc_sample_battery()
{
    adcReading = analogRead(adc_input);
    adcVoltage = 4 * esp_adc_cal_raw_to_voltage(adcReading, &adc_cal);
}

void read_adc()
{
    static uint32_t lastUpdate = 0;
    static uint16_t last_logged_mv = 0;
    if (millis() - lastUpdate < 60000)
        return;
    lastUpdate = millis();
    adc_sample_battery();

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
