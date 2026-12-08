#include "managers/io_manager.h"

#include "cmsis_os.h"
#include "data/io.h"
#include "drivers/curr_sense.h"
#include "drivers/pwm.h"
#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern ADC_HandleTypeDef hadc2;
extern TIM_HandleTypeDef htim3;

static PWM_Output drs_pwm;
static osMutexId_t drs_pwm_mutex;
static bool drs_debug_timeout_active;
static uint32_t drs_debug_timeout_deadline;

#define IO_ADC_POLL_TIMEOUT_MS 5U
#define IO_ADC_MAX_COUNTS 4095U
#define IO_INPUT_12V_FULL_SCALE_MV 15000U
#define IO_OUTPUT_5V_FULL_SCALE_MV 5000U
#define IO_VREF_NOMINAL_MV 3300U
#define IO_VREF_DEFAULT_MV IO_VREF_NOMINAL_MV
#define IO_VREF_MIN_VALID_MV 2800U
#define IO_VREF_MAX_VALID_MV 3600U
#define IO_UPDATE_PERIOD_MS 10U
#define IO_DRS_DEBUG_TIMEOUT_MS 10000U

static HAL_StatusTypeDef _IO_ReadADCChannel(
    ADC_HandleTypeDef *adc,
    uint32_t channel,
    uint16_t *value);
static uint32_t _IO_ScaleADCToMillivolts(
    uint16_t raw,
    uint32_t vref_mv,
    uint32_t full_scale_mv);
static uint32_t _IO_CalculateVREF(void);
static void _IO_ReadDigitalInputs(void);
static void _IO_ReadAnalogInputs(uint32_t vref_mv);
static void _IO_ApplyDigitalOutputs(void);
static void _IO_UpdateEFuses(uint32_t vref_mv);
static void _IO_UpdateEFuse(EFuse *efuse, uint32_t vref_mv);
static void _IO_CheckDRSDebugTimeout(void);
static HAL_StatusTypeDef _IO_ApplyDRSPWM(
    bool enabled,
    uint16_t duty_permille);

