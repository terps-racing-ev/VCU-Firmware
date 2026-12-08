#ifndef DEBUG_MANAGER_H
#define DEBUG_MANAGER_H

#include "data/can.h"
#include "stm32f4xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

/* Debug command modes (CAN_DEBUG_CMD, data byte 0). */
typedef enum {
    DEBUG_MODE_OFF = 0,
    DEBUG_MODE_SNAPSHOT = 1,
    DEBUG_MODE_PERIODIC = 2
} DebugMode;

/* Selectable telemetry groups (CAN_DEBUG_CMD, data byte 1). */
#define DEBUG_GROUP_DIGITAL    (1U << 0)
#define DEBUG_GROUP_ANALOG     (1U << 1)
#define DEBUG_GROUP_CONVERTED  (1U << 2)
#define DEBUG_GROUP_EFUSE      (1U << 3)
#define DEBUG_GROUP_PWM        (1U << 4)
#define DEBUG_GROUP_ALL        (DEBUG_GROUP_DIGITAL | DEBUG_GROUP_ANALOG | \
                                DEBUG_GROUP_CONVERTED | DEBUG_GROUP_EFUSE | \
                                DEBUG_GROUP_PWM)

#define DEBUG_DEFAULT_PERIOD_MS 50U
#define DEBUG_MIN_PERIOD_MS     20U
#define DEBUG_MAX_PERIOD_MS     10000U

/* CAN_DEBUG_CMD/CAN_DEBUG_REPLY low-byte subtypes. */
typedef enum {
    DEBUG_COMMAND_TELEMETRY = 0x00,
    DEBUG_COMMAND_DRS_PWM = 0x01
} DebugCommandType;

/*
 * Extended debug command ID:
 *   [23:16] CAN_DEBUG_CMD, [15:8] board ID, [7:0] 0
 *
 * Command payload (5 bytes):
 *   byte 0: DebugMode
 *   byte 1: group mask; zero selects DEBUG_GROUP_ALL
 *   byte 2: periodic interval LSB in milliseconds
 *   byte 3: periodic interval MSB in milliseconds
 *   byte 4: caller token echoed in the reply
 *
 * DEBUG_MODE_SNAPSHOT sends the selected groups once and returns to OFF.
 * DEBUG_MODE_PERIODIC sends immediately, then at the requested interval.
 * A zero periodic interval selects DEBUG_DEFAULT_PERIOD_MS.
 * Telemetry and replies are sent on CTRL CAN.
 */

/*
 * Temporary DRS control command:
 *   ID: [23:16] CAN_DEBUG_CMD, [15:8] board ID, [7:0] 0x01
 *   payload: [enabled, duty_permille_le16, token]
 *
 * Reply:
 *   ID: [23:16] CAN_DEBUG_REPLY, [15:8] board ID, [7:0] 0x01
 *   payload: [token, result, applied_enabled, applied_duty_permille_le16]
 *
 * Valid enabled values are 0 and 1, and duty is limited to 0..1000. An
 * enabled command is automatically disabled after 10 seconds unless another
 * debug DRS command renews it. A normal firmware IO_SetDRSPWM() call cancels
 * the debug timeout and takes persistent ownership of the output.
 */

/* CAN_DEBUG_DATA low-byte telemetry subtype. */
typedef enum {
    DEBUG_DATA_HEADER = 0x00,
    DEBUG_DATA_DIGITAL = 0x01,
    DEBUG_DATA_ANALOG_0 = 0x10,
    DEBUG_DATA_ANALOG_1 = 0x11,
    DEBUG_DATA_ANALOG_2 = 0x12,
    DEBUG_DATA_VOLTAGES = 0x20,
    DEBUG_DATA_CURRENTS = 0x21,
    DEBUG_DATA_EFUSE_BATT_FAN_L = 0x30,
    DEBUG_DATA_EFUSE_BATT_FAN_R = 0x31,
    DEBUG_DATA_EFUSE_RAD_FAN = 0x32,
    DEBUG_DATA_EFUSE_PUMP = 0x33,
    DEBUG_DATA_EFUSE_DRS = 0x34,
    DEBUG_DATA_DRS_PWM = 0x40
} DebugDataType;

/*
 * Reply ID:
 *   [23:16] CAN_DEBUG_REPLY, [15:8] board ID, [7:0] 0
 * Reply payload:
 *   [token, result, mode, groups, period_ms_le16]
 * Result values: 0 OK, 1 bad length, 2 bad mode, 3 bad group mask,
 *                4 bad period, 5 debug manager not initialized,
 *                6 bad enable, 7 bad duty, 8 output apply failed.
 *
 * Telemetry ID:
 *   [23:16] CAN_DEBUG_DATA, [15:8] board ID, [7:0] DebugDataType
 * Every telemetry payload begins with an 8-bit snapshot sequence number.
 * Multi-byte values are little-endian.
 *
 * HEADER:
 *   [sequence, mode, groups, protocol_version, frame_count]
 * DIGITAL:
 *   [sequence, digital_inputs_le16, digital_outputs_le16]
 *   input bits:  0 RTD, 1 BSPD latched, 2 BSPD fault, 3 IMD latched,
 *                4 BMS latched, 5 SDC post raw, 6 SDC post ILS,
 *                7 SDC post buttons.
 *   output bits: 0 TSSI green, 1 TSSI red, 2 brake light, 3 buzzer,
 *                4 data rail enable, 5 data rail diagnostic enable,
 *                6 RTM lamp check.
 * ANALOG_0:
 *   [sequence, APPS1_raw_le16, APPS2_raw_le16, front_brake_raw_le16]
 * ANALOG_1:
 *   [sequence, rear_brake_raw_le16, input_12V_raw_le16,
 *    output_5V_raw_le16]
 * ANALOG_2:
 *   [sequence, data_rail_raw_le16, LV_current_raw_le16,
 *    HV_current_raw_le16]
 * VOLTAGES:
 *   [sequence, input_12V_mV_le24, output_5V_mV_le24]
 * CURRENTS:
 *   [sequence, LV_current_mA_signed_le24, HV_current_mA_signed_le24]
 * EFUSE_*:
 *   [sequence, state, current_raw_le16, current_mA_signed_le32]
 *   state bits: 0..2 EFuseStatus, 3 command, 4 output enabled,
 *               5 diagnostic enabled, 6 fault latched,
 *               7 current configuration valid.
 * DRS_PWM:
 *   [sequence, duty_permille_le16]
 */

HAL_StatusTypeDef Debug_Manager_Init(void);
void Debug_Manager_Task(void *argument);
bool Debug_RxHandler(const CAN_Message_t *message);

#endif /* DEBUG_MANAGER_H */
