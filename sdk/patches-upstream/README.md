# Upstream SDK patches under trial

Patches from upstream v0.4.11's `sdk/patches`, unchanged, that are not in our series yet. They are
built into a second pair of DLLs (`out\sdk-upstream`) so the game can be compared with and without
them: `GoW2_PerfPatch_NoNR_Upstream.exe` and `GoW2_NoPerfPatch_NoNR_Upstream.exe`
(`scripts\build-launchers.ps1`) start a copy of the game in `upstream\` that uses those DLLs.

| Patch | What it does |
|---|---|
| `0027-d3d12-pipeline-library.patch` | Driver-compiled D3D12 pipelines kept between runs in `<cache>\shaders\local\<title>.<rov|rtv>.d3d12.plib`. |
| `0031-ui-paint-on-demand.patch` | The window repaints continuously only while ImGui drew something, otherwise once per game frame. |
| `0033-unclipped-draw-extent-on-cpu.patch` | `execute_unclipped_draw_vs_on_cpu` back to true; matters on host render targets. |
| `0087-command-processor-draw-allocations.patch` | Two per-draw costs of the GPU command thread removed. |

Building the DLLs: apply the four patches to an rexglue-sdk worktree that holds our series, run
`scripts\verify-sdk-patch.ps1 -Worktree <worktree>`, copy `rexruntime.dll` and `rexgpu-xenos.dll`
from `out\sdk-build\rexglue-sdk\out\win-amd64\Release` to `out\sdk-upstream`, then take the
changes back out of the build tree (`git apply -R out\sdk-build\verify-applied.patch`) and run
`scripts\build-sdk.ps1`. A patch that proves itself moves into `sdk\patches`.

Measured on 2026-11-29: the first two starts with the pipeline library spent over 90 seconds
compiling with the window not responding (0051, which keeps the window alive, is not ported); the
third answered after 30 seconds and the fourth after 9. The library file was 853 MB afterwards.