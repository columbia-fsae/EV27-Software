#pragma once
#include <stdint.h>
#include <stddef.h>
#include "config_parser.h"

#define SERIAL_BUS_RS485      0
#define SERIAL_BUS_RADIO      1

#define SERIAL_OK             0
#define SERIAL_ERR_NULL       1
#define SERIAL_ERR_LEN        2
#define SERIAL_ERR_RX_FAIL    3
#define SERIAL_ERR_NO_DIRTY   4
#define SERIAL_ERR_BUS        5   /* Invalid bus identifier */
#define SERIAL_ERR_CONFIG     6

#define SERIAL_ACK_NONE       0U
#define SERIAL_ACK_REQ        1U
#define SERIAL_ACK_RETURN     2U

#define SERIAL_DIRTY_LEN      4U
#define SERIAL_TIMESTAMP_LEN  4U

/* Serial Frame Structure */
typedef struct {
    uint8_t        ack;
    uint32_t       dirty_mask;     /* Bit 31 (MSB) = first signal */
    uint32_t       timestamp_ms;
    uint8_t        payload_header; /* 0..255 */
    const uint8_t *payload;        /* Points into rx_msg.data (NULL if len == 0) */
    uint16_t       payload_len;
} SerialFrame_t;

/* Unpacks Serial (RS485/Radio) Payload */
int Serial_UnpackPayload(uint8_t bus, const SerialFrame_t *frame);

/**
 * @brief Packs dirty (or all) blackboard slots for a signal list.
 *
 * @param  bus             SERIAL_BUS_RS485 or SERIAL_BUS_RADIO
 * @param  signals         Ordered signal array from SerialHeaderDef_t
 * @param  signal_count    Number of signals in the array (0..32)
 * @param  force_all       1 = pack every signal, 0 = dirty only
 * @param  out_payload     [out] Destination buffer for packed signal bytes
 * @param  max_len         Capacity of out_payload in bytes
 * @param  out_dirty_mask  [out] 32-bit mask (bit 31 = signal index 0)
 * @param  out_payload_len [out] Total bytes written to out_payload
 */
int Serial_PackPayload(uint8_t bus,
                       const SerialSignalDef_t *signals,
                       uint8_t signal_count,
                       uint8_t force_all,
                       uint8_t *out_payload,
                       uint16_t max_len,
                       uint32_t *out_dirty_mask,
                       uint16_t *out_payload_len);