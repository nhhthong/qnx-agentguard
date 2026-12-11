/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Declarations shaped after QNX SDP 8.0
 * <sys/slog2.h>; values are placeholders, nothing is linked. The real header wins. */
#ifndef AG_STUB_SLOG2_H
#define AG_STUB_SLOG2_H

#include <stdint.h>

#define SLOG2_ERROR    2
#define SLOG2_WARNING  3
#define SLOG2_NOTICE   4
#define SLOG2_INFO     5
#define SLOG2_MAX_BUFFERS 4

typedef void *slog2_buffer_t;

typedef struct {
    const char *buffer_name;
    int         num_pages;
} slog2_buffer_config_t;

typedef struct {
    int                   num_buffers;
    const char           *buffer_set_name;
    uint8_t               verbosity_level;
    slog2_buffer_config_t buffer_config[SLOG2_MAX_BUFFERS];
    int                   max_retries;
} slog2_buffer_set_config_t;

int slog2_register(const slog2_buffer_set_config_t *config, slog2_buffer_t *handles, uint32_t flags);
int slog2f(slog2_buffer_t buffer, uint16_t code, uint8_t severity, const char *format, ...)
    __attribute__((format(printf, 4, 5)));

#endif
