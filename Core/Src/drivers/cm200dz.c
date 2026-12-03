#include "drivers/cm200dz.h"

#include <stddef.h>

#define CM200DZ_FRAME_LENGTH 8U

static void CM200DZ_PutU16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t) value;
    data[1] = (uint8_t) (value >> 8);
}

static uint16_t CM200DZ_GetU16(const uint8_t *data)
{
    return (uint16_t) ((uint16_t) data[0] | ((uint16_t) data[1] << 8));
}

static uint32_t CM200DZ_GetU32(const uint8_t *data)
{
    return (uint32_t) data[0]
           | ((uint32_t) data[1] << 8)
           | ((uint32_t) data[2] << 16)
           | ((uint32_t) data[3] << 24);
}

static void CM200DZ_StartFrame(CAN_Message_t *msg, uint32_t id)
{
    msg->id = id;
    msg->length = CM200DZ_FRAME_LENGTH;
    for (size_t i = 0; i < sizeof(msg->data); i++) {
        msg->data[i] = 0;
    }
}

static bool CM200DZ_IsFrame(const CAN_Message_t *msg, uint32_t id)
{
    return msg != NULL && msg->id == id && msg->length == CM200DZ_FRAME_LENGTH;
}

/* ################# TX ################# */

void CM200DZ_PackTorqueCommand(const CM200DZ_TorqueCommand_t *cmd, CAN_Message_t *msg)
{
    // 0-1 torque (0.1 Nm)   2-3 speed (rpm)   4 direction
    // 5 bit0 enable, bit2 speed mode           6-7 torque limit (0.1 Nm)
    CM200DZ_StartFrame(msg, CM200DZ_ID_TORQUE_COMMAND);

    CM200DZ_PutU16(&msg->data[0], (uint16_t) cmd->torque_nm_x10);
    CM200DZ_PutU16(&msg->data[2], (uint16_t) cmd->speed_rpm);
    msg->data[4] = (uint8_t) cmd->direction;
    msg->data[5] = (uint8_t) ((cmd->enable ? 1U : 0U)
                              | (cmd->speed_mode ? (1U << 2) : 0U));
    CM200DZ_PutU16(&msg->data[6], (uint16_t) cmd->torque_limit_nm_x10);
}



void CM200DZ_PackClearFaults(CAN_Message_t *msg)
{
    CM200DZ_PackParamWrite(CM200DZ_PARAM_CLEAR_FAULTS, 0, msg);
}

void CM200DZ_PackCurrentLimit(const CM200DZ_CurrentLimit_t *limit, CAN_Message_t *msg)
{
    // 0-1 discharge limit (A)   2-3 charge limit (A)
    CM200DZ_StartFrame(msg, CM200DZ_ID_CURRENT_LIMIT);

    CM200DZ_PutU16(&msg->data[0], limit->discharge_limit_a);
    CM200DZ_PutU16(&msg->data[2], limit->charge_limit_a);
}

/* ################# RX ################# */

bool CM200DZ_UnpackMotorPosition(const CAN_Message_t *msg, CM200DZ_MotorPosition_t *out)
{
    // 2-3 motor speed (rpm)
    if (out == NULL || !CM200DZ_IsFrame(msg, CM200DZ_ID_MOTOR_POSITION)) {
        return false;
    }

    out->motor_speed_rpm = (int16_t) CM200DZ_GetU16(&msg->data[2]);
    return true;
}

bool CM200DZ_UnpackFaultCodes(const CAN_Message_t *msg, CM200DZ_FaultCodes_t *out)
{
    // 0-3 POST faults   4-7 run faults
    if (out == NULL || !CM200DZ_IsFrame(msg, CM200DZ_ID_FAULT_CODES)) {
        return false;
    }

    out->post_faults = CM200DZ_GetU32(&msg->data[0]);
    out->run_faults = CM200DZ_GetU32(&msg->data[4]);
    return true;
}

bool CM200DZ_UnpackHighSpeed(const CAN_Message_t *msg, CM200DZ_HighSpeed_t *out)
{
    // 0-1 torque cmd (0.1 Nm)   2-3 torque feedback (0.1 Nm)
    // 4-5 motor speed (rpm)     6-7 DC bus voltage (0.1 V)
    if (out == NULL || !CM200DZ_IsFrame(msg, CM200DZ_ID_HIGH_SPEED)) {
        return false;
    }

    out->torque_command_nm_x10 = (int16_t) CM200DZ_GetU16(&msg->data[0]);
    out->torque_feedback_nm_x10 = (int16_t) CM200DZ_GetU16(&msg->data[2]);
    out->motor_speed_rpm = (int16_t) CM200DZ_GetU16(&msg->data[4]);
    out->dc_bus_voltage_v_x10 = (int16_t) CM200DZ_GetU16(&msg->data[6]);
    return true;
}

