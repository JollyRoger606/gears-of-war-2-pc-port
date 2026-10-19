# DLSS 5 (DLSS NR) in this port: static findings

Branch: `dlss-nr-experiment`. Status: **experimental integration works behind `gow2_nr` (off by default); this branch is local only.**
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

## What Ghidra added (static decompilation of the exported NGX functions)

| Question | Answer |
|---|---|
| Feature number | **18** (`NVSDK_NGX_Feature_Reserved18` in the public header). `GetFeatureRequirements` and the creation path both use `0x12` |
| GPU gate | Creation calls the architecture query and refuses everything below the Blackwell code `0x1b0` ("Unsupported GPU architecture ... minimum required 0x1b0"). An RTX 5080 passes |
| `CreateFeature` input | `DLSSNR.Width`, `DLSSNR.Height`, `DLSSNR.ScalingRatio` (derived from `PerfQualityValue` when absent), `DLSSNR.Hint.Render.Preset` (masked with `0x7fffffff`), `CreationNodeMask`, `VisibilityNodeMask` |
| `EvaluateFeature` input | **Color and Output are mandatory** ("Missing Color or Output parameter"); MVec and Depth are read; Color and Output must have valid rectangles; Backbuffer is checked against the Output rectangle (UI correction); the network may resize itself at run time ("App should recreate DLSSNR at the new scaling ratio") |
| Needs from the process | The snippet loads NGX core itself ("Loaded NGXCore from path") and creates its GPU resources through NvAPI. So it still needs the NVIDIA driver's NGX runtime on the machine |
| Caller check | **Every exported entry point** (`Init_Ext`, `CreateFeature`, `EvaluateFeature`, `GetFeatureRequirements`, `GetScratchBufferSize`) finds the module that contains the *return address* of the call, reads that module's file path, and fails with "Not called from NGX runtime" unless the path contains the text `nvngx.dll`. The caller here is `rexgpu-xenos.dll`, so a direct call from the port fails with error `0xbad00002` |

## Probe result (run by the user on 2026-10-18, RTX 5080)

A small program using only the public NGX API, with the folder holding the library on the NGX
search path, got these results from NVIDIA's own runtime (no stand-in module, nothing bypassed):

| Call | Result |
|---|---|
| `Init_with_ProjectID` | success; the driver's NGX core loaded and logged that the `dlssnr` feature is known to it |
| NGX log | `feature dlssnr snippet: <local folder>/nvngx_dlssnr.dll version: 310.8.0` |
| `GetFeatureRequirements(feature 18)` | success, `FeatureSupported=0x0` (supported), `MinHWArchitecture=0x1B0` |
| `CreateFeature(feature 18)` at 2560x1440 | success |
| `ReleaseFeature`, `Shutdown1` | success |

So the official route works on this driver: the NGX core calls the library itself, which satisfies
the caller check below. **No stand-in module is needed**, and the workaround is not to be written.
(Super Resolution reported unavailable in the probe only because `nvngx_dlss.dll` was not on its
search path; the port ships that file beside the exe.)

Evaluation on a real frame was done afterwards (see Integration below).

## Integration (SDK patch 0019, experimental, this branch only)

`gow2_nr=true` (default off, with `gow2_upscaler=dlss`) adds a second NGX stage after Super
Resolution: colour = the upscaled image, plus the game's depth and motion vectors, output copied
back so the rest of the pipeline is unchanged. Strength settings: `gow2_nr_intensity`, `_tone`,
`_structure`, `_skin`, `_automask`. If creating or evaluating the feature fails it logs the error
and switches itself off for the session.

Results on the RTX 5080, chapter 2, `resolution_scale = 2` (render 2560x1408, output 2618x1440,
DLSS in DLAA mode), vsync on, `hospital_walk`, 3 runs each:

| | GPU time avg / p99 | Frame time p99 | Hitches per minute |
|---|---|---|---|
| DLSS (DLAA) only | 7.3 / 12.0 ms | 19.1 ms | 0 |
| DLSS + NR | **14.0 / 18.2 ms** | 20.2 ms | 1 |

- NR costs about **6.8 ms of GPU time per frame** at this size. That still fits 16.7 ms (60 fps),
  with about 2.7 ms to spare on average, and the worst frames sit near the limit. It does not fit
  a 144 fps budget (6.9 ms).
- The log shows `DLSS NR: feature created 2618x1440` and no evaluate errors.
- Picture: in two captures of the same scene (not pixel-aligned: the camera is mid-move) the
  character's face and armour look sharper and more defined with NR on, and the picture is about
  3 % brighter on average. I did not judge it further. It is a look change, not a fidelity fix.
- The default strengths (1.0, automask on) are guesses: the library has no documented ranges.
- To use it locally the library has to sit beside the exe (`outuildelease`, which is
  git-ignored). It must never be added to the repository or a release.

## What that means

- The interface is small and matches data the port already produces (colour, motion vectors, depth).
  Writing the call is not the hard part.
