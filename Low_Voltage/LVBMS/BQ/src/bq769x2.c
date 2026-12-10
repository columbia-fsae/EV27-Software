/*
 * BQ769x2 battery monitor driver (I2C).
 *
 * Ported from TI's BQ76952EVM demo code for STM32 (sluc701, main_STM32F103_I2C.c),
 * Copyright (c) 2021, Texas Instruments Incorporated, BSD 3-Clause license.
 *
 * Changes from TI's version:
 *  - every function returns the HAL status, so a missing or silent chip is detected
 *  - results are returned through pointers, not shared global buffers
 *  - delays use HAL_Delay (ms), so no dedicated microsecond timer is needed
 *  - current is signed
 *  - CRC mode is rewritten and selected with BQ769X2_CRC_MODE in bq769x2.h
 */
#include "bq769x2.h"

#include "BQ769x2Header.h"

extern I2C_HandleTypeDef hi2c1;

#define BQ_I2C_TIMEOUT_MS  100
#define BQ_CMD_DELAY_MS    2    /* time the chip needs to process a subcommand */
#define BQ_REG_SUBCMD      0x3E /* write the subcommand / RAM address here */
#define BQ_REG_SUBCMD_DATA 0x40 /* then read the result from here */
#define BQ_REG_SUBCMD_CSUM 0x60 /* checksum + length, to commit a write */
#define BQ_SUBCMD_MAX_READ 32
#define BQ_MAX_WRITE       8 /* longest write: 2 address bytes + 4 data bytes */

/* Checksum for RAM writes: the inverse of the sum of the bytes. */
static uint8_t bq_checksum(const uint8_t* ptr, uint8_t len) {
    uint8_t sum = 0;
    for (uint8_t i = 0; i < len; i++) {
        sum += ptr[i];
    }
    return (uint8_t)~sum;
}

/* ------------------------- Low-level register access ------------------------- */

