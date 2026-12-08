#include "managers/debug_manager.h"

#include "cmsis_os.h"
#include "data/config.h"
#include "data/io.h"
#include "managers/io_manager.h"

#include <stddef.h>
#include <stdint.h>

#define DEBUG_TELEMETRY_COMMAND_LENGTH 5U
#define DEBUG_DRS_COMMAND_LENGTH 4U
#define DEBUG_EVENT_CONFIG_CHANGED (1U << 0)
#define DEBUG_PROTOCOL_VERSION 2U

typedef enum {
    DEBUG_RESULT_OK = 0,
    DEBUG_RESULT_BAD_LENGTH = 1,
    DEBUG_RESULT_BAD_MODE = 2,
    DEBUG_RESULT_BAD_GROUP_MASK = 3,
    DEBUG_RESULT_BAD_PERIOD = 4,
    DEBUG_RESULT_NOT_INITIALIZED = 5,
    DEBUG_RESULT_BAD_ENABLE = 6,
    DEBUG_RESULT_BAD_DUTY = 7,
    DEBUG_RESULT_APPLY_FAILED = 8
} DebugResult;

typedef struct {
    DebugMode mode;
    uint8_t groups;
    uint16_t period_ms;
    uint8_t sequence;
} DebugState;

typedef struct {
    uint16_t digital_inputs;
    uint16_t digital_outputs;
    uint16_t analog[9];
    uint32_t voltages_mv[2];
    int32_t currents_ma[2];
    EFuseSnapshot efuses[5];
    uint16_t drs_duty_permille;
} DebugIOSnapshot;

static osMutexId_t debug_state_mutex;
static osEventFlagsId_t debug_event_flags;
static DebugIOSnapshot debug_io_snapshot;
static DebugState debug_state = {
    .mode = DEBUG_MODE_OFF,
    .groups = DEBUG_GROUP_ALL,
    .period_ms = DEBUG_DEFAULT_PERIOD_MS,
    .sequence = 0U
};

static uint32_t Debug_MakeId(uint8_t command, uint8_t subtype)
{
    return ((uint32_t)command << 16) |
           ((uint32_t)board_id << 8) |
           (uint32_t)subtype;
}

static void Debug_PackU16(uint8_t *destination, uint16_t value)
{
    destination[0] = (uint8_t)value;
    destination[1] = (uint8_t)(value >> 8);
}

static void Debug_PackU24(uint8_t *destination, uint32_t value)
{
    if (value > 0x00FFFFFFU) {
        value = 0x00FFFFFFU;
    }

    destination[0] = (uint8_t)value;
    destination[1] = (uint8_t)(value >> 8);
    destination[2] = (uint8_t)(value >> 16);
}

static void Debug_PackI24(uint8_t *destination, int32_t value)
{
    uint32_t encoded;

    if (value > 8388607) {
        value = 8388607;
    } else if (value < -8388608) {
        value = -8388608;
    }

    encoded = ((uint32_t)value) & 0x00FFFFFFU;
    Debug_PackU24(destination, encoded);
}

static void Debug_PackI32(uint8_t *destination, int32_t value)
{
    uint32_t encoded = (uint32_t)value;

    destination[0] = (uint8_t)encoded;
    destination[1] = (uint8_t)(encoded >> 8);
    destination[2] = (uint8_t)(encoded >> 16);
    destination[3] = (uint8_t)(encoded >> 24);
}

static osStatus_t Debug_SendFrame(
    DebugDataType subtype,
    const uint8_t *data,
    uint8_t length)
{
    CAN_Message_t message = {
        .id = Debug_MakeId(CAN_DEBUG_DATA, (uint8_t)subtype),
        .length = length,
        .data = {0U}
    };
    uint8_t index;

    if (data == NULL || length > sizeof(message.data)) {
        return osErrorParameter;
    }

    for (index = 0U; index < length; index++) {
        message.data[index] = data[index];
    }

    return CAN_SendCTRLMsg(&message);
}

static void Debug_SendReply(
    uint8_t token,
    DebugResult result,
    DebugMode mode,
    uint8_t groups,
    uint16_t period_ms)
{
    CAN_Message_t reply = {
        .id = Debug_MakeId(CAN_DEBUG_REPLY, 0U),
        .length = 6U,
        .data = {0U}
    };

    reply.data[0] = token;
    reply.data[1] = (uint8_t)result;
    reply.data[2] = (uint8_t)mode;
    reply.data[3] = groups;
    Debug_PackU16(&reply.data[4], period_ms);

    (void)CAN_SendCTRLMsg(&reply);
}