- The caller check is the real obstacle. A direct call from this port is refused by design. The
  community gets past it with a stand-in module whose file name contains `nvngx.dll`, through which
  the calls pass. That is **working around a check NVIDIA put in an unreleased library**, and
  the library is a pre-release build that was extracted from another game. I will not add that
  workaround without your explicit decision, and I would keep it out of anything pushed publicly.
- Even with it working, cost is the next question: reported at roughly 14 ms at 4K for characters
  alone on a 5070 Ti, against a budget where this port now uses 6-11 ms of 16.7 ms at 60 fps. The
  community cost scaler (model at 75 % scale) exists for that reason.
- It changes the look (lighting, skin, materials), which is not what a faithful port needs.

## Likely route if we continue

A. (done) Feature number, required parameters and caller check found, above.
B. **Decision needed from you:** go through a stand-in module named like `nvngx.dll`, or stop here.
C. If yes: a small stand-alone test that loads the library from `dlss5-local` and asks
   `GetFeatureRequirements` whether it is supported on this GPU and driver, nothing else.
D. Only if C says yes: add the second evaluation to `gow2_upscale.cpp` after Super Resolution, off
   by default and behind a setting, with the library path read from the local folder.
E. Measure with `scripts/perf-run.ps1` (frame time and GPU time) before judging it.

## Reference

