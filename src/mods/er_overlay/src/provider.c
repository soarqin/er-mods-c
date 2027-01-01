#include "internal.h"
#include <process/image.h>
#include <string.h>
LONG stop_requested;
uintptr_t base;
GameBindings game;
Addresses scene;
static SRWLOCK clients_lock = SRWLOCK_INIT;
typedef struct subscription {
    er_overlay_client client;
    uint64_t token;
    struct subscription *next;
} subscription;
static subscription *clients;
static uint64_t serial;
/* Dispatch holds the shared lock across client code on all three paths.
 * Writers wait for callbacks, so no callback may change subscriptions. */
static uint64_t subscribe(const er_overlay_client *c) {
    if (!c || c->size != sizeof *c || (!c->draw && !c->game_update && !c->worker_update) ||
        (unsigned)c->layer > ER_ABOVE_UI) return 0;
    subscription *node = malloc(sizeof *node);
    if (!node) return 0;
    node->client = *c;
    AcquireSRWLockExclusive(&clients_lock);
    subscription **p = &clients;
    while (*p && (*p)->client.priority <= c->priority)
        p = &(*p)->next;
    node->next = *p;
    *p = node;
    uint64_t id = node->token = ++serial;
    ReleaseSRWLockExclusive(&clients_lock);
    return id;
}
static void unsubscribe(uint64_t id) {
    AcquireSRWLockExclusive(&clients_lock);
    for (subscription **p = &clients; *p; p = &(*p)->next) {
        if ((*p)->token == id) {
            subscription *old = *p;
            *p = old->next;
            free(old);
            break;
        }
    }
    ReleaseSRWLockExclusive(&clients_lock);
}
void draw_clients(er_layer layer, float w, float h) {
    AcquireSRWLockShared(&clients_lock);
    for (subscription *n = clients; n; n = n->next) {
        er_overlay_client *c = &n->client;
        if (c->draw && c->layer == layer) {
            c->draw(c->user, w, h);
            end_panel(1, 0, 0);
        }
    }
    ReleaseSRWLockShared(&clients_lock);
}
unsigned draw_layers(void) {
    unsigned layers = 0;
    AcquireSRWLockShared(&clients_lock);
    for (subscription *n = clients; n; n = n->next)
        if (n->client.draw) layers |= 1u << n->client.layer;
    ReleaseSRWLockShared(&clients_lock);
    return layers;
}
static const ERGameLayout *layout(void) {
    return &game.layout;
}
static LONG shown;
static __declspec(thread) bool sampling;
static bool cached_visible(void) {
    return InterlockedCompareExchange(&shown, 0, 0) && frames_running();
}
static bool sample_map(ERMapState *s, float *camera) {
    return sampling && map_state(s, camera);
}
static bool sample_flag(uint32_t id) {
    return sampling && flag(id);
}
static bool sample_rows(uint32_t group, er_row_fn fn, void *user) {
    return sampling && rows(group, fn, user);
}
void game_clients(float delta_seconds) {
    bool available = visible();
    begin_map_frame(available);
    InterlockedExchange(&shown, available);
    AcquireSRWLockShared(&clients_lock);
    sampling = true;
    for (subscription *n = clients; n; n = n->next)
        if (n->client.game_update) n->client.game_update(n->client.user, delta_seconds);
    sampling = false;
    ReleaseSRWLockShared(&clients_lock);
}
/* Available before the worker finishes scanning. Keep the version, size and
 * bindings in sync with er_overlay_api.h and ../API.md. */
__declspec(dllexport) const er_overlay_api_t *er_overlay_api_get(void) {
    static const er_overlay_api_t api = {
        .api_version = 1,
        .size = sizeof api,
        .subscribe = subscribe,
        .unsubscribe = unsubscribe,
        .map_state = sample_map,
        .visible = cached_visible,
        .layout = layout,
        .flag = sample_flag,
        .rows = sample_rows,
        .request = request,
        .poll = poll,
        .release = release_file,
        .generation = generation,
        .dds = dds,
        .rgba = rgba,
        .retire = retire,
        .quad = quad,
        .begin_panel = begin_panel,
        .end_panel = end_panel,
        .key = key,
        .text = label,
    };
    return &api;
}
static DWORD WINAPI run(void *module) {
    configure(module);
    size_t size = 0;
    base = (uintptr_t)get_module_image_base(NULL, &size);
    const char *err = overlay_scan((void *)base, size, base, &scene, &game);
    if (err) {
        report(err);
        if (!scene.submit) {
            stop_frames();
            return 1;
        }
    }
    if (!install_hooks()) {
        stop_frames();
        report("er_overlay: cannot install overlay hooks");
        return 1;
    }
    report("UI_SCENE ready");
    while (!InterlockedCompareExchange(&stop_requested, 0, 0)) {
        ULONGLONG start = GetTickCount64();
        AcquireSRWLockShared(&clients_lock);
        for (subscription *n = clients; n; n = n->next)
            if (n->client.worker_update) n->client.worker_update(n->client.user);
        ReleaseSRWLockShared(&clients_lock);
        ULONGLONG ms = GetTickCount64() - start;
        Sleep(ms >= 16 ? 1 : 16 - (DWORD)ms);
    }
    stop_hooks();
    stop_renderer();
    report("Overlay stopped");
    return 0;
}
// Process-lifetime hooks and game IO callbacks may outlive any client.
BOOL WINAPI DllMain(HMODULE module, DWORD reason, void *reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)module,
                                &module))
            return FALSE;
        HANDLE t = CreateThread(NULL, 0, run, module, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