HAL_StatusTypeDef IO_Manager_Init(void) {
    const osMutexAttr_t drs_pwm_mutex_attributes = {
        .name = "DRSPWM"
    };

    HAL_GPIO_WritePin(DRS_EN_GPIO_Port, DRS_EN_Pin, GPIO_PIN_RESET);
    /* BTG eFuse initialization: IN/EN, optional DEN, and IS ADC channel. */
    if (IO_InitEFuse(&batt_fans_L_efuse, "Batt_Fans_L_EFuse", Batt_Fans_L_IN_GPIO_Port, Batt_Fans_L_IN_Pin, BTG_DEN_GPIO_Port, BTG_DEN_Pin, &hadc1, ADC_CHANNEL_4) != HAL_OK) return HAL_ERROR;
    if (IO_InitEFuse(&batt_fans_R_efuse, "Batt_Fans_R_EFuse", Batt_Fans_R_IN_GPIO_Port, Batt_Fans_R_IN_Pin, BTG_DEN_GPIO_Port, BTG_DEN_Pin, &hadc1, ADC_CHANNEL_5) != HAL_OK) return HAL_ERROR;
    if (IO_InitEFuse(&rad_fans_efuse, "Rad_Fans_EFuse", Rad_Fans_IN_GPIO_Port, Rad_Fans_IN_Pin, BTG_DEN_GPIO_Port, BTG_DEN_Pin, &hadc1, ADC_CHANNEL_6) != HAL_OK) return HAL_ERROR;
    if (IO_InitEFuse(&pump_efuse, "Pump_EFuse", Pump_IN_GPIO_Port, Pump_IN_Pin, BTG_DEN_GPIO_Port, BTG_DEN_Pin, &hadc1, ADC_CHANNEL_7) != HAL_OK) return HAL_ERROR;
    if (IO_InitEFuse(&drs_efuse, "DRS_EFuse", DRS_EN_GPIO_Port, DRS_EN_Pin, NULL, 0U, &hadc1, ADC_CHANNEL_14) != HAL_OK) return HAL_ERROR;
    // Efuse configurations (need to update with real values once those are known)
    //if (IO_ConfigureEFuseCurrent(&batt_fans_L_efuse, zero_current_mv, sensitivity_uv_per_ma, open_load_ma, over_current_ma, short_circuit_ma) != HAL_OK) return HAL_ERROR;
    //if (IO_ConfigureEFuseCurrent(&batt_fans_R_efuse, zero_current_mv, sensitivity_uv_per_ma, open_load_ma, over_current_ma, short_circuit_ma) != HAL_OK) return HAL_ERROR;
    //if (IO_ConfigureEFuseCurrent(&rad_fans_efuse, zero_current_mv, sensitivity_uv_per_ma, open_load_ma, over_current_ma, short_circuit_ma) != HAL_OK) return HAL_ERROR;
    //if (IO_ConfigureEFuseCurrent(&pump_efuse, zero_current_mv, sensitivity_uv_per_ma, open_load_ma, over_current_ma, short_circuit_ma) != HAL_OK) return HAL_ERROR;
    //if (IO_ConfigureEFuseCurrent(&drs_efuse, zero_current_mv, sensitivity_uv_per_ma, open_load_ma, over_current_ma, short_circuit_ma) != HAL_OK) return HAL_ERROR;
    // Fault response configs based on above configs, need to determine what the correct response is given the situation
    // Fault-response order: open load, over-current, short circuit, diagnostic error, stale feedback. Repeat with load-specific choices.
    // if (IO_ConfigureEFuseFaultResponses(&batt_fans_L_efuse, EFUSE_FAULT_RESPONSE_REPORT_ONLY, EFUSE_FAULT_RESPONSE_DISABLE, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_REPORT_ONLY) != HAL_OK) return HAL_ERROR;
    // if (IO_ConfigureEFuseFaultResponses(&batt_fans_R_efuse, EFUSE_FAULT_RESPONSE_REPORT_ONLY, EFUSE_FAULT_RESPONSE_DISABLE, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_REPORT_ONLY) != HAL_OK) return HAL_ERROR;
    // if (IO_ConfigureEFuseFaultResponses(&rad_fans_efuse, EFUSE_FAULT_RESPONSE_REPORT_ONLY, EFUSE_FAULT_RESPONSE_DISABLE, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_REPORT_ONLY) != HAL_OK) return HAL_ERROR;
    // if (IO_ConfigureEFuseFaultResponses(&pump_efuse, EFUSE_FAULT_RESPONSE_REPORT_ONLY, EFUSE_FAULT_RESPONSE_DISABLE, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_REPORT_ONLY) != HAL_OK) return HAL_ERROR;
    // if (IO_ConfigureEFuseFaultResponses(&drs_efuse, EFUSE_FAULT_RESPONSE_REPORT_ONLY, EFUSE_FAULT_RESPONSE_DISABLE, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_LATCH_OFF, EFUSE_FAULT_RESPONSE_REPORT_ONLY) != HAL_OK) return HAL_ERROR;
    /* DRS PWM on PB4 is separate from the PB3 EN and PC4 IS eFuse interface. */
    // Initialize Digital IO
    if (IO_InitDigitalIO(&bspd_latched) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&bspd_fault) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&imd_latched) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&bms_latched) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&sdc_post_raw) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&sdc_post_ils) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&sdc_post_buttons) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&rtm_lamp_check) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&rtd) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&TSSI_green) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&TSSI_red) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&brake_light) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&buzzer) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&data_rail_enable) != HAL_OK) return HAL_ERROR;
    if (IO_InitDigitalIO(&data_rail_den) != HAL_OK) return HAL_ERROR;
    //Initialize Analog/Digital/Current IO
    if (IO_InitAnalogIO(&apps1) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&apps2) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&front_brake_pressure) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&rear_brake_pressure) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&input_voltage_12v_raw) != HAL_OK) return HAL_ERROR;
    if (IO_InitVSense(&input_voltage_12v) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&output_voltage_5v_raw) != HAL_OK) return HAL_ERROR;
    if (IO_InitVSense(&output_voltage_5v) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&data_rail_sns) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&lv_current_raw) != HAL_OK) return HAL_ERROR;
    if (IO_InitCurrent(&lv_current) != HAL_OK) return HAL_ERROR;
    if (IO_InitAnalogIO(&hv_current_raw) != HAL_OK) return HAL_ERROR;
    if (IO_InitCurrent(&hv_current) != HAL_OK) return HAL_ERROR;
    //PWM Init seperate
    drs_pwm_mutex = osMutexNew(&drs_pwm_mutex_attributes);
    if (drs_pwm_mutex == NULL) return HAL_ERROR;
    drs_debug_timeout_active = false;
    drs_debug_timeout_deadline = 0U;
    if (PWM_Init(&drs_pwm, &htim3, TIM_CHANNEL_1) != HAL_OK) return HAL_ERROR;
    if (PWM_SetDutyPermille(&drs_pwm, 0U) != HAL_OK) return HAL_ERROR;
    if (PWM_Start(&drs_pwm) != HAL_OK)  return HAL_ERROR;
    return HAL_OK;
}