- RHI (https://github.com/RankFTW/RHI) is an installer for these community tools. Its source
  contains no NR call code; its OptiScaler configuration documents the behaviour above.
- The public DLSS SDK headers in the `DLSS-main` copy have no NR feature definition.

## Cutting the cost: NR at a reduced size (SDK patch 0020)

At 21:9 (`gow2_widescreen=auto`, 3440x1440 monitor, `resolution_scale = 2`, DLSS DLAA) full-size NR made
the hospital stutter: GPU 16.1 ms per frame, 58.4 fps, 34.7 hitches per minute (the heavy frames with
about 2000 draws overran 16.7 ms). `gow2_nr_scale` (default 1, the launchers pass 0.5) shrinks the frame for
the model and adds only what the model changed back onto the full-size frame
(`gow2_nr_residual` scales that change). Written for this port; no code from other projects.

`hospital_walk`, 2 runs each, RTX 5080:

| | GPU avg / p99 | fps | Hitches per min |
|---|---|---|---|
| no DLSS, no NR | 7.45 / 12.4 ms | 60.0 | 0.5 |
| DLSS only | 8.6 / 13.7 ms | 60.0 | 1.0 |
| DLSS + NR, scale 1.0 | 16.1 / 20.5 ms | 58.4 | 34.7 |
| DLSS + NR, scale 0.75 | 13.8 / 18.8 ms | 59.5 | 4.0 |
| DLSS + NR, scale 0.5 | 11.6 / 16.9 ms | 60.0 | 1.5 |

NR costs about 7.5 ms at full size, 5.2 ms at 0.75 and 3.0 ms at 0.5: roughly the pixel count plus about
1 ms for the two extra passes. The one remaining hitch in the 0.5 and DLSS-only runs is the same game
frame with 2100 draws and happens without NR too.

Picture: crops of a static wall in the hospital at all four settings differ in tone and sharpness from
DLSS alone, and I could not rank 0.5 against 1.0 reliably (NR is temporal and the captures are single
frames). Judge it by eye; raise `gow2_nr_scale` if 0.5 looks too soft. The motion vectors given to the
model are scaled by the NR size ratio; I did not verify the model's unit.

## Object motion vectors from the game's velocity pass (SDK patch 0022, off by default)

Goal: the camera-only vectors rebuilt from depth and the view-projection are wrong for anything that
moves on screen by itself (Marcus is attached to the camera: his true vector is about 0, the
reconstruction says the whole camera turn). `gow2_object_mv` (default off, needs `gow2_motion_blur = true`)
feeds the game's own per-object velocity to DLSS and NR where it drew one.

**What the game does** (measured at 1680x704, `resolution_scale = 2`, hospital): with motion blur on, 11-20
draws per frame render skinned and rigid meshes (vertex shaders `C5B0195E728D405F`, `6FB528ADB85957D3`; pixel
shaders `AC9A377DA32C4E18`, `516ACEC37A5F608B`, `D85BF7E40B528076`, `E58F8524DCC9E2E4`; a clear quad
`A4A965C189287B99`) into a half-size `k_16_16` target and resolve it to a texture the blur composite
(`B6B6DD4E7D91F3D9`, `tf3`) samples.

- Encoding: pixel = `clamp(v / max(|v|, 1) * 0.5 + 0.5, 1/255, 1)` with `v = (curNDC - prevNDC) * c.xy`. The
  vertex shader outputs the NDC delta of the vertex from the previous model-to-world and view-projection
  constants; `c.xy` is a pixel shader constant (`c3`, or `c4` in `D85B...`, the register whose `zw` are
  `(1/255, 1)`). 0 = nothing drawn; as a `R16G16_UNORM` view the value of "no motion" is 32769/65535.
- **The game sets `c.xy` to 0**, so out of the box the texture holds 0.5 everywhere an object was drawn.
- The composite uses the decoded value as the blur vector for object pixels (`* c18`) and the depth-based
  camera vector (`* c17.xy`) elsewhere.

**What the patch does**: forces `c.xy` to `gow2_object_mv_scale` (1) while the velocity pass draws, zeroes `c17.xy`
and `c18.xy` of the composite (so the game's blur is not shown), patches one instruction in each velocity vertex
shader at load time (`setp_gt r0._, -r0.x` becomes `-|r0.x|`: the test compares a world delta built from a
camera-relative and an absolute position, so it dropped the velocity of about half the faces), notes the
resolved texture like the depth texture, and the motion-vector compute pass samples it (nearest texel of the
half-size target, `raw.x > 0` = valid) and replaces the camera vector. Bad shader hashes or layouts only log.

**Result: not good enough to enable.** The velocity the game computes is not a reliable per-frame vector at
this frame rate:

| frame (RX turn) | camera-only dNDC.x at the NPC | game dNDC.x at the NPC | at Marcus (true ~0) |
|---|---|---|---|
| 144 fps, 4 of 8 frames | -0.016 .. -0.019 | exactly 0 | 0 |
| 144 fps, the others | -0.015 .. -0.028 | 0.5 - 0.7 x of it, std as large as the mean | 0.001 - 0.009 |
| 30 fps cap, 8 frames | -0.035 .. -0.040 | 0 in 3 frames, 0.3 - 0.6 x otherwise, patchy | 0.002 - 0.004 |

The previous-frame constants (`c9..c12`, `c238..c241`) are the game's, updated per game tick; frames without a
new tick give no velocity, and elsewhere the vector is a fraction of the render-frame motion and varies over one
character. Marcus comes out right (about 0), a walking or standing NPC comes out wrong, which is worse for
DLSS than the camera vectors on the NPC. Overriding `c238..c241` with the port's own previous camera would fix the
time base for the camera part, but the previous model matrices stay tick-based, so Marcus would be wrong again;
not attempted. A heuristic that uses the mask only for pixels near the camera (the player) is possible and not
done. Bone animation is not in the vector at all (one skinning pass, previous bones missing), only the
model-level transform.

Costs: nothing measurable for the extra sampling; the velocity pass itself (11-20 draws at half size) and the
composite's blur taps are the cost of turning `gow2_motion_blur` on (not measured here: `perf-run.ps1` needs the
release build in `out\build\release`, which another session was using; the SDK `out\sdk` DLLs were not rebuilt).

Dev tools added with it (dev build only, `GOW2_DEV_TOOLS=ON`): `gow2_dump.now` now also writes `f<k>_vel.bin`, and
the dump files are written again (the readback map used a range that was larger than the buffer, so `*.bin`
never appeared).

## NR fade while the camera moves (SDK patch 0023)

Why: the motion vectors the upscalers get are rebuilt from depth and the camera matrices only
(`kMotionHlsl`, patch 0002), so anything that moves by itself (Marcus against a moving camera, Dom,
enemies, the swaying sign) gets a wrong vector and ghosts. The engine's own velocity pass is not usable
(half the frames read zero, the rest 0.3-0.7 times the real motion: see the 0022 notes), so this is the
cheap mitigation: use less NR when the camera moves.

What it does: each frame the CPU projects five points 3 m ahead of the camera with this frame's and last
frame's view-projection and takes the largest screen shift, in pixels at 1920 wide. Below
`gow2_nr_motion_lo` (3 px) NR keeps full strength; at `gow2_nr_motion_hi` (24 px) it is down to
`gow2_nr_motion_min` (0); between the two it follows a smoothstep. The strength drops at once and
returns over about 16 frames. With `gow2_nr_scale` below 1 (the launchers use 0.5) the strength scales
the residual that is added back to the full-size frame, so at 0 the picture is exactly the Super
Resolution image; at scale 1 it scales the NR intensity (whether intensity 0 is neutral is not checked).
`gow2_nr_motion_fade=false` turns it off, `gow2_nr_motion_log=true` logs the shift and strength once a
second.

Measured, hospital_walk, 21:9, DLSS + NR at scale 0.5, 2 runs each: fade off GPU 11.56 ms avg / 59.7 fps /
2.0 hitches per minute; fade on 11.62 ms / 60.0 fps / 1.0 per minute. No cost: NR still runs every frame
(its history stays current), only its contribution is scaled.

What the log shows in the walking scene: the shift sits near 0 when standing, 1-3 px when walking
straight and 10-70 px when turning, so the fade is full strength when still and mostly off during turns.

Not shown: that the ghosting is gone. Still frames from before and after (burst captures while walking
and turning) look alike at the size I compared them, and the animation phase differs between runs, so I
cannot call it fixed from screenshots; it needs a look in motion. Known limits: while the camera is still
and a character moves, nothing fades (the camera shift is zero); NR therefore still ghosts there. The
look changes between NR on and off (about 3 % brighter), so the fade shows as a gentle brightness
change when you start and stop moving.
