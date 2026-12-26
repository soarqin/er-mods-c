/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// hkbClipGenerator template. The game assigns binding indices when it loads
// each animation set. The animation IDs in the names are stable across patches.
typedef struct {
    uint8_t pad[0x98];
    uintptr_t animation_name;
    uint8_t unused[0x1c];
    float enforced_duration;
    float time_fraction;
    uint8_t mode;
} grace_clip_t;

_Static_assert(offsetof(grace_clip_t, animation_name) == 0x98, "clip name");
_Static_assert(offsetof(grace_clip_t, enforced_duration) == 0xbc, "clip duration");
_Static_assert(offsetof(grace_clip_t, mode) == 0xc4, "clip mode");

enum {
    CLIP_SINGLE_PLAY = 0,
    CLIP_LOOPING = 1,
    CLIP_USER_CONTROLLED = 2,
};

typedef int32_t (*find_animation_fn)(const void *set, const uint32_t *id);

// Other characters can reuse individual animation IDs. Require the player's
// discovery, rest and stand-up clips together before altering any templates.
static inline bool has_grace_animations(const void *set, find_animation_fn find) {
    static const uint32_t discovery = 68000, rest = 68011, stand = 68012;
    return set && find(set, &discovery) >= 0 && find(set, &rest) >= 0 && find(set, &stand) >= 0;
}

static inline int16_t grace_binding(grace_clip_t *clip, int16_t binding, const void *set, find_animation_fn find) {
    if (!set || binding < 0) {
        return binding;
    }
    // hkStringPtr tags owned strings in the low bit.
    const char *name = (const char *)(clip->animation_name & ~(uintptr_t)1);
    if (!name || strncmp(name, "a000_0680", 9)) {
        return binding;
    }
    static const struct {
        char name[12];
        uint32_t id;
        uint32_t standing_pose;
    } clips[] = {
        {"a000_068000", 68000, 0},
        {"a000_068010", 68010, 0}, {"a000_068011", 68011, 68012}, {"a000_068012", 68012, 0},
        {"a000_068020", 68020, 0}, {"a000_068021", 68021, 68022}, {"a000_068022", 68022, 0},
        {"a000_068040", 68040, 0}, {"a000_068041", 68041, 68042}, {"a000_068042", 68042, 0},
    };
    for (size_t i = 0; i < sizeof(clips) / sizeof(clips[0]); ++i) {
        if (strcmp(name, clips[i].name)) {
            continue;
        }
        // A missing animation may have been replaced with the idle binding.
        if (find(set, &clips[i].id) != binding) {
            return binding;
        }
        if (!clips[i].standing_pose) {
            if (clip->mode == CLIP_SINGLE_PLAY) {
                clip->enforced_duration = 0.001f;
            }
        } else if (clip->mode == CLIP_LOOPING ||
                   (clip->mode == CLIP_USER_CONTROLLED && clip->time_fraction == 1.0f)) {
            int32_t pose = find(set, &clips[i].standing_pose);
            if (pose >= 0 && pose <= INT16_MAX && pose != binding) {
                // Reuse the final frame of the stand-up clip, including its camera
                // tracks. BonfireLoop still owns transitions to seated dialogue.
                clip->mode = CLIP_USER_CONTROLLED;
                clip->time_fraction = 1.0f;
                return (int16_t)pose;
            }
        }
        break;
    }
    return binding;
}