/* ################# EEPROM ################# */

#define CM200DZ_PARAM_WRITE_SUCCESS 1U

/* Ranges are from manual appendix A, in the inverter's raw units. */
#define P(addr, lo, hi, fw) { (uint16_t) (addr), (lo), (hi), (fw) }
#define G CM200DZ_FW_GEN5
#define V CM200DZ_FW_CONT_VAR_PWM

static const CM200DZ_EepromInfo_t CM200DZ_EepromTable[] = {
    /* A.1 Motor configuration */
    P(CM200DZ_EEPROM_MOTOR_TYPE,                   0,     255,   G),
    P(CM200DZ_EEPROM_RESOLVER_PWM_DELAY,           0,     6250,  G),
    P(CM200DZ_EEPROM_GAMMA_ADJUST_DEG_X10,         -3599, 3599,  G),
    P(CM200DZ_EEPROM_SIN_OFFSET_ADC,               0,     4096,  G),
    P(CM200DZ_EEPROM_COS_OFFSET_ADC,               0,     4096,  G),
    P(CM200DZ_EEPROM_DCLINK_FW_REG_USE,            0,     1,     G),
    P(CM200DZ_EEPROM_SELF_SENSE_ASSIST_ENABLED,    0,     1,     G),

    /* A.2 System configuration */
    P(CM200DZ_EEPROM_SERIAL_NUMBER,                0,     65535, G),
    P(CM200DZ_EEPROM_PRECHARGE_BYPASSED,           0,     1,     G),
    P(CM200DZ_EEPROM_RUN_MODE,                     0,     1,     G),
    P(CM200DZ_EEPROM_INV_CMD_MODE,                 0,     1,     G),
    P(CM200DZ_EEPROM_KEY_SWITCH_MODE,              0,     1,     G),
    P(CM200DZ_EEPROM_DISCHARGE_ENABLE,             0,     2,     G),
    P(CM200DZ_EEPROM_RELAY_OUTPUT_STATE,           0,     65535, G),

    /* A.3 Continuous Variable PWM */
    P(CM200DZ_EEPROM_PWM_NOMINAL_FREQ_KHZ,         6,     24,    V),
    P(CM200DZ_EEPROM_PWM_MIN_VAR_FREQ_KHZ,         6,     24,    V),
    P(CM200DZ_EEPROM_PWM_MAX_VAR_FREQ_KHZ,         6,     24,    V),
    P(CM200DZ_EEPROM_PWM_STALL_FREQ_KHZ,           2,     24,    V),
    P(CM200DZ_EEPROM_PWM_VAR_FREQ_MODE,            0,     2,     V),
    P(CM200DZ_EEPROM_PWM_VAR_DWELL_RATE_X3MS,      1,     65535, V),

    /* A.4 CAN configuration */
    P(CM200DZ_EEPROM_CAN_ID_OFFSET,                0,     0x7C0, G),
    P(CM200DZ_EEPROM_CAN_EXTENDED_MSG_ID,          0,     1,     G),
    P(CM200DZ_EEPROM_CAN_J1939_OPTION_ACTIVE,      0,     1,     G),
    P(CM200DZ_EEPROM_CAN_OBD2_ENABLE,              0,     7,     G),
    P(CM200DZ_EEPROM_CAN_BMS_LIMIT_ENABLE,         0,     1,     G),
    P(CM200DZ_EEPROM_CAN_COMMAND_MESSAGE_ACTIVE,   0,     1,     G),
    P(CM200DZ_EEPROM_CAN_BIT_RATE_KBPS,            125,   1000,  G),
    P(CM200DZ_EEPROM_CAN_ACTIVE_MSGS,              0,     65535, G),
    P(CM200DZ_EEPROM_CAN_FAST_MSG_RATE_MS,         0,     65535, G),
    P(CM200DZ_EEPROM_CAN_SLOW_MSG_RATE_MS,         0,     65535, G),
    P(CM200DZ_EEPROM_CAN_DIAG_DATA_TX_ACTIVE,      0,     1,     G),
    P(CM200DZ_EEPROM_CAN_INV_ENABLE_SWITCH_ACTIVE, 0,     1,     G),
    P(CM200DZ_EEPROM_CAN_TIMEOUT_X3MS,             0,     65535, G),
    P(CM200DZ_EEPROM_CAN_SLAVE_CMD_ID,             0,     0x7FD, G),
    P(CM200DZ_EEPROM_CAN_SLAVE_DIR,                0,     1,     G),
    P(CM200DZ_EEPROM_CAN_DEBOUNCE_COUNTER_MAX,     0,     65535, G),
    P(CM200DZ_EEPROM_CAN_DEBOUNCE_UP_COUNT,        0,     65535, G),
    P(CM200DZ_EEPROM_CAN_DEBOUNCE_DOWN_COUNT,      0,     65535, G),

    /* A.5 Current: the manual defers to the motor setup manual, so only
     * the field width is checked. */
    P(CM200DZ_EEPROM_IQ_LIMIT_A_X10,               0,     65535, G),
    P(CM200DZ_EEPROM_ID_LIMIT_A_X10,               0,     65535, G),

    /* A.6 Voltage and flux. The manual lists only "300" for the
     * hysteresis range; 0 is assumed as the lower bound. */
    P(CM200DZ_EEPROM_DC_VOLT_LIMIT_V_X10,          0,     10000, G),
    P(CM200DZ_EEPROM_DC_VOLT_HYST_V_X10,           0,     300,   G),
    P(CM200DZ_EEPROM_DC_UNDERVOLT_THRESH_V_X10,    0,     10000, G),
    P(CM200DZ_EEPROM_VEH_FLUX_WB_X1000,            0,     30000, G),

    /* A.7 Temperature */
    P(CM200DZ_EEPROM_INV_OVERTEMP_LIMIT_C_X10,     -400,  1250,  G),
    P(CM200DZ_EEPROM_MTR_OVERTEMP_LIMIT_C_X10,     -400,  2500,  G),
    P(CM200DZ_EEPROM_RTD_SELECTION,                0,     3,     G),

    /* A.8 Accelerator and torque. Torque limits defer to the motor
     * manual, so only the signed field width is checked. */
    P(CM200DZ_EEPROM_ACCEL_PEDAL_FLIPPED,          0,     1,     G),
    P(CM200DZ_EEPROM_PEDAL_LO_V_X100,              1,     500,   G),
    P(CM200DZ_EEPROM_ACCEL_MIN_V_X100,             1,     500,   G),
    P(CM200DZ_EEPROM_COAST_LO_V_X100,              1,     500,   G),
    P(CM200DZ_EEPROM_COAST_HI_V_X100,              1,     500,   G),
    P(CM200DZ_EEPROM_ACCEL_MAX_V_X100,             1,     500,   G),
    P(CM200DZ_EEPROM_PEDAL_HI_V_X100,              1,     500,   G),
    P(CM200DZ_EEPROM_MOTOR_TORQUE_LIMIT_NM_X10,    0,     32767, G),
    P(CM200DZ_EEPROM_REGEN_TORQUE_LIMIT_NM_X10,    0,     32767, G),
    P(CM200DZ_EEPROM_TORQUE_RATE_LIMIT_NM_X10,     1,     2500,  G),
    P(CM200DZ_EEPROM_FULL_TORQUE_TEMP_C_X10,       -400,  2500,  G),
    P(CM200DZ_EEPROM_ZERO_TORQUE_TEMP_C_X10,       -400,  2500,  G),

    /* A.9 Speed. Regen fade is listed as 1-30000, but its description
     * gives a meaning for 0, so 0 is allowed. */
    P(CM200DZ_EEPROM_MOTOR_OVERSPEED_RPM,          1,     30000, G),
    P(CM200DZ_EEPROM_MAX_SPEED_RPM,                1,     30000, G),
    P(CM200DZ_EEPROM_REGEN_FADE_SPEED_RPM,         0,     30000, G),
    P(CM200DZ_EEPROM_BREAK_SPEED_RPM,              1,     30000, G),
    P(CM200DZ_EEPROM_SPEED_RATE_LIMIT_RPM_S,       100,   5100,  G),

    /* A.10 PID regulators */
    P(CM200DZ_EEPROM_KP_TORQUE_X10000,             0,     65535, G),
    P(CM200DZ_EEPROM_KI_TORQUE_X10000,             0,     65535, G),
    P(CM200DZ_EEPROM_KD_TORQUE_X100,               0,     65535, G),
    P(CM200DZ_EEPROM_KLP_TORQUE_X10000,            0,     65535, G),
    P(CM200DZ_EEPROM_KP_SPEED_X100,                0,     65535, G),
    P(CM200DZ_EEPROM_KI_SPEED_X10000,              0,     65535, G),
    P(CM200DZ_EEPROM_KD_SPEED_X100,                0,     65535, G),
    P(CM200DZ_EEPROM_KLP_SPEED_X10000,             0,     65535, G),

    /* A.11 Shudder compensation */
    P(CM200DZ_EEPROM_SHUDDER_COMP_ENABLE,          0,     2,     G),
    P(CM200DZ_EEPROM_KP_SHUDDER_X100,              10,    5000,  G),
    P(CM200DZ_EEPROM_TCLAMP_SHUDDER_NM_X10,        0,     1000,  G),
    P(CM200DZ_EEPROM_SHUDDER_FILTER_FREQ_HZ_X10,   1,     200,   G),
    P(CM200DZ_EEPROM_SHUDDER_SPEED_LO_RPM,         0,     32000, G),
    P(CM200DZ_EEPROM_SHUDDER_SPEED_HI_RPM,         0,     32000, G),
    P(CM200DZ_EEPROM_SHUDDER_SPEED_FADE_RPM,       0,     32000, G),

    /* A.12 Brake (VSM mode) */
    P(CM200DZ_EEPROM_BRAKE_MODE,                   0,     2,     G),
    P(CM200DZ_EEPROM_BRAKE_SWITCH_BYPASSED,        0,     2,     G),
    P(CM200DZ_EEPROM_BRAKE_PEDAL_FLIPPED,          0,     1,     G),
    P(CM200DZ_EEPROM_BRAKE_LO_V_X100,              1,     500,   G),
    P(CM200DZ_EEPROM_BRAKE_MIN_V_X100,             1,     500,   G),
    P(CM200DZ_EEPROM_BRAKE_MAX_V_X100,             1,     500,   G),
    P(CM200DZ_EEPROM_BRAKE_HI_V_X100,              1,     500,   G),
    P(CM200DZ_EEPROM_BRAKE_THRESH_LO_V_X100,       1,     500,   G),
    P(CM200DZ_EEPROM_BRAKE_THRESH_HI_V_X100,       1,     500,   G),
    P(CM200DZ_EEPROM_REGEN_RAMP_RATE_S_X1000,      3,     20000, G),

    /* A.13 Active short circuit */
    P(CM200DZ_EEPROM_ASC_ENABLED,                  0,     3,     G),
    P(CM200DZ_EEPROM_ASC_DELAY_US,                 0,     65535, G),
    P(CM200DZ_EEPROM_ASC_USER_OFF,                 0,     65535, G),
};

