# er_overlay API guide

`er_overlay.dll` lets mods draw above or below the game UI, read map and PARAM data, request files asynchronously, and query keyboard input. The current C API is **v1**. To display text, register a single `draw` callback. This works without `er_param.dll`.

## Display your first label

1. Target Windows x64 and C11. In this repository, add `target_link_libraries(my_mod PRIVATE er_overlay::headers)` after creating your target. Replace `my_mod` with your target name. For external projects, add `src/mods/er_overlay/include` to your include path. You do not need the provider's import library.
2. Run the game offline and configure your loader to load `er_overlay.dll` before your mod. Keep the DLL name unchanged and put `er_overlay.ini` next to the provider DLL. The provider does not search for or load other mods.
3. Call `start_overlay()` on an initialization thread outside `DllMain`. Once the game starts drawing its UI, you should see "Ready" at the top center of the viewport. Before unloading your mod, call `stop_overlay()` outside callbacks and `DllMain`. Serialize start and stop calls.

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

The `er_overlay_api_get` export has type `er_overlay_api_get_t`. It takes no arguments and returns a `const er_overlay_api_t *` owned by the provider. Check both `api_version >= 1` and `size >= sizeof(er_overlay_api_t)` before reading any function pointers. If `GetModuleHandleW` cannot find the module, retry on a worker thread with a timeout.

A successful subscription means only that the provider recorded the registration. If callbacks never run, set `console=true` in the `[common]` section of `er_overlay.ini`, restart the game, and check the console for `UI_SCENE ready` or errors during scanning or hook installation. The configured unload key stops the provider. Restart the game to enable it again.

## Subscriptions and threads

`uint64_t subscribe(const er_overlay_client *client)` copies the descriptor and returns a nonzero token. It returns 0 for a null descriptor, a size mismatch, three null callbacks, an invalid layer, or an allocation failure. Keep a separate token for each subscription.

| Descriptor field | Usage |
| --- | --- |
| `size_t size` | Required. Set to `sizeof(er_overlay_client)`. |
| `er_layer layer` | `ER_BELOW_UI` draws beneath the native UI and `ER_ABOVE_UI` draws above it. Only drawing depends on the layer. |
| `int priority` | Lower values run first. Ties follow registration order. Each update callback type runs in global priority order. The provider orders `draw` callbacks separately within each layer. |
| `void *user` | Passed unchanged to callbacks. May be `NULL`. The provider does not copy the object it points to. Initialize it before subscribing and keep it alive until `unsubscribe` returns. |
| `void game_update(void *user, float delta_seconds)` | Optional. Runs on the game scheduler thread after the outermost dispatch finishes and the scheduler waits for the parallel queues. The game step is in seconds and may be zero. Runs even when the map is hidden. The provider skips sampling on reentry, when it cannot verify completion, or after file system shutdown. |
| `void worker_update(void *user)` | Optional. Runs on a dedicated worker at a target rate of about 60 Hz. Use it for file polling, decompression, and resource parsing. |
| `void draw(void *user, float width, float height)` | Optional. Runs on the render thread with viewport dimensions in pixels. Updates and draws need not occur in pairs. |

All three callbacks can run concurrently. Copy the data you need in `game_update` and hold a lock only long enough to swap snapshots. Never wait for rendering or file completion there. Keep `viewModel` and row pointers local to the callback that obtained them. If the provider cannot verify the game scheduler entry point, only worker and draw callbacks may be available. Check the layout size and `mapMask` in `worker_update`. Skip map features if the layout is too small or `mapMask` is zero.

| Calling context | Available members |
| --- | --- |
| Outside callbacks and `DllMain` | `subscribe`, `unsubscribe` |
| `game_update` only | `map_state`, `flag`, `rows`. These return `false` in other contexts. |
| Any callback | `visible`, `layout`, `request`, `poll`, `release` |
| `draw` only | `generation`, `dds`, `rgba`, `retire`, `quad`, `begin_panel`, `end_panel`, `key`, `text` |

`void unsubscribe(uint64_t token)` waits for active callback dispatch to finish and then removes the subscription. An unknown token has no effect. **Never subscribe or unsubscribe from a callback**, including a row callback passed to `rows`. To avoid deadlock, release any locks the callbacks need before unsubscribing. Clients remain responsible for files and textures. Ask the appropriate callbacks to clean up persistent resources and confirm completion before unsubscribing.

## Read game state

