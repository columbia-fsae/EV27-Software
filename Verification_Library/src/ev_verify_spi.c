#include "ev_verify.h"
#include "ev_verify_internal.h"

#ifdef HAL_SPI_MODULE_ENABLED

#define SPI_MAX_XFER 32U

ev_verify_status_t ev_verify_spi_peripheral(SPI_HandleTypeDef* hspi, ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hspi == NULL || hspi->Instance == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    uint32_t err = HAL_SPI_GetError(hspi);
    if (hspi->State == HAL_SPI_STATE_RESET) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, err, 0, 0);
    }
    if ((hspi->Instance->CR1 & SPI_CR1_SPE) == 0U) {
        return ev_fail(detail, EV_VERIFY_ERR_DISABLED, err, 0, 0);
    }
    if (err != HAL_SPI_ERROR_NONE) {
        return ev_fail(detail, EV_VERIFY_ERR_BUS_ERROR, err, 0, 0);
    }
    return EV_VERIFY_OK;
}

/* One full-duplex transfer; maps a HAL failure onto TIMEOUT / BUS_ERROR. */
static ev_verify_status_t transfer(SPI_HandleTypeDef* hspi, const uint8_t* tx, uint8_t* rx,
                                   size_t len, uint32_t timeout_ms, ev_verify_detail_t* detail) {
    HAL_StatusTypeDef hs =
        HAL_SPI_TransmitReceive(hspi, (uint8_t*)(uintptr_t)tx, rx, (uint16_t)len, timeout_ms);
    if (hs == HAL_OK) {
        return EV_VERIFY_OK;
    }
    return ev_fail(detail, (hs == HAL_TIMEOUT) ? EV_VERIFY_ERR_TIMEOUT : EV_VERIFY_ERR_BUS_ERROR,
                   HAL_SPI_GetError(hspi), 0, 0);
}

ev_verify_status_t ev_verify_spi_loopback(SPI_HandleTypeDef* hspi, const uint8_t* tx, size_t len,
                                          uint32_t timeout_ms, ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hspi == NULL || tx == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    if (len == 0U || len > SPI_MAX_XFER) {
        return EV_VERIFY_ERR_ARG;
    }
    uint8_t rx[SPI_MAX_XFER];
    ev_verify_status_t st = transfer(hspi, tx, rx, len, timeout_ms, detail);
    size_t bad = 0;
    if (st == EV_VERIFY_OK && !ev_bytes_match(rx, tx, NULL, len, &bad)) {
        st = ev_fail(detail, EV_VERIFY_ERR_MISMATCH, 0, tx[bad], rx[bad]);
    }
    return st;
}

ev_verify_status_t ev_verify_spi_read(SPI_HandleTypeDef* hspi, GPIO_TypeDef* cs_port,
                                      uint16_t cs_pin, const uint8_t* cmd, size_t cmd_len,
                                      uint8_t* out, size_t len, const uint8_t* expected,
                                      const uint8_t* mask, uint32_t timeout_ms,
                                      ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hspi == NULL || cs_port == NULL || (cmd == NULL && cmd_len > 0U)) {
        return EV_VERIFY_ERR_NULL;
    }
    if (len == 0U || cmd_len + len > SPI_MAX_XFER) {
        return EV_VERIFY_ERR_ARG;
    }
    /* Command bytes, then 0xFF filler clocked out while the reply comes back. */
    uint8_t tx[SPI_MAX_XFER];
    uint8_t rx[SPI_MAX_XFER];
    memset(tx, 0xFF, sizeof tx);
    if (cmd_len > 0U) {
        memcpy(tx, cmd, cmd_len);
    }

    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_RESET);
    ev_verify_status_t st = transfer(hspi, tx, rx, cmd_len + len, timeout_ms, detail);
    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_SET);
    if (st != EV_VERIFY_OK) {
        return st;
    }

    const uint8_t* reply = &rx[cmd_len];
    if (out != NULL) {
        memcpy(out, reply, len);
    }
    size_t bad = 0;
    if (expected != NULL && !ev_bytes_match(reply, expected, mask, len, &bad)) {
        return ev_fail(detail, EV_VERIFY_ERR_MISMATCH, 0, expected[bad], reply[bad]);
    }
    return EV_VERIFY_OK;
}

#endif /* HAL_SPI_MODULE_ENABLED */
