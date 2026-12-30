#pragma once
#include <er_overlay/keys.h>
#include <stdbool.h>
#include <stdio.h>
#include <wchar.h>

static inline FILE *open_ini(HMODULE module, const wchar_t *name, wchar_t folder[1024]) {
    DWORD n = GetModuleFileNameW(module, folder, 1024);
    if (!n || n >= 1024) return NULL;
    wchar_t *slash = wcsrchr(folder, '\\');
    if (!slash) return NULL;
    if ((size_t)(slash + 1 - folder) + wcslen(name) >= 1024) return NULL;
    wcscpy(slash + 1, name);
    FILE *f = _wfopen(folder, L"r");
    slash[1] = 0;
    return f;
}

typedef struct {
    char section[128], line[4096];
    bool started;
} overlay_ini;

static inline bool next_option(FILE *f, overlay_ini *ini, char **key, char **value) {
    while (f && fgets(ini->line, sizeof ini->line, f)) {
        char *k = ini->line;
        if (!ini->started && !strncmp(k, "\xef\xbb\xbf", 3)) k += 3;
        ini->started = true;
        if (!feof(f) && !strchr(ini->line, '\n')) {
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') {}
            if (*er_overlay_trim_(k) == '[') *ini->section = 0;
            continue;
        }
        k = er_overlay_trim_(k);
        if (!*k || *k == '#' || *k == ';') continue;
        if (*k == '[') {
            char *end = strchr(k, ']');
            *ini->section = 0;
            if (end) {
                *end = 0;
                char *name = er_overlay_trim_(k + 1);
                if (strlen(name) < sizeof ini->section) strcpy(ini->section, name);
            }
            continue;
        }
        char *v = strchr(k, '=');
        if (!v) continue;
        *v++ = 0;
        *key = er_overlay_trim_(k);
        *value = er_overlay_trim_(v);
        return true;
    }
    return false;
}
