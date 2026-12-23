#include "ev_verify.h"
#include "ev_verify_internal.h"

#ifdef HAL_UART_MODULE_ENABLED

#define UART_MAX_XFER 64U

ev_verify_status_t ev_verify_uart_peripheral(UART_HandleTypeDef* huart,
                                             ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (huart == NULL || huart->Instance == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    uint32_t err = HAL_UART_GetError(huart);
    if (huart->gState == HAL_UART_STATE_RESET) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, err, 0, 0);
    }
    uint32_t cr1 = huart->Instance->CR1;
    if ((cr1 & USART_CR1_UE) == 0U) {
        return ev_fail(detail, EV_VERIFY_ERR_DISABLED, err, 0, 0);
    }
    /* A direction CubeMX set to TX-only or RX-only is legitimate, so only fail when the mode
     * the handle was configured for is not actually enabled in hardware. */
    uint32_t want = huart->Init.Mode & (USART_CR1_TE | USART_CR1_RE);
    if ((cr1 & want) != want) {
        return ev_fail(detail, EV_VERIFY_ERR_DISABLED, err, want, cr1 & want);
    }
    if (err != HAL_UART_ERROR_NONE) {
        return ev_fail(detail, EV_VERIFY_ERR_BUS_ERROR, err, 0, 0);
    }
    return EV_VERIFY_OK;
}

static void flush_rx(UART_HandleTypeDef* huart) {
    uint8_t junk;
    while (HAL_UART_Receive(huart, &junk, 1, 0) == HAL_OK) {
    }
    __HAL_UART_CLEAR_FLAG(huart,
                          UART_CLEAR_OREF | UART_CLEAR_NEF | UART_CLEAR_PEF | UART_CLEAR_FEF);
    huart->ErrorCode = HAL_UART_ERROR_NONE;
}

ev_verify_status_t ev_verify_uart_query(UART_HandleTypeDef* huart, const uint8_t* cmd,
                                        size_t cmd_len, const uint8_t* expected,
                                        size_t expected_len, uint32_t timeout_ms,
                                        ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (huart == NULL || expected == NULL || (cmd == NULL && cmd_len > 0U)) {
        return EV_VERIFY_ERR_NULL;
    }
    if (expected_len == 0U || expected_len > UART_MAX_XFER || cmd_len > UART_MAX_XFER) {
        return EV_VERIFY_ERR_ARG;
    }
    flush_rx(huart);
    if (cmd_len > 0U && HAL_UART_Transmit(huart, (uint8_t*)(uintptr_t)cmd, (uint16_t)cmd_len,
                                          timeout_ms) != HAL_OK) {
        return ev_fail(detail, EV_VERIFY_ERR_TIMEOUT, HAL_UART_GetError(huart), 0, 0);
    }
    uint8_t rx[UART_MAX_XFER] = {0};
    HAL_StatusTypeDef hs = HAL_UART_Receive(huart, rx, (uint16_t)expected_len, timeout_ms);
    if (hs == HAL_TIMEOUT) {
        return ev_fail(detail, EV_VERIFY_ERR_NO_RESPONSE, HAL_UART_GetError(huart), 0, 0);
    }
    if (hs != HAL_OK) {
        return ev_fail(detail, EV_VERIFY_ERR_BUS_ERROR, HAL_UART_GetError(huart), 0, 0);
    }
    size_t bad = 0;
    if (!ev_bytes_match(rx, expected, NULL, expected_len, &bad)) {
        return ev_fail(detail, EV_VERIFY_ERR_MISMATCH, 0, expected[bad], rx[bad]);
    }
    return EV_VERIFY_OK;
}

ev_verify_status_t ev_verify_uart_loopback(UART_HandleTypeDef* huart, const uint8_t* tx, size_t len,
                                           uint32_t timeout_ms, ev_verify_detail_t* detail) {
    if (tx == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    if (len == 0U || len > UART_MAX_XFER) {
        return EV_VERIFY_ERR_ARG;
    }
    /* Each byte must come straight back. One at a time: the receiver holds a single byte, so a
     * burst would overrun it. */
    for (size_t i = 0; i < len; i++) {
        ev_verify_status_t st =
            ev_verify_uart_query(huart, &tx[i], 1, &tx[i], 1, timeout_ms, detail);
        if (st != EV_VERIFY_OK) {
            return st;
        }
    }
    return EV_VERIFY_OK;
}

#endif /* HAL_UART_MODULE_ENABLED */
