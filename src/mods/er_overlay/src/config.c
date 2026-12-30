#include "internal.h"
#include <er_overlay/keys.h>
#include <ini.h>
#include <winver.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>

wchar_t font_face[LF_FACESIZE] = L"Segoe UI";
float font_size = 20;
unsigned stop_key;
static bool console;
static wchar_t font_file[1024], language[32], folder[1024];
static uint64_t version;
static int option(void *unused, const char *section, const char *name, const char *v) {
    if (!_stricmp(section, "common")) {
        if (!_stricmp(name, "console")) console = !_stricmp(v, "true") || !strcmp(v, "1");
        if (!_stricmp(name, "font_size")) {
            float size = strtof(v, NULL);
            if (size >= 1 && size <= 256) font_size = size;
        }
        if (!_stricmp(name, "font_face") && *v) MultiByteToWideChar(CP_UTF8, 0, v, -1, font_face, LF_FACESIZE);
        if (!_stricmp(name, "font")) MultiByteToWideChar(CP_UTF8, 0, v, -1, font_file, _countof(font_file));
        if (!_stricmp(name, "language")) MultiByteToWideChar(CP_UTF8, 0, v, -1, language, _countof(language));
    } else if (!_stricmp(section, "input") && !_stricmp(name, "unload"))
        stop_key = er_overlay_chord(v);
    return 1;
}
void configure(HMODULE module) {
    wchar_t path[1024];
    DWORD n = GetModuleFileNameW(module, folder, _countof(folder));
    if (!n || n >= _countof(folder)) return;
    wchar_t *name = wcsrchr(folder, '\\');
    if (!name) return;
    name[1] = 0;
    if (swprintf(path, _countof(path), L"%lser_overlay.ini", folder) > 0) {
        FILE *f = _wfopen(path, L"r");
        if (f) {
            ini_parse_file(f, option, NULL);
            fclose(f);
        }
    }
    if (console && AllocConsole()) freopen("CONOUT$", "w", stderr);
    if (*font_file) {
        if (font_file[1] == ':' || font_file[0] == '\\')
            AddFontResourceExW(font_file, FR_PRIVATE, NULL);
        else if (swprintf(path, _countof(path), L"%ls%ls", folder, font_file) > 0)
            AddFontResourceExW(path, FR_PRIVATE, NULL);
    }
    n = GetModuleFileNameW(NULL, path, _countof(path));
    if (!n || n >= _countof(path)) return;
    DWORD size = GetFileVersionInfoSizeW(path, NULL);
    void *buf = size ? malloc(size) : NULL;
    VS_FIXEDFILEINFO *info;
    UINT bytes;
    if (buf && GetFileVersionInfoW(path, 0, size, buf) && VerQueryValueW(buf, L"\\", (void **)&info, &bytes) &&
        bytes >= sizeof *info)
        version = ((uint64_t)info->dwFileVersionMS << 32) | info->dwFileVersionLS;
    free(buf);
}
void report(const char *message) {
    OutputDebugStringA(message);
    if (console) fprintf(stderr, "[er_overlay] %s\n", message);
}
static void *steam_apps(HMODULE steam) {
    if (!steam) return NULL;
    void *(*get)(void) = (void *)GetProcAddress(steam, "SteamAPI_SteamApps_v008");
    if (!get) get = (void *)GetProcAddress(steam, "SteamAPI_SteamApps_v007");
    return get ? get() : NULL;
}
const wchar_t *game_language(void) {
    if (*language) return language;
    HMODULE steam = GetModuleHandleW(L"steam_api64.dll");
    void *apps = steam_apps(steam);
    if (!apps) return L"engUS";
    const char *(*get)(void *) = (void *)GetProcAddress(steam, "SteamAPI_ISteamApps_GetCurrentGameLanguage");
    const char *s = get ? get(apps) : NULL;
    static const struct {
        const char *steam;
        const wchar_t *game;
    } langs[] = {{"german", L"deuDE"},   {"french", L"fraFR"},  {"italian", L"itaIT"},    {"japanese", L"jpnJP"},
                 {"koreana", L"korKR"},  {"polish", L"polPL"},  {"portuguese", L"porBR"}, {"brazilian", L"porBR"},
                 {"russian", L"rusRU"},  {"latam", L"spaAR"},   {"spanish", L"spaES"},    {"thai", L"thaTH"},
                 {"schinese", L"zhoCN"}, {"tchinese", L"zhoTW"}};
    if (s)
        for (unsigned i = 0; i < _countof(langs); i++)
            if (!strcmp(s, langs[i].steam)) return langs[i].game;
    return L"engUS";
}
bool dlc_installed(void) {
    HMODULE steam = GetModuleHandleW(L"steam_api64.dll");
    void *apps = steam_apps(steam);
    if (!apps) return false;
    bool (*has)(void *, uint32_t) = (void *)GetProcAddress(steam, "SteamAPI_ISteamApps_BIsDlcInstalled");
    return has && (has(apps, 2778580) || has(apps, 2778590));
}
uint64_t game_version(void) {
    return version;
}
const wchar_t *module_folder(void) {
    return folder;
}
