#pragma once
#include <stdint.h>
#include <stddef.h>
#include "serial_bus.h"

#define RS485_OK               0
#define RS485_ERR_NULL         1
#define RS485_ERR_LEN          2
#define RS485_ERR_BUSY         3
#define RS485_ERR_TX_FAIL      4
#define RS485_ERR_RX_FAIL      5
#define RS485_ERR_CRC          6
#define RS485_ERR_SOF          7  /* First byte was not 0x00 */
#define RS485_ERR_ACK         8  /* Invalid ACK value, or ACK==2 with non-zero payload */

#define RS485_MAX_PAYLOAD_LEN  250
#define RS485_CRC_LEN          2
#define RS485_BUF_SIZE         (RS485_MAX_PAYLOAD_LEN + RS485_CRC_LEN)

#define RS485_SOF_BYTE       0x00U

#define RS485_HEADER_LEN     11U  /* SOF(1) + ACK(1) + Dirty(4) + TS(4) + PktHdr(1) */
#define MAX_PENDING_RS485_ACKS  8U
#define RS485_TX_QUEUE_DEPTH  8U
#define RS485_ACK_QUEUE_DEPTH   16U
#define RS485_TX_ACK_DEPTH      8U

#define RS485_MAX_FRAME_LEN 250U

typedef struct {
    uint8_t  data[RS485_MAX_FRAME_LEN];
    uint16_t len;
} Rs485TxSlot_t;

typedef struct {
    uint8_t  payload_header;
    uint32_t timestamp_ms;
} Rs485AckEvent_t;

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
    uint8_t  payload[RS485_MAX_PAYLOAD_LEN];
} Rs485AckSlot_t;

// Starts ReceiveToIdle DMA on USART1 (RS-485) using buffer 0 of the ping-pong pair.
// Returns 0 (RS485_OK) on success, or a positive RS485_ERR_* code on failure.
int RS485_Init(void);

// Computes CRC-16/CCITT over `payload[0..len-1]`, appends it (little-endian),
// and transmits the frame over USART1 via non-blocking DMA.
// Returns 0 (RS485_OK) on success, or a positive RS485_ERR_* code on failure.
int RS485_Send(const uint8_t *payload, uint16_t len);

// Verifies the trailing 2-byte CRC-16/CCITT on a received RS-485 frame.
// Returns 0 (RS485_OK) if valid, or RS485_ERR_CRC / RS485_ERR_LEN / RS485_ERR_NULL on failure.
int RS485_VerifyCRC(const uint8_t *raw_frame, uint16_t raw_len);

// Computes CRC-16/CCITT (poly 0x1021, init 0xFFFF) over any byte buffer.
uint16_t RS485_CalcCRC16(const uint8_t *data, uint16_t len);

// Called from HAL_UARTEx_RxEventCallback() when USART1 fires an IDLE/full event.
// Flips the ping-pong index, immediately re-arms DMA on the fresh buffer,
// and returns a pointer to the completed buffer via `out_buf`.
int RS485_OnRxEvent(const uint8_t **out_buf);

// Increments and retrieves the RX queue-overflow drop counter.
void RS485_RecordRxDrop(void);
uint32_t RS485_GetRxDropCount(void);

// Parses RS485 Frame (crc already removed) into fields
int RS485_ParseFrame(const uint8_t *raw_buf, uint16_t raw_len, SerialFrame_t *out);

void RS485_OnTxCpltISR(void);

uint8_t Rs485_TxQueueFree(void);

int RS485_BuildFrame(const SerialFrame_t *frame,
                     uint8_t *out_buf,
                     uint16_t max_len,
                     uint16_t *out_len);

