/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "game.h"

#include <process/scanner.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

typedef struct {
    uint8_t *base;
    size_t size;
} section_t;

static section_t section(uint8_t *base, const IMAGE_NT_HEADERS64 *pe, const char *name) {
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(pe);
    size_t size = pe->OptionalHeader.SizeOfImage;
    for (unsigned int i = 0; i < pe->FileHeader.NumberOfSections; ++i, ++s) {
        if (!strncmp((const char *)s->Name, name, IMAGE_SIZEOF_SHORT_NAME) && s->VirtualAddress < size &&
            s->Misc.VirtualSize <= size - s->VirtualAddress) {
            return (section_t){base + s->VirtualAddress, s->Misc.VirtualSize};
        }
    }
    return (section_t){0};
}

static uint8_t *scan_unique(section_t text, const char *pattern) {
    uint8_t *match = sig_scan(text.base, text.size, pattern);
    if (!match) {
        return NULL;
    }
    size_t remaining = text.size - (size_t)(match - text.base) - 1;
    return sig_scan(match + 1, remaining, pattern) ? NULL : match;
}

// All displacement operands are covered by the signatures below.
static void *rel32(const uint8_t *operand, section_t target, size_t length) {
    int32_t delta;
    memcpy(&delta, operand, sizeof(delta));
    uintptr_t address = (uintptr_t)operand + sizeof(delta) + delta;
    if (length > target.size || address - (uintptr_t)target.base > target.size - length) {
        return NULL;
    }
    return (void *)address;
}

static void resolve_recovery(grace_game_t *game, section_t text) {
    // CSEventWorldAreaTimeCtrl applies these flags independently of reset_world.
    uint8_t *recovery = scan_unique(text,
        "80 BB C5 00 00 00 00 74 05 E8 ?? ?? ?? ?? "
        "80 BB C6 00 00 00 00 74 05 E8 ?? ?? ?? ?? "
        "80 BB C7 00 00 00 00 74 0C 48 8D 8B C0 00 00 00 E8 ?? ?? ?? ??");
    if (!recovery) {
        return;
    }
    uint8_t *character = rel32(recovery + 10, text, 7);
    uint8_t *magic = rel32(recovery + 24, text, 7);
    uint8_t *flasks = rel32(recovery + 45, text, 10);
    if (!character || !magic || !flasks ||
        memcmp(character, "\x48\x83\xec\x28\x48\x8b\x05", 7) ||
        memcmp(magic, "\x48\x83\xec\x28\x48\x8b\x05", 7) ||
        memcmp(flasks, "\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20", 10)) {
        return;
    }
    game->reset_character = (void (*)(void))character;
    game->reset_magic_charges = (void (*)(void))magic;
    game->restore_flasks = (void (*)(const uint32_t *))flasks;
}

