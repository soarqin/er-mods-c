# Sampling game state on the game tick in er_overlay

**The best time to take a read-only snapshot is after the game finishes the current batch of tasks and the scheduler returns.** The new version splits `update` into `game_update` on the game thread and `worker_update` on a worker thread. Minimap collects markers on the game thread and parses and decompresses resources on the worker.

The static analysis used commit `52340da` and a local Windows x64 Steam executable. Offline checks used IDA, the PE exception directory, disassembly, and the repository's [overlay_scan](../src/mods/er_overlay/src/scan.c). The installed file matched the 1.17.2 sample's SHA-256 hash, `f9118fea2cfd8fa3901e8060bfadb1552cb2471771ded8a5b662c4e298ffb328`. All addresses below are hexadecimal RVAs. The main discussion uses 1.17.2. Function roles are inferred from call relationships. Section 6 covers subsequent in-game tests.

## 1. Where the scheduler waits

1. On the `WinMain` path, `C91A90` has two loops that call `DED8D0` and `DED4B0` respectively. Both reach `EB56E0`. The window message handler at `E93160` also takes the `DEC990 → EB56E0` path on message `0x113` (`WM_TIMER`). Counting only outer function calls would include these special updates.
2. The call chain continues through `EB56E0 → 26593A0 → 2659310`. At `2659310`, the scheduler checks the reentry flag at `+0x38`, runs the pre-dispatch queue, and reads the float at frame parameter offset `+8`. It sets the flag and calls vtable slot `+0x28` on the object at `+0x40`. On return, it clears the flag and processes the post-dispatch queue. Reentry or a null executor can cause it to skip dispatch.
3. The construction path at `EB4ED0`, the vtable `329EDB0` written by `2690CD0`, and the executor pointer passed by `2659580` identify `2690580` as the virtual call target. It schedules work queues, runs some tasks on the calling thread, and finally calls `26A44B0` at `26908C5`.
4. `26A44B0` checks the busy flag at `+0x32` in each queue. While work remains, it repeats the checks and the calling thread can still pick up and execute its own pending tasks. Worker function `26DA1A0` clears the flag when it finishes. The wait covers the queues in this dispatch only. External mods, independent file threads, and the GPU can still be active.
5. Task executor `26D9530` calls `26D8C10` to advance the phase. `26D89A0` builds two sets of participant bitmaps. `26D8B60` and `26D8AE0` clear the corresponding bits. The phase logic checks `+0x20` and `+0x24`. At the end of the phase table it sets `+0x1C` to 4 and `+0x18` to -1. After the wait returns, `26908CF` checks for state 4 and resets it. **The original function checks completion internally. By the time it returns, the state may already be 0.**

### Task order

`EB5E10` reads the task descriptors and phase table in separate loops. In 1.17.2 the descriptor table starts at `2C06FD0` with 32-byte entries. The phase table at `2C084F0` has 137 rows of six 32-bit slots each. Row numbers below start at 0. Adjacent rows can reference the same task, so the row count cannot predict the callback count.

| Rows | Tasks | Implications for sampling |
| --- | --- | --- |
| 0, 2, 4 | `FrameBegin`, `SystemStep`, `GameFlowStep` | The menu and camera have yet to update for this tick. |
| 102, 103 | `MenuMan` (ID 126), character readback, and `HavokAi_World` | Tasks run in parallel. The camera update has yet to start when the menu callback finishes. |
| 104 | `CameraStep` (ID 106) and AI tasks | Other participants are still active in this row. |
| 107–109, 114 | In-game menu, title menu, common menu, and `GameFlowStep_Post` | These identify UI phases while the dispatch is still in progress. |
| 125–130 | `DrawStep` through `Draw_Post` | Render submission and execution do not establish that the game tick is complete. |
| 132, 133, 134, 136 | `FileStep`, `Flip`, `DelayDeleteStep`, `FrameEnd` | Deferred deletion can invalidate earlier pointers. Reacquire root pointers after completion. |

**Recommended instrumentation.** Record entry, exit, and nesting depth around `2659310`. Confirm the actual dispatch for this tick at `2690580` and observe completion before the reset. Assign one sequence number per completed outermost dispatch and publish it after `2659310` finishes its post-dispatch work. The return from `EB56E0`, a thread ID, a fixed 16 ms interval, or a render sequence number alone cannot establish that a game update occurred. Results from this sampling point usually appear on the next draw. Measure the delay in game.

## 2. Risks in the existing reads

The shared lock in [provider.c](../src/mods/er_overlay/src/provider.c) protects the subscription list. The game's deallocation paths do not acquire it. In [read.h](../src/mods/er_overlay/include/er_overlay/detail/read.h), `ReadProcessMemory` can verify that a copy completed, but cannot tell whether the original object still occupies that address.

