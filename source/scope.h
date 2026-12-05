/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef POCKET_SCOPE_H
#define POCKET_SCOPE_H

#include <stdbool.h>
#include <stdint.h>

enum { SCOPE_SIZE = 128, SCOPE_HISTORY = 4096 };

typedef struct {
    int16_t samples[SCOPE_SIZE];
    uint16_t scale;
    bool locked;
} ScopeTrace;

typedef struct {
    int16_t input[SCOPE_HISTORY];
    unsigned cursor, length, elapsed, missed;
    unsigned scale;
} ScopeState;

void scope_push(ScopeState *scope, ScopeTrace *trace, const int16_t *pcm, unsigned frames);

#endif
