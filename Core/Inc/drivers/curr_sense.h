#ifndef CURR_SENSE_H
#define CURR_SENSE_H

#include <stdint.h>

/**
 * @brief Convert the VCU LV-current ADC sample to milliamps.
 *
 * Uses the HVC low-range DHAB S/124 transfer function. The constants in
 * curr_sense.c must be verified against the VCU sensor and divider.
 */
int32_t CurrSense_CalculateLV(uint16_t adc_value, uint32_t vref_mv);

/**
 * @brief Convert the VCU HV-current ADC sample to milliamps.
 *
 * Uses the HVC high-range DHAB S/124 transfer function. The constants in
 * curr_sense.c must be verified against the VCU sensor and divider.
 */
int32_t CurrSense_CalculateHV(uint16_t adc_value, uint32_t vref_mv);

#endif /* CURR_SENSE_H */
