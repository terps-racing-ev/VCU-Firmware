#ifndef EEPROM_H
#define EEPROM_H

#include <stdint.h>

#define EEPROM_VARIABLE_COUNT 256U

typedef enum
{
  EEPROM_OK = 0,
  EEPROM_NOT_FOUND,
  EEPROM_INVALID_ARGUMENT,
  EEPROM_NOT_INITIALIZED,
  EEPROM_FLASH_ERROR,
  EEPROM_BUSY
} EEPROM_StatusTypeDef;

/*
 * Flash-backed virtual variables with 16-bit addresses and values. Valid
 * addresses are 0..EEPROM_VARIABLE_COUNT-1. Sectors 9 and 10
 * (0x080A0000..0x080DFFFF) must be kept
 * exclusively for this driver. Linker scripts are unchanged; init checks the
 * firmware load addresses for overlap. Do not place other storage in these
 * sectors. Programming assumes a 2.7-3.6 V supply.
 *
 * Call EEPROM_Init() after HAL_Init(), before reading or writing. It restores
 * committed values and initializes empty storage. Unknown nonempty storage
 * returns EEPROM_FLASH_ERROR instead of being automatically formatted.
 *
 * Call EEPROM_Init() only when no reads or writes are in progress. Reads can
 * run concurrently with a write and see the previous cached value until the
 * new value is published. Serialize init and writes against other flash users.
 * Use from task/startup context, never from an ISR. Flash erase/program
 * operations stall flash execution on the STM32F405.
 * After EEPROM_FLASH_ERROR, call EEPROM_Init() before retrying an operation.
 * An interrupted/failed write may have committed; read back after reinit.
 */
EEPROM_StatusTypeDef EEPROM_Init(void);

/* On failure, *value is unchanged. Unwritten variables return NOT_FOUND. */
EEPROM_StatusTypeDef EEPROM_ReadVariable(uint16_t virtualAddress, uint16_t *value);

/*
 * Writes are synchronous. Unchanged values do not consume flash writes.
 * All 16-bit values are valid. Retry EEPROM_BUSY after the active write ends.
 */
EEPROM_StatusTypeDef EEPROM_WriteVariable(uint16_t virtualAddress, uint16_t value);

#endif /* EEPROM_H */
