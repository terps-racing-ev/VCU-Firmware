#ifndef CURR_SENSE_H
#define CURR_SENSE_H

#include <stdint.h>

/**
 * @brief Convert the VCU LV-current ADC sample to milliamps.
 *
 * Uses the ACS37012LLZATR-030B5 transfer function and the assumed 2:1
 * VOUT-to-ADC voltage divider defined in curr_sense.c.
 */
int32_t CurrSense_CalculateLV(uint16_t adc_value, uint32_t vref_mv);

/**
 * @brief Convert the VCU HV-current ADC sample to milliamps.
 *
 * Uses the DHAB S/124 channel 1 (low-range) transfer function and the
 * 10 kohm/10 kohm VOUT-to-ADC voltage divider defined in curr_sense.c.
 */
int32_t CurrSense_CalculateHV(uint16_t adc_value, uint32_t vref_mv);

#endif /* CURR_SENSE_H */
