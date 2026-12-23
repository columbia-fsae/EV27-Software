/* Host tests: run the library's decision logic against a scripted fake HAL. */
#include <stdio.h>

#include "ev_verify.h"

/* ---------------------------------------------------------------- fake HAL behaviour */
uint8_t fake_i2c_present[128];
uint8_t fake_i2c_regs[256];
int fake_spi_miso_mode;
uint8_t fake_spi_device[32];
uint8_t fake_spi_last_tx[32];
int fake_uart_echo;
int fake_uart_corrupt;
GPIO_PinState fake_pin_levels[16];
static int fake_wire_from = -1; /* writing this pin index also drives fake_wire_to */
static int fake_wire_to = -1;
static uint8_t uart_last;
static int uart_have;
static uint32_t fake_tick;

uint32_t HAL_GetTick(void) { return fake_tick++; }

HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef* h, uint16_t addr, uint32_t trials,
                                        uint32_t timeout) {
    (void)trials;
    (void)timeout;
    h->ErrorCode = 0;
    return fake_i2c_present[(addr >> 1) & 0x7F] ? HAL_OK : HAL_ERROR;
}
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef* h, uint16_t addr, uint16_t reg,
                                   uint16_t reg_size, uint8_t* buf, uint16_t len,
                                   uint32_t timeout) {
    (void)reg_size;
    (void)timeout;
    if (!fake_i2c_present[(addr >> 1) & 0x7F]) {
        h->ErrorCode = HAL_I2C_ERROR_AF;
        return HAL_ERROR;
    }
    for (uint16_t i = 0; i < len; i++) {
        buf[i] = fake_i2c_regs[(reg + i) & 0xFF];
    }
    return HAL_OK;
}
uint32_t HAL_I2C_GetError(const I2C_HandleTypeDef* h) { return h->ErrorCode; }

HAL_StatusTypeDef HAL_SPI_TransmitReceive(SPI_HandleTypeDef* h, uint8_t* tx, uint8_t* rx,
                                          uint16_t len, uint32_t timeout) {
    (void)h;
    (void)timeout;
    for (uint16_t i = 0; i < len; i++) {
        fake_spi_last_tx[i] = tx[i];
        rx[i] = (fake_spi_miso_mode == 0)   ? tx[i]
                : (fake_spi_miso_mode == 1) ? 0x00
                : (fake_spi_miso_mode == 2) ? 0xFF
                                            : fake_spi_device[i];
    }
    return HAL_OK;
}
uint32_t HAL_SPI_GetError(const SPI_HandleTypeDef* h) { return h->ErrorCode; }

HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef* h, uint8_t* tx, uint16_t len,
                                    uint32_t timeout) {
    (void)h;
    (void)timeout;
    if (len > 0) {
        uart_last = tx[len - 1];
        uart_have = fake_uart_echo;
    }
    return HAL_OK;
}
HAL_StatusTypeDef HAL_UART_Receive(UART_HandleTypeDef* h, uint8_t* rx, uint16_t len,
                                   uint32_t timeout) {
    (void)h;
    (void)timeout;
    (void)len;
    if (!uart_have) {
        return HAL_TIMEOUT;
    }
    uart_have = 0;
    rx[0] = fake_uart_corrupt ? (uint8_t)(uart_last ^ 0x01U) : uart_last;
    return HAL_OK;
}
uint32_t HAL_UART_GetError(const UART_HandleTypeDef* h) { return h->ErrorCode; }

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef* port, uint16_t pin) {
    (void)port;
    return fake_pin_levels[__builtin_ctz(pin)];
}
void HAL_GPIO_WritePin(GPIO_TypeDef* port, uint16_t pin, GPIO_PinState state) {
    (void)port;
    int idx = __builtin_ctz(pin);
    fake_pin_levels[idx] = state;
    if (idx == fake_wire_from) {
        fake_pin_levels[fake_wire_to] = state;
    }
}

/* ---------------------------------------------------------------- tiny test harness */
static int failures;
static int checks;
#define EXPECT(expr, st)                                                            \
    do {                                                                            \
        checks++;                                                                   \
        ev_verify_status_t got_ = (expr);                                           \
        if (got_ != (st)) {                                                         \
            failures++;                                                             \
            printf("FAIL %s:%d  %s -> %s (wanted %s)\n", __FILE__, __LINE__, #expr, \
                   ev_verify_status_str(got_), ev_verify_status_str(st));           \
        }                                                                           \
    } while (0)

