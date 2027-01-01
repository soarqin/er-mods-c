/*
 * Copyright (C) 2024,2025, Soar Qin<soarchin@gmail.com>

 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>

#include <er_param/param.h>

/* Forward declarations: er_msg_repository_imp_t and er_game_data_man_t are
 * used only as opaque pointer types in the API struct, so consumers of
 * er_param_api.h don't need to pull in from/messages.h or from/game_data.h
 * (which would force recompilation of unrelated extdlls when those headers
 * change). Consumers that need the full struct layouts include the
 * corresponding from/ headers explicitly. */
typedef struct er_msg_repository_imp_s er_msg_repository_imp_t;
typedef struct er_game_data_man_s er_game_data_man_t;
typedef struct er_wstring_impl_s er_wstring_impl_t;

#ifdef __cplusplus
extern "C" {
#endif

/* er_param.dll exports er_param_api_get. See ../../API.md for a C client.
 * The DLL owns this table. Keep it loaded while using the API. There is no
 * size field: check api_version before reading each appended group. */
typedef struct er_param_api_s {
    /* v1 prefix. Getting the API does not wait for PARAM initialization. */
    uint32_t api_version;
    /* After load, pass an exact, non-NULL game name (e.g. L"MenuCommonParam").
     * Returns a borrowed game table or NULL. Use param.h for row access. */
    const er_param_table_t *(*find_table)(const wchar_t *name);
    /* Borrow the inline or heap buffer of a live game string. NULL in => NULL
     * out. Copy before the source changes or goes away. See wstring.h. */
    const wchar_t *(*wstring_str)(const er_wstring_impl_t *str);

    /* True once the table index is ready, even if callbacks are still running. */
    bool (*is_loaded)(void);
    /* One shot per registration. If already loaded, cb(userp) runs inline
     * before return. Otherwise the loader thread dispatches it on success.
     * Initialize userp first. False for NULL cb or queue allocation failure.
     * True does not guarantee delivery if loading or snapshot allocation fails. */
    bool (*on_param_loaded)(void (*cb)(void *userp), void *userp);
    /* Remove one pending (cb, userp) pair. Does not wait for or cancel a
     * snapshot already taken. Keep code and userp alive through dispatch. */
    void (*off_param_loaded)(void (*cb)(void *userp), void *userp);

    /* API v2 additions (appended; existing field offsets preserved). Each
     * accessor returns the scanned runtime address/pointer, or NULL if the
     * signature did not resolve. The msg_repository / game_data_man accessors
     * dereference the indirect pointer slot (may be NULL until the game
     * initializes it). */
    /* Borrow the current message repository; see from/messages.h for IDs. */
    er_msg_repository_imp_t *(*get_msg_repository)(void);
    /* Borrow the current game data manager. Check its children separately. */
    er_game_data_man_t *(*get_game_data_man)(void);

    /* These return native function addresses, not the results of calling
     * those functions. Match the game ABI and context before using them. */
    /* Look up a shop by type and lineup ID range. */
    void *(*get_lookup_shop_menu)(void);
    /* Look up one lineup row by shop type and ID. */
    void *(*get_lookup_shop_lineup)(void);
    /* Look up text by repository, message bundle and message ID. */
    void *(*get_msg_repository_lookup_entry)(void);
    /* Enter an EzState machine state (from/ezstate.h). */
    void *(*get_ezstate_enter_state)(void);
    /* Read an event flag from its manager. */
    void *(*get_get_event_flag)(void);
    /* Query the selling price for an item ID. */
    void *(*get_get_sell_value)(void);
    /* Query the storage limit for an item ID. */
    void *(*get_get_max_repository_num)(void);
    /* Open a regular shop for a lineup ID range. */
    void *(*get_open_regular_shop)(void);

    /* v3. Borrow the current writable menu sort array, or NULL if the menu
     * or layout is unavailable. Reacquire on use. See ER_SORT_INDEX_ALL_ITEMS
     * in from/game_data.h. No length is returned. */
    uint32_t *(*get_menu_sorts)(void);
} er_param_api_t;

/* Function type for GetProcAddress(module, "er_param_api_get"). */
typedef const er_param_api_t *(*er_param_api_get_t)(void);

#ifdef __cplusplus
}
#endif
