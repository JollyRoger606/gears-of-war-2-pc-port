<#
.SYNOPSIS
  Builds the four variant launchers next to gow2.exe.

.DESCRIPTION
  Each launcher starts gow2.exe from its own folder with the settings of one variant (the command
  line outranks gow2.toml, which is not touched):

    GoW2_PerfPatch_NoNR.exe     ROV render path, no DLSS NR
    GoW2_PerfPatch_NR.exe       ROV render path, DLSS Super Resolution + DLSS NR
    GoW2_NoPerfPatch_NoNR.exe   host render targets (the old path), no DLSS NR
    GoW2_NoPerfPatch_NR.exe     host render targets, DLSS Super Resolution + DLSS NR

  The NR variants need the DLSS NR build (branch dlss-nr-experiment, SDK patches 0019 and 0020; NR runs at half size, gow2_nr_scale=0.5) and
  nvngx_dlssnr.dll beside gow2.exe; the library is not part of this repository.
  With out\sdk-upstream present (SDK DLLs built with sdk\patches-upstream on top of ours, see the
  README there) two more are built, GoW2_PerfPatch_NoNR_Upstream.exe and
  GoW2_NoPerfPatch_NoNR_Upstream.exe: they start the copy of the game in the "upstream" folder
  next to gow2.exe, which this script fills (gow2.exe, its DLLs with those two replaced, assets).
  That copy shares the settings (at every start the newer gow2.toml of the two replaces the other); its "textures" folder is a junction to the main one
  (the keycap pack is looked for next to the exe before any setting could say otherwise). With
  gow2_upstream.exe built (cmake --build <dir> --target gow2_upstream: upstream's game-side changes
  too) that is the exe the copy gets.
  Extra arguments given to a launcher go on to gow2.exe. The game folder is found as a "game-data"
  folder up to five levels above the launcher, else gow2.exe asks for it as usual.

.PARAMETER OutDir
  Where the launchers go (default: the folder of the release build, next to gow2.exe).
#>
param([string]$OutDir = '')

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path $root 'out\build\release' }
if (-not (Test-Path (Join-Path $OutDir 'gow2.exe'))) { throw "gow2.exe not found in ${OutDir}: run scripts\build.ps1 first." }
$src = Join-Path $root 'tools\launcher\gow2_launcher.cpp'

$vsRoot = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = if (Test-Path $vsRoot) { & $vsRoot -latest -products * -property installationPath } else { $null }
if (-not $vs) { $vs = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found under $vs (install the VS C++ build tools)." }

$variants = @(
    @{ Name = 'GoW2_PerfPatch_NoNR';   Perf = 1; Nr = 0; Upstream = 0 },
    @{ Name = 'GoW2_PerfPatch_NR';     Perf = 1; Nr = 1; Upstream = 0 },
    @{ Name = 'GoW2_NoPerfPatch_NoNR'; Perf = 0; Nr = 0; Upstream = 0 },
    @{ Name = 'GoW2_NoPerfPatch_NR';   Perf = 0; Nr = 1; Upstream = 0 }
)
$upstreamSdk = Join-Path $root 'out\sdk-upstream'
if (Test-Path (Join-Path $upstreamSdk 'rexruntime.dll')) {
    $up = Join-Path $OutDir 'upstream'
    New-Item -ItemType Directory -Force $up | Out-Null
    Get-ChildItem $OutDir -File | Where-Object { $_.Name -eq 'gow2.exe' -or $_.Name -eq 'gamecontrollerdb.txt' -or $_.Extension -eq '.dll' } |
        Copy-Item -Destination $up -Force
    $trialExe = Join-Path $OutDir 'gow2_upstream.exe'
    if (Test-Path $trialExe) { Copy-Item $trialExe (Join-Path $up 'gow2.exe') -Force }
    $upTextures = Join-Path $up 'textures'
    if (-not (Test-Path $upTextures) -and (Test-Path (Join-Path $OutDir 'textures'))) {
        New-Item -ItemType Junction -Path $upTextures -Target (Join-Path $OutDir 'textures') | Out-Null
    }
    Copy-Item (Join-Path $upstreamSdk 'rexruntime.dll'), (Join-Path $upstreamSdk 'rexgpu-xenos.dll') $up -Force
    if (Test-Path (Join-Path $OutDir 'assets')) { Copy-Item (Join-Path $OutDir 'assets') $up -Recurse -Force }
    $variants += @{ Name = 'GoW2_PerfPatch_NoNR_Upstream';   Perf = 1; Nr = 0; Upstream = 1 }
    $variants += @{ Name = 'GoW2_NoPerfPatch_NoNR_Upstream'; Perf = 0; Nr = 0; Upstream = 1 }
    Write-Host "  $up (game copy with the upstream SDK DLLs)"
}
$tmp = Join-Path $env:TEMP 'gow2-launchers'
New-Item -ItemType Directory -Force $tmp | Out-Null
foreach ($v in $variants) {
    $exe = Join-Path $OutDir ($v.Name + '.exe')
    $cmd = "`"$vcvars`" >nul && cd /d `"$tmp`" && cl /nologo /O2 /MT /EHsc /std:c++17 /DUNICODE /D_UNICODE " +
        "/DLAUNCH_PERF=$($v.Perf) /DLAUNCH_NR=$($v.Nr) /DLAUNCH_UPSTREAM=$($v.Upstream) `"$src`" /Fe:`"$exe`" /Fo:`"$tmp\$($v.Name).obj`" " +
        "/link /SUBSYSTEM:WINDOWS user32.lib"
    cmd /c $cmd | Out-Null
    if (-not (Test-Path $exe)) { throw "Building $($v.Name) failed." }
    Write-Host "  $exe"
}
