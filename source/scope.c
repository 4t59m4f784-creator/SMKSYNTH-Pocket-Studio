/* SPDX-License-Identifier: GPL-3.0-only */
#include "scope.h"
#include <stdlib.h>
#include <string.h>

enum {
    ANALYSIS_STRIDE = 4, MATCH_POINTS = 64, MATCH_STRIDE = 8,
    MIN_LAG = 5, MAX_LAG = 320, REFRESH = 1536, FALLBACK_SPAN = 960,
    MIN_LEVEL = 40, MIN_SCALE = 650, HOLD_FRAMES = 3
};

static int sample(const ScopeState *scope, unsigned age)
{
    return scope->input[(scope->cursor - 1u - age) & (SCOPE_HISTORY - 1u)];
}

static unsigned difference(const ScopeState *scope, const int16_t *reference, unsigned lag)
{
    unsigned error = 0;
    for (unsigned i = 0; i < MATCH_POINTS; ++i)
        error += abs(reference[i] - sample(scope, i * MATCH_STRIDE + lag));
    return error;
}

static unsigned period(const ScopeState *scope, const int16_t *reference, unsigned level)
{
    if (scope->length < MAX_LAG * ANALYSIS_STRIDE + MATCH_POINTS * MATCH_STRIDE + 8u)
        return 0;

    uint16_t refined[MAX_LAG + 1] = {0};
    unsigned minima[MAX_LAG + 1];
    unsigned best = level;
    unsigned older = difference(scope, reference, (MIN_LAG - 1u) * ANALYSIS_STRIDE);
    unsigned previous = difference(scope, reference, MIN_LAG * ANALYSIS_STRIDE);
    for (unsigned lag = MIN_LAG; lag <= MAX_LAG; ++lag) {
        unsigned next = difference(scope, reference, (lag + 1u) * ANALYSIS_STRIDE);
        if (previous < older && previous <= next) {
            unsigned coarse = lag * ANALYSIS_STRIDE;
            unsigned smallest = previous;
            refined[lag] = coarse;
            for (unsigned candidate = coarse - 3; candidate <= coarse + 3; ++candidate) {
                if (candidate == coarse) continue;
                unsigned error = difference(scope, reference, candidate);
                if (error < smallest) {
                    smallest = error;
                    refined[lag] = candidate;
                }
            }
            minima[lag] = smallest;
            if (smallest < best) best = smallest;
        }
        older = previous;
        previous = next;
    }
    /* On a periodic wave, multiples can also be good matches. Use the
       shortest convincing local minimum to keep the display at two cycles. */
    unsigned cutoff = best + level / 12u;
    if (cutoff > level / 3u) cutoff = level / 3u;
    for (unsigned lag = MIN_LAG; lag <= MAX_LAG; ++lag)
        if (refined[lag] && minima[lag] <= cutoff) return refined[lag];
    return 0;
}

static unsigned trigger(const ScopeState *scope, unsigned span, unsigned cycle, int center)
{
    unsigned start = 0;
    int strongest = 0;
    for (unsigned age = span; age < span + cycle; ++age) {
        int before = sample(scope, age + 1);
        int after = sample(scope, age);
        if (before >= center || after < center) continue;
        int slope = sample(scope, age - 2) - sample(scope, age + 2);
        if (slope > strongest) {
            strongest = slope;
            start = age * 256u + (unsigned)(after - center) * 256u / (unsigned)(after - before);
        }
    }
    return start;
}

static void capture(ScopeState *scope, ScopeTrace *trace)
{
    int16_t reference[MATCH_POINTS];
    int sum = 0;
    for (unsigned i = 0; i < MATCH_POINTS; ++i) {
        reference[i] = sample(scope, i * MATCH_STRIDE);
        sum += reference[i];
    }
    int center = sum / MATCH_POINTS;
    unsigned level = 0;
    for (unsigned i = 0; i < MATCH_POINTS; ++i) level += abs(reference[i] - center);
    if (level < MATCH_POINTS * MIN_LEVEL) {
        memset(trace, 0, sizeof *trace);
        scope->scale = scope->missed = 0;
        return;
    }

    unsigned cycle = period(scope, reference, level);
    unsigned span = cycle ? 2u * cycle : FALLBACK_SPAN;
    unsigned start = cycle && scope->length > span + cycle + 2
        ? trigger(scope, span, cycle, center) : 0;
    bool locked = start != 0;
    if (!locked && trace->locked && scope->missed++ < HOLD_FRAMES) return;
    if (locked) scope->missed = 0;
    else {
        span = FALLBACK_SPAN;
        start = span * 256u;
    }

    /* Interpolate screen points from the original PCM instead of drawing
       the subsampled pitch analysis data. */
    unsigned peak = MIN_SCALE;
    for (unsigned i = 0; i < SCOPE_SIZE; ++i) {
        unsigned position = start - i * span * 256u / (SCOPE_SIZE - 1u);
        unsigned age = position >> 8;
        int fraction = position & 255u;
        int value = sample(scope, age);
        value += (sample(scope, age + 1u) - value) * fraction / 256;
        trace->samples[i] = (int16_t)value;
        unsigned magnitude = abs(value);
        if (magnitude > peak) peak = magnitude;
    }
    /* Open the vertical range immediately on loud hits, then release slowly. */
    if (peak >= scope->scale) scope->scale = peak;
    else scope->scale -= (scope->scale - peak + 15u) / 16u;
    trace->scale = scope->scale;
    trace->locked = locked;
}

void scope_push(ScopeState *scope, ScopeTrace *trace, const int16_t *pcm, unsigned frames)
{
    for (unsigned i = 0; i < frames; ++i) {
        scope->input[scope->cursor] = (int16_t)(((int)pcm[2*i] + pcm[2*i+1]) / 2);
        scope->cursor = (scope->cursor + 1u) & (SCOPE_HISTORY - 1u);
        if (scope->length < SCOPE_HISTORY) scope->length++;
        if (++scope->elapsed == REFRESH) {
            scope->elapsed = 0;
            capture(scope, trace);
        }
    }
}
