# er_param API guide

`er_param.dll` lets mods look up PARAM tables by name, receive load notifications, and access game objects and native function addresses. The current C API is **v3**. For table lookups and row iteration, v1 is sufficient.

## Read your first row

1. Target Windows x64 and C11. If your mod has its own CMake target in this repository, add `target_link_libraries(my_mod PRIVATE er_param::headers)` after creating the target. Replace `my_mod` with your target name. The build already links this header target for ordinary mods without their own `CMakeLists.txt`. For external projects, add `src/mods/er_param/include` to your include path.
2. Run the game offline and configure your loader to load `er_param.dll` before your mod. The header target supplies declarations and types. You do not need an import library. Keep the provider loaded while using the API because `GetModuleHandleW` does not increment the module's reference count.
3. Call `start_param()` once on an initialization thread outside `DllMain`. This example assumes your mod stays loaded for the life of the process. The callback reads the player's HP display limit from the first row of `MenuCommonParam` and writes it to the debugger.

```c
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <er_param/er_param_api.h>
#include <er_param/defs/menu_common_param.h>

static const er_param_api_t *param;

static void read_menu(void *userp) {
    (void)userp;
    const er_param_table_t *table = param->find_table(L"MenuCommonParam");
    if (!table || !table->count) {
        OutputDebugStringA("MenuCommonParam missing or empty\n");
        return;
    }
    er_param_table_iterate_begin(table, const er_menu_common_param_t, row) {
        char line[96];
        snprintf(line, sizeof line, "playerMaxHpLimit = %d\n", row->playerMaxHpLimit);
        OutputDebugStringA(line);
        break;
    } er_param_table_iterate_end();
}

bool start_param(void) {
    HMODULE module = GetModuleHandleW(L"er_param.dll");
    if (!module) return false;
    er_param_api_get_t get = (er_param_api_get_t)GetProcAddress(module, "er_param_api_get");
    const er_param_api_t *api = get ? get() : NULL;
    if (!api || api->api_version < 1) return false;
    param = api;  // The callback can run before on_param_loaded returns.
    return param->on_param_loaded(read_menu, NULL);
}

void cancel_pending_read(void) {
    if (param) param->off_param_loaded(read_menu, NULL);
}
```

If `start_param()` returns `false`, check the module name, load order, and export name. If the provider has yet to load, retry on a worker thread with a timeout. A return value of `true` means the provider accepted the registration. The callback may already have run or may still be pending. `cancel_pending_read()` can cancel only a callback still in the queue.

## Choose an API version

The `er_param_api_get` export has type `er_param_api_get_t`. It takes no arguments and returns a `const er_param_api_t *` owned by the provider. Do not free the table or copy it using the size of your local struct. The table has no `size` field. Check `api_version` before accessing any appended member, even to test a function pointer for `NULL`.

| Minimum version | Members introduced | Fallback for older providers |
| --- | --- | --- |
| v1 | `find_table`, `wstring_str`, `is_loaded`, `on_param_loaded`, `off_param_loaded` | Disable the feature if the export is missing or the version is below v1. |
| v2 | Ten accessors from `get_msg_repository` through `get_open_regular_shop` | On v1, keep reading tables and skip native objects and functions. |
| v3 | `get_menu_sorts` | On v1 and v2, leave the game's sort order unchanged. |

## v1 load notifications and cancellation

| Call | Behavior |
| --- | --- |
| `bool is_loaded(void)` | Returns `true` once the table index is ready. Other callbacks may still be running and game objects may still be uninitialized. |
| `bool on_param_loaded(void (*cb)(void *), void *userp)` | Invokes `cb(userp)` at most once per registration. `userp` may be `NULL`. Returns `false` for a null `cb` or a queue allocation failure. Duplicate registrations trigger separate calls. |
| `void off_param_loaded(void (*cb)(void *), void *userp)` | Removes one pending entry per call by matching both the function and context pointers. A null callback or a missing match has no effect. |

Initialize all state before registering and release any locks the callback needs. If the index is ready, the provider calls `cb` synchronously on the registering thread. Otherwise, once the index is ready, the loader thread takes a snapshot of the queue, applies the built-in cursor speed setting, then runs the callbacks in the snapshot. A later synchronous registration can therefore run first.

The provider waits about 30 seconds for the game to load PARAM data. If scanning, loading, or callback snapshot allocation fails, you may never receive a notification. There is no separate failure callback. Set a timeout. `off_param_loaded` neither waits for running callbacks nor cancels callbacks already in the snapshot. Keep the callback code and `userp` valid until the call finishes.

**If your mod can unload at any time**, avoid leaving callbacks registered across DLLs. Poll `is_loaded()` on your own worker thread with a timeout and read the tables directly once ready. Stop the thread and wait for it to exit before unloading.

## v1 tables, rows, and strings

