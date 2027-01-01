// Drive the same outer dispatch and join filter without executing game code.
#include "../src/mods/er_overlay/src/frame.c"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

GameBindings game;
uintptr_t base;
LONG stop_requested;
static unsigned calls, pumps, closed, joins, nested;
static bool returned;
static int32_t state[8];
static uintptr_t scheduler[10], executor[16];
static float step[3] = {0, 0, 0.0125f}, expected_seconds = 0.0125f;

void pump_files(void) {
    if (!frames_running()) {
        closed++;
        return;
    }
    CHECK(returned && calls == pumps + 1);
    pumps++;
}
void game_clients(float seconds) {
    CHECK(returned && seconds == expected_seconds && current);
    calls++;
}
static uintptr_t shutdown_stub(uintptr_t arg) {
    CHECK(closed == 1);
    return arg;
}
static uintptr_t original(uintptr_t s, uintptr_t arg, uintptr_t t) {
    CHECK(s == (uintptr_t)scheduler && t == (uintptr_t)step);
    if (arg) {
        dispatch *parent = current;
        CHECK(schedule(s, 0, t) == 17 && current == parent && !calls);
        nested++;
    }
    for (unsigned i = 0; i < joins; i++) joined(current);
    returned = true;
    return 17;
}
static void tick(void) {
    returned = false;
    CHECK(schedule((uintptr_t)scheduler, 0, (uintptr_t)step) == 17);
    CHECK(!current);
}
int main(void) {
    scheduler[8] = (uintptr_t)executor;
    executor[15] = (uintptr_t)state;
    scheduler_original = original;
    finish_original = shutdown_stub;
    tick(); // No real dispatch.
    joins = 1;
    state[6] = -1;
    tick(); // No terminal phase.
    state[7] = 4;
    state[6] = 5;
    tick(); // A group remains active.
    state[6] = -1;
    scheduler[7] = 1;
    tick(); // Scheduler busy.
    scheduler[7] = 0;
    joins = 2;
    tick(); // Ambiguous completion.
    CHECK(!calls && !pumps);
    joins = 1;
    CHECK(schedule((uintptr_t)scheduler, 1, (uintptr_t)step) == 17);
    CHECK(calls == 1 && pumps == 1 && nested == 1);
    step[2] = -0.5f;
    expected_seconds = 0;
    tick();
    step[2] = NAN;
    tick();
    CHECK(calls == 3 && pumps == 3);
    stop_requested = 1;
    tick();
    stop_requested = 0;
    CHECK(file_finish(123) == 123);
    tick();
    CHECK(calls == 3 && pumps == 3 && closed == 1);
    return 0;
}
