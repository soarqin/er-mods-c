#include "internal.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x)                                                                                                               \
    do {                                                                                                                       \
        if (!(x)) {                                                                                                            \
            fprintf(stderr, "Failed at %d: %s\n", __LINE__, #x);                                                               \
            return 1;                                                                                                          \
        }                                                                                                                      \
    } while (0)
GameBindings game;
uintptr_t base;
static void put(void *p, uint32_t v) {
    memcpy(p, &v, 4);
}
static void link_ptr(void *p, void *v) {
    memcpy(p, &v, sizeof v);
}
static void mock_type(uint8_t *object, uint8_t *block, const char *name) {
    // Image-relative MSVC TypeDescriptor and complete object locator.
    put(block + 32, 1);
    put(block + 44, 80);
    put(block + 52, 32);
    strcpy((char *)block + 96, name);
    link_ptr(block + 8, block + 32);
    link_ptr(object, block + 16);
}
int main(void) {
    uint8_t globals[64] = {0}, menu[2048] = {0}, owner[96] = {0}, data[128] = {0}, view[1024] = {0};
    uint8_t menu_type[160] = {0}, loading_type[160] = {0};
    base = (uintptr_t)globals;
    game = (GameBindings){.menu = 8,
                          .gameData = 16,
                          .eventFlags = 24,
                          .repository = 32,
                          .reveal = 40,
                          .field = 48,
                          .layout = {.menuInfoOffset = 0x720,
                                     .screenStateOffset = 0x730,
                                     .menuOwnerOffset = 0x80,
                                     .ownerViewOffset = 8,
                                     .repositoryGroups = 190}};
    link_ptr(globals + 8, menu);
    link_ptr(globals + 16, data);
    link_ptr(data + 0x58, data);
    link_ptr(menu + 0x80, owner);
    link_ptr(owner + 8, view);
    CHECK(!visible());
    mock_type(menu, menu_type, ".?AVCSMenuManImp@CS@@");
    mock_type(menu + 0x720, loading_type, ".?AVLoadingScreenData@CS@@");
    CHECK(visible());
    menu[0x90 + 61] = 1;
    CHECK(!visible());
    menu[0x90 + 61] = 0;
    menu[0x90 + 21] = 1;
    CHECK(!visible());
    menu[0x90 + 21] = 0;
    menu[0x730] = 1;
    CHECK(!visible());
    menu[0x730] = 0;
    uint8_t flags[80] = {0}, head[64] = {0}, node[64] = {0}, bits[128] = {0};
    link_ptr(globals + 24, flags);
    put(flags + 28, 1000);
    link_ptr(flags + 56, head);
    link_ptr(head + 8, node);
    head[25] = 1;
    link_ptr(node, head);
    link_ptr(node + 16, head);
    put(node + 32, 5);
    put(node + 40, 2);
    link_ptr(node + 48, bits);
    bits[0] = 0x40;
    CHECK(flag(5001) && !flag(5000) && !flag(1));
    uint8_t flags2[80] = {0}, head2[64] = {0};
    put(flags2 + 28, 1000);
    link_ptr(flags2 + 56, head2);
    link_ptr(head2 + 8, head2);
    head2[25] = 1;
    link_ptr(globals + 24, flags2);
    CHECK(!flag(5001));
    link_ptr(globals + 24, flags);
    CHECK(flag(5001));
    uint8_t repo[7000] = {0}, entry[144] = {0}, cap[144] = {0}, storage[256] = {0};
    link_ptr(globals + 32, repo);
    put(repo + 0x80 + 88 * 72, 1);
    link_ptr(repo + 0x88 + 88 * 72, entry);
    link_ptr(entry + 128, cap);
    uint8_t *t = storage + 16;
    link_ptr(cap + 128, t);
    put(storage, 128);
    t[10] = 4;
    t[45] = 2;
    unsigned ids[] = {1, 102, 1031, 1070};
    for (unsigned i = 0; i < 4; i++) {
        put(t + 48 + i * 12, ids[i]);
        put(t + 52 + i * 12, 96 + i * 8);
        put(t + 100 + i * 8, 5001);
    }
    view[0x31] = 255;
    view[0xa9] = 1;
    put(view + 0xb4, 10);
    ERMapState state;
    CHECK(map_state(&state, NULL) && !state.underground && state.deathValid && state.deathMapId == 10);
    CHECK(state.activeMasks[0] == 2 && state.activeMasks[1] == 4 && state.activeMasks[2] == 0x80000000);
    put(repo + 0x80 + 88 * 72, 0);
    CHECK(!map_state(&state, NULL));
    put(repo + 0x80 + 88 * 72, 1);
    put(t + 52, 128);
    CHECK(!map_state(&state, NULL));
    put(t + 52, 96);
    globals[40] = 1;
    CHECK(map_state(&state, NULL) && state.activeMasks[0] == UINT32_MAX);
    globals[40] = 0;
    view[0x30] = 1;
    bits[0] = 0;
    CHECK(map_state(&state, NULL) && state.underground && !state.activeMasks[0]);
    // Identical roots after respawn still invalidate the old map and flag storage.
    begin_map_frame(false);
    CHECK(map_state(&state, NULL));
    uint64_t prior = state.generation;
    put(view + 0x14, UINT32_MAX);
    begin_map_frame(true);
    CHECK(!map_state(&state, NULL));
    put(view + 0x14, 0x3c343900);
    CHECK(map_state(&state, NULL) && state.generation != prior);
    uint8_t replacement[128] = {0x40};
    link_ptr(node + 48, replacement);
    begin_map_frame(true);
    CHECK(flag(5001));
    menu[0x730] = 1;
    CHECK(!map_state(&state, NULL));
    return 0;
}
