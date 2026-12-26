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

static int check_menu(const er_ezstate_state_t *menu, const int *ids, size_t count) {
    CHECK(menu->entry_events_count == count + 4 && menu->transitions_count == 1);
    const er_ezstate_state_t *next = menu->transitions[0]->target_state;
    CHECK(next->transitions_count == count + 1);
    for (size_t i = 0; i < count; ++i) {
        const er_ezstate_event_t *entry = &menu->entry_events[2 + i];
        CHECK(ak_get_int_value(entry->args[0]) == ids[i]);
        const er_ezstate_transition_t *tr = next->transitions[i];
        const unsigned char eval[] = {0x57, 0x84, 0x82, (unsigned char)ids[i], 0, 0, 0, 0x95, 0xa1};
        CHECK(tr->target_state && tr->evaluator_count == sizeof(eval));
        CHECK(!memcmp(tr->evaluator, eval, sizeof(eval)));
    }
    CHECK(ak_get_int_value(menu->entry_events[2 + count].args[0]) == 99);
    CHECK(menu->entry_events[3 + count].command.id == ER_TALK_CMD_show_shop_message.id);
    return 0;
}

static const er_ezstate_state_t *choice_target(const er_ezstate_state_t *menu, size_t index) {
    return menu->transitions[0]->target_state->transitions[index]->target_state;
}

static int test_inventory(bool dlc) {
    ak_shop_t shops[AK_SHOP_COUNT] = {0};
    for (int i = 0; i < (dlc ? AK_SHOP_COUNT : 12); ++i) {
        shops[i].id = (i < 12 ? AK_SHOP_weapons : AK_SHOP_dlc_weapons) + (i % 12) * 10000;
        shops[i].count = 1;
    }
    CHECK(ak_talkscript_utils_init(shops));
    const er_ezstate_state_t *menu = &ak_browse_inventory_state;
    const er_ezstate_state_t *next = menu->transitions[0]->target_state;
    const int base_ids[] = {50, 51, 52, 53, 54, 55, 56, 58};
    const int all_ids[] = {50, 51, 52, 53, 54, 55, 56, 57, 58};
    const int item_ids[] = {60, 61, 62, 63};
    const int cut_ids[] = {54, 59, 58};
    CHECK(!check_menu(menu, dlc ? all_ids : base_ids, dlc ? ARRAYSIZE(all_ids) : ARRAYSIZE(base_ids)));
    CHECK(!check_menu(choice_target(menu, 6), item_ids, ARRAYSIZE(item_ids)));
    CHECK(!check_menu(&ak_browse_cut_content_state, cut_ids, ARRAYSIZE(cut_ids)));
    const er_ezstate_state_t *gestures = choice_target(menu, 7 + dlc);
    CHECK(gestures->id == 5300 && choice_target(gestures, 0)->entry_events_count == 92);
    CHECK(choice_target(choice_target(&ak_browse_cut_content_state, 2), 0)->entry_events_count == 4);
    if (dlc) {
        const er_ezstate_state_t *sub = choice_target(menu, 7);
        CHECK(sub->id == 5700 && !check_menu(sub, base_ids, ARRAYSIZE(base_ids)));
        CHECK(!check_menu(choice_target(sub, 6), item_ids, ARRAYSIZE(item_ids)));
        CHECK(choice_target(sub, 8) == menu);
        CHECK(choice_target(choice_target(sub, 7), 0)->entry_events_count == 4);
    }
    CHECK(next->transitions[8 + dlc] == &ak_main_menu_return_transition);
    ak_talkscript_utils_uninit();
    return 0;
}