static void test_i2c(void) {
    I2C_TypeDef regs = {.CR1 = I2C_CR1_PE, .ISR = 0};
    I2C_HandleTypeDef h = {.Instance = &regs, .State = HAL_I2C_STATE_READY};
    ev_verify_detail_t d;

    EXPECT(ev_verify_i2c_peripheral(&h, &d), EV_VERIFY_OK);
    regs.ISR = I2C_ISR_BUSY;
    EXPECT(ev_verify_i2c_peripheral(&h, &d), EV_VERIFY_ERR_BUS_STUCK);
    regs.ISR = 0;
    regs.CR1 = 0;
    EXPECT(ev_verify_i2c_peripheral(&h, &d), EV_VERIFY_ERR_DISABLED);
    regs.CR1 = I2C_CR1_PE;
    h.ErrorCode = HAL_I2C_ERROR_ARLO;
    EXPECT(ev_verify_i2c_peripheral(&h, &d), EV_VERIFY_ERR_BUS_ERROR);
    h.ErrorCode = 0;
    h.State = HAL_I2C_STATE_RESET;
    EXPECT(ev_verify_i2c_peripheral(&h, &d), EV_VERIFY_ERR_NOT_READY);
    h.State = HAL_I2C_STATE_READY;
    EXPECT(ev_verify_i2c_peripheral(NULL, &d), EV_VERIFY_ERR_NULL);

    /* device probe, including both ends of the legal address range */
    memset(fake_i2c_present, 0, sizeof fake_i2c_present);
    fake_i2c_present[0x08] = 1;
    fake_i2c_present[0x77] = 1;
    fake_i2c_present[0x18] = 1;
    EXPECT(ev_verify_i2c_device(&h, 0x18, 10), EV_VERIFY_OK);
    EXPECT(ev_verify_i2c_device(&h, 0x19, 10), EV_VERIFY_ERR_NO_RESPONSE);
    EXPECT(ev_verify_i2c_device(&h, 0x07, 10), EV_VERIFY_ERR_ARG);
    EXPECT(ev_verify_i2c_device(&h, 0x78, 10), EV_VERIFY_ERR_ARG);

    uint8_t found[2];
    size_t count = 0;
    EXPECT(ev_verify_i2c_scan(&h, found, 2, &count), EV_VERIFY_OK);
    checks++;
    if (count != 3 || found[0] != 0x08 || found[1] != 0x18) {
        failures++;
        printf("FAIL scan: count=%zu found=%02x,%02x\n", count, found[0], found[1]);
    }

    /* register read + compare, masked and not */
    fake_i2c_regs[0x0F] = 0x6A;
    const uint8_t want[] = {0x6A}, wrong[] = {0x6B}, mask_lo[] = {0xFE}, mask_all[] = {0xFF};
    uint8_t got = 0;
    EXPECT(ev_verify_i2c_reg(&h, 0x18, 0x0F, I2C_MEMADD_SIZE_8BIT, &got, 1, want, NULL, 10, &d),
           EV_VERIFY_OK);
    EXPECT(
        ev_verify_i2c_reg(&h, 0x18, 0x0F, I2C_MEMADD_SIZE_8BIT, NULL, 1, wrong, mask_all, 10, &d),
        EV_VERIFY_ERR_MISMATCH);
    checks++;
    if (d.expected != 0x6B || d.actual != 0x6A) {
        failures++;
        printf("FAIL i2c detail: expected=%02x actual=%02x\n", (unsigned)d.expected,
               (unsigned)d.actual);
    }
    EXPECT(ev_verify_i2c_reg(&h, 0x18, 0x0F, I2C_MEMADD_SIZE_8BIT, NULL, 1, wrong, mask_lo, 10, &d),
           EV_VERIFY_OK); /* differ only in bit 0, which the mask ignores */
    EXPECT(ev_verify_i2c_reg(&h, 0x19, 0x0F, I2C_MEMADD_SIZE_8BIT, &got, 1, want, NULL, 10, &d),
           EV_VERIFY_ERR_NO_RESPONSE);
    EXPECT(ev_verify_i2c_reg(&h, 0x18, 0x0F, 3, &got, 1, want, NULL, 10, &d), EV_VERIFY_ERR_ARG);
    EXPECT(ev_verify_i2c_reg(&h, 0x18, 0x0F, I2C_MEMADD_SIZE_8BIT, &got, 0, want, NULL, 10, &d),
           EV_VERIFY_ERR_ARG);
}

