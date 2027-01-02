#pragma once

#include <stdint.h>

/* Return codes - use positive values for errors */
#define CFG_OK                 0   /* Match found; output pointers populated */

#define MAX_CAN_TX_ENTRIES     64U
#define MAX_SERIAL_TX_ENTRIES  32U
#define MAX_RADIO_TX_ENTRIES  16U
#define MAX_RS485_TX_ENTRIES  16U

/* CAN Signal Definition for receiving */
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

/* CAN Signal Definition for transmission */
typedef struct {
    uint8_t  bus;             /* 1 = FDCAN1, 2 = FDCAN2 */
    uint32_t can_id;          /* Standard 11-bit ID (0..0x7FF) */
    uint16_t msg_id;          /* Blackboard slot index */
    uint8_t  dlc;             /* Expected byte length (0..8) */
    uint32_t period_ms;       /* 0 = never send periodically */
    uint8_t  send_on_change;  /* 1 = send immediately when dirty */
} CanTxDef_t;

/* Unified Serial (RS-485 / Radio) Header Definition */
typedef struct {
    uint8_t                  payload_header;  /* 1-byte header ID on the wire */
    uint8_t                  ack_required;    /* 1 = wait for ACK, 0 = fire-and-forget */
    uint32_t                 period_ms;       /* 0 = event-only (no periodic send) */
    uint32_t                 ack_timeout_ms;  /* Only used if ack_required == 1 */
    uint8_t                  max_retries;     /* Only used if ack_required == 1 */
    uint8_t                  send_on_change;  /* 1 = wake/send immediately when dirty */
    const SerialSignalDef_t *signals;         /* Ordered signal list for this header */
    uint8_t                  signal_count;    /* Number of entries (0..32) */
    uint8_t                  contains_send_on_change;
} SerialHeaderDef_t;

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
 * @brief Look up a serial (RS-485 / Radio) header definition.
 *
 * @param  bus             Serial bus index (SERIAL_BUS_RS485 = 0, SERIAL_BUS_RADIO = 1)
 * @param  payload_header  1-byte header from the serial frame
 * @param  out_def         [out] Pointer to the full header definition
 *
 * @return CFG_OK if found, or a positive CFG_ERR_* code.
 */
int Config_LookupSerialHeader(uint8_t bus,
                              uint8_t payload_header,
                              const SerialHeaderDef_t **out_def);

/**
 * @brief Returns pointer to the configured CAN TX table and its entry count.
 */
int Config_GetCanTxTable(const CanTxDef_t **out_table, uint16_t *out_count);

/**
 * @brief Returns the full table of configured serial TX headers for a bus.
 */
int Config_GetSerialTxTable(uint8_t bus,
                            const SerialHeaderDef_t **out_table,
                            uint16_t *out_count);