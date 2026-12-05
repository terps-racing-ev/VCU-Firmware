#ifndef DATA_CAN_H
#define DATA_CAN_H

#include "cmsis_os.h"
#include <stdint.h>

/* ################# CAN IDs ###################*/
/* ## Config Messages ##*/
// CX             XX            XX
//  ^ cmd/reply    ^ board ID    ^ vaddr
#define CAN_CONFIG_CMD        0xC0
#define CAN_CONFIG_REPLY      0xC1

/* ## Debug Messages ##*/
// DX             XX            XX
//  ^ cmd/msg     ^ board ID    ^ action/debug id
#define CAN_DEBUG_CMD         0xD0
#define CAN_DEBUG_MSG         0xD1

/* ## Drive Messages ##*/
// E0             XX            XX
//  ^ drive msg   ^ board ID    ^ drive msg id
#define CAN_DRIVE_MSG         0xE0

#define DRIVE_MSG_HEARTBEAT   0x00  // u32 loop count, u16 loop delay ms (LE)
#define DRIVE_MSG_UPTIME      0x01  // u32 uptime ms (LE)

/* ################# OTHER SHIT ###################*/

typedef struct
{
  uint32_t id;
  uint8_t length;
  uint8_t data[8];
  bool is_standard;
} CAN_Message_t;

/* CAN Statistics Structure */
typedef struct {
    osMutexId_t mutex;              // For cross-task writes
    uint32_t tx_success_count;      // Successfully transmitted messages
    uint32_t tx_error_count;        // Failed transmissions
    uint32_t tx_queue_full_count;   // Times TX queue was full
    uint32_t rx_message_count;      // Received messages
    uint32_t rx_queue_full_count;   // Times RX queue was full
    uint32_t bus_off_count;         // CAN bus-off events
    uint32_t error_passive_count;   // Times interface entered error-passive state
    uint32_t recovery_count;        // Successful recovery attempts
    uint32_t rx_invalid_count;      // Invalid RX frames dropped
} CAN_Statistics_t;

extern CAN_Statistics_t ctrl_can_statistics;
extern CAN_Statistics_t daq_can_statistics;

typedef bool (*CAN_RxHandler)(const CAN_Message_t *message);

osStatus_t CAN_SendCTRLMsg(const CAN_Message_t *message);
osStatus_t CAN_SendDAQMsg(const CAN_Message_t *message);
void CAN_ResetStatistics(CAN_Statistics_t *stats);

#endif /* DATA_CAN_H */
