// Signature contracts ported from EROverlay (MIT, Soar Qin).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <process/image.h>
#include <process/scanner.h>
#include "scan.h"
#include "rules.inc"

// IDA-decoded 1.16 functions; address operands are masked; internal branches retained.
static const char QUEUE_SUBMIT[] =
    "48 85 D2 0F 84 9B 00 00 00 57 48 83 EC 50 48 C7 44 24 30 FE FF FF FF 48 89 5C 24 60 48 8B FA 48 "
    "8B D9 C7 44 24 20 01 00 00 00 45 33 C9 4C 8B C1 48 8D 15 ?? ?? ?? ?? 48 8B CF E8 ?? ?? ?? ?? C7 "
    "44 24 20 FF FF FF FF 45 33 C9 4C 8B C3 48 8D 15 ?? ?? ?? ?? 48 8B CF E8 ?? ?? ?? ?? 48 8B CF E8 "
    "?? ?? ?? ?? 48 8D 4C 24 38 E8 ?? ?? ?? ?? 90 48 8B 5C 24 38 44 8B 4F 30 4C 8B 47 28 48 8B D3 48 "
    "8D 4C 24 68 E8 ?? ?? ?? ?? C6 83 D8 25 00 00 00 48 8D 4C 24 38 E8 ?? ?? ?? ?? 48 8B 5C 24 60 48 "
    "83 C4 50 5F C3";