static bool resolve_proximity(grace_game_t *game, section_t text, section_t data, bool auto_ignite) {
    // The bonfire update calls the shared resolver, then checks the returned handle.
    // Use its own loaded check because the asset component moved in 1.05.
    uint8_t *update = scan_unique(text,
        "4C 8D 4B 28 40 88 7B 3C 4C 8D 43 20 48 8B CB "
        "48 8D 54 24 30 40 32 F6 E8 ?? ?? ?? ?? 48 39 7C 24 30 "
        "75 07 48 39 7C 24 38 74 18 48 8D 4C 24 30 E8 ?? ?? ?? ?? 84 C0");
    // Five vector getters share the same prologue. Identify the position getter by its caller.
    uint8_t *position = scan_unique(text,
        "48 85 FF 74 28 48 8D 54 24 20 48 8B CF E8 ?? ?? ?? ?? "
        "48 8D 54 24 20 48 8B CF 0F 28 00 0F 29 43 20 E8");
    uint8_t *transform = scan_unique(text,
        "40 53 48 83 EC 60 0F 28 05 ?? ?? ?? ?? 48 8B DA "
        "0F 28 0D ?? ?? ?? ?? 48 8B 41 08 0F 29 02");
    uint8_t *world = scan_unique(text,
        "48 8B 05 ?? ?? ?? ?? 48 8B 88 ?? ?? ?? ?? 48 85 C9 74 08 "
        "8B 53 48 E8 ?? ?? ?? ?? 48 8D 8C 24 80 00 00 00");
    uint8_t *mode = scan_unique(text,
        "48 8B 05 ?? ?? ?? ?? 40 B5 01 48 85 C0 75 2E "
        "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 4C 8B C8 4C 8D 05");
    if (!update || !position || !transform || !world || !mode) {
        return false;
    }
    if (auto_ignite) {
        uint8_t *ignite = scan_unique(text,
            "8B 01 89 05 ?? ?? ?? ?? C3 ?? ?? ?? ?? ?? ?? ?? "
            "8B 01 F3 0F 11 0D ?? ?? ?? ?? 89 05");
        if (!ignite) {
            return false;
        }
        game->ignition_request = rel32(ignite + 4, data, sizeof(uint32_t));
        if (!game->ignition_request) {
            return false;
        }
    }

    // mov rcx, [rax + disp32] loads the local player from WorldChrMan.
    int32_t offset;
    memcpy(&offset, world + 10, sizeof(offset));
    if (offset <= 0 || offset % sizeof(void *) != 0) {
        return false;
    }
    game->local_player_offset = (uint32_t)offset;
    game->world_chr_man = rel32(world + 3, data, sizeof(void *));
    game->game_mode = rel32(mode + 3, data, sizeof(void *));
    game->resolve = rel32(update + 24, text, 14);
    game->grace_update_return = update + 28;
    game->asset_loaded = (bool (*)(const asset_handle_t *))rel32(update + 48, text, 30);
    game->player_position = (float *(*)(const uint8_t *, float *))rel32(position + 14, text, 1);
    game->asset_transform = (transform_t *(*)(const asset_handle_t *, transform_t *))transform;
    return game->world_chr_man && game->game_mode && game->resolve && game->asset_loaded && game->player_position;
}

bool resolve_grace_game(grace_game_t *game, uint8_t *base, size_t size, bool auto_ignite, bool auto_recover) {
    *game = (grace_game_t){0};
    if (!base || size < sizeof(IMAGE_DOS_HEADER)) {
        return false;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || (size_t)dos->e_lfanew >= size ||
        size - dos->e_lfanew < sizeof(IMAGE_NT_HEADERS64)) {
        return false;
    }
    const IMAGE_NT_HEADERS64 *pe = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        pe->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER64) ||
        pe->FileHeader.NumberOfSections > (size - dos->e_lfanew - sizeof(*pe)) / sizeof(IMAGE_SECTION_HEADER) ||
        pe->OptionalHeader.SizeOfImage > size) {
        return false;
    }
    // Some executables have two .text sections. Game code is in the first one.
    section_t text = section(base, pe, ".text");
    // The graph binder looks up animation ID 0 first, then resolves each
    // clip by ID and calls hkbClipGenerator::setAnimationInternalId.
    uint8_t *bind = scan_unique(text,
        "40 55 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 83 EC 50 "
        "48 C7 45 E0 FE FF FF FF 48 89 9C 24 98 00 00 00 4C 8B EA "
        "48 8B F1 48 8D 45 40 48 89 45 50 C7 45 40 00 00 00 00 "
        "48 8D 55 40 49 8B CD E8 ?? ?? ?? ?? 44 8B F8");
    game->set_binding = scan_unique(text,
        "66 89 91 C6 00 00 00 C3 ?? ?? ?? ?? ?? ?? ?? ?? "
        "40 53 48 83 EC 50 48 8B 81 D8 00 00 00");
    if (!bind || !game->set_binding) {
        return false;
    }
    game->bind_animations = bind;
    uint8_t *lookup = rel32(bind + 64, text, 15);
    if (!lookup || memcmp(lookup, "\x41\x56\x41\x57\x48\x83\xec\x28\x4c\x8b\xb9\xa0\x00\x00\x00", 15)) {
        return false;
    }
    game->find_animation = (find_animation_fn)lookup;
    if (auto_recover) {
        resolve_recovery(game, text);
    }
    return (!auto_ignite && !game->reset_character) ||
           resolve_proximity(game, text, section(base, pe, ".data"), auto_ignite);
}
