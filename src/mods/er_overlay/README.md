# er_overlay and minimap

## Playing offline

Use an external DLL loader with the game in offline mode. Load `er_overlay.dll` first and `minimap.dll` second. Minimap also waits up to 30 seconds for a late provider. Leave both filenames unchanged. Disable the old EROverlay loader and its Minimap plugin to avoid competing hooks. The old ImGui plugin ABI and winhttp proxy are outside this port.

Keep `er_overlay.ini` and `minimap.ini` beside their respective DLLs. For Chinese comments, copy `minimap.zhCN.ini` to `minimap.ini`. Save as UTF-8 and restart the game. Rebuilding preserves existing output INIs.

- **M** cycles compact → large → hidden. With distinct toggle and cycle keys, toggle controls visibility and cycle changes the preset. Use `NONE` to turn a binding off. Modifier combinations such as `CTRL+M` require an exact match.
- **N** toggles graces and landmarks together. The two shortcuts can be assigned independently.
- The map follows fragments on the surface, underground and in the DLC. `full_map=true` changes the displayed terrain only. The mod reads the game's flags, PARAM tables, beacons, death record and markers without editing the save.
- `others=true` enables NPCs, stamps and mod points, including the optional MapForGoblins read-only map API v1. The game and the map mod still control eligibility. Numbered beacons use the saved slot number.
- Customize `[presets]` and `[preset.name]` in the INI. Percentage dimensions and margins use the shorter viewport side. Rotation forces a circular panel with a compass. Opacity applies once to the complete panel. Border opacity is independent.
- The panel hides on loading and logo screens and when the world map is open. Other game UI is composited over it. Set `[diagnostics] log_file` to a writable file to diagnose missing resources. Set `[common] console=true` in `er_overlay.ini` for startup messages.

Both DLLs remain mapped for the process lifetime to keep outstanding game callbacks valid. The optional `[input] unload` chord stops the worker, removes the active hooks and releases the renderer. Restart the game to reactivate it. The renderer uses GDI text and textured quads. It approximates the vanilla vector completion dot and does not execute arbitrary GFX vector paths or filters.

## Using the provider from a C mod

See the [full API guide (中文)](API.md) for the callback restrictions, resource lifetimes and examples. Follow the [API update rules](../../../AGENTS.md) when changing the interface.

Link the CMake interface target `er_overlay::headers`. Resolve the export from the already loaded provider on a worker thread. This minimal example draws a label above the UI.

```c
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <er_overlay/er_overlay_api.h>

static const er_overlay_api_t *overlay;
static uint64_t registration;

static void draw(void *user, float width, float height) {
    (void)user;
    (void)height;
    overlay->text(L"Ready", width * 0.5f, 40, 0, 0xffffffff);
}

bool start_overlay(void) {
    HMODULE core = GetModuleHandleW(L"er_overlay.dll");
    if (!core) return false;
    er_overlay_api_get_t get = (er_overlay_api_get_t)GetProcAddress(core, "er_overlay_api_get");
    overlay = get ? get() : NULL;
    if (!overlay || overlay->api_version < 1 || overlay->size < sizeof *overlay) return false;
    er_overlay_client client = {.size = sizeof client, .layer = ER_ABOVE_UI, .draw = draw};
    registration = overlay->subscribe(&client);
    return registration != 0;
}

void stop_overlay(void) {
    if (registration) overlay->unsubscribe(registration);
    registration = 0;
}
```

Call `unsubscribe` outside callbacks and outside DllMain before unloading client code. It waits for active dispatch to finish. The descriptor is copied, but the client owns its user pointer. Lower numeric priorities execute earlier. Set `size = sizeof(er_overlay_client)` before subscribing. All three callbacks (`game_update`, `worker_update`, `draw`) can overlap.

Minimap samples game state after the outer game dispatch joins, loads resources on the worker and draws from a snapshot. Only `game_update` may call `map_state`, `rows` and `flag`. Other callbacks can query cached `visible()`. File submission runs on the game thread and stops at file shutdown.

Only draw callbacks may create, use or retire GPU textures. Drop obsolete handles when `generation()` changes. A panel uses local pixel coordinates. Pair each successful `begin_panel` with `end_panel`. Use `0xAABBGGRR` colors. The renderer defers descriptor reuse until the corresponding GPU fence completes.

The file API accepts virtual game paths. Requests run through the game's asynchronous file manager and may select named DDS parts from a TPF. Treat returned bytes as borrowed until `release`. Serialize access to the same request. The provider reads game data only after verifying signatures and layout. An unavailable map binding leaves `layout()->mapMask` at zero.

## Offline checks

Configure with `-DBUILD_TESTING=ON`, build Release, then run `ctest --test-dir build -C Release --output-on-failure`. The renderer test uses D3D12 WARP and reads pixels from both layers. The scanner accepts local executable paths without running game code.

```powershell
$games = (Get-Item '.\versions\*\Game\eldenring.exe').FullName
& .\build\tests\Release\test_overlay_scan.exe @games
```

The scanner returns the number of rejected files. Of the 30 local samples, 21 from 1.05 through 1.17.2 passed. Nine from 1.02 through 1.04.1 were rejected at the scene begin callback. Offline tests do not establish in-game visual compatibility.

Optional tests take local unpacked resources. Run `test_minimap.exe` from the directory containing the default minimap INI with paths to a world map GFX and a common layout BND. `test_map_assets.exe` accepts a common atlas TPF, and `test_overlay_render.exe` accepts a DDS. No game files are distributed.
