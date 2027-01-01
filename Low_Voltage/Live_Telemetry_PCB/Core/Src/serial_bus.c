#include "serial_bus.h"
#include "main.h"
#include "config_parser.h"
#include "telemetry_blackboard.h"

/* Unpacks the Payload of an Serial Message into its fields */
int Serial_UnpackPayload(uint8_t bus, const SerialFrame_t *frame) {
    /* Safety Check*/
    if (frame == NULL) {
        return SERIAL_ERR_NULL;
    }

    if (frame->payload_len > 0U && frame->payload == NULL) {
        return SERIAL_ERR_NULL;
    }

    /* Get signal definitions for blocks in Serial frame */
    const SerialHeaderDef_t *def = NULL;
    int config_error = Config_LookupSerialHeader(bus, frame->payload_header, &def);
    if (config_error != CFG_OK || def == NULL || def->signals == NULL || def->signal_count > 32U) {
        return SERIAL_ERR_CONFIG;
    }

    const SerialSignalDef_t *signals = def->signals;
    uint8_t count = def->signal_count;

    uint16_t offset = 0U;

    /* Iterate through each known signal in the Serial Frame */
    for (uint8_t i = 0U; i < count; i++) {
        /* MSB (bit 31) corresponds to signal index 0 */
        uint32_t bit = 1UL << (31U - i);

        if ((frame->dirty_mask & bit) == 0U) {
            continue; /* Signal not present in this packet */
        }

        uint8_t sig_len = signals[i].len;

        /* Bounds check before reading payload bytes */
        if ((uint16_t)(offset + sig_len) > frame->payload_len) {
            return SERIAL_ERR_LEN; /* Frame shorter than dirty bits promised */
        }

        /* Add parsed block to blackboard */
        Blackboard_UpdateSlot(signals[i].msg_id,
                              &frame->payload[offset],
                              sig_len,
                              signals[i].flag_change);

        /* Move to next slot */
        offset = (uint16_t)(offset + sig_len);
    }

    /* Checks that end of frame was actually reached */
    if (offset != frame->payload_len) {
        return SERIAL_ERR_LEN; /* Leftover bytes that dirty bits didn't account for */
    }

    return SERIAL_OK;
}

/* Pack the dataframe for the specified serial bus */
int Serial_PackPayload(uint8_t bus,
                       const SerialSignalDef_t *signals,
                       uint8_t signal_count,
                       uint8_t force_all,
                       uint8_t *out_payload,
                       uint16_t max_len,
                       uint32_t *out_dirty_mask,
                       uint16_t *out_payload_len)
{
    /* Safety Checks */
    if (signals == NULL || out_payload == NULL ||
        out_dirty_mask == NULL || out_payload_len == NULL) {
        return SERIAL_ERR_NULL;
    }

    if (signal_count > 32U) {
        return SERIAL_ERR_CONFIG;
    }

    /* Get Bus Flags */
    uint8_t bb_bus_flag = (bus == SERIAL_BUS_RS485) ? BB_BUS_RS485 :
                          (bus == SERIAL_BUS_RADIO) ? BB_BUS_RADIO : 0U;
    if (bb_bus_flag == 0U) {
        return SERIAL_ERR_BUS;
    }

    uint32_t dirty_mask = 0U;
    uint16_t offset = 0U;

    /* Iterate through each signal to be packed */
    for (uint8_t i = 0U; i < signal_count; i++) {
        /* Check if message has been changed */
        uint8_t is_dirty = Blackboard_CheckAndClearDirty(signals[i].msg_id, bb_bus_flag);

        /* Add data to payload */
        if (force_all || is_dirty) {
            if ((uint16_t)(offset + signals[i].len) > max_len) {
                return SERIAL_ERR_LEN;
            }

            BbSlotMeta_t meta;
            if (Blackboard_GetSlot(signals[i].msg_id,
                                   &meta,
                                   &out_payload[offset],
                                   signals[i].len) == BB_OK) {
                dirty_mask |= (1UL << (31U - i));
                offset += signals[i].len;
            }
        }
    }

    *out_dirty_mask  = dirty_mask;
    *out_payload_len = offset;

    if (dirty_mask == 0U && !force_all) {
        return SERIAL_ERR_NO_DIRTY;
    }

    return SERIAL_OK;
}