static const char QUEUE_CALLBACK[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 30 8B 5C 24 60 49 8B "
    "F1 49 8B E8 4C 8B F2 48 8B F9 83 FB FF 75 1B 8B 41 38 8B D8 81 E3 00 00 80 FF 81 C3 00 00 80 00 "
    "33 D8 81 E3 00 00 80 1F 33 D8 41 B9 04 00 00 00 89 5C 24 20 B2 02 45 8D 41 14 E8 ?? ?? ?? ?? 48 "
    "89 68 08 48 8B 6C 24 48 48 89 70 10 48 8B 74 24 50 4C 89 30 B0 01 39 5F 38 0F 47 5F 38 89 5F 38 "
    "48 8B 5C 24 40 48 8B 7C 24 58 48 83 C4 30 41 5E C3";
static const char QUEUE_SORT[] =
    "48 63 51 30 44 0F B6 44 24 08 48 C1 E2 04 48 03 51 28 48 8B 49 28 E9 ?? ?? ?? ??";
static const char QUEUE_EXECUTE[] = "48 83 EC 38 48 8D 4C 24 20 48 83 C4 38 E9 ?? ?? ?? ??";
static const char QUEUE_CONSUME[] =
    "45 85 C9 0F 84 BB 01 00 00 4C 8B DC 49 89 73 18 55 57 41 57 49 8D AB 78 FE FF FF 48 81 EC 70 02 "
    "00 00 48 8B 82 E8 25 00 00 45 33 FF 49 89 5B 08 49 8B F0 4D 89 73 10 45 8B C7 48 89 44 24 20 48 "
    "8B FA 44 89 BD 68 01 00 00 45 8B F1 0F 1F 40 00 48 8B 0E 0F B6 59 01 0F B6 11 48 03 D9 85 D2 0F "
    "84 AF 00 00 00 83 EA 01 74 77 83 EA 01 74 34 83 FA 01 0F 85 07 01 00 00 45 85 C0 74 16 48 8B 4C "
    "24 20 48 8D 54 24 28 E8 ?? ?? ?? ?? 44 89 BD 68 01 00 00 48 8B 53 14 48 8B 4B 0C FF 53 04 E9 D5 "
    "00 00 00 45 85 C0 74 16 48 8B 4C 24 20 48 8D 54 24 28 E8 ?? ?? ?? ?? 44 89 BD 68 01 00 00 4C 8B "
    "43 14 48 8B CF 48 8B 53 0C FF 53 04 84 C0 0F 84 A4 00 00 00 48 8B CF E8 ?? ?? ?? ?? E9 97 00 00 "
    "00 45 85 C0 74 16 48 8B 4C 24 20 48 8D 54 24 28 E8 ?? ?? ?? ?? 44 89 BD 68 01 00 00 4C 8B 43 14 "
    "48 8B CF 48 8B 53 0C FF 53 04 48 8B CF E8 ?? ?? ?? ?? EB 64 48 8B 0D ?? ?? ?? ?? 48 8B 5B 04 E8 "
    "?? ?? ?? ?? 44 38 3D ?? ?? ?? ?? 74 3E 8B 85 68 01 00 00 83 F8 48 75 1B 48 8B 4C 24 20 48 8D 54 "
    "24 28 44 8B C0 E8 ?? ?? ?? ?? 41 8B C7 89 85 68 01 00 00 48 89 5C C4 28 44 8B 85 68 01 00 00 41 "
    "FF C0 44 89 85 68 01 00 00 EB 14 48 8B 4C 24 20 48 8B D3 E8 ?? ?? ?? ?? 44 8B 85 68 01 00 00 48 "
    "83 C6 10 49 83 EE 01 0F 85 C3 FE FF FF 4C 8B B4 24 98 02 00 00 48 8B 9C 24 90 02 00 00 45 85 C0 "
    "74 0F 48 8B 4C 24 20 48 8D 54 24 28 E8 ?? ?? ?? ?? 48 8B B4 24 A0 02 00 00 48 81 C4 70 02 00 00 "
    "41 5F 5F 5D C3";
static const char BEGIN_CALLBACK[] =
    "40 57 48 83 EC 40 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 50 48 8B FA 48 8B D1 48 8D 4C 24 28 E8 "
    "?? ?? ?? ?? 90 48 8B 5C 24 28 48 8B 8F 30 0F 00 00 48 85 C9 74 08 48 8B D3 E8 ?? ?? ?? ?? 41 B1 "
    "01 45 33 C0 48 8B D3 48 8B CF E8 ?? ?? ?? ?? 90 48 8D 4C 24 28 E8 ?? ?? ?? ?? B0 01 48 8B 5C 24 "
    "50 48 83 C4 40 5F C3";
static const char SCENE_SETUP[] =
    "4C 8B DC 55 56 41 56 41 57 48 81 EC A8 00 00 00 41 0F 29 73 B8 0F 29 7C 24 70 48 8B 05 ?? ?? ?? "
    "?? 48 33 C4 48 89 44 24 60 48 8B EA 4D 89 63 D0 48 8B F1 4D 89 6B C8 48 8B CD 33 D2 45 0F B6 E1 "
    "45 0F B6 E8 E8 ?? ?? ?? ?? 4C 8B B6 28 01 00 00 33 D2 49 8B 8E 00 01 00 00 48 83 C1 70 48 8B 01 "
    "FF 50 08 45 33 C9 4C 8D 44 24 30 48 8B CD 48 89 44 24 30 41 8D 51 01 E8 ?? ?? ?? ?? F3 0F 10 3D "
    "?? ?? ?? ?? 4C 8D 44 24 48 48 C7 44 24 48 00 00 00 00 0F 57 C0 41 8B 86 28 01 00 00 0F 57 F6 0F "
    "28 CE BA 01 00 00 00 0F 14 CF 48 8D 0C 40 48 03 C9 8B 84 CE C8 03 00 00 F3 48 0F 2A C0 F3 0F 11 "
    "44 24 50 0F 57 C0 41 8B 86 28 01 00 00 48 8D 0C 40 48 03 C9 8B 84 CE CC 03 00 00 C7 85 C8 00 00 "
    "00 01 00 00 00 F2 0F 11 4C 24 58 F3 48 0F 2A C0 F3 0F 11 44 24 54 0F 10 44 24 48 0F 11 85 CC 00 "
    "00 00 F2 0F 11 8D DC 00 00 00 48 8B 4D 08 E8 ?? ?? ?? ??";
static const char RTV_CREATE[] =
    "48 89 5C 24 10 48 89 74 24 18 55 57 41 56 48 8B EC 48 83 EC 40 49 8B D8 4C 8B F2 48 8B F9 E8 ?? "
    "?? ?? ?? 0F 10 03 48 8D 55 20 48 8B F0 0F 11 47 08 44 8B 4B 10 44 89 4F 18 48 8B 48 48 E8 ?? ?? "
    "?? ?? 48 8B 08 48 89 0F 48 85 C9 75 07 B0 09 E9 CF 00 00 00 8B 0B 33 C0 48 89 45 E0 48 89 45 E8 "
    "48 89 45 F0 E8 ?? ?? ?? ?? 0F B6 4B 04 89 45 E0 E8 ?? ?? ?? ?? 89 45 E4 FF C8 83 F8 07 0F 87 9E "
    "00 00 00 48 8D 15 ?? ?? ?? ?? 48 98 8B 8C 82 ?? ?? ?? ?? 48 03 CA FF E1 8B 43 08 48 89 45 E8 8B "
    "43 0C EB 5F 8B 43 08 89 45 E8 EB 5A 8B 43 08 33 D2 8B 0B 89 45 E8 E8 ?? ?? ?? ?? 0F BE C8 89 4D "
    "EC EB 43 8B 43 08 33 D2 8B 0B 89 45 E8 8B 43 0C 89 45 EC 8B 43 10 89 45 F0 E8 ?? ?? ?? ?? 0F BE "
    "C8 89 4D F4 EB 20 8B 43 0C 89 45 E8 8B 43 10 89 45 EC EB 12 8B 43 08 89 45 E8 8B 43 0C 89 45 EC "
    "8B 43 10 89 45 F0 48 8B 0E 4C 8D 45 E0 4C 8B 0F 49 8B 56 20 48 8B 01 FF 90 A0 00 00 00 32 C0 EB "
    "02 B0 05 48 8B 5C 24 68 48 8B 74 24 70 48 83 C4 40 41 5E 5F 5D C3";
static const char UI_COMPOSITE[] =
    "48 8B C4 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 A8 FD FF FF 48 81 EC 20 03 00 00 48 C7 45 88 "
    "FE FF FF FF 48 89 58 18 0F 29 70 B8 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 00 02 00 00 48 8B DA "
    "48 8B F9 4C 8B B1 28 01 00 00 41 80 BE 3C 01 00 00 00 75 0E 41 80 BE 3E 01 00 00 00 0F 84 53 04 "
    "00 00 33 D2 48 8B CB E8 ?? ?? ?? ?? 8B 87 58 0F 00 00 49 8B 8C C6 A8 00 00 00 48 83 C1 70 48 8B "
    "01 33 D2 FF 50 08 4C 8B F8 8B 8F 58 0F 00 00 49 8B 94 CE A8 00 00 00 48 8B 42 40 48 89 45 80 33 "
    "C9 48 89 4C 24 51 48 89 4C 24 59 48 89 4C 24 61 89 4C 24 69 66 89 4C 24 6D 88 4C 24 6F 66 89 4C "
    "24 50 48 89 44 24 58 C7 44 24 60 FF FF FF FF C7 44 24 64 00 00 01 00 C7 44 24 68 10 00 00 00 88 "
    "4C 24 6C 4C 8D 44 24 50 8D 51 01 48 8B 4B 08 E8 ?? ?? ?? ?? 48 8B 87 28 01 00 00 80 B8 3C 01 00 "
    "00 00 75 0D 80 B8 3E 01 00 00 00 75 04 33 F6 EB 07 48 8B B0 00 01 00 00 48 83 C6 70 48 8B 06 48 "
    "8B CE FF 50 10 84 C0 74 40 48 8B 06 33 D2 48 8B CE FF 50 08 45 33 C0 48 8B D0 48 8B 4B 08 E8 ?? "
    "?? ?? ?? 48 8B 06 33 D2 48 8B CE FF 50 08 48 89 44 24 40 4C 8D 44 24 40 BA 01 00 00 00 48 8B 8B "
    "C8 25 00 00 E8 ?? ?? ?? ?? 48 8B 87 40 07 00 00 80 78 08 00 0F 84 A7 02 00 00 45 33 C9 45 33 C0 "
    "49 8B D7 48 8B CB E8 ?? ?? ?? ?? 4D 8D BE 10 01 00 00 C7 83 C8 00 00 00 01 00 00 00 41 0F 10 07 "
    "0F 11 83 CC 00 00 00 F2 41 0F 10 4F 10 F2 0F 11 8B DC 00 00 00 4D 8B C7 BA 01 00 00 00 48 8B 4B "
    "08 E8 ?? ?? ?? ?? F3 0F 10 B7 74 07 00 00 F3 0F 5E B7 68 07 00 00 0F 28 CE 48 8D 35 ?? ?? ?? ?? "
    "48 8B CE E8 ?? ?? ?? ?? 48 8B 8F C8 0E 00 00 0F 10 41 08 0F 11 45 90 8B 41 18 0F 10 05 ?? ?? ?? "
    "?? 0F 11 45 90 F3 0F 11 75 A0 48 8D 55 90 E8 ?? ?? ?? ?? 48 8B 97 28 01 00 00 0F B6 8A 3C 01 00 "
    "00 84 C9 74 0D 80 BF B9 0E 00 00 00 75 04 B0 01 EB 02 33 C0 84 C9 75 0D 38 8A 3E 01 00 00 75 05 "
    "45 33 C0 EB 07 4C 8B 82 00 01 00 00 88 4C 24 38 88 44 24 30 48 8B 87 C8 0E 00 00 48 89 44 24 28 "
    "48 89 74 24 20 4C 8B 8F C0 0E 00 00 48 8B 92 F0 00 00 00 48 8B CB E8 ?? ?? ?? ?? 48 8B D3 48 8D "
    "4D B0 E8 ?? ?? ?? ?? 90 48 8D 55 B0 48 8D 4C 24 50 E8 ?? ?? ?? ?? 48 8D 45 B0 48 89 44 24 70 48 "
    "8D 44 24 50 48 89 44 24 78 41 8B 86 28 01 00 00 48 8D 0C 40 48 03 C9 44 8B A4 CF C8 03 00 00 44 "
    "8B AC CF CC 03 00 00 33 C0 48 89 44 24 44 48 89 44 24 40 44 89 64 24 48 44 89 6C 24 4C F3 41 0F "
    "10 07 F3 0F 2C C0 F3 41 0F 10 4F 04 F3 44 0F 2C F1 F3 41 0F 58 47 08 F3 0F 2C F0 F3 41 0F 58 4F "
    "0C F3 44 0F 2C F9 0F 28 74 24 40 85 C0 7E 2F 66 0F 7F B5 F0 01 00 00 89 85 F8 01 00 00 C7 44 24 "
    "40 00 00 00 00 44 8B 4C 24 40 4C 8D 85 F0 01 00 00 48 8D 54 24 70 48 8B CB E8 ?? ?? ?? ?? 41 3B "
    "F4 7D 2F 66 0F 7F B5 F0 01 00 00 89 B5 F0 01 00 00 C7 44 24 40 00 00 00 00 44 8B 4C 24 40 4C 8D "
    "85 F0 01 00 00 48 8D 54 24 70 48 8B CB E8 ?? ?? ?? ?? 45 85 F6 7E 30 66 0F 7F B5 F0 01 00 00 44 "
    "89 B5 FC 01 00 00 C7 44 24 40 00 00 00 00 44 8B 4C 24 40 4C 8D 85 F0 01 00 00 48 8D 54 24 70 48 "
    "8B CB E8 ?? ?? ?? ?? 45 3B FD 7D 31 66 0F 7F B5 F0 01 00 00 44 89 BD F4 01 00 00 C7 44 24 40 00 "
    "00 00 00 44 8B 4C 24 40 4C 8D 85 F0 01 00 00 48 8D 54 24 70 48 8B CB E8 ?? ?? ?? ?? 90 4C 8D 0D "
    "?? ?? ?? ?? BA 10 00 00 00 44 8D 42 F6 48 8D 8D 60 01 00 00 E8 ?? ?? ?? ?? 90 4C 8D 0D ?? ?? ?? "
    "?? BA 10 00 00 00 44 8D 42 F6 48 8D 8D 00 01 00 00 E8 ?? ?? ?? ?? 90 48 8B CB E8 ?? ?? ?? ?? EB "
    "29 0F 28 05 ?? ?? ?? ?? 0F 11 85 F0 01 00 00 4D 85 FF 74 16 4C 8D 85 F0 01 00 00 49 8B D7 48 8B "
    "8B C8 25 00 00 E8 ?? ?? ?? ?? 33 C0 48 89 44 24 51 48 89 44 24 59 48 89 44 24 61 89 44 24 69 66 "
    "89 44 24 6D 88 44 24 6F 66 89 44 24 50 48 8B 45 80 48 89 44 24 58 C7 44 24 60 FF FF FF FF C7 44 "
    "24 64 10 00 00 00 C7 44 24 68 00 00 01 00 C6 44 24 6C 00 4C 8D 44 24 50 BA 01 00 00 00 48 8B 4B "
    "08 E8 ?? ?? ?? ?? 41 83 C8 FF 48 8B D3 48 8B CF E8 ?? ?? ?? ?? 48 8B 8D 00 02 00 00 48 33 CC E8 "
    "?? ?? ?? ?? 48 8B 9C 24 70 03 00 00 0F 28 B4 24 10 03 00 00 48 81 C4 20 03 00 00 41 5F 41 5E 41 "
    "5D 41 5C 5F 5E 5D C3";
static const char NATIVE_ENQUEUE[] =
    "48 89 5C 24 10 57 48 83 EC 20 48 8B D9 48 C7 44 24 30 00 00 00 00 4C 8D 89 E0 0F 00 00 41 8B F8 "
    "48 63 89 08 07 00 00 4C 8B C2 48 8D 54 24 30 48 8B 8C CB D8 06 00 00 E8 ?? ?? ?? ?? 84 C0 75 0B "
    "48 8B 5C 24 38 48 83 C4 20 5F C3 48 63 8B 08 07 00 00 44 8B C7 48 8B 54 24 30 48 8B 8C CB E8 06 "
    "00 00 E8 ?? ?? ?? ?? 48 8B 5C 24 38 48 83 C4 20 5F C3";

// Single startup pass. Disk checks use a mapped image and its preferred base.
static uint8_t *pe;
static size_t length;
static uintptr_t image_base;
static image_section_t text_section, data_section, constants;
static uint32_t rva(const void *p) {
    return p ? (uint32_t)((const uint8_t *)p - pe) : 0;
}
static bool pe_read(uint32_t a, void *p, size_t n) {
    if (a > length || n > length - a) return false;
    memcpy(p, pe + a, n);
    return true;
}
#define PE_READ(a, v) pe_read(a, &(v), sizeof(v))
static uint32_t value(uint32_t a, int off, bool small) {
    uint32_t v = 0;
    if (a) pe_read(a + off, &v, small ? 1 : 4);
    return v;
}
static uint32_t unique(const char *pat) {
    return rva(image_scan_unique(text_section, pat));
}
static bool matches(uint32_t a, const char *p) {
    size_t n = (strlen(p) + 1) / 3;
    return a && a < length && n <= length - a && sig_scan(pe + a, n, p) == pe + a;
}
static uint32_t relative(uint32_t a, unsigned off) {
    return a && (size_t)a + off + 4 <= length ? rva(image_rel32(pe + a + off, text_section, 1)) : 0;
}
static uint32_t global_at(uint32_t a) {
    return a && a + 7 <= length ? rva(image_rel32(pe + a + 3, data_section, 1)) : 0;
}
static uint32_t vtable(const char *name) {
    uint32_t desc = 0, table = 0;
    size_t len = strlen(name);
    if (data_section.size <= 16 + len) return 0;
    uint8_t *end = data_section.base + data_section.size - len;
    for (uint8_t *p = data_section.base + 16; p < end && (p = memchr(p, '.', (size_t)(end - p))); p++) {
        if (!memcmp(p, name, len + 1)) {
            if (desc) return 0;
            desc = rva(p) - 16;
        }
    }
    if (!desc) return 0;
    for (size_t i = 0; i + 24 <= constants.size; i += 4) {
        uint32_t *col = (uint32_t *)(constants.base + i);
        if (col[0] != 1 || col[1] || col[3] != desc || col[5] != rva(col)) continue;
        for (size_t k = 0; k + 16 <= constants.size; k += 8) {
            uintptr_t *p = (uintptr_t *)(constants.base + k);
            if (*p == image_base + rva(col)) {
                if (table) return 0;
                table = rva(p) + 8;
            }
        }
    }
    return table;
}
static const char *scan_scene(Addresses *out) {
    uint32_t submit = unique(QUEUE_SUBMIT);
    if (!submit) return "draw queue submit signature is missing or ambiguous";
    uint32_t enqueue = relative(submit + 0x3a, 1);
    if (enqueue != relative(submit + 0x57, 1) || !matches(enqueue, QUEUE_CALLBACK))
        return "draw queue callback contract changed";
    uint32_t sort = relative(submit + 0x5f, 1);
    uint32_t execute = relative(submit + 0x84, 1);
    if (!matches(sort, QUEUE_SORT) || !matches(execute, QUEUE_EXECUTE)) return "draw queue sort/execute contract changed";
    uint32_t consume = relative(execute + 0xd, 1);
    if (!matches(consume, QUEUE_CONSUME)) return "draw queue flush-before-callback contract changed";
    uint32_t begin = relative(submit + 0x30, 3);
    if (!matches(begin, BEGIN_CALLBACK)) return "draw scene begin callback changed";
    uint32_t setup = relative(begin + 0x4a, 1);
    if (!matches(setup, SCENE_SETUP)) return "draw scene layout changed";
    uint32_t factory = unique(RTV_CREATE);
    if (!factory) return "render target view format contract changed";
    Addresses found = {0};
    found.composite = unique(UI_COMPOSITE);
    uint32_t postAgain = 0, compositeSwap = 0;
    if (!found.composite || !PE_READ(found.composite + 0x114, found.renderPostOffset) ||
        !PE_READ(found.composite + 0x248, postAgain) || !PE_READ(found.composite + 0x46, compositeSwap) ||
        found.renderPostOffset != postAgain || !found.renderPostOffset || found.renderPostOffset > 4096)
        return "native UI composition/scene target contract changed";
    uint32_t nativeEnqueue = unique(NATIVE_ENQUEUE), indexAgain = 0;
    if (!nativeEnqueue || relative(found.composite + 0x4b0, 1) != nativeEnqueue ||
        !PE_READ(nativeEnqueue + 0x23, found.queueIndexOffset) || !PE_READ(nativeEnqueue + 0x4e, indexAgain) ||
        !PE_READ(nativeEnqueue + 0x5e, found.queuesOffset) || found.queueIndexOffset != indexAgain || !found.queueIndexOffset ||
        found.queueIndexOffset > 4096 || !found.queuesOffset || found.queuesOffset > 4096)
        return "native UI composition queue layout changed";
    found.submit = submit;
    found.enqueue = enqueue;
    found.pixelFormat = relative(factory + 0x64, 1);
    found.renderViewVtable = vtable(".?AVCGRenderTargetView@DLCG3@@");
    found.textureVtable = vtable(".?AVCGTexture2D@DLCG3@@");
    if (!found.pixelFormat || !found.renderViewVtable || !found.textureVtable)
        return "render target RTTI/format converter is missing";
    if (!PE_READ(setup + 0x4c, found.swapChainsOffset) || !PE_READ(setup + 0xfe, found.viewportOffset) ||
        !PE_READ(consume + 0x25, found.contextEnvironmentOffset))
        return "draw scene operands are truncated";
    if (compositeSwap != found.swapChainsOffset) return "native UI compositor uses a different swap-chain layout";
    // The consumer's batched flush forwards through two small engine thunks.
    uint32_t flush = relative(consume + 0xb2, 1);
    if (!matches(flush, "48 8B 49 ?? E9 ?? ?? ?? ??")) return "draw queue backend forwarding changed";
    uint8_t backend = 0;
    if (!PE_READ(flush + 3, backend)) return "draw queue backend operand is truncated";
    uint32_t batch = relative(flush + 4, 1);
    for (int i = 0; i < 4 && batch; ++i) {
        uint8_t opcode = 0;
        if (!PE_READ(batch, opcode) || opcode != 0xe9) break;
        batch = relative(batch, 1);
    }
    uint8_t queue = 0;
    if (!batch || !matches(batch + 0x3d, "48 8B 41 ?? 48 89 45 C0 41 8B D8") ||
        !matches(batch + 0x229, "48 8B 07 4D 8B C7 8B D3 48 8B CF FF 50 50") || !PE_READ(batch + 0x40, queue))
        return "native ExecuteCommandLists contract changed";
    found.backendOffset = backend;
    found.queueOffset = queue;
    if (!found.swapChainsOffset || found.swapChainsOffset > 4096 || !found.viewportOffset || found.viewportOffset > 4096 ||
        found.contextEnvironmentOffset > 16384 || !backend || !queue)
        return "draw scene offsets are out of range";
    *out = found;
    return NULL;
}

typedef struct {
    uint32_t start, end, root, unwind;
} range_t;
static range_t *ranges;
static size_t nr;
static uint32_t functions[Count];
static range_t *lookup(uint32_t a) {
    size_t lo = 0, hi = nr;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (ranges[mid].start > a)
            hi = mid;
        else if (ranges[mid].end <= a)
            lo = mid + 1;
        else
            return ranges + mid;
    }
    return NULL;
}
static uint32_t root(uint32_t a) {
    range_t *p = lookup(a);
    return p ? p->root : 0;
}
static bool load_ranges(void) {
    image_section_t pd = get_image_section(pe, length, ".pdata");
    nr = 0;
    if (pd.size < 12) return false;
    ranges = calloc(pd.size / 12, sizeof(*ranges));
    if (!ranges) return false;
    for (size_t i = 0; i + 12 <= pd.size; i += 12) {
        RUNTIME_FUNCTION fn;
        memcpy(&fn, pd.base + i, 12);
        if (fn.BeginAddress >= fn.EndAddress || fn.BeginAddress < rva(text_section.base) ||
            fn.EndAddress > rva(text_section.base) + text_section.size)
            continue;
        if (nr && ranges[nr - 1].end > fn.BeginAddress) return false;
        ranges[nr++] = (range_t){fn.BeginAddress, fn.EndAddress, 0, fn.UnwindData};
    }
    for (size_t i = 0; i < nr; i++) {
        range_t *p = &ranges[i];
        for (int j = 0; p && j < 16; j++) {
            uint8_t h[4];
            if (!p->unwind || !PE_READ(p->unwind, h)) break;
            if (!(h[0] & 32)) {
                ranges[i].root = p->start;
                break;
            }
            uint32_t next = 0;
            if (!PE_READ(p->unwind + 4 + ((h[2] + 1) & ~1) * 2, next)) break;
            if (next == p->start) {
                ranges[i].root = next;
                break;
            }
            p = lookup(next);
        }
    }
    size_t merged = 0;
    for (size_t i = 0; i < nr; i++) {
        if (merged && ranges[merged - 1].root && ranges[merged - 1].root == ranges[i].root &&
            ranges[merged - 1].end == ranges[i].start)
            ranges[merged - 1].end = ranges[i].end;
        else
            ranges[merged++] = ranges[i];
    }
    nr = merged;
    return nr > 0;
}
static uint32_t scan_next(uint32_t start, uint32_t end, const char *pat) {
    return start >= end || end > length ? 0 : rva(sig_scan(pe + start, end - start, pat));
}
#define EACH(h, p)                                                                                                             \
    for (uint32_t h = scan_next(rva(text_section.base), rva(text_section.base) + (uint32_t)text_section.size, p); h;           \
         h = scan_next(h + 1, rva(text_section.base) + (uint32_t)text_section.size, p))
