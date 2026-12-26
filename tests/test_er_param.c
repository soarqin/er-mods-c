#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include <mods/er_param/src/pointers.h>
#include <mods/almighty_kale/src/talkscript_utils.h>
#include <er_param/defs/itemlot_param.h>
#include <er_param/from/game_data.h>
#include <process/scanner.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static int test_sort_layout(void) {
    uint8_t store[] = {
        0x0f,0xba,0xf7,0x1f,0xc1,0xe2,0x1f,0x0b,0xd7,0x89,0x94,0xb5,
        0xe8,0x13,0,0,0x48,0x8b,0x03,0x48,0x8b,0x88,0xb8,0x12,0,0
    };
    er_pointers_t p = {0};
    CHECK(er_pointers_scan(&p, store, sizeof(store), INIT_MENU_SORTS) == INIT_MENU_SORTS);
    CHECK(p.menu_sorts_offset == 0x13e8);
    store[12] = 0x40;
    store[13] = 0x14;
    CHECK(er_pointers_scan(&p, store, sizeof(store), INIT_MENU_SORTS) == INIT_MENU_SORTS);
    CHECK(p.menu_sorts_offset == 0x1440);
    store[12] = 0x38;
    CHECK(!er_pointers_scan(&p, store, sizeof(store), INIT_MENU_SORTS));
    CHECK(!p.menu_sorts_offset);
    CHECK(!er_pointers_scan(&p, store, sizeof(store) - 1, INIT_MENU_SORTS));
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

/* Optional local Steam images. No entry points or game functions are run. */
static int test_image(const wchar_t *path) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(file != INVALID_HANDLE_VALUE);
    HANDLE mapping = CreateFileMappingW(file, NULL, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, NULL);
    CloseHandle(file);
    CHECK(mapping);
    uint8_t *base = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    CHECK(base);
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS64 *pe = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    size_t size = pe->OptionalHeader.SizeOfImage;
    er_pointers_t p = {0};
    uint32_t flags = INIT_CS_REGULATION_MANAGER | INIT_SOLO_PARAM_REPOSITORY | INIT_ALL_GAME;
    CHECK(er_pointers_scan(&p, base, size, flags) == flags);

    /* Regulation vector bounds and loaded field, then the two dereferences
     * from a param to its table in the resolved shop lookup. */
    uint8_t *vector = sig_scan(base, size, "49 8B 5D 18 49 89 5D 20");
    CHECK(vector && sig_scan(vector, 100, "41 89 45 40 41 C6 45 5C 01"));
    CHECK(sig_scan(p.lookup_shop_lineup, 240, "48 8B 80 80 00 00 00 48 8B 88 80 00 00 00"));
    CHECK(sig_scan(p.lookup_shop_lineup, 240, "40 88 3B 89 73 04 48 89 6B 08"));

    /* Check the displacement against a separate sort reader and the all-items tab. */
    const uint8_t *read = sig_scan(base, size, "44 8B 47 08 48 8D 54 24 30 48 8B F0 48 8D 88 ?? ?? ?? ?? E8");
    CHECK(read && !memcmp(read + 15, &p.menu_sorts_offset, sizeof(p.menu_sorts_offset)));
    const uint8_t *tab = sig_scan(base, size, "BA 01 00 00 00 44 8D 42 0B E8");
    CHECK(tab && tab[1] + tab[8] == ER_SORT_INDEX_ALL_ITEMS);

    /* The game's ItemLot getters are grouped after the cumulateNumMax getter. */
    uint8_t *lot = sig_scan(base, size, "48 8B 41 08 48 85 C0 74 08 0F B6 80 88 00 00 00 C3 C3");
    CHECK(lot && lot + 0x700 <= base + size);
    CHECK(sig_scan(lot, 0x700, "45 8B 41 20 41 8B C0 C3 45 8B 41 24"));
    CHECK(sig_scan(lot, 0x700, "45 0F B7 41 40 41 0F B7 C0 C3 45 0F B7 41 42"));
    CHECK(sig_scan(lot, 0x700, "45 0F B7 41 50 41 0F B7 C0 C3 45 0F B7 41 52"));
    CHECK(sig_scan(lot, 0x700, "45 0F B6 81 8A 00 00 00 41 0F B7 C0 C3"));
    CHECK(sig_scan(lot, 0x700, "45 0F B6 81 92 00 00 00 41 80 E0 01 41 0F B6 C0 C3"));
    CHECK(sig_scan(lot, 0x700, "45 0F B6 81 93 00 00 00 41 80 E0 01 41 0F B6 C0 C3"));
    CHECK(UnmapViewOfFile(base));
    wprintf(L"PASS %ls (menu sorts +0x%x)\n", path, p.menu_sorts_offset);
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    CHECK(test_sort_layout() == 0);
    CHECK(test_itemlot_layout() == 0);
    CHECK(test_inventory(false) == 0);
    CHECK(test_inventory(true) == 0);
    for (int i = 1; i < argc; ++i) CHECK(test_image(argv[i]) == 0);
    return 0;
}
