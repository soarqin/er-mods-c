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
#include "recovery.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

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

static grace_game_t game;

/* Proximity discovery & optional auto-recovery */
static asset_handle_t *(*original_resolve)(uint8_t *, asset_handle_t *,
                                           const uint32_t *, uint64_t *);
static grace_config_t config;
static grace_recovery_t recovery;

static void (*original_bind_animations)(void *, const void *);
static void (*original_set_binding)(grace_clip_t *, int16_t);
static NG_THREAD_LOCAL const void *animation_set;

static NG_NOINLINE void on_grace_resolved(const uint8_t *grace, const asset_handle_t *result) {
    bool lit = *(const int32_t *)(grace + GRACE_LEVEL) > 0;
    bool eligible = result && !grace[GRACE_DISABLED] &&
        (lit ? game.reset_character != NULL : game.ignition_request && !*game.ignition_request);
    if (!eligible && !recovery.count) return;

    const uint8_t *manager = *game.world_chr_man;
    const uint8_t *player = manager ? *(uint8_t *const *)(manager + game.local_player_offset) : NULL;
    if (player != recovery.player) {
        recovery.count = 0;
        recovery.player = player;
    }
    const uint8_t *mode = *game.game_mode;
    if (!player || !mode || *(const uint32_t *)(mode + GAME_MODE_STATE) == GAME_MODE_LOADING) return;

    const uint8_t *modules = *(uint8_t *const *)(player + CHR_MODULES);
    const uint8_t *data = modules ? *(uint8_t *const *)(modules + CHR_DATA_MODULE) : NULL;
    if (!data || *(const int32_t *)(data + CHR_HP) <= 0) return;

    uint32_t entity = *(const uint32_t *)(grace + GRACE_ENTITY_ID);
    bool loaded = eligible && entity && entity != UINT32_MAX && game.asset_loaded(result);
    if (!loaded && !recovery.count) return;

    _Alignas(16) float player_pos[4];
    game.player_position(player, player_pos);
    transform_t transform;
    const float *position = NULL;
    if (loaded) {
        game.asset_transform(result, &transform);
        position = transform.axes[3];
        if (!lit && distance_squared(position, player_pos) <= config.ignite_distance_sq) {
            *game.ignition_request = entity;
        }
    }
    if (game.reset_character && enter_recovery_range(&recovery, &config, player_pos, entity, lit ? position : NULL)) {
        game.reset_character();
        game.reset_magic_charges();
        game.restore_flasks(&entity);
    }
}

static asset_handle_t *resolve_detour(
    uint8_t *grace, asset_handle_t *handle,
    const uint32_t *entity_id, uint64_t *asset_id) {
    if (NG_RETURN_ADDRESS() != game.grace_update_return) {
        return original_resolve(grace, handle, entity_id, asset_id);
    }
    asset_handle_t *result = original_resolve(grace, handle, entity_id, asset_id);
    on_grace_resolved(grace, result);
    return result;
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
    image_section_t text = get_image_section(base, size, ".text");
    image_section_t data = get_image_section(base, size, ".data");
    if (!resolve_grace_game(&game, text, data, config.auto_ignite, config.auto_recover)) {
        OutputDebugStringA("[nightreign_graces] Could not resolve the required game signatures.\n");
        return false;
    }
    if (config.auto_recover && !game.reset_character) {
        OutputDebugStringA("[nightreign_graces] Proximity recovery is unavailable.\n");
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
        free(recovery.entries);
    }
    return TRUE;
}
