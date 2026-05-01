# spc700/build.ps1 - MIDI driver build script
# Usage: cd spc700; .\build.ps1
#
# Outputs:
#   midi_driver.bin      - raw binary loaded at SPC RAM $0200
#   midi_driver.sym      - debug symbols for Mesen 2 debugger
#   custom_driver.spc    - complete SPC file (driver + Flower Garden samples)

$ErrorActionPreference = "Stop"

$root    = Split-Path $PSScriptRoot -Parent
$toolDir = "$root\tools\wla-dx\wla_dx_v10.6_Win64"
$wla     = "$toolDir\wla-spc700.exe"
$link    = "$toolDir\wlalink.exe"
$spcExe  = "$root\SPCPlay\bin\x86\Debug\SPCPlay.exe"
$srcSpc  = "C:\Users\mitsuhito-takamoto\Downloads\Super Mario World 2 - Yoshi's Island (EMU).zophar\107 Flower Garden.spc"

Push-Location $PSScriptRoot

Write-Host "[1/3] Assembling..."
& $wla -d -o midi_driver.o midi_driver.asm
if ($LASTEXITCODE -ne 0) { Write-Error "Assemble failed"; exit 1 }

Write-Host "[2/3] Linking (with symbol file)..."
& $link -b -S link.cfg midi_driver.bin
if ($LASTEXITCODE -ne 0) { Write-Error "Link failed"; exit 1 }

Write-Host "[3/3] Building SPC file..."
& $spcExe --build-driver midi_driver.bin $srcSpc custom_driver.spc
if ($LASTEXITCODE -ne 0) { Write-Error "SPC build failed"; exit 1 }

Write-Host ""
Write-Host "Build complete:"
Get-ChildItem $PSScriptRoot -Include midi_driver.bin, midi_driver.sym, custom_driver.spc -File |
    Select-Object Name, Length | Format-Table -AutoSize

Pop-Location