To replace "Ready" with the current map ID, put these two functions before `start_overlay`. Keep `size` and `layer` in the descriptor and use `.game_update = sample_id, .draw = draw_id` for the callbacks. This example uses atomic operations to share a single integer. Synchronize larger snapshots separately.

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

- `bool visible(void)` returns the visibility cached at the game tick. It returns `false` before the first sample, during loading or startup logos, while the world map is open, after file system shutdown, or if the context is unreadable. The provider still dispatches drawing. Check visibility in `draw` if you want the overlay to hide with the game UI.
- `const ERGameLayout *layout(void)` returns a borrowed layout. Check `size >= sizeof(ERGameLayout)` before reading other fields. Skip map features if `mapMask` is zero. Bits 0, 1, and 2 indicate support for M00 (surface), M01 (underground), and M10 (DLC), respectively. `menuOwnerOffset`, `ownerViewOffset`, `menuInfoOffset`, and `screenStateOffset` are byte offsets in native objects. `graceStride` is the size of each Site of Grace record in bytes and `graceNormalOffset` is the byte offset of the normal variant flag within that record. A nonzero `alternateIcons` indicates support for alternate icon fields.
- `bool map_state(ERMapState *state, float *camera)` requires a non-null `state`. Pass `NULL` for `camera` or supply a pointer to receive camera yaw in radians. An unavailable camera yields 0. An uninitialized map ID (`rawMapId == UINT32_MAX`) causes the call to return `false`. On any failure, discard both outputs and retry on the next update.
- `bool flag(uint32_t id)` returns `true` only for a readable event flag that is set. It returns `false` for an unset flag, a read failure, or an ID of 0 or `UINT32_MAX`.

| `ERMapState` field | Meaning |
| --- | --- |
| `generation` | Changes when the view, player, event manager, or map piece table changes, or when visibility returns. Invalidate old map caches even if the game reuses an address. Texture generation is independent. |
| `rawMapId`, `mapId`, `underground` | Native identifier, world map ID, and underground flag. For `mapId == 0`, minimap uses the flag to distinguish the surface from the underground. It treats `mapId == 10` as DLC. |
| `x`, `y`, `oriDeg` | Native map coordinates and player heading in degrees. Convert the coordinates to screen pixels before drawing. |
| `activeMasks[3]` | Bitmasks of unlocked map pieces for M00, M01, and M10, in that order. Divide the piece row ID by 100. The quotient gives the layer (0, 1, or 10) and the remainder gives the bit index. Use only indices 0 through 31. |
| `deathValid`, `deathX`, `deathY`, `deathMapId` | Use the death location and its map ID only when `deathValid` is true. |
| `viewModel` | Borrowed native view address. Use it only within the `game_update` call that sampled it. |

### Iterate over a PARAM group

`bool rows(uint32_t group, er_row_fn fn, void *user)` takes a game repository group index in the range `0 <= group < layout()->repositoryGroups`. Group 88 contains map pieces. Supply a non-null `fn`. The `user` pointer may be null. The row callback runs synchronously and receives the row ID, a borrowed byte pointer, and the readable byte count. Check the length and copy what you need before the callback returns and the pointer expires. Missing, empty, unsupported, or unreadable tables can cause `rows` to return `false` even after delivering some rows. Discard the entire batch on failure.

Add these functions to the source file from the first example and call `count_pieces(&count)` in `game_update`. Use the output only if the entire read succeeds. Avoid scanning the full table every frame.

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

## Read game files asynchronously

1. Call `er_file *request(const wchar_t *path, bool decompress, const wchar_t *const *names, size_t count)` with a virtual game path. Pass `true` to have the game decompress a DCX file. The provider copies the path and names. Supply a nonempty path of at most 1024 UTF-16 code units. The call returns `NULL` if the file API is unavailable, the arguments are invalid, resources are insufficient, or 128 requests are already active.
2. For a whole file, pass `names = NULL, count = 0` and poll only part 0. For DDS entries in a TPF, pass an array of up to 4096 names and its count. Each name must match the archive entry exactly and fit in 4096 UTF-16 code units. Part `i` corresponds to `names[i]`. Each request can copy up to 256 MiB.
3. In a later callback, call `int poll(er_file *file, size_t part, er_bytes *out)` with a non-null `out`. On 0, retry in a later callback. Never spin inside a callback. On 1, `out->data` points to `out->size` bytes. A result of -1 indicates invalid arguments, a failed read, or an unavailable part. Named parts can have different results.
4. Call `void release(er_file *file)` exactly once when you finish using all parts, encounter a failure, or abandon the request. All borrowed bytes become invalid immediately. Serialize polling, data access, and release for each request. The simplest approach is to handle all three in the same callback.

