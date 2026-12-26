/*
 * almighty_kale - 1:1 C port of the Glorious Merchant mod
 * (https://github.com/ThomasJClark/elden-ring-glorious-merchant, MIT).
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 *
 * Builds Kalé's ESD menu graph at runtime.
 */

#include "talkscript_utils.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <stddef.h>
#include <stdint.h>

/* ---- Evaluator byte arrays (read-only, game reads them) ---- */

static const unsigned char ak_else_evaluator[] = {0x41,0xa1};

static const unsigned char ak_talk_menu_closed_evaluator[] = {
    0x7b,0x82,0x01,0x00,0x00,0x00,0x82,0x00,0x00,0x00,0x00,0x86,0x82,0x01,0x00,0x00,0x00,0x95,
    0x7a,0x82,0x00,0x00,0x00,0x00,0x85,0x82,0x00,0x00,0x00,0x00,0x95,0x98,0x82,0x00,0x00,0x00,0x00,0x95,0xa1,
};

static const unsigned char ak_shop_closed_evaluator[] = {
    0x7b,0x82,0x05,0x00,0x00,0x00,0x82,0x00,0x00,0x00,0x00,0x86,0x82,0x01,0x00,0x00,0x00,0x95,
    0x7a,0x82,0x00,0x00,0x00,0x00,0x85,0x82,0x00,0x00,0x00,0x00,0x95,0x98,0x82,0x00,0x00,0x00,0x00,0x95,0xa1,
};

/* ---- Public state objects ---- */

er_ezstate_transition_t ak_main_menu_return_transition;
er_ezstate_state_t ak_browse_inventory_state;
er_ezstate_state_t ak_browse_cut_content_state;

static er_ezstate_transition_t ak_browse_inventory_transition;
static er_ezstate_transition_t ak_browse_cut_content_transition;
static er_ezstate_event_t ak_browse_inventory_event;
static er_ezstate_event_t ak_browse_cut_content_event;

/* ---- Helpers ---- */

int ak_get_int_value(er_ezstate_arg_t arg) {
    if (arg.count == 2) {
        return arg.data[0] - 64;
    }
    if (arg.count == 6 && arg.data[0] == 0x82) {
        int value;
        memcpy(&value, arg.data + 1, sizeof(value));
        return value;
    }
    return -1;
}

/* All menu objects share a lifetime and must keep stable addresses. */
static HANDLE ak_menu_heap;
static bool ak_build_failed;

static void *ak_pool_alloc(size_t bytes) {
    void *p = HeapAlloc(ak_menu_heap, 0, bytes);
    if (!p) ak_build_failed = true;
    return p;
}

static er_ezstate_arg_t ak_int_arg(int value) {
    unsigned char *buf = ak_pool_alloc(6);
    if (!buf) return (er_ezstate_arg_t){0};
    buf[0] = 0x82;
    memcpy(buf + 1, &value, sizeof(value));
    buf[5] = 0xa1;
    return (er_ezstate_arg_t){buf, 6};
}

static er_ezstate_arg_t *ak_new_args(size_t n) {
    return (er_ezstate_arg_t *)ak_pool_alloc(n * sizeof(er_ezstate_arg_t));
}

static er_ezstate_event_t *ak_new_events(size_t n) {
    return (er_ezstate_event_t *)ak_pool_alloc(n * sizeof(er_ezstate_event_t));
}

static er_ezstate_transition_t *ak_new_transition(er_ezstate_state_t *target, const unsigned char *evaluator, size_t eval_count) {
    er_ezstate_transition_t *t = (er_ezstate_transition_t *)ak_pool_alloc(sizeof(er_ezstate_transition_t));
    if (!t) return NULL;
    *t = (er_ezstate_transition_t){
        .target_state = target, .evaluator = (unsigned char *)evaluator, .evaluator_count = eval_count,
    };
    return t;
}

static er_ezstate_transition_t **ak_new_transition_ptrs(size_t n) {
    return (er_ezstate_transition_t **)ak_pool_alloc(n * sizeof(er_ezstate_transition_t *));
}

/* Menu entries and their matching GetTalkListEntryResult conditions share
 * the same ID. Skipping a target must never renumber the remaining choices. */
