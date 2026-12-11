/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "nightreign_graces.h"

#include <string.h>

typedef void (*clip_update_t)(uint8_t *clip, void *context, float delta_time);

static clip_update_t original_clip_update;

static bool is_grace_transition(const char *animation) {
    // Basic sit/stand pairs for normal, alternate, and Roundtable graces.
    // Other clips still run at normal speed, including Melina and special menu actions.
    return strcmp(animation, "a000_068010") == 0 ||
           strcmp(animation, "a000_068012") == 0 ||
           strcmp(animation, "a000_068020") == 0 ||
           strcmp(animation, "a000_068022") == 0 ||
           strcmp(animation, "a000_068040") == 0 ||
           strcmp(animation, "a000_068042") == 0;
}

static void update_clip(uint8_t *clip, void *context, float delta_time) {
    // Havok stores the animation name as an hkStringPtr with an ownership bit.
    const char *animation = (const char *)(*(uintptr_t *)(clip + 0x98) & ~(uintptr_t)1);
    if (animation && is_grace_transition(animation) && delta_time > 0.0f) {
        // Finish the clip through Havok so its events and the native reset still run.
        delta_time = 4.0f;
    }
    original_clip_update(clip, context, delta_time);
}

bool ng_rest_install(void) {
    // hkbClipGenerator::update(hkbContext const&, float).
    void *update = ng_scan("48 8B C4 48 89 58 10 57 48 81 EC B0 00 00 00 "
                           "48 8B D9 0F 29 78 D8 48 8B 89 D8 00 00 00 0F 28 FA 48 8B FA");
    return update && ng_hook(update, update_clip, (void **)&original_clip_update);
}
