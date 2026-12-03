#ifndef CM200DZ_H
#define CM200DZ_H

#include <stdbool.h>
#include <stdint.h>

#include "data/can.h"

/*
 * Cascadia CM200DZ inverter CAN driver.
 *
 * All inverter messages use 11-bit standard IDs and little-endian fields.
 */

/* ## TX (VCU -> inverter) ## */
#define CM200DZ_ID_TORQUE_COMMAND   0x0C0U  // 10 ms periodic
#define CM200DZ_ID_PARAM_READ_WRITE 0x0C1U  // on demand
#define CM200DZ_ID_CURRENT_LIMIT    0x202U  // on demand

/* ## RX (inverter -> VCU) ## */
#define CM200DZ_ID_MOTOR_POSITION   0x0A5U
#define CM200DZ_ID_FAULT_CODES      0x0ABU
#define CM200DZ_ID_FIRMWARE_INFO    0x0AEU
#define CM200DZ_ID_HIGH_SPEED       0x0B0U
#define CM200DZ_ID_PARAM_RESPONSE   0x0C2U

/* Parameter address that clears inverter faults when written with 0. */
#define CM200DZ_PARAM_CLEAR_FAULTS  20U

/*
 * Firmware versions, as the Software Version field of 0x0AE reports them.
 *
 * The manual writes versions as four hex digits ("651E", "652E"), so the
 * driver compares the raw 16-bit field against 0x65XX values. Confirm this
 * against a real inverter before relying on the gate.
 */
#define CM200DZ_FW_GEN5             0x6500U  // first Gen 5 (65XX) release
#define CM200DZ_FW_CONT_VAR_PWM     0x6526U  // Continuously Variable PWM added

/*
 * ## EEPROM parameters (manual appendix A) ##
 *
 * Values are CAN parameter addresses for 0x0C1/0x0C2. Units are the raw
 * units the inverter stores, e.g. _X10 means "real value times 10".
 *
 * The inverter only accepts writes while the motor is disabled. Most
 * parameters take effect after the inverter's power is cycled.
 *
 * "FW" is the minimum firmware for that parameter. Where the manual names no
 * version, the parameter is part of the Gen 5 (65XX) firmware the manual
 * covers, so CM200DZ_FW_GEN5 applies.
 */
