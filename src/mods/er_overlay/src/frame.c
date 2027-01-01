#include "internal.h"
#include <MinHook.h>
#include <intrin.h>

// The original scheduler can be reentered from a window timer. Attribute only
// the final join of this dispatch, even when other task pools join on our thread.
typedef struct {
    uintptr_t scheduler;
    unsigned joins;
    bool complete;
} dispatch;
static __declspec(thread) dispatch *current;
static SRWLOCK frame_lock = SRWLOCK_INIT;
static LONG ended;
static uintptr_t (*scheduler_original)(uintptr_t, uintptr_t, uintptr_t);
static void (*join_original)(uintptr_t);
static uintptr_t (*finish_original)(uintptr_t);

static void joined(dispatch *d) {
    uintptr_t executor = d->scheduler ? ptr(d->scheduler + 0x40) : 0;
    uintptr_t tasks = executor ? ptr(executor + 0x78) : 0;
    struct { int32_t index, state; } stage;
    d->joins++;
    // The caller resets phase 4 immediately after the join returns.
    d->complete = tasks && READ(tasks + 0x18, stage) && stage.index == -1 && stage.state == 4;
}
static void join(uintptr_t pool) {
    uintptr_t from = (uintptr_t)_ReturnAddress();
    join_original(pool);
    if (current && from == base + game.joined) joined(current);
}
bool frames_running(void) {
    return !InterlockedCompareExchange(&ended, 0, 0) && !InterlockedCompareExchange(&stop_requested, 0, 0);
}
static uintptr_t schedule(uintptr_t scheduler, uintptr_t arg, uintptr_t step) {
    dispatch d = {.scheduler = scheduler}, *outer = current;
    uint8_t busy = 1;
    float seconds = 0;
    current = &d;
    if (!outer && scheduler && frames_running()) {
        READ(scheduler + 0x38, busy);
        if (!step || !READ(step + 8, seconds) || !isfinite(seconds) || seconds <= 0) seconds = 0;
    }
    uintptr_t result = scheduler_original(scheduler, arg, step);
    if (!outer && !busy && d.joins == 1 && d.complete && TryAcquireSRWLockExclusive(&frame_lock)) {
        if (frames_running()) {
            game_clients(seconds);
            pump_files();
        }
        ReleaseSRWLockExclusive(&frame_lock);
    }
    current = outer;
    return result;
}
// Wait for any active sampling and submission before native teardown.
void stop_frames(void) {
    InterlockedExchange(&ended, 1);
    AcquireSRWLockExclusive(&frame_lock);
    pump_files();
    ReleaseSRWLockExclusive(&frame_lock);
}
static uintptr_t file_finish(uintptr_t step) {
    stop_frames();
    return finish_original(step);
}
bool create_frame_hooks(void) {
    if (!game.scheduler) {
        stop_frames();
        return true; // Scene-only fallback when game bindings are unavailable.
    }
    return MH_CreateHook((void *)(base + game.scheduler), schedule, (void **)&scheduler_original) == MH_OK &&
           MH_CreateHook((void *)(base + game.join), join, (void **)&join_original) == MH_OK &&
           MH_CreateHook((void *)(base + game.fileFinish), file_finish, (void **)&finish_original) == MH_OK;
}