static void test_spi(void) {
    SPI_TypeDef regs = {.CR1 = SPI_CR1_SPE};
    SPI_HandleTypeDef h = {.Instance = &regs, .State = HAL_SPI_STATE_READY};
    GPIO_TypeDef cs;
    ev_verify_detail_t d;
    const uint8_t pattern[] = {0xA5, 0x5A, 0x00, 0xFF};

    EXPECT(ev_verify_spi_peripheral(&h, &d), EV_VERIFY_OK);
    regs.CR1 = 0;
    EXPECT(ev_verify_spi_peripheral(&h, &d), EV_VERIFY_ERR_DISABLED);
    regs.CR1 = SPI_CR1_SPE;

    fake_spi_miso_mode = 0;
    EXPECT(ev_verify_spi_loopback(&h, pattern, sizeof pattern, 10, &d), EV_VERIFY_OK);
    fake_spi_miso_mode = 1; /* MISO stuck low */
    EXPECT(ev_verify_spi_loopback(&h, pattern, sizeof pattern, 10, &d), EV_VERIFY_ERR_MISMATCH);
    fake_spi_miso_mode = 2; /* MISO floating high */
    EXPECT(ev_verify_spi_loopback(&h, pattern, sizeof pattern, 10, &d), EV_VERIFY_ERR_MISMATCH);
    EXPECT(ev_verify_spi_loopback(&h, pattern, 0, 10, &d), EV_VERIFY_ERR_ARG);

    const uint8_t cmd[] = {0x9F}, id[] = {0xEF, 0x40, 0x18}, bad_id[] = {0xEF, 0x40, 0x17};
    fake_spi_miso_mode = 3;
    memcpy(&fake_spi_device[1], id, sizeof id); /* byte 0 is clocked in during the command */
    uint8_t got[3] = {0};
    EXPECT(ev_verify_spi_read(&h, &cs, 1U << 4, cmd, 1, got, 3, id, NULL, 10, &d), EV_VERIFY_OK);
    checks++;
    if (memcmp(got, id, 3) != 0 || fake_spi_last_tx[0] != 0x9F || fake_spi_last_tx[1] != 0xFF) {
        failures++;
        printf("FAIL spi read framing\n");
    }
    EXPECT(ev_verify_spi_read(&h, &cs, 1U << 4, cmd, 1, NULL, 32, id, NULL, 10, &d),
           EV_VERIFY_ERR_ARG); /* 1 + 32 > 32 */
    EXPECT(ev_verify_spi_read(&h, &cs, 1U << 4, cmd, 1, NULL, 3, bad_id, NULL, 10, &d),
           EV_VERIFY_ERR_MISMATCH);
    checks++;
    if (d.expected != 0x17 || d.actual != 0x18) {
        failures++;
        printf("FAIL spi detail\n");
    }
    checks++;
    if (fake_pin_levels[4] != GPIO_PIN_SET) { /* CS must be released after the transfer */
        failures++;
        printf("FAIL spi: CS left low\n");
    }
}

static void test_uart(void) {
    USART_TypeDef regs = {.CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE};
    UART_HandleTypeDef h = {.Instance = &regs,
                            .Init = {.Mode = USART_CR1_TE | USART_CR1_RE},
                            .gState = HAL_UART_STATE_READY};
    ev_verify_detail_t d;
    const uint8_t msg[] = {'E', 'V', 0x00, 0xFF};

    EXPECT(ev_verify_uart_peripheral(&h, &d), EV_VERIFY_OK);
    regs.CR1 = USART_CR1_UE | USART_CR1_TE; /* RX turned off but configured on */
    EXPECT(ev_verify_uart_peripheral(&h, &d), EV_VERIFY_ERR_DISABLED);
    h.Init.Mode = USART_CR1_TE; /* a TX-only config is fine without RE */
    EXPECT(ev_verify_uart_peripheral(&h, &d), EV_VERIFY_OK);
    regs.CR1 = 0;
    EXPECT(ev_verify_uart_peripheral(&h, &d), EV_VERIFY_ERR_DISABLED);

    fake_uart_echo = 1;
    fake_uart_corrupt = 0;
    EXPECT(ev_verify_uart_loopback(&h, msg, sizeof msg, 10, &d), EV_VERIFY_OK);
    fake_uart_corrupt = 1;
    EXPECT(ev_verify_uart_loopback(&h, msg, sizeof msg, 10, &d), EV_VERIFY_ERR_MISMATCH);
    fake_uart_corrupt = 0;
    fake_uart_echo = 0;
    EXPECT(ev_verify_uart_loopback(&h, msg, sizeof msg, 10, &d), EV_VERIFY_ERR_NO_RESPONSE);
}

static void test_gpio(void) {
    GPIO_TypeDef port;
    fake_pin_levels[0] = GPIO_PIN_SET;
    EXPECT(ev_verify_gpio_level(&port, 1U << 0, true), EV_VERIFY_OK);
    EXPECT(ev_verify_gpio_level(&port, 1U << 0, false), EV_VERIFY_ERR_MISMATCH);

    fake_wire_from = 1;
    fake_wire_to = 2;
    EXPECT(ev_verify_gpio_pair(&port, 1U << 1, &port, 1U << 2), EV_VERIFY_OK);
    fake_wire_from = -1; /* not wired */
    fake_pin_levels[2] = GPIO_PIN_RESET;
    EXPECT(ev_verify_gpio_pair(&port, 1U << 1, &port, 1U << 2), EV_VERIFY_ERR_MISMATCH);
}

int main(void) {
    test_i2c();
    test_spi();
    test_uart();
    test_gpio();
    checks++;
    if (strcmp(ev_verify_status_str(EV_VERIFY_ERR_ARG), "ARG") != 0 ||
        strcmp(ev_verify_status_str((ev_verify_status_t)99), "UNKNOWN") != 0) {
        failures++;
        printf("FAIL status_str\n");
    }
    printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
