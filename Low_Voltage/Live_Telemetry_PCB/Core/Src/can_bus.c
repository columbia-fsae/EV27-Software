#include "can_bus.h"
#include "main.h"
#include "cmsis_os.h"
#include "config_parser.h"
#include "telemetry_blackboard.h"

extern FDCAN_HandleTypeDef hfdcan1;
extern FDCAN_HandleTypeDef hfdcan2;
extern osMessageQueueId_t canRxQueueHandle;

static int configure_and_start_bus(FDCAN_HandleTypeDef *hfdcan) {
    
    /* Configure Filter to accept all standard frames into RX FIFO 0 */
    if (HAL_FDCAN_ConfigGlobalFilter(
            hfdcan,
            FDCAN_ACCEPT_IN_RX_FIFO0,
            FDCAN_REJECT,
            FDCAN_REJECT_REMOTE,
            FDCAN_REJECT_REMOTE) != HAL_OK) {
        return CAN_BUS_ERR_FILTER;
    }

    /* Enable interrupt when a new frame lands in RX FIFO 0 */
    if (HAL_FDCAN_ActivateNotification(hfdcan, FDCAN_IT_RX_FIFO0_NEW_MESSAGE, 0) != HAL_OK) {
        return CAN_BUS_ERR_NOTIFY;
    }

    /* Start the peripheral */
    if (HAL_FDCAN_Start(hfdcan) != HAL_OK) {
        return CAN_BUS_ERR_START;
    }

    return CAN_BUS_OK;
}

int CAN_Bus_Init(void) {

    /* Start both CAN buses. Error if either fails */
    int err = configure_and_start_bus(&hfdcan1);
    if (err != CAN_BUS_OK) {
        return err;
    }

    return configure_and_start_bus(&hfdcan2);
}

int CAN_Bus_Send(const CanFrame_t *frame) {

    /* Check for valid frame */
    if (frame == NULL) {
        return CAN_BUS_ERR_NULL;
    }
    if (frame->dlc > 8) {
        return CAN_BUS_ERR_DLC;
    }
    if (frame->id > 0x7FF) {
        return CAN_BUS_ERR_ID;
    }

    /* Select which CAN bus */
    FDCAN_HandleTypeDef *hfdcan = (frame->bus == 1) ? &hfdcan1 :
                                  (frame->bus == 2) ? &hfdcan2 : NULL;
    if (hfdcan == NULL) {
        return CAN_BUS_ERR_INVALID_BUS;
    }

    /* Construct the CAN header */
    FDCAN_TxHeaderTypeDef tx_header = {0};
    tx_header.Identifier          = frame->id;
    tx_header.IdType              = FDCAN_STANDARD_ID;
    tx_header.TxFrameType         = FDCAN_DATA_FRAME;
    tx_header.DataLength          = ((uint32_t)frame->dlc << 16);
    tx_header.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    tx_header.BitRateSwitch       = FDCAN_BRS_OFF;
    tx_header.FDFormat            = FDCAN_CLASSIC_CAN;
    tx_header.TxEventFifoControl  = FDCAN_NO_TX_EVENTS;
    tx_header.MessageMarker       = 0;

    /* Check if TX Queue is Full */
    if (HAL_FDCAN_GetTxFifoFreeLevel(hfdcan) == 0) {
        return CAN_BUS_ERR_TX_FULL;
    }

    /* Add Message to TX Queue */
    if (HAL_FDCAN_AddMessageToTxFifoQ(hfdcan, &tx_header, (uint8_t *)frame->data) != HAL_OK) {
        return CAN_BUS_ERR_TX_FAILED;
    }

    return CAN_BUS_OK;
}

/* ISR callback for Recieved Frames. Overwrites default __weak callback */
void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *hfdcan, uint32_t RxFifo0ITs) {
    /* Filter for New Message Callbacks Only*/
    if ((RxFifo0ITs & FDCAN_IT_RX_FIFO0_NEW_MESSAGE) == 0) {
        return;
    }

    /* Prepare local storage */
    FDCAN_RxHeaderTypeDef rx_header;
    CanFrame_t frame = {0};

    /* Read frame from mailbox */
    /* Drain FIFO0 (capped at a small limit so an ISR can never hang) */
    while (HAL_FDCAN_GetRxFifoFillLevel(hfdcan, FDCAN_RX_FIFO0) > 0U) {
        if (HAL_FDCAN_GetRxMessage(hfdcan, FDCAN_RX_FIFO0, &rx_header, frame.data) != HAL_OK) {
            break;
        }

        frame.id  = rx_header.Identifier;
        frame.bus = (hfdcan->Instance == FDCAN1) ? 1 : 2;
        frame.dlc = (uint8_t)(rx_header.DataLength & 0x0F);

        /* Timeout MUST be 0 when called from an interrupt */
        osMessageQueuePut(canRxQueueHandle, &frame, 0, 0);
    }
}


