#pragma once

#include <stdint.h>

/* Return codes - Please add more as you see fit (use positive values) */
#define CFG_OK             0   /* Match found; output pointers populated */

/* CAN Signal Definition */
typedef struct {
    uint16_t msg_id;       /* Blackboard slot index */
    uint8_t  flag_change;  /* BB_BUS_* flags to wake on change */
} CanSignalDef_t;

/* Serial (RS-485 / Radio) Signal Definition */
typedef struct {
    uint16_t msg_id;       /* Blackboard slot index */
    uint8_t  len;          /* Fixed byte length of this signal */
    uint8_t  flag_change;  /* BB_BUS_* flags to wake on change */
} SerialSignalDef_t;

/**
 * @brief Look up a received CAN frame in the loaded configuration.
 *
 * @param  bus      CAN bus index (1 = FDCAN1, 2 = FDCAN2)
 * @param  can_id   Raw CAN identifier from the frame
 * @param  out_def  [out] Pointer to the signal definition (msg_id + flag_change)
 *
 * @return CFG_OK if found, or a positive CFG_ERR_* code.
 */
int Config_LookupCanId(uint8_t bus,
                       uint32_t can_id,
                       const CanSignalDef_t **out_def);

/**
 * @brief Look up the ordered signal list for a serial (RS-485 / Radio) payload header.
 *
 * @param  bus              Serial bus index (SERIAL_BUS_RS485 = 0, SERIAL_BUS_RADIO = 1)
 * @param  payload_header   1-byte header from the serial frame
 * @param  out_signals      [out] Pointer to array of signal definitions (index 0 = MSB bit 31)
 * @param  out_count        [out] Number of signals in the array (max 32)
 *
 * @return CFG_OK if found, or a positive CFG_ERR_* code.
 */
int Config_LookupSerialHeader(uint8_t bus,
                              uint8_t payload_header,
                              const SerialSignalDef_t **out_signals,
                              uint8_t *out_count);