| Object | Evidence from 1.17.2 | Implications for callers |
| --- | --- | --- |
| World map view | `7663A0` registers `767CB0` with `MenuMan`. `767CB0 → 7EFB80 → 888D10` updates the map data. `AF5260 → 7672D0 → 7EEAC0` releases the view. `7EEB49` calls the allocator to free it, then `7EEB51` clears `owner + 0x250`. | The slot briefly holds a freed address. An unchanged menu cannot guarantee a valid view. |
| Menu manager | `CSSystemStep::STEP_Finish_forGameFlow` corresponds to `DF1D10`. `DF1F08` calls the destructor, `DF1F14` frees the object, and `DF1F18` clears the global slot. | `visible()` also tracks this pointer. At the time of the study, [draw_map](../src/mods/minimap/src/render.c) still read it directly. It now queries only the cache. |
| Player data and event flags | In `255D80`, `255DC4` frees the object and `255DD2` clears the slot. The corresponding event manager sites are `679B57` and `679B60`. | The game may replace the manager or its internal storage. Keeping flag storage addresses across frames can expose stale data. |
| PARAM and markers | [rows](../src/mods/er_overlay/src/state.c) copies data and checks the table header and address. It can still fail after delivering some rows. [collect](../src/mods/minimap/src/data.c) originally ignored the return values of three `rows` calls. It now discards failed batches. | Discard the entire batch on failure or explicitly fall back to reduced functionality. Root pointer comparisons miss reconstruction at the same address and in-place edits. |

An earlier offline experiment used the repository's `flag(5001)` while another thread replaced the flag block, decommitted the old page, and recommitted it at the same address. The read returned 0 while the page was unreadable. After address reuse, it returned 1 even though the corresponding bit in the new block was 0. It returned 0 again when the cache expired after about 200 ms. The experiment demonstrated an incorrect read without reproducing a game crash.

## 3. The file API has its own lifetime

- `CSFileStep::STEP_Init` (`1F8310`) constructs `CSFileRepository` and stores it at `+0xD0` in the step object. `1F5E20 → 2656C40 → 26F3CC0 → 26ED110` creates `RSLoadManager` with its global slot at `48641C0`.
- `26F0290` checks `manager + 0xE38` on entry. `1A2720` manages request IDs in a critical section. `26EFA50` and `26F0470` use the same spinlock at `manager + 0x10` to insert into and detach the pending list, respectively. `26F5A10` has separate queue synchronization. These internal locks leave the overlay's initial pointer read from the global slot unprotected.
- At `1F8284`, `CSFileStep::STEP_Finish` (`1F8170`) calls destructor `1F5FD0` through vtable slot `+8` of the object at `+0xD0`. The path continues through `26ED5A0 → 26F41C0 → 26ED060 → 26F0220`. Shutdown flushes first, sets the termination flag, queues termination work, and calls `WaitForSingleObject` through `1EDA2C0 → 1F3E000`. It then frees the manager and finally clears the global slot. Waiting for the termination event cannot keep the manager alive for another thread that just read the old address.
- `26FABF0` invokes the callback inside the request critical section, handing over the buffer first on success. In [files.c](../src/mods/er_overlay/src/files.c), `complete` returns the buffer through vtable slot 13 of the saved allocator. `finish_file` coordinates client release and asynchronous completion to protect `er_file`. It remains unclear whether third-party requests always receive callbacks before allocator destruction under every shutdown order.

Keep queueing requests on the worker thread and serialize native `submit/flush` operations in a verified game phase. First compare submission during `CSFileStep::STEP_Update` (`1F8600`) with submission after the full dispatch. At `STEP_Finish` entry, reject new requests and fail unsubmitted ones. Return buffers through the original allocator in completion callbacks. Never hold a lock on the game thread while waiting for I/O that may need the next dispatch. Moving only the client's `update` leaves [pump_files](../src/mods/er_overlay/src/files.c) on the original worker thread with the same lifetime risks.

## 4. Implementation constraints

- Since v1 had no public release yet, the descriptor changed in place. Fill in `size` and rebuild clients and provider together. Access `map_state`, `flag`, and `rows` only in `game_update`. Other threads read cached visibility and published data only. See the [API guide](../src/mods/er_overlay/API.md).
- Read visibility, position, heading, markers, and required event values in a single game callback. Keep `viewModel`, native tree nodes, row addresses, and flag storage addresses out of snapshots. Switch caches when the map or save changes and publish a hidden state immediately on invalidation.
- Copy infrequently changing PARAM data on demand and retain length and version checks. Parse and decompress resources on the worker thread. The current implementation still sorts markers and converts coordinates on the game thread at each marker refresh. Limit the render thread to consuming snapshots and working with the GPU. Remove its dependency on live game reads through `visible()`. Keep snapshot exchanges short so the game thread never waits for a full draw.
- Skip sampling for the tick if the scheduler entry point is ambiguous, completion cannot be verified, or reentry occurs. Drawing alone can continue. An unverified entry point provides no reliable lifetime guarantee.

