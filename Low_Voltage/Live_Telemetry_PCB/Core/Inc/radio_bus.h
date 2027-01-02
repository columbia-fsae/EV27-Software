#pragma once
#include <stdint.h>
#include <stddef.h>
#include "serial_bus.h"

#define RADIO_OK               0
#define RADIO_ERR_NULL         1
#define RADIO_ERR_LEN          2
#define RADIO_ERR_BUSY         3
#define RADIO_ERR_TX_FAIL      4
#define RADIO_ERR_RX_FAIL      5
#define RADIO_ERR_ACK          6


#define RADIO_BUF_SIZE         100
#define RADIO_HEADER_LEN  10U  /* ACK(1) + Dirty(4) + TS(4) + PktHdr(1) */
#define RADIO_MAX_FRAME_LEN 100U
#define RADIO_MAX_PAYLOAD_LEN   (RADIO_MAX_FRAME_LEN - 10U)
#define MAX_PENDING_RADIO_ACKS  8U
#define RADIO_ACK_QUEUE_DEPTH   16U
#define RADIO_TX_ACK_DEPTH      8U
#define RADIO_TX_QUEUE_DEPTH  8U

typedef struct {
    uint8_t  payload_header;
    uint32_t timestamp_ms;
} RadioAckEvent_t;

typedef struct {
    uint8_t  in_use;
    uint8_t  payload_header;
    uint8_t  retries_left;
    uint8_t  max_retries;      /* Stored so we don't have to re-lookup def */
    uint32_t timestamp_ms;
    uint32_t ack_timeout_ms;
    uint32_t ack_deadline_ms;
    uint32_t dirty_mask;
    uint16_t payload_len;
    uint8_t  payload[RADIO_MAX_PAYLOAD_LEN];
} RadioAckSlot_t;

typedef struct {
    uint8_t  data[RADIO_MAX_FRAME_LEN];
    uint16_t len;
} RadioTxSlot_t;

// Starts ReceiveToIdle DMA on USART2 (XBee Radio) using buffer 0 of the ping-pong pair.
// Returns 0 (RADIO_OK) on success, or a positive RADIO_ERR_* code on failure.
int Radio_Init(void);

// Transmits raw bytes over USART2 via non-blocking DMA (no CRC appended).
// Returns 0 (RADIO_OK) on success, or a positive RADIO_ERR_* code on failure.
int Radio_Send(const uint8_t *payload, uint16_t len);

// Called from HAL_UARTEx_RxEventCallback() when USART2 fires an IDLE/full event.
// Flips the ping-pong index, immediately re-arms DMA on the fresh buffer,
// and returns a pointer to the completed buffer via `out_buf`.
int Radio_OnRxEvent(const uint8_t **out_buf);

// Increments and retrieves the RX queue-overflow drop counter.
void Radio_RecordRxDrop(void);
uint32_t Radio_GetRxDropCount(void);

/* Parses Radio Frame */
int Radio_ParseFrame(const uint8_t *raw_buf, uint16_t raw_len, SerialFrame_t *out);

/**
 * @brief Serializes a SerialFrame_t into a raw Radio wire-format buffer.
 *
 * Frame layout: [ack (1B)] [dirty_mask (4B, BE)] [timestamp_ms (4B, BE)]
 *               [payload_header (1B)] [payload (N bytes)]
 */
int Radio_BuildFrame(const SerialFrame_t *frame,
                     uint8_t *out_buf,
                     uint16_t max_len,
                     uint16_t *out_len);

void Radio_OnTxCpltISR(void);

uint8_t Radio_TxQueueFree(void);