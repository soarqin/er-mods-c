#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <er_overlay/er_overlay_api.h>
#define CHECK(x)                                                                                                               \
    do {                                                                                                                       \
        if (!(x)) {                                                                                                            \
            fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                                                             \
            return 1;                                                                                                          \
        }                                                                                                                      \
    } while (0)
static void tick(void *user) {
    (*(unsigned *)user)++;
}
static void game_tick(void *user, float seconds) {
    (void)seconds;
    tick(user);
}
int wmain(int argc, wchar_t **argv) {
    CHECK(argc == 3);
    HMODULE core = LoadLibraryW(argv[1]);
    CHECK(core);
    CHECK(!GetModuleHandleW(L"minimap.dll"));
    er_overlay_api_get_t get = (er_overlay_api_get_t)GetProcAddress(core, "er_overlay_api_get");
    CHECK(get);
    const er_overlay_api_t *api = get();
    CHECK(api && api->api_version == 1 && api->size == sizeof *api);
    CHECK(!api->subscribe(NULL));
    er_overlay_client c = {.size = sizeof c};
    CHECK(!api->subscribe(&c));
    unsigned count = 0;
    c.user = &count;
    c.game_update = game_tick;
    c.size--;
    CHECK(!api->subscribe(&c));
    c.size++;
    CHECK(!api->visible() && !api->flag(5001));
    uint64_t id = api->subscribe(&c);
    CHECK(id);
    api->unsubscribe(id);
    api->unsubscribe(id);
    c.game_update = NULL;
    c.worker_update = tick;
    id = api->subscribe(&c);
    CHECK(id);
    api->unsubscribe(id);
    CHECK(LoadLibraryW(argv[2]));
    // Standalone test PE has no game signatures, so neither hook nor worker may run.
    Sleep(100);
    CHECK(!count);
    return 0;
}
