#include "telemetry_blackboard.h"
#include <string.h>

/* The following are all static so that no other file
 can directly read or write the pool or metadata without 
 going through the mutex-protected functions. This is 
 to prevent timing errors. */
static BbSlotMeta_t bb_slots[BB_MAX_MSGS];
static uint8_t      bb_data_pool[BB_POOL_SIZE];
static uint16_t     bb_pool_used = 0;

static BbBitmask_t  dirty_can;
static BbBitmask_t  dirty_rs485;
static BbBitmask_t  dirty_radio;

/* Mutex for the Blackboard */
static osMutexId_t      bb_mutex = NULL;
/* 32-bit signaling register used to wake up sleeping TX tasks the 
instant an urgent message arrives. Like a doorbell. */
static osEventFlagsId_t bb_events = NULL;

/* Add Comment here*/
int Blackboard_Init(void) {
    /* Resets Blackboard */
    memset(bb_slots, 0, sizeof(bb_slots));
    memset(bb_data_pool, 0, sizeof(bb_data_pool));
    bb_pool_used = 0;

    /* Clears the Dirty Bitmasks */
    BB_MaskClearAll(&dirty_can);
    BB_MaskClearAll(&dirty_rs485);
    BB_MaskClearAll(&dirty_radio);

    /* Creates Mutexes */
    bb_mutex = osMutexNew(NULL);
    bb_events = osEventFlagsNew(NULL);
    if (bb_mutex == NULL || bb_events == NULL) {
        return BB_ERR_INIT;
    }

    return BB_OK;
}

/* Used by runtime config parser carve out the exact number of bytes 
 each message needs without calling Malloc() which could lead to issues. */
int Blackboard_ConfigureSlot(uint16_t msg_id, uint32_t raw_id, uint16_t len) {
    /* Check for valid lengths and that allocated memory isn't maxed out*/
    if (msg_id >= BB_MAX_MSGS) {
        return BB_ERR_ID;
    }
    if (len == 0 || len > BB_MAX_SLOT_LEN) {
        return BB_ERR_LEN;
    }
    if (bb_mutex == NULL) {
        return BB_ERR_INIT;
    }

    /* Acquire Mutex for Blackboard */
    osMutexAcquire(bb_mutex, osWaitForever);

    BbSlotMeta_t *slot = &bb_slots[msg_id];

    /* Enforce write-once configuration per slot */
    if (slot->configured) {
        osMutexRelease(bb_mutex);
        return BB_ERR_ALREADY_CFG;
    }

    /* If configuring for the first time, carve out space from the static pool */
    if ((uint32_t)bb_pool_used + len > BB_POOL_SIZE) {
        osMutexRelease(bb_mutex);
        return BB_ERR_NO_MEM;
    }

    slot->raw_id      = raw_id;
    slot->pool_offset = bb_pool_used;
    slot->len         = len;
    slot->last_rx_ms  = 0;
    slot->valid       = 0;
    slot->configured  = 1;
    bb_pool_used     += len;

    osMutexRelease(bb_mutex);
    return BB_OK;
}

/* Writes to the blackboard, updating saved value, timestamp etc. 
   Used by receive functions  */
int Blackboard_UpdateSlot(uint16_t msg_id /* Relative to Blackboard*/,
                          const uint8_t *data,
                          uint16_t len,
                          uint8_t flag_change) {
    /* Safety Checks */
    if (data == NULL) {
        return BB_ERR_NULL;
    }
    if (msg_id >= BB_MAX_MSGS) {
        return BB_ERR_ID;
    }
    if (bb_mutex == NULL) {
        return BB_ERR_INIT;
    }

    /* Briefly acquire mutex to update slot value and metadata */
    osMutexAcquire(bb_mutex, osWaitForever);

    /* Validate slot configuration */
    BbSlotMeta_t *slot = &bb_slots[msg_id];
    if (!slot->configured) {
        osMutexRelease(bb_mutex);
        return BB_ERR_INIT;
    }
    if (len != slot->len) {
        osMutexRelease(bb_mutex);
        return BB_ERR_LEN;
    }

    /* Check for payload change only if this update can trigger bus events */
    bool changed = false;
    if (flag_change != BB_BUS_NONE) {
        changed = (!slot->valid) ||
            (memcmp(&bb_data_pool[slot->pool_offset], data, len) != 0);
    }

    /* Copy payload and refresh metadata */
    memcpy(&bb_data_pool[slot->pool_offset], data, len);
    slot->last_rx_ms = osKernelGetTickCount();
    slot->valid      = 1; /* Indicates it has been written to at least once */

    /* Mark dirty bitmasks and collect wakeup flags */
    uint32_t evt_to_set = 0;
    if (changed) {
        if (flag_change & BB_BUS_CAN) {
            BB_MaskSet(&dirty_can, msg_id);
            evt_to_set |= BB_EVT_CAN_URGENT;
        }
        if (flag_change & BB_BUS_RS485) {
            BB_MaskSet(&dirty_rs485, msg_id);
            evt_to_set |= BB_EVT_RS485_URGENT;
        }
        if (flag_change & BB_BUS_RADIO) {
            BB_MaskSet(&dirty_radio, msg_id);
            evt_to_set |= BB_EVT_RADIO_URGENT;
        }
    }

    /* Release mutex before waking TX tasks */
    osMutexRelease(bb_mutex);

    /* Signal TX tasks to send immediately */
    if (evt_to_set != 0 && bb_events != NULL) {
        osEventFlagsSet(bb_events, evt_to_set);
    }

    return BB_OK;
}