typedef enum
{
    /* A.1 Motor configuration                                FW */
    CM200DZ_EEPROM_MOTOR_TYPE                   = 0x096, // GEN5
    CM200DZ_EEPROM_RESOLVER_PWM_DELAY           = 0x097, // GEN5
    CM200DZ_EEPROM_GAMMA_ADJUST_DEG_X10         = 0x098, // GEN5
    CM200DZ_EEPROM_SIN_OFFSET_ADC               = 0x09C, // GEN5
    CM200DZ_EEPROM_COS_OFFSET_ADC               = 0x09D, // GEN5
    CM200DZ_EEPROM_DCLINK_FW_REG_USE            = 0x11E, // GEN5, catalog motors only
    CM200DZ_EEPROM_SELF_SENSE_ASSIST_ENABLED    = 0x0FB, // GEN5, only on Cascadia's advice

    /* A.2 System configuration */
    CM200DZ_EEPROM_SERIAL_NUMBER                = 0x0AE, // GEN5
    CM200DZ_EEPROM_PRECHARGE_BYPASSED           = 0x08C, // GEN5
    CM200DZ_EEPROM_RUN_MODE                     = 0x08E, // GEN5, 0 torque / 1 speed
    CM200DZ_EEPROM_INV_CMD_MODE                 = 0x08F, // GEN5, 0 CAN / 1 VSM
    CM200DZ_EEPROM_KEY_SWITCH_MODE              = 0x095, // GEN5
    CM200DZ_EEPROM_DISCHARGE_ENABLE             = 0x0AD, // GEN5
    CM200DZ_EEPROM_RELAY_OUTPUT_STATE           = 0x0AA, // GEN5

    /* A.3 Continuous Variable PWM */
    CM200DZ_EEPROM_PWM_NOMINAL_FREQ_KHZ         = 0x0F1, // CONT_VAR_PWM
    CM200DZ_EEPROM_PWM_MIN_VAR_FREQ_KHZ         = 0x0F6, // CONT_VAR_PWM
    CM200DZ_EEPROM_PWM_MAX_VAR_FREQ_KHZ         = 0x0F7, // CONT_VAR_PWM
    CM200DZ_EEPROM_PWM_STALL_FREQ_KHZ           = 0x0F5, // CONT_VAR_PWM
    CM200DZ_EEPROM_PWM_VAR_FREQ_MODE            = 0x0FA, // CONT_VAR_PWM
    CM200DZ_EEPROM_PWM_VAR_DWELL_RATE_X3MS      = 0x0F8, // CONT_VAR_PWM

    /* A.4 CAN configuration */
    CM200DZ_EEPROM_CAN_ID_OFFSET                = 0x08D, // GEN5
    CM200DZ_EEPROM_CAN_EXTENDED_MSG_ID          = 0x090, // GEN5
    CM200DZ_EEPROM_CAN_J1939_OPTION_ACTIVE      = 0x0AB, // GEN5
    CM200DZ_EEPROM_CAN_OBD2_ENABLE              = 0x0B1, // GEN5
    CM200DZ_EEPROM_CAN_BMS_LIMIT_ENABLE         = 0x0B2, // GEN5
    CM200DZ_EEPROM_CAN_COMMAND_MESSAGE_ACTIVE   = 0x092, // GEN5
    CM200DZ_EEPROM_CAN_BIT_RATE_KBPS            = 0x093, // GEN5, 125/250/500/1000
    CM200DZ_EEPROM_CAN_ACTIVE_MSGS              = 0x094, // GEN5, 32-bit, use PackActiveMsgsWrite
    CM200DZ_EEPROM_CAN_FAST_MSG_RATE_MS         = 0x0EB, // GEN5
    CM200DZ_EEPROM_CAN_SLOW_MSG_RATE_MS         = 0x0EC, // GEN5
    CM200DZ_EEPROM_CAN_DIAG_DATA_TX_ACTIVE      = 0x09E, // GEN5
    CM200DZ_EEPROM_CAN_INV_ENABLE_SWITCH_ACTIVE = 0x09F, // GEN5
    CM200DZ_EEPROM_CAN_TIMEOUT_X3MS             = 0x0AC, // GEN5
    CM200DZ_EEPROM_CAN_SLAVE_CMD_ID             = 0x0E9, // GEN5, 0 or 0x022-0x7FD
    CM200DZ_EEPROM_CAN_SLAVE_DIR                = 0x0EA, // GEN5
    CM200DZ_EEPROM_CAN_DEBOUNCE_COUNTER_MAX     = 0x0EE, // GEN5
    CM200DZ_EEPROM_CAN_DEBOUNCE_UP_COUNT        = 0x0EF, // GEN5
    CM200DZ_EEPROM_CAN_DEBOUNCE_DOWN_COUNT      = 0x0F0, // GEN5

    /* A.5 Current */
    CM200DZ_EEPROM_IQ_LIMIT_A_X10               = 0x064, // GEN5
    CM200DZ_EEPROM_ID_LIMIT_A_X10               = 0x065, // GEN5

    /* A.6 Voltage and flux */
    CM200DZ_EEPROM_DC_VOLT_LIMIT_V_X10          = 0x066, // GEN5
    CM200DZ_EEPROM_DC_VOLT_HYST_V_X10           = 0x067, // GEN5
    CM200DZ_EEPROM_DC_UNDERVOLT_THRESH_V_X10    = 0x068, // GEN5
    CM200DZ_EEPROM_VEH_FLUX_WB_X1000            = 0x06A, // GEN5

    /* A.7 Temperature */
    CM200DZ_EEPROM_INV_OVERTEMP_LIMIT_C_X10     = 0x070, // GEN5
    CM200DZ_EEPROM_MTR_OVERTEMP_LIMIT_C_X10     = 0x071, // GEN5
    CM200DZ_EEPROM_RTD_SELECTION                = 0x0CB, // GEN5

    /* A.8 Accelerator and torque */
    CM200DZ_EEPROM_ACCEL_PEDAL_FLIPPED          = 0x084, // GEN5
    CM200DZ_EEPROM_PEDAL_LO_V_X100              = 0x078, // GEN5
    CM200DZ_EEPROM_ACCEL_MIN_V_X100             = 0x079, // GEN5
    CM200DZ_EEPROM_COAST_LO_V_X100              = 0x07A, // GEN5
    CM200DZ_EEPROM_COAST_HI_V_X100              = 0x07B, // GEN5
    CM200DZ_EEPROM_ACCEL_MAX_V_X100             = 0x07C, // GEN5
    CM200DZ_EEPROM_PEDAL_HI_V_X100              = 0x07D, // GEN5
    CM200DZ_EEPROM_MOTOR_TORQUE_LIMIT_NM_X10    = 0x081, // GEN5
    CM200DZ_EEPROM_REGEN_TORQUE_LIMIT_NM_X10    = 0x082, // GEN5
    CM200DZ_EEPROM_TORQUE_RATE_LIMIT_NM_X10     = 0x0A8, // GEN5
    CM200DZ_EEPROM_FULL_TORQUE_TEMP_C_X10       = 0x073, // GEN5
    CM200DZ_EEPROM_ZERO_TORQUE_TEMP_C_X10       = 0x072, // GEN5

    /* A.9 Speed */
    CM200DZ_EEPROM_MOTOR_OVERSPEED_RPM          = 0x06F, // GEN5
    CM200DZ_EEPROM_MAX_SPEED_RPM                = 0x080, // GEN5
    CM200DZ_EEPROM_REGEN_FADE_SPEED_RPM         = 0x07E, // GEN5
    CM200DZ_EEPROM_BREAK_SPEED_RPM              = 0x07F, // GEN5
    CM200DZ_EEPROM_SPEED_RATE_LIMIT_RPM_S       = 0x0A9, // GEN5

    /* A.10 PID regulators */
    CM200DZ_EEPROM_KP_TORQUE_X10000             = 0x0A4, // GEN5
    CM200DZ_EEPROM_KI_TORQUE_X10000             = 0x0A5, // GEN5
    CM200DZ_EEPROM_KD_TORQUE_X100               = 0x0A6, // GEN5
    CM200DZ_EEPROM_KLP_TORQUE_X10000            = 0x0A7, // GEN5
    CM200DZ_EEPROM_KP_SPEED_X100                = 0x0A0, // GEN5
    CM200DZ_EEPROM_KI_SPEED_X10000              = 0x0A1, // GEN5
    CM200DZ_EEPROM_KD_SPEED_X100                = 0x0A2, // GEN5
    CM200DZ_EEPROM_KLP_SPEED_X10000             = 0x0A3, // GEN5

    /* A.11 Shudder compensation */
    CM200DZ_EEPROM_SHUDDER_COMP_ENABLE          = 0x0BB, // GEN5
    CM200DZ_EEPROM_KP_SHUDDER_X100              = 0x0BC, // GEN5
    CM200DZ_EEPROM_TCLAMP_SHUDDER_NM_X10        = 0x0BD, // GEN5
    CM200DZ_EEPROM_SHUDDER_FILTER_FREQ_HZ_X10   = 0x0BE, // GEN5
    CM200DZ_EEPROM_SHUDDER_SPEED_LO_RPM         = 0x0C0, // GEN5
    CM200DZ_EEPROM_SHUDDER_SPEED_HI_RPM         = 0x0C1, // GEN5
    CM200DZ_EEPROM_SHUDDER_SPEED_FADE_RPM       = 0x0BF, // GEN5

    /* A.12 Brake (VSM mode) */
    CM200DZ_EEPROM_BRAKE_MODE                   = 0x0B4, // GEN5
    CM200DZ_EEPROM_BRAKE_SWITCH_BYPASSED        = 0x0C7, // GEN5
    CM200DZ_EEPROM_BRAKE_PEDAL_FLIPPED          = 0x0BA, // GEN5
    CM200DZ_EEPROM_BRAKE_LO_V_X100              = 0x0B5, // GEN5
    CM200DZ_EEPROM_BRAKE_MIN_V_X100             = 0x0B6, // GEN5
    CM200DZ_EEPROM_BRAKE_MAX_V_X100             = 0x0B7, // GEN5
    CM200DZ_EEPROM_BRAKE_HI_V_X100              = 0x0B8, // GEN5
    CM200DZ_EEPROM_BRAKE_THRESH_LO_V_X100       = 0x100, // GEN5
    CM200DZ_EEPROM_BRAKE_THRESH_HI_V_X100       = 0x101, // GEN5
    CM200DZ_EEPROM_REGEN_RAMP_RATE_S_X1000      = 0x0B9, // GEN5

    /* A.13 Active short circuit */
    CM200DZ_EEPROM_ASC_ENABLED                  = 0x11B, // GEN5
    CM200DZ_EEPROM_ASC_DELAY_US                 = 0x11C, // GEN5
    CM200DZ_EEPROM_ASC_USER_OFF                 = 0x11D  // GEN5
} CM200DZ_EepromParam_t;

