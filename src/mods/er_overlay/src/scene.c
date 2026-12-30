#include "internal.h"
#include <MinHook.h>
typedef struct {
    uintptr_t cmd;
    uint32_t priority, pad;
} entry;
typedef struct {
    uintptr_t system, queue;
    entry item;
    uint32_t index;
} boundary;
typedef struct {
    uintptr_t system;
    uint64_t seq;
    er_layer layer;
    int calls;
} invocation;
static boundary slots[2];
static SRWLOCK gate = SRWLOCK_INIT;
static LONG64 sequence;
static LONG stopped;
static void (*submit_original)(uintptr_t, uintptr_t);
static void (*composite_original)(uintptr_t, uintptr_t);
static bool (*enqueue)(uintptr_t, bool (*)(uintptr_t, invocation *, void *), invocation *, void *, uint32_t);
static bool fetch(uintptr_t q, uint32_t i, entry *e) {
    uint32_t n;
    uintptr_t p = ptr(q + 0x28);
    return p && READ(q + 0x30, n) && i < n && n <= 65536 && READ(p + i * sizeof *e, *e);
}
static void composite(uintptr_t sys, uintptr_t context) {
    uint32_t slot, n, prior, after;
    uintptr_t q = 0;
    bool track = READ(sys + scene.queueIndexOffset, slot) && slot < 2;
    if (track) {
        q = ptr(sys + scene.queuesOffset + 8 * slot);
        AcquireSRWLockExclusive(&gate);
        slots[slot] = (boundary){0};
        ReleaseSRWLockExclusive(&gate);
        track = q && READ(q + 0x30, n) && n < 65536 && READ(q + 0x38, prior);
    }
    composite_original(sys, context);
    entry item;
    uint8_t op;
    if (track && READ(q + 0x30, after) && after == n + 1 && fetch(q, n, &item) && READ(item.cmd, op) && !op &&
        item.priority > prior && item.priority - prior > 1 && item.priority < UINT32_MAX - 1) {
        AcquireSRWLockExclusive(&gate);
        slots[slot] = (boundary){sys, q, item, n};
        ReleaseSRWLockExclusive(&gate);
    }
}
static bool draw(uintptr_t ctx, invocation *v, void *unused) {
    if (++v->calls == 1) render_scene(ctx, v->system, v->layer, v->seq);
    return false;
}
static void submit(uintptr_t sys, uintptr_t q) {
    if (!q || InterlockedCompareExchange(&stopped, 0, 0)) {
        submit_original(sys, q);
        return;
    }
    uint32_t priority = 0;
    AcquireSRWLockExclusive(&gate);
    for (int i = 0; i < 2; i++) {
        boundary *b = slots + i;
        entry item;
        if (b->system != sys || b->queue != q) continue;
        if (fetch(q, b->index, &item) && item.cmd == b->item.cmd && item.priority == b->item.priority)
            priority = item.priority - 1;
        *b = (boundary){0};
    }
    ReleaseSRWLockExclusive(&gate);
    uint64_t seq = InterlockedIncrement64(&sequence);
    invocation low = {sys, seq, ER_BELOW_UI}, high = {sys, seq, ER_ABOVE_UI};
    unsigned layers = draw_layers();
    bool a = priority && (layers & (1u << low.layer)) && enqueue(q, draw, &low, NULL, priority);
    bool b = ((layers & (1u << high.layer)) || (stop_key && !a)) && enqueue(q, draw, &high, NULL, UINT32_MAX - 1);
    // Verified submit sorts and consumes callbacks synchronously.
    submit_original(sys, q);
    if ((a && low.calls != 1) || (b && high.calls != 1)) InterlockedExchange(&stopped, 1);
}
void stop_hooks(void) {
    InterlockedExchange(&stopped, 1);
    // In-flight detours still have access to the pinned trampolines.
    MH_DisableHook((void *)(base + scene.submit));
    MH_DisableHook((void *)(base + scene.composite));
}
bool install_hooks(void) {
    enqueue = (void *)(base + scene.enqueue);
    void *a = (void *)(base + scene.composite), *b = (void *)(base + scene.submit);
    if (MH_Initialize() != MH_OK) return false;
    if (MH_CreateHook(a, composite, (void **)&composite_original) != MH_OK ||
        MH_CreateHook(b, submit, (void **)&submit_original) != MH_OK) {
        MH_Uninitialize();
        return false;
    }
    if (MH_EnableHook(a) == MH_OK && MH_EnableHook(b) == MH_OK) return true;
    stop_hooks();
    return false;
}