static uint32_t local_hit(uint32_t entry, const char *p, bool single) {
    uint32_t hit = 0;
    if (!entry) return 0;
    for (size_t i = 0; i < nr; i++)
        if (ranges[i].root == entry) {
            uint32_t a = scan_next(ranges[i].start, ranges[i].end, p);
            if (!a) continue;
            if (!single) return a;
            if (hit || scan_next(a + 1, ranges[i].end, p)) return 0;
            hit = a;
        }
    return hit;
}
#define HIT(role, p) local_hit(functions[role], p, true)
#define HAS(role, p) local_hit(functions[role], p, false)
#define COMMON "48 8B 0D ?? ?? ?? ?? 48 85 C9 0F 84 ?? ?? ?? ?? 45 33 C0 BA 8D 00 00 00 E8 ?? ?? ?? ??"
#define PIECE "48 8B 0D ?? ?? ?? ?? 45 33 C0 41 8D 50 58 E8 ?? ?? ?? ??"
static const char *find_functions(void) {
    memset(functions, 0, sizeof functions);
    for (size_t i = 0; i < _countof(RULES); i++) {
        const struct Rule *rule = &RULES[i];
        int role = rule->role;
        EACH(hit, rule->a) {
            uint32_t entry = role == EventStorage ? hit : root(hit);
            if (!entry) continue;
            if (!rule->b) {
                if (entry != hit) continue;
            } else if (!local_hit(entry, rule->b, false))
                continue;
            if (role == CommonParam && !local_hit(entry, COMMON, false)) continue;
            if (role == PieceParam && !local_hit(entry, PIECE, false)) continue;
            if (functions[role] && functions[role] != entry) return "ambiguous";
            functions[role] = entry;
        }
    }
    for (int i = 0; i < Count; i++)
        if (!functions[i]) return ROLE_NAMES[i];
    return NULL;
}
static bool calls(int from, int to) {
    for (size_t i = 0; i < _countof(RULES); i++) {
        const struct Rule *rule = &RULES[i];
        if (rule->role != from || rule->b || !matches(functions[from], rule->a)) continue;
        for (const char *p = rule->a; (p = strstr(p, "E8 ?? ?? ?? ??")) != NULL; p += 3)
            if (!((p - rule->a) % 3) && relative(functions[from] + (uint32_t)((p - rule->a) / 3), 1) == functions[to])
                return true;
    }
    return false;
}
static bool uses_table(uint32_t fn, uint32_t vt) {
    if (!fn || !vt) return false;
    for (size_t i = 0; i < nr; i++)
        if (ranges[i].root == fn)
            for (uint32_t p = ranges[i].start; p + 7 <= ranges[i].end; p++)
                if ((pe[p] == 0x48 || pe[p] == 0x4c) && pe[p + 1] == 0x8d && (pe[p + 2] & 0xc7) == 5 &&
                    rva(image_rel32(pe + p + 3, constants, 8)) == vt)
                    return true;
    return false;
}