typedef struct {
    int id;
    int message;
    er_ezstate_state_t *target;
} ak_choice_t;

static er_ezstate_transition_t ak_choice_transition(int id, er_ezstate_state_t *target) {
    /* GetTalkListEntryResult() == id */
    unsigned char *eval = ak_pool_alloc(9);
    if (!eval) return (er_ezstate_transition_t){0};
    eval[0] = 0x57;
    eval[1] = 0x84;
    eval[2] = 0x82;
    memcpy(eval + 3, &id, sizeof(id));
    eval[7] = 0x95;
    eval[8] = 0xa1;
    return (er_ezstate_transition_t){.target_state = target, .evaluator = eval, .evaluator_count = 9};
}

static er_ezstate_event_t ak_talk_entry(int id, int message) {
    er_ezstate_arg_t *args = ak_new_args(3);
    if (!args) return (er_ezstate_event_t){0};
    args[0] = ak_int_arg(id);
    args[1] = ak_int_arg(message);
    args[2] = ak_int_arg(-1);
    return (er_ezstate_event_t){ER_TALK_CMD_add_talk_list_data, args, 3};
}

static er_ezstate_transition_t *ak_return_to(er_ezstate_state_t *parent) {
    if (!parent) return &ak_main_menu_return_transition;
    return ak_new_transition(parent, ak_else_evaluator, sizeof(ak_else_evaluator));
}

static er_ezstate_state_t *ak_build_menu(er_ezstate_state_t *menu, int id, er_ezstate_state_t *parent,
                                         const ak_choice_t *choices, size_t count) {
    size_t visible = 0;
    for (size_t i = 0; i < count; ++i) {
        if (choices[i].target) ++visible;
    }
    if (!visible) return NULL;

    er_ezstate_event_t *events = ak_new_events(visible + 4);
    er_ezstate_transition_t **trs = ak_new_transition_ptrs(visible + 1);
    er_ezstate_transition_t *options = ak_pool_alloc(visible * sizeof(*options));
    if (!events || !trs || !options) return NULL;
    events[0] = (er_ezstate_event_t){.command = ER_TALK_CMD_close_shop_message};
    events[1] = (er_ezstate_event_t){.command = ER_TALK_CMD_clear_talk_list_data};
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        const ak_choice_t *choice = &choices[i];
        if (!choice->target) continue;
        events[n + 2] = ak_talk_entry(choice->id, choice->message);
        options[n] = ak_choice_transition(choice->id, choice->target);
        trs[n] = &options[n];
        ++n;
    }
    events[n + 2] = ak_talk_entry(99, AK_MSG_leave);
    er_ezstate_arg_t *show = ak_new_args(1);
    if (!show) return NULL;
    *show = ak_int_arg(0);
    events[n + 3] = (er_ezstate_event_t){ER_TALK_CMD_show_shop_message, show, 1};
    trs[n] = ak_return_to(parent);
    er_ezstate_state_t *next = ak_pool_alloc(sizeof(*next));
    if (!next) return NULL;
    *next = (er_ezstate_state_t){.id = id + 1, .transitions = trs, .transitions_count = n + 1};
    *menu = (er_ezstate_state_t){
        .id = id, .entry_events = events, .entry_events_count = n + 4,
        .transitions = ak_new_transition_ptrs(1), .transitions_count = 1,
    };
    if (!menu->transitions) return NULL;
    menu->transitions[0] = ak_new_transition(next, ak_talk_menu_closed_evaluator, sizeof(ak_talk_menu_closed_evaluator));
    return menu;
}

static er_ezstate_state_t *ak_shop_state(const ak_shop_t *shop, int id, er_ezstate_state_t *parent) {
    if (!shop->count) return NULL;
    er_ezstate_state_t *state = ak_pool_alloc(sizeof(*state));
    if (!state) return NULL;
    *state = (er_ezstate_state_t){
        .id = id, .entry_events = ak_new_events(1), .entry_events_count = 1,
        .transitions = ak_new_transition_ptrs(1), .transitions_count = 1,
    };
    er_ezstate_arg_t *args = ak_new_args(2);
    if (!state->entry_events || !state->transitions || !args) return NULL;
    args[0] = ak_int_arg((int)shop->id);
    args[1] = ak_int_arg((int)shop->id + AK_SHOP_CAPACITY);
    state->entry_events[0] = (er_ezstate_event_t){ER_TALK_CMD_open_regular_shop, args, 2};
    state->transitions[0] = ak_new_transition(parent, ak_shop_closed_evaluator, sizeof(ak_shop_closed_evaluator));
    return state;
}