#undef P
#undef G
#undef V

static bool CM200DZ_IsValueAllowed(const CM200DZ_EepromInfo_t *info, int32_t value)
{
    if (value < info->min || value > info->max) {
        return false;
    }

    switch (info->address) {
    case CM200DZ_EEPROM_CAN_BIT_RATE_KBPS:
        return value == 125 || value == 250 || value == 500 || value == 1000;
    case CM200DZ_EEPROM_CAN_SLAVE_CMD_ID:
        return value == 0 || value >= 0x022;    // 0 disables slave mode
    default:
        return true;
    }
}

static void CM200DZ_PackParamFrame(uint16_t address, bool write, CAN_Message_t *msg)
{
    // 0-1 parameter address   2 read/write (1 = write)   4-7 data
    CM200DZ_StartFrame(msg, CM200DZ_ID_PARAM_READ_WRITE);

    CM200DZ_PutU16(&msg->data[0], address);
    msg->data[2] = write ? 1U : 0U;
}

void CM200DZ_PackParamWrite(uint16_t address, uint16_t value, CAN_Message_t *msg)
{
    // Unchecked write; use CM200DZ_PackEepromWrite for EEPROM parameters.
    CM200DZ_PackParamFrame(address, true, msg);
    CM200DZ_PutU16(&msg->data[4], value);
}

