#include "drivers/curr_sense.h"

#include <limits.h>

//Assumes the same DHAB S/124 current sensor from HVC, check if this applies to vcu
/*
 * Initial values recreated from the HVC DHAB S/124 implementation:
 * https://www.lem.com/sites/default/files/products_datasheets/dhab_s124_v5.pdf
 *
 * These describe the sensor output before the MCU ADC:
 *   current_mA = (sensor_output_uV - zero_uV) * 1000 / sensitivity_uV_per_A
 */
#define CURR_SENSE_ADC_COUNTS 4096LL
#define CURR_SENSE_ZERO_OUTPUT_UV 2500000LL

#define CURR_SENSE_LV_DIVIDER_NUM 2001003LL
#define CURR_SENSE_LV_DIVIDER_DEN 1000000LL
#define CURR_SENSE_LV_SENSITIVITY_UV_PER_A 26700LL

#define CURR_SENSE_HV_DIVIDER_NUM 2002004LL
#define CURR_SENSE_HV_DIVIDER_DEN 1000000LL
#define CURR_SENSE_HV_SENSITIVITY_UV_PER_A 4000LL

/* Matches the HVC sign convention. Set to 0 if VCU positive current is reversed. */
#define CURR_SENSE_FLIP_DIRECTION 1

static int32_t CurrSense_Convert(
    uint16_t adc_value,
    uint32_t vref_mv,
    int64_t divider_num,
    int64_t divider_den,
    int64_t sensitivity_uv_per_a)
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
        ((sensor_output_uv - CURR_SENSE_ZERO_OUTPUT_UV) * 1000LL) /
        sensitivity_uv_per_a;

#if CURR_SENSE_FLIP_DIRECTION
    current_ma = -current_ma;
#endif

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
        CURR_SENSE_LV_SENSITIVITY_UV_PER_A);
}

int32_t CurrSense_CalculateHV(uint16_t adc_value, uint32_t vref_mv)
{
    return CurrSense_Convert(
        adc_value,
        vref_mv,
        CURR_SENSE_HV_DIVIDER_NUM,
        CURR_SENSE_HV_DIVIDER_DEN,
        CURR_SENSE_HV_SENSITIVITY_UV_PER_A);
}