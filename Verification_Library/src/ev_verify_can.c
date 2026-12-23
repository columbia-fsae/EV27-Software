#include "ev_verify.h"
#include "ev_verify_internal.h"

/* Both bus checks send one empty frame and then read the controller's "last error code" (LEC):
 *   - frame still queued after the timeout   -> TIMEOUT (or NO_RESPONSE if the LEC says ACK error)
 *   - frame gone, LEC = ACK error             -> NO_RESPONSE (no other node acknowledged)
 *   - frame gone, LEC = some other error      -> BUS_ERROR
 *   - frame gone, no error                    -> OK
 * Error counters at or above 96 are "warning" level (ISO 11898). */
#if defined(HAL_FDCAN_MODULE_ENABLED) || defined(HAL_CAN_MODULE_ENABLED)

#define CAN_WARN_LIMIT 96U

static ev_verify_status_t classify(bool still_pending, bool ack_error, bool other_error) {
    if (ack_error) {
        return EV_VERIFY_ERR_NO_RESPONSE;
    }
    if (still_pending) {
        return EV_VERIFY_ERR_TIMEOUT;
    }
    return other_error ? EV_VERIFY_ERR_BUS_ERROR : EV_VERIFY_OK;
}

#endif

#ifdef HAL_FDCAN_MODULE_ENABLED

ev_verify_status_t ev_verify_fdcan_peripheral(FDCAN_HandleTypeDef* hfdcan,
                                              ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hfdcan == NULL || hfdcan->Instance == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    uint32_t err = HAL_FDCAN_GetError(hfdcan);
    HAL_FDCAN_StateTypeDef state = HAL_FDCAN_GetState(hfdcan);
    if (state == HAL_FDCAN_STATE_RESET) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, err, 0, 0);
    }

    FDCAN_ProtocolStatusTypeDef ps;
    FDCAN_ErrorCountersTypeDef ec;
    (void)HAL_FDCAN_GetProtocolStatus(hfdcan, &ps);
    (void)HAL_FDCAN_GetErrorCounters(hfdcan, &ec);
    uint32_t worst = (ec.TxErrorCnt > ec.RxErrorCnt) ? ec.TxErrorCnt : ec.RxErrorCnt;
    if (state == HAL_FDCAN_STATE_ERROR || ps.BusOff != 0U || worst >= CAN_WARN_LIMIT) {
        return ev_fail(detail, EV_VERIFY_ERR_BUS_ERROR, err, CAN_WARN_LIMIT, worst);
    }
    return EV_VERIFY_OK;
}

ev_verify_status_t ev_verify_fdcan_bus(FDCAN_HandleTypeDef* hfdcan, uint16_t std_id,
                                       uint32_t timeout_ms, ev_verify_detail_t* detail) {
    if (std_id > 0x7FFU) {
        return EV_VERIFY_ERR_ARG;
    }
    ev_verify_status_t st = ev_verify_fdcan_peripheral(hfdcan, detail);
    if (st != EV_VERIFY_OK) {
        return st;
    }
    if (HAL_FDCAN_GetState(hfdcan) == HAL_FDCAN_STATE_READY && HAL_FDCAN_Start(hfdcan) != HAL_OK) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, HAL_FDCAN_GetError(hfdcan), 0, 0);
    }

    FDCAN_ProtocolStatusTypeDef ps;
    (void)HAL_FDCAN_GetProtocolStatus(hfdcan, &ps); /* reading resets LEC to "no change" */

    FDCAN_TxHeaderTypeDef header = {
        .Identifier = std_id,
        .IdType = FDCAN_STANDARD_ID,
        .TxFrameType = FDCAN_DATA_FRAME,
        .DataLength = FDCAN_DLC_BYTES_0,
        .ErrorStateIndicator = FDCAN_ESI_ACTIVE,
        .BitRateSwitch = FDCAN_BRS_OFF,
        .FDFormat = FDCAN_CLASSIC_CAN,
        .TxEventFifoControl = FDCAN_NO_TX_EVENTS,
        .MessageMarker = 0,
    };
    uint8_t no_data = 0;
    if (HAL_FDCAN_AddMessageToTxFifoQ(hfdcan, &header, &no_data) != HAL_OK) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, HAL_FDCAN_GetError(hfdcan), 0, 0);
    }
    uint32_t buffer = HAL_FDCAN_GetLatestTxFifoQRequestBuffer(hfdcan);

    uint32_t start = HAL_GetTick();
    bool pending = true;
    while (pending && (HAL_GetTick() - start) <= timeout_ms) {
        pending = HAL_FDCAN_IsTxBufferMessagePending(hfdcan, buffer) != 0U;
    }
    if (pending) {
        (void)HAL_FDCAN_AbortTxRequest(hfdcan, buffer);
    }

    (void)HAL_FDCAN_GetProtocolStatus(hfdcan, &ps);
    uint32_t lec = ps.LastErrorCode;
    st = classify(pending, lec == FDCAN_PROTOCOL_ERROR_ACK,
                  lec != FDCAN_PROTOCOL_ERROR_NONE && lec != FDCAN_PROTOCOL_ERROR_NO_CHANGE);
    return (st == EV_VERIFY_OK) ? st : ev_fail(detail, st, HAL_FDCAN_GetError(hfdcan), 0, lec);
}

