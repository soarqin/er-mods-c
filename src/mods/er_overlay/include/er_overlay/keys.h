#pragma once
#include <windows.h>
#include <string.h>
#include <ctype.h>
#define ER_KEY_IS(a, b) (!_stricmp(a, b))
static inline unsigned er_overlay_chord(const char *name) {
    char buffer[128];
    if (!name || strlen(name) >= sizeof buffer) return 0;
    strcpy(buffer, name);
    char *v = buffer;

    static const struct {
        const char *name;
        unsigned vk;
    } keys[] = {
#include "keys.inc"
    };
    unsigned mods = 0;
    char *plus;
    while (v[0] && v[1] && (plus = strchr(v, '+'))) {
        *plus = 0;
        if (ER_KEY_IS(v, "CTRL") || ER_KEY_IS(v, "CONTROL"))
            mods |= MOD_CONTROL;
        else if (ER_KEY_IS(v, "ALT"))
            mods |= MOD_ALT;
        else if (ER_KEY_IS(v, "SHIFT"))
            mods |= MOD_SHIFT;
        else if (ER_KEY_IS(v, "WIN"))
            mods |= MOD_WIN;
        else
            return 0;
        v = plus + 1;
    }
    if (ER_KEY_IS(v, "CTRL") || ER_KEY_IS(v, "CONTROL")) return (mods | MOD_CONTROL) << 8;
    if (ER_KEY_IS(v, "ALT")) return (mods | MOD_ALT) << 8;
    if (ER_KEY_IS(v, "WIN")) return (mods | MOD_WIN) << 8;
    if (ER_KEY_IS(v, "SHIFT")) return (mods | MOD_SHIFT) << 8;
    if (*v && !v[1] && isalnum((unsigned char)*v)) return (mods << 8) | toupper(*v);
    for (unsigned i = 0; i < _countof(keys); i++)
        if (ER_KEY_IS(v, keys[i].name)) return (mods << 8) | keys[i].vk;
    return 0;
}
#undef ER_KEY_IS
