#include "config_parser.h"
#include <stddef.h>

#define CFG_ERR_NOT_FOUND  1

/* These are just stubs so I can run build */

int Config_LookupCanId(uint8_t bus,
                       uint32_t can_id,
                       const CanSignalDef_t **out_def)
{
    (void)bus;
    (void)can_id;
    if (out_def != NULL) {
        *out_def = NULL;
    }
    return CFG_ERR_NOT_FOUND;
}

int Config_LookupSerialHeader(uint8_t bus,
                              uint8_t payload_header,
                              const SerialHeaderDef_t **out_def)
{
    (void)bus;
    (void)payload_header;
    if (out_def != NULL) {
        *out_def = NULL;
    }
    return CFG_ERR_NOT_FOUND;
}

int Config_GetCanTxTable(const CanTxDef_t **out_table, uint16_t *out_count)
{
    if (out_table != NULL) {
        *out_table = NULL;
    }
    if (out_count != NULL) {
        *out_count = 0U;
    }
    return CFG_OK;
}

int Config_GetSerialTxTable(uint8_t bus,
                            const SerialHeaderDef_t **out_table,
                            uint16_t *out_count)
{
    (void)bus;
    if (out_table != NULL) {
        *out_table = NULL;
    }
    if (out_count != NULL) {
        *out_count = 0U;
    }
    return CFG_OK;
}