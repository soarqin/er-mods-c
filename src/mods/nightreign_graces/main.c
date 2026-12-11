/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "nightreign_graces.h"

#include <MinHook.h>
#include <process/image.h>
#include <process/scanner.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlwapi.h>
#include <string.h>

static uint8_t *text_base;
static size_t text_size;

uint8_t *ng_scan(const char *pattern) {
    uint8_t *match = sig_scan(text_base, text_size, pattern);
    if (!match || sig_scan(match + 1, (size_t)(text_base + text_size - match - 1), pattern)) {
        return NULL;
    }
    return match;
}

bool ng_hook(void *target, void *detour, void **original) {
    return target && MH_CreateHook(target, detour, original) == MH_OK;
}

static bool find_game_code(void) {
    size_t image_size;
    uint8_t *base = get_module_image_base(NULL, &image_size);
    if (!base) {
        return false;
    }
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS64 *pe = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);

    // The native object layouts are verified against Steam eldenring.exe 2.7.2.0.
    if (pe->FileHeader.TimeDateStamp != 0x6aabf7e7 || image_size != 0x5dfd600) {
        return false;
    }

    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(pe);
    for (unsigned int i = 0; i < pe->FileHeader.NumberOfSections; ++i, ++section) {
        if (memcmp(section->Name, ".text\0\0", IMAGE_SIZEOF_SHORT_NAME) == 0 &&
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
    if (auto_recover && !ng_recovery_init()) {
        OutputDebugStringA("[nightreign_graces] Proximity recovery is unavailable.\n");
        auto_recover = false;
    }
    if (!ng_proximity_install(auto_recover) || !ng_rest_install() ||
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
        DisableThreadLibraryCalls(module);
        initialized = init(module);
    } else if (reason == DLL_PROCESS_DETACH && initialized && !reserved) {
        MH_Uninitialize();
    }
    return TRUE;
}
