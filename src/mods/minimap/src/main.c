#include "map.h"
const er_overlay_api_t *api;
static DWORD WINAPI connect_overlay(void *arg) {
    HMODULE module = arg;
    wchar_t path[1024];
    DWORD n = GetModuleFileNameW(module, path, _countof(path));
    FILE *f = NULL;
    if (n && n < _countof(path)) {
        wchar_t *name = wcsrchr(path, '\\');
        if (name && (size_t)(name + 1 - path) + wcslen(L"minimap.ini") < _countof(path)) {
            wcscpy(name + 1, L"minimap.ini");
            f = _wfopen(path, L"r");
        }
    }
    read_config(f);
    if (f) fclose(f);
    HMODULE core = NULL;
    for (unsigned i = 0; i < 300 && !core; i++) {
        core = GetModuleHandleW(L"er_overlay.dll");
        if (!core) Sleep(100);
    }
    if (!core) {
        OutputDebugStringA("minimap: er_overlay.dll missing");
        return 1;
    }
    er_overlay_api_get_t get = (er_overlay_api_get_t)GetProcAddress(core, "er_overlay_api_get");
    api = get ? get() : NULL;
    if (!api || api->api_version < 1 || api->size < sizeof *api) return 1;
    er_overlay_client client = {ER_BELOW_UI, 0, NULL, update_map, draw_map};
    if (!api->subscribe(&client)) return 1;
    diagnostic("Registered minimap with er_overlay v%u\n", api->api_version);
    return 0;
}
BOOL WINAPI DllMain(HMODULE module, DWORD reason, void *reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)module,
                                &module))
            return FALSE;
        HANDLE thread = CreateThread(NULL, 0, connect_overlay, module, 0, NULL);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