#endif /* HAL_FDCAN_MODULE_ENABLED */

#ifdef HAL_CAN_MODULE_ENABLED

#define BXCAN_LEC(hcan)   (((hcan)->Instance->ESR & CAN_ESR_LEC) >> CAN_ESR_LEC_Pos)
#define BXCAN_LEC_NONE    0U
#define BXCAN_LEC_ACK     3U
#define BXCAN_LEC_UNTOUCH 7U /* hardware never writes 7, so software sets it to spot updates */

ev_verify_status_t ev_verify_can_peripheral(CAN_HandleTypeDef* hcan, ev_verify_detail_t* detail) {
    ev_detail_clear(detail);
    if (hcan == NULL || hcan->Instance == NULL) {
        return EV_VERIFY_ERR_NULL;
    }
    uint32_t err = HAL_CAN_GetError(hcan);
    HAL_CAN_StateTypeDef state = HAL_CAN_GetState(hcan);
    if (state == HAL_CAN_STATE_RESET) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, err, 0, 0);
    }
    uint32_t esr = hcan->Instance->ESR;
    uint32_t tec = (esr & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos;
    uint32_t rec = (esr & CAN_ESR_REC) >> CAN_ESR_REC_Pos;
    uint32_t worst = (tec > rec) ? tec : rec;
    if (state == HAL_CAN_STATE_ERROR || (esr & CAN_ESR_BOFF) != 0U || worst >= CAN_WARN_LIMIT) {
        return ev_fail(detail, EV_VERIFY_ERR_BUS_ERROR, err, CAN_WARN_LIMIT, worst);
    }
    return EV_VERIFY_OK;
}

ev_verify_status_t ev_verify_can_bus(CAN_HandleTypeDef* hcan, uint16_t std_id, uint32_t timeout_ms,
                                     ev_verify_detail_t* detail) {
    if (std_id > 0x7FFU) {
        return EV_VERIFY_ERR_ARG;
    }
    ev_verify_status_t st = ev_verify_can_peripheral(hcan, detail);
    if (st != EV_VERIFY_OK) {
        return st;
    }
    if (HAL_CAN_GetState(hcan) == HAL_CAN_STATE_READY && HAL_CAN_Start(hcan) != HAL_OK) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, HAL_CAN_GetError(hcan), 0, 0);
    }

    /* LEC is the only writable field of ESR. Hardware sets it to 0 on a clean transfer. */
    hcan->Instance->ESR = (BXCAN_LEC_UNTOUCH << CAN_ESR_LEC_Pos);

    CAN_TxHeaderTypeDef header = {
        .StdId = std_id,
        .IDE = CAN_ID_STD,
        .RTR = CAN_RTR_DATA,
        .DLC = 0,
        .TransmitGlobalTime = DISABLE,
    };
    uint8_t no_data = 0;
    uint32_t mailbox = 0;
    if (HAL_CAN_AddTxMessage(hcan, &header, &no_data, &mailbox) != HAL_OK) {
        return ev_fail(detail, EV_VERIFY_ERR_NOT_READY, HAL_CAN_GetError(hcan), 0, 0);
    }

    uint32_t start = HAL_GetTick();
    bool pending = true;
    while (pending && (HAL_GetTick() - start) <= timeout_ms) {
        pending = HAL_CAN_IsTxMessagePending(hcan, mailbox) != 0U;
    }
    if (pending) {
        (void)HAL_CAN_AbortTxRequest(hcan, mailbox);
    }

    /* A frame that left the mailbox with LEC still untouched was never transmitted (aborted or
     * lost arbitration with retries off), so it counts as an error too. */
    uint32_t lec = BXCAN_LEC(hcan);
    st = classify(pending, lec == BXCAN_LEC_ACK, lec != BXCAN_LEC_NONE);
    return (st == EV_VERIFY_OK) ? st : ev_fail(detail, st, HAL_CAN_GetError(hcan), 0, lec);
}

#endif /* HAL_CAN_MODULE_ENABLED */