static void Debug_SendDRSPWMReply(
    uint8_t token,
    DebugResult result)
{
    CAN_Message_t reply = {
        .id = Debug_MakeId(CAN_DEBUG_REPLY, DEBUG_COMMAND_DRS_PWM),
        .length = 5U,
        .data = {0U}
    };
    EFuseSnapshot drs_snapshot = {0};

    reply.data[0] = token;
    reply.data[1] = (uint8_t)result;
    if (IO_GetEFuseSnapshot(&drs_efuse, &drs_snapshot) == HAL_OK) {
        reply.data[2] = drs_snapshot.command ? 1U : 0U;
    }
    Debug_PackU16(&reply.data[3], IO_GetDRSPWMDutyPermille());

    (void)CAN_SendCTRLMsg(&reply);
}

static uint8_t Debug_CountFrames(uint8_t groups)
{
    uint8_t count = 1U;

    if ((groups & DEBUG_GROUP_DIGITAL) != 0U) {
        count += 1U;
    }
    if ((groups & DEBUG_GROUP_ANALOG) != 0U) {
        count += 3U;
    }
    if ((groups & DEBUG_GROUP_CONVERTED) != 0U) {
        count += 2U;
    }
    if ((groups & DEBUG_GROUP_EFUSE) != 0U) {
        count += 5U;
    }
    if ((groups & DEBUG_GROUP_PWM) != 0U) {
        count += 1U;
    }

    return count;
}

static uint16_t Debug_BuildDigitalInputs(void)
{
    uint16_t value = 0U;

    value |= IO_GetDigitalIO(&rtd) ? (1U << 0) : 0U;
    value |= IO_GetDigitalIO(&bspd_latched) ? (1U << 1) : 0U;
    value |= IO_GetDigitalIO(&bspd_fault) ? (1U << 2) : 0U;
    value |= IO_GetDigitalIO(&imd_latched) ? (1U << 3) : 0U;
    value |= IO_GetDigitalIO(&bms_latched) ? (1U << 4) : 0U;
    value |= IO_GetDigitalIO(&sdc_post_raw) ? (1U << 5) : 0U;
    value |= IO_GetDigitalIO(&sdc_post_ils) ? (1U << 6) : 0U;
    value |= IO_GetDigitalIO(&sdc_post_buttons) ? (1U << 7) : 0U;

    return value;
}

static uint16_t Debug_BuildDigitalOutputs(void)
{
    uint16_t value = 0U;

    value |= IO_GetDigitalIO(&TSSI_green) ? (1U << 0) : 0U;
    value |= IO_GetDigitalIO(&TSSI_red) ? (1U << 1) : 0U;
    value |= IO_GetDigitalIO(&brake_light) ? (1U << 2) : 0U;
    value |= IO_GetDigitalIO(&buzzer) ? (1U << 3) : 0U;
    value |= IO_GetDigitalIO(&data_rail_enable) ? (1U << 4) : 0U;
    value |= IO_GetDigitalIO(&data_rail_den) ? (1U << 5) : 0U;
    value |= IO_GetDigitalIO(&rtm_lamp_check) ? (1U << 6) : 0U;

    return value;
}

