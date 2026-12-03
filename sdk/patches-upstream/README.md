# Upstream SDK patches under trial

Patches from upstream v0.4.11's `sdk/patches`, unchanged, that are not in our series yet. They are
built into a second pair of DLLs (`out\sdk-upstream`) so the game can be compared with and without
them: `GoW2_PerfPatch_NoNR_Upstream.exe` and `GoW2_NoPerfPatch_NoNR_Upstream.exe`
(`scripts\build-launchers.ps1`) start a copy of the game in `upstream\` that uses those DLLs.

| Patch | What it does |
|---|---|
| `0027-d3d12-pipeline-library.patch` | Driver-compiled D3D12 pipelines kept between runs in `<cache>\shaders\local\<title>.<rov|rtv>.d3d12.plib`. Unchanged. |
| `0031-ui-paint-on-demand.patch` | The window repaints continuously only while ImGui drew something, otherwise once per game frame. Unchanged. |
| `0033-unclipped-draw-extent-on-cpu.patch` | `execute_unclipped_draw_vs_on_cpu` back to true; matters on host render targets. Unchanged. |
| `0051-shader-storage-responsive-window.patch` | The window keeps answering and its title shows the progress (`compiling shaders 4304/4304, pipelines 723/5961`) while the stored pipelines are created at start. Adapted: one hunk's context came from upstream's statistics patch, which we do not have. |
| `0068-few-cores-warning-once.patch` | A log warning printed once instead of repeatedly. Unchanged. |
| `0070-bulk-register-writes.patch` | Command-stream register writes in 0x2000-0x23FF copied in one go (`gpu_bulk_register_writes`, default on). Adapted: the cvar and the range helper sat next to native-renderer code we do not have; checked that neither our base nor our D3D12 `WriteRegister` acts on that range. |
| `0079-timer-queue-sleeps.patch` | The timer queue thread sleeps until the next timer instead of spinning. Without the unit test's CMake registration (our test list differs); the test file is there, unbuilt. |
| `0087-command-processor-draw-allocations.patch` | Two per-draw costs of the GPU command thread removed. Unchanged. |

The copy in `upstream\` also gets its own executable when `gow2_upstream.exe` is built
(`cmake --build out\build\release --target gow2_upstream`): the same sources and recompiled objects
as `gow2.exe`, compiled with `GOW2_UPSTREAM_TRIAL`, which adds upstream's game-side changes:

| Upstream commit | What it does |
|---|---|
| `de8366b` (limiter part) | Frame limiter pacing: a late frame restarts the clock instead of being caught up, the period is rounded up, the sleep's result is checked. |
| `136d18c` | `gow2_idle_worker_sleep`: the engine's queued-work thread sleeps 1 ms when idle instead of spinning on a core (`src/gow2_idle_worker.cpp`, only in this target). **Default off here** (upstream: on): `scripts\perf-run.ps1 -Scene outdoor_assault` at `resolution_scale = 1` on 2026-12-01 gave 70.9 fps with it (GPU 68 % busy, the frame waiting on that thread) against 120.0 without and 117.5 for the main exe; the hospital scene showed no difference (140 against 138). |
| `9228234` | Tab and Tilde no longer open the engine console (Tab is the Back key). The Coalesced cache is rebuilt whenever the other executable ran last. |

Left out: the Game quality settings group (`f816596`, 885 lines across the options catalog, model and
Coalesced edits, which have diverged here) and the VRR cap (`08b00a9`, builds on a refresh-rate cap
feature we do not have).

Building the DLLs: apply the four patches to an rexglue-sdk worktree that holds our series, run
`scripts\verify-sdk-patch.ps1 -Worktree <worktree>`, copy `rexruntime.dll` and `rexgpu-xenos.dll`
from `out\sdk-build\rexglue-sdk\out\win-amd64\Release` to `out\sdk-upstream`, then take the
changes back out of the build tree (`git apply -R out\sdk-build\verify-applied.patch`) and run
`scripts\build-sdk.ps1`. A patch that proves itself moves into `sdk\patches`.

Looked at and left out: 0099 (fence failure handling rewrites `CheckSubmissionFence` around upstream's
statistics; needs a hand merge with our per-frame counters), 0065 (log lines only), 0072/0074/0090
(FSR frame generation, a feature of its own), 0096 (replacement texture packs only), 0088 (off by
default upstream).

Measured on 2026-11-29: before 0051 the first two starts with the pipeline library spent over 90
seconds compiling with the window not responding; later starts took 9 to 30 seconds. With 0051 a start
with an empty library and the stored 5961 pipelines answered throughout and showed the progress in the
title (the compile itself took 2.5 s by then, the driver's own cache being warm, so the long case was
not seen again). The library is large: 709 MB for 5961 pipelines, 1.3 GB on the player's disk after a
play session at two resolution scales.

## Local fix under trial

`local-physical-protect-keeps-watches.patch` is ours, not upstream's, and only in the trial DLLs until it has been played.
Gears of War 2 re-protects its whole 196 MB texture pool (`XPhysicalProtect` to read-write, work, back to write-combined) around
pool operations, and `PhysicalHeap::Protect` answered every protection that grants write access by invalidating the whole range:
about 660 textures loaded again (155 MB decoded, 110 MB uploaded), a 100-250 ms frame, dozens of times a minute in play
(found with the per-frame log of a play session on 2026-12-03; a diagnostic build logged `CPU write 12F20000-1F31FFFF (196.0 MB) fired 662 watches`).
The patch keeps the watches instead: the protection goes through and the write-watched host pages are made read-only again,
so a real write still invalidates what it touches. One scripted pair on the reporting player's checkpoint with a walking route
(`scripts\perf-run.ps1 -Scene saved_checkpoint`): frames uploading 60 MB or more 53 -> 2, 1% low 18 -> 51 fps, p99.9 177 -> 23 ms.
A second pair showed 6 -> 3 and 39 -> 45 fps: how often the game does these pool operations varies from run to run. Pictures of
both looked right in 16 screenshots each. Open: a window between the protection and the re-watch in which a write by another
thread goes unnoticed.