typedef struct {
    int gesture_id;
    int event_flag_id;
} ak_gesture_def_t;

static const ak_gesture_def_t ak_gestures_list[] = {
    {0, 60800}, {1, 60801}, {2, 60802}, {3, 60803},
    {4, 60804}, {5, 60805}, {6, 60806}, {7, 60807},
    {8, 60808}, {9, 60809}, {10, 60810}, {20, 60811},
    {21, 60812}, {22, 60813}, {23, 60814}, {24, 60815},
    {25, 60816}, {30, 60817}, {40, 60818}, {41, 60819},
    {50, 60820}, {51, 60821}, {52, 60822}, {53, 60823},
    {54, 60824}, {60, 60826}, {70, 60827}, {71, 60828},
    {72, 60829}, {73, 60830}, {80, 60831}, {90, 60832},
    {91, 60833}, {92, 60834}, {93, 60835}, {94, 60836},
    {95, 60837}, {97, 60839}, {98, 60840}, {100, 60841},
    {101, 60842}, {102, 60843}, {103, 60845}, {104, 60846},
    {105, 60847}, {106, 60848},
    /* gesture108 (The Ring) intentionally omitted: see merchant TODO comment. */
};

static const ak_gesture_def_t ak_dlc_gestures_list[] = {
    {111, 0}, {112, 0},
    {114, 0}, {115, 0},
};

static const ak_gesture_def_t ak_cut_gestures_list[] = {
    {55, 60825}, {96, 60838},
};

static er_ezstate_state_t *ak_build_gestures(er_ezstate_state_t *parent, int id,
                                             const ak_gesture_def_t *gestures, size_t count) {
    er_ezstate_state_t *menu = ak_pool_alloc(sizeof(*menu));
    er_ezstate_state_t *unlock = ak_pool_alloc(sizeof(*unlock));
    if (!menu || !unlock) return NULL;
    const ak_choice_t choice = {64, AK_MSG_unlock, unlock};
    ak_build_menu(menu, id, parent, &choice, 1);

    er_ezstate_event_t *events = ak_new_events(count * 2);
    if (!events) return NULL;
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        er_ezstate_arg_t *args = ak_new_args(1);
        if (!args) return NULL;
        *args = ak_int_arg(gestures[i].gesture_id);
        events[n++] = (er_ezstate_event_t){ER_TALK_CMD_acquire_gesture, args, 1};
        if (gestures[i].event_flag_id) {
            args = ak_new_args(2);
            if (!args) return NULL;
            args[0] = ak_int_arg(gestures[i].event_flag_id);
            args[1] = ak_int_arg(0);
            events[n++] = (er_ezstate_event_t){ER_TALK_CMD_set_event_flag, args, 2};
        }
    }
    *unlock = (er_ezstate_state_t){
        .id = id + 2, .entry_events = events, .entry_events_count = n,
        .transitions = ak_new_transition_ptrs(1), .transitions_count = 1,
    };
    if (!unlock->transitions) return NULL;
    unlock->transitions[0] = ak_return_to(menu);
    return menu;
}

/* Base and DLC inventories use the same category order in ak_mod_shops.
 * Keep the game's state IDs independent of which categories have stock. */
