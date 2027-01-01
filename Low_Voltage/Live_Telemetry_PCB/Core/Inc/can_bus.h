#pragma once
#include "can_types.h"
#include <stdbool.h>

#define CAN_BUS_OK              0
#define CAN_BUS_ERR_NULL        1
#define CAN_BUS_ERR_DLC         2
#define CAN_BUS_ERR_ID          3
#define CAN_BUS_ERR_INVALID_BUS 4
#define CAN_BUS_ERR_TX_FAILED   5
#define CAN_BUS_ERR_FILTER      6
#define CAN_BUS_ERR_NOTIFY      7
#define CAN_BUS_ERR_START       8
#define CAN_BUS_ERR_TX_FULL     9

// Configures pass-all filters, starts FDCAN1 & FDCAN2, and enables RX interrupts
// Returns 0 (CAN_BUS_OK) on success, or a positive CAN_BUS_ERR_* code on failure
int CAN_Bus_Init(void);

// Sends a single Classic CAN Standard-ID frame on bus 1 (FDCAN1) or bus 2 (FDCAN2)
// Returns 0 (CAN_BUS_OK) on success, or a positive CAN_BUS_ERR_* code on failure
int CAN_Bus_Send(const CanFrame_t *frame);

