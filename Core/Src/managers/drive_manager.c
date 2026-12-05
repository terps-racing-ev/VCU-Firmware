#include "cmsis_os.h"
#include <stdatomic.h>
#include "drivers/cm200dz.h"
#include "managers/drive_manager.h"
#include "main.h"

#define PEDAL_FULL_SCALE_PERMILLE 1000U

typedef struct
{
  CM200DZ_MotorPosition_t motor_position;
  CM200DZ_FaultCodes_t faults;
  CM200DZ_HighSpeed_t high_speed;
  CM200DZ_FirmwareInfo_t firmware_info;
  CM200DZ_ParamResponse_t param_response;
} Drive_InverterState_t;

typedef struct
{
  bool inverter_faulted;
  bool brake_pressed;
} Drive_TorqueInputs_t;

typedef uint16_t (*Drive_TorqueLimiter_t)(uint16_t torque, const Drive_TorqueInputs_t *inputs);

static atomic_uint requested_torque_nm_x10;
/* The CAN task owns the decoded state. The drive task reads the fault summary. */
static Drive_InverterState_t inverter;
static atomic_bool inverter_faulted = true;

void Drive_PackHeartbeat(CAN_Message_t*, uint32_t, uint16_t);
void Drive_PackUptime(CAN_Message_t*, uint32_t);

static uint16_t Drive_GetAcceleratorPermille(void)
{
  // TODO: Read the validated accelerator pedal position.
  return 0U;
}

static uint16_t Drive_GetMaxTorqueNmX10(void)
{
  // TODO: Read the configured maximum drive torque.
  return 0U;
}

static bool Drive_GetBrakePressed(void)
{
  // TODO: Read the brake input.
  return false;
}

static uint16_t Drive_LimitForBrake(uint16_t torque, const Drive_TorqueInputs_t *inputs)
{
  return inputs->brake_pressed ? 0U : torque;
}

static uint16_t Drive_LimitForInverterFaults(uint16_t torque, const Drive_TorqueInputs_t *inputs)
{
  return inputs->inverter_faulted ? 0U : torque;
}

static const Drive_TorqueLimiter_t torque_limiters[] = {
  Drive_LimitForBrake,
  Drive_LimitForInverterFaults,
};

static uint16_t Drive_CalculateTorque(const Drive_TorqueInputs_t *inputs)
{
  uint16_t pedal = Drive_GetAcceleratorPermille();
  if (pedal > PEDAL_FULL_SCALE_PERMILLE)
  {
    pedal = PEDAL_FULL_SCALE_PERMILLE;
  }

  uint16_t torque = (uint32_t)pedal * Drive_GetMaxTorqueNmX10() / PEDAL_FULL_SCALE_PERMILLE;
  for (size_t i = 0; i < sizeof(torque_limiters) / sizeof(torque_limiters[0]); i++)
  {
    uint16_t limited_torque = torque_limiters[i](torque, inputs);
    if (limited_torque < torque)
    {
      torque = limited_torque;
    }
  }
  return torque;
}

bool Drive_RxHandler(const CAN_Message_t *msg)
{
  if (!msg->is_standard)
  {
    return false;
  }

  switch (msg->id)
  {
    case CM200DZ_ID_MOTOR_POSITION:
      return CM200DZ_UnpackMotorPosition(msg, &inverter.motor_position);
    case CM200DZ_ID_FAULT_CODES:
      if (!CM200DZ_UnpackFaultCodes(msg, &inverter.faults))
      {
        return false;
      }
      atomic_store_explicit(&inverter_faulted,
                            inverter.faults.post_faults != 0U || inverter.faults.run_faults != 0U,
                            memory_order_relaxed);
      return true;
    case CM200DZ_ID_HIGH_SPEED:
      return CM200DZ_UnpackHighSpeed(msg, &inverter.high_speed);
    case CM200DZ_ID_FIRMWARE_INFO:
      return CM200DZ_UnpackFirmwareInfo(msg, &inverter.firmware_info);
    case CM200DZ_ID_PARAM_RESPONSE:
      return CM200DZ_UnpackParamResponse(msg, &inverter.param_response);
    default:
      return false;
  }
}

uint16_t Drive_GetRequestedTorqueNmX10(void)
{
  return (uint16_t)atomic_load_explicit(&requested_torque_nm_x10, memory_order_relaxed);
}

int Drive_Manager_Init(void)
{
  return HAL_OK;
}

void Drive_Manager_Task(void *argument)
{
  (void)argument;

  CAN_Message_t msg = {
    .id = 0,
    .length = 0
  };
  uint32_t loop_count = 0;

  for (;;)
  {
    Drive_TorqueInputs_t inputs = {
      .inverter_faulted = atomic_load_explicit(&inverter_faulted, memory_order_relaxed),
      .brake_pressed = Drive_GetBrakePressed(),
    };
    atomic_store_explicit(&requested_torque_nm_x10, Drive_CalculateTorque(&inputs),
                          memory_order_relaxed);

    uint16_t delay;
    Config_ReadVariable(CONFIG_DRIVE_MANAGER_DELAY_MS, &delay);

    Drive_PackHeartbeat(&msg, loop_count, delay);
    CAN_SendCTRLMsg(&msg);

    Drive_PackUptime(&msg, osKernelGetTickCount());
    CAN_SendCTRLMsg(&msg);

    loop_count++;
    osDelay(delay);
  }
}

static uint32_t Drive_MsgId(uint8_t drive_msg_id)
{
  return ((uint32_t) CAN_DRIVE_MSG << 16)
         | ((uint32_t) board_id << 8)
         | ((uint32_t) drive_msg_id);
}

void Drive_PackHeartbeat(CAN_Message_t *msg, uint32_t loop_count, uint16_t delay)
{
  msg->id = Drive_MsgId(DRIVE_MSG_HEARTBEAT);

  msg->data[0] = (uint8_t) loop_count;
  msg->data[1] = (uint8_t) (loop_count >> 8);
  msg->data[2] = (uint8_t) (loop_count >> 16);
  msg->data[3] = (uint8_t) (loop_count >> 24);
  msg->data[4] = (uint8_t) delay;
  msg->data[5] = (uint8_t) (delay >> 8);

  msg->length = 6;
}

void Drive_PackUptime(CAN_Message_t *msg, uint32_t uptime_ms)
{
  msg->id = Drive_MsgId(DRIVE_MSG_UPTIME);

  msg->data[0] = (uint8_t) uptime_ms;
  msg->data[1] = (uint8_t) (uptime_ms >> 8);
  msg->data[2] = (uint8_t) (uptime_ms >> 16);
  msg->data[3] = (uint8_t) (uptime_ms >> 24);

  msg->length = 4;
}