void IO_Manager_Task(void *argument)
{
    uint32_t next_wake;

    (void)argument;
    next_wake = osKernelGetTickCount();

    for (;;) {
        uint32_t vref_mv = _IO_CalculateVREF();

        _IO_ReadDigitalInputs();
        _IO_ReadAnalogInputs(vref_mv);
        _IO_UpdateEFuses(vref_mv);
        _IO_CheckDRSDebugTimeout();
        _IO_ApplyDigitalOutputs();

        next_wake += IO_UPDATE_PERIOD_MS;
        if (osDelayUntil(next_wake) != osOK) {
            /* Recover cleanly if an update cycle overruns its deadline. */
            next_wake = osKernelGetTickCount();
        }
    }
}

static HAL_StatusTypeDef _IO_ReadADCChannel(
    ADC_HandleTypeDef *adc,
    uint32_t channel,
    uint16_t *value)
{
    ADC_ChannelConfTypeDef config = {0};

    if (adc == NULL || value == NULL) {
        return HAL_ERROR;
    }

    config.Channel = channel;
    config.Rank = 1U;
    config.SamplingTime = ADC_SAMPLETIME_144CYCLES;

    if (HAL_ADC_ConfigChannel(adc, &config) != HAL_OK) {
        return HAL_ERROR;
    }

    if (HAL_ADC_Start(adc) != HAL_OK) {
        return HAL_ERROR;
    }

    if (HAL_ADC_PollForConversion(adc, IO_ADC_POLL_TIMEOUT_MS) != HAL_OK) {
        (void)HAL_ADC_Stop(adc);
        return HAL_ERROR;
    }

    *value = (uint16_t)HAL_ADC_GetValue(adc);

    return HAL_ADC_Stop(adc);
}

static uint32_t _IO_ScaleADCToMillivolts(
    uint16_t raw,
    uint32_t vref_mv,
    uint32_t full_scale_mv)
{
    uint64_t denominator;
    uint64_t numerator;

    if (vref_mv == 0U) {
        return 0U;
    }

    /* Full-scale constants are defined at nominal VREF; correct them using
       the measured VREF before converting the divider output. */
    numerator = (uint64_t)raw * (uint64_t)vref_mv *
                (uint64_t)full_scale_mv;
    denominator = (uint64_t)IO_ADC_MAX_COUNTS *
                  (uint64_t)IO_VREF_NOMINAL_MV;

    return (uint32_t)((numerator + (denominator / 2ULL)) / denominator);
}

static uint32_t _IO_CalculateVREF(void)
{
    static uint32_t last_valid_vref_mv = IO_VREF_DEFAULT_MV;
    uint16_t raw;

    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_VREFINT, &raw) == HAL_OK &&
        raw != 0U) {
        uint32_t measured_vref_mv = __LL_ADC_CALC_VREFANALOG_VOLTAGE(
            raw,
            LL_ADC_RESOLUTION_12B);

        if (measured_vref_mv >= IO_VREF_MIN_VALID_MV &&
            measured_vref_mv <= IO_VREF_MAX_VALID_MV) {
            last_valid_vref_mv = measured_vref_mv;
        }
    }

    return last_valid_vref_mv;
}

