#include "rs485_bus.h"
#include "serial_bus.h"
#include "main.h"
#include <string.h>
#include "serial_bus.h"

extern UART_HandleTypeDef huart1;

/* Static DMA buffers so memory stays valid after RS485_Send() returns */
static uint8_t rs485_rx_buf[2][RS485_BUF_SIZE];  /* 2x Ping Pong Buffers to reduce packet drop */
static volatile uint8_t active_rx_idx = 0;

/* Count of Dropped RX Packets */
static volatile uint32_t rx_drop_count = 0;

static Rs485TxSlot_t rs485_tx_queue[RS485_TX_QUEUE_DEPTH];
static volatile uint8_t rs485_tx_head  = 0U;
static volatile uint8_t rs485_tx_tail  = 0U;
static volatile uint8_t rs485_tx_count = 0U;
static volatile uint8_t rs485_tx_busy  = 0U;

/* CRC16 Lookup table for faster CRC calculations */
static const uint16_t crc16_ccitt_table[256] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
    0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF,
    0x1231, 0x0210, 0x3273, 0x2252, 0x52B5, 0x4294, 0x72F7, 0x62D6,
    0x9339, 0x8318, 0xB37B, 0xA35A, 0xD3BD, 0xC39C, 0xF3FF, 0xE3DE,
    0x2462, 0x3443, 0x0420, 0x1401, 0x64E6, 0x74C7, 0x44A4, 0x5485,
    0xA56A, 0xB54B, 0x8528, 0x9509, 0xE5EE, 0xF5CF, 0xC5AC, 0xD58D,
    0x3653, 0x2672, 0x1611, 0x0630, 0x76D7, 0x66F6, 0x5695, 0x46B4,
    0xB75B, 0xA77A, 0x9719, 0x8738, 0xF7DF, 0xE7FE, 0xD79D, 0xC7BC,
    0x48C4, 0x58E5, 0x6886, 0x78A7, 0x0840, 0x1861, 0x2802, 0x3823,
    0xC9CC, 0xD9ED, 0xE98E, 0xF9AF, 0x8948, 0x9969, 0xA90A, 0xB92B,
    0x5AF5, 0x4AD4, 0x7AB7, 0x6A96, 0x1A71, 0x0A50, 0x3A33, 0x2A12,
    0xDBFD, 0xCBDC, 0xFBBF, 0xEB9E, 0x9B79, 0x8B58, 0xBB3B, 0xAB1A,
    0x6CA6, 0x7C87, 0x4CE4, 0x5CC5, 0x2C22, 0x3C03, 0x0C60, 0x1C41,
    0xEDAE, 0xFD8F, 0xCDEC, 0xDDCD, 0xAD2A, 0xBD0B, 0x8D68, 0x9D49,
    0x7E97, 0x6EB6, 0x5ED5, 0x4EF4, 0x3E13, 0x2E32, 0x1E51, 0x0E70,
    0xFF9F, 0xEFBE, 0xDFDD, 0xCFFC, 0xBF1B, 0xAF3A, 0x9F59, 0x8F78,
    0x9188, 0x81A9, 0xB1CA, 0xA1EB, 0xD10C, 0xC12D, 0xF14E, 0xE16F,
    0x1080, 0x00A1, 0x30C2, 0x20E3, 0x5004, 0x4025, 0x7046, 0x6067,
    0x83B9, 0x9398, 0xA3FB, 0xB3DA, 0xC33D, 0xD31C, 0xE37F, 0xF35E,
    0x02B1, 0x1290, 0x22F3, 0x32D2, 0x4235, 0x5214, 0x6277, 0x7256,
    0xB5EA, 0xA5CB, 0x95A8, 0x8589, 0xF56E, 0xE54F, 0xD52C, 0xC50D,
    0x34E2, 0x24C3, 0x14A0, 0x0481, 0x7466, 0x6447, 0x5424, 0x4405,
    0xA7DB, 0xB7FA, 0x8799, 0x97B8, 0xE75F, 0xF77E, 0xC71D, 0xD73C,
    0x26D3, 0x36F2, 0x0691, 0x16B0, 0x6657, 0x7676, 0x4615, 0x5634,
    0xD94C, 0xC96D, 0xF90E, 0xE92F, 0x99C8, 0x89E9, 0xB98A, 0xA9AB,
    0x5844, 0x4865, 0x7806, 0x6827, 0x18C0, 0x08E1, 0x3882, 0x28A3,
    0xCB7D, 0xDB5C, 0xEB3F, 0xFB1E, 0x8BF9, 0x9BD8, 0xABBB, 0xBB9A,
    0x4A75, 0x5A54, 0x6A37, 0x7A16, 0x0AF1, 0x1AD0, 0x2AB3, 0x3A92,
    0xFD2E, 0xED0F, 0xDD6C, 0xCD4D, 0xBDAA, 0xAD8B, 0x9DE8, 0x8DC9,
    0x7C26, 0x6C07, 0x5C64, 0x4C45, 0x3CA2, 0x2C83, 0x1CE0, 0x0CC1,
    0xEF1F, 0xFF3E, 0xCF5D, 0xDF7C, 0xAF9B, 0xBFBA, 0x8FD9, 0x9FF8,
    0x6E17, 0x7E36, 0x4E55, 0x5E74, 0x2E93, 0x3EB2, 0x0ED1, 0x1EF0
};

