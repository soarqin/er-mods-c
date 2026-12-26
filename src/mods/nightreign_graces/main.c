/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include <MinHook.h>
#include <process/image.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlwapi.h>

#include "config.h"
#include "game.h"

#include <float.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef _MSC_VER
#include <intrin.h>
#define NG_RETURN_ADDRESS() _ReturnAddress()
#define NG_THREAD_LOCAL __declspec(thread)
#define NG_NOINLINE __declspec(noinline)
#else
#define NG_RETURN_ADDRESS() __builtin_return_address(0)
#define NG_THREAD_LOCAL _Thread_local
#define NG_NOINLINE __attribute__((noinline))
#endif

enum {
    GRACE_ENTITY_ID = 0x20,
    GRACE_LEVEL = 0x30,
    GRACE_DISABLED = 0x3e,
    CHR_MODULES = 0x190,
    CHR_DATA_MODULE = 0,
    CHR_HP = 0x138,
    GAME_MODE_STATE = 0x0c,
    GAME_MODE_LOADING = 6,
};

typedef struct {
    uint32_t entity;
    float position[3];
} recovered_grace_t;

static grace_game_t game;

/* Proximity discovery & optional auto-recovery */
static asset_handle_t *(*original_resolve)(uint8_t *, asset_handle_t *,
                                           const uint32_t *, uint64_t *);
static grace_config_t config;
static const uint8_t *previous_player;
static recovered_grace_t recovered[16];
static size_t recovered_count;

static void (*original_bind_animations)(void *, const void *);
static void (*original_set_binding)(grace_clip_t *, int16_t);
static NG_THREAD_LOCAL const void *animation_set;

static const uint8_t *local_player(void) {
    const uint8_t *manager = *game.world_chr_man;
    return manager ? *(uint8_t *const *)(manager + game.local_player_offset) : NULL;
}

static float distance_squared(const float *a, const float *b) {
    float x = a[0] - b[0];
    float y = a[1] - b[1];
    float z = a[2] - b[2];
    return x * x + y * y + z * z;
}

static void recover_in_range(uint32_t entity, const float *position,
                             const float *player_pos, float distance,
                             const uint8_t *player) {
    bool already_recovered = false;
    for (size_t i = 0; i < recovered_count;) {
        recovered_grace_t *entry = &recovered[i];
        bool same = entry->entity == entity;
        float entry_distance = same ? distance : distance_squared(entry->position, player_pos);
        if (entry_distance >= config.recover_reset_distance_sq) {
            *entry = recovered[--recovered_count];
            continue;
        }
        if (same) {
            memcpy(entry->position, position, sizeof(entry->position));
            already_recovered = true;
        }
        ++i;
    }
    if (!already_recovered && distance <= config.recover_distance_sq &&
        recovered_count < ARRAYSIZE(recovered)) {
        game.reset_character();
        game.reset_magic_charges();
        game.restore_flasks(&entity);
        recovered_grace_t *entry = &recovered[recovered_count++];
        entry->entity = entity;
        memcpy(entry->position, position, sizeof(entry->position));
        previous_player = player;
    }
}

static NG_NOINLINE void check_grace_distance(const uint8_t *player, const asset_handle_t *result,
                                             uint32_t entity, bool lit) {
    _Alignas(16) float player_pos[4];
    transform_t transform;
    game.player_position(player, player_pos);
    game.asset_transform(result, &transform);
    const float *position = transform.axes[3];
    float distance = distance_squared(position, player_pos);
    if (!(distance >= 0.0f && distance <= FLT_MAX)) {
        return;
    }

    if (!lit) {
        if (distance <= config.ignite_distance_sq) {
            // The normal discovery callback writes this request for the next grace update.
            *game.ignition_request = entity;
        }
        return;
    }
    if (recovered_count > 0 || distance <= config.recover_distance_sq) {
        recover_in_range(entity, position, player_pos, distance, player);
    }
}