static void _IO_ReadDigitalInputs(void)
{
    IO_SetDigitalIO(&rtd, HAL_GPIO_ReadPin(RTD_GPIO_Port, RTD_Pin) == GPIO_PIN_SET);
    IO_SetDigitalIO(&bspd_latched, HAL_GPIO_ReadPin(BSPD_Latched_GPIO_Port, BSPD_Latched_Pin) == GPIO_PIN_SET);
    IO_SetDigitalIO(&bspd_fault, HAL_GPIO_ReadPin(BSPD_Fault_GPIO_Port, BSPD_Fault_Pin) == GPIO_PIN_SET);
    IO_SetDigitalIO(&imd_latched, HAL_GPIO_ReadPin(IMD_Latched_GPIO_Port, IMD_Latched_Pin) == GPIO_PIN_SET);
    IO_SetDigitalIO(&bms_latched, HAL_GPIO_ReadPin(BMS_Latched_GPIO_Port, BMS_Latched_Pin) == GPIO_PIN_SET);
    IO_SetDigitalIO(&sdc_post_raw, HAL_GPIO_ReadPin(SDC_Post_Raw_GPIO_Port, SDC_Post_Raw_Pin) == GPIO_PIN_SET);
    IO_SetDigitalIO(&sdc_post_ils, HAL_GPIO_ReadPin(SDC_Post_ILs_GPIO_Port, SDC_Post_ILs_Pin) == GPIO_PIN_SET);
    IO_SetDigitalIO(&sdc_post_buttons, HAL_GPIO_ReadPin(SDC_Post_Buttons_GPIO_Port, SDC_Post_Buttons_Pin) == GPIO_PIN_SET);
}

static void _IO_ReadAnalogInputs(uint32_t vref_mv)
{
    int32_t converted_ma;
    int32_t filtered_ma;
    uint16_t raw;

    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_13, &raw) == HAL_OK) {
        IO_SetAnalogIO(&apps1, raw);
    }
    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_0, &raw) == HAL_OK) {
        IO_SetAnalogIO(&apps2, raw);
    }
    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_1, &raw) == HAL_OK) {
        IO_SetAnalogIO(&front_brake_pressure, raw);
    }
    if (_IO_ReadADCChannel(&hadc2, ADC_CHANNEL_2, &raw) == HAL_OK) {
        IO_SetAnalogIO(&rear_brake_pressure, raw);
    }
    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_10, &raw) == HAL_OK) {
        IO_SetAnalogIO(&lv_current_raw, raw);
        converted_ma = CurrSense_CalculateLV(raw, vref_mv);
        filtered_ma = MovingAverage_Update(&lv_current.ma, converted_ma);
        IO_SetCurrent(&lv_current, filtered_ma);
    }
    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_3, &raw) == HAL_OK) {
        IO_SetAnalogIO(&hv_current_raw, raw);
        converted_ma = CurrSense_CalculateHV(raw, vref_mv);
        filtered_ma = MovingAverage_Update(&hv_current.ma, converted_ma);
        IO_SetCurrent(&hv_current, filtered_ma);
    }
    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_11, &raw) == HAL_OK) {
        IO_SetAnalogIO(&input_voltage_12v_raw, raw);
        IO_SetVSense(
            &input_voltage_12v,
            _IO_ScaleADCToMillivolts(
                raw,
                vref_mv,
                IO_INPUT_12V_FULL_SCALE_MV));
    }
    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_12, &raw) == HAL_OK) {
        IO_SetAnalogIO(&output_voltage_5v_raw, raw);
        IO_SetVSense(
            &output_voltage_5v,
            _IO_ScaleADCToMillivolts(
                raw,
                vref_mv,
                IO_OUTPUT_5V_FULL_SCALE_MV));
    }
    if (_IO_ReadADCChannel(&hadc1, ADC_CHANNEL_15, &raw) == HAL_OK) {
        IO_SetAnalogIO(&data_rail_sns, raw);
    }
}