## 5. Validation coverage and open questions

Offline checks covered scheduler entry, virtual call targets, phase advancement, wait loops, and reset patterns in 30 executables. For the 21 samples that passed the existing overlay scan, the checks also traced menu registration through map updates, verified that the view slot clears after release, and confirmed that file shutdown flushes and queues termination work on the same manager. Nine samples from 1.02 through 1.04.1 failed the existing scene-start callback check. Support for those versions remains unverified. The appendix lists addresses by version for review. At runtime, verify the code relationships and avoid hard-coded addresses.

Use this checklist for in-game testing. Compare actual player actions with the probe trace when assessing coverage.

| Scenario | What to record and verify |
| --- | --- |
| Normal play, different frame rates, pausing, and window dragging | Record call origin, thread ID, nesting depth, dispatch count, state 4, and sample sequence number. Publish at most once per completed outermost dispatch. Count missed samples separately and check the `WM_TIMER` path. |
| Fast travel, death and respawn, loading, returning to title, and switching characters | Compare creation and release timing for the view, menu, player, flags, and PARAM. Advance the snapshot generation even on address reuse and check for overlap between sampling and deallocation. |
| Opening the world map, switching to DLC, and load failures | Hide immediately when the context becomes invalid. Keep rows and markers from the previous map out of the new snapshot generation. |
| Heavy asynchronous I/O, overlay shutdown, and game exit | Record threads and ordering for queueing, submission, shutdown, completion, and buffer return. Check for submissions after shutdown, duplicate releases, outstanding requests, and allocator lifetime. |
| Performance | Measure P50, P95, P99, and maximum sampling and wait times, plus snapshot-to-draw latency. Separate initial resource loading from steady operation. |

## 6. In-game observations on 1.17.2

The tests used [overlay_probe](../tests/overlay_probe/README.md) and a separate save copy. ME3 ran offline with memory patching disabled and loaded only the probe. The original save's SHA-256 hash stayed the same throughout testing.

- **Fast travel and respawn.** The first visible frame sometimes had `rawMapId == UINT32_MAX` after the initial load, fast travel, respawning, or reloading from the title screen. Discard that sample. The view had the same address before and after death. The probe recorded its release at dispatch 35529 and reconstruction at the same address at dispatch 35539. The old implementation skipped `map_state` while hidden, leaving the generation at 2 after respawn. Invalidate old caches when visibility returns.
- **Event flags and exit tracing.** The first probe mistook `679B20` for a function entry point, causing an access violation on exit. That address lies inside a function whose stack frame is already allocated. The actual entry point is `679B10`. The corrected probe checks each entry with `RtlLookupFunctionEntry` and rejects chained unwind records. The first run's exit data was discarded.
- **Shutdown order.** A separate test with the corrected probe recorded 1147 dispatches during a normal exit from the title screen. The scheduler thread destroyed the menu, player data, event flags, file manager, and heap. Another thread destroyed the PARAM repository. The file step entered shutdown first, the manager was destroyed during that step, and the heap was destroyed last. A game tick cannot synchronize all asynchronous work.

A full run with the corrected probe loaded a save, stopped requests with F8, exited to the desktop, and passed `report.py --final`. The probe recorded 7063 events each for scheduler entry, wait completion, scheduler return, and sampling. One extra wait callback during installation preceded the first entry and was excluded. All 32 requests completed and returned their buffers, including 16 that completed after client release. File completion, scene submission, and game logic ran on three distinct threads. No dispatch, sample, request, or destruction event remained unmatched after exit.

| Measurement | Samples | P50 | P95 | P99 | Maximum |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sampling with a cached marker snapshot (μs) | 5281 | 25.9 | 56.6 | 59.7 | 161.6 |
| Refreshing markers and PARAM (μs) | 470 | 1008.3 | 1132.2 | 1261.0 | 1505.4 |
| Sampling to subsequent scene submission (ms) | 5751 | 16.630 | 17.101 | 18.181 | 104.426 |

These probe measurements include one initial frame with an invalid map ID. They exclude icon decompression and actual display latency. F8 was pressed after all four batches finished, leaving some shutdown sequences with native I/O in flight untested. The run did not separately cover other fixed frame rates, timers triggered by window dragging, character changes, or DLC transitions. Other patches received static checks only.

### Integration test with the actual DLLs