static CM200DZ_EepromStatus_t CM200DZ_CheckWrite(uint16_t address, int32_t value,
                                                 uint16_t firmware_version)
{
    CM200DZ_EepromInfo_t info;

    if (!CM200DZ_GetEepromInfo(address, &info)) {
        return CM200DZ_EEPROM_UNKNOWN_PARAM;
    }
    if (firmware_version < info.min_firmware) {
        return CM200DZ_EEPROM_FIRMWARE_TOO_OLD;
    }
    if (!CM200DZ_IsValueAllowed(&info, value)) {
        return CM200DZ_EEPROM_OUT_OF_RANGE;
    }
    return CM200DZ_EEPROM_OK;
}

bool CM200DZ_GetEepromInfo(uint16_t address, CM200DZ_EepromInfo_t *out)
{
    if (out == NULL) {
        return false;
    }

    for (size_t i = 0; i < sizeof(CM200DZ_EepromTable) / sizeof(CM200DZ_EepromTable[0]); i++) {
        if (CM200DZ_EepromTable[i].address == address) {
            *out = CM200DZ_EepromTable[i];
            return true;
        }
    }
    return false;
}

void CM200DZ_PackParamRead(uint16_t address, CAN_Message_t *msg)
{
    CM200DZ_PackParamFrame(address, false, msg);
}

