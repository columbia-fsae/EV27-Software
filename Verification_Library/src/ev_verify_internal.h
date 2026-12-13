/* Private helpers shared by the ev_verify_*.c files. Not part of the public API. */
#ifndef EV_VERIFY_INTERNAL_H
#define EV_VERIFY_INTERNAL_H

#include <string.h>

#include "ev_verify.h"

static inline ev_verify_status_t ev_fail(ev_verify_detail_t* detail, ev_verify_status_t status,
                                         uint32_t hal_error, uint32_t expected, uint32_t actual) {
    if (detail != NULL) {
        detail->hal_error = hal_error;
        detail->expected = expected;
        detail->actual = actual;
    }
    return status;
}

static inline void ev_detail_clear(ev_verify_detail_t* detail) {
    if (detail != NULL) {
        detail->hal_error = 0;
        detail->expected = 0;
        detail->actual = 0;
    }
}

/** Compare @p len bytes, applying @p mask to both sides if non-NULL. Returns index of the first
 * differing byte via @p bad_index (if non-NULL), true when equal. */
bool ev_bytes_match(const uint8_t* actual, const uint8_t* expected, const uint8_t* mask, size_t len,
                    size_t* bad_index);

#endif
