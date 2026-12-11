/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "nightreign_graces.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#ifdef _MSC_VER
#include <intrin.h>
#define NG_RETURN_ADDRESS() _ReturnAddress()
#else
#define NG_RETURN_ADDRESS() __builtin_return_address(0)
#endif

enum {
    GRACE_ENTITY_ID = 0x20,
    GRACE_LEVEL = 0x30,
    GRACE_DISABLED = 0x3e,
    ASSET_LOADED_COMPONENT = 0x1d0,
    LOCAL_PLAYER = 0x1e508,
    CHR_MODULES = 0x190,
    CHR_DATA_MODULE = 0,
    CHR_HP = 0x138,
    ENTER_DISTANCE_SQ = 25,
    EXIT_DISTANCE_SQ = 49,
};

typedef struct {
    uint8_t *assets[2];
} asset_handle_t;

typedef struct {
    _Alignas(16) float axes[4][4];
} transform_t;

typedef struct {
    uint32_t entity;
    float position[3];
} recovered_grace_t;

static asset_handle_t *(*original_resolve)(uint8_t *, asset_handle_t *,
                                           const uint32_t *, uint64_t *);
static float *(*player_position)(const uint8_t *, float *);
static transform_t *(*asset_transform)(const asset_handle_t *, transform_t *);
static uint8_t **world_chr_man;
static uint8_t **game_mode;
static uint32_t *ignition_request;
static const void *grace_update_return;
static bool proximity_recovery;
static const uint8_t *previous_player;
static recovered_grace_t recovered[16];

static float distance_squared(const float *a, const float *b) {
    float x = a[0] - b[0];
    float y = a[1] - b[1];
    float z = a[2] - b[2];
    return x * x + y * y + z * z;
}

static void recover_in_range(uint32_t entity, const float *position,
                             const float *player_pos, float distance) {
    recovered_grace_t *available = NULL;
    for (size_t i = 0; i < sizeof(recovered) / sizeof(recovered[0]); ++i) {
        recovered_grace_t *entry = &recovered[i];
        if (entry->entity) {
            float distance_to_entry = entry->entity == entity
                ? distance : distance_squared(entry->position, player_pos);
            if (distance_to_entry >= EXIT_DISTANCE_SQ) {
                entry->entity = 0;
            } else if (entry->entity == entity) {
                memcpy(entry->position, position, sizeof(entry->position));
                return;
            }
        }
        if (entry->entity == 0 && !available) {
            available = entry;
        }
    }
    if (available && distance <= ENTER_DISTANCE_SQ && ng_recover(entity)) {
        available->entity = entity;
        memcpy(available->position, position, sizeof(available->position));
    }
}

static asset_handle_t *resolve_detour(uint8_t *grace, asset_handle_t *handle,
                                      const uint32_t *entity_id, uint64_t *asset_id) {
    const void *caller = NG_RETURN_ADDRESS();
    asset_handle_t *result = original_resolve(grace, handle, entity_id, asset_id);
    if (caller != grace_update_return) {
        return result;
    }

    const uint8_t *manager = *world_chr_man;
    const uint8_t *player = manager ? *(uint8_t *const *)(manager + LOCAL_PLAYER) : NULL;
    if (player != previous_player) {
        memset(recovered, 0, sizeof(recovered));
        previous_player = player;
    }
    const uint8_t *mode = *game_mode;
    if (!player || !mode || *(const uint32_t *)(mode + 0xc) == 6) {
        return result;
    }

    uint32_t entity = *(const uint32_t *)(grace + GRACE_ENTITY_ID);
    bool lit = *(const int32_t *)(grace + GRACE_LEVEL) > 0;
    const uint8_t *asset = result->assets[1] ? result->assets[1] : result->assets[0];
    if (!entity || entity == UINT32_MAX || (lit && !proximity_recovery) ||
        grace[GRACE_DISABLED] || !asset || !*(void *const *)(asset + ASSET_LOADED_COMPONENT)) {
        return result;
    }

    const uint8_t *modules = *(uint8_t *const *)(player + CHR_MODULES);
    const uint8_t *data = modules ? *(uint8_t *const *)(modules + CHR_DATA_MODULE) : NULL;
    if (!data || *(const int32_t *)(data + CHR_HP) <= 0) {
        return result;
    }

    _Alignas(16) float player_pos[4];
    transform_t transform;
    player_position(player, player_pos);
    asset_transform(result, &transform);
    const float *position = transform.axes[3];
    float distance = distance_squared(position, player_pos);
    if (!isfinite(distance)) {
        return result;
    }

    if (!lit && distance <= ENTER_DISTANCE_SQ && !*ignition_request) {
        // The normal discovery callback writes this request for the next grace update.
        *ignition_request = entity;
    }
    if (lit && proximity_recovery) {
        recover_in_range(entity, position, player_pos, distance);
    }
    return result;
}

bool ng_proximity_install(bool auto_recover) {
    // Limit the shared asset resolver hook to the per-frame bonfire condition check.
    uint8_t *update = ng_scan("4C 8D 4B 28 40 88 7B 3C 4C 8D 43 20 48 8B CB "
                              "48 8D 54 24 30 40 32 F6 E8 ?? ?? ?? ?? 48 39 7C 24 30");
    uint8_t *position = ng_scan("48 89 5C 24 18 57 48 83 EC 40 48 8B 05 ?? ?? ?? ?? "
                                "48 33 C4 48 89 44 24 30 48 8B D9 48 8B FA 48 8B 49 58 "
                                "E8 F8 5F FD FF 48 8B 8B 90 01 00 00");
    uint8_t *transform = ng_scan("40 53 48 83 EC 60 0F 28 05 ?? ?? ?? ?? 48 8B DA "
                                 "0F 28 0D ?? ?? ?? ?? 48 8B 41 08 0F 29 02");
    uint8_t *ignite = ng_scan("8B 01 89 05 ?? ?? ?? ?? C3 ?? ?? ?? ?? ?? ?? ?? "
                              "8B 01 F3 0F 11 0D ?? ?? ?? ?? 89 05");
    uint8_t *world = ng_scan("48 8B 05 ?? ?? ?? ?? 48 8B 88 08 E5 01 00 48 85 C9 74 08 "
                             "8B 53 48 E8 ?? ?? ?? ?? 48 8D 8C 24 80 00 00 00");
    uint8_t *mode = ng_scan("48 8B 05 ?? ?? ?? ?? 40 B5 01 48 85 C0 75 2E "
                            "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8B C8 4C 8D 05");
    if (!update || !position || !transform || !ignite || !world || !mode) {
        return false;
    }

    player_position = (float *(*)(const uint8_t *, float *))position;
    asset_transform = (transform_t *(*)(const asset_handle_t *, transform_t *))transform;
    world_chr_man = ng_rel32_target(world + 3);
    game_mode = ng_rel32_target(mode + 3);
    ignition_request = ng_rel32_target(ignite + 4);
    grace_update_return = update + 28;
    proximity_recovery = auto_recover;
    return ng_hook(ng_rel32_target(update + 24), (void *)resolve_detour,
                   (void **)&original_resolve);
}