static er_ezstate_state_t *ak_build_inventory(const ak_shop_t *shops, bool dlc, er_ezstate_state_t *dlc_menu) {
    er_ezstate_state_t *menu = dlc ? ak_pool_alloc(sizeof(*menu)) : &ak_browse_inventory_state;
    er_ezstate_state_t *items = ak_pool_alloc(sizeof(*items));
    if (!menu || !items) return NULL;
    er_ezstate_state_t *gestures = dlc
        ? ak_build_gestures(menu, 5500, ak_dlc_gestures_list, ARRAYSIZE(ak_dlc_gestures_list))
        : ak_build_gestures(menu, 5300, ak_gestures_list, ARRAYSIZE(ak_gestures_list));
    int id = dlc ? 5700 : 5000;
    int shop = dlc ? 5800 : 5200;

    const ak_choice_t categories[] = {
        {60, AK_MSG_consumables,         ak_shop_state(&shops[7], shop + 7, items)},
        {61, AK_MSG_materials,           ak_shop_state(&shops[8], shop + 8, items)},
        {62, AK_MSG_spirit_summons,      ak_shop_state(&shops[6], shop + 6, items)},
        {63, AK_MSG_miscellaneous_items, ak_shop_state(&shops[9], shop + 9, items)},
    };
    er_ezstate_state_t *item_menu = ak_build_menu(items, id + 2, menu, categories, ARRAYSIZE(categories));
    const ak_choice_t entries[] = {
        {50, AK_MSG_weapons,       ak_shop_state(&shops[0], shop, menu)},
        {51, AK_MSG_ammunition,    ak_shop_state(&shops[4], shop + 4, menu)},
        {52, AK_MSG_spells,        ak_shop_state(&shops[2], shop + 2, menu)},
        {53, AK_MSG_ashes_of_war,  ak_shop_state(&shops[5], shop + 5, menu)},
        {54, AK_MSG_armor,         ak_shop_state(&shops[1], shop + 1, menu)},
        {55, AK_MSG_talismans,     ak_shop_state(&shops[3], shop + 3, menu)},
        {56, AK_MSG_items,         item_menu},
        {57, AK_MSG_dlc,           dlc_menu},
        {58, AK_MSG_gestures,      gestures},
    };
    return ak_build_menu(menu, id, dlc ? &ak_browse_inventory_state : NULL, entries, ARRAYSIZE(entries));
}

bool ak_talkscript_utils_init(const ak_shop_t shops[AK_SHOP_COUNT]) {
    ak_build_failed = false;
    ak_menu_heap = HeapCreate(0, 0, 0);
    if (!ak_menu_heap) return false;
    /* The talkscript hook supplies the original main menu as the return target. */
    ak_main_menu_return_transition = (er_ezstate_transition_t){
        .evaluator = (unsigned char *)ak_else_evaluator, .evaluator_count = sizeof(ak_else_evaluator),
    };
    ak_browse_inventory_event = ak_talk_entry(48, AK_MSG_browse_inventory);
    ak_browse_cut_content_event = ak_talk_entry(49, AK_MSG_browse_cut_content);
    ak_browse_inventory_transition = ak_choice_transition(48, &ak_browse_inventory_state);
    ak_browse_cut_content_transition = ak_choice_transition(49, &ak_browse_cut_content_state);

    er_ezstate_state_t *dlc_menu = NULL;
    for (int i = 12; i < AK_SHOP_COUNT; ++i) {
        if (!shops[i].count) continue;
        dlc_menu = ak_build_inventory(shops + 12, true, NULL);
        break;
    }
    ak_build_inventory(shops, false, dlc_menu);

    const ak_choice_t cut[] = {
        {54, AK_MSG_armor,    ak_shop_state(&shops[11], 5211, &ak_browse_cut_content_state)},
        {59, AK_MSG_goods,    ak_shop_state(&shops[10], 5210, &ak_browse_cut_content_state)},
        {58, AK_MSG_gestures, ak_build_gestures(&ak_browse_cut_content_state, 5400,
                                                ak_cut_gestures_list, ARRAYSIZE(ak_cut_gestures_list))},
    };
    ak_build_menu(&ak_browse_cut_content_state, 5100, NULL, cut, ARRAYSIZE(cut));
    /* A missing category can mean no stock. Never publish a partial graph on allocation failure. */
    if (ak_build_failed) {
        ak_talkscript_utils_uninit();
        return false;
    }
    return true;
}

static bool ak_command_is(er_ezstate_command_t a, er_ezstate_command_t b) {
    return a.bank == b.bank && a.id == b.id;
}

