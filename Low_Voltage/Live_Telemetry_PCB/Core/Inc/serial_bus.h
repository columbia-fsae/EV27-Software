
#pragma once
#include <stdint.h>
#include <stddef.h>

#define SERIAL_BUS_RS485               0
#define SERIAL_BUS_RADIO               1

#define SERIAL_OK               0
#define SERIAL_ERR_NULL         1
#define SERIAL_ERR_LEN          2
#define SERIAL_ERR_RX_FAIL      3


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

// Unpacks Serial (RS485/Radio) Payload
int Serial_UnpackPayload(uint8_t bus, const SerialFrame_t *frame);