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
/* Dispatch holds the shared lock across client code on both threads.
 * Writers wait for callbacks, so neither callback may change subscriptions. */
static uint64_t subscribe(const er_overlay_client *c) {
    if (!c || (!c->draw && !c->update) || (unsigned)c->layer > ER_ABOVE_UI) return 0;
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
/* Available before the worker finishes scanning. Keep the version, size and
 * bindings in sync with er_overlay_api.h and ../API.md. */
__declspec(dllexport) const er_overlay_api_t *er_overlay_api_get(void) {
    static const er_overlay_api_t api = {
        .api_version = 1,
        .size = sizeof api,
        .subscribe = subscribe,
        .unsubscribe = unsubscribe,
        .map_state = map_state,
        .visible = visible,
        .layout = layout,
        .flag = flag,
        .rows = rows,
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
        if (!scene.submit) return 1;
    }
    if (!install_hooks()) {
        report("er_overlay: cannot install scene hooks");
        return 1;
    }
    report("UI_SCENE ready");
    while (!InterlockedCompareExchange(&stop_requested, 0, 0)) {
        ULONGLONG start = GetTickCount64();
        AcquireSRWLockShared(&clients_lock);
        for (subscription *n = clients; n; n = n->next)
            if (n->client.update) n->client.update(n->client.user);
        ReleaseSRWLockShared(&clients_lock);
        pump_files(false);
        ULONGLONG ms = GetTickCount64() - start;
        Sleep(ms >= 16 ? 1 : 16 - (DWORD)ms);
    }
    stop_hooks();
    stop_renderer();
    pump_files(true);
    report("Overlay stopped");
    return 0;
}
// Process-lifetime hooks and game IO callbacks may outlive any client.
BOOL WINAPI DllMain(HMODULE module, DWORD reason, void *reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)module,
                                &module))
            return FALSE;
        HANDLE t = CreateThread(NULL, 0, run, module, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
