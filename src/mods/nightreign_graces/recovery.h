/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#pragma once

#include "config.h"

#include <float.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t entity;
    float position[3];
} recovered_grace_t;

typedef struct {
    recovered_grace_t *entries;
    size_t count;
    size_t capacity;
    const uint8_t *player;
} grace_recovery_t;

static inline float distance_squared(const float *a, const float *b) {
    float x = a[0] - b[0];
    float y = a[1] - b[1];
    float z = a[2] - b[2];
    return x * x + y * y + z * z;
}

// A grace can unload before the player crosses its reset radius. Check saved
// positions even when this update has no eligible grace (position == NULL).
static inline bool enter_recovery_range(grace_recovery_t *history, const grace_config_t *config,
                                        const float *player_pos, uint32_t entity, const float *position) {
    bool recovered = false;
    for (size_t i = 0; i < history->count;) {
        recovered_grace_t *entry = &history->entries[i];
        bool same = position && entry->entity == entity;
        float distance = distance_squared(same ? position : entry->position, player_pos);
        if (distance >= config->recover_reset_distance_sq && distance <= FLT_MAX) {
            *entry = history->entries[--history->count];
            continue;
        }
        if (same) {
            if (distance <= FLT_MAX) memcpy(entry->position, position, sizeof(entry->position));
            recovered = true;
        }
        ++i;
    }
    if (!position || recovered || !(distance_squared(position, player_pos) <= config->recover_distance_sq)) {
        return false;
    }

    // Large configured ranges can overlap more than 16 graces.
    if (history->count == history->capacity) {
        if (history->capacity > SIZE_MAX / (2 * sizeof(*history->entries))) return false;
        size_t capacity = history->capacity ? history->capacity * 2 : 4;
        recovered_grace_t *entries = realloc(history->entries, capacity * sizeof(*entries));
        if (!entries) return false;
        history->entries = entries;
        history->capacity = capacity;
    }
    recovered_grace_t *entry = &history->entries[history->count++];
    entry->entity = entity;
    memcpy(entry->position, position, sizeof(entry->position));
    return true;
}