The provider submits requests to the game after dispatching `game_update`. When the provider stops or the game file system shuts down, unsubmitted requests fail and new `request` calls return `NULL`. Requests already submitted may still complete asynchronously.

Call this helper once per `worker_update` until it returns 1 (file size available) or -1 (failure). A return value of 0 means the request is pending. Calling again after a final result starts a new request. To stop early, release any non-null `pending` in the same callback and set it to `NULL`.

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

## Drawing, textures, and input

The viewport origin is at the top left. Positive x points right and positive y points down. Colors use straight-alpha `0xAABBGGRR`. For example, opaque red is `0xff0000ffu`. When drawing directly in `ER_BELOW_UI`, earlier draws appear in front. In `ER_ABOVE_UI` and inside panels, later draws appear in front.

| Call | Parameters and behavior |
| --- | --- |
| `void text(const wchar_t *s, float center_x, float center_y, float size, uint32_t color)` | Centers text at the given pixel coordinates. `size` is the height in pixels. Use 0 for the configured font size. Empty strings, strings longer than 127 UTF-16 code units, and fully transparent text produce no output. |
| `void quad(const er_quad *q, er_texture *texture)` | Pass `NULL` for `texture` to draw a solid color. `x,y` is the origin and `ax,ay` and `bx,by` are edge vectors. `u,v,du,dv` specify the normalized texture origin and spans. Use `0,0,1,1` for the entire texture. `color` tints the texture. White preserves its colors. `radius` and `stroke` give the corner radius and inner stroke width in pixels. A zero stroke fills the quad. Pass `NULL` for `transform` or supply eight `float` values, four RGBA multipliers followed by four normalized offsets. The call copies these values. |
| `bool begin_panel(er_box screen)` | `x,y,w,h,radius` give the top-left screen position, dimensions, and corner radius in pixels. Each dimension must be between 1 and 16384. Prefer whole pixels. Panels cannot nest. Switch to panel-local coordinates only on success. |
| `void end_panel(float opacity, uint32_t border, float thickness)` | Call once per successful `begin_panel` in the same `draw` callback. Overall opacity is clamped to 0 through 1. The border has independent alpha. A thickness of 0 pixels disables it. |
| `bool key(unsigned chord, bool pressed)` | Query every frame. Pass `true` for the initial press or `false` for the held state. The window must have focus and the modifiers must match exactly. The low byte holds the VK code and the next byte holds `MOD_*` flags. Parse bindings with `er_overlay_chord("CTRL+M")` from `<er_overlay/keys.h>`. An invalid name, `"NONE"`, or a string of 128 bytes or more yields 0, disabling the binding. |

Place this function before `draw` and call `draw_badge()` inside `draw`. Press Ctrl+M to toggle the panel. If your project treats Windows CRT deprecation warnings as errors, define `_CRT_SECURE_NO_WARNINGS` for the example translation unit when using `keys.h`. Alternatively, omit the header and use `(MOD_CONTROL << 8) | 'M'` in place of the parser call.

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

### Manage textures

- Check `uint64_t generation(void)` at the start of every `draw`. When it changes, discard old handles without drawing or calling `retire` on them. Recreate textures from the source data. `ERMapState.generation` tracks map state independently.
- `er_texture *dds(er_bytes bytes)` uploads the highest-resolution mip of a 2D DDS. It supports DXT1, DXT3, DXT5, and DX10 headers for RGBA8, BC1, BC2, BC3, and BC7 (UNORM or sRGB). Cube maps and texture arrays are unsupported.
- `er_texture *rgba(const void *pixels, unsigned w, unsigned h)` reads tightly packed straight-alpha RGBA8 pixels with `4 * w` bytes per row. Both upload functions accept dimensions from 1 to 16384 pixels per axis, copy the input before returning, and return `NULL` on failure. If the input came from `poll`, you can release the file request after upload returns once you no longer need its bytes.
- Reuse textures across frames. After the last draw, call `void retire(er_texture *texture)` inside `draw` while the generation is still current and clear the client handle immediately. The provider reclaims the resource once the GPU finishes using it.

See [er_overlay_api.h](include/er_overlay/er_overlay_api.h) for full declarations. For working examples, see minimap's [registration](../minimap/src/main.c), [map sampling](../minimap/src/data.c), and [texture management](../minimap/src/resources.c). Follow the [API update rules](../../../AGENTS.md) when changing the interface.