/* CRC-8 (polynomial x^8 + x^2 + x + 1), as used by the BQ769x2 in I2C CRC mode. */
static uint8_t bq_crc8(const uint8_t* ptr, uint8_t len) {
    uint8_t crc = 0;
    while (len-- != 0) {
        crc ^= *ptr++;
        for (uint8_t bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

uint32_t bq769x2_crc_errors; /* reads rejected because a CRC did not match */

HAL_StatusTypeDef BQ769x2_ReadReg(uint8_t reg_addr, uint8_t* reg_data, uint8_t count) {
#if BQ769X2_CRC_MODE
    /* In CRC mode the chip sends a CRC byte after every data byte. */
    uint8_t rx[2 * BQ_SUBCMD_MAX_READ];
    if (count == 0 || count > BQ_SUBCMD_MAX_READ) {
        return HAL_ERROR;
    }
    HAL_StatusTypeDef status =
        HAL_I2C_Mem_Read(&hi2c1, BQ769X2_I2C_ADDR, reg_addr, I2C_MEMADD_SIZE_8BIT, rx,
                         (uint16_t)(2 * count), BQ_I2C_TIMEOUT_MS);
    if (status != HAL_OK) {
        return status;
    }
    /* The first CRC also covers the address and register bytes; the rest cover one byte each. */
    uint8_t first[4] = {BQ769X2_I2C_ADDR, reg_addr, BQ769X2_I2C_ADDR | 1, rx[0]};
    uint8_t crc_ok = (bq_crc8(first, 4) == rx[1]);
    for (uint8_t i = 1; i < count; i++) {
        crc_ok = crc_ok && (bq_crc8(&rx[2 * i], 1) == rx[2 * i + 1]);
    }
    if (!crc_ok) {
        bq769x2_crc_errors++;
        return HAL_ERROR;
    }
    for (uint8_t i = 0; i < count; i++) {
        reg_data[i] = rx[2 * i];
    }
    return HAL_OK;
#else
    return HAL_I2C_Mem_Read(&hi2c1, BQ769X2_I2C_ADDR, reg_addr, I2C_MEMADD_SIZE_8BIT, reg_data,
                            count, BQ_I2C_TIMEOUT_MS);
#endif
}

HAL_StatusTypeDef BQ769x2_WriteReg(uint8_t reg_addr, uint8_t* reg_data, uint8_t count) {
#if BQ769X2_CRC_MODE
    /* In CRC mode we must send a CRC byte after every data byte, or the chip rejects it. */
    uint8_t tx[2 * BQ_MAX_WRITE];
    if (count == 0 || count > BQ_MAX_WRITE) {
        return HAL_ERROR;
    }
    uint8_t first[3] = {BQ769X2_I2C_ADDR, reg_addr, reg_data[0]};
    tx[0] = reg_data[0];
    tx[1] = bq_crc8(first, 3);
    for (uint8_t i = 1; i < count; i++) {
        tx[2 * i] = reg_data[i];
        tx[2 * i + 1] = bq_crc8(&reg_data[i], 1);
    }
    return HAL_I2C_Mem_Write(&hi2c1, BQ769X2_I2C_ADDR, reg_addr, I2C_MEMADD_SIZE_8BIT, tx,
                             (uint16_t)(2 * count), BQ_I2C_TIMEOUT_MS);
#else
    return HAL_I2C_Mem_Write(&hi2c1, BQ769X2_I2C_ADDR, reg_addr, I2C_MEMADD_SIZE_8BIT, reg_data,
                             count, BQ_I2C_TIMEOUT_MS);
#endif
}

/* ------------------------------ Direct commands ------------------------------ */

/* Read a 2-byte direct command (voltages, current, temperatures, status). */
HAL_StatusTypeDef BQ769x2_DirectRead(uint8_t command, uint16_t* value) {
    uint8_t rx[2] = {0, 0};
    HAL_StatusTypeDef status = BQ769x2_ReadReg(command, rx, 2);
    if (status == HAL_OK) {
        *value = (uint16_t)((rx[1] << 8) | rx[0]); /* little endian */
    }
    return status;
}

/* Write a 2-byte direct command (Alarm Status, Alarm Enable, Control Status). */
HAL_StatusTypeDef BQ769x2_DirectWrite(uint8_t command, uint16_t value) {
    uint8_t tx[2] = {(uint8_t)(value & 0xff), (uint8_t)(value >> 8)};
    HAL_StatusTypeDef status = BQ769x2_WriteReg(command, tx, 2);
    HAL_Delay(BQ_CMD_DELAY_MS);
    return status;
}

/* -------------------------------- Subcommands -------------------------------- */

/* Command-only subcommand, e.g. SET_CFGUPDATE, FET_ENABLE, SLEEP_DISABLE.
 * DEEPSLEEP and SHUTDOWN must be sent twice in a row to take effect. */
HAL_StatusTypeDef BQ769x2_CommandSubcommand(uint16_t command) {
    uint8_t tx[2] = {(uint8_t)(command & 0xff), (uint8_t)(command >> 8)};
    HAL_StatusTypeDef status = BQ769x2_WriteReg(BQ_REG_SUBCMD, tx, 2);
    HAL_Delay(BQ_CMD_DELAY_MS);
    return status;
}

/* Subcommand that returns data, e.g. DEVICE_NUMBER, DASTATUS6. Up to 32 bytes. */
HAL_StatusTypeDef BQ769x2_SubcommandRead(uint16_t command, uint8_t* data, uint8_t count) {
    if (count > BQ_SUBCMD_MAX_READ) {
        return HAL_ERROR;
    }
    HAL_StatusTypeDef status = BQ769x2_CommandSubcommand(command);
    if (status != HAL_OK) {
        return status;
    }
    return BQ769x2_ReadReg(BQ_REG_SUBCMD_DATA, data, count);
}

/* Subcommand that takes 1 or 2 bytes of data, e.g. FET_CONTROL, CB_ACTIVE_CELLS. */
HAL_StatusTypeDef BQ769x2_SubcommandWrite(uint16_t command, uint16_t data, uint8_t datalen) {
    if (datalen != 1 && datalen != 2) {
        return HAL_ERROR;
    }
    uint8_t tx[4] = {(uint8_t)(command & 0xff), (uint8_t)(command >> 8), (uint8_t)(data & 0xff),
                     (uint8_t)(data >> 8)};
    uint8_t len = (uint8_t)(2 + datalen);

    HAL_StatusTypeDef status = BQ769x2_WriteReg(BQ_REG_SUBCMD, tx, len);
    if (status != HAL_OK) {
        return status;
    }
    HAL_Delay(BQ_CMD_DELAY_MS);

    uint8_t csum[2] = {bq_checksum(tx, len), (uint8_t)(len + 2)}; /* checksum, total length */
    status = BQ769x2_WriteReg(BQ_REG_SUBCMD_CSUM, csum, 2);
    HAL_Delay(BQ_CMD_DELAY_MS);
    return status;
}

/* Write a configuration (RAM) register. datalen is 1, 2 or 4 bytes.
 * The chip must be in CONFIG_UPDATE mode: send SET_CFGUPDATE first and EXIT_CFGUPDATE after. */
HAL_StatusTypeDef BQ769x2_SetRegister(uint16_t reg_addr, uint32_t reg_data, uint8_t datalen) {
    if (datalen != 1 && datalen != 2 && datalen != 4) {
        return HAL_ERROR;
    }
    uint8_t tx[6] = {(uint8_t)(reg_addr & 0xff),         (uint8_t)(reg_addr >> 8),
                     (uint8_t)(reg_data & 0xff),         (uint8_t)((reg_data >> 8) & 0xff),
                     (uint8_t)((reg_data >> 16) & 0xff), (uint8_t)((reg_data >> 24) & 0xff)};
    uint8_t len = (uint8_t)(2 + datalen);

    HAL_StatusTypeDef status = BQ769x2_WriteReg(BQ_REG_SUBCMD, tx, len);
    if (status != HAL_OK) {
        return status;
    }
    HAL_Delay(BQ_CMD_DELAY_MS);

    uint8_t csum[2] = {bq_checksum(tx, len), (uint8_t)(len + 2)}; /* checksum, total length */
    status = BQ769x2_WriteReg(BQ_REG_SUBCMD_CSUM, csum, 2);
    HAL_Delay(BQ_CMD_DELAY_MS);
    return status;
}

/* -------------------------------- Reading data -------------------------------- */

/* Reads the part number the chip reports about itself. A good first "is it alive" check. */
HAL_StatusTypeDef BQ769x2_ReadDeviceNumber(uint16_t* device_number) {
    uint8_t rx[2] = {0, 0};
    HAL_StatusTypeDef status = BQ769x2_SubcommandRead(DEVICE_NUMBER, rx, 2);
    if (status == HAL_OK) {
        *device_number = (uint16_t)((rx[1] << 8) | rx[0]);
    }
    return status;
}

/* Reads one cell voltage (Cell1Voltage..Cell16Voltage) or StackVoltage / PACKPinVoltage /
 * LDPinVoltage. The result is always in mV. */
HAL_StatusTypeDef BQ769x2_ReadVoltage(uint8_t command, uint32_t* millivolts) {
    uint16_t raw = 0;
    HAL_StatusTypeDef status = BQ769x2_DirectRead(command, &raw);
    if (status != HAL_OK) {
        return status;
    }
    if (command >= Cell1Voltage && command <= Cell16Voltage) {
        *millivolts = raw; /* cells are reported in mV */
    } else {
        *millivolts = 10u * raw; /* stack, PACK and LD are reported in 10 mV units */
    }
    return HAL_OK;
}

/* Reads the pack current in mA (with the chip's default current units). */
HAL_StatusTypeDef BQ769x2_ReadCurrent(int16_t* milliamps) {
    uint16_t raw = 0;
    HAL_StatusTypeDef status = BQ769x2_DirectRead(CC2Current, &raw);
    if (status == HAL_OK) {
        *milliamps = (int16_t)raw;
    }
    return status;
}

/* Reads a temperature (IntTemperature, TS1Temperature, ...) and converts 0.1 K to deg C. */
HAL_StatusTypeDef BQ769x2_ReadTemperature(uint8_t command, float* celsius) {
    uint16_t raw = 0;
    HAL_StatusTypeDef status = BQ769x2_DirectRead(command, &raw);
    if (status == HAL_OK) {
        *celsius = (0.1f * (float)raw) - 273.15f;
    }
    return status;
}

/* Read this to find out why the ALERT pin was raised. */
HAL_StatusTypeDef BQ769x2_ReadAlarmStatus(uint16_t* alarm_bits) {
    return BQ769x2_DirectRead(AlarmStatus, alarm_bits);
}

/* Reads everything into one snapshot. Stops at the first I2C failure and returns it. */
HAL_StatusTypeDef BQ769x2_ReadAll(BQ769x2_Data* data) {
    HAL_StatusTypeDef status;
    uint32_t mv = 0;

    for (uint8_t cell = 0; cell < BQ769X2_MAX_CELLS; cell++) {
        status = BQ769x2_ReadVoltage((uint8_t)(Cell1Voltage + 2 * cell), &mv);
        if (status != HAL_OK) {
            return status;
        }
        data->cell_mv[cell] = (int16_t)(uint16_t)mv;
    }

    if ((status = BQ769x2_ReadVoltage(StackVoltage, &data->stack_mv)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadVoltage(PACKPinVoltage, &data->pack_mv)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadVoltage(LDPinVoltage, &data->ld_mv)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadCurrent(&data->current_ma)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadTemperature(IntTemperature, &data->temp_internal_c)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadTemperature(TS1Temperature, &data->temp_ts1_c)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadTemperature(TS3Temperature, &data->temp_ts3_c)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadAlarmStatus(&data->alarm_status)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_DirectRead(BatteryStatus, &data->battery_status)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadReg(SafetyStatusA, &data->safety_status_a, 1)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadReg(SafetyStatusB, &data->safety_status_b, 1)) != HAL_OK) {
        return status;
    }
    if ((status = BQ769x2_ReadReg(SafetyStatusC, &data->safety_status_c, 1)) != HAL_OK) {
        return status;
    }
    return BQ769x2_ReadReg(FETStatus, &data->fet_status, 1);
}

/* ------------------------------- Configuration ------------------------------- */

/* Turns off the automatic low-voltage shutdown (Power:Shutdown:Shutdown Stack Voltage).
 * By default the chip enters SHUTDOWN when the stack reads below 6.00 V for 1 second, which
 * makes it go silent on a bench setup with no pack on the cell inputs.
 * The setting lives in RAM: it is lost every time the chip shuts down or resets.
 * readback_cv (optional) receives the value read back afterwards, in 10 mV units; 0 = disabled. */
HAL_StatusTypeDef BQ769x2_DisableLowVoltageShutdown(uint16_t* readback_cv) {
    HAL_StatusTypeDef status = BQ769x2_CommandSubcommand(SET_CFGUPDATE);
    if (status != HAL_OK) {
        return status;
    }
    HAL_StatusTypeDef write_status = BQ769x2_SetRegister(ShutdownStackVoltage, 0, 2);

    /* Always leave CONFIG_UPDATE mode, even if the write failed: the chip does not measure or
     * protect while it is in that mode. */
    status = BQ769x2_CommandSubcommand(EXIT_CFGUPDATE);
    if (write_status != HAL_OK) {
        return write_status;
    }
    if (status != HAL_OK) {
        return status;
    }

    if (readback_cv != NULL) {
        uint8_t rx[2] = {0xFF, 0xFF};
        status = BQ769x2_SubcommandRead(ShutdownStackVoltage, rx, 2);
        if (status == HAL_OK) {
            *readback_cv = (uint16_t)((rx[1] << 8) | rx[0]);
        }
    }
    return status;
}
