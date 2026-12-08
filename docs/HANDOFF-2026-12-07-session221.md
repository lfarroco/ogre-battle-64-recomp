# Session 221 handoff — title sprite green border fixed in RT64 ubershader (`rt64_blender.h`)

> **Summary.** Session 221 handoff — **the first-appearance sprite green border (`PLAN.md` item 3) is fixed.** The defect occurred only in the Metal ubershader (`RasterPSDynamic`) while the background thread compiled a draw's specialized shader (`RasterPSSpecConstant`), which is why it lasted 1–3 presents on a sprite's first appearance and persisted under `ubershadersOnly`. On the AMD Radeon Pro 560X Metal backend, `Blender::run`'s multi-return `do { ... break; } while(false)` control flow and nested `switch`es miscompiled on `G_CYC_1CYCLE` + `FORCE_BL` + `0x0050` draws, returning `finalAlpha = 1.0` instead of `combinerColor.a = 0.0` (14,904 `(0,132,0)` pixels on every title frame under `OGRE_UBER_ONLY=1`). Rewriting `Blender::run` in `tools/RT64/src/shared/rt64_blender.h` as a single-return function with a single `[loop]` over `combinerCycles` and branchless input selectors eliminates the `do { ... break; } while(false)` wrapper; under `OGRE_UBER_ONLY=1`, both the title screen (`PRESS START`, logo, copyright banner, clouds) and the boot intro render with `0` `(0,132,0)` pixels. `patches/rt64-ob64.patch` is updated and `make patch-check` passes.

## Goal

Work on the next open item in `docs/BACKLOG.md`: **Title sprite green border regression (`PLAN.md` item 3)**, following [HANDOFF-2026-09-21-session96.md](HANDOFF-2026-09-21-session96.md) §2–§3.

## Result

Fixed in `tools/RT64/src/shared/rt64_blender.h` and recorded in `patches/rt64-ob64.patch`. All temporary probes were reverted and verified absent.

## Root cause and evidence

1. **Ubershader-only reproduction.** During title-screen A/B runs, the developer observed the green border flash for a few frames on `PRESS START`. Adding a temporary `OGRE_UBER_ONLY=1` gate to `drawParams.ubershadersOnly` in `tools/RT64/src/hle/rt64_workload_queue.cpp` turned the intermittent 1–3 frame flash into a permanent defect on every frame: `14,904` exact `(0, 132, 0)` pixels on the copyright banner (`f.340`..`f.460`), plus opaque black rectangles behind the title logo and opaque white bands in the clouds. Specialized shaders (`RasterPSSpecConstant`, which constant-fold `OtherMode` via Metal function constants) render clean, so the defect appeared only during the 1–3 frames before `RasterShaderCache::getGPUShader` returned the compiled specialized pipeline.
2. **Shader input probe (`RasterPS.hlsl`).** Encoding `otherMode.forceBlend()`, `Blender::combineCycleCount(otherMode)`, `alphaBlend`, `resultColor.a > 0.5f`, `renderBlenderApproximation(rp.flags)`, and `P0/M0/A0/B0` on pixels with `combinerColor.a < 0.05f && resultAlpha.a > 0.95f` under `OGRE_UBER_ONLY=1` produced two exact readings across all `16,302` failing pixels:
   - `RGB = (255, 85, 192)`: `forceBlend = true`, `combineCycleCount = 1`, `alphaBlend = true`, `resultColor.a > 0.5f` (`Blender::run` returned `1.0`), `blenderApproximation = 0` (`Approximation::None`).
   - `RGB = (0x10, 0x00, 0x50)`: `blenderInputs = 0x0050`, `P0 = 0 (PM_CC_OR_BLENDER)`, `M0 = 1 (PM_FRAMEBUFFER_COLOR)`, `A0 = 0 (A_CC_ALPHA)`, `B0 = 0 (B_ONE_MINUS_A)`.
   For those inputs, `Blender::run` in valid HLSL/MSL takes `M == PM_FRAMEBUFFER_COLOR` and returns `finalAlpha = combinerColor.a = 0.0`.
