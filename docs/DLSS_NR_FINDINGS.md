# DLSS 5 (DLSS NR) in this port: static findings

Branch: `dlss-nr-experiment`. Status: **analysis only, nothing integrated, nothing executed.**
Date: 2026-10-18.

The library is **not** in this repository and must never be: it is an NVIDIA pre-release build
taken from another game's files (NBA 2K27 early access), not a public SDK component. It lives
outside the repo, in `Desktop\GOW2rec\dlss5-local\`. This file records only what reading it (no
running it) showed.

## What the file is

| Property | Value |
|---|---|
| Name / version | `nvngx_dlssnr.dll`, product "NVIDIA DLSSNR", 310.8.0.0, "DVS PRODUCTION" |
| Signature | Authenticode status Valid (signed by NVIDIA) |
| Size | 166 MB: 0.7 MB of code, 147 MB of resources (the network weights) |
| Built | PE timestamp 2026-08-11; source paths `NGX/snippets/rel_310_8/.../features/dlssnr/` |
| GPU code | CUDA kernels for `sm_120` (Blackwell), FP8 variants; your RTX 5080 is sm_120 |
| API | D3D12, Vulkan and CUDA entry points. The D3D11 entry points exist but the code says "D3D11 is not yet supported" |

## The interface (it is the ordinary NGX one)

The DLL exports the standard NGX snippet API (`NVSDK_NGX_D3D12_Init_Ext`, `CreateFeature`,
`EvaluateFeature`, `GetFeatureRequirements`, `PopulateParameters_Impl`, ...), the same set the
public `nvngx_dlss.dll` exports. So it is called the way DLSS Super Resolution is, and this port
already contains an NGX caller (`gow2_upscale.cpp`).

Parameters it reads by name from the NGX parameter block:

| Group | Names |
|---|---|
| Images | `DLSSNR.Color`, `.MVec`, `.Depth`, `.Output` (each with `SubrectBaseX/Y/Width/Height`), `.ControlMask`, `.UI`, `.UIAlpha`, `.Backbuffer`, `.BidirectionalDistortionField` |
| Motion vectors | `.MVecScaleX`, `.MVecScaleY`, `.DepthInverted` |
| Sizes and quality | `.Width`, `.Height`, `PerfQualityValue` (the DLL computes `DLSSNR.ScalingRatio` from it) |
| Look controls | `.Intensity`, `.LocalToneStrength`, `.LocalStructureStrength`, `.SkinStructureStrength`, `.UseAutoMask`, `.Style` |
| State | `.Enabled`, `.Reset`, `.UICorrection`, `Hint.Render.Preset` |

Reading: the model needs the same three guides this port already produces for DLSS Super
Resolution: **colour, motion vectors and depth**. A control mask is optional (`UseAutoMask`). It
works as an upscaler plus a "neural rendering" pass. The community describes it as synthesising
detail in the upscaler's output.

## Things that stop it being a quick job

1. **Feature number.** The public header (`nvsdk_ngx_defs.h`) has no entry for it; it must be one
   of the `Reserved` slots. I could not read the value statically: no disassembler is set up on this
   machine (Ghidra and IDA are not configured).
2. **Caller check.** The code contains "Error: not called from NGX runtime", and the community
   documentation says the library refuses callers whose module path does not contain `nvngx.dll`,
   which is why they ship a second file named `nvngx.dll_dlssnr.dll`. Whether the driver's own NGX
   core on an RTX 50 card dispatches the feature properly (the documentation says RTX 50 uses "the
   original NVIDIA runtime") or whether a stand-in module is needed is unknown. Using a stand-in
   means working around a check NVIDIA put in, on an unreleased library; I would want your explicit
   decision before doing that.
3. **Cost.** Press reports show roughly 14 ms extra at 4K on a 5070 Ti for character models alone.
   After the render-path fix this port spends 6-11 ms of GPU time per frame at 60 fps, with
   16.7 ms available. The community cost scaler runs the model at 75 % scale by default and cost
   falls with the square of that.
4. **Look.** It changes lighting, skin and material appearance. It is not a faithful-port feature.
5. **Licence.** Pre-release NVIDIA code that is not public. Keep the library, the add-ons and any
   wrapper out of the repository and out of releases. This branch must not be pushed publicly with
   anything derived from them beyond notes like this one.

## Likely route if we continue

A. Set up a disassembler (Ghidra) and read `CreateFeature` and `GetFeatureRequirements` to get the
   feature number and the exact required parameter set.
B. Write a small stand-alone test that loads the library from `dlss5-local`, asks
   `GetFeatureRequirements` whether it is supported on this GPU and driver, and does nothing else.
C. Only if B says yes: add the second evaluation to `gow2_upscale.cpp` after Super Resolution, off by
   default and behind a setting, with the library path read from the local folder.
D. Measure with `scripts/perf-run.ps1` (frame time and GPU time) before judging it.

## Reference

- RHI (https://github.com/RankFTW/RHI) is an installer for these community tools. Its source
  contains no NR call code; its OptiScaler configuration documents the behaviour above.
- The public DLSS SDK headers in the `DLSS-main` copy have no NR feature definition.