/* Reads from blackboard */
int Blackboard_GetSlot(uint16_t msg_id,
                       BbSlotMeta_t *out_meta,
                       uint8_t *out_data,
                       uint16_t out_buf_size) {
    /* Safety checks */
    if (out_meta == NULL || out_data == NULL) {
        return BB_ERR_NULL;
    }
    if (msg_id >= BB_MAX_MSGS) {
        return BB_ERR_ID;
    }
    if (bb_mutex == NULL) {
        return BB_ERR_INIT;
    }

    /* Briefly acquire mutex to take a consistent snapshot */
    osMutexAcquire(bb_mutex, osWaitForever);

    BbSlotMeta_t *slot = &bb_slots[msg_id];
    if (!slot->configured) {
        osMutexRelease(bb_mutex);
        return BB_ERR_INIT;
    }
    if (out_buf_size < slot->len) {
        osMutexRelease(bb_mutex);
        return BB_ERR_LEN;
    }

    /* Copy metadata and payload */
    *out_meta = *slot;
    memcpy(out_data, &bb_data_pool[slot->pool_offset], slot->len);

    /* Release Mutex */
    osMutexRelease(bb_mutex);
    return BB_OK;
}

/* Read-and-clear (atomic swap) operation for a dirty mask */
int Blackboard_PopDirtyMask(uint8_t bus_flag, BbBitmask_t *out_mask) {
    /* Safety checks */
    if (out_mask == NULL) {
        return BB_ERR_NULL;
    }
    if (bb_mutex == NULL) {
        return BB_ERR_INIT;
    }

    /* Select which bus's dirty mask to pop */
    BbBitmask_t *target = NULL;
    switch (bus_flag) {
        case BB_BUS_CAN:   target = &dirty_can;   break;
        case BB_BUS_RS485: target = &dirty_rs485; break;
        case BB_BUS_RADIO: target = &dirty_radio; break;
        default:           return BB_ERR_ID;
    }

    /* Copy and clear atomically under the mutex */
    osMutexAcquire(bb_mutex, osWaitForever);
    *out_mask = *target;
    memset(target, 0, sizeof(BbBitmask_t));
    osMutexRelease(bb_mutex);

    return BB_OK;
}

osEventFlagsId_t Blackboard_GetEventFlags(void) {
    return bb_events;
}

/* Atomically reads and clears the dirty bit for a single message + bus.
 * Returns 1 if it was dirty (and cleared), 0 otherwise. */
uint8_t Blackboard_CheckAndClearDirty(uint16_t msg_id, uint8_t bus_flag) {
    if (msg_id >= BB_MAX_MSGS || bb_mutex == NULL) {
        return 0U;
    }

    BbBitmask_t *target = NULL;
    switch (bus_flag) {
        case BB_BUS_CAN:   target = &dirty_can;   break;
        case BB_BUS_RS485: target = &dirty_rs485; break;
        case BB_BUS_RADIO: target = &dirty_radio; break;
        default:           return 0U;
    }

    uint8_t is_dirty = 0U;

    osMutexAcquire(bb_mutex, osWaitForever);
    if (BB_MaskGet(target, msg_id)) {
        is_dirty = 1U;
        BB_MaskClear(target, msg_id);
    }
    osMutexRelease(bb_mutex);

    return is_dirty;
}

uint8_t Blackboard_AnyDirty(const uint16_t *msg_ids,
                            uint8_t count,
                            uint8_t bus_flag)
{
    if (msg_ids == NULL || count == 0U || bb_mutex == NULL) {
        return 0U;
    }

    BbBitmask_t *target = NULL;
    switch (bus_flag) {
        case BB_BUS_CAN:   target = &dirty_can;   break;
        case BB_BUS_RS485: target = &dirty_rs485; break;
        case BB_BUS_RADIO: target = &dirty_radio; break;
        default:           return 0U;
    }

    uint8_t found = 0U;

    osMutexAcquire(bb_mutex, osWaitForever);
    for (uint8_t i = 0U; i < count; i++) {
        if (BB_MaskGet(target, msg_ids[i])) {
            found = 1U;
            break;
        }
    }
    osMutexRelease(bb_mutex);

    return found;
}