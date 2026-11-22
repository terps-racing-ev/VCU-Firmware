#include "drivers/curr_sense.h"

#include <limits.h>

/*
 * LV current sensor: Allegro ACS37012LLZATR-030B5
 * Vout gets scaled down to ADC level before passing to ADC
 *
 * HV current sensor: LEM DHAB S/124 channel 1 (low-range), recreated from HVC:
 * https://www.lem.com/sites/default/files/products_datasheets/dhab_s124_v5.pdf
 *   - Bidirectional +/-75 A measuring range
 *   - 2.5 V nominal output at 0 A
 *   - 26.7 mV/A nominal sensitivity
 *   - 10 kohm/10 kohm divider from the 5 V sensor output to the STM32 ADC
 *
 * Both conversions use:
 *   current_mA = (sensor_output_uV - zero_uV) * 1000 / sensitivity_uV_per_A
 */
#define CURR_SENSE_ADC_COUNTS 4096LL

#define CURR_SENSE_LV_ZERO_OUTPUT_UV 2500000LL
#define CURR_SENSE_LV_SENSITIVITY_UV_PER_A 66700LL
#define CURR_SENSE_LV_DIVIDER_NUM 2LL
#define CURR_SENSE_LV_DIVIDER_DEN 1LL
#define CURR_SENSE_LV_FLIP_DIRECTION 0

#define CURR_SENSE_HV_ZERO_OUTPUT_UV 2500000LL
#define CURR_SENSE_HV_DIVIDER_NUM 2LL
#define CURR_SENSE_HV_DIVIDER_DEN 1LL
#define CURR_SENSE_HV_SENSITIVITY_UV_PER_A 26700LL
#define CURR_SENSE_HV_FLIP_DIRECTION 1

static int32_t CurrSense_Convert(
    uint16_t adc_value,
    uint32_t vref_mv,
    int64_t divider_num,
    int64_t divider_den,
    int64_t zero_output_uv,
    int64_t sensitivity_uv_per_a,
    int flip_direction)
{
    int64_t adc_pin_uv;
    int64_t sensor_output_uv;
    int64_t current_ma;

    if (vref_mv == 0U || divider_den == 0LL || sensitivity_uv_per_a == 0LL) {
        return 0;
    }

    adc_pin_uv =
        ((int64_t)adc_value * (int64_t)vref_mv * 1000LL) /
        CURR_SENSE_ADC_COUNTS;
    sensor_output_uv = (adc_pin_uv * divider_num) / divider_den;
    current_ma =
        ((sensor_output_uv - zero_output_uv) * 1000LL) /
        sensitivity_uv_per_a;

    if (flip_direction != 0) {
        current_ma = -current_ma;
    }

    if (current_ma > INT32_MAX) {
        current_ma = INT32_MAX;
    } else if (current_ma < INT32_MIN) {
        current_ma = INT32_MIN;
    }

    return (int32_t)current_ma;
}

int32_t CurrSense_CalculateLV(uint16_t adc_value, uint32_t vref_mv)
{
    return CurrSense_Convert(
        adc_value,
        vref_mv,
        CURR_SENSE_LV_DIVIDER_NUM,
        CURR_SENSE_LV_DIVIDER_DEN,
        CURR_SENSE_LV_ZERO_OUTPUT_UV,
        CURR_SENSE_LV_SENSITIVITY_UV_PER_A,
        CURR_SENSE_LV_FLIP_DIRECTION);
}

int32_t CurrSense_CalculateHV(uint16_t adc_value, uint32_t vref_mv)
{
    return CurrSense_Convert(
        adc_value,
        vref_mv,
        CURR_SENSE_HV_DIVIDER_NUM,
        CURR_SENSE_HV_DIVIDER_DEN,
        CURR_SENSE_HV_ZERO_OUTPUT_UV,
        CURR_SENSE_HV_SENSITIVITY_UV_PER_A,
        CURR_SENSE_HV_FLIP_DIRECTION);
}
