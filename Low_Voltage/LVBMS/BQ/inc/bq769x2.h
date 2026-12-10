/*
 * BQ769x2 battery monitor driver (I2C).
 *
 * Ported from TI's BQ76952EVM demo code for STM32 (sluc701, main_STM32F103_I2C.c).
 * All of this runs on the STM32; nothing is programmed onto the BQ chip itself.
 */
#ifndef BQ769X2_H
#define BQ769X2_H

#include "main.h"

/* I2C address in the form HAL wants (7-bit address 0x08 shifted left by one). */
#define BQ769X2_I2C_ADDR  0x10
#define BQ769X2_MAX_CELLS 10 /* BQ76942 family: cells 1-10 (the BQ76952 has 16) */

/* 1 = the chip is in "I2C with CRC" mode: every data byte is followed by a CRC byte.
 * 0 = plain I2C. This board's chip answers with CRCs, so it must be 1. */
#define BQ769X2_CRC_MODE 1

extern uint32_t bq769x2_crc_errors; /* reads rejected because a CRC did not match */

/* One snapshot of everything we read from the chip. */
typedef struct {
    int16_t cell_mv[BQ769X2_MAX_CELLS]; /* cell voltages, mV (signed: can dip below 0) */
    uint32_t stack_mv;                  /* top-of-stack voltage, mV */
    uint32_t pack_mv;                   /* PACK pin voltage, mV */
    uint32_t ld_mv;                     /* LD pin voltage, mV */
    int16_t current_ma;                 /* pack current, mA (negative = discharge) */
    float temp_internal_c;              /* chip die temperature, deg C */
    float temp_ts1_c;                   /* TS1 thermistor, deg C */
    float temp_ts3_c;                   /* TS3 pin, deg C (only valid if TS3 Config enables it) */
    uint16_t alarm_status;              /* why ALERT was raised (latched) */
    uint16_t battery_status;            /* mode / security / sleep flags */
    uint8_t safety_status_a;            /* triggered protections: SCD, OCD, OCC, COV, CUV */
    uint8_t safety_status_b;            /* triggered protections: temperature */
    uint8_t safety_status_c;            /* triggered protections: latched faults */
    uint8_t fet_status;                 /* which FETs are on */
} BQ769x2_Data;

/* --- Low-level register access (HAL status tells you if the chip answered) --- */
HAL_StatusTypeDef BQ769x2_ReadReg(uint8_t reg_addr, uint8_t* reg_data, uint8_t count);
HAL_StatusTypeDef BQ769x2_WriteReg(uint8_t reg_addr, uint8_t* reg_data, uint8_t count);

/* --- The chip's three kinds of command (see the BQ769x2 TRM) --- */
HAL_StatusTypeDef BQ769x2_DirectRead(uint8_t command, uint16_t* value);
HAL_StatusTypeDef BQ769x2_DirectWrite(uint8_t command, uint16_t value);
HAL_StatusTypeDef BQ769x2_CommandSubcommand(uint16_t command);
HAL_StatusTypeDef BQ769x2_SubcommandRead(uint16_t command, uint8_t* data, uint8_t count);
HAL_StatusTypeDef BQ769x2_SubcommandWrite(uint16_t command, uint16_t data, uint8_t datalen);
HAL_StatusTypeDef BQ769x2_SetRegister(uint16_t reg_addr, uint32_t reg_data, uint8_t datalen);

/* --- Reading data --- */
HAL_StatusTypeDef BQ769x2_ReadDeviceNumber(uint16_t* device_number);
HAL_StatusTypeDef BQ769x2_ReadVoltage(uint8_t command, uint32_t* millivolts);
HAL_StatusTypeDef BQ769x2_ReadCurrent(int16_t* milliamps);
HAL_StatusTypeDef BQ769x2_ReadTemperature(uint8_t command, float* celsius);
HAL_StatusTypeDef BQ769x2_ReadAlarmStatus(uint16_t* alarm_bits);
HAL_StatusTypeDef BQ769x2_ReadAll(BQ769x2_Data* data);

/* --- Configuration (RAM only, lost when the chip shuts down) --- */
HAL_StatusTypeDef BQ769x2_DisableLowVoltageShutdown(uint16_t* readback_cv);

#endif /* BQ769X2_H */