typedef struct
{
    uint16_t address;
    int32_t min;                    // raw units, inclusive
    int32_t max;                    // raw units, inclusive
    uint16_t min_firmware;          // CM200DZ_FW_*
} CM200DZ_EepromInfo_t;

typedef enum
{
    CM200DZ_EEPROM_OK = 0,
    CM200DZ_EEPROM_UNKNOWN_PARAM,   // not in the appendix A table
    CM200DZ_EEPROM_OUT_OF_RANGE,    // outside the manual's value range
    CM200DZ_EEPROM_FIRMWARE_TOO_OLD,// inverter firmware predates the parameter
    CM200DZ_EEPROM_WRONG_FUNCTION   // CAN_ACTIVE_MSGS needs PackActiveMsgsWrite
} CM200DZ_EepromStatus_t;

typedef struct
{
    uint16_t address;               // 0 = inverter didn't recognize the address
    bool write_success;             // only meaningful for writes
    uint16_t value;                 // bytes 4-5
    uint16_t value_hi;              // bytes 6-7, only used by CAN_ACTIVE_MSGS
} CM200DZ_ParamResponse_t;

typedef struct
{
    uint16_t eeprom_version;        // project code, factory use
    uint16_t software_version;      // compare against CM200DZ_FW_*
    uint16_t date_mmdd;
    uint16_t date_yyyy;
} CM200DZ_FirmwareInfo_t;