static void _IO_ApplyDigitalOutputs(void)
{
    HAL_GPIO_WritePin(TSSI_Green_EN_GPIO_Port, TSSI_Green_EN_Pin,
        IO_GetDigitalIO(&TSSI_green) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(TSSI_Red_En_GPIO_Port, TSSI_Red_En_Pin,
        IO_GetDigitalIO(&TSSI_red) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(Brake_Light_EN_GPIO_Port, Brake_Light_EN_Pin,
        IO_GetDigitalIO(&brake_light) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(Buzzer_EN_GPIO_Port, Buzzer_EN_Pin,
        IO_GetDigitalIO(&buzzer) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(Data_Rail_EN_GPIO_Port, Data_Rail_EN_Pin,
        IO_GetDigitalIO(&data_rail_enable) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(Data_Rail_Diag_En_GPIO_Port, Data_Rail_Diag_En_Pin,
        IO_GetDigitalIO(&data_rail_den) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(RTM_Lamp_Check_GPIO_Port, RTM_Lamp_Check_Pin,
        IO_GetDigitalIO(&rtm_lamp_check) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void _IO_UpdateEFuse(EFuse *efuse, uint32_t vref_mv)
{
    uint16_t raw;

    if (efuse == NULL) {
        return;
    }

    if (_IO_ReadADCChannel(efuse->adc, efuse->is_channel, &raw) == HAL_OK) {
        (void)IO_UpdateEFuseRaw(efuse, raw, vref_mv);
    } else {
        (void)IO_SetEFuseStatus(efuse, EFUSE_STATUS_STALE);
    }

    (void)IO_EnforceEFuseFaultResponse(efuse);
}

static void _IO_UpdateEFuses(uint32_t vref_mv)
{
    _IO_UpdateEFuse(&batt_fans_L_efuse, vref_mv);
    _IO_UpdateEFuse(&batt_fans_R_efuse, vref_mv);
    _IO_UpdateEFuse(&rad_fans_efuse, vref_mv);
    _IO_UpdateEFuse(&pump_efuse, vref_mv);
    _IO_UpdateEFuse(&drs_efuse, vref_mv);
}

static HAL_StatusTypeDef _IO_ApplyDRSPWM(
    bool enabled,
    uint16_t duty_permille)
{
    HAL_StatusTypeDef status;

    if (duty_permille > PWM_DUTY_PERMILLE_MAX) {
        return HAL_ERROR;
    }

    if (!enabled) {
        status = IO_SetEFuseCommand(&drs_efuse, false);
        if (PWM_SetDutyPermille(&drs_pwm, 0U) != HAL_OK) {
            status = HAL_ERROR;
        }
        return status;
    }

    status = PWM_SetDutyPermille(&drs_pwm, duty_permille);
    if (status != HAL_OK) {
        return status;
    }

    status = IO_SetEFuseCommand(&drs_efuse, true);
    if (status != HAL_OK) {
        (void)PWM_SetDutyPermille(&drs_pwm, 0U);
    }
    return status;
}

HAL_StatusTypeDef IO_SetDRSPWM(
    bool enabled,
    uint16_t duty_permille)
{
    HAL_StatusTypeDef status;

    if (duty_permille > PWM_DUTY_PERMILLE_MAX ||
        drs_pwm_mutex == NULL ||
        osMutexAcquire(drs_pwm_mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    /* A normal firmware command takes ownership away from debug CAN. */
    drs_debug_timeout_active = false;
    status = _IO_ApplyDRSPWM(enabled, duty_permille);

    (void)osMutexRelease(drs_pwm_mutex);
    return status;
}

HAL_StatusTypeDef IO_SetDRSPWMDebug(
    bool enabled,
    uint16_t duty_permille)
{
    HAL_StatusTypeDef status;

    if (duty_permille > PWM_DUTY_PERMILLE_MAX ||
        drs_pwm_mutex == NULL ||
        osMutexAcquire(drs_pwm_mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    status = _IO_ApplyDRSPWM(enabled, duty_permille);
    if (status == HAL_OK) {
        drs_debug_timeout_active = enabled;
        drs_debug_timeout_deadline =
            osKernelGetTickCount() + IO_DRS_DEBUG_TIMEOUT_MS;
    } else if (!enabled) {
        /* Retry a failed disable from the manager task. */
        drs_debug_timeout_active = true;
        drs_debug_timeout_deadline = osKernelGetTickCount();
    } else {
        drs_debug_timeout_active = false;
    }

    (void)osMutexRelease(drs_pwm_mutex);
    return status;
}

static void _IO_CheckDRSDebugTimeout(void)
{
    uint32_t now;

    if (drs_pwm_mutex == NULL ||
        osMutexAcquire(drs_pwm_mutex, osWaitForever) != osOK) {
        return;
    }

    now = osKernelGetTickCount();
    if (drs_debug_timeout_active &&
        (int32_t)(now - drs_debug_timeout_deadline) >= 0) {
        if (_IO_ApplyDRSPWM(false, 0U) == HAL_OK) {
            drs_debug_timeout_active = false;
        } else {
            /* Keep retrying the safe state on following manager cycles. */
            drs_debug_timeout_deadline = now;
        }
    }

    (void)osMutexRelease(drs_pwm_mutex);
}

uint16_t IO_GetDRSPWMDutyPermille(void)
{
    uint16_t duty_permille;

    if (drs_pwm_mutex == NULL ||
        osMutexAcquire(drs_pwm_mutex, osWaitForever) != osOK) {
        return 0U;
    }

    duty_permille = PWM_GetDutyPermille(&drs_pwm);
    (void)osMutexRelease(drs_pwm_mutex);
    return duty_permille;
}
