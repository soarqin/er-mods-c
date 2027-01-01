#include "map.h"
#include <er_overlay/detail/ini.h>
const er_overlay_api_t *api;
static DWORD WINAPI connect_overlay(void *arg) {
    HMODULE module = arg;
    wchar_t folder[1024];
    FILE *f = open_ini(module, L"minimap.ini", folder);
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
    if (!api || api->api_version < 1 || api->size < sizeof *api) {
        diagnostic("Invalid er_overlay API table\n");
        return 1;
    }
    er_overlay_client client = {.size = sizeof client, .layer = ER_BELOW_UI,
                                .game_update = update_map, .worker_update = load_map_resources, .draw = draw_map};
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
