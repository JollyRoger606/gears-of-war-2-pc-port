<#
.SYNOPSIS
  Makes the keycap texture pack (the keyboard prompts drawn as keys) from your own game, now.

.DESCRIPTION
  You do not have to run this: gow2.exe makes the pack by itself (gow2_keycaps_auto) while you use
  the menus the first time, and shows the keycaps from the next start. This script only does that
  first run for you: it starts gow2.exe, plays the menus and the first level by itself for about
  two minutes (title screen, Solo Campaign, the difficulty screen, chapter 1), waits until the log
  says the pack is made and closes the game. No Python, no packages.

  The pack holds game art (your own font pages with the keycaps over them), so do not share it.
  The pack must match the exe's keycap table: a new version of the port makes it again by itself.

.PARAMETER Exe
  The game exe (default out\build\release\gow2.exe).

.PARAMETER GameFolder
  Your game folder, passed to the game when it has to be started to dump the pages.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\build-keycaps.ps1 -GameFolder C:\Games\GoW2
#>
param(
    [string]$Exe = '',
    [string]$GameFolder = '',
    [string]$TextureRoot = ''   # texture pack root, when it is not the textures folder next to the exe
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
if (-not $Exe) { $Exe = Join-Path $root 'out\build\release\gow2.exe' }
function Fail($msg) { Write-Host "ERROR: $msg" -ForegroundColor Red; exit 1 }
function Step($msg) { Write-Host "`n== $msg" -ForegroundColor Cyan }

if (-not (Test-Path $Exe)) { Fail "$Exe not found: run scripts\build.ps1 first." }
$exeDir = Split-Path -Parent (Resolve-Path $Exe)
$packRoot = if ($TextureRoot) { $TextureRoot } else { Join-Path $exeDir 'textures' }
$pack = Join-Path $packRoot '4D53082D'
$dump = Join-Path $pack 'dump'
$replace = Join-Path $pack 'replace'

function Pack-Complete {
    (Test-Path (Join-Path $replace 'keycaps.id')) -and (Get-ChildItem (Join-Path $pack 'replace_kbd_base') -Filter '*.dds' -ErrorAction SilentlyContinue)
}

if (-not (Test-Path (Join-Path $exeDir 'assets\keycaps\overlay0.png'))) { Fail "assets\keycaps\overlay0.png is missing beside $Exe." }
if (Pack-Complete) { Write-Host "The keycap pack is already there: $replace" -ForegroundColor Green; exit 0 }

Step 'Making the pack'
Write-Host 'gow2.exe starts now and plays itself for about two minutes (title screen, Solo Campaign,'
Write-Host 'the difficulty screen, then the first level). Do not press keys in it; it closes by itself.'
$work = Join-Path $env:TEMP 'gow2-keycaps'
New-Item -ItemType Directory -Force $work | Out-Null
$cmd = Join-Path $work 'cmd.txt'; [IO.File]::WriteAllText($cmd, '')
$pad = Join-Path $work 'pad.txt'; [IO.File]::WriteAllText($pad, '')
$log = Join-Path $work 'game.log'; Remove-Item $log -ErrorAction SilentlyContinue
$arguments = @("--log_file=$log", "--gow2_dev_command_file=$cmd", "--gow2_test_input=$pad")
if ($TextureRoot) { $arguments += "--texture_pack_dir=$TextureRoot" }
if ($GameFolder) { $arguments += "--game_data_root=$GameFolder" }
$game = Start-Process -FilePath $Exe -ArgumentList $arguments -WorkingDirectory $exeDir -PassThru
function Press($buttons, $holdMs = 300) {
    Set-Content $pad $buttons -Encoding ascii; Start-Sleep -Milliseconds $holdMs
    Set-Content $pad '' -Encoding ascii
}
function Made($what) { (Test-Path $log) -and (Select-String -Path $log -Pattern $what -Quiet) }
try {
    Start-Sleep -Seconds 55
    Press 'START'; Start-Sleep -Seconds 6          # title screen -> main menu
    Press 'A'; Start-Sleep -Seconds 6              # Solo Campaign -> save slots
    Press 'A'; Start-Sleep -Seconds 8              # slot -> Select Difficulty (its spinner is the second font page)
    if (-not (Made 'KEYCAPS pack made')) { Fail 'The game did not make the pack from the font pages (see the log).' }
    [IO.File]::AppendAllText($cmd, "servertravel geargame_p?loadcheckpoint=0?chapter=1`n")  # first level: the tutorial pictograms
    for ($i = 0; $i -lt 18 -and -not (Made 'font pages and tutorial pictograms'); $i++) { Start-Sleep -Seconds 5 }
} finally {
    if (-not $game.HasExited) { Stop-Process -Id $game.Id -Force }
}
if (-not (Made 'font pages and tutorial pictograms')) {
    Write-Host 'Warning: the tutorial pictograms were not dumped; the keyboard variant of them is skipped (the game tries again on its own).' -ForegroundColor Yellow
}
Write-Host "`nDone: $replace" -ForegroundColor Green
Write-Host 'Start gow2.exe; the prompts follow your keybinds and the connected controller.'
