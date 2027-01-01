#pragma once
#include <stdint.h>

typedef struct {
    uint32_t id;        // CAN message ID (11-bit standard)
    uint8_t  bus;       // 1 = CAN1, 2 = CAN2
    uint8_t  dlc;       // Number of data bytes (0 to 8)
    uint8_t  data[8];   // The actual payload bytes
} CanFrame_t;