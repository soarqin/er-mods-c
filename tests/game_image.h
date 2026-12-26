#pragma once

#include <windows.h>
#include <stdint.h>
#include <stdio.h>

/* Map each local Steam executable without starting the game or calling its code. */
static int test_game_images(int argc, wchar_t **argv, int (*check)(uint8_t *, size_t)) {
    for (int i = 1; i < argc; ++i) {
        HANDLE file = CreateFileW(argv[i], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            fwprintf(stderr, L"Cannot open %ls\n", argv[i]);
            return 1;
        }
        HANDLE mapping = CreateFileMappingW(file, NULL, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, NULL);
        CloseHandle(file);
        uint8_t *base = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
        if (mapping) CloseHandle(mapping);
        if (!base) {
            fwprintf(stderr, L"Cannot map %ls\n", argv[i]);
            return 1;
        }
        const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
        const IMAGE_NT_HEADERS64 *pe = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
        int result = check(base, pe->OptionalHeader.SizeOfImage);
        if (!UnmapViewOfFile(base) || result) {
            fwprintf(stderr, L"FAIL %ls\n", argv[i]);
            return 1;
        }
        wprintf(L"PASS %ls\n", argv[i]);
    }
    return 0;
}
