#define WIN32_LEAN_AND_MEAN
#include "game_image.h"
#include <stdio.h>
#include <string.h>

#include <mods/er_param/src/pointers.h>
#include <mods/almighty_kale/src/talkscript_utils.h>
#include <er_param/defs/itemlot_param.h>
#include <er_param/from/game_data.h>
#include <process/scanner.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static uint32_t scan_code(er_pointers_t *p, uint8_t *code, size_t size, uint32_t flags) {
    return er_pointers_scan(p, (image_section_t){code, size}, (image_section_t){0}, flags);
}

static int test_sort_layout(void) {
    uint8_t store[] = {
        0x0f,0xba,0xf7,0x1f,0xc1,0xe2,0x1f,0x0b,0xd7,0x89,0x94,0xb5,
        0xe8,0x13,0,0,0x48,0x8b,0x03,0x48,0x8b,0x88,0xb8,0x12,0,0
    };
    er_pointers_t p = {0};
    CHECK(scan_code(&p, store, sizeof(store), INIT_MENU_SORTS) == INIT_MENU_SORTS);
    CHECK(p.menu_sorts_offset == 0x13e8);
    uint8_t ambiguous[2 * sizeof(store)];
    memcpy(ambiguous, store, sizeof(store));
    store[12] = 0x40;
    store[13] = 0x14;
    CHECK(scan_code(&p, store, sizeof(store), INIT_MENU_SORTS) == INIT_MENU_SORTS);
    CHECK(p.menu_sorts_offset == 0x1440);
    memcpy(ambiguous + sizeof(store), store, sizeof(store));
    CHECK(!scan_code(&p, ambiguous, sizeof(ambiguous), INIT_MENU_SORTS));
    CHECK(!p.menu_sorts_offset);
    store[12] = 0x38;
    CHECK(!scan_code(&p, store, sizeof(store), INIT_MENU_SORTS));
    CHECK(!p.menu_sorts_offset);
    CHECK(!scan_code(&p, store, sizeof(store) - 1, INIT_MENU_SORTS));
    return 0;
}

static int test_scan_targets(void) {
    /* Both calls refer to the same function, one with a negative displacement. */
    uint8_t calls[] = {
        0x80,0x7e,0x18,0,0x74,0x15,0x4c,0x8d,0x44,0x24,0x40,0x48,0x8b,0xd6,0x48,0x8b,0x4e,0x20,0xe8,0,0,0,0,
        0xc3,
        0x80,0x7e,0x18,0,0x74,0x15,0x4c,0x8d,0x44,0x24,0x40,0x48,0x8b,0xd6,0x48,0x8b,0x4e,0x20,0xe8,0xe8,0xff,0xff,0xff
    };
    er_pointers_t p = {0};
    CHECK(scan_code(&p, calls, sizeof(calls), INIT_EZSTATE_ENTER_STATE) == INIT_EZSTATE_ENTER_STATE);
    CHECK(p.ezstate_enter_state == calls + 23);
    CHECK(!scan_code(&p, calls, 23, INIT_EZSTATE_ENTER_STATE));
    CHECK(!p.ezstate_enter_state);
    calls[19] = 1;
    CHECK(!scan_code(&p, calls, sizeof(calls), INIT_EZSTATE_ENTER_STATE));
    CHECK(!p.ezstate_enter_state);

    uint8_t function[] = {0x41,0xf7,0xf0,0x4c,0x8b,0xd1,0x45,0x33,0xc9,0x44,0x0f,0xaf,0xc0,0x45,0x2b,0xd8};
    CHECK(!scan_code(&p, function, sizeof(function), INIT_EVENT_FLAG_GET));
    CHECK(!p.get_event_flag);
    return 0;
}

static int test_inventory(bool dlc) {
    ak_talkscript_utils_init(dlc);
    const er_ezstate_state_t *menu = &ak_browse_inventory_state;
    const er_ezstate_state_t *next = &ak_browse_inventory_successor_state;
    CHECK(menu->entry_events_count == (dlc ? 13 : 12));
    CHECK(next->transitions_count == (dlc ? 10 : 9));
    if (dlc) {
        CHECK(ak_get_int_value(menu->entry_events[9].args[0]) == 57);
        CHECK(next->transitions[7]->target_state == &ak_browse_dlc_inventory_state);
    }
    CHECK(ak_get_int_value(menu->entry_events[9 + dlc].args[0]) == 58);
    CHECK(ak_get_int_value(menu->entry_events[10 + dlc].args[0]) == 99);
    CHECK(next->transitions[7 + dlc]->target_state == &ak_gestures_state);
    CHECK(next->transitions[8 + dlc] == &ak_main_menu_return_transition);
    ak_talkscript_utils_uninit();
    return 0;
}

