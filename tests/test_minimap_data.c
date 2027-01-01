#include "map.h"
#include <er_param/defs/bonfire_warp_param.h>
#include <er_param/defs/world_map_point_param.h>
#define CHECK(x)                                                                                                               \
    do {                                                                                                                       \
        if (!(x)) {                                                                                                            \
            fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                                                             \
            return 1;                                                                                                          \
        }                                                                                                                      \
    } while (0)
void diagnostic(const char *fmt, ...) {
}
settings cfg = {.beacon = true};
static bool show = true;
static bool visible(void) {
    return show;
}
static uint8_t view[1024];
static ERMapState state = {.generation = 1, .mapId = 0, .rawMapId = 0x3c010100};
static bool read_state(ERMapState *s, float *camera) {
    *s = state;
    if (camera) *camera = .5f;
    return true;
}
static const ERGameLayout layout_data = {.size = sizeof layout_data, .mapMask = 7, .graceStride = 0x350,
                                         .graceNormalOffset = 0x348, .alternateIcons = 1};
static const ERGameLayout *layout(void) {
    return &layout_data;
}
static bool flag(uint32_t id) {
    return id == 1;
}
static unsigned loads;
static bool fail_batch;
static bool rows(uint32_t group, er_row_fn fn, void *ctx) {
    if (group == 43) {
        er_bonfire_warp_param_t g = {.eventflagId = 1, .iconId = 2, .dispMask00 = 1, .areaNo = 60, .gridXNo = 1, .posZ = 10};
        fn(ctx, 123, (void *)&g, sizeof g);
        g.eventflagId = 2;
        fn(ctx, 124, (void *)&g, sizeof g);
    }
    if (group == 87) {
        er_world_map_point_param_t p = {
            .iconId = 55, .dispMask00 = 1, .dispMask01 = 1, .areaNo = 60, .isEnableNoText = 1, .clearedEventFlagId = 1};
        fn(ctx, 80000, (void *)&p, sizeof p);
        p.eventFlagId = 2;
        p.distViewEventFlagId = 1;
        p.distViewIconId = 77;
        fn(ctx, 80001, (void *)&p, sizeof p);
        p.distViewEventFlagId = 2;
        fn(ctx, 80002, (void *)&p, sizeof p);
        if (fail_batch) return false;
    }
    return true;
}
void update_resources(void) {
    loads++;
}
void update_runtime(const MfgMapAPI *b) {
}
static const er_overlay_api_t mock = {
    .layout = layout, .flag = flag, .rows = rows, .map_state = read_state, .visible = visible};
const er_overlay_api_t *api = &mock;
static snapshot current;
static void tick(void) {
    update_map(NULL, 0);
    acquire_snapshot(&current);
    release_snapshot();
}
int main(void) {
    state.viewModel = (uintptr_t)view;
    uint64_t one = 1;
    memcpy(view + 0x280, &one, 8);
    view[0xf8 + 11] = 60;
    float params[] = {0, 0, 0, 100, 200, 2};
    memcpy(view + 0xf8 + 12, params, 24);
    uint64_t save[9] = {0};
    struct slot {
        int id;
        float x, y;
        uint8_t map, icon;
        uint16_t pad;
    } slots[3] = {{-1}, {-1}, {5, 40, 30, 0, 1}};
    save[1] = (uintptr_t)slots;
    save[2] = 3;
    save[8] = 1;
    uintptr_t addr = (uintptr_t)save;
    memcpy(view + 0x338, &addr, 8);
    tick();
    CHECK(!loads && !current.state.viewModel);
    load_map_resources(NULL);
    CHECK(loads == 1);
    CHECK(current.valid && current.map == 0 && current.placed == 1 && current.saved[0].icon == 3);
    CHECK(current.count == 3 && current.items[0].group == WARP && current.items[0].x == 612 && current.items[0].y == 180);
    CHECK(current.items[1].id == 80001 && current.items[1].icon == 77 && current.items[2].cleared);
    save[8] = 2;
    tick();
    CHECK(!current.placed);
    state.underground = 1;
    tick();
    CHECK(current.valid && current.map == 1 && current.count == 2);
    snapshot held;
    acquire_snapshot(&held);
    state.generation++;
    fail_batch = true;
    update_map(NULL, 0);
    CHECK(held.count == 2 && held.items[0].id == 80001);
    release_snapshot();
    tick();
    CHECK(current.valid && !current.count && !current.items);
    fail_batch = false;
    state.mapId = 10;
    tick();
    CHECK(current.valid && current.map == 2 && !current.count);
    show = false;
    tick();
    load_map_resources(NULL);
    CHECK(loads == 1);
    CHECK(!current.valid && !current.items);
    return 0;
}