static int test_partial_inventory(void) {
    ak_shop_t shops[AK_SHOP_COUNT] = {0};
    shops[1] = (ak_shop_t){.id = AK_SHOP_armor, .count = 1};
    shops[20] = (ak_shop_t){.id = AK_SHOP_dlc_materials, .count = 1};
    CHECK(ak_talkscript_utils_init(shops));
    const int base[] = {54, 57, 58}, dlc[] = {56, 58}, items[] = {61};
    CHECK(!check_menu(&ak_browse_inventory_state, base, ARRAYSIZE(base)));
    const er_ezstate_state_t *sub = choice_target(&ak_browse_inventory_state, 1);
    CHECK(!check_menu(sub, dlc, ARRAYSIZE(dlc)));
    const er_ezstate_state_t *item_menu = choice_target(sub, 0);
    CHECK(!check_menu(item_menu, items, ARRAYSIZE(items)));
    const er_ezstate_state_t *shop = choice_target(item_menu, 0);
    CHECK(ak_get_int_value(shop->entry_events[0].args[0]) == AK_SHOP_dlc_materials);
    CHECK(shop->transitions[0]->target_state == item_menu);
    ak_talkscript_utils_uninit();
    return 0;
}

static er_ezstate_arg_t int_arg(unsigned char *buf, int value) {
    buf[0] = 0x82;
    memcpy(buf + 1, &value, sizeof(value));
    buf[5] = 0xa1;
    return (er_ezstate_arg_t){buf, 6};
}

static int test_patch_menu(bool replace) {
    ak_shop_t shops[AK_SHOP_COUNT] = {0};
    CHECK(ak_talkscript_utils_init(shops));
    unsigned char buf[4][6], eval[] = {0x57, 0x84};
    er_ezstate_arg_t condition = int_arg(buf[0], 1);
    er_ezstate_arg_t purchase[] = {condition, {0}, int_arg(buf[1], AK_MSG_purchase)};
    er_ezstate_arg_t sell[] = {{0}, int_arg(buf[2], AK_MSG_sell)};
    er_ezstate_arg_t about[] = {{0}, int_arg(buf[3], AK_MSG_about_kale)};
    er_ezstate_event_t events[] = {
        {ER_TALK_CMD_add_talk_list_data_if, purchase, 3},
        {ER_TALK_CMD_add_talk_list_data_alt, sell, 2},
        {ER_TALK_CMD_add_talk_list_data, about, 2},
        {ER_TALK_CMD_show_shop_message, NULL, 0},
    };
    er_ezstate_transition_t first = {.evaluator = eval, .evaluator_count = sizeof(eval)}, last = {0};
    er_ezstate_transition_t *trs[] = {&first, &last};
    er_ezstate_state_t state = {.entry_events = events + (replace ? 0 : 2), .entry_events_count = replace ? 4 : 2,
                                .transitions = trs, .transitions_count = 2};
    er_ezstate_state_group_t group = {.states = &state, .states_count = 1};
    CHECK(ak_patch_states(&group) && ak_patch_states(&group));
    CHECK(state.transitions_count == 4 && state.entry_events_count == 4);
    CHECK(state.transitions[0] == &first && state.transitions[3] == &last);
    CHECK(state.transitions[1]->target_state == &ak_browse_inventory_state);
    CHECK(state.transitions[2]->target_state == &ak_browse_cut_content_state);
    CHECK(state.entry_events[3].command.id == ER_TALK_CMD_show_shop_message.id);
    CHECK(purchase[0].data == condition.data);
    const er_ezstate_arg_t *inventory_args = replace ? purchase + 1 : state.entry_events[1].args;
    const er_ezstate_arg_t *cut_args = replace ? sell : state.entry_events[2].args;
    CHECK(ak_get_int_value(inventory_args[0]) == 48 && ak_get_int_value(inventory_args[1]) == AK_MSG_browse_inventory);
    CHECK(ak_get_int_value(cut_args[0]) == 49 && ak_get_int_value(cut_args[1]) == AK_MSG_browse_cut_content);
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
    CHECK(test_partial_inventory() == 0);
    CHECK(test_patch_menu(true) == 0);
    CHECK(test_patch_menu(false) == 0);
    return test_game_images(argc, argv, test_image);
}
