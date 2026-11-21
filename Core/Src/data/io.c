#include "data/io.h"

#include <limits.h>

#define IO_ADC_MAX_COUNTS 4095U

static HAL_StatusTypeDef _IO_ConvertRawCurrent(
    uint16_t raw,
    uint32_t vref_mv,
    int32_t zero_current_mv,
    uint32_t sensitivity_uv_per_ma,
    int32_t *current_ma);

EFuse batt_fans_L_efuse = {0};
EFuse batt_fans_R_efuse = {0};
EFuse rad_fans_efuse = {0};
EFuse pump_efuse = {0};
EFuse drs_efuse = {0};

DigitalIO bspd_latched = {0};
DigitalIO bspd_fault = {0};
DigitalIO rtm_lamp_check = {0};
DigitalIO imd_latched = {0};
DigitalIO bms_latched = {0};
DigitalIO sdc_post_raw = {0};
DigitalIO sdc_post_ils = {0};
DigitalIO sdc_post_buttons = {0};
DigitalIO rtd = {0};
DigitalIO TSSI_green = {0};
DigitalIO TSSI_red = {0};
DigitalIO brake_light = {0};
DigitalIO buzzer = {0};
DigitalIO data_rail_enable = {0};
DigitalIO data_rail_den = {0};
AnalogIO apps1 = {0};
AnalogIO apps2 = {0};
AnalogIO front_brake_pressure = {0};
AnalogIO rear_brake_pressure = {0};
AnalogIO input_voltage_12v_raw = {0};
VSense_t input_voltage_12v = {0};
AnalogIO output_voltage_5v_raw = {0};
VSense_t output_voltage_5v = {0};
AnalogIO data_rail_sns = {0};

AnalogIO lv_current_raw = {0};
Current lv_current = {0};
AnalogIO hv_current_raw = {0};
Current hv_current = {0};

HAL_StatusTypeDef IO_InitDigitalIO(DigitalIO* dio, const char* mutex_name) {
    if (dio == NULL || mutex_name == NULL) return HAL_ERROR;

    const osMutexAttr_t dio_mutex_attr = {
        .name = mutex_name
    };

    dio->mutex = osMutexNew(&dio_mutex_attr);
    if (dio->mutex == NULL) return HAL_ERROR;

    dio-> value = 0;
    dio->last_updated = 0;

    return HAL_OK;
}
HAL_StatusTypeDef IO_InitAnalogIO(AnalogIO* aio, const char* mutex_name) {
    if (aio == NULL || mutex_name == NULL) {
        return HAL_ERROR;
    }

    const osMutexAttr_t aio_mutex_attr = {
        .name = mutex_name
    };

    aio->mutex = osMutexNew(&aio_mutex_attr);
    if (aio->mutex == NULL) {
        return HAL_ERROR;
    }

    aio-> value = 0;
    aio->last_updated = 0;

    return HAL_OK;
}

HAL_StatusTypeDef IO_InitCurrent(Current *current, const char *mutex_name)
{
    if (current == NULL || mutex_name == NULL) {
        return HAL_ERROR;
    }

    const osMutexAttr_t current_mutex_attr = {
        .name = mutex_name
    };

    current->mutex = osMutexNew(&current_mutex_attr);
    if (current->mutex == NULL) {
        return HAL_ERROR;
    }

    MovingAverage_Init(&current->ma, MA_WINDOW_SIZE);
    current->zero_current_mv = 0;
    current->sensitivity_uv_per_ma = 0U;
    current->calibration_valid = false;
    current->value = 0;
    current->last_updated = 0U;

    return HAL_OK;
}

