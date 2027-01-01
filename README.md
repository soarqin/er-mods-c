# er-mods-c

A collection of quality-of-life mods for the PC (Steam) version of *ELDEN RING*, written in C.
`er_param`, `almighty_kale` and `itemlot_rate` target Steam patches starting at 1.02. They use signature scanning without checking the game version.
`nightreign_graces` uses signature scanning. See the [tested Steam patches](#nightreign_graces).
`er_overlay` and `minimap` use the native UI scene on [supported builds](#er_overlay-and-minimap).
For the remaining mods: support all game patches.

Each mod is built as a standalone DLL. Load the DLLs into the game with your preferred DLL loader/injector.

> These mods are intended for offline / single-player use only (the game must be launched without Easy Anti-Cheat). Use at your own risk.

## Mods

Mods with configurable options read their `<mod_name>.ini` from the same directory as the DLL. Load `er_param.dll` before `almighty_kale.dll` or `itemlot_rate.dll`.

### almighty_kale

Makes Merchant Kalé glorious: talk to Kalé to freely buy and sell almost every item in the game — weapons, armor, talismans, sorceries, incantations, ashes of war, and goods. This is a 1:1 C port of the [Glorious Merchant](https://github.com/ThomasJClark/elden-ring-glorious-merchant) mod.

Items from *Shadow of the Erdtree* and the *Tarnished Pack* are sorted into the DLC shops, and are only offered when the corresponding DLC is installed (detected via Steam). Kalé hides empty shop categories and omits the DLC menu when no DLC items are available.

Options (`almighty_kale.ini`):

| Option | Default | Description |
| --- | --- | --- |
| `auto_upgrade_weapons` | `true` | Weapons sold by the shop come upgraded to the highest upgrade level the current character has ever achieved. Set to `false` to sell all weapons at +0. |

### autoloot

Automatically picks up items and lost runes lying on the ground — no need to press the interact button.

### er_overlay and minimap

Load `er_overlay.dll` and `minimap.dll` through your existing mod loader. Keep each INI beside its DLL. The provider exports a [versioned C interface](src/mods/er_overlay/include/er_overlay/er_overlay_api.h). It never searches a plugin directory or loads other mods. Minimap registers through that interface. It only needs `er_param` headers at build time.

**M** cycles through compact, large and hidden. **N** toggles graces and landmarks. Set `full_map` in [minimap.ini](src/mods/minimap/minimap.ini) to reveal terrain locally. Marker visibility still follows game progress. See the [installation notes](src/mods/er_overlay/README.md) for controls, presets, compatibility and testing.

For mod authors, the [er_overlay API guide (中文)](src/mods/er_overlay/API.md) covers registration, callbacks, map data, files, drawing and input.

Offline checks of UI_SCENE, file and map signatures passed on 21 supplied builds from 1.05 to 1.17.2. The 1.02 through 1.04.1 samples lack the required scene callback. The checks do not launch the game.

### er_param

Core infrastructure DLL: reads the game's param files and exposes them to other mods (`almighty_kale`, `itemlot_rate`). It also includes a small tweak of its own.

The [er_param API guide (中文)](src/mods/er_param/API.md) covers loading notifications, table access and versioned game accessors. Changes to either provider must follow the [API update rules](AGENTS.md).

Offline checks passed on all [30 Steam patches listed below](#nightreign_graces), from 1.02 through 1.17.2. They cover the provider and shop signatures, menu sort layout and item lot accessors. These checks do not exercise gameplay. Later patches are unverified.

Options (`er_param.ini`):

| Option | Default | Description |
| --- | --- | --- |
| `world_map_cursor_speed` | `1.0` | Movement speed multiplier for the world map cursor. Clamped between 0.5 and 10. `1` = game default. |

### itemlot_rate

Improves item drop rates: makes selected equipment always drop from enemies, and lets you change the drop quantity of specific items.

Options (`itemlot_rate.ini`):

| Option | Default | Description |
| --- | --- | --- |
| `include_weapons` | `true` | All weapons drop at 100% rate. |
| `include_arrows` | `false` | Arrows and other ammunition drop at 100% rate. |
| `include_armors` | `true` | All armor pieces drop at 100% rate. |
| `include_goods` | *(empty)* | Comma-separated list of item IDs; these goods always drop, e.g. `include_goods=15080,15140`. |

The `[alter_count]` section changes the drop quantity of specific items:

```ini
[alter_count]
; Format: item_id = type, count
15080=drop,10
20811=loot,10
```

- `type` — where the entry applies:
  - `drop` — items dropped by enemies
  - `loot` — items picked up from shiny points on the ground
  - `all` — both of the above
- `count` — the quantity granted per drop.

`itemlot_rate.zhCN.ini` is a Simplified-Chinese-commented copy of the same file kept for reference; the mod only reads `itemlot_rate.ini`.

### nightreign_graces

The DLL locates game functions and the local player offset by scanning for instruction patterns at startup. It skips version checks. If a required signature is missing or ambiguous, the mod stays inactive. If only the recovery functions are unavailable, automatic recovery is disabled. With manual discovery, standing rest still works when proximity detection is unavailable.

Signature checks passed on the 30 Steam patches below. Gameplay was tested on 1.17.2. Compatibility with later patches is unverified.

- 1.02, 1.02.1–1.02.3, 1.03, 1.03.1–1.03.2, 1.04, 1.04.1
- 1.05, 1.06, 1.07, 1.08, 1.08.1, 1.09, 1.09.1, 1.10, 1.10.1
- 1.12, 1.12.3, 1.13, 1.13.2, 1.14, 1.15, 1.16, 1.16.1, 1.16.2, 1.17, 1.17.1, 1.17.2

Load the DLL at game startup so it can bind the standing pose when the game loads the player animations.

By default, you discover a Site of Grace when you come within 5 m. Set `auto_ignite=0` to require the usual touch prompt. One interaction discovers the grace instantly and skips the touching animation. Interact again to rest.

You stay standing in the grace menu, including at Roundtable Hold. Resting still triggers the usual fade, recovery, and area reset. Talking to Melina switches you to the seated pose while she is present so her dialogue and level-up animations play normally.

Edit `[nightreign_graces]` in `nightreign_graces.ini` next to the DLL and restart the game to apply changes.

| Setting | Default | Effect |
| --- | --- | --- |
| `auto_ignite` | `1` | Discover graces automatically. Set to `0` for manual discovery. |
| `ignite_distance` | `5` | Automatic discovery range in meters. Manual interaction keeps its normal range. |
| `auto_recover` | `0` | Set to `1` to restore character status, spell charges, and flasks near discovered graces. Enemies keep their current state. |
| `recover_distance` | `5` | Enter this range in meters to trigger automatic recovery. |
| `recover_reset_distance` | `7` | Move this far away in meters before the same grace can restore you again. |

Distances accept decimals from 0.01 to 1000 m. Missing or invalid settings use their defaults. If the reset distance is at or below the recovery distance, the mod uses the recovery distance plus 2 m.

### no_dup_loot

Prevents enemies from dropping equipment and items you already own, so repeat runs don't clutter the ground with duplicates.

### remove_ca_vig

Disables the chromatic aberration and vignette post-processing effects.

### remove_menu_input_delay

Removes the extra input delay before confirm inputs register in conversation menus and yes/no dialogs, introduced by patch 1.12 — restoring the pre-1.12 responsiveness.

### reset_achievements_on_new_game

Automatically resets all Steam achievements and stats when you start a new game, so achievements can be earned again from scratch on a fresh playthrough.

## Loading with Mod Engine 3

The DLLs can also be loaded with [Mod Engine 3](https://github.com/soulsmods/ModEngine3). Create a `.me3` profile next to the DLLs, listing every mod you want to load:

```toml
profileVersion = 'v1'

[[supports]]
game = 'elden-ring'

[[natives]]
path = 'er_param.dll'

[[natives]]
path = 'almighty_kale.dll'
```

Then launch the game through the ME3 launcher with that profile.

## Building

Prerequisites:

- Windows
- [CMake](https://cmake.org) 3.15 or later
- Visual Studio 2022 with the "Desktop development with C++" workload (MSVC)
- [NASM](https://www.nasm.us) available on `PATH` (required by `autoloot`)

```bat
cmake -S . -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
```

Each mod is output as its own DLL under `build\bin\dll\`, e.g. `almighty_kale.dll`, `er_param.dll`. For a debug build, use `--config Debug`. Overlay shaders use `fxc.exe` from the Windows SDK at build time. Set `OVERLAY_FXC` if the SDK tools are installed in a custom directory.

With `-DBUILD_TESTING=ON`, both tests below accept paths to local game executables without starting the game. The param test checks the provider and its two dependants. The grace test checks the four combinations of automatic discovery and recovery. This PowerShell example assumes one folder per patch.

```powershell
$games = (Get-Item '.\versions\*\Game\eldenring.exe').FullName
& .\build\tests\Release\test_er_param.exe @games
& .\build\tests\Release\test_nightreign_graces.exe @games
```

## Credits

- [EROverlay](https://github.com/soarqin/EROverlay) by Soar Qin (MIT) provided the UI scene contracts, map resource formats, settings and minimap behavior. [stb_image](src/mods/minimap/src/stb_image.h) supplies the C zlib decoder for optional MapForGoblins icons.

- [ThomasJClark](https://github.com/ThomasJClark) — [Glorious Merchant](https://github.com/ThomasJClark/elden-ring-glorious-merchant) (MIT), which `almighty_kale` is a 1:1 C port of.
- [tremwil](https://github.com/tremwil) — for the suggestion and help with the assembly hook wrapper used by `autoloot`.
- Third-party libraries vendored under [`deps/`](deps/):
  - [inih](https://github.com/benhoyt/inih) — INI file parser by Ben Hoyt (New BSD license)
  - [klib](https://github.com/attractivechaos/klib) — `khash` hash map by Attractive Chaos (MIT license)
  - [MinHook](https://github.com/TsudaKageyu/minhook) — x64/x86 API hooking library by Tsuda Kageyu (BSD 2-clause license)
- Parameter structure definitions are generated from the community-maintained [Paramdex](https://github.com/soulsmods/Paramdex) dataset.

## License

This project is licensed under the [MIT License](LICENSE) — Copyright (c) 2024 Soar Qin.

Vendored third-party libraries keep their own licenses (see `deps/*/LICENSE.txt`).
