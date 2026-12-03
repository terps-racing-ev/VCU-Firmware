#include "unity.h"
#include "drivers/cm200dz.h"

void setUp(void) {}
void tearDown(void) {}

void test_CM200DZ_UnpackMotorPosition_decodes_negative_speed(void)
{
    const CAN_Message_t msg = {
        .id = 0x0A5,
        .length = 8,
        .data = {0x84, 0x03, 0x24, 0xFA, 0x18, 0xFC, 0x00, 0x00},
    };
    CM200DZ_MotorPosition_t position = {0};

    TEST_ASSERT_TRUE(CM200DZ_UnpackMotorPosition(&msg, &position));
    TEST_ASSERT_EQUAL_INT16(-1500, position.motor_speed_rpm);
}

void test_CM200DZ_UnpackMotorPosition_rejects_frame_with_only_angle_and_speed(void)
{
    const CAN_Message_t msg = {
        .id = 0x0A5,
        .length = 4,
        .data = {0x84, 0x03, 0x24, 0xFA},
    };
    CM200DZ_MotorPosition_t position = {.motor_speed_rpm = 123};

    TEST_ASSERT_FALSE(CM200DZ_UnpackMotorPosition(&msg, &position));
    TEST_ASSERT_EQUAL_INT16(123, position.motor_speed_rpm);
}

void test_CM200DZ_UnpackFaultCodes_decodes_post_and_run_fault_words(void)
{
    const CAN_Message_t msg = {
        .id = 0x0AB,
        .length = 8,
        // POST EEPROM checksum invalid and run motor overspeed.
        .data = {0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00},
    };
    CM200DZ_FaultCodes_t faults = {0};

    TEST_ASSERT_TRUE(CM200DZ_UnpackFaultCodes(&msg, &faults));
    TEST_ASSERT_EQUAL_HEX32(0x01000000, faults.post_faults);
    TEST_ASSERT_EQUAL_HEX32(0x00000001, faults.run_faults);
}

void test_CM200DZ_UnpackFaultCodes_rejects_truncated_frame(void)
{
    const CAN_Message_t msg = {
        .id = 0x0AB,
        .length = 7,
        .data = {0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00},
    };
    CM200DZ_FaultCodes_t faults = {.post_faults = 0x10, .run_faults = 0x20};

    TEST_ASSERT_FALSE(CM200DZ_UnpackFaultCodes(&msg, &faults));
    TEST_ASSERT_EQUAL_HEX32(0x10, faults.post_faults);
    TEST_ASSERT_EQUAL_HEX32(0x20, faults.run_faults);
}

void test_CM200DZ_UnpackParamResponse_decodes_successful_eeprom_write(void)
{
    const CAN_Message_t msg = {
        .id = 0x0C2,
        .length = 8,
        // CAN bit rate EEPROM (0x0093), 500 kbps.
        .data = {0x93, 0x00, 0x01, 0x00, 0xF4, 0x01, 0x00, 0x00},
    };
    CM200DZ_ParamResponse_t response = {0};

    TEST_ASSERT_TRUE(CM200DZ_UnpackParamResponse(&msg, &response));
    TEST_ASSERT_EQUAL_HEX16(0x0093, response.address);
    TEST_ASSERT_TRUE(response.write_success);
    TEST_ASSERT_EQUAL_UINT16(500, response.value);
    TEST_ASSERT_EQUAL_UINT16(0, response.value_hi);
}

void test_CM200DZ_UnpackParamResponse_decodes_unrecognized_address_reply(void)
{
    const CAN_Message_t msg = {.id = 0x0C2, .length = 8, .data = {0}};
    CM200DZ_ParamResponse_t response = {.address = 0x0093, .write_success = true};

    TEST_ASSERT_TRUE(CM200DZ_UnpackParamResponse(&msg, &response));
    TEST_ASSERT_EQUAL_UINT16(0, response.address);
    TEST_ASSERT_FALSE(response.write_success);
}

void test_CM200DZ_UnpackParamResponse_rejects_oversized_frame(void)
{
    const CAN_Message_t msg = {
        .id = 0x0C2,
        .length = 9,
        .data = {0x93, 0x00, 0x01, 0x00, 0xF4, 0x01, 0x00, 0x00},
    };
    CM200DZ_ParamResponse_t response = {.address = 0x0080, .value = 2000};

    TEST_ASSERT_FALSE(CM200DZ_UnpackParamResponse(&msg, &response));
    TEST_ASSERT_EQUAL_HEX16(0x0080, response.address);
    TEST_ASSERT_FALSE(response.write_success);
    TEST_ASSERT_EQUAL_UINT16(2000, response.value);
}

void test_CM200DZ_UnpackHighSpeed_decodes_torque_speed_and_voltage(void)
{
    const CAN_Message_t msg = {
        .id = 0x0B0,
        .length = 8,
        .data = {0xD4, 0xFE, 0xE7, 0xFE, 0xB0, 0x04, 0xA0, 0x0F},
    };
    CM200DZ_HighSpeed_t high_speed = {0};

    TEST_ASSERT_TRUE(CM200DZ_UnpackHighSpeed(&msg, &high_speed));
    TEST_ASSERT_EQUAL_INT16(-300, high_speed.torque_command_nm_x10);
    TEST_ASSERT_EQUAL_INT16(-281, high_speed.torque_feedback_nm_x10);
    TEST_ASSERT_EQUAL_INT16(1200, high_speed.motor_speed_rpm);
    TEST_ASSERT_EQUAL_INT16(4000, high_speed.dc_bus_voltage_v_x10);
}

void test_CM200DZ_UnpackHighSpeed_rejects_torque_capability_frame(void)
{
    const CAN_Message_t msg = {
        .id = 0x0B1,
        .length = 8,
        .data = {0x2C, 0x01, 0xD4, 0xFE, 0x00, 0x00, 0x00, 0x00},
    };
    CM200DZ_HighSpeed_t high_speed = {
        .torque_command_nm_x10 = -300,
        .torque_feedback_nm_x10 = -281,
        .motor_speed_rpm = 1200,
        .dc_bus_voltage_v_x10 = 4000,
    };

    TEST_ASSERT_FALSE(CM200DZ_UnpackHighSpeed(&msg, &high_speed));
    TEST_ASSERT_EQUAL_INT16(-300, high_speed.torque_command_nm_x10);
    TEST_ASSERT_EQUAL_INT16(-281, high_speed.torque_feedback_nm_x10);
    TEST_ASSERT_EQUAL_INT16(1200, high_speed.motor_speed_rpm);
    TEST_ASSERT_EQUAL_INT16(4000, high_speed.dc_bus_voltage_v_x10);
}