static void on_grace_resolved(const uint8_t *grace, const asset_handle_t *result) {
    if (recovered_count > 0) {
        const uint8_t *player = local_player();
        if (player != previous_player) {
            recovered_count = 0;
            previous_player = player;
        }
    }

    if (!result || grace[GRACE_DISABLED]) {
        return;
    }
    bool lit = *(const int32_t *)(grace + GRACE_LEVEL) > 0;
    if (lit ? !config.auto_recover : (!game.ignition_request || *game.ignition_request)) {
        return;
    }

    uint32_t entity = *(const uint32_t *)(grace + GRACE_ENTITY_ID);
    if (!entity || entity == UINT32_MAX || !game.asset_loaded(result)) {
        return;
    }

    const uint8_t *player = local_player();
    const uint8_t *mode = *game.game_mode;
    if (!player || !mode || *(const uint32_t *)(mode + GAME_MODE_STATE) == GAME_MODE_LOADING) {
        return;
    }

    const uint8_t *modules = *(uint8_t *const *)(player + CHR_MODULES);
    const uint8_t *data = modules ? *(uint8_t *const *)(modules + CHR_DATA_MODULE) : NULL;
    if (!data || *(const int32_t *)(data + CHR_HP) <= 0) {
        return;
    }

    check_grace_distance(player, result, entity, lit);
}

static NG_NOINLINE asset_handle_t *resolve_grace_update(
    uint8_t *grace, asset_handle_t *handle,
    const uint32_t *entity_id, uint64_t *asset_id) {
    asset_handle_t *result = original_resolve(grace, handle, entity_id, asset_id);
    on_grace_resolved(grace, result);
    return result;
}

static asset_handle_t *resolve_detour(
    uint8_t *grace, asset_handle_t *handle,
    const uint32_t *entity_id, uint64_t *asset_id) {
    if (NG_RETURN_ADDRESS() == game.grace_update_return) {
        return resolve_grace_update(grace, handle, entity_id, asset_id);
    }
    return original_resolve(grace, handle, entity_id, asset_id);
}

// Binding runs on loader threads. Keep the current set local to this call,
// including when the loader recursively binds another graph.
static void bind_animations(void *graph, const void *set) {
    const void *previous = animation_set;
    animation_set = has_grace_animations(set, game.find_animation) ? set : NULL;
    original_bind_animations(graph, set);
    animation_set = previous;
}

static void set_binding(grace_clip_t *clip, int16_t binding) {
    original_set_binding(clip, grace_binding(clip, binding, animation_set, game.find_animation));
}

static grace_config_t load_config(HMODULE module) {
    wchar_t path[MAX_PATH];
    DWORD length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (length == 0 || length >= ARRAYSIZE(path) ||
        !PathRemoveFileSpecW(path) || !PathAppendW(path, L"nightreign_graces.ini")) {
        return read_grace_config(NULL);
    }
    return read_grace_config(path);
}

static bool init(HMODULE module) {
    config = load_config(module);
    size_t size = 0;
    uint8_t *base = get_module_image_base(NULL, &size);
    if (!resolve_grace_game(&game, base, size, config.auto_ignite, config.auto_recover)) {
        OutputDebugStringA("[nightreign_graces] Could not resolve the required game signatures.\n");
        return false;
    }
    if (config.auto_recover && !game.reset_character) {
        OutputDebugStringA("[nightreign_graces] Proximity recovery is unavailable.\n");
        config.auto_recover = false;
    }
    if (MH_Initialize() != MH_OK) {
        return false;
    }
    if (MH_CreateHook(game.bind_animations, (void *)bind_animations, (void **)&original_bind_animations) != MH_OK ||
        MH_CreateHook(game.set_binding, (void *)set_binding, (void **)&original_set_binding) != MH_OK ||
        (game.resolve && MH_CreateHook(game.resolve, (void *)resolve_detour, (void **)&original_resolve) != MH_OK) ||
        MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        MH_Uninitialize();
        OutputDebugStringA("[nightreign_graces] Could not install grace hooks.\n");
        return false;
    }
    return true;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    static bool initialized;
    if (reason == DLL_PROCESS_ATTACH) {
        initialized = init(module);
    } else if (reason == DLL_PROCESS_DETACH && initialized && !reserved) {
        MH_Uninitialize();
    }
    return TRUE;
}
