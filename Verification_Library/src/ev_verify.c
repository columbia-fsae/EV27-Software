#include "ev_verify.h"

#include "ev_verify_internal.h"

const char* ev_verify_status_str(ev_verify_status_t status) {
    static const char* const names[] = {
        "OK",        "NULL",     "NOT_READY", "DISABLED", "BUS_STUCK", "NO_RESPONSE",
        "BUS_ERROR", "MISMATCH", "TIMEOUT",   "RANGE",    "ARG",
    };
    return ((size_t)status < sizeof names / sizeof names[0]) ? names[status] : "UNKNOWN";
}

bool ev_bytes_match(const uint8_t* actual, const uint8_t* expected, const uint8_t* mask, size_t len,
                    size_t* bad_index) {
    for (size_t i = 0; i < len; i++) {
        uint8_t m = (mask != NULL) ? mask[i] : 0xFFU;
        if ((actual[i] & m) != (expected[i] & m)) {
            if (bad_index != NULL) {
                *bad_index = i;
            }
            return false;
        }
    }
    return true;
}

#ifdef HAL_GPIO_MODULE_ENABLED
ev_verify_status_t ev_verify_gpio_level(GPIO_TypeDef* port, uint16_t pin, bool expected) {
    if (port == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    bool high = (HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_SET);
    return (high == expected) ? EV_VERIFY_OK : EV_VERIFY_ERR_MISMATCH;
}

ev_verify_status_t ev_verify_gpio_pair(GPIO_TypeDef* out_port, uint16_t out_pin,
                                       GPIO_TypeDef* in_port, uint16_t in_pin) {
    if (out_port == NULL || in_port == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    ev_verify_status_t result = EV_VERIFY_OK;

    HAL_GPIO_WritePin(out_port, out_pin, GPIO_PIN_SET);
    if (HAL_GPIO_ReadPin(in_port, in_pin) != GPIO_PIN_SET) {
        result = EV_VERIFY_ERR_MISMATCH;
    }
    HAL_GPIO_WritePin(out_port, out_pin, GPIO_PIN_RESET);
    if (result == EV_VERIFY_OK && HAL_GPIO_ReadPin(in_port, in_pin) != GPIO_PIN_RESET) {
        result = EV_VERIFY_ERR_MISMATCH;
    }
    return result;
}
#endif

#ifdef HAL_ADC_MODULE_ENABLED
ev_verify_status_t ev_verify_adc_in_range(ADC_HandleTypeDef* hadc, uint32_t min_raw,
                                          uint32_t max_raw, uint32_t timeout_ms, uint32_t* raw_out,
                                          ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hadc == NULL || hadc->Instance == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    if (min_raw > max_raw) {
        return EV_VERIFY_ERR_ARG;
    }
    if (HAL_ADC_Start(hadc) != HAL_OK) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, HAL_ADC_GetError(hadc), 0, 0);
    }
    if (HAL_ADC_PollForConversion(hadc, timeout_ms) != HAL_OK) {
        (void)HAL_ADC_Stop(hadc);
        return ev_fail(detail, EV_VERIFY_ERR_TIMEOUT, HAL_ADC_GetError(hadc), 0, 0);
    }
    uint32_t raw = HAL_ADC_GetValue(hadc);
    (void)HAL_ADC_Stop(hadc);

    if (raw_out != NULL) {
        *raw_out = raw;
    }
    if (raw < min_raw || raw > max_raw) {
        return ev_fail(detail, EV_VERIFY_ERR_RANGE, 0, (raw < min_raw) ? min_raw : max_raw, raw);
    }
    return EV_VERIFY_OK;
}
#endif
