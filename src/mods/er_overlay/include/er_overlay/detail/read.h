#pragma once
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static inline uint32_t read_u32(const void *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
static inline bool copy_at(uintptr_t a, void *p, size_t n) {
    SIZE_T got = 0;
    return a && ReadProcessMemory(GetCurrentProcess(), (void *)a, p, n, &got) && got == n;
}
#define READ(a, v) copy_at(a, &(v), sizeof(v))
static inline uintptr_t ptr(uintptr_t a) {
    uintptr_t p = 0;
    return READ(a, p) ? p : 0;
}

// Both native maps use the MSVC tree header. A successful miss returns a null node.
static inline bool find_map_node(uintptr_t head, unsigned key_offset, uint32_t key, uintptr_t *out) {
    *out = 0;
    if (!head) return false;
    uintptr_t node = ptr(head + 8);
    for (unsigned depth = 0; node && depth < 64; ++depth) {
        uint8_t nil;
        uint32_t value;
        if (!READ(node + 0x19, nil)) return false;
        if (nil) return true;
        if (!READ(node + key_offset, value)) return false;
        if (value == key) {
            *out = node;
            return true;
        }
        node = ptr(node + (value < key ? 0x10 : 0));
    }
    return false;
}