CM200DZ_EepromStatus_t CM200DZ_PackEepromWrite(uint16_t address, int32_t value,
                                               uint16_t firmware_version,
                                               CAN_Message_t *msg)
{
    if (address == CM200DZ_EEPROM_CAN_ACTIVE_MSGS) {
        return CM200DZ_EEPROM_WRONG_FUNCTION;
    }

    CM200DZ_EepromStatus_t status = CM200DZ_CheckWrite(address, value, firmware_version);
    if (status != CM200DZ_EEPROM_OK) {
        return status;
    }

    // Signed values go out as 16-bit two's complement.
    CM200DZ_PackParamFrame(address, true, msg);
    CM200DZ_PutU16(&msg->data[4], (uint16_t) value);
    return CM200DZ_EEPROM_OK;
}

CM200DZ_EepromStatus_t CM200DZ_PackActiveMsgsWrite(uint16_t lo_word, uint16_t hi_word,
                                                   uint16_t firmware_version,
                                                   CAN_Message_t *msg)
{
    // Low word in bytes 4-5, high word in bytes 6-7 (manual 8.8: data fills
    // from byte 4 upward). The manual recommends hi_word = 0xFFFF.
    CM200DZ_EepromStatus_t status =
        CM200DZ_CheckWrite(CM200DZ_EEPROM_CAN_ACTIVE_MSGS, lo_word, firmware_version);
    if (status != CM200DZ_EEPROM_OK) {
        return status;
    }

    CM200DZ_PackParamFrame(CM200DZ_EEPROM_CAN_ACTIVE_MSGS, true, msg);
    CM200DZ_PutU16(&msg->data[4], lo_word);
    CM200DZ_PutU16(&msg->data[6], hi_word);
    return CM200DZ_EEPROM_OK;
}

bool CM200DZ_UnpackParamResponse(const CAN_Message_t *msg, CM200DZ_ParamResponse_t *out)
{
    // 0-1 address (0 = not recognized)   2 write success   4-7 data
    if (out == NULL || !CM200DZ_IsFrame(msg, CM200DZ_ID_PARAM_RESPONSE)) {
        return false;
    }

    out->address = CM200DZ_GetU16(&msg->data[0]);
    out->write_success = msg->data[2] == CM200DZ_PARAM_WRITE_SUCCESS;
    out->value = CM200DZ_GetU16(&msg->data[4]);
    out->value_hi = CM200DZ_GetU16(&msg->data[6]);
    return true;
}

bool CM200DZ_UnpackFirmwareInfo(const CAN_Message_t *msg, CM200DZ_FirmwareInfo_t *out)
{
    // 0-1 EEPROM version   2-3 software version   4-5 mmdd   6-7 yyyy
    if (out == NULL || !CM200DZ_IsFrame(msg, CM200DZ_ID_FIRMWARE_INFO)) {
        return false;
    }

    out->eeprom_version = CM200DZ_GetU16(&msg->data[0]);
    out->software_version = CM200DZ_GetU16(&msg->data[2]);
    out->date_mmdd = CM200DZ_GetU16(&msg->data[4]);
    out->date_yyyy = CM200DZ_GetU16(&msg->data[6]);
    return true;
}