/* Calculate CRC16 */
uint16_t RS485_CalcCRC16(const uint8_t *data, uint16_t len) {
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < len; i++) {
        uint8_t idx = (uint8_t)((crc >> 8) ^ data[i]);
        crc = (uint16_t)((crc << 8) ^ crc16_ccitt_table[idx]);
    }
    return crc;
}

/* Verifies calculated CRC against received CRC */
int RS485_VerifyCRC(const uint8_t *raw_frame, uint16_t raw_len) {
    /* Ensure Payload is not NULL */
    if (raw_frame == NULL) {
        return RS485_ERR_NULL;
    }
    if (raw_len <= RS485_CRC_LEN) {
        return RS485_ERR_LEN;
    }

    /* Split the Payload and CRC*/
    uint16_t payload_len = raw_len - RS485_CRC_LEN;
    uint16_t calc_crc = RS485_CalcCRC16(raw_frame, payload_len);
    /* Received CRC (last 2 bytes of received message)*/
    uint16_t recv_crc = (uint16_t)raw_frame[payload_len] |
                        ((uint16_t)raw_frame[payload_len + 1] << 8);

    /* Check for CRC match*/
    if (calc_crc != recv_crc) {
        return RS485_ERR_CRC;
    }
    return RS485_OK;
}

static inline uint32_t RS485_EnterCritical(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

static inline void RS485_ExitCritical(uint32_t primask)
{
    __set_PRIMASK(primask);
}

/* ARM DMA to specified ping-pong buffer*/
static int arm_rx_dma(uint8_t idx) {
    /* Arms DMA and enables Callback when buffer full or end of packet reached*/
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, rs485_rx_buf[idx], RS485_BUF_SIZE) != HAL_OK) {
        return RS485_ERR_RX_FAIL;
    }
    /* Disable Half-Transfer interrupt so callback only fires on IDLE or full buffer */
    if (huart1.hdmarx != NULL) {
        __HAL_DMA_DISABLE_IT(huart1.hdmarx, DMA_IT_HT);
    }
    return RS485_OK;
}

/* Initialise UART peripheral for RS485 */
int RS485_Init(void) {
    active_rx_idx = 0;
    rx_drop_count = 0;
    return arm_rx_dma(active_rx_idx);
}

/* When Message Received, flip to other buffer, re-arm DMA */
int RS485_OnRxEvent(const uint8_t **out_buf) {
    if (out_buf == NULL) {
        return RS485_ERR_NULL;
    }

    uint8_t done_idx = active_rx_idx;
    active_rx_idx ^= 1; /* Flip 0 <-> 1 */

    /* Re-arm DMA on the fresh buffer FIRST so there is no blind window */
    int err = arm_rx_dma(active_rx_idx);

    /* Hand back the completed buffer so the caller can copy it safely */
    *out_buf = rs485_rx_buf[done_idx];
    return err;
}

/* Increment Count of RxDrops */
void RS485_RecordRxDrop(void) {
    rx_drop_count++;
}

/* Retrieve RxDrop Count */
uint32_t RS485_GetRxDropCount(void) {
    return rx_drop_count;
}

int RS485_Send(const uint8_t *payload, uint16_t len) {
    /* Validates the pointer, checks length */
    if (payload == NULL) {
        return RS485_ERR_NULL;
    }
    if (len == 0 || len > RS485_MAX_PAYLOAD_LEN) {
        return RS485_ERR_LEN;
    }

    uint32_t primask = RS485_EnterCritical();

    if (rs485_tx_count >= RS485_TX_QUEUE_DEPTH) {
        RS485_ExitCritical(primask);
        return RS485_ERR_BUSY;
    }


    Rs485TxSlot_t *slot = &rs485_tx_queue[rs485_tx_head];
    memcpy(slot->data, payload, len);
    slot->len = len;

    rs485_tx_head = (uint8_t)((rs485_tx_head + 1U) % RS485_TX_QUEUE_DEPTH);
    rs485_tx_count++;

    uint8_t start_now = (rs485_tx_busy == 0U) ? 1U : 0U;
    if (start_now) {
        rs485_tx_busy = 1U;
    }

    RS485_ExitCritical(primask);

    /* Transmit Message over RS-485 */
    if (start_now) {
        if (HAL_UART_Transmit_DMA(&huart1,
                                  rs485_tx_queue[rs485_tx_tail].data,
                                  rs485_tx_queue[rs485_tx_tail].len) != HAL_OK) {
            primask = RS485_EnterCritical();
            rs485_tx_head = (uint8_t)((rs485_tx_head + RS485_TX_QUEUE_DEPTH - 1U) % RS485_TX_QUEUE_DEPTH);
            rs485_tx_count--;
            rs485_tx_busy = 0U;
            RS485_ExitCritical(primask);
            return RS485_ERR_TX_FAIL;
        }
    }

    return RS485_OK;
}

