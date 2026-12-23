#include "ev_verify.h"
#include "ev_verify_internal.h"

#ifdef HAL_I2C_MODULE_ENABLED

#define I2C_ADDR_MIN 0x08U
#define I2C_ADDR_MAX 0x77U

static bool addr_ok(uint8_t addr7) { return addr7 >= I2C_ADDR_MIN && addr7 <= I2C_ADDR_MAX; }

ev_verify_status_t ev_verify_i2c_peripheral(I2C_HandleTypeDef* hi2c, ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hi2c == NULL || hi2c->Instance == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    uint32_t err = HAL_I2C_GetError(hi2c);
    if (hi2c->State == HAL_I2C_STATE_RESET) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, err, 0, 0);
    }
    if ((hi2c->Instance->CR1 & I2C_CR1_PE) == 0U) {
        return ev_fail(detail, EV_VERIFY_ERR_DISABLED, err, 0, 0);
    }
    /* BUSY set while the HAL is idle means SDA or SCL is being held low. */
    if (hi2c->State == HAL_I2C_STATE_READY && (hi2c->Instance->ISR & I2C_ISR_BUSY) != 0U) {
        return ev_fail(detail, EV_VERIFY_ERR_BUS_STUCK, err, 0, hi2c->Instance->ISR);
    }
    /* Arbitration loss / bus error / overrun left over from earlier traffic. */
    if ((err & (HAL_I2C_ERROR_BERR | HAL_I2C_ERROR_ARLO | HAL_I2C_ERROR_OVR)) != 0U) {
        return ev_fail(detail, EV_VERIFY_ERR_BUS_ERROR, err, 0, 0);
    }
    return EV_VERIFY_OK;
}

ev_verify_status_t ev_verify_i2c_device(I2C_HandleTypeDef* hi2c, uint8_t addr7,
                                        uint32_t timeout_ms) {
    if (hi2c == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    if (!addr_ok(addr7)) {
        return EV_VERIFY_ERR_ARG;
    }
    /* HAL wants the address shifted left one (room for the R/W bit). */
    HAL_StatusTypeDef hs = HAL_I2C_IsDeviceReady(hi2c, (uint16_t)(addr7 << 1), 2, timeout_ms);
    return (hs == HAL_OK) ? EV_VERIFY_OK : EV_VERIFY_ERR_NO_RESPONSE;
}

ev_verify_status_t ev_verify_i2c_reg(I2C_HandleTypeDef* hi2c, uint8_t addr7, uint16_t reg,
                                     uint16_t reg_addr_size, uint8_t* out, size_t len,
                                     const uint8_t* expected, const uint8_t* mask,
                                     uint32_t timeout_ms, ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hi2c == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    if (!addr_ok(addr7) || len == 0U || len > UINT16_MAX ||
        (reg_addr_size != I2C_MEMADD_SIZE_8BIT && reg_addr_size != I2C_MEMADD_SIZE_16BIT)) {
        return EV_VERIFY_ERR_ARG;
    }
    uint8_t scratch[16];
    uint8_t* buf = out;
    if (buf == NULL) {
        if (len > sizeof(scratch)) {
            return EV_VERIFY_ERR_ARG; /* need a caller buffer for long reads */
        }
        buf = scratch;
    }

    HAL_StatusTypeDef hs = HAL_I2C_Mem_Read(hi2c, (uint16_t)(addr7 << 1), reg, reg_addr_size, buf,
                                            (uint16_t)len, timeout_ms);
    if (hs != HAL_OK) {
        uint32_t err = HAL_I2C_GetError(hi2c);
        /* AF (NACK) = nobody home; anything else is a bus problem or a timeout. */
        ev_verify_status_t st = ((err & HAL_I2C_ERROR_AF) != 0U) ? EV_VERIFY_ERR_NO_RESPONSE
                                : (hs == HAL_TIMEOUT)            ? EV_VERIFY_ERR_TIMEOUT
                                                                 : EV_VERIFY_ERR_BUS_ERROR;
        return ev_fail(detail, st, err, 0, 0);
    }

    size_t bad = 0;
    if (expected != NULL && !ev_bytes_match(buf, expected, mask, len, &bad)) {
        return ev_fail(detail, EV_VERIFY_ERR_MISMATCH, 0, expected[bad], buf[bad]);
    }
    return EV_VERIFY_OK;
}

ev_verify_status_t ev_verify_i2c_scan(I2C_HandleTypeDef* hi2c, uint8_t* found, size_t max,
                                      size_t* count) {
    if (hi2c == NULL || count == NULL || (found == NULL && max > 0U)) {
        return EV_VERIFY_ERR_NULL;
    }
    size_t n = 0;
    for (uint8_t addr = I2C_ADDR_MIN; addr <= I2C_ADDR_MAX; addr++) {
        if (ev_verify_i2c_device(hi2c, addr, 10) == EV_VERIFY_OK) {
            if (n < max) {
                found[n] = addr;
            }
            n++;
        }
    }
    *count = n;
    return EV_VERIFY_OK;
}

#endif /* HAL_I2C_MODULE_ENABLED */
