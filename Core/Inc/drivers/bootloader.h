#ifndef BOOTLOADER_H
#define BOOTLOADER_H

#include <stdint.h>

#define BOOTLOADER_DEFAULT_BOARD_ID 0U

uint8_t Bootloader_ReadBoardId(void);

#endif /* BOOTLOADER_H */
