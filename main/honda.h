#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
    char line[64], last[64];
    size_t used;
    bool invalid, ready, echo, compact, cr_only, headers;
} honda_session_t;

bool honda_feed(honda_session_t *s, int fd, const uint8_t *data, size_t len);
