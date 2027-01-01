# er_param 接口使用指南

`er_param.dll` 提供按名称查找 PARAM 表、加载完成通知、游戏对象和原生函数地址。当前 C 接口为 **v3**。只读表或遍历行时，v1 就够用。

## 接入并读取一行

1. 使用 Windows x64 和 C11。仓库内有独立 CMake 目标的 mod 可在目标创建后添加 `target_link_libraries(my_mod PRIVATE er_param::headers)`，将 `my_mod` 换成自己的目标名。没有独立 `CMakeLists.txt` 的普通 mod 已由仓库自动关联该头文件目标。外部项目把 `src/mods/er_param/include` 加入包含目录。
2. 离线运行游戏，让加载器先加载 `er_param.dll`，再加载调用方。头文件目标只提供声明和类型，无需导入库。`GetModuleHandleW` 不增加引用计数，使用期间须保持提供方已加载。
3. 在 `DllMain` 外的初始化线程调用一次下面的 `start_param()`。示例适用于随进程常驻的 mod。注册成功后，回调读取 `MenuCommonParam` 第一行的玩家生命值显示上限，并把结果写到调试输出。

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

`start_param()` 返回 `false` 时，先检查模块名、加载顺序和导出名。提供方尚未加载时可在工作线程限时重试。返回 `true` 表示注册被接受，回调可能已经执行，也可能还在等待。`cancel_pending_read()` 只能取消仍在队列里的回调。

## 选择接口版本

`er_param_api_get` 的类型是 `er_param_api_get_t`，无参数，返回提供方持有的 `const er_param_api_t *`。不要释放或按本地结构体大小复制整张表。表中没有 `size` 字段，访问新增成员前必须先比较 `api_version`，包括检查函数指针是否为空时。

| 最低版本 | 可使用的成员 | 旧版处理 |
| --- | --- | --- |
| v1 | `find_table`、`wstring_str`、`is_loaded`、`on_param_loaded`、`off_param_loaded` | 低于 v1 或缺少导出时停用功能 |
| v2 | 从 `get_msg_repository` 到 `get_open_regular_shop` 的 10 个访问器 | v1 可继续读表，跳过原生对象和函数 |
| v3 | `get_menu_sorts` | v1、v2 保持游戏原有排序 |

## v1 加载和取消

| 调用 | 行为 |
| --- | --- |
| `bool is_loaded(void)` | 表索引建好后返回 `true`。不保证其他回调已完成，也不保证游戏对象已初始化。 |
| `bool on_param_loaded(void (*cb)(void *), void *userp)` | 每次注册最多调用一次 `cb(userp)`。`userp` 可为 `NULL`。`cb` 为空或队列分配失败时返回 `false`。重复注册会分别触发。 |
| `void off_param_loaded(void (*cb)(void *), void *userp)` | 按函数和上下文指针同时匹配，每次移除一个待执行项。传空回调或未找到时无操作。 |

注册前准备好全部状态，避免持有回调也要获取的锁。表已就绪时，提供方在注册线程同步调用 `cb`。否则，加载线程在索引就绪后取出队列，应用内置光标速度设置，再执行取出的回调。后注册的同步回调可能先执行。

提供方等待游戏加载 PARAM 的时间约为 30 秒。扫描、加载或回调快照分配失败时，可能收不到通知，没有独立的失败回调。不要无限等待。`off_param_loaded` 不会等待正在执行的回调，也无法取消已取出的回调。回调代码和 `userp` 必须在调用结束前保持有效。**如果 mod 需要随时卸载**，可在自己的工作线程限时轮询 `is_loaded()`，就绪后直接读表，卸载前停止并等待该线程退出，避免留下跨 DLL 回调。

## v1 查表、定位行和读字符串

- `const er_param_table_t *find_table(const wchar_t *name)` 接收非空、以零结尾且区分大小写的游戏表名。只在加载就绪后调用。查不到时返回 `NULL`。表名与行类型分开指定，例如 `L"MenuCommonParam"` 对应 `<er_param/defs/menu_common_param.h>` 中的 `er_menu_common_param_t`。
- `table->count` 是行数。`entries[i].param_id` 是行 ID，`entries[i].offset` 是相对表首的字节偏移。遍历宏在循环体中提供 `entry->param_id` 和指定名称的行指针。两个宏都会声明 `count`、`i` 和 `entry`，传参用独立变量，避免同名和副作用。
- `param_table_find_id` 命中时直接从所在函数返回行指针，未命中则继续执行。下面的辅助函数可与第一段示例放在同一源文件，加载后调用 `find_menu_row(param, id)`。
- `const wchar_t *wstring_str(const er_wstring_impl_t *str)` 返回游戏宽字符串的内部缓冲区，传入 `NULL` 返回 `NULL`。完整布局见 `<er_param/wstring.h>`。跨 DLL 使用函数表中的 `wstring_str`，无需直接链接内部实现函数。

```c
const er_menu_common_param_t *find_menu_row(const er_param_api_t *api, uint64_t id) {
    const er_param_table_t *table = api->find_table(L"MenuCommonParam");
    if (!table) return NULL;
    param_table_find_id(table, id, const er_menu_common_param_t);
    return NULL;
}
```

表、行、字符串均由游戏持有。不要释放或跨对象重建缓存指针，需要保留时复制所需字段。行宏不检查结构体是否匹配游戏版本。写入会改变游戏和其他 mod 共用的数据，确认布局和写入时机后再操作。

## v2 获取游戏对象和原生函数

建议在 PARAM 就绪后调用。以下访问器均无参数，每项都可能独立返回 `NULL`。对象尚未初始化时可稍后重新获取。签名未解析时应跳过对应功能。

| 调用 | 返回值与用途 |
| --- | --- |
| `get_msg_repository()` | 当前 `er_msg_repository_imp_t *`，消息库类型和消息分类 `er_msgbnd_t` 见 `<er_param/from/messages.h>`。 |
| `get_game_data_man()` | 当前 `er_game_data_man_t *`，布局见 `<er_param/from/game_data.h>`。读取 `player_game_data` 等子对象前分别判空。 |

其余 8 个访问器返回 `void *`，只取得游戏函数地址。例如 `api->get_get_event_flag()` 取得读取事件标志的函数地址，调用本身不会返回标志值。下表列出仓库内 `almighty_kale` 使用的原生函数签名，便于核对参数和返回值。它们依赖目标游戏版本和游戏调用上下文，不属于提供方保证兼容的 C 函数表。没有有效的对象、线程上下文或匹配的布局时不要调用。

| 访问器 | 原生签名与用途 |
| --- | --- |
| `get_lookup_shop_menu()` | `Result *(Result *out, unsigned char type, int begin, int end)`，按商品范围查商店。 |
| `get_lookup_shop_lineup()` | `void(Result *out, unsigned char type, int id)`，按 ID 查商品行。 |
| `get_msg_repository_lookup_entry()` | `const wchar_t *(er_msg_repository_imp_t *repo, unsigned int unknown, er_msgbnd_t bundle, int id)`，按分类和 ID 查文本，仓库调用方传 `unknown = 0`。 |
| `get_ezstate_enter_state()` | `void(er_ezstate_state_t *state, er_ezstate_machine_impl_t *machine, void *context)`，进入状态，类型见 `<er_param/from/ezstate.h>`。 |
| `get_get_event_flag()` | `unsigned int(void *manager, unsigned int id)`，读取事件标志。调用方需另行取得事件管理器。 |
| `get_get_sell_value()` | `int(unsigned int *item_id)`，查询售价。 |
| `get_get_max_repository_num()` | `unsigned long long(unsigned int *item_id)`，查询仓库存放上限。 |
| `get_open_regular_shop()` | `void(void *context, long long begin, long long end)`，按商品范围打开普通商店。 |

表中的 `Result` 是 [ak_find_shop_menu_result_t](../almighty_kale/src/shop_hooks.h) 的简写。x64 下结构体共 16 字节，依次为偏移 0 的 `unsigned char shop_type`、偏移 4 的 `int id` 和偏移 8 的 `const er_shop_lineup_param_t *row`。

## v3 读取菜单排序

`uint32_t *get_menu_sorts(void)` 返回当前菜单的可写排序数组。游戏数据、菜单或排序布局不可用时返回 `NULL`。每次使用前重新获取。接口不提供数组长度，只使用已知索引。下面的函数接收已解析的 API 表和输出指针，在菜单可用时读取「全部物品」排序值。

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

`ER_MENU_SORT_ITEM_TYPE_ASCENDING` 表示按物品类型升序。写入示例见 [shop_hooks.c](../almighty_kale/src/shop_hooks.c)。完整声明见 [er_param_api.h](include/er_param/er_param_api.h) 和 [param.h](include/er_param/param.h)。维护接口时遵循[同步更新规则](../../../AGENTS.md)。