typedef enum
{
    CM200DZ_DIRECTION_REVERSE = 0,
    CM200DZ_DIRECTION_FORWARD = 1
} CM200DZ_Direction_t;

typedef struct
{
    int16_t torque_nm_x10;          // commanded torque, 0.1 Nm
    int16_t speed_rpm;              // speed command, only used in speed mode
    CM200DZ_Direction_t direction;
    bool enable;                    // byte 5 bit 0
    bool speed_mode;                // byte 5 bit 2
    int16_t torque_limit_nm_x10;    // 0 = use the inverter's stored limit
} CM200DZ_TorqueCommand_t;

typedef struct
{
    uint16_t discharge_limit_a;     // DCL
    uint16_t charge_limit_a;        // CCL
} CM200DZ_CurrentLimit_t;

typedef struct
{
    int16_t motor_speed_rpm;
} CM200DZ_MotorPosition_t;

typedef struct
{
    uint32_t post_faults;
    uint32_t run_faults;
} CM200DZ_FaultCodes_t;

typedef struct
{
    int16_t torque_command_nm_x10;
    int16_t torque_feedback_nm_x10;
    int16_t motor_speed_rpm;
    int16_t dc_bus_voltage_v_x10;
} CM200DZ_HighSpeed_t;

void CM200DZ_PackTorqueCommand(const CM200DZ_TorqueCommand_t *cmd, CAN_Message_t *msg);
void CM200DZ_PackParamWrite(uint16_t address, uint16_t value, CAN_Message_t *msg);
void CM200DZ_PackClearFaults(CAN_Message_t *msg);
void CM200DZ_PackCurrentLimit(const CM200DZ_CurrentLimit_t *limit, CAN_Message_t *msg);

bool CM200DZ_UnpackMotorPosition(const CAN_Message_t *msg, CM200DZ_MotorPosition_t *out);
bool CM200DZ_UnpackFaultCodes(const CAN_Message_t *msg, CM200DZ_FaultCodes_t *out);
bool CM200DZ_UnpackHighSpeed(const CAN_Message_t *msg, CM200DZ_HighSpeed_t *out);

/* ## EEPROM parameters ## */
bool CM200DZ_GetEepromInfo(uint16_t address, CM200DZ_EepromInfo_t *out);
void CM200DZ_PackParamRead(uint16_t address, CAN_Message_t *msg);
CM200DZ_EepromStatus_t CM200DZ_PackEepromWrite(uint16_t address, int32_t value,
                                               uint16_t firmware_version,
                                               CAN_Message_t *msg);
CM200DZ_EepromStatus_t CM200DZ_PackActiveMsgsWrite(uint16_t lo_word, uint16_t hi_word,
                                                   uint16_t firmware_version,
                                                   CAN_Message_t *msg);
bool CM200DZ_UnpackParamResponse(const CAN_Message_t *msg, CM200DZ_ParamResponse_t *out);
bool CM200DZ_UnpackFirmwareInfo(const CAN_Message_t *msg, CM200DZ_FirmwareInfo_t *out);

#endif /* CM200DZ_H */