HAL_StatusTypeDef IO_ConfigureCurrentSense(
    Current *current,
    int32_t zero_current_mv,
    uint32_t sensitivity_uv_per_ma)
{
    if (current == NULL ||
        current->mutex == NULL ||
        zero_current_mv < 0 ||
        sensitivity_uv_per_ma == 0U) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(current->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    current->zero_current_mv = zero_current_mv;
    current->sensitivity_uv_per_ma = sensitivity_uv_per_ma;
    current->calibration_valid = true;
    MovingAverage_Init(&current->ma, MA_WINDOW_SIZE);

    if (osMutexRelease(current->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

HAL_StatusTypeDef IO_UpdateCurrentFromRaw(
    Current *current,
    uint16_t raw,
    uint32_t vref_mv)
{
    int32_t converted_ma;

    if (current == NULL || current->mutex == NULL) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(current->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    if (!current->calibration_valid ||
        _IO_ConvertRawCurrent(
            raw,
            vref_mv,
            current->zero_current_mv,
            current->sensitivity_uv_per_ma,
            &converted_ma) != HAL_OK) {
        (void)osMutexRelease(current->mutex);
        return HAL_ERROR;
    }

    current->value = MovingAverage_Update(&current->ma, converted_ma);
    current->last_updated = HAL_GetTick();

    if (osMutexRelease(current->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

HAL_StatusTypeDef IO_InitVSense(VSense_t* v, const char* mutex_name) {
    if (v == NULL || mutex_name == NULL) {
        return HAL_ERROR;
    }

    const osMutexAttr_t vsense_mutex_attr = {
        .name = mutex_name
    };

    v->mutex = osMutexNew(&vsense_mutex_attr);
    if (v->mutex == NULL) return HAL_ERROR;

    MovingAverage_Init(&v->ma, MA_WINDOW_SIZE*10);
    v->value = 0;
    v->last_updated = 0;

    return HAL_OK;
}

HAL_StatusTypeDef IO_InitEFuse(
    EFuse *efuse,
    const char *mutex_name,
    GPIO_TypeDef *in_port,
    uint16_t in_pin,
    GPIO_TypeDef *den_port,
    uint16_t den_pin,
    ADC_HandleTypeDef *adc,
    uint32_t is_channel)
{
    if (efuse == NULL ||
        mutex_name == NULL ||
        in_port == NULL ||
        adc == NULL ||
        ((den_port == NULL) != (den_pin == 0U))) {
        return HAL_ERROR;
    }

    const osMutexAttr_t mutex_attr = {
        .name = mutex_name
    };

    efuse->mutex = osMutexNew(&mutex_attr);
    if (efuse->mutex == NULL) {
        return HAL_ERROR;
    }

    efuse->in_port = in_port;
    efuse->in_pin = in_pin;

    efuse->den_port = den_port;
    efuse->den_pin = den_pin;

    efuse->adc = adc;
    efuse->is_channel = is_channel;

    efuse->command = false;
    efuse->output_enabled = false;
    efuse->diagnostic_enabled = false;

    efuse->current_raw = 0U;
    efuse->current_ma = 0;
    MovingAverage_Init(&efuse->current_ma_filter, MA_WINDOW_SIZE);

    efuse->zero_current_mv = 0;
    efuse->sensitivity_uv_per_ma = 0U;
    efuse->open_load_ma = 0;
    efuse->over_current_ma = 0;
    efuse->short_circuit_ma = 0;
    efuse->current_config_valid = false;

    efuse->open_load_response = EFUSE_FAULT_RESPONSE_REPORT_ONLY;
    efuse->over_current_response = EFUSE_FAULT_RESPONSE_REPORT_ONLY;
    efuse->short_circuit_response = EFUSE_FAULT_RESPONSE_REPORT_ONLY;
    efuse->diagnostic_error_response = EFUSE_FAULT_RESPONSE_REPORT_ONLY;
    efuse->stale_response = EFUSE_FAULT_RESPONSE_REPORT_ONLY;
    efuse->fault_latched = false;

    efuse->status = EFUSE_STATUS_OFF;
    efuse->last_updated = 0U;

    return HAL_OK;
}

HAL_StatusTypeDef IO_ConfigureEFuseFaultResponses(
    EFuse *efuse,
    EFuseFaultResponse open_load,
    EFuseFaultResponse over_current,
    EFuseFaultResponse short_circuit,
    EFuseFaultResponse diagnostic_error,
    EFuseFaultResponse stale)
{
    if (efuse == NULL ||
        efuse->mutex == NULL ||
        (uint32_t)open_load > (uint32_t)EFUSE_FAULT_RESPONSE_LATCH_OFF ||
        (uint32_t)over_current > (uint32_t)EFUSE_FAULT_RESPONSE_LATCH_OFF ||
        (uint32_t)short_circuit > (uint32_t)EFUSE_FAULT_RESPONSE_LATCH_OFF ||
        (uint32_t)diagnostic_error > (uint32_t)EFUSE_FAULT_RESPONSE_LATCH_OFF ||
        (uint32_t)stale > (uint32_t)EFUSE_FAULT_RESPONSE_LATCH_OFF) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    efuse->open_load_response = open_load;
    efuse->over_current_response = over_current;
    efuse->short_circuit_response = short_circuit;
    efuse->diagnostic_error_response = diagnostic_error;
    efuse->stale_response = stale;

    if (osMutexRelease(efuse->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

HAL_StatusTypeDef IO_ConfigureEFuseCurrent(
    EFuse *efuse,
    int32_t zero_current_mv,
    uint32_t sensitivity_uv_per_ma,
    int32_t open_load_ma,
    int32_t over_current_ma,
    int32_t short_circuit_ma)
{
    if (efuse == NULL ||
        efuse->mutex == NULL ||
        zero_current_mv < 0 ||
        sensitivity_uv_per_ma == 0U ||
        open_load_ma < 0 ||
        open_load_ma >= over_current_ma ||
        over_current_ma >= short_circuit_ma) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    efuse->zero_current_mv = zero_current_mv;
    efuse->sensitivity_uv_per_ma = sensitivity_uv_per_ma;
    efuse->open_load_ma = open_load_ma;
    efuse->over_current_ma = over_current_ma;
    efuse->short_circuit_ma = short_circuit_ma;
    efuse->current_config_valid = true;
    MovingAverage_Init(&efuse->current_ma_filter, MA_WINDOW_SIZE);

    if (osMutexRelease(efuse->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

HAL_StatusTypeDef IO_SetEFuseCommand(EFuse *efuse, bool command)
{
    if (efuse == NULL || efuse->mutex == NULL || efuse->in_port == NULL) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    if (command && efuse->fault_latched) {
        (void)osMutexRelease(efuse->mutex);
        return HAL_ERROR;
    }

    HAL_GPIO_WritePin(
        efuse->in_port,
        efuse->in_pin,
        command ? GPIO_PIN_SET : GPIO_PIN_RESET);

    efuse->command = command;
    efuse->output_enabled = command;
    if (!efuse->fault_latched) {
        efuse->status = command ? EFUSE_STATUS_ON : EFUSE_STATUS_OFF;
    }
    efuse->last_updated = HAL_GetTick();

    (void)osMutexRelease(efuse->mutex);
    return HAL_OK;
}

HAL_StatusTypeDef IO_EnforceEFuseFaultResponse(EFuse *efuse)
{
    EFuseFaultResponse response = EFUSE_FAULT_RESPONSE_REPORT_ONLY;

    if (efuse == NULL || efuse->mutex == NULL || efuse->in_port == NULL) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    switch (efuse->status) {
        case EFUSE_STATUS_OPEN_LOAD:
            response = efuse->open_load_response;
            break;
        case EFUSE_STATUS_OVER_CURRENT:
            response = efuse->over_current_response;
            break;
        case EFUSE_STATUS_SHORT_CIRCUIT:
            response = efuse->short_circuit_response;
            break;
        case EFUSE_STATUS_DIAGNOSTIC_ERROR:
            response = efuse->diagnostic_error_response;
            break;
        case EFUSE_STATUS_STALE:
            response = efuse->stale_response;
            break;
        default:
            break;
    }

    if (response == EFUSE_FAULT_RESPONSE_DISABLE ||
        response == EFUSE_FAULT_RESPONSE_LATCH_OFF) {
        HAL_GPIO_WritePin(efuse->in_port, efuse->in_pin, GPIO_PIN_RESET);
        efuse->command = false;
        efuse->output_enabled = false;
        efuse->fault_latched =
            (response == EFUSE_FAULT_RESPONSE_LATCH_OFF);
        efuse->last_updated = HAL_GetTick();
    }

    if (osMutexRelease(efuse->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

HAL_StatusTypeDef IO_ClearEFuseFault(EFuse *efuse)
{
    if (efuse == NULL || efuse->mutex == NULL) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    efuse->fault_latched = false;
    efuse->status = EFUSE_STATUS_OFF;
    efuse->last_updated = HAL_GetTick();

    if (osMutexRelease(efuse->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

EFuseStatus IO_GetEFuseStatus(EFuse *efuse)
{
    EFuseStatus status;

    if (efuse == NULL || efuse->mutex == NULL) {
        return EFUSE_STATUS_UNINITIALIZED;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return EFUSE_STATUS_UNINITIALIZED;
    }

    status = efuse->status;
    (void)osMutexRelease(efuse->mutex);

    return status;
}

HAL_StatusTypeDef IO_SetEFuseStatus(EFuse *efuse, EFuseStatus status)
{
    if (efuse == NULL ||
        efuse->mutex == NULL ||
        (uint32_t)status > (uint32_t)EFUSE_STATUS_STALE) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    if (!efuse->fault_latched) {
        efuse->status = status;
    }
    efuse->last_updated = HAL_GetTick();

    if (osMutexRelease(efuse->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

HAL_StatusTypeDef IO_UpdateEFuseRaw(
    EFuse *efuse,
    uint16_t current_raw,
    uint32_t vref_mv)
{
    int32_t converted_ma;
    bool conversion_valid = false;

    if (efuse == NULL || efuse->mutex == NULL) {
        return HAL_ERROR;
    }

    if (osMutexAcquire(efuse->mutex, osWaitForever) != osOK) {
        return HAL_ERROR;
    }

    efuse->current_raw = current_raw;

    if (efuse->current_config_valid &&
        _IO_ConvertRawCurrent(
            current_raw,
            vref_mv,
            efuse->zero_current_mv,
            efuse->sensitivity_uv_per_ma,
            &converted_ma) == HAL_OK) {
        conversion_valid = true;
        efuse->current_ma = MovingAverage_Update(
            &efuse->current_ma_filter,
            converted_ma);
    }

    if (efuse->fault_latched) {
        /* Preserve the original fault until IO_ClearEFuseFault() is called. */
    } else if (!efuse->command) {
        efuse->status = EFUSE_STATUS_OFF;
    } else if (!efuse->current_config_valid) {
        efuse->status = EFUSE_STATUS_ON;
    } else if (!conversion_valid) {
        efuse->status = EFUSE_STATUS_STALE;
    } else if (converted_ma >= efuse->short_circuit_ma) {
        efuse->status = EFUSE_STATUS_SHORT_CIRCUIT;
    } else if (converted_ma >= efuse->over_current_ma) {
        efuse->status = EFUSE_STATUS_OVER_CURRENT;
    } else if (efuse->current_ma <= efuse->open_load_ma) {
        efuse->status = EFUSE_STATUS_OPEN_LOAD;
    } else {
        efuse->status = EFUSE_STATUS_ON;
    }

    efuse->last_updated = HAL_GetTick();

    if (osMutexRelease(efuse->mutex) != osOK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

static HAL_StatusTypeDef _IO_ConvertRawCurrent(
    uint16_t raw,
    uint32_t vref_mv,
    int32_t zero_current_mv,
    uint32_t sensitivity_uv_per_ma,
    int32_t *current_ma)
{
    int64_t adc_uv;
    int64_t delta_uv;
    int64_t converted;

    if (current_ma == NULL ||
        vref_mv == 0U ||
        sensitivity_uv_per_ma == 0U) {
        return HAL_ERROR;
    }

    adc_uv = ((int64_t)raw * (int64_t)vref_mv * 1000LL) /
             (int64_t)IO_ADC_MAX_COUNTS;
    delta_uv = adc_uv - ((int64_t)zero_current_mv * 1000LL);

    if (delta_uv >= 0) {
        converted =
            (delta_uv + ((int64_t)sensitivity_uv_per_ma / 2LL)) /
            (int64_t)sensitivity_uv_per_ma;
    } else {
        converted =
            (delta_uv - ((int64_t)sensitivity_uv_per_ma / 2LL)) /
            (int64_t)sensitivity_uv_per_ma;
    }

    if (converted > INT32_MAX) {
        converted = INT32_MAX;
    } else if (converted < INT32_MIN) {
        converted = INT32_MIN;
    }

    *current_ma = (int32_t)converted;
    return HAL_OK;
}

bool IO_GetDigitalIO(DigitalIO *dio){
    bool val;

    osMutexAcquire(dio->mutex, osWaitForever);
    val = dio->value;
    osMutexRelease(dio->mutex);

    return val;
}

uint16_t IO_GetAnalogIO(AnalogIO *aio) {
    uint16_t val;

    osMutexAcquire(aio->mutex, osWaitForever);
    val = aio->value;
    osMutexRelease(aio->mutex);

    return val;
}

int32_t IO_GetCurrent(Current *c) {
    int32_t curr;

    osMutexAcquire(c->mutex, osWaitForever);
    curr = c->value;
    osMutexRelease(c->mutex);

    return curr;
}

uint32_t IO_GetVSense(VSense_t *v) {
    uint32_t val;

    osMutexAcquire(v->mutex, osWaitForever);
    val = v->value;
    osMutexRelease(v->mutex);

    return val;
}

void IO_SetDigitalIO(DigitalIO *dio, bool value) {
    uint32_t now = osKernelGetTickCount();

    osMutexAcquire(dio->mutex, osWaitForever);
    dio->value = value;
    dio->last_updated = now;
    osMutexRelease(dio->mutex);
}

void IO_SetAnalogIO(AnalogIO *aio, uint16_t value) {
    uint32_t now = osKernelGetTickCount();

    osMutexAcquire(aio->mutex, osWaitForever);
    aio->value = value;
    aio->last_updated = now;
    osMutexRelease(aio->mutex);
}

void IO_SetCurrent(Current *c, int32_t value) {
    uint32_t now = osKernelGetTickCount();

    osMutexAcquire(c->mutex, osWaitForever);
    c->value = value;
    c->last_updated = now;
    osMutexRelease(c->mutex);
}

void IO_SetVSense(VSense_t *v, uint32_t value) {
    uint32_t now = osKernelGetTickCount();

    osMutexAcquire(v->mutex, osWaitForever);
    v->value = value;
    v->last_updated = now;
    osMutexRelease(v->mutex);
}
