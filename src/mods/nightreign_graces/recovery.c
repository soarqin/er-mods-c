/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "nightreign_graces.h"

#include <string.h>

static void (*reset_character)(void);
static void (*reset_magic_charges)(void);
static void (*restore_flasks)(const uint32_t *bonfire_entity_id);
static uint8_t **world_chr_man;

bool ng_recovery_init(void) {
    // CSEventWorldAreaTimeCtrl applies the three recovery flags independently of reset_world.
    uint8_t *recovery = ng_scan("80 BB C5 00 00 00 00 74 05 E8 ?? ?? ?? ?? "
                                "80 BB C6 00 00 00 00 74 05 E8 ?? ?? ?? ?? "
                                "80 BB C7 00 00 00 00 74 0C 48 8D 8B C0 00 00 00 E8 ?? ?? ?? ??");
    if (!recovery) {
        return false;
    }

    uint8_t *character = ng_rel32_target(recovery + 10);
    if (memcmp(character, "\x48\x83\xec\x28\x48\x8b\x05", 7) != 0) {
        return false;
    }
    world_chr_man = ng_rel32_target(character + 7);
    reset_character = (void (*)(void))character;
    reset_magic_charges = (void (*)(void))ng_rel32_target(recovery + 24);
    restore_flasks = (void (*)(const uint32_t *))ng_rel32_target(recovery + 45);
    return true;
}

bool ng_recover(uint32_t bonfire_entity_id) {
    if (bonfire_entity_id == 0 || bonfire_entity_id == UINT32_MAX ||
        !world_chr_man || !*world_chr_man || !*(void **)(*world_chr_man + 0x1e508)) {
        return false;
    }

    reset_character();
    reset_magic_charges();
    restore_flasks(&bonfire_entity_id);
    return true;
}
