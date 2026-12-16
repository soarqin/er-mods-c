/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Active hkbClipGenerator instance, Steam 2.7.2.0.
typedef struct {
    uint8_t pad[0x98];
    uintptr_t animation_name;
    uint8_t unused[0x1c];
    float enforced_duration;
    float time_fraction;
    uint8_t mode;
    uint8_t flags;
    int16_t binding;
} grace_clip_t;

_Static_assert(offsetof(grace_clip_t, animation_name) == 0x98, "clip name");
_Static_assert(offsetof(grace_clip_t, enforced_duration) == 0xbc, "clip duration");
_Static_assert(offsetof(grace_clip_t, binding) == 0xc6, "clip binding");

enum {
    CLIP_SINGLE_PLAY = 0,
    CLIP_LOOPING = 1,
    CLIP_USER_CONTROLLED = 2,
};

typedef void (*clip_activate_fn)(grace_clip_t *, void *);

static inline void activate_grace_clip(grace_clip_t *clip, void *context, clip_activate_fn activate) {
    // Runtime c0000 bindings for discovery, normal, alternate and Roundtable graces.
    // Check the name too, since other characters can reuse these indices.
    enum { FIRST_BINDING = 883 };
    static const struct {
        char name[12];
        int16_t standing_pose;
    } clips[] = {
        [883 - FIRST_BINDING] = {"a000_068000", 0},
        [886 - FIRST_BINDING] = {"a000_068010", 0}, {"a000_068011", 888}, {"a000_068012", 0},
        [889 - FIRST_BINDING] = {"a000_068020", 0}, {"a000_068021", 891}, {"a000_068022", 0},
        [897 - FIRST_BINDING] = {"a000_068040", 0}, {"a000_068041", 899}, {"a000_068042", 0},
    };
    int16_t binding = clip->binding;
    unsigned int index = (unsigned int)(binding - FIRST_BINDING);
    // hkStringPtr tags owned strings in the low bit.
    const char *name = (const char *)(clip->animation_name & ~(uintptr_t)1);
    if (index >= sizeof(clips) / sizeof(clips[0]) || !clips[index].name[0] ||
        !name || strcmp(name, clips[index].name) != 0) {
        activate(clip, context);
        return;
    }

    if (!clips[index].standing_pose) {
        // Finish discovery or entry/exit on the first tick, including native events.
        if (clip->mode == CLIP_SINGLE_PLAY) {
            clip->enforced_duration = 0.001f;
        }
    } else if (clip->mode == CLIP_LOOPING ||
               (clip->mode == CLIP_USER_CONTROLLED && clip->time_fraction == 1.0f)) {
        // The stand-up clip has the grace camera tracks. Hold its final
        // frame while BonfireLoop remains free to transition to dialogue.
        // The mode persists, so rebind it on every activation of this loop.
        clip->mode = CLIP_USER_CONTROLLED;
        clip->time_fraction = 1.0f;
        clip->binding = clips[index].standing_pose;
        activate(clip, context);
        clip->binding = binding;
        return;
    }
    activate(clip, context);
}
