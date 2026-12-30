#include "internal.h"
#include <er_overlay/keys.h>
#include <ctype.h>
#include <stdio.h>
#include <wchar.h>

wchar_t font_face[LF_FACESIZE] = L"Segoe UI";
float font_size = 20;
unsigned stop_key;
static bool console;
static wchar_t font_file[1024];

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    return s;
}
static bool utf8_to_wide(const char *s, wchar_t *out, size_t cap) {
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (need <= 0 || (size_t)need > cap) return false;
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, (int)cap) > 0;
}
static void option(const char *section, const char *name, const char *v) {
    if (!_stricmp(section, "common")) {
        if (!_stricmp(name, "console")) console = !_stricmp(v, "true") || !strcmp(v, "1");
        if (!_stricmp(name, "font_size")) {
            char *end;
            float size = strtof(v, &end);
            if (end != v && !*end && isfinite(size) && size >= 1 && size <= 256) font_size = size;
        }
        if (!_stricmp(name, "font_face") && *v) utf8_to_wide(v, font_face, LF_FACESIZE);
        if (!_stricmp(name, "font")) {
            if (!*v)
                font_file[0] = 0;
            else
                utf8_to_wide(v, font_file, _countof(font_file));
        }
    } else if (!_stricmp(section, "input") && !_stricmp(name, "unload"))
        stop_key = er_overlay_chord(v);
}
void configure(HMODULE module) {
    wchar_t folder[1024], path[1024];
    DWORD n = GetModuleFileNameW(module, folder, _countof(folder));
    if (!n || n >= _countof(folder)) return;
    wchar_t *name = wcsrchr(folder, '\\');
    if (!name) return;
    name[1] = 0;
    if (swprintf(path, _countof(path), L"%lser_overlay.ini", folder) > 0) {
        FILE *f = _wfopen(path, L"r");
        if (f) {
            char section[64] = "", line[4096];
            bool first = true;
            while (fgets(line, sizeof line, f)) {
                size_t len = strlen(line);
                if (len == sizeof line - 1 && line[len - 1] != '\n') {
                    int ch;
                    while ((ch = fgetc(f)) != EOF && ch != '\n')
                        ;
                }
                char *k = line;
                if (first && !strncmp(k, "\xef\xbb\xbf", 3)) k += 3;
                first = false;
                k = trim(k);
                if (!*k || *k == '#' || *k == ';') continue;
                if (*k == '[') {
                    char *end = strchr(k, ']');
                    section[0] = 0;
                    if (end) {
                        *end = 0;
                        snprintf(section, sizeof section, "%s", trim(k + 1));
                    }
                    continue;
                }
                char *v = strchr(k, '=');
                if (!v) continue;
                *v++ = 0;
                option(section, trim(k), trim(v));
            }
            fclose(f);
        }
    }
    if (console && AllocConsole()) freopen("CONOUT$", "w", stderr);
    if (*font_file) {
        if (font_file[0] == '\\' || font_file[0] == '/' || font_file[1] == ':')
            AddFontResourceExW(font_file, FR_PRIVATE, NULL);
        else if (swprintf(path, _countof(path), L"%ls%ls", folder, font_file) > 0)
            AddFontResourceExW(path, FR_PRIVATE, NULL);
    }
}
void report(const char *message) {
    OutputDebugStringA(message);
    if (console) fprintf(stderr, "[er_overlay] %s\n", message);
}
