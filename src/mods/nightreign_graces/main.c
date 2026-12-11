/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include <MinHook.h>
#include <process/image.h>
#include <process/scanner.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlwapi.h>

#include <float.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef _MSC_VER
#include <intrin.h>
#define NG_RETURN_ADDRESS() _ReturnAddress()
#define NG_NOINLINE __declspec(noinline)
#else
#define NG_RETURN_ADDRESS() __builtin_return_address(0)
#define NG_NOINLINE __attribute__((noinline))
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
    CLIP_ANIMATION_NAME = 0x98,
    GAME_MODE_STATE = 0x0c,
    GAME_MODE_LOADING = 6,
};

static const float ENTER_DISTANCE_SQ = 25.0f;
static const float EXIT_DISTANCE_SQ = 49.0f;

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

static uint8_t *text_base;
static size_t text_size;

/* Proximity discovery & optional auto-recovery */
static asset_handle_t *(*original_resolve)(uint8_t *, asset_handle_t *,
                                           const uint32_t *, uint64_t *);
static float *(*player_position)(const uint8_t *, float *);
static transform_t *(*asset_transform)(const asset_handle_t *, transform_t *);
static void (*reset_character)(void);
static void (*reset_magic_charges)(void);
static void (*restore_flasks)(const uint32_t *bonfire_entity_id);
static uint8_t **world_chr_man;
static uint8_t **game_mode;
static uint32_t *ignition_request;
static const void *grace_update_return;
static bool proximity_recovery;
static const uint8_t *previous_player;
static recovered_grace_t recovered[16];
static size_t recovered_count;

/* Fast rest transition */
static void (*original_clip_update)(uint8_t *clip, void *context, float delta_time);

static inline void *rel32_target(uint8_t *displacement) {
    int32_t offset;
    memcpy(&offset, displacement, sizeof(offset));
    return displacement + sizeof(offset) + offset;
}

static uint8_t *scan_unique(const char *pattern) {
    uint8_t *match = sig_scan(text_base, text_size, pattern);
    if (!match) {
        return NULL;
    }
    size_t remaining = (size_t)(text_base + text_size - match) - 1;
    if (remaining > 0 && sig_scan(match + 1, remaining, pattern) != NULL) {
        return NULL;
    }
    return match;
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
        if (entry_distance >= EXIT_DISTANCE_SQ) {
            *entry = recovered[--recovered_count];
            continue;
        }
        if (same) {
            memcpy(entry->position, position, sizeof(entry->position));
            already_recovered = true;
        }
        ++i;
    }
    if (!already_recovered && distance <= ENTER_DISTANCE_SQ &&
        recovered_count < ARRAYSIZE(recovered)) {
        reset_character();
        reset_magic_charges();
        restore_flasks(&entity);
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
    player_position(player, player_pos);
    asset_transform(result, &transform);
    const float *position = transform.axes[3];
    float distance = distance_squared(position, player_pos);
    if (!(distance >= 0.0f && distance <= FLT_MAX)) {
        return;
    }

    if (!lit) {
        if (distance <= ENTER_DISTANCE_SQ) {
            // The normal discovery callback writes this request for the next grace update.
            *ignition_request = entity;
        }
        return;
    }
    if (recovered_count > 0 || distance <= ENTER_DISTANCE_SQ) {
        recover_in_range(entity, position, player_pos, distance, player);
    }
}

