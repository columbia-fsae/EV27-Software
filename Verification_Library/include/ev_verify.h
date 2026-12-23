/**
 * @file ev_verify.h
 * @brief Bring-up helpers that check whether a peripheral and the chip behind it are alive.
 *
 * The library never configures a peripheral. It takes the handles CubeMX already generated
 * (hi2c1, hspi2, hfdcan1, ...) and reports what state the hardware is in. Regenerating the
 * .ioc only changes which handles you pass in.
 *
 * Each protocol has up to three levels of check:
 *   1. peripheral : clock/enable bit, HAL state, latched error flags, bus-stuck detection
 *   2. device     : something on the wire answers (I2C ACK, CAN ACK, SPI/UART echo)
 *   3. register   : a known register reads back the expected value (WHO_AM_I, device ID, ...)
 *
 * Protocol sections compile only when the matching HAL_xxx_MODULE_ENABLED is set in
 * stm32xxxx_hal_conf.h, so a CubeMX regen that drops a peripheral needs no library change.
 */
#ifndef EV_VERIFY_H
#define EV_VERIFY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The CubeMX-generated main.h pulls in the right stm32xxxx_hal.h for the family. Override with
 * -DEV_VERIFY_HAL_HEADER="\"my_hal.h\"" (the host tests do this to use a fake HAL). */
#ifndef EV_VERIFY_HAL_HEADER
#define EV_VERIFY_HAL_HEADER "main.h"
#endif
#include EV_VERIFY_HAL_HEADER