After removing the probe, the test loaded `er_overlay.dll` and `minimap.dll` offline from the same Release build. Terrain appeared on the first run but icons failed to load. Reproducing the problem with GFX and layout data returned by the local game showed that a character ID can directly follow the `HasImage` flag in `PlaceObject3`. The parser now reads a class name only when `HasClassName` is set, avoiding misinterpreting the ID as a string. After the fix, the asset test identified 118 frames containing bitmaps and 4 texture atlases.

On returning to the Mountaintops of the Giants, the log confirmed a successful map catalog read with 12,282 variants and all 4 atlases available. Terrain, the player position, and nearby markers appeared on screen and the loading indicator disappeared. This run verified the final DLLs' visual output. The performance figures above come from the standalone probe.

## Appendix. Static checks by version

All addresses are hexadecimal RVAs. The Release column identifies the call instruction that frees the view. Other address columns identify function entry points. A dash (—) means the existing scan failed and the corresponding cross-check was skipped.

| Version | Scheduler entry | Dispatch | Wait | Menu callback | Release | File shutdown |
| --- | --- | --- | --- | --- | --- | --- |
| 1.02 | 25a7ef0 | 25de690 | 25f25c0 | — | — | — |
| 1.02.1 | 25a7f40 | 25de6e0 | 25f2610 | — | — | — |
| 1.02.2 | 25a83e0 | 25deb80 | 25f2ab0 | — | — | — |
| 1.02.3 | 25a9720 | 25e0990 | 25f48c0 | — | — | — |
| 1.03 | 25b2f90 | 25ea200 | 25fe130 | — | — | — |
| 1.03.1 | 25b2d30 | 25e9fa0 | 25fded0 | — | — | — |
| 1.03.2 | 25b2d10 | 25e9f80 | 25fdeb0 | — | — | — |
| 1.04 | 259a9d0 | 25d1c40 | 25e5b70 | — | — | — |
| 1.04.1 | 259a8e0 | 25d1b50 | 25e5a80 | — | — | — |
| 1.05 | 25a8d80 | 25dfff0 | 25f3f20 | 743e80 | 7c8279 | 263fcb0 |
| 1.06 | 25b2ee0 | 25ea150 | 25fe080 | 745cf0 | 7ca279 | 2649e10 |
| 1.07 | 25c04b0 | 25f7720 | 260b650 | 7473d0 | 7cb9b9 | 26573e0 |
| 1.08 | 260cdf0 | 2644060 | 2657f90 | 755270 | 7daa89 | 26a3d20 |
| 1.08.1 | 260cdd0 | 2644040 | 2657f70 | 755270 | 7daa89 | 26a3d00 |
| 1.09 | 260fab0 | 2646d20 | 265ac50 | 756310 | 7dbb89 | 26a69e0 |
| 1.09.1 | 260fbc0 | 2646e30 | 265ad60 | 756370 | 7dbbe9 | 26a6af0 |
| 1.10 | 260fe70 | 26470e0 | 265b010 | 756600 | 7dbe79 | 26a6da0 |
| 1.10.1 | 260ff50 | 26471c0 | 265b0f0 | 756600 | 7dbe79 | 26a6e80 |
| 1.12 | 2654a30 | 268bca0 | 269fbd0 | 7666a0 | 7ed539 | 26eb960 |
| 1.12.3 | 2654a50 | 268bcc0 | 269fbf0 | 7666a0 | 7ed539 | 26eb980 |
| 1.13 | 26552f0 | 268c560 | 26a0490 | 766890 | 7ed729 | 26ec220 |
| 1.13.2 | 26552f0 | 268c560 | 26a0490 | 766890 | 7ed729 | 26ec220 |
| 1.14 | 2655320 | 268c590 | 26a04c0 | 7668f0 | 7ed789 | 26ec250 |
| 1.15 | 2655320 | 268c590 | 26a04c0 | 7668f0 | 7ed789 | 26ec250 |
| 1.16 | 26552f0 | 268c560 | 26a0490 | 766a70 | 7ed909 | 26ec220 |
| 1.16.1 | 2655350 | 268c5c0 | 26a04f0 | 766a70 | 7ed909 | 26ec280 |
| 1.16.2 | 2655360 | 268c5d0 | 26a0500 | 766980 | 7ed819 | 26ec270 |
| 1.17 | 2657b70 | 268ede0 | 26a2d10 | 767800 | 7ee699 | 26eea80 |
| 1.17.1 | 2657be0 | 268ee50 | 26a2d80 | 767800 | 7ee699 | 26eeaf0 |
| 1.17.2 | 2659310 | 2690580 | 26a44b0 | 767cb0 | 7eeb49 | 26f0220 |