static int test_itemlot_layout(void) {
    er_itemlot_param_t row = {0};
    row.enableLuck01 = 1;
    row.cumulateReset08 = 1;
    CHECK(offsetof(er_itemlot_param_t, lotItemId01) == 0);
    CHECK(offsetof(er_itemlot_param_t, lotItemCategory01) == 0x20);
    CHECK(offsetof(er_itemlot_param_t, lotItemBasePoint01) == 0x40);
    CHECK(offsetof(er_itemlot_param_t, cumulateLotPoint01) == 0x50);
    CHECK(offsetof(er_itemlot_param_t, getItemFlagId) == 0x80);
    CHECK(offsetof(er_itemlot_param_t, cumulateNumMax) == 0x88);
    CHECK(offsetof(er_itemlot_param_t, lotItemNum01) == 0x8a);
    CHECK(((uint8_t *)&row)[0x92] == 1 && ((uint8_t *)&row)[0x93] == 0x80);
    return 0;
}

static int test_image(uint8_t *base, size_t size) {
    er_pointers_t p = {0};
    uint32_t flags = INIT_CS_REGULATION_MANAGER | INIT_SOLO_PARAM_REPOSITORY | INIT_ALL_GAME;
    image_section_t text = get_image_section(base, size, ".text");
    image_section_t data = get_image_section(base, size, ".data");
    CHECK(er_pointers_scan(&p, text, data, flags) == flags);

    /* Regulation vector bounds and loaded field, then the two dereferences
     * from a param to its table in the resolved shop lookup. */
    uint8_t *vector = sig_scan(text.base, text.size, "49 8B 5D 18 49 89 5D 20");
    const uint8_t *end = text.base + text.size;
    CHECK(vector && end - vector >= 100 && sig_scan(vector, 100, "41 89 45 40 41 C6 45 5C 01"));
    CHECK(end - (const uint8_t *)p.lookup_shop_lineup >= 240);
    CHECK(sig_scan(p.lookup_shop_lineup, 240, "48 8B 80 80 00 00 00 48 8B 88 80 00 00 00"));
    CHECK(sig_scan(p.lookup_shop_lineup, 240, "40 88 3B 89 73 04 48 89 6B 08"));

    /* Check the displacement against a separate sort reader and the all-items tab. */
    const uint8_t *read = sig_scan(text.base, text.size, "44 8B 47 08 48 8D 54 24 30 48 8B F0 48 8D 88 ?? ?? ?? ?? E8");
    CHECK(read && !memcmp(read + 15, &p.menu_sorts_offset, sizeof(p.menu_sorts_offset)));
    const uint8_t *tab = sig_scan(text.base, text.size, "BA 01 00 00 00 44 8D 42 0B E8");
    CHECK(tab && tab[1] + tab[8] == ER_SORT_INDEX_ALL_ITEMS);

    /* The game's ItemLot getters are grouped after the cumulateNumMax getter. */
    uint8_t *lot = sig_scan(text.base, text.size, "48 8B 41 08 48 85 C0 74 08 0F B6 80 88 00 00 00 C3 C3");
    CHECK(lot && end - lot >= 0x700);
    CHECK(sig_scan(lot, 0x700, "45 8B 41 20 41 8B C0 C3 45 8B 41 24"));
    CHECK(sig_scan(lot, 0x700, "45 0F B7 41 40 41 0F B7 C0 C3 45 0F B7 41 42"));
    CHECK(sig_scan(lot, 0x700, "45 0F B7 41 50 41 0F B7 C0 C3 45 0F B7 41 52"));
    CHECK(sig_scan(lot, 0x700, "45 0F B6 81 8A 00 00 00 41 0F B7 C0 C3"));
    CHECK(sig_scan(lot, 0x700, "45 0F B6 81 92 00 00 00 41 80 E0 01 41 0F B6 C0 C3"));
    CHECK(sig_scan(lot, 0x700, "45 0F B6 81 93 00 00 00 41 80 E0 01 41 0F B6 C0 C3"));
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    CHECK(test_scan_targets() == 0);
    CHECK(test_sort_layout() == 0);
    CHECK(test_itemlot_layout() == 0);
    CHECK(test_inventory(false) == 0);
    CHECK(test_inventory(true) == 0);
    return test_game_images(argc, argv, test_image);
}
