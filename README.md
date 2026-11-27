# ZoneMatch

OpenFX plugin for DaVinci Resolve Studio that matches the colour of two shots
from reference zones (an object, a skin tone…) placed in the viewer, instead of
the whole image. It computes the correction, applies it, and reports the
remaining difference (ΔE 2000) for each zone.

**Status: P0 skeleton** — pass-through with a test gain, one zone drawn in the
viewer, and an *Analyse* button used to check that the source image can be read
outside of a render. Not usable yet.

## Build (Windows)

Requirements: Visual Studio 2022 Build Tools (C++ workload) and CMake ≥ 3.20.

```
git clone --recurse-submodules <repository>
cd zonematch
powershell -ExecutionPolicy Bypass -File scripts\build.ps1
```

The bundle is written to `build\bundle\ZoneMatch.ofx.bundle`. Install it with
`scripts\install_plugin.ps1` (administrator rights), then restart Resolve.

## Layout

- `ofx/` — OpenFX binding (parameters, viewer overlay, render).
- `core/` — plain C++ colour maths, testable on its own (from P1).
- `prototype/` — Python reference implementation of the maths, used as the
  oracle for the C++ tests.
- `external/openfx/` — OpenFX SDK (BSD-3-Clause), git submodule.

## Licence

GNU GPL v3 or later, with an attribution term under section 7(b): see
`LICENSE` and `ADDITIONAL_TERMS.md`. The OpenFX SDK keeps its own BSD-3-Clause
licence.

Copyright (C) 2026 Dany Tambicannou