static HAL_StatusTypeDef Debug_CaptureSnapshot(
    uint8_t groups,
    DebugIOSnapshot *snapshot)
{
    if (snapshot == NULL) {
        return HAL_ERROR;
    }

    if ((groups & DEBUG_GROUP_DIGITAL) != 0U) {
        snapshot->digital_inputs = Debug_BuildDigitalInputs();
        snapshot->digital_outputs = Debug_BuildDigitalOutputs();
    }

    if ((groups & DEBUG_GROUP_ANALOG) != 0U) {
        snapshot->analog[0] = IO_GetAnalogIO(&apps1);
        snapshot->analog[1] = IO_GetAnalogIO(&apps2);
        snapshot->analog[2] = IO_GetAnalogIO(&front_brake_pressure);
        snapshot->analog[3] = IO_GetAnalogIO(&rear_brake_pressure);
        snapshot->analog[4] = IO_GetAnalogIO(&input_voltage_12v_raw);
        snapshot->analog[5] = IO_GetAnalogIO(&output_voltage_5v_raw);
        snapshot->analog[6] = IO_GetAnalogIO(&data_rail_sns);
        snapshot->analog[7] = IO_GetAnalogIO(&lv_current_raw);
        snapshot->analog[8] = IO_GetAnalogIO(&hv_current_raw);
    }

    if ((groups & DEBUG_GROUP_CONVERTED) != 0U) {
        snapshot->voltages_mv[0] = IO_GetVSense(&input_voltage_12v);
        snapshot->voltages_mv[1] = IO_GetVSense(&output_voltage_5v);
        snapshot->currents_ma[0] = IO_GetCurrent(&lv_current);
        snapshot->currents_ma[1] = IO_GetCurrent(&hv_current);
    }

    if ((groups & DEBUG_GROUP_EFUSE) != 0U) {
        if (IO_GetEFuseSnapshot(&batt_fans_L_efuse, &snapshot->efuses[0]) != HAL_OK ||
            IO_GetEFuseSnapshot(&batt_fans_R_efuse, &snapshot->efuses[1]) != HAL_OK ||
            IO_GetEFuseSnapshot(&rad_fans_efuse, &snapshot->efuses[2]) != HAL_OK ||
            IO_GetEFuseSnapshot(&pump_efuse, &snapshot->efuses[3]) != HAL_OK ||
            IO_GetEFuseSnapshot(&drs_efuse, &snapshot->efuses[4]) != HAL_OK) {
            return HAL_ERROR;
        }
    }

    if ((groups & DEBUG_GROUP_PWM) != 0U) {
        snapshot->drs_duty_permille = IO_GetDRSPWMDutyPermille();
    }

    return HAL_OK;
}

static osStatus_t Debug_SendEFuseFrame(
    DebugDataType subtype,
    uint8_t sequence,
    const EFuseSnapshot *efuse)
{
    uint8_t data[8] = {0U};

    if (efuse == NULL) {
        return osErrorParameter;
    }

    data[0] = sequence;
    data[1] = ((uint8_t)efuse->status & 0x07U) |
              (efuse->command ? (1U << 3) : 0U) |
              (efuse->output_enabled ? (1U << 4) : 0U) |
              (efuse->diagnostic_enabled ? (1U << 5) : 0U) |
              (efuse->fault_latched ? (1U << 6) : 0U) |
              (efuse->current_config_valid ? (1U << 7) : 0U);
    Debug_PackU16(&data[2], efuse->current_raw);
    Debug_PackI32(&data[4], efuse->current_ma);

    return Debug_SendFrame(subtype, data, sizeof(data));
}

