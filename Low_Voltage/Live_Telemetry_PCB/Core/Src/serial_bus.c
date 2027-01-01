#include "serial_bus.h"
#include "main.h"
#include "config_parser.h"
#include "blackboard.h"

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
    const SerialSignalDef_t *signals = NULL;
    uint8_t sig_count = 0;

    if (Config_LookupSerialHeader(bus, frame->payload_header, &signals, &sig_count) != CFG_OK) {
        return SERIAL_ERR_RX_FAIL; /* Unknown payload header */
    }

    if (sig_count > 32U) {
        return SERIAL_ERR_LEN; /* Dirty mask only holds 32 bits */
    }

    uint16_t offset = 0U;

    /* Iterate through each known signal in the Serial Frame */
    for (uint8_t i = 0U; i < sig_count; i++) {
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