3. **Isolation of the AMD Metal miscompilation.**
   - Adding an early `if (otherMode.forceBlend() && (otherMode.cycleType() == G_CYC_1CYCLE) && (otherMode.blenderInputs() == 0x0050)) return combinerColor;` at the top of `Blender::run` dropped exact `(0, 132, 0)` pixels from `14,904` to `0` and restored transparency on the logo, copyright banner, and clouds.
   - Replacing `switch` statements in `fromInputPM`/`fromInputA`/`fromInputB` with ternaries, replacing the early `return` in `runCycle` with `if/else`, initializing `InputPM passthroughInput = PM_CC_OR_BLENDER`, and folding the two inlined `runCycle` calls into one `[loop]` over `combinerCycles` while keeping early `return`s in `Blender::run` (which SPIRV-Cross lowers to a `do { ... break; } while(false);` loop in `RasterPSDynamic.hlsl.metal`) still produced `14,904` green pixels.
   - Removing the early `return`s from `Blender::run` so it assigns a single `outColor` and returns once at the end eliminated the `do { ... break; } while(false);` wrapper in `RasterPSDynamic.hlsl.metal` and dropped `(0, 132, 0)` pixels from `14,904` to `0` across all frames without any `0x0050` special case.
4. **Build dependency note.** `tools/RT64/CMakeLists.txt` lists only `${FILENAME}` in `DEPENDS` for `.spv` generation, not included headers such as `rt64_blender.h`; `tools/RT64/src/shaders/RasterPS.hlsl` must be touched when editing `rt64_blender.h` for incremental rebuilds.

## Verification

- `OGRE_UBER_ONLY=1 OGRE_SCENE=title OGRE_SPEED=8` (11 s, `OGRE_CAPTURE_EVERY=20`): `29` frames captured, `0` `(0, 132, 0)` pixels; inspected fade-in (`f.320.ppm`) and full title screen with `PRESS START` (`t.440.ppm`).
- `OGRE_UBER_ONLY=1` plain boot (10 s, `OGRE_CAPTURE_EVERY=20`): `27` frames captured, `0` `(0, 132, 0)` pixels.
- Reverted `probe221UberOnly` from `tools/RT64/src/hle/rt64_workload_queue.cpp`; `grep -rn probe221 tools/RT64/src/ app/` returned empty.
- Regenerated `patches/rt64-ob64.patch`; `make patch-check` passed (`PASS: every patch describes its tree, and every tree change is in a patch`).
- Rebuilt clean `build-app/ogrebattle64` and ran `OGRE_SCENE=title OGRE_SPEED=8` (9 s, `OGRE_CAPTURE_EVERY=20`): `24` frames captured, `0` `(0, 132, 0)` pixels.
- Checked `PLAN.md` item 4's three latent leak-shaped `jal`s: `0x8019D67C`, `0x801AB740`, and `0x801AB76C` are already in `Makefile`'s `cross_bank.py dispatch --only` list and emit `LOOKUP_FUNC`; `RecompiledFuncs/*.c` has `0` leak-shaped `jal` sites.

## Probes used and reverted

- `tools/RT64/src/hle/rt64_workload_queue.cpp`: `probe221UberOnly` (`OGRE_UBER_ONLY` env var) — reverted.
- `tools/RT64/src/shaders/RasterPS.hlsl`: `probe221` pixel-color encoders for `forceBlend`/`combineCycleCount`/`alphaBlend`/`P0..B0` — reverted.
- `tools/RT64/src/shared/rt64_blender.h`: `probe221` per-branch color tags and `0x0050` early-return test — reverted.
- `tools/RT64/CMakeLists.txt`: `-O0` Metal compiler test — reverted.

## Files changed

- `tools/RT64/src/shared/rt64_blender.h` (vendored submodule, captured in `patches/rt64-ob64.patch`) — single-return `Blender::run`, single `[loop]` over `combinerCycles`, branchless `combineCycleCount`/`fromInputPM`/`fromInputA`/`fromInputB`, initialized `passthroughInput`.
- `patches/rt64-ob64.patch` — regenerated from `tools/RT64`.
- `docs/HANDOFF-2026-12-07-session221.md`, `docs/BACKLOG.md`, `PLAN.md`, `docs/STATUS-LOG.md`, `docs/DECISIONS.md`.
