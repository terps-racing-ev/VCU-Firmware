#include "data/config.h"
#include "drivers/bootloader.h"
#include "cmsis_os.h"

uint8_t board_id;
static osMutexId_t config_mutex;

const Config_Value_t Config_Values[] = {
    // ID                            Default   Min   Max
    {CONFIG_DEFAULT_ADDR,               0,      0,     0},
    {CONFIG_CTRL_CAN_MANAGER_DELAY_MS,  10,     1,  1000},
    {CONFIG_DAQ_CAN_MANAGER_DELAY_MS,   10,     1,  1000},
    {CONFIG_CONFIG_MANAGER_DELAY_MS,    10,     1,  1000},
    {CONFIG_DEBUG_MODE,                  0,     0,     1},
    {CONFIG_DRIVE_MANAGER_DELAY_MS,     10,     1,  1000},

};
const uint8_t Config_Values_Size = (uint8_t)(sizeof(Config_Values)/sizeof(Config_Value_t));

/**
 * Create the config mutex, initialize EEPROM, and read the board ID.
 */
EEPROM_StatusTypeDef Config_Init(void)
{
    osMutexId_t mutex = osMutexNew(NULL);
    if (mutex == NULL) {
        return EEPROM_NOT_INITIALIZED;
    }

    EEPROM_StatusTypeDef status = EEPROM_Init();
    if (status != EEPROM_OK) {
        osMutexDelete(mutex);
        return status;
    }

    // Only time bootloader memory is read
    board_id = Bootloader_ReadBoardId();
    config_mutex = mutex;
    return EEPROM_OK;
}

/**
 * Read a variable from EEPROM, or its configured default if it is unwritten.
 */
EEPROM_StatusTypeDef Config_ReadVariable(uint8_t virtualAddress, uint16_t *value) 
{
    if (value == NULL) {
        return EEPROM_INVALID_ARGUMENT;
    }
    if (config_mutex == NULL || osMutexAcquire(config_mutex, osWaitForever) != osOK) {
        return EEPROM_NOT_INITIALIZED;
    }
    EEPROM_StatusTypeDef status = EEPROM_ReadVariable(virtualAddress, value);
    osMutexRelease(config_mutex);
    if (status != EEPROM_NOT_FOUND) {
        return status;
    }

    for (int i = 0; i < Config_Values_Size; i++) {
        if (Config_Values[i].virtual_address == virtualAddress) {
            *value = Config_Values[i].default_value;
            return EEPROM_OK;
        }
    }

    return EEPROM_NOT_FOUND;
}

/**
 * Write a configured variable to EEPROM after checking its allowed range.
 */
EEPROM_StatusTypeDef Config_WriteVariable(uint8_t virtualAddress, uint16_t value) {

    for (int i = 0; i < Config_Values_Size; i++) {
        if (Config_Values[i].virtual_address == virtualAddress) {
            if (Config_Values[i].min_value > value || Config_Values[i].max_value < value) {
                return EEPROM_INVALID_ARGUMENT;
            } else {
                if (config_mutex == NULL || osMutexAcquire(config_mutex, osWaitForever) != osOK) {
                    return EEPROM_NOT_INITIALIZED;
                }
                EEPROM_StatusTypeDef status = EEPROM_WriteVariable(virtualAddress, value);
                osMutexRelease(config_mutex);
                return status;
            }
        }
    }

    return EEPROM_NOT_FOUND;
}