static void on_grace_resolved(const uint8_t *grace, const asset_handle_t *result) {
    if (recovered_count > 0) {
        const uint8_t *manager = *world_chr_man;
        const uint8_t *player = manager ? *(uint8_t *const *)(manager + LOCAL_PLAYER) : NULL;
        if (player != previous_player) {
            recovered_count = 0;
            previous_player = player;
        }
    }

    if (!result) {
        return;
    }
    bool lit = *(const int32_t *)(grace + GRACE_LEVEL) > 0;
    if ((lit && !proximity_recovery) || (!lit && *ignition_request) || grace[GRACE_DISABLED]) {
        return;
    }

    uint32_t entity = *(const uint32_t *)(grace + GRACE_ENTITY_ID);
    const uint8_t *asset = result->assets[1] ? result->assets[1] : result->assets[0];
    if (!entity || entity == UINT32_MAX || !asset ||
        !*(void *const *)(asset + ASSET_LOADED_COMPONENT)) {
        return;
    }

    const uint8_t *manager = *world_chr_man;
    const uint8_t *player = manager ? *(uint8_t *const *)(manager + LOCAL_PLAYER) : NULL;
    const uint8_t *mode = *game_mode;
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
    if (NG_RETURN_ADDRESS() == grace_update_return) {
        return resolve_grace_update(grace, handle, entity_id, asset_id);
    }
    return original_resolve(grace, handle, entity_id, asset_id);
}

static bool is_grace_transition(const char *s) {
    // Basic sit/stand pairs for normal, alternate, and Roundtable graces:
    // a000_068010/12, a000_068020/22, a000_068040/42.
    // Other clips still run at normal speed, including Melina and special menu actions.
    if (s[0] != 'a' || s[1] != '0' || s[2] != '0' || s[3] != '0' ||
        s[4] != '_' || s[5] != '0' || s[6] != '6' || s[7] != '8' ||
        s[8] != '0') {
        return false;
    }
    char group = s[9];
    if (group != '1' && group != '2' && group != '4') {
        return false;
    }
    char variant = s[10];
    return (variant == '0' || variant == '2') && s[11] == '\0';
}

static void update_clip(uint8_t *clip, void *context, float delta_time) {
    if (delta_time > 0.0f && delta_time < 4.0f) {
        // Havok stores the animation name as an hkStringPtr with an ownership bit.
        const char *animation =
            (const char *)(*(uintptr_t *)(clip + CLIP_ANIMATION_NAME) & ~(uintptr_t)1);
        if (animation && is_grace_transition(animation)) {
            // Finish the clip through Havok so its events and the native reset still run.
            delta_time = 4.0f;
        }
    }
    original_clip_update(clip, context, delta_time);
}

static bool init_recovery(void) {
    // CSEventWorldAreaTimeCtrl applies the three recovery flags independently of reset_world.
    uint8_t *recovery = scan_unique(
        "80 BB C5 00 00 00 00 74 05 E8 ?? ?? ?? ?? "
        "80 BB C6 00 00 00 00 74 05 E8 ?? ?? ?? ?? "
        "80 BB C7 00 00 00 00 74 0C 48 8D 8B C0 00 00 00 E8");
    if (!recovery || (size_t)(text_base + text_size - recovery) < 49) {
        return false;
    }

    uint8_t *character = rel32_target(recovery + 10);
    if (character < text_base || (size_t)(text_base + text_size - character) < 7 ||
        memcmp(character, "\x48\x83\xec\x28\x48\x8b\x05", 7) != 0) {
        return false;
    }
    reset_character = (void (*)(void))character;
    reset_magic_charges = (void (*)(void))rel32_target(recovery + 24);
    restore_flasks = (void (*)(const uint32_t *))rel32_target(recovery + 45);
    return true;
}

