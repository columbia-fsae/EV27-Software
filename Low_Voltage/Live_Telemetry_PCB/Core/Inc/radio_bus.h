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

// Starts ReceiveToIdle DMA on USART2 (XBee Radio) using buffer 0 of the ping-pong pair.
// Returns 0 (RADIO_OK) on success, or a positive RADIO_ERR_* code on failure.
int Radio_Init(void);

// Transmits raw bytes over USART2 via non-blocking DMA (no CRC appended).
// Returns 0 (RADIO_OK) on success, or a positive RADIO_ERR_* code on failure.
int Radio_Send(const uint8_t *data, uint16_t len);

// Called from HAL_UARTEx_RxEventCallback() when USART2 fires an IDLE/full event.
// Flips the ping-pong index, immediately re-arms DMA on the fresh buffer,
// and returns a pointer to the completed buffer via `out_buf`.
int Radio_OnRxEvent(const uint8_t **out_buf);

// Increments and retrieves the RX queue-overflow drop counter.
void Radio_RecordRxDrop(void);
uint32_t Radio_GetRxDropCount(void);

/* Parses Radio Frame */
int Radio_ParseFrame(const uint8_t *raw_buf, uint16_t raw_len, SerialFrame_t *out);