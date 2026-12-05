#ifndef DATA_CONFIG_H
#define DATA_CONFIG_H

#include "drivers/eeprom.h"

/* ############ CONFIG VARIABLES ############## */
/* Add an address for each variable, then add to Config_Values (in config.c) */

#define CONFIG_DEFAULT_VALUE    0U

#define CONFIG_DEFAULT_ADDR                 0
#define CONFIG_CTRL_CAN_MANAGER_DELAY_MS    1
#define CONFIG_DAQ_CAN_MANAGER_DELAY_MS     2
#define CONFIG_CONFIG_MANAGER_DELAY_MS      3
#define CONFIG_DEBUG_MODE                   4
#define CONFIG_DRIVE_MANAGER_DELAY_MS       5

/* ############ OTHER SHIT ############## */

// Read by config manager
extern uint8_t board_id;

typedef struct {
    uint8_t virtual_address;
    uint16_t default_value;
    uint16_t min_value;
    uint16_t max_value;
} Config_Value_t;

extern const Config_Value_t Config_Values[];

EEPROM_StatusTypeDef Config_Init(void);
EEPROM_StatusTypeDef Config_ReadVariable(uint8_t virtualAddress, uint16_t *value);
EEPROM_StatusTypeDef Config_WriteVariable(uint8_t virtualAddress, uint16_t value);

#endif /* DATA_CONFIG_H */