// Verify the two matching queue passes around dispatch, its caller and the
// status-4 branch immediately after the final join. Other joins run inside jobs.
static bool scan_frame(GameBindings *g) {
    uint32_t gate = unique(
        "48 89 5C 24 08 57 48 83 EC 30 80 79 38 00 49 8B F8 48 8B D9 75 63 48 8B 49 10 E8 ?? ?? ?? ?? "
        "48 8B 4B 28 48 85 C9 74 05 E8 ?? ?? ?? ?? F3 0F 10 47 08 F3 0F 11 05 ?? ?? ?? ?? 48 8B 4B 40 "
        "C6 43 38 01 48 85 C9 74 17 48 8B 01 41 83 C9 FF 4C 8B 43 48 48 8B 53 50 48 89 7C 24 20 FF 50 28 "
        "C6 43 38 00 48 8B 4B 18 E8 ?? ?? ?? ?? 48 8B 4B 28 48 85 C9 74 05 E8 ?? ?? ?? ?? 48 8B 5C 24 40 48 83 C4 30 5F C3");
    if (!gate || root(gate) != gate || !relative(gate, 27) || !relative(gate, 41) ||
        relative(gate, 27) != relative(gate, 103) || relative(gate, 41) != relative(gate, 117)) return false;
    uint32_t outer = unique("40 53 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 8B DA 48 8B 0D ?? ?? ?? ?? 48 85 C9 75 2E");
    uint32_t shim = relative(outer, 80);
    if (!outer || !matches(outer + 76, "48 8B D3 E8") || !matches(shim, "4C 8B C2 E9") || relative(shim, 4) != gate) return false;
    uint32_t call = unique(
        "49 8B CD E8 ?? ?? ?? ?? 49 8B 44 24 78 83 78 1C 04 75 1C C7 40 20 00 00 00 00 C7 40 24 00 00 00 00 "
        "C7 40 1C 00 00 00 00 C7 40 18 FF FF FF FF");
    uint32_t join = relative(call, 4);
    if (!call || !root(call) || !matches(join, "40 56 48 83 EC 20 80 79 30 00 48 8B F1 0F 84 A4 00 00 00") ||
        root(join) != join || !matches(join + 64, "48 8B 5E 18 4A 8B 0C 03 0F B6 51 32 84 D2 75 6D") ||
        !matches(join + 0x100, "41 FF 50 08 E9 27 FF FF FF 40 88 6B 32 E9 1E FF FF FF")) return false;
    uint32_t finish = unique(
        "40 57 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 48 48 89 6C 24 50 48 89 74 24 58 48 8B F9 "
        "48 81 C1 E0 00 00 00 48 8B 01 FF 50 28 48 8B 8F C8 00 00 00");
    if (!finish || root(finish) != finish ||
        !local_hit(finish, "48 8B 8F D0 00 00 00 48 85 C9", true)) return false;
    g->scheduler = gate;
    g->join = join;
    g->joined = call + 8;
    g->fileFinish = finish;
    return true;
}
static const char *scan_game(GameBindings *out) {
    const char *failure = find_functions();
    if (failure) return failure;
    if (!calls(Submit, Allocate) || !calls(Allocate, PendingInsert) || !calls(Allocate, Retire) || !calls(Flush, Enqueue) ||
        !calls(Complete, Cleanup) || !calls(Convert, LegacyLookup))
        return "call graph";
    GameBindings g = {.submit = functions[Submit], .flush = functions[Flush]};
    g.menu = global_at(unique("48 8B 0D ?? ?? ?? ?? 48 8B 49 08 E8 ?? ?? ?? ?? 48 8B D0 48 8B CE E8"));
    g.gameData = global_at(unique("48 8B 05 ?? ?? ?? ?? 48 85 C0 74 05 48 8B 40 58 C3 C3"));
    g.eventFlags = global_at(unique("48 8B 3D ?? ?? ?? ?? 48 85 FF ?? ?? 32 C0 E9"));
    g.field = global_at(
        unique("48 8B 0D ?? ?? ?? ?? 48 ?? ?? ?? 44 0F B6 61 ?? E8 ?? ?? ?? ?? 48 63 87 ?? ?? ?? ?? 48 ?? ?? ?? 48 85 C0"));
    g.manager = global_at(HIT(Cancel, "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 48 8B 82 40 01 00 00"));
    uint32_t retire_owner = global_at(HIT(Complete, "48 8B 05 ?? ?? ?? ?? 0F B7 D1 4C 8B 00 49 8B 40 50 48 C1 E9 10"));
    uint32_t release =
        HIT(Cleanup, "48 8B 1D ?? ?? ?? ?? 48 8B D7 48 8B CB E8 ?? ?? ?? ?? 48 8B 57 28 48 8B 0B E8 ?? ?? ?? ??");
    g.allocator = global_at(HIT(AllocatorAnchor, "4C 8B 05 ?? ?? ?? ?? 4C 89 45 B7 41 8D 54 24 08 B9 B0 00 00 00"));
    if (!g.menu || !g.gameData || !g.eventFlags || !g.field || !g.manager || !g.allocator || !retire_owner ||
        global_at(release) != retire_owner || relative(release + 25, 1) != functions[Retire] ||
        g.allocator != global_at(HIT(AllocatorAnchor, "48 8B 0D ?? ?? ?? ?? 48 89 4D 97 4C 89 6D 8F")))
        return "globals";
    uint32_t common = HIT(CommonParam, COMMON), piece = HIT(PieceParam, PIECE);
    g.repository = global_at(common);
    uint32_t getter = common ? relative(common + 24, 1) : 0;
    if (!g.repository || !piece || g.repository != global_at(piece) || getter != relative(piece + 14, 1) ||
        !matches(getter, "81 FA ?? ?? ?? ?? 7D 24 48 63 D2 48 8D 04 D2 44 3B 84 C1 80 00 00 00 73 13 41 8B C0 48 8D 14 D2 48 "
                         "03 D0 48 8B 84 D1 88 00 00 00 C3 33 C0 C3"))
        return "repository";
    ERGameLayout *l = &g.layout;
    l->size = sizeof *l;
    l->repositoryGroups = value(getter, 2, false);
    if (l->repositoryGroups <= 141 || l->repositoryGroups > 4096 ||
        !uses_table(functions[ViewCtor], vtable(".?AVWorldMapViewModel@CS@@")) ||
        !uses_table(functions[GraceCtor], vtable(".?AVWorldMapWarpPinData@CS@@")))
        return "map RTTI";
    uint32_t creator = 0;
    EACH(a, "48 83 BB ?? ?? ?? ?? 00 75 ?? 4C 8B 05 ?? ?? ?? ?? 4C 89 44 24 40 BA 08 00 00 00 B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 "
            "89 44 24 48 48 85 C0 74 ?? 48 8B 93 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 90 48 89 83 ?? ?? ?? ??") {
        if (relative(a + 57, 1) != functions[ViewCtor]) continue;
        if (creator || value(a, 3, false) != value(a, 66, false) || value(a, 28, false) < 0x3c8) return "creation";
        creator = root(a);
        l->ownerViewOffset = value(a, 3, false);
    }
    if (!creator || !l->ownerViewOffset || l->ownerViewOffset > 4096) return "view";
    const char *const owner_patterns[] = {"48 8B 4B ?? 48 85 C9 74 05 E8 ?? ?? ?? ?? 48 8B 4B 08 E8 ?? ?? ?? ??",
                                          "48 8B 8B ?? ?? ?? ?? 48 85 C9 74 05 E8 ?? ?? ?? ?? 48 8B 4B 08 E8 ?? ?? ?? ??"};
    for (int i = 0; i < 2; i++)
        EACH(p, owner_patterns[i]) {
            if (relative(p + (i ? 12 : 9), 1) != creator) continue;
            uint32_t off = value(p, 3, !i);
            if (l->menuOwnerOffset && off != l->menuOwnerOffset) return "owner";
            l->menuOwnerOffset = off;
        }
    uint32_t menu_vt = vtable(".?AVCSMenuManImp@CS@@");
    EACH(p, "40 88 BB ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 48 89 BB ?? ?? ?? ??") {
        if (!uses_table(root(p), menu_vt)) continue;
        if (l->menuInfoOffset) return "menu";
        l->menuInfoOffset = value(p, 10, false);
        uint32_t ctor = relative(p + 14, 1);
        if (!ctor) return "screen";
        uint32_t a = scan_next(ctor, ctor + 49, "66 89 41 ??");
        uint32_t b = scan_next(ctor, ctor + 49, "66 89 81 ?? ?? ?? ??");
        if (!a && !b) return "screen";
        l->screenStateOffset = l->menuInfoOffset + value(a ? a : b, 3, a != 0);
    }
    if (l->menuOwnerOffset < 0x38 || l->menuOwnerOffset > 0xb8 || !l->menuInfoOffset ||
        l->screenStateOffset < l->menuInfoOffset || l->screenStateOffset > 4096)
        return "loading";
    uint32_t stride = HAS(ViewCtor, "48 69 D7 ?? ?? ?? ?? 48 03 53 08");
    if (!stride) stride = HAS(ViewCtor, "48 69 D6 ?? ?? ?? ?? 48 03 57 08");
    l->graceStride = value(stride, 3, false);
    uint32_t normal = HAS(GraceCtor, "C6 86 ?? ?? ?? ?? 00 C7 86 ?? ?? ?? ?? FF FF FF FF C6 86 ?? ?? ?? ?? 01");
    l->graceNormalOffset =
        normal ? value(normal, 19, false)
               : value(HAS(GraceCtor, "41 C6 86 ?? ?? ?? ?? 00 41 C7 86 ?? ?? ?? ?? FF FF FF FF 41 C6 86 ?? ?? ?? ?? 01"), 22,
                       false);
    if (l->graceStride < 0x2d0 || l->graceStride > 4096 || l->graceNormalOffset + 8 != l->graceStride) return "grace";
    l->alternateIcons = !!HAS(GraceCtor, "89 86 C8 02 00 00");
    l->mapMask = HAS(ViewCtor, "BA 3D 00 00 00 44 8D 4A 03 44 8D 42 DF") ? 7 : 3;
    uint32_t reveal = HIT(ViewCtor, "0F B6 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 07");
    if (!reveal) reveal = HIT(ViewCtor, "0F B6 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 03");
    g.reveal = global_at(reveal);
    if (l->alternateIcons != !!HAS(GraceCtor, "89 86 08 03 00 00") || !HAS(ViewCtor, "BA 3C 00 00 00 44 8D 4A 04 44 8D 42 E0"))
        return "map layout";
    uint32_t inc = HAS(ViewCtor, "48 81 43 10 ?? ?? ?? ??");
    if (!inc) inc = HAS(ViewCtor, "48 81 47 10 ?? ?? ?? ??");
    if (l->graceStride != value(inc, 4, false)) return "grace stride";
    if (!g.reveal || relative(reveal + 7, 1) != functions[PieceMasks]) return "map pieces";
    if (!HAS(Player, "89 47 14 C7 47 24 FF FF FF FF")) return "player raw/map";
    if (!HAS(Player, "48 89 47 28 89 4F 24") && !HAS(Player, "48 89 47 28 89 5F 24")) return "player XY";
    if (!HAS(Player, "80 7F 17 0C 0F 94 C0 88 47 30")) return "player underground";
    if (!HAS(Player, "F3 0F 11 4F 34") && !HAS(Player, "F3 0F 11 47 34")) return "player angle";
    if (!HAS(Death, "48 8D 97 AC 00 00 00 E8 ?? ?? ?? ??")) return "death XY";
    if (!HAS(Death, "88 97 A9 00 00 00 44 89 BF B4 00 00 00") && !HAS(Death, "88 8F A9 00 00 00 44 89 BF B4 00 00 00"))
        return "death validity/map";
    if (!HAS(Death, "8B 91 78 02 00 00")) return "death home map";
    if (!HAS(MarkerSaveBind, "48 89 51 08 48 89 59 10")) return "beacon slots/capacity";
    if (!HAS(MarkerSaveBind, "49 83 7E 40 00")) return "beacon active count";
    if (!HAS(MarkerAdd, "48 C1 E0 04") && !HAS(MarkerAdd, "48 C1 FB 04")) return "beacon record stride";
    if (!HAS(MarkerNumber, "48 63 4F 18 48 03 C9 48 8B 47 10 0F B6 54 C8 0D")) return "beacon icon";
    if (!HAS(MarkerNumber, "44 8B 47 18 41 FF C0")) return "beacon slot number";
    if (!HAS(MarkerListAdd,
             "88 54 24 44 49 8B 00 48 89 44 24 3C 44 88 4C 24 45 48 8D 54 24 38 E8 ?? ?? ?? ?? 8B F0 85 C0"))
        return "beacon record";
    if (!HAS(MarkerBind, "48 89 51 38 48 83 C1 08 E8 ?? ?? ?? ??")) return "beacon save binding";
    if (!HAS(ViewCtor, "49 8D 8F 00 03 00 00 E8 ?? ?? ?? ??") && !HAS(ViewCtor, "49 8D 8E 00 03 00 00 E8 ?? ?? ?? ??"))
        return "beacon view binding";
    uint32_t limit = HAS(MarkerPlace, "FF C0 39 05 ?? ?? ?? ??");
    if (!limit) return "beacon limit";
    if (!HAS(MarkerPlace, "41 B9 01 00 00 00")) return "beacon numbered icon";
    if (!HAS(MarkerSaveCtor, "41 B8 0A 00 00 00 48 8D 8F ?? ?? ?? ?? E8 ?? ?? ?? ??")) return "beacon reserved slots";
    if (!HAS(Death, "48 3B 9F 80 02 00 00") && !HAS(Death, "48 39 9F 80 02 00 00")) return "converter count";
    if (!HAS(Death, "4C 8D A7 F8 00 00 00")) return "converter array";
    if (!HAS(Death, "48 83 C6 30")) return "converter stride";
    if (!HAS(GraceCtor, "41 0F 10 06 0F 11 86 38 02 00 00") && !HAS(GraceCtor, "41 0F 10 07 41 0F 11 86 38 02 00 00"))
        return "grace identity";
    if (!HAS(GraceCtor, "89 86 48 02 00 00") && !HAS(GraceCtor, "41 89 86 48 02 00 00")) return "grace base icon";
    if (!HAS(GraceCtor, "89 86 88 02 00 00") && !HAS(GraceCtor, "41 89 86 88 02 00 00")) return "grace forbidden icon";
    uint32_t *maximum = image_rel32(pe + limit + 4, data_section, 4);
    if (!maximum || *maximum != 5) return "beacon capacity";
    uint32_t call = HIT(Allocate, "49 8B CF E8 ?? ?? ?? ?? 48 85 C0 75 12");
    uint32_t factory = call ? relative(call + 3, 1) : 0;
    if (!factory || relative(factory + 0x59, 1) != functions[RequestInit] ||
        !matches(
            factory,
            "40 57 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 40 48 89 74 24 58 48 8B F1 48 8B 3D ?? ?? ?? ?? 48 89 7C "
            "24 48 4C 8B C7 BA 08 00 00 00 B9 10 01 00 00 E8 ?? ?? ?? ?? 48 89 44 24 50 48 85 C0 74 0D 48 8B C8 E8 ?? ?? ?? ?? "
            "48 8B D8 EB 02 33 DB 48 8B D6 48 8B CB E8 ?? ?? ?? ?? 84 C0 75 22 48 85 DB 74 19 4C 8B 03 33 D2 48 8B CB 41 FF 50 "
            "30 4C 8B 07 48 8B D3 48 8B CF 41 FF 50 68 33 C0 EB 03 48 8B C3 48 8B 5C 24 40 48 8B 74 24 58 48 83 C4 30 5F C3"))
        return "request factory";
    if (!scan_frame(&g)) return "frame or file lifetime";
    *out = g;
    return NULL;
}
const char *overlay_scan(uint8_t *image, size_t size, uintptr_t base, Addresses *scene, GameBindings *game) {
    pe = image;
    length = size;
    image_base = base;
    *scene = (Addresses){0};
    *game = (GameBindings){0};
    text_section = get_image_section(pe, size, ".text");
    data_section = get_image_section(pe, size, ".data");
    constants = get_image_section(pe, size, ".rdata");
    if (!text_section.size || !data_section.size || !constants.size || size > INT32_MAX) return "PE";
    const char *error = scan_scene(scene);
    if (error) return error;
    error = load_ranges() ? scan_game(game) : "unwind";
    free(ranges);
    ranges = NULL;
    return error;
}
