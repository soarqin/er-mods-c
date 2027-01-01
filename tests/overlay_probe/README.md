# Offline in-game probe for er_overlay

Use this tool to check the findings in the [game tick study](../../docs/er_overlay_update_research.md). It supports only the Steam 1.17.2 executable used in that study. Before recording events, it checks the file's SHA-256 hash, the game bindings, and the entry point bytes in memory. The default build omits this DLL. Run the probe offline on its own, with `er_overlay.dll`, minimap, and all other mods disabled.

## Build and run

Run these commands from the repository root. Set `$me3` to the path of your local ME3 executable for the launch command below.

```powershell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release --target overlay_probe
```

Exit the game first. This example copies the current Steam user's `ER0000.sl2`. If `ER0000.ovp` or its backup already exists, choose a new test filename and update the launch arguments to match. Before each launch, check that ME3 has no other profiles enabled.

```powershell
$ErrorActionPreference = 'Stop'
if (Get-Process eldenring -ErrorAction SilentlyContinue) { throw 'Exit the game first' }
$account = 76561197960265728L + [long](Get-ItemProperty 'HKCU:\Software\Valve\Steam\ActiveProcess').ActiveUser
$folder = "$env:APPDATA\EldenRing\$account"
$original = "$folder\ER0000.sl2"
$copy = "$folder\ER0000.ovp"
if ((Test-Path $copy) -or (Test-Path "$copy.bak")) { throw 'Test save already exists' }
$hash = (Get-FileHash $original).Hash
[IO.File]::Copy($original, $copy, $false)
if ((Get-FileHash $copy).Hash -ne $hash) { throw 'Save copy mismatch' }
$probe = (Resolve-Path build/tests/Release/overlay_probe.dll).Path
& $me3 launch --game eldenring --online=false --no-mem-patch=true --savefile ER0000.ovp --native $probe
```

Before loading a character, check the ME3 log for `start_online: false`, `savefile: Some("ER0000.ovp")`, and confirmation that the game opened the copy. ME3's default memory patch conflicts with the probe's heap destruction hook, so disable it for this launch only. After exiting, verify that `(Get-FileHash $original).Hash -eq $hash` returns true. Keep the original save.

## Collect samples

1. Stay on the title screen for a few seconds, then load a save. Keep the map overlay visible for at least 10 seconds in game. The probe runs minimap's existing map collection code but skips resource decompression, third-party markers, and drawing. While the map is visible, it requests four batches of eight game assets at two-second intervals. It abandons half the requests in each batch immediately after submission.
2. Press F6 to mark each manual action and record which action each mark represents. Test opening and closing the map, fast travel, death and respawn, returning to the title screen, reloading, and changing characters. Also test window dragging, different frame rates, and pausing in menus. Hold each key for about 0.2 seconds.
3. Press F8 to stop file requests while continuing frame sampling and teardown monitoring. To test shutdown with requests outstanding, start shutting down after the first batch begins. Run a separate session to complete all requests. Exit normally through the game menu so the probe can record teardown.

## Read the report

The probe writes `probe-<pid>.bin` next to the DLL. The file is about 64 MiB with 64-byte records. You can read it while the game is running. The probe refuses to overwrite an existing file for the same process ID and stops appending when the file fills up. Share only summaries because the trace contains process memory addresses.

```powershell
$trace = Get-ChildItem (Split-Path $probe) -Filter 'probe-*.bin' | Sort-Object CreationTime | Select-Object -Last 1
python tests/overlay_probe/report.py $trace.FullName
# Run the integrity check after a normal exit.
python tests/overlay_probe/report.py $trace.FullName --final
```

- `enter / join / exit / sample` correspond to scheduler entry, completion of the wait, scheduler return, and sampling. `join` checks for state 4 and phase -1. During installation the probe can observe a wait callback before it records the first scheduler entry. The report counts this separately as `during_install`.
- `valid_us`, `steady_us`, and `collect_us` measure valid sampling, cache reuse, and PARAM refresh time in microseconds, respectively. `to_scene_ms` measures the interval from recording a sample to the next scene submission that observes it. GPU display latency falls outside this measurement. `interval_ms` includes loading and window stalls.
- `lifecycle` records elapsed seconds, the release path, entry or exit, thread, and current dispatch number. `transitions` records elapsed seconds, dispatch number, validity, and map generation. Match visibility changes to the actions you recorded. A transition alone cannot identify death or fast travel.
- `--final` checks for unmatched dispatches and requests, overlapping samples, submission and completion order, and the presence of key events. Exit code 0 means the recorded events passed those checks. Review scenario coverage, game threads, and timings manually.