static void Debug_PublishSnapshot(
    DebugMode mode,
    uint8_t groups,
    uint8_t sequence)
{
    DebugIOSnapshot *snapshot = &debug_io_snapshot;
    uint8_t data[8] = {0U};

    if (Debug_CaptureSnapshot(groups, snapshot) != HAL_OK) {
        return;
    }

    data[0] = sequence;
    data[1] = (uint8_t)mode;
    data[2] = groups;
    data[3] = DEBUG_PROTOCOL_VERSION;
    data[4] = Debug_CountFrames(groups);
    if (Debug_SendFrame(DEBUG_DATA_HEADER, data, 5U) != osOK) {
        return;
    }

    if ((groups & DEBUG_GROUP_DIGITAL) != 0U) {
        data[0] = sequence;
        Debug_PackU16(&data[1], snapshot->digital_inputs);
        Debug_PackU16(&data[3], snapshot->digital_outputs);
        if (Debug_SendFrame(DEBUG_DATA_DIGITAL, data, 5U) != osOK) {
            return;
        }
    }

    if ((groups & DEBUG_GROUP_ANALOG) != 0U) {
        data[0] = sequence;
        Debug_PackU16(&data[1], snapshot->analog[0]);
        Debug_PackU16(&data[3], snapshot->analog[1]);
        Debug_PackU16(&data[5], snapshot->analog[2]);
        if (Debug_SendFrame(DEBUG_DATA_ANALOG_0, data, 7U) != osOK) {
            return;
        }

        data[0] = sequence;
        Debug_PackU16(&data[1], snapshot->analog[3]);
        Debug_PackU16(&data[3], snapshot->analog[4]);
        Debug_PackU16(&data[5], snapshot->analog[5]);
        if (Debug_SendFrame(DEBUG_DATA_ANALOG_1, data, 7U) != osOK) {
            return;
        }

        data[0] = sequence;
        Debug_PackU16(&data[1], snapshot->analog[6]);
        Debug_PackU16(&data[3], snapshot->analog[7]);
        Debug_PackU16(&data[5], snapshot->analog[8]);
        if (Debug_SendFrame(DEBUG_DATA_ANALOG_2, data, 7U) != osOK) {
            return;
        }
    }

    if ((groups & DEBUG_GROUP_CONVERTED) != 0U) {
        data[0] = sequence;
        Debug_PackU24(&data[1], snapshot->voltages_mv[0]);
        Debug_PackU24(&data[4], snapshot->voltages_mv[1]);
        if (Debug_SendFrame(DEBUG_DATA_VOLTAGES, data, 7U) != osOK) {
            return;
        }

        data[0] = sequence;
        Debug_PackI24(&data[1], snapshot->currents_ma[0]);
        Debug_PackI24(&data[4], snapshot->currents_ma[1]);
        if (Debug_SendFrame(DEBUG_DATA_CURRENTS, data, 7U) != osOK) {
            return;
        }
    }

    if ((groups & DEBUG_GROUP_EFUSE) != 0U) {
        if (Debug_SendEFuseFrame(DEBUG_DATA_EFUSE_BATT_FAN_L, sequence, &snapshot->efuses[0]) != osOK ||
            Debug_SendEFuseFrame(DEBUG_DATA_EFUSE_BATT_FAN_R, sequence, &snapshot->efuses[1]) != osOK ||
            Debug_SendEFuseFrame(DEBUG_DATA_EFUSE_RAD_FAN, sequence, &snapshot->efuses[2]) != osOK ||
            Debug_SendEFuseFrame(DEBUG_DATA_EFUSE_PUMP, sequence, &snapshot->efuses[3]) != osOK ||
            Debug_SendEFuseFrame(DEBUG_DATA_EFUSE_DRS, sequence, &snapshot->efuses[4]) != osOK) {
            return;
        }
    }

    if ((groups & DEBUG_GROUP_PWM) != 0U) {
        data[0] = sequence;
        Debug_PackU16(&data[1], snapshot->drs_duty_permille);
        (void)Debug_SendFrame(DEBUG_DATA_DRS_PWM, data, 3U);
    }
}

HAL_StatusTypeDef Debug_Manager_Init(void)
{
    const osMutexAttr_t mutex_attributes = {
        .name = "DebugState"
    };
    const osEventFlagsAttr_t event_attributes = {
        .name = "DebugEvents"
    };

    if (debug_state_mutex != NULL || debug_event_flags != NULL) {
        return (debug_state_mutex != NULL && debug_event_flags != NULL)
                   ? HAL_OK
                   : HAL_ERROR;
    }

    debug_state_mutex = osMutexNew(&mutex_attributes);
    if (debug_state_mutex == NULL) {
        return HAL_ERROR;
    }

    debug_event_flags = osEventFlagsNew(&event_attributes);
    if (debug_event_flags == NULL) {
        (void)osMutexDelete(debug_state_mutex);
        debug_state_mutex = NULL;
        return HAL_ERROR;
    }

    debug_state.mode = DEBUG_MODE_OFF;
    debug_state.groups = DEBUG_GROUP_ALL;
    debug_state.period_ms = DEBUG_DEFAULT_PERIOD_MS;
    debug_state.sequence = 0U;

    return HAL_OK;
}

