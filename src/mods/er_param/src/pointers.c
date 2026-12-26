/*
 * Copyright (C) 2024,2025, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#include "pointers.h"

#include "process/scanner.h"
#include <string.h>

er_pointers_t er_pointers;

/* Multiple call sites are valid only if they all resolve to the same target. */
static void *scan_relative(image_section_t text, const char *pattern, size_t operand,
                           image_section_t target, size_t length) {
    void *result = NULL;
    uint8_t *match;
    while ((match = sig_scan(text.base, text.size, pattern)) != NULL) {
        void *address = image_rel32(match + operand, target, length);
        if (!address || (result && result != address)) return NULL;
        result = address;
        text.size -= (size_t)(match - text.base) + 1;
        text.base = match + 1;
    }
    return result;
}

static void *scan_function(image_section_t text, const char *pattern, size_t back) {
    uint8_t *match = image_scan_unique(text, pattern);
    return match && (size_t)(match - text.base) >= back ? match - back : NULL;
}

static uint32_t scan_menu_sorts(image_section_t text) {
    /* mov [rbp+rsi*4+disp32], edx. Only accept verified array offsets. */
    const uint8_t *store = image_scan_unique(text,
        "0F BA F7 1F C1 E2 1F 0B D7 89 94 B5 ?? ?? ?? ?? 48 8B 03 48 8B 88 B8 12 00 00");
    uint32_t offset;
    if (!store) return 0;
    memcpy(&offset, store + 12, sizeof(offset));
    return offset == 0x13e8 || offset == 0x1440 ? offset : 0;
}

uint32_t er_pointers_init(uint32_t init) {
    size_t image_size = 0;
    void *image_base = get_module_image_base(NULL, &image_size);
    return er_pointers_scan(&er_pointers, get_image_section(image_base, image_size, ".text"),
                           get_image_section(image_base, image_size, ".data"), init);
}

uint32_t er_pointers_scan(er_pointers_t *out, image_section_t text, image_section_t data, uint32_t init) {
    uint32_t res = 0;
#define RESOLVE(flag, field, expression) do { \
    if (init & (flag)) { \
        out->field = (expression); \
        if (out->field) res |= (flag); \
    } \
} while (0)
    RESOLVE(INIT_CS_REGULATION_MANAGER, cs_regulation_manager,
        scan_relative(text, "48 8B 0D ?? ?? ?? ?? 48 85 C9 74 0B 4C 8B C0 48 8B D7", 3, data, sizeof(void *)));
    RESOLVE(INIT_SOLO_PARAM_REPOSITORY, solo_param_repository,
        scan_relative(text, "48 8B 0D ?? ?? ?? ?? 48 85 C9 0F 84 ?? ?? ?? ?? 45 33 C0 BA 8D 00 00 00 E8", 3, data, sizeof(void *)));
    RESOLVE(INIT_MSG_REPOSITORY, msg_repository,
        scan_relative(text, "48 8B 3D ?? ?? ?? ?? 44 0F B6 30 48 85 FF 75", 3, data, sizeof(void *)));
    RESOLVE(INIT_GAME_DATA_MAN, game_data_man,
        scan_relative(text, "48 8B 05 ?? ?? ?? ?? 48 85 C0 74 05 48 8B 40 58 C3 C3", 3, data, sizeof(void *)));
    RESOLVE(INIT_LOOKUP_SHOP_MENU, lookup_shop_menu,
        scan_relative(text, "?? 8B 4E 14 ?? 8B 46 10 33 D2 48 8D 4D ?? E8 ?? ?? ?? ??", 15, text, 1));
    RESOLVE(INIT_LOOKUP_SHOP_LINEUP, lookup_shop_lineup,
        scan_function(text, "48 8D 15 ?? ?? ?? ?? 45 33 C0 ?? ?? ?? E8 ?? ?? ?? ?? 48 85 C0 74 ??", 129));
    RESOLVE(INIT_MSG_REPOSITORY_LOOKUP_ENTRY, msg_repository_lookup_entry,
        scan_relative(text, "8B DA 44 8B CA 33 D2 48 8B F9 44 8D 42 6F E8 ?? ?? ?? ??", 15, text, 1));
    RESOLVE(INIT_EZSTATE_ENTER_STATE, ezstate_enter_state,
        scan_relative(text, "80 7E 18 00 74 15 4C 8D 44 24 40 48 8B D6 48 8B 4E 20 E8 ?? ?? ?? ??", 19, text, 1));
    RESOLVE(INIT_EVENT_FLAG_GET, get_event_flag,
        scan_function(text, "41 F7 F0 4C 8B D1 45 33 C9 44 0F AF C0 45 2B D8", 12));
    RESOLVE(INIT_SELL_VALUE, get_sell_value,
        scan_function(text, "83 CB FF 41 8B C0 C1 E8 1C 48 8B F1 83 F8 0F", 29));
    RESOLVE(INIT_MAX_REPOSITORY_NUM, get_max_repository_num,
        scan_function(text, "48 8B 5C 24 70 B8 58 02 00 00 48 8B 7C 24 78", 521));
    RESOLVE(INIT_OPEN_REGULAR_SHOP, open_regular_shop,
        scan_function(text, "4C 8B 49 18 48 8B D9 48 8D 4C 24 20 E8 ?? ?? ?? ?? 48 8D 4C 24 20 0F 10 00 C7 43 10 05 00 00 00", 6));
    RESOLVE(INIT_MENU_SORTS, menu_sorts_offset, scan_menu_sorts(text));
#undef RESOLVE
    return res;
}