#ifdef __cplusplus
extern "C" {
#endif

/** Result of every check. EV_VERIFY_OK is zero so `if (ev_verify_x(...))` means "failed". */
typedef enum {
    EV_VERIFY_OK = 0,
    EV_VERIFY_ERR_NULL,        /**< NULL handle or buffer. */
    EV_VERIFY_ERR_NOT_READY,   /**< HAL handle not initialised (state RESET) or in error state. */
    EV_VERIFY_ERR_DISABLED,    /**< Peripheral enable bit is clear (clock off or never started). */
    EV_VERIFY_ERR_BUS_STUCK,   /**< Bus held low: missing pull-ups, shorted line, hung slave. */
    EV_VERIFY_ERR_NO_RESPONSE, /**< Nothing answered: I2C NACK, CAN no ACK, SPI/UART timeout. */
    EV_VERIFY_ERR_BUS_ERROR,   /**< Peripheral latched an error flag (see detail). */
    EV_VERIFY_ERR_MISMATCH,    /**< Device answered but the data was not what was expected. */
    EV_VERIFY_ERR_TIMEOUT,     /**< Operation did not finish in time. */
    EV_VERIFY_ERR_RANGE,       /**< Measured value outside the allowed window. */
    EV_VERIFY_ERR_ARG,         /**< Invalid argument (length 0, bad address, ...). */
} ev_verify_status_t;

/** Extra data for a failed check, to put in a log line or watch window. Pass NULL to ignore. */
typedef struct {
    uint32_t hal_error; /**< HAL_xxx_GetError() at the time of failure. */
    uint32_t expected;  /**< Expected value for mismatch/range failures. */
    uint32_t actual;    /**< Value actually seen. */
} ev_verify_detail_t;

/** Short name of a status, e.g. "NO_RESPONSE". Never returns NULL. */
const char* ev_verify_status_str(ev_verify_status_t status);

/* ------------------------------------------------------------------------------------------ */
/* GPIO                                                                                       */
/* ------------------------------------------------------------------------------------------ */
#ifdef HAL_GPIO_MODULE_ENABLED
/** Pin reads @p expected (true = high). Use it for strapping pins, nRST, Alert, power-good. */
ev_verify_status_t ev_verify_gpio_level(GPIO_TypeDef* port, uint16_t pin, bool expected);

/** Drive @p out_pin high then low and check @p in_pin follows. Needs the two pins wired
 * together (or one net). Leaves @p out_pin low. */
ev_verify_status_t ev_verify_gpio_pair(GPIO_TypeDef* out_port, uint16_t out_pin,
                                       GPIO_TypeDef* in_port, uint16_t in_pin);
#endif

/* ------------------------------------------------------------------------------------------ */
/* ADC                                                                                        */
/* ------------------------------------------------------------------------------------------ */
#ifdef HAL_ADC_MODULE_ENABLED
/** One software-triggered conversion on the channel CubeMX configured; the raw code must be in
 * [min_raw, max_raw]. Catches floating inputs (code pinned at 0 or full scale) and dead sensors.
 * @param raw_out optional, receives the raw code. */
ev_verify_status_t ev_verify_adc_in_range(ADC_HandleTypeDef* hadc, uint32_t min_raw,
                                          uint32_t max_raw, uint32_t timeout_ms, uint32_t* raw_out,
                                          ev_verify_detail_t* detail);
#endif

/* ------------------------------------------------------------------------------------------ */
/* I2C                                                                                        */
/* ------------------------------------------------------------------------------------------ */
#ifdef HAL_I2C_MODULE_ENABLED
/** Handle ready, PE set, no latched error, and SDA/SCL not stuck busy. */
ev_verify_status_t ev_verify_i2c_peripheral(I2C_HandleTypeDef* hi2c, ev_verify_detail_t* detail);

/** Does a device ACK its address?
 * @param addr7 7-bit address (NOT shifted; 0x08..0x77). */
ev_verify_status_t ev_verify_i2c_device(I2C_HandleTypeDef* hi2c, uint8_t addr7,
                                        uint32_t timeout_ms);

/** Read @p reg_size bytes at @p reg from a device, optionally comparing against @p expected.
 * @param reg_addr_size 1 or 2 byte register address (I2C_MEMADD_SIZE_8BIT / _16BIT).
 * @param out    receives the bytes read (may be NULL if only comparing); size must be >= len.
 * @param expected NULL to only check the read succeeds; otherwise len bytes to compare to.
 * @param mask   NULL for exact compare; otherwise len bytes ANDed onto both sides first. */
ev_verify_status_t ev_verify_i2c_reg(I2C_HandleTypeDef* hi2c, uint8_t addr7, uint16_t reg,
                                     uint16_t reg_addr_size, uint8_t* out, size_t len,
                                     const uint8_t* expected, const uint8_t* mask,
                                     uint32_t timeout_ms, ev_verify_detail_t* detail);

/** Probe 0x08..0x77. Writes up to @p max addresses into @p found and the total number of
 * responders into @p count (which may exceed @p max). */
ev_verify_status_t ev_verify_i2c_scan(I2C_HandleTypeDef* hi2c, uint8_t* found, size_t max,
                                      size_t* count);
#endif

/* ------------------------------------------------------------------------------------------ */
/* SPI                                                                                        */
/* ------------------------------------------------------------------------------------------ */
#ifdef HAL_SPI_MODULE_ENABLED
/** Handle ready, SPE set, no latched error. */
ev_verify_status_t ev_verify_spi_peripheral(SPI_HandleTypeDef* hspi, ev_verify_detail_t* detail);

/** Clock @p len bytes out and check the same bytes come back. Needs MOSI wired to MISO (no
 * slave selected). A dead MISO line reads all 0x00 or all 0xFF and fails as MISMATCH. */
ev_verify_status_t ev_verify_spi_loopback(SPI_HandleTypeDef* hspi, const uint8_t* tx, size_t len,
                                          uint32_t timeout_ms, ev_verify_detail_t* detail);

/** With CS low, send @p cmd_len command bytes then clock in @p len reply bytes (sending 0xFF),
 * and compare the reply to @p expected (masked by @p mask if non-NULL). For JEDEC-ID style
 * reads (0x9F), LTC681x register reads, etc. CS is a plain GPIO that this function drives.
 * cmd_len + len must be at most 32. */
ev_verify_status_t ev_verify_spi_read(SPI_HandleTypeDef* hspi, GPIO_TypeDef* cs_port,
                                      uint16_t cs_pin, const uint8_t* cmd, size_t cmd_len,
                                      uint8_t* out, size_t len, const uint8_t* expected,
                                      const uint8_t* mask, uint32_t timeout_ms,
                                      ev_verify_detail_t* detail);
#endif

/* ------------------------------------------------------------------------------------------ */
/* UART                                                                                       */
/* ------------------------------------------------------------------------------------------ */
#ifdef HAL_UART_MODULE_ENABLED
/** Handle ready, UE set, transmitter/receiver enabled, no latched error. */
ev_verify_status_t ev_verify_uart_peripheral(UART_HandleTypeDef* huart, ev_verify_detail_t* detail);

/** Send each byte and read it back one at a time. Needs TX wired to RX. Fails as
 * NO_RESPONSE if nothing comes back (open RX) or MISMATCH on wrong data (baud/frame error). */
ev_verify_status_t ev_verify_uart_loopback(UART_HandleTypeDef* huart, const uint8_t* tx, size_t len,
                                           uint32_t timeout_ms, ev_verify_detail_t* detail);

/** Send @p cmd (may be NULL) and expect @p expected_len bytes back equal to @p expected. For
 * modules that answer a query (GPS, modem, BMS-over-UART). */
ev_verify_status_t ev_verify_uart_query(UART_HandleTypeDef* huart, const uint8_t* cmd,
                                        size_t cmd_len, const uint8_t* expected,
                                        size_t expected_len, uint32_t timeout_ms,
                                        ev_verify_detail_t* detail);
#endif

/* ------------------------------------------------------------------------------------------ */
/* CAN (FDCAN on G4/U3, bxCAN on F0/F3)                                                       */
/* ------------------------------------------------------------------------------------------ */
#ifdef HAL_FDCAN_MODULE_ENABLED
/** Handle initialised, not bus-off, error counters below 96. Started or not. */
ev_verify_status_t ev_verify_fdcan_peripheral(FDCAN_HandleTypeDef* hfdcan,
                                              ev_verify_detail_t* detail);

/** Start the peripheral if needed, send one classic frame, and wait for another node to ACK it.
 * No ACK = no other node powered, transceiver in standby, CANH/CANL open, or bitrate mismatch.
 * Works best with AutoRetransmission disabled (the frame is dropped after one try so the ACK
 * error is latched); with it enabled the call returns TIMEOUT instead of NO_RESPONSE.
 * @param std_id 11-bit identifier to transmit (use one that is harmless on your bus). */
ev_verify_status_t ev_verify_fdcan_bus(FDCAN_HandleTypeDef* hfdcan, uint16_t std_id,
                                       uint32_t timeout_ms, ev_verify_detail_t* detail);
#endif

#ifdef HAL_CAN_MODULE_ENABLED
/** Handle initialised, not bus-off, error counters below 96. */
ev_verify_status_t ev_verify_can_peripheral(CAN_HandleTypeDef* hcan, ev_verify_detail_t* detail);

/** Same idea as ev_verify_fdcan_bus for bxCAN: send one frame and wait for an ACK. */
ev_verify_status_t ev_verify_can_bus(CAN_HandleTypeDef* hcan, uint16_t std_id, uint32_t timeout_ms,
                                     ev_verify_detail_t* detail);
#endif

#ifdef __cplusplus
}
#endif

#endif /* EV_VERIFY_H */