- Call `const er_param_table_t *find_table(const wchar_t *name)` only after loading completes. Pass a non-null, null-terminated, case-sensitive game table name. A missing table yields `NULL`. Supply the row type separately. For example, `L"MenuCommonParam"` uses `er_menu_common_param_t` from `<er_param/defs/menu_common_param.h>`.
- `table->count` is the row count. `entries[i].param_id` is the row ID and `entries[i].offset` is the byte offset from the start of the table. The iteration macro exposes `entry->param_id` and a row pointer with the name you supply. Both iteration and lookup macros declare `count`, `i`, and `entry`. Use distinct variable names and arguments without side effects.
- On a match, `param_table_find_id` returns the row pointer directly from the enclosing function. Otherwise execution continues after the macro. Add the helper below to the same source file as the first example and call `find_menu_row(param, id)` after loading.
- `const wchar_t *wstring_str(const er_wstring_impl_t *str)` returns the internal buffer of a game string, or `NULL` for a null argument. See `<er_param/wstring.h>` for the full layout. Across DLL boundaries, use `wstring_str` in the function table. You do not need to link the internal implementation.

```c
const er_menu_common_param_t *find_menu_row(const er_param_api_t *api, uint64_t id) {
    const er_param_table_t *table = api->find_table(L"MenuCommonParam");
    if (!table) return NULL;
    param_table_find_id(table, id, const er_menu_common_param_t);
    return NULL;
}
```

The game owns the tables, rows, and strings. Never free these pointers or reuse them after the game rebuilds the underlying objects. Copy any fields you need to keep. The row macros assume the struct matches the game version. Writes affect data shared by the game and other mods, so verify the layout and timing before writing.

## v2 game objects and native functions

Wait until PARAM data is ready before using these accessors. Each takes no arguments and can independently return `NULL`. Retry later if an object is still initializing. If a signature fails to resolve, skip the feature that depends on it.

| Call | Return value and use |
| --- | --- |
| `get_msg_repository()` | The current `er_msg_repository_imp_t *`. See `<er_param/from/messages.h>` for the repository type and the `er_msgbnd_t` message categories. |
| `get_game_data_man()` | The current `er_game_data_man_t *`. See `<er_param/from/game_data.h>` for the layout. Check each child pointer, including `player_game_data`, for `NULL` before use. |

The other eight accessors return native function addresses as `void *`. For example, `api->get_get_event_flag()` gives you the address of the flag reader. You still need to call that function to read a flag. The signatures below come from `almighty_kale` in this repository. They depend on the game version and calling context and fall outside the provider's C API compatibility guarantees. Call them only with valid objects, the correct thread context, and matching layouts.

| Accessor | Native signature and purpose |
| --- | --- |
| `get_lookup_shop_menu()` | `Result *(Result *out, unsigned char type, int begin, int end)` looks up a shop by type and lineup ID range. |
| `get_lookup_shop_lineup()` | `void(Result *out, unsigned char type, int id)` looks up a lineup row by shop type and ID. |
| `get_msg_repository_lookup_entry()` | `const wchar_t *(er_msg_repository_imp_t *repo, unsigned int unknown, er_msgbnd_t bundle, int id)` looks up text by bundle and ID. The in-tree client passes `unknown = 0`. |
| `get_ezstate_enter_state()` | `void(er_ezstate_state_t *state, er_ezstate_machine_impl_t *machine, void *context)` enters a state. See `<er_param/from/ezstate.h>` for the types. |
| `get_get_event_flag()` | `unsigned int(void *manager, unsigned int id)` reads an event flag. Obtain the event manager separately. |
| `get_get_sell_value()` | `int(unsigned int *item_id)` returns the selling price. |
| `get_get_max_repository_num()` | `unsigned long long(unsigned int *item_id)` returns the storage limit for an item. |
| `get_open_regular_shop()` | `void(void *context, long long begin, long long end)` opens a regular shop for a lineup ID range. |

`Result` stands for [ak_find_shop_menu_result_t](../almighty_kale/src/shop_hooks.h). On x64 the struct occupies 16 bytes, with `unsigned char shop_type` at offset 0, `int id` at offset 4, and `const er_shop_lineup_param_t *row` at offset 8.

## v3 menu sort order

`uint32_t *get_menu_sorts(void)` returns the current menu's writable sort array, or `NULL` if the game data, menu, or sort layout is unavailable. Reacquire the pointer before each use. The API supplies no length, so use only known indices. This helper takes the resolved API table and an output pointer and reads the All Items sort value when the menu is available.

```c
#include <er_param/from/game_data.h>

bool read_item_sort(const er_param_api_t *api, uint32_t *out) {
    if (!api || !out || api->api_version < 3 || !api->get_menu_sorts) return false;
    uint32_t *sorts = api->get_menu_sorts();
    if (!sorts) return false;
    *out = sorts[ER_SORT_INDEX_ALL_ITEMS];
    return true;
}
```

`ER_MENU_SORT_ITEM_TYPE_ASCENDING` sorts items by type in ascending order. See [shop_hooks.c](../almighty_kale/src/shop_hooks.c) for a write example and [er_param_api.h](include/er_param/er_param_api.h) and [param.h](include/er_param/param.h) for the full declarations. Follow the [API update rules](../../../AGENTS.md) when changing the interface.
