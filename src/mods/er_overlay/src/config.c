#include "internal.h"
#include <er_overlay/detail/ini.h>

wchar_t font_face[LF_FACESIZE] = L"Segoe UI";
float font_size = 20;
unsigned stop_key;
static bool console;
static wchar_t font_file[1024];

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
    wchar_t folder[1024];
    FILE *f = open_ini(module, L"er_overlay.ini", folder);
    if (!f) return;
    overlay_ini ini = {0};
    char *k, *v;
    while (next_option(f, &ini, &k, &v))
        option(ini.section, k, v);
    fclose(f);
    if (console && AllocConsole()) freopen("CONOUT$", "w", stderr);
    if (*font_file) {
        if (font_file[0] == '\\' || font_file[0] == '/' || font_file[1] == ':')
            AddFontResourceExW(font_file, FR_PRIVATE, NULL);
        else if (wcslen(folder) + wcslen(font_file) < _countof(folder))
            AddFontResourceExW(wcscat(folder, font_file), FR_PRIVATE, NULL);
    }
}
void report(const char *message) {
    OutputDebugStringA(message);
    if (console) fprintf(stderr, "[er_overlay] %s\n", message);
}
