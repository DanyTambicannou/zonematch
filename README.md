# ZoneMatch

OpenFX plugin for DaVinci Resolve Studio that matches the colour of two shots
from reference zones (an object, a skin tone…) placed in the viewer, instead of
the whole image. It computes the correction, applies it, and reports the
remaining difference (ΔE 2000) for each zone.

> **Status: alpha (v0.0.1-alpha) — not usable yet.** This release is the P0
> skeleton used to validate the plugin in Resolve. Do not use it on real work.

## What it will do

1. On the reference shot, set the effect to *Reference*, place up to six zones
   in the viewer (a grey card, a skin tone, an object) and click *Analyse*.
2. On the shot to correct, set the same effect to *Target* with the same key,
   place the matching zones and click *Analyse*: the plugin computes the
   correction (gain, gain + offset, or a 3×3 matrix depending on the number of
   zones), applies it and shows the remaining ΔE 2000 for each zone.
3. On a shared node, one analysis corrects every shot of a camera.

The correction is stored in the project: rendering never depends on an
external file.

## What the alpha does

- Multiplies RGB by a *Test gain* (to check that the plugin renders).
- Draws one square zone in the viewer, which can be dragged.
- *Analyse* reads the source image and shows the mean RGB of the zone in the
  *Report* field.
- Writes a diagnostic log to `%LOCALAPPDATA%\ZoneMatch\zonematch.log`.

## Requirements

- DaVinci Resolve **Studio** (the free version does not load OpenFX plugins).
- Windows 10/11, 64-bit. macOS and Linux are planned later.

## Install

1. Download `ZoneMatch-<version>-windows.zip` from the
   [releases](https://github.com/DanyTambicannou/zonematch/releases).
2. Extract `ZoneMatch.ofx.bundle` into
   `C:\Program Files\Common Files\OFX\Plugins\` (administrator rights).
3. Restart Resolve. The effect is in *OpenFX → ZoneMatch*. In the viewer,
   choose the *Open FX Overlay* mode to see the zone.

Unsigned builds are blocked by Windows when Smart App Control is enabled.

## Build (Windows)

Requirements: Visual Studio 2022 Build Tools (C++ workload) and CMake ≥ 3.20.

```
git clone --recurse-submodules https://github.com/DanyTambicannou/zonematch.git
cd zonematch
powershell -ExecutionPolicy Bypass -File scripts\build.ps1
```

The bundle is written to `build\bundle\ZoneMatch.ofx.bundle`. Every push is
built by GitHub Actions; every tag `v*` publishes a release built there.

## Layout

- `ofx/` — OpenFX binding (parameters, viewer overlay, render).
- `core/` — plain C++ colour maths, testable on its own (coming next).
- `prototype/` — Python reference implementation of the maths, used as the
  oracle for the C++ tests.
- `external/openfx/` — OpenFX SDK 1.5.1 (BSD-3-Clause), git submodule.

## Code signing policy

Windows releases are meant to be signed with a free code signing certificate
for open source projects: free code signing provided by
[SignPath.io](https://about.signpath.io), certificate by
[SignPath Foundation](https://signpath.org) — **application pending**; current
builds are unsigned.

Team roles:

- Committers and reviewers: [Dany Tambicannou](https://github.com/DanyTambicannou)
- Approvers: [Dany Tambicannou](https://github.com/DanyTambicannou)

Only binaries built by this repository's GitHub Actions workflow from its own
source code are signed, and each release is approved before signing.

## Privacy

This program will not transfer any information to other networked systems
unless specifically requested by the user or the person installing or
operating it. The alpha writes a local diagnostic log
(`%LOCALAPPDATA%\ZoneMatch\zonematch.log`) that never leaves the computer.

## Licence

GNU GPL v3 or later, with an attribution term under section 7(b): see
`LICENSE` and `ADDITIONAL_TERMS.md`. The OpenFX SDK keeps its own BSD-3-Clause
licence.

Copyright (C) 2026 Dany Tambicannou
