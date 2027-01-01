#include "radio_bus.h"
#include "main.h"
#include <string.h>
#include "serial_bus.h"

extern UART_HandleTypeDef huart2;

/* Static DMA buffers so memory stays valid after Radio_Send() returns */
static uint8_t radio_tx_buf[RADIO_BUF_SIZE];
static uint8_t radio_rx_buf[2][RADIO_BUF_SIZE]; /* 2x Ping Pong Buffers to reduce packet drop */
static volatile uint8_t active_rx_idx = 0;

/* Count of dropped RX packets */
static volatile uint32_t rx_drop_count = 0;

/* Arm DMA to the specified ping-pong buffer */
static int arm_rx_dma(uint8_t idx) {
    /* Arms DMA and enables Callback when buffer full or end of packet reached*/
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, radio_rx_buf[idx], RADIO_BUF_SIZE) != HAL_OK) {
        return RADIO_ERR_RX_FAIL;
    }
    /* Disable Half-Transfer interrupt so callback only fires on IDLE or full buffer */
    if (huart2.hdmarx != NULL) {
        __HAL_DMA_DISABLE_IT(huart2.hdmarx, DMA_IT_HT);
    }
    return RADIO_OK;
}

/* Initialize UART2 RX for the XBee Radio */
int Radio_Init(void) {
    active_rx_idx = 0;
    rx_drop_count = 0;
    return arm_rx_dma(active_rx_idx);
}

/* Flip ping-pong buffer, re-arm DMA immediately, and return completed buffer */
int Radio_OnRxEvent(const uint8_t **out_buf) {
    if (out_buf == NULL) {
        return RADIO_ERR_NULL;
    }

    uint8_t done_idx = active_rx_idx;
    active_rx_idx ^= 1; /* Flip 0 <-> 1 */

    /* Re-arm DMA on the fresh buffer FIRST so there is no blind window */
    int err = arm_rx_dma(active_rx_idx);

    /* Hand back the completed buffer so the caller can copy it safely */
    *out_buf = radio_rx_buf[done_idx];
    return err;
}

/* Increment count of RX drops */
void Radio_RecordRxDrop(void) {
    rx_drop_count++;
}

/* Retrieve RX drop count */
uint32_t Radio_GetRxDropCount(void) {
    return rx_drop_count;
}

/* Transmit raw bytes over USART2 (no CRC) */
int Radio_Send(const uint8_t *data, uint16_t len) {
     /* Validates the pointer, checks length */
    if (data == NULL) {
        return RADIO_ERR_NULL;
    }
    if (len == 0 || len > RADIO_BUF_SIZE) {
        return RADIO_ERR_LEN;
    }
    /* Ensure UART is ready for the next TX Message */
    if (huart2.gState != HAL_UART_STATE_READY) {
        return RADIO_ERR_BUSY;
    }

    /* Copy payload into static DMA TX buffer */
    memcpy(radio_tx_buf, data, len);

    /* Transmit Message to Radio */
    if (HAL_UART_Transmit_DMA(&huart2, radio_tx_buf, len) != HAL_OK) {
        return RADIO_ERR_TX_FAIL;
    }

    return RADIO_OK;
}


/* Parse radio frame to separate header fields and payload */
int Radio_ParseFrame(const uint8_t *raw_buf, uint16_t raw_len, SerialFrame_t *out) {
    /* Safety Checks */
    if (raw_buf == NULL || out == NULL) {
        return RADIO_ERR_NULL;
    }

    if (raw_len < RADIO_HEADER_LEN) {
        return RADIO_ERR_LEN;
    }


    uint8_t ack = raw_buf[0];
    if (ack > SERIAL_ACK_RETURN) {
        return RADIO_ERR_ACK; 
    }

    uint16_t payload_len = (uint16_t)(raw_len - RADIO_HEADER_LEN);

    if (ack == SERIAL_ACK_RETURN && payload_len != 0U) {
        return RADIO_ERR_ACK;
    }

    out->ack            = ack;
    out->dirty_mask     = ((uint32_t)raw_buf[1] << 24) |
                          ((uint32_t)raw_buf[2] << 16) |
                          ((uint32_t)raw_buf[3] << 8)  |
                          ((uint32_t)raw_buf[4]);
    out->timestamp_ms   = ((uint32_t)raw_buf[5] << 24) |
                          ((uint32_t)raw_buf[6] << 16) |
                          ((uint32_t)raw_buf[7] << 8)  |
                          ((uint32_t)raw_buf[8]);
    out->payload_header = raw_buf[9];
    out->payload_len    = payload_len;
    out->payload        = (payload_len > 0U) ? &raw_buf[RADIO_HEADER_LEN] : NULL;

    return RADIO_OK;
}