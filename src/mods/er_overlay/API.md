# er_overlay 接口使用指南

`er_overlay.dll` 提供游戏 UI 上下两层的绘制回调、地图和 PARAM 读取、异步文件请求及按键查询。当前 C 接口为 **v1**。只画文字时，注册一个 `draw` 回调即可，无需 `er_param.dll`。

## 接入并显示文字

1. 使用 Windows x64 和 C11。仓库内在创建调用方目标后添加 `target_link_libraries(my_mod PRIVATE er_overlay::headers)`，将 `my_mod` 换成自己的目标名。外部项目把 `src/mods/er_overlay/include` 加入包含目录。无需链接提供方导入库。
2. 离线运行游戏，让加载器先加载 `er_overlay.dll`，再加载调用方。保留 DLL 文件名，配置文件 `er_overlay.ini` 放在提供方 DLL 旁。提供方不会主动查找或加载其他 mod。
3. 从 `DllMain` 外的初始化线程调用 `start_overlay()`。游戏开始绘制 UI 后，视口顶部中央应出现「Ready」。在卸载调用方前，从回调和 `DllMain` 之外调用 `stop_overlay()`。串行执行启动和停止。

```c
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include <er_overlay/er_overlay_api.h>

static const er_overlay_api_t *overlay;
static uint64_t token;

static void draw(void *user, float width, float height) {
    (void)user;
    (void)height;
    overlay->text(L"Ready", width * 0.5f, 40.0f, 0.0f, 0xffffffffu);
}

bool start_overlay(void) {
    if (token) return true;
    HMODULE module = GetModuleHandleW(L"er_overlay.dll");
    if (!module) return false;
    er_overlay_api_get_t get = (er_overlay_api_get_t)GetProcAddress(module, "er_overlay_api_get");
    const er_overlay_api_t *api = get ? get() : NULL;
    if (!api || api->api_version < 1 || api->size < sizeof *api) return false;
    overlay = api;
    er_overlay_client client = {.size = sizeof client, .layer = ER_ABOVE_UI, .draw = draw};
    token = overlay->subscribe(&client);
    return token != 0;
}

void stop_overlay(void) {
    if (token) overlay->unsubscribe(token);
    token = 0;
    overlay = NULL;
}
```

`er_overlay_api_get` 的类型是 `er_overlay_api_get_t`，无参数，返回提供方持有的 `const er_overlay_api_t *`。确认 `api_version >= 1` 且 `size >= sizeof(er_overlay_api_t)` 后再读函数指针。`GetModuleHandleW` 找不到模块时，可在工作线程限时重试。订阅成功仅表示注册已记录。若一直没有回调，打开 `er_overlay.ini` 的 `[common] console=true`，重启后检查是否出现 `UI_SCENE ready` 或扫描、挂钩错误。配置的卸载键会停止提供方，重新启用需重启游戏。

## 注册与线程

`uint64_t subscribe(const er_overlay_client *client)` 复制描述符，返回非零令牌。描述符为空、大小不匹配、三个回调都为空、图层无效或分配失败时返回 0。多个订阅分别保存令牌。

| 描述符字段 | 使用方式 |
| --- | --- |
| `size_t size` | 必填，设为 `sizeof(er_overlay_client)`。 |
| `er_layer layer` | `ER_BELOW_UI` 在原生 UI 下，`ER_ABOVE_UI` 在其上。只影响绘制。 |
| `int priority` | 小值先执行，相同值按注册顺序执行。两种更新回调各自按全局顺序执行，`draw` 按所在层的顺序。 |
| `void *user` | 原样传给回调，可为 `NULL`。提供方不复制指向的对象。订阅前完成初始化，退订返回后才可销毁。 |
| `void game_update(void *user, float delta_seconds)` | 可选。游戏调度线程完成最外层任务并等待并行队列后调用。参数为游戏步长（秒），可能为 0。即使地图不可见也会调用。重入、未确认完成的调度以及文件系统关闭后不会采样。 |
| `void worker_update(void *user)` | 可选。独立工作线程目标约 60 Hz，负责文件轮询、解压和资源解析。 |
| `void draw(void *user, float width, float height)` | 可选。渲染线程传入视口宽高，单位为像素。不能假定每次更新对应一次绘制。 |

三个回调可能同时执行。建议在 `game_update` 复制必要数据，用短锁交换快照。不要等待绘制线程或文件完成，也不要把 `viewModel` 或行指针传给其他回调。游戏调度入口验证失败时，可能只有后台和绘制回调可用。可在 `worker_update` 中检查布局大小和 `mapMask`。布局过小或 `mapMask` 为 0 时跳过地图功能。

| 调用位置 | 可用成员 |
| --- | --- |
| 回调和 `DllMain` 之外 | `subscribe`、`unsubscribe` |
| 仅 `game_update` | `map_state`、`flag`、`rows`，在其他位置调用返回 `false` |
| 任一回调 | `visible`、`layout`、`request`、`poll`、`release` |
| 仅 `draw` | `generation`、`dds`、`rgba`、`retire`、`quad`、`begin_panel`、`end_panel`、`key`、`text` |

`void unsubscribe(uint64_t token)` 等待当前回调分发结束，再移除指定订阅。找不到令牌时无操作。**禁止在回调中注册或退订**，包括 `rows` 的行回调。退订时也不要持有回调需要的锁，否则会死锁。退订不会替客户端释放文件或纹理。有持久资源时，先通知相应回调执行清理，确认完成后再退订。

## 读取游戏状态

要把开头的「Ready」改成当前地图 ID，可把下面两个函数放在 `start_overlay` 之前，保留原有描述符的 `size` 和 `layer`，改用 `.game_update = sample_id, .draw = draw_id`。这里用原子操作传递单个整数。结构体快照需要另行同步。

```c
static LONG map_id = -1;

void sample_id(void *user, float delta_seconds) {
    (void)user;
    (void)delta_seconds;
    ERMapState state;
    LONG id = overlay->visible() && overlay->map_state(&state, NULL) ? state.mapId : -1;
    InterlockedExchange(&map_id, id);
}

void draw_id(void *user, float width, float height) {
    (void)user;
    (void)height;
    LONG id = InterlockedCompareExchange(&map_id, 0, 0);
    if (id < 0 || !overlay->visible()) return;
    wchar_t label[32];
    swprintf(label, 32, L"Map %ld", id);
    overlay->text(label, width * 0.5f, 40, 0, 0xffffffffu);
}
```

- `bool visible(void)` 返回逻辑帧缓存的可见性。首次采样前、加载画面、启动标志、打开世界地图、文件系统关闭后或上下文读取失败时返回 `false`。提供方不会自动跳过绘制。要跟随游戏隐藏，主动在 `draw` 中判断。
- `const ERGameLayout *layout(void)` 返回借用的布局。读取其余成员前检查 `size >= sizeof(ERGameLayout)`。`mapMask` 为 0 时跳过地图功能，位 0、1、2 分别表示支持 M00（地表）、M01（地下）、M10（DLC）。`menuOwnerOffset`、`ownerViewOffset`、`menuInfoOffset`、`screenStateOffset` 是原生对象的字节偏移。`graceStride` 和 `graceNormalOffset` 是赐福记录步长和记录内标志偏移，单位为字节。`alternateIcons` 非零时支持备用图标字段。
- `bool map_state(ERMapState *state, float *camera)` 要求 `state` 非空。`camera` 可传 `NULL`，否则接收以弧度表示的相机偏航角，相机不可用时写 0。地图 ID 尚未初始化（`rawMapId == UINT32_MAX`）时也会返回 `false`。失败时丢弃两个输出，下一次更新再试。
- `bool flag(uint32_t id)` 只在事件标志可读且已设置时返回 `true`。未设置、读取失败、ID 为 0 或 `UINT32_MAX` 都返回 `false`。

| `ERMapState` 字段 | 含义 |
| --- | --- |
| `generation` | 视图、玩家、事件管理器或地图碎片表变化以及从不可见状态恢复时更新。即使重建后地址相同，也应丢弃旧地图缓存。与纹理代次无关。 |
| `rawMapId`、`mapId`、`underground` | 原始标识、世界地图 ID、地下标志。仓库的 minimap 将 `mapId == 0` 按地下标志分为地表和地下，将 `mapId == 10` 视为 DLC。 |
| `x`、`y`、`oriDeg` | 原生地图坐标和玩家朝向。坐标需要转换为屏幕像素，朝向单位是度。 |
| `activeMasks[3]` | M00、M01、M10 的已解锁碎片位图。碎片行 ID 除以 100 的商是层号 0、1、10，余数是位号，只使用 0 到 31。 |
| `deathValid`、`deathX`、`deathY`、`deathMapId` | 仅在 `deathValid` 为真时使用死亡位置及其地图 ID。 |
| `viewModel` | 借用的原生视图地址，只在采样它的本次 `game_update` 中使用。 |

### 按组遍历 PARAM

`bool rows(uint32_t group, er_row_fn fn, void *user)` 接收游戏仓库组索引，范围为 `0 <= group < layout()->repositoryGroups`。例如 88 是地图碎片组。`fn` 必填，`user` 可为空。行回调同步收到行 ID、借用的字节指针和可读字节数。检查长度后复制所需数据，行回调返回后指针失效。表缺失、为空、格式不支持或读取失败都可能返回 `false`，此时可能已收到部分行，不能发布这批结果。

下面的函数可与开头的示例放在同一源文件，在 `game_update` 中调用 `count_pieces(&count)`。只有整批读取成功时才使用输出。避免每帧遍历整表。

```c
static void count_row(void *user, uint32_t id, const uint8_t *row, size_t size) {
    (void)id;
    (void)row;
    if (size >= 8) ++*(uint32_t *)user;
}

bool count_pieces(uint32_t *out) {
    uint32_t count = 0;
    if (!out || !overlay->rows(88, count_row, &count)) return false;
    *out = count;
    return true;
}
```

## 异步读取游戏文件

1. 调用 `er_file *request(const wchar_t *path, bool decompress, const wchar_t *const *names, size_t count)`。传游戏虚拟路径，读取 DCX 并要求游戏解压时传 `true`。路径和名称会被复制。路径非空，最多 1024 个 UTF-16 码元。文件接口不可用、参数无效、资源不足或达到 128 个活动请求上限时返回 `NULL`。
2. 整个文件用 `names = NULL, count = 0`，只轮询分片 0。读取 TPF 中的 DDS 时传名称数组及数量，最多 4096 项，每个名称最多 4096 个 UTF-16 码元。名称必须与包内名称完全匹配，分片 `i` 对应 `names[i]`。单次请求的复制预算为 256 MiB。
3. 在后续回调中调用 `int poll(er_file *file, size_t part, er_bytes *out)`。`out` 必填。返回 0 时下次再试，禁止在回调内循环等待。返回 1 时 `out->data` 指向 `out->size` 字节。返回 -1 表示参数错误、读取失败或该分片不可用。按名称读取时，各分片可能有不同结果。
4. 所有分片使用完毕、失败或提前放弃时，调用一次 `void release(er_file *file)`。所有借用的字节随即失效。同一请求的轮询、数据使用和释放需串行执行，最简单的做法是全部交给同一个回调。

提供方在 `game_update` 分发后向游戏提交请求。停止或游戏文件系统关闭时，未提交请求会失败，后续 `request` 返回 `NULL`。已经提交的请求仍可能异步完成。

下面的函数在 `worker_update` 中逐次调用，返回 0 表示继续等待，1 表示已取得文件长度，-1 表示失败。得到最终结果后停止调用，否则会发起新请求。若提前退出，在同一回调中释放非空的 `pending` 并清零。

```c
static er_file *pending;

int read_map_size(size_t *out) {
    if (!pending) pending = overlay->request(L"menu:/02_120_worldmap.gfx", false, NULL, 0);
    if (!pending) return -1;
    er_bytes bytes;
    int status = overlay->poll(pending, 0, &bytes);
    if (!status) return 0;
    if (status == 1) *out = bytes.size;  // Caller supplies a valid output pointer.
    overlay->release(pending);
    pending = NULL;
    return status;
}
```

## 绘制、贴图和输入

以视口左上角为原点，向右和向下为正方向。所有颜色均用非预乘的 `0xAABBGGRR`，例如不透明红色为 `0xff0000ffu`。直接画在 `ER_BELOW_UI` 时先画的内容在前，`ER_ABOVE_UI` 和面板内部则是后画的内容在前。

| 调用 | 参数和结果 |
| --- | --- |
| `void text(const wchar_t *s, float center_x, float center_y, float size, uint32_t color)` | 按中心像素坐标绘制。`size` 是像素高度，0 使用配置字号。空串、超过 127 个 UTF-16 码元或完全透明时不绘制。 |
| `void quad(const er_quad *q, er_texture *texture)` | `texture` 传 `NULL` 画纯色。`x,y` 是起点，`ax,ay` 和 `bx,by` 是两条边向量。`u,v,du,dv` 是归一化纹理起点和跨度，整张图用 `0,0,1,1`。`color` 为着色值，白色保留原色。`radius` 和 `stroke` 是圆角半径和内描边像素宽度，描边为 0 时填充。`transform` 可传 `NULL`，或传 8 个 `float`，依次为 RGBA 乘数和归一化偏移，调用时复制。 |
| `bool begin_panel(er_box screen)` | `x,y,w,h,radius` 是屏幕左上角、宽高和圆角半径，单位为像素。宽高各为 1 到 16384，建议用整数。不可嵌套。仅成功时切换到面板局部坐标。 |
| `void end_panel(float opacity, uint32_t border, float thickness)` | 每次成功开始后在同一次 `draw` 中结束一次。整体不透明度限制为 0 到 1，边框使用独立透明度，厚度为 0 时无边框。 |
| `bool key(unsigned chord, bool pressed)` | 每帧查询。`true` 检测按下瞬间，`false` 检测按住。要求窗口有焦点，修饰键完全匹配。低 8 位为 VK，高一字节为 `MOD_*` 标志。`<er_overlay/keys.h>` 中的 `er_overlay_chord("CTRL+M")` 可解析组合键。无效名称、`"NONE"` 或长度达到 128 字节时返回 0，表示禁用。 |

将下面的函数放在 `draw` 之前，在 `draw` 内调用 `draw_badge()`。按 Ctrl+M 切换面板。若项目将 Windows CRT 的弃用警告视为错误，使用 `keys.h` 时可为示例编译单元定义 `_CRT_SECURE_NO_WARNINGS`，或直接用 `(MOD_CONTROL << 8) | 'M'` 代替解析函数并省去该头文件。

```c
#include <er_overlay/keys.h>

void draw_badge(void) {
    static bool show = true;
    if (overlay->key(er_overlay_chord("CTRL+M"), true)) show = !show;
    if (!show || !overlay->visible()) return;
    if (!overlay->begin_panel((er_box){20, 20, 160, 48, 8})) return;
    er_quad bg = {.ax = 160, .by = 48, .color = 0xff302010u};
    overlay->quad(&bg, NULL);
    overlay->text(L"Map", 80, 24, 20, 0xffffffffu);
    overlay->end_panel(0.9f, 0xffffffffu, 1);
}
```

### 管理纹理

- 每次 `draw` 先检查 `uint64_t generation(void)`。值发生变化时直接丢弃旧句柄，不再绘制或调用 `retire`，从源数据重建纹理。不要使用 `ERMapState.generation` 判断纹理是否有效。
- `er_texture *dds(er_bytes bytes)` 上传二维 DDS 的最高分辨率层。支持 DXT1、DXT3、DXT5，以及 DX10 头的 RGBA8、BC1、BC2、BC3、BC7（UNORM 或 sRGB）。不支持立方体或纹理数组。
- `er_texture *rgba(const void *pixels, unsigned w, unsigned h)` 读取连续排列的非预乘 RGBA8 像素，每行 `4 * w` 字节。两种上传的宽高各为 1 到 16384 像素。上传函数在返回前复制数据，失败返回 `NULL`。若输入来自 `poll`，上传返回后即可释放不再使用的文件请求。
- 成功创建的纹理可跨帧复用。最后一次绘制后，在当前代的 `draw` 内调用 `void retire(er_texture *texture)`，随即清空客户端句柄。提供方会等 GPU 使用结束后回收资源。

完整声明见 [er_overlay_api.h](include/er_overlay/er_overlay_api.h)。实际调用可参考 minimap 的[注册](../minimap/src/main.c)、[地图采样](../minimap/src/data.c)和[纹理管理](../minimap/src/resources.c)。维护接口时遵循[同步更新规则](../../../AGENTS.md)。