static bool install_hooks(bool auto_recover) {
    // Limit the shared asset resolver hook to the per-frame bonfire condition check.
    uint8_t *update = scan_unique(
        "4C 8D 4B 28 40 88 7B 3C 4C 8D 43 20 48 8B CB "
        "48 8D 54 24 30 40 32 F6 E8 ?? ?? ?? ?? 48 39 7C 24 30");
    uint8_t *position = scan_unique(
        "48 89 5C 24 18 57 48 83 EC 40 48 8B 05 ?? ?? ?? ?? "
        "48 33 C4 48 89 44 24 30 48 8B D9 48 8B FA 48 8B 49 58 "
        "E8 F8 5F FD FF 48 8B 8B 90 01 00 00");
    uint8_t *transform = scan_unique(
        "40 53 48 83 EC 60 0F 28 05 ?? ?? ?? ?? 48 8B DA "
        "0F 28 0D ?? ?? ?? ?? 48 8B 41 08 0F 29 02");
    uint8_t *ignite = scan_unique(
        "8B 01 89 05 ?? ?? ?? ?? C3 ?? ?? ?? ?? ?? ?? ?? "
        "8B 01 F3 0F 11 0D ?? ?? ?? ?? 89 05");
    uint8_t *world = scan_unique(
        "48 8B 05 ?? ?? ?? ?? 48 8B 88 08 E5 01 00 48 85 C9 74 08 "
        "8B 53 48 E8 ?? ?? ?? ?? 48 8D 8C 24 80 00 00 00");
    uint8_t *mode = scan_unique(
        "48 8B 05 ?? ?? ?? ?? 40 B5 01 48 85 C0 75 2E "
        "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8B C8 4C 8D 05");
    // hkbClipGenerator::update(hkbContext const&, float).
    void *clip_update = scan_unique(
        "48 8B C4 48 89 58 10 57 48 81 EC B0 00 00 00 "
        "48 8B D9 0F 29 78 D8 48 8B 89 D8 00 00 00 0F 28 FA 48 8B FA");
    if (!update || !position || !transform || !ignite || !world || !mode || !clip_update) {
        return false;
    }

    player_position = (float *(*)(const uint8_t *, float *))position;
    asset_transform = (transform_t *(*)(const asset_handle_t *, transform_t *))transform;
    world_chr_man = rel32_target(world + 3);
    game_mode = rel32_target(mode + 3);
    ignition_request = rel32_target(ignite + 4);
    grace_update_return = update + 28;
    proximity_recovery = auto_recover;

    return MH_CreateHook(rel32_target(update + 24), (void *)resolve_detour,
                         (void **)&original_resolve) == MH_OK &&
           MH_CreateHook(clip_update, (void *)update_clip,
                         (void **)&original_clip_update) == MH_OK;
}

static bool find_game_code(void) {
    static const char text_name[IMAGE_SIZEOF_SHORT_NAME] = ".text";
    size_t image_size;
    uint8_t *base = get_module_image_base(NULL, &image_size);
    if (!base) {
        return false;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS64 *pe = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);

    // The native object layouts are verified against Steam eldenring.exe 2.7.2.0.
    if (pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        pe->FileHeader.TimeDateStamp != 0x6aabf7e7 || image_size != 0x5dfd600) {
        return false;
    }

    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(pe);
    for (unsigned int i = 0; i < pe->FileHeader.NumberOfSections; ++i, ++section) {
        if (memcmp(section->Name, text_name, IMAGE_SIZEOF_SHORT_NAME) == 0 &&
            section->Misc.VirtualSize > 0 &&
            section->VirtualAddress < image_size &&
            section->Misc.VirtualSize <= image_size - section->VirtualAddress) {
            text_base = base + section->VirtualAddress;
            text_size = section->Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

static bool read_auto_recover(HMODULE module) {
    wchar_t path[MAX_PATH];
    DWORD length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (length == 0 || length >= ARRAYSIZE(path) ||
        !PathRemoveFileSpecW(path) || !PathAppendW(path, L"nightreign_graces.ini")) {
        return false;
    }
    return GetPrivateProfileIntW(L"nightreign_graces", L"auto_recover", 0, path) == 1;
}

static bool init(HMODULE module) {
    if (!find_game_code()) {
        OutputDebugStringA("[nightreign_graces] Unsupported game build.\n");
        return false;
    }
    if (MH_Initialize() != MH_OK) {
        return false;
    }

    bool auto_recover = read_auto_recover(module);
    if (auto_recover && !init_recovery()) {
        OutputDebugStringA("[nightreign_graces] Proximity recovery is unavailable.\n");
        auto_recover = false;
    }
    if (!install_hooks(auto_recover) || MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        MH_Uninitialize();
        OutputDebugStringA("[nightreign_graces] Could not install grace hooks.\n");
        return false;
    }
    return true;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    static bool initialized;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        initialized = init(module);
    } else if (reason == DLL_PROCESS_DETACH && initialized && !reserved) {
        MH_Uninitialize();
    }
    return TRUE;
}