/* Parse RS485 Frame */
int RS485_ParseFrame(const uint8_t *raw_buf, uint16_t raw_len, SerialFrame_t *out) {
    if (raw_buf == NULL || out == NULL) {
        return RS485_ERR_NULL;
    }

    /* Must have at least the 11-byte header */
    if (raw_len < RS485_HEADER_LEN) {
        return RS485_ERR_LEN;
    }

    /* Byte 0: SOF must be 0x00 */
    if (raw_buf[0] != RS485_SOF_BYTE) {
        return RS485_ERR_SOF;
    }

    /* Byte 1: ACK must be 0, 1, or 2 */
    uint8_t ack = raw_buf[1];
    if (ack > SERIAL_ACK_RETURN) {
        return RS485_ERR_ACK;
    }

    uint16_t payload_len = (uint16_t)(raw_len - RS485_HEADER_LEN);

    /* ACK == 2 frames must carry a 0-byte payload */
    if (ack == SERIAL_ACK_RETURN && payload_len != 0U) {
        return RS485_ERR_ACK;
    }

    /* Bytes 2..5: Dirty Bit Encoding (big-endian, MSB = first signal) */
    uint32_t dirty = ((uint32_t)raw_buf[2] << 24) |
                     ((uint32_t)raw_buf[3] << 16) |
                     ((uint32_t)raw_buf[4] << 8)  |
                     ((uint32_t)raw_buf[5]);

    /* Bytes 6..9: Timestamp (big-endian ms) */
    uint32_t ts = ((uint32_t)raw_buf[6] << 24) |
                  ((uint32_t)raw_buf[7] << 16) |
                  ((uint32_t)raw_buf[8] << 8)  |
                  ((uint32_t)raw_buf[9]);

    /* Fill output struct (zero-copy pointer into raw_buf) */
    out->ack            = ack;
    out->dirty_mask     = dirty;
    out->timestamp_ms   = ts;
    out->payload_header = raw_buf[10];
    out->payload_len    = payload_len;
    out->payload        = (payload_len > 0U) ? &raw_buf[RS485_HEADER_LEN] : NULL;

    return RS485_OK;
}

static void RS485_StartNextTxFromISR(void)
{
    if (rs485_tx_count == 0U) {
        rs485_tx_busy = 0U;
        return;
    }

    Rs485TxSlot_t *slot = &rs485_tx_queue[rs485_tx_tail];
    rs485_tx_busy = 1U;

    if (HAL_UART_Transmit_DMA(&huart1, slot->data, slot->len) != HAL_OK) {
        rs485_tx_busy = 0U;
    }
}

uint8_t Rs485_TxQueueFree(void)
{
    uint32_t primask = RS485_EnterCritical();
    uint8_t free_slots = (rs485_tx_count < RS485_TX_QUEUE_DEPTH)
                             ? (uint8_t)(RS485_TX_QUEUE_DEPTH - rs485_tx_count)
                             : 0U;
    RS485_ExitCritical(primask);
    return free_slots;
}

void RS485_OnTxCpltISR(void)
{
    uint32_t primask = RS485_EnterCritical();
    if (rs485_tx_count > 0U) {
        rs485_tx_tail = (uint8_t)((rs485_tx_tail + 1U) % RS485_TX_QUEUE_DEPTH);
        rs485_tx_count--;
    }
    RS485_StartNextTxFromISR();
    RS485_ExitCritical(primask);
}

/* Constructs an RS-485 wire frame:
 * [SOF(1)][ACK(1)][Dirty(4 BE)][TS(4 BE)][PktHdr(1)][Payload(N)][CRC16(2 LE)]
 */
int RS485_BuildFrame(const SerialFrame_t *frame,
                     uint8_t *out_buf,
                     uint16_t max_len,
                     uint16_t *out_len)
{
    if (frame == NULL || out_buf == NULL || out_len == NULL) {
        return RS485_ERR_NULL;
    }

    if (frame->payload_len > 0U && frame->payload == NULL) {
        return RS485_ERR_NULL;
    }

    uint16_t total_len = (uint16_t)(RS485_HEADER_LEN + frame->payload_len + RS485_CRC_LEN);
    if (total_len > max_len) {
        return RS485_ERR_LEN;
    }

    uint16_t idx = 0U;

    /* 0. SOF byte (0x00) */
    out_buf[idx++] = RS485_SOF_BYTE;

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

    /* 6. Trailing CRC-16/CCITT (little-endian, matches RS485_Send / RS485_VerifyCRC docs) */
    uint16_t crc = RS485_CalcCRC16(out_buf, idx);
    out_buf[idx++] = (uint8_t)( crc       & 0xFFU); /* LSB first */
    out_buf[idx++] = (uint8_t)((crc >> 8) & 0xFFU); /* MSB second */

    *out_len = idx;
    return RS485_OK;
}