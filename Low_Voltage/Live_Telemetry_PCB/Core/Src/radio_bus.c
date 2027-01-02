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

/* TX Queue Parameters */
static RadioTxSlot_t tx_queue[RADIO_TX_QUEUE_DEPTH];
static volatile uint8_t tx_head = 0U;   /* Next slot to write (task) */
static volatile uint8_t tx_tail = 0U;   /* Currently active DMA slot (ISR) */
static volatile uint8_t tx_count = 0U;  /* Number of queued frames (including active) */
static volatile uint8_t tx_busy = 0U;   /* 1 = DMA transfer in flight */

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

static inline uint32_t Radio_EnterCritical(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

static inline void Radio_ExitCritical(uint32_t primask)
{
    __set_PRIMASK(primask);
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
int Radio_Send(const uint8_t *payload, uint16_t len) {
     /* Validates the pointer, checks length */
     if (payload == NULL) {
        return RADIO_ERR_NULL;
    }
    if (len == 0 || len > RADIO_BUF_SIZE) {
        return RADIO_ERR_LEN;
    }
    uint32_t primask = Radio_EnterCritical();

    if (tx_count >= RADIO_TX_QUEUE_DEPTH) {
        Radio_ExitCritical(primask);
        return RADIO_ERR_BUSY;
    }

    /* Copy frame into the next free slot */
    RadioTxSlot_t *slot = &tx_queue[tx_head];
    memcpy(slot->data, payload, len);
    slot->len = len;

    tx_head = (uint8_t)((tx_head + 1U) % RADIO_TX_QUEUE_DEPTH);
    tx_count++;

    uint8_t start_now = (tx_busy == 0U) ? 1U : 0U;
    if (start_now) {
        tx_busy = 1U;
    }

    Radio_ExitCritical(primask);

    if (start_now) {
        if (HAL_UART_Transmit_DMA(&huart2, tx_queue[tx_tail].data, tx_queue[tx_tail].len) != HAL_OK) {
            primask = Radio_EnterCritical();
            /* Roll back the slot if HAL refused to start DMA */
            tx_head = (uint8_t)((tx_head + RADIO_TX_QUEUE_DEPTH - 1U) % RADIO_TX_QUEUE_DEPTH);
            tx_count--;
            tx_busy = 0U;
            Radio_ExitCritical(primask);
            return RADIO_ERR_TX_FAIL;
        }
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

/* Constructs a serial payload from a frame structure*/
int Radio_BuildFrame(const SerialFrame_t *frame,
                     uint8_t *out_buf,
                     uint16_t max_len,
                     uint16_t *out_len)
{
    /* Safety Checks */
    if (frame == NULL || out_buf == NULL || out_len == NULL) {
        return SERIAL_ERR_NULL;
    }

    if (frame->payload_len > 0U && frame->payload == NULL) {
        return SERIAL_ERR_NULL;
    }

    uint16_t total_len = (uint16_t)(RADIO_HEADER_LEN + frame->payload_len);
    if (total_len > max_len) {
        return SERIAL_ERR_LEN;
    }

    uint16_t idx = 0U;

    /* 1. ACK flag */
    out_buf[idx++] = frame->ack;

    /* 2. Dirty mask (big-endian, MSB = signal 0) */
    out_buf[idx++] = (uint8_t)((frame->dirty_mask >> 24) & 0xFFU);
    out_buf[idx++] = (uint8_t)((frame->dirty_mask >> 16) & 0xFFU);
    out_buf[idx++] = (uint8_t)((frame->dirty_mask >> 8)  & 0xFFU);
    out_buf[idx++] = (uint8_t)( frame->dirty_mask        & 0xFFU);

    /* 3. Timestamp in ms (big-endian) */
    out_buf[idx++] = (uint8_t)((frame->timestamp_ms >> 24) & 0xFFU);
    out_buf[idx++] = (uint8_t)((frame->timestamp_ms >> 16) & 0xFFU);
    out_buf[idx++] = (uint8_t)((frame->timestamp_ms >> 8)  & 0xFFU);
    out_buf[idx++] = (uint8_t)( frame->timestamp_ms        & 0xFFU);

    /* 4. Payload header */
    out_buf[idx++] = frame->payload_header;

    /* 5. Payload bytes */
    if (frame->payload_len > 0U) {
        memcpy(&out_buf[idx], frame->payload, frame->payload_len);
        idx = (uint16_t)(idx + frame->payload_len);
    }

    *out_len = idx;
    return SERIAL_OK;
}

static void Radio_StartNextTxFromISR(void)
{
    if (tx_count == 0U) {
        tx_busy = 0U;
        return;
    }

    RadioTxSlot_t *slot = &tx_queue[tx_tail];
    tx_busy = 1U;

    if (HAL_UART_Transmit_DMA(&huart2, slot->data, slot->len) != HAL_OK) {
        /* Failed to kick off DMA — drop this slot or leave for error handler */
        tx_busy = 0U;
    }
}

uint8_t Radio_TxQueueFree(void)
{
    uint32_t primask = Radio_EnterCritical();
    uint8_t free_slots = (tx_count < RADIO_TX_QUEUE_DEPTH)
                             ? (uint8_t)(RADIO_TX_QUEUE_DEPTH - tx_count)
                             : 0U;
    Radio_ExitCritical(primask);
    return free_slots;
}

void Radio_OnTxCpltISR(void)
{
    uint32_t primask = Radio_EnterCritical();
    if (tx_count > 0U) {
        tx_tail = (uint8_t)((tx_tail + 1U) % RADIO_TX_QUEUE_DEPTH);
        tx_count--;
    }
    Radio_StartNextTxFromISR();
    Radio_ExitCritical(primask);
}