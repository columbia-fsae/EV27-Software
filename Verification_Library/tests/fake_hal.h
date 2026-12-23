/* Minimal stand-in for the STM32 HAL so the library logic can run on a PC. Only what the
 * library touches is modelled; behaviour is scripted by the tests through fake_* globals. */
#ifndef FAKE_HAL_H
#define FAKE_HAL_H

#include <stdint.h>
#include <string.h>

#define HAL_I2C_MODULE_ENABLED
#define HAL_SPI_MODULE_ENABLED
#define HAL_UART_MODULE_ENABLED
#define HAL_GPIO_MODULE_ENABLED

typedef enum { HAL_OK = 0, HAL_ERROR = 1, HAL_BUSY = 2, HAL_TIMEOUT = 3 } HAL_StatusTypeDef;
typedef enum { GPIO_PIN_RESET = 0, GPIO_PIN_SET = 1 } GPIO_PinState;
typedef struct {
    uint32_t dummy;
} GPIO_TypeDef;

/* register bits (same positions the real headers use) */
#define I2C_CR1_PE                  (1UL << 0)
#define I2C_ISR_BUSY                (1UL << 15)
#define SPI_CR1_SPE                 (1UL << 6)
#define USART_CR1_UE                (1UL << 0)
#define USART_CR1_RE                (1UL << 2)
#define USART_CR1_TE                (1UL << 3)
#define UART_CLEAR_OREF             0x08UL
#define UART_CLEAR_NEF              0x04UL
#define UART_CLEAR_PEF              0x01UL
#define UART_CLEAR_FEF              0x02UL
#define __HAL_UART_CLEAR_FLAG(h, f) ((void)(h), (void)(f))

#define I2C_MEMADD_SIZE_8BIT  1U
#define I2C_MEMADD_SIZE_16BIT 2U
#define HAL_I2C_ERROR_NONE    0U
#define HAL_I2C_ERROR_BERR    1U
#define HAL_I2C_ERROR_ARLO    2U
#define HAL_I2C_ERROR_AF      4U
#define HAL_I2C_ERROR_OVR     8U
#define HAL_SPI_ERROR_NONE    0U
#define HAL_UART_ERROR_NONE   0U

typedef enum { HAL_I2C_STATE_RESET = 0, HAL_I2C_STATE_READY = 0x20 } HAL_I2C_StateTypeDef;
typedef enum { HAL_SPI_STATE_RESET = 0, HAL_SPI_STATE_READY = 1 } HAL_SPI_StateTypeDef;
typedef enum { HAL_UART_STATE_RESET = 0, HAL_UART_STATE_READY = 0x20 } HAL_UART_StateTypeDef;

typedef struct {
    uint32_t CR1, ISR;
} I2C_TypeDef;
typedef struct {
    I2C_TypeDef* Instance;
    HAL_I2C_StateTypeDef State;
    uint32_t ErrorCode;
} I2C_HandleTypeDef;

typedef struct {
    uint32_t CR1;
} SPI_TypeDef;
typedef struct {
    SPI_TypeDef* Instance;
    HAL_SPI_StateTypeDef State;
    uint32_t ErrorCode;
} SPI_HandleTypeDef;

typedef struct {
    uint32_t CR1;
} USART_TypeDef;
typedef struct {
    uint32_t Mode;
} UART_InitTypeDef;
typedef struct {
    USART_TypeDef* Instance;
    UART_InitTypeDef Init;
    HAL_UART_StateTypeDef gState;
    uint32_t ErrorCode;
} UART_HandleTypeDef;

/* ---- scripting knobs for the tests ---- */
extern uint8_t fake_i2c_present[128]; /* 7-bit addr -> device ACKs */
extern uint8_t fake_i2c_regs[256];    /* register file of every present device */
extern int fake_spi_miso_mode;        /* 0 echo MOSI, 1 all 0x00, 2 all 0xFF, 3 fake_spi_device */
extern uint8_t fake_spi_device[32];   /* MISO bytes in mode 3, one per clocked byte */
extern uint8_t fake_spi_last_tx[32];  /* MOSI bytes of the last transfer */
extern int fake_uart_echo;            /* 1 = RX gets what TX sent, 0 = silence */
extern int fake_uart_corrupt;         /* 1 = flip a bit on the way back */
extern GPIO_PinState fake_pin_levels[16];

uint32_t HAL_GetTick(void);

HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef* h, uint16_t addr, uint32_t trials,
                                        uint32_t timeout);
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef* h, uint16_t addr, uint16_t reg,
                                   uint16_t reg_size, uint8_t* buf, uint16_t len, uint32_t timeout);
uint32_t HAL_I2C_GetError(const I2C_HandleTypeDef* h);

HAL_StatusTypeDef HAL_SPI_TransmitReceive(SPI_HandleTypeDef* h, uint8_t* tx, uint8_t* rx,
                                          uint16_t len, uint32_t timeout);
uint32_t HAL_SPI_GetError(const SPI_HandleTypeDef* h);

HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef* h, uint8_t* tx, uint16_t len,
                                    uint32_t timeout);
HAL_StatusTypeDef HAL_UART_Receive(UART_HandleTypeDef* h, uint8_t* rx, uint16_t len,
                                   uint32_t timeout);
uint32_t HAL_UART_GetError(const UART_HandleTypeDef* h);

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef* port, uint16_t pin);
void HAL_GPIO_WritePin(GPIO_TypeDef* port, uint16_t pin, GPIO_PinState state);

#endif
