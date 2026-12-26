/*
 * Copyright (C) 2024,2025, Soar Qin<soarchin@gmail.com>

 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "image.h"
#include "scanner.h"
#include <string.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

void *get_module_image_base(const wchar_t *module_name, size_t *size) {
    if (size == NULL) {
        return NULL;
    }
    const HMODULE hModule = GetModuleHandleW(module_name);
    if (hModule == NULL) {
        return NULL;
    }
    PIMAGE_DOS_HEADER dosHeader = (PIMAGE_DOS_HEADER)hModule;
    if (dosHeader->e_magic != IMAGE_DOS_SIGNATURE) {
        return NULL;
    }
    const PIMAGE_NT_HEADERS ntHeader = (const PIMAGE_NT_HEADERS64)((DWORD_PTR)dosHeader + dosHeader->e_lfanew);
    if (ntHeader->Signature != IMAGE_NT_SIGNATURE) {
        return NULL;
    }
    *size = ntHeader->OptionalHeader.SizeOfImage;
    return hModule;
}

image_section_t get_image_section(uint8_t *base, size_t size, const char *name) {
    const image_section_t empty = {0};
    if (!base || size < sizeof(IMAGE_DOS_HEADER)) return empty;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    size_t offset = (size_t)dos->e_lfanew;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || offset >= size ||
        size - offset < sizeof(IMAGE_NT_HEADERS64)) return empty;

    const IMAGE_NT_HEADERS64 *pe = (const IMAGE_NT_HEADERS64 *)(base + offset);
    size_t image_size = pe->OptionalHeader.SizeOfImage;
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        pe->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER64) ||
        image_size > size || image_size < offset + sizeof(*pe) ||
        pe->FileHeader.NumberOfSections > (image_size - offset - sizeof(*pe)) / sizeof(IMAGE_SECTION_HEADER)) {
        return empty;
    }

    /* Some game builds have two .text sections. Only the first contains game code. */
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(pe);
    for (unsigned int i = 0; i < pe->FileHeader.NumberOfSections; ++i, ++s) {
        if (strncmp((const char *)s->Name, name, IMAGE_SIZEOF_SHORT_NAME)) continue;
        if (s->VirtualAddress >= image_size || s->Misc.VirtualSize > image_size - s->VirtualAddress) return empty;
        return (image_section_t){base + s->VirtualAddress, s->Misc.VirtualSize};
    }
    return empty;
}

uint8_t *image_scan_unique(image_section_t section, const char *pattern) {
    uint8_t *match = sig_scan(section.base, section.size, pattern);
    if (!match) return NULL;
    size_t remaining = section.size - (size_t)(match - section.base) - 1;
    return sig_scan(match + 1, remaining, pattern) ? NULL : match;
}

void *image_rel32(const uint8_t *operand, image_section_t target, size_t length) {
    int32_t delta;
    memcpy(&delta, operand, sizeof(delta));
    uintptr_t address = (uintptr_t)operand + sizeof(delta) + delta;
    if (length > target.size || address - (uintptr_t)target.base > target.size - length) return NULL;
    return (void *)address;
}