bool Debug_RxHandler(const CAN_Message_t *message)
{
    DebugResult result = DEBUG_RESULT_OK;
    DebugMode requested_mode = DEBUG_MODE_OFF;
    uint8_t requested_groups = DEBUG_GROUP_ALL;
    uint16_t requested_period = DEBUG_DEFAULT_PERIOD_MS;
    uint8_t token = 0U;
    uint8_t command;
    uint8_t message_board_id;
    uint8_t command_type;

    if (message == NULL) {
        return false;
    }

    command = (uint8_t)(message->id >> 16);
    message_board_id = (uint8_t)(message->id >> 8);
    command_type = (uint8_t)message->id;
    if (command != CAN_DEBUG_CMD ||
        message_board_id != board_id) {
        return false;
    }

    if (command_type == DEBUG_COMMAND_DRS_PWM) {
        bool enabled = false;
        uint16_t duty_permille = 0U;

        if (message->length != DEBUG_DRS_COMMAND_LENGTH) {
            result = DEBUG_RESULT_BAD_LENGTH;
        } else {
            token = message->data[3];
            duty_permille =
                (uint16_t)message->data[1] |
                ((uint16_t)message->data[2] << 8);

            if (message->data[0] > 1U) {
                result = DEBUG_RESULT_BAD_ENABLE;
            } else if (duty_permille > IO_DRS_PWM_DUTY_PERMILLE_MAX) {
                result = DEBUG_RESULT_BAD_DUTY;
            } else {
                enabled = message->data[0] != 0U;
                if (IO_SetDRSPWMDebug(enabled, duty_permille) != HAL_OK) {
                    result = DEBUG_RESULT_APPLY_FAILED;
                }
            }
        }

        Debug_SendDRSPWMReply(token, result);
        return true;
    }

    if (command_type != DEBUG_COMMAND_TELEMETRY) {
        return false;
    }

    if (message->length != DEBUG_TELEMETRY_COMMAND_LENGTH) {
        result = DEBUG_RESULT_BAD_LENGTH;
    } else {
        requested_mode = (DebugMode)message->data[0];
        requested_groups = message->data[1];
        requested_period =
            (uint16_t)message->data[2] |
            ((uint16_t)message->data[3] << 8);
        token = message->data[4];

        if (requested_groups == 0U) {
            requested_groups = DEBUG_GROUP_ALL;
        }
        if (requested_period == 0U) {
            requested_period = DEBUG_DEFAULT_PERIOD_MS;
        }

        if ((uint32_t)requested_mode > (uint32_t)DEBUG_MODE_PERIODIC) {
            result = DEBUG_RESULT_BAD_MODE;
        } else if ((requested_groups & (uint8_t)(~DEBUG_GROUP_ALL)) != 0U) {
            result = DEBUG_RESULT_BAD_GROUP_MASK;
        } else if (requested_mode == DEBUG_MODE_PERIODIC &&
                   (requested_period < DEBUG_MIN_PERIOD_MS ||
                    requested_period > DEBUG_MAX_PERIOD_MS)) {
            result = DEBUG_RESULT_BAD_PERIOD;
        } else if (debug_state_mutex == NULL || debug_event_flags == NULL) {
            result = DEBUG_RESULT_NOT_INITIALIZED;
        }
    }

    if (result == DEBUG_RESULT_OK) {
        if (osMutexAcquire(debug_state_mutex, osWaitForever) != osOK) {
            result = DEBUG_RESULT_NOT_INITIALIZED;
        } else {
            debug_state.mode = requested_mode;
            debug_state.groups = requested_groups;
            debug_state.period_ms = requested_period;
            (void)osMutexRelease(debug_state_mutex);
            (void)osEventFlagsSet(debug_event_flags, DEBUG_EVENT_CONFIG_CHANGED);
        }
    }

    Debug_SendReply(
        token,
        result,
        requested_mode,
        requested_groups,
        requested_period);
    return true;
}

void Debug_Manager_Task(void *argument)
{
    (void)argument;

    for (;;) {
        DebugMode mode = DEBUG_MODE_OFF;
        uint8_t groups = DEBUG_GROUP_ALL;
        uint16_t period_ms = DEBUG_DEFAULT_PERIOD_MS;
        uint8_t sequence = 0U;

        if (debug_state_mutex != NULL &&
            osMutexAcquire(debug_state_mutex, osWaitForever) == osOK) {
            mode = debug_state.mode;
            groups = debug_state.groups;
            period_ms = debug_state.period_ms;

            if (mode != DEBUG_MODE_OFF) {
                debug_state.sequence++;
                sequence = debug_state.sequence;
            }
            if (mode == DEBUG_MODE_SNAPSHOT) {
                debug_state.mode = DEBUG_MODE_OFF;
            }

            (void)osMutexRelease(debug_state_mutex);
        }

        if (mode != DEBUG_MODE_OFF) {
            Debug_PublishSnapshot(mode, groups, sequence);
        }

        if (debug_event_flags == NULL) {
            osDelay(DEBUG_DEFAULT_PERIOD_MS);
        } else if (mode == DEBUG_MODE_PERIODIC) {
            (void)osEventFlagsWait(
                debug_event_flags,
                DEBUG_EVENT_CONFIG_CHANGED,
                osFlagsWaitAny,
                period_ms);
        } else {
            (void)osEventFlagsWait(
                debug_event_flags,
                DEBUG_EVENT_CONFIG_CHANGED,
                osFlagsWaitAny,
                osWaitForever);
        }
    }
}
