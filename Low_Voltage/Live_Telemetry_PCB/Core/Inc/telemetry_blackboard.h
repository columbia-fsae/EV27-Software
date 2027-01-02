#pragma once
#include "cmsis_os.h"
#include <stdint.h>
#include <stdbool.h>

/* Sizing — easily adjust to match your STM32H5 RAM budget */
#define BB_MAX_MSGS          256
#define BB_MAX_SLOT_LEN      252   /* Fits CAN (8), Radio (100), and RS-485 (252) */
#define BB_POOL_SIZE         8192  /* Total shared payload pool in bytes */
/* Length of Dirty Bits for each outgoing bus to check on Urgent Wake */
#define BB_BITSET_BYTES      ((BB_MAX_MSGS + 7) / 8)

/* Return codes (0 = success) */
#define BB_OK                0
#define BB_ERR_NULL          1
#define BB_ERR_ID            2
#define BB_ERR_LEN           3
#define BB_ERR_INIT          4
#define BB_ERR_NO_MEM        5     /* Raised if pool runs out of space during config */
#define BB_ERR_ALREADY_CFG   6

/* Bus bitmask flags for event-driven TX wakeups */
/* This will come from the configuration file */
#define BB_BUS_NONE          (0U)
#define BB_BUS_CAN           (1U << 0)
#define BB_BUS_RS485         (1U << 1)
#define BB_BUS_RADIO         (1U << 2)

/* Event-flag bits for waking TX tasks immediately */
#define BB_EVT_CAN_URGENT    (1U << 0)
#define BB_EVT_RS485_URGENT  (1U << 1)
#define BB_EVT_RADIO_URGENT  (1U << 2)
#define BB_EVT_RS485_ACK     (1U << 3) 
#define BB_EVT_RADIO_ACK     (1U << 4) 
#define BB_EVT_RS485_TX_ACK     (1U << 5)
#define BB_EVT_RADIO_TX_ACK     (1U << 6)


/* Generic byte-array bitmask (supports up to BB_MAX_MSGS) */
typedef struct {
    uint8_t bits[BB_BITSET_BYTES];
} BbBitmask_t;

/* Set specific bit in bit mask to 1 */
static inline void BB_MaskSet(BbBitmask_t *m, uint16_t id) {
    if (id < BB_MAX_MSGS) m->bits[id >> 3] |= (uint8_t)(1U << (id & 7));
}
/* Set specific bit in bit mask to 0 */
static inline void BB_MaskClear(BbBitmask_t *m, uint16_t id) {
    if (id < BB_MAX_MSGS) m->bits[id >> 3] &= (uint8_t)~(1U << (id & 7));
}
/* Get Value of Bit in Bitmask */
static inline bool BB_MaskGet(const BbBitmask_t *m, uint16_t id) {
    return (id < BB_MAX_MSGS) && ((m->bits[id >> 3] & (uint8_t)(1U << (id & 7))) != 0);
}
/* Reset all to 0 */
static inline void BB_MaskClearAll(BbBitmask_t *m) {
    for (uint16_t i = 0; i < BB_BITSET_BYTES; i++) m->bits[i] = 0;
}

/* Metadata stored per slot (no inline data array, no TX timers) */
/* This structure acts as the "key" for each entry */
typedef struct {
    uint32_t raw_id;
    uint16_t pool_offset;   /* Start index inside bb_data_pool[] */
    uint16_t len;           /* Fixed length set once at config time */
    uint32_t last_rx_ms;    /* Arrival timestamp */
    uint8_t  valid;         /* 0 until written at least once */
    uint8_t  configured;    /* 1 once Blackboard_ConfigureSlot() succeeds */
} BbSlotMeta_t;

/* Initializes mutex, event flags, clears metadata and pool cursor */
int Blackboard_Init(void);

/* Allocates `max_len` bytes in the shared pool for `msg_id` at runtime.
 * Returns BB_ERR_NO_MEM if BB_POOL_SIZE is exhausted. */
int Blackboard_ConfigureSlot(uint16_t msg_id, uint32_t raw_id, uint16_t len);

/* Updates a configured slot's payload and timestamp.
 * Pass `flag_change` (BB_BUS_* mask) to wake the corresponding TX task(s) immediately. */
int Blackboard_UpdateSlot(uint16_t msg_id,
                          const uint8_t *data,
                          uint16_t len,
                          uint8_t flag_change);

/* Thread-safe copy of a slot's metadata + payload into caller's buffer.
 * `out_data` may be NULL if caller only wants metadata (`out_meta`). */
int Blackboard_GetSlot(uint16_t msg_id,
                       BbSlotMeta_t *out_meta,
                       uint8_t *out_data,
                       uint16_t out_buf_size);

/* Atomically copies and clears the dirty bitmask for a specific TX bus (BB_BUS_*) */
int Blackboard_PopDirtyMask(uint8_t bus_flag, BbBitmask_t *out_mask);

/* Exposes the event-flag handle so TX tasks can block on osEventFlagsWait() */
osEventFlagsId_t Blackboard_GetEventFlags(void);

uint8_t Blackboard_CheckAndClearDirty(uint16_t msg_id, uint8_t bus_flag);

/* Returns 1 if ANY of the given msg_ids have their dirty bit set for bus_flag.
 * Non-destructive; acquires bb_mutex only once. */
uint8_t Blackboard_AnyDirty(const uint16_t *msg_ids,
                            uint8_t count,
                            uint8_t bus_flag);