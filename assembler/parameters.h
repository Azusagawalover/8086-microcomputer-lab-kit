#ifndef ASMKIT_PARAMETERS_H
#define ASMKIT_PARAMETERS_H

#include <stddef.h>

/* S03 exposes 1..3555 ms. S06/S07 expose 1..5999 seconds and a pause key 0..F. */
#define PARAMS_PIT_PRESET 2
#define PARAMS_DOWN_PRESET 5
#define PARAMS_UP_PRESET 6
#define PARAMS_MAX_INTERVAL_MS 3555U
#define PARAMS_MAX_SECONDS 5999U

/*
 * Timing anchors are read from the current texts, not from the original presets.
 * Every applicable non-null output is set on success. Inapplicable timing
 * fields return 0 seconds, -1 pause key, or 0 ms. An error changes no output.
 * Return NULL on success or a static UTF-8 error message.
 */
const char *params_read(int preset, const char *data, const char *init,
                        const char *main, unsigned *seconds, int *pause_key,
                        unsigned *interval_ms);

/*
 * cap includes the terminator and applies to each mutable buffer. Buffers must
 * be separate. Only affected buffers need to be present. Non-applicable
 * parameters and buffers are ignored. An error changes no buffer.
 * Return NULL on success or a static UTF-8 error message.
 */
const char *params_apply(int preset, unsigned seconds, int pause_key,
                         unsigned interval_ms, char *data, char *init,
                         char *main, size_t cap);

#endif
