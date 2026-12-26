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
    if (!set) return false;
    int32_t touch = find(set, &discovery);
    int32_t loop = find(set, &rest);
    int32_t end = find(set, &stand);
    return touch >= 0 && touch <= INT16_MAX && loop >= 0 && loop <= INT16_MAX &&
           end >= 0 && end <= INT16_MAX && touch != loop && touch != end && loop != end;
}

static inline int16_t grace_binding(grace_clip_t *clip, int16_t binding, const void *set, find_animation_fn find) {
    if (!set || binding < 0) {
        return binding;
    }
    // hkStringPtr tags owned strings in the low bit.
    const char *name = (const char *)(clip->animation_name & ~(uintptr_t)1);
    if (!name || strncmp(name, "a000_0680", 9) || !name[9] || !name[10] || name[11]) {
        return binding;
    }

    // Discovery (00), then start, loop and end of the three rest sequences.
    char group = name[9], phase = name[10];
    if (group == '0') {
        if (phase != '0') return binding;
    } else if ((group != '1' && group != '2' && group != '4') || phase < '0' || phase > '2') {
        return binding;
    }
    uint32_t id = 68000 + (group - '0') * 10 + (phase - '0');
    // A missing animation may have been replaced with the idle binding.
    if (find(set, &id) != binding) return binding;
    if (phase != '1') {
        if (clip->mode == CLIP_SINGLE_PLAY) clip->enforced_duration = 0.001f;
        return binding;
    }

    // Rebinding a previously modified loop must look up the pose in the new set.
    if (clip->mode != CLIP_LOOPING &&
        !(clip->mode == CLIP_USER_CONTROLLED && clip->time_fraction == 1.0f)) return binding;
    uint32_t stand = id + 1;
    int32_t pose = find(set, &stand);
    if (pose < 0 || pose > INT16_MAX || pose == binding) return binding;

    // Hold the last stand-up frame, including its camera tracks.
    clip->mode = CLIP_USER_CONTROLLED;
    clip->time_fraction = 1.0f;
    return (int16_t)pose;
}