bool ak_patch_states(er_ezstate_state_group_t *group) {
    er_ezstate_arg_t *purchase = NULL, *sell = NULL;
    er_ezstate_state_t *menu = NULL, *dispatch = NULL;
    for (size_t i = 0; i < group->states_count; ++i) {
        er_ezstate_state_t *state = &group->states[i];
        for (size_t j = 0; j < state->entry_events_count; ++j) {
            er_ezstate_event_t *event = &state->entry_events[j];
            /* Conditional entries have a leading condition before the ID and text. */
            bool conditional = ak_command_is(event->command, ER_TALK_CMD_add_talk_list_data_if);
            if (!conditional && !ak_command_is(event->command, ER_TALK_CMD_add_talk_list_data) &&
                !ak_command_is(event->command, ER_TALK_CMD_add_talk_list_data_alt)) continue;
            if (event->args_count < (conditional ? 3u : 2u)) continue;
            er_ezstate_arg_t *args = event->args + conditional;
            switch (ak_get_int_value(args[1])) {
                case AK_MSG_purchase: purchase = args; break;
                case AK_MSG_sell: sell = args; break;
                case AK_MSG_about_kale: menu = state; break;
                case AK_MSG_browse_inventory:
                case AK_MSG_browse_cut_content: return true;
            }
        }
        for (size_t j = 0; j < state->transitions_count; ++j) {
            const er_ezstate_transition_t *tr = state->transitions[j];
            if (tr->evaluator_count > 1 && tr->evaluator[0] == 0x57) {
                dispatch = state;
                break;
            }
        }
    }
    if (!menu || !dispatch) return false;
    if (dispatch->transitions_count > SIZE_MAX / sizeof(*dispatch->transitions) - 2 ||
        menu->entry_events_count > SIZE_MAX / sizeof(*menu->entry_events) - 2) return false;
    size_t last = dispatch->transitions_count - 1;
    er_ezstate_transition_t **trs = ak_new_transition_ptrs(last + 3);
    if (!trs) return false;

    if (purchase && sell) {
        memcpy(purchase, ak_browse_inventory_event.args, 2 * sizeof(*purchase));
        memcpy(sell, ak_browse_cut_content_event.args, 2 * sizeof(*sell));
    } else {
        size_t count = menu->entry_events_count;
        er_ezstate_event_t *events = ak_new_events(count + 2);
        if (!events) {
            HeapFree(ak_menu_heap, 0, trs);
            return false;
        }
        size_t pos = 0;
        while (pos < count && !ak_command_is(menu->entry_events[pos].command, ER_TALK_CMD_show_shop_message)) ++pos;
        memcpy(events, menu->entry_events, pos * sizeof(*events));
        events[pos] = ak_browse_inventory_event;
        events[pos + 1] = ak_browse_cut_content_event;
        memcpy(events + pos + 2, menu->entry_events + pos, (count - pos) * sizeof(*events));
        menu->entry_events = events;
        menu->entry_events_count = count + 2;
    }

    /* Preserve the original catch-all as the final transition. */
    memcpy(trs, dispatch->transitions, last * sizeof(*trs));
    trs[last] = &ak_browse_inventory_transition;
    trs[last + 1] = &ak_browse_cut_content_transition;
    trs[last + 2] = dispatch->transitions[last];
    dispatch->transitions = trs;
    dispatch->transitions_count += 2;
    return true;
}

void ak_talkscript_utils_uninit(void) {
    if (ak_menu_heap) HeapDestroy(ak_menu_heap);
    ak_menu_heap = NULL;
    memset(&ak_main_menu_return_transition, 0, sizeof(ak_main_menu_return_transition));
    memset(&ak_browse_inventory_state, 0, sizeof(ak_browse_inventory_state));
    memset(&ak_browse_cut_content_state, 0, sizeof(ak_browse_cut_content_state));
    memset(&ak_browse_inventory_transition, 0, sizeof(ak_browse_inventory_transition));
    memset(&ak_browse_cut_content_transition, 0, sizeof(ak_browse_cut_content_transition));
    ak_browse_inventory_event = (er_ezstate_event_t){0};
    ak_browse_cut_content_event = (er_ezstate_event_t){0};
}
