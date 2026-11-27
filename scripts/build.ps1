# ZoneMatch - configure and build the plugin (Windows, Release).
# Copyright (C) 2026 Dany Tambicannou
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Usage: powershell -ExecutionPolicy Bypass -File scripts\build.ps1
# Requires Visual Studio 2022 Build Tools (C++) and CMake >= 3.20.
# Output: build\bundle\ZoneMatch.ofx.bundle

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

# CMake: PATH first, then the usual install locations (winget user or machine install)
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
    $candidates = @("$env:ProgramFiles\CMake\bin\cmake.exe")
    $candidates += Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Kitware.CMake_*\*\bin\cmake.exe" -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
    $cmake = $candidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
}
if (-not $cmake) { throw 'CMake not found (see homelab-scripts\resolve-ofx\installer_outils_cpp.ps1)' }

if (-not (Test-Path "$root\external\openfx\include\ofxCore.h")) {
    git -C $root submodule update --init
}

& $cmake -S $root -B "$root\build" -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }
& $cmake --build "$root\build" --config Release
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }

$ofx = "$root\build\bundle\ZoneMatch.ofx.bundle\Contents\Win64\ZoneMatch.ofx"
if (-not (Test-Path $ofx)) { throw "Bundle missing: $ofx" }
Write-Host "OK  $ofx"
