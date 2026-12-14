# Handoff 2026-12-13, session 233

## Goal

The developer reported that the Quest logo's white seams, fixed in session 232
(PR #12), were still visible for one frame. They then asked for the
`OGRE_CAPTURE_TARGET` crash to be fixed, the intermittent boot crash to be sent to
Antigravity, Antigravity's RT64 texture-load leads to be fixed, and all of the work
to be reviewed by Antigravity (neon high) and a Fable subagent.

## Result

1. **The one-frame seams came from RT64's ubershader.** RT64 draws a call with a
   precompiled ubershader until the call's specialized shader finishes compiling
   (`rt64_framebuffer_renderer.cpp`, `getGPUShader` returns null). Session 232's
   rule lived only in the specialized shaders. The ubershader now has a variant with
   the same rule: `RasterPS.hlsl` built with `-D N64_COVERAGE` as
   `RasterPSDynamicN64` (DXIL only), four conservative pipelines in
   `RasterShaderUber`, chosen in `rt64_framebuffer_renderer.cpp` when
   `n64CoverageMode` returns 2. The run log counts the draws that used it: 128 or
   more during one boot through the logos.
2. **The review found three errors in session 232's rule, and all three are
   corrected.** Both reviewers raised them independently; the angrylion source was
   then read to confirm them.
   - The rule ignored `AA_EN`. angrylion's blender writes a pixel on
     `antialias_en ? curpixel_cvg : curpixel_cvbit` (`blender.c`,
     `blender_1cycle`, `blender_2cycle_cycle0`), and `cvbit` is bit 7 of the
     coverage mask (`coverage.c`, `coverage_init_lut`), the first sample at (x, y).
     RT64's half-pixel offset puts the GPU pixel centre on (x, y), so a draw without
     `AA_EN` already matches with centre sampling. The rule now skips those draws.
   - The sample set was RT64's 8x MSAA pattern, which spans 0 to 7/16 of a pixel.
     The RDP's 8 samples are 4 subscanlines at y + 0, 1/4, 1/2, 3/4 with x + 0, 1/2
     on even subscanlines and x + 1/4, 3/4 on odd ones (`compute_cvg_noflip`:
     `fmask = 0xa >> (i & 1)`, quarter-pixel columns). The shader now uses
     `(0,0) (8,0) (4,4) (12,4) (0,8) (8,8) (4,12) (12,12)` in 1/16 pixel.
   - MSAA was not excluded for specialized shaders. The rule is now off under MSAA.
3. **A fixed depth push left dark dots on the logo's bevels.** Per-frame captures
   of the logo animation showed a dotted dark line where a bevel meets the front
   face, in the corrected build and in session 232's build. A gap-filling pixel of
   the bevel won against the face's pixel. The push is now one pixel's depth change
   of the gap-filling pixel's own triangle (`max(|ddx_fine(z)|, |ddy_fine(z)|)`),
   at least 1/65536.
4. **Other review points applied:** fine derivatives for the barycentric
   extrapolation; pixels with non-finite barycentrics are dropped (conservative
   rasterization tier 2 and up does not cull zero-area triangles);
   `OGRE_UBERSHADERS_ONLY=1` (new) reaches both the display renderer and the RDRAM
   write-back renderer (`rt64_state.cpp`).

5. **The intermittent boot crash is fixed** (`docs/rt64-findings.md` §2.8). The
   faulting instruction (`exe+0x10BA7C0`) was matched by its bytes to the inlined
   byte-swap loop of `Framebuffer::copyRAMToNativeAndChanges`. Antigravity found the
   path: `workload.viFbSize` is written at the end of `State::fullSync`, so the State
   and the workload thread sized framebuffers from different VI heights, and the
   workload thread read past the rows the State stored. A probe that restored the old
   heights logged a short read on 10 of 10 boots (240 rows requested, 239 stored);
   with the latch, 30 boots show 0 short reads and 0 crashes. Reads are now bounded
   by the stored size and logged.
6. **`OGRE_CAPTURE_TARGET` works on D3D12** (§2.9): the copy uses the target's
   format and a 256-byte row pitch. A boot wrote 35 files with no crash.
7. **The TMEM row skip is fixed** (§2.10): `+=` became `=`, and the skip is limited to
   strides where it is exact. A research agent checked Antigravity's three
   texture-load leads against angrylion and parallel-rdp; this was the only real one.

## Evidence

Logo, every present of scene `0x0A` from present 600 to the title, frames 640-780
(`debug/out/session227/q/dots.py`: white seam pixels are near-white pixels with
saturated colour on both sides; isolated dark pixels are darker than all four
neighbours by more than 30). Seam counts include the gold rings' specular
highlights, which the detector also flags.

| build | seam px | isolated dark px |
|---|---|---|
| rule off (`OGRE_CONSERVATIVE_RASTER=0`) | 231 | 752 |
| session 232 (MSAA pattern, push 1/4096) | 35 | 1275 |
| RDP pattern, push 1/32768 | 86 | 1153 |
| RDP pattern, push 1/4096 | 85 | 1161 |
| RDP pattern, per-pixel push (no floor) | 80 | 746 |
| final (per-pixel push, floor 1/65536) | 82 | 808 |
| final, `OGRE_UBERSHADERS_ONLY=1` | 82 | 807 |

Load Game right page, thin dark pixels at 960x720 (`lg-count.py`):

| build | count |
|---|---|
| final | 333 |
| final, `OGRE_UBERSHADERS_ONLY=1` | 333 |
| final, `OGRE_UBERSHADERS_ONLY=1 OGRE_CONSERVATIVE_RASTER=0` | 711 |
| final, `OGRE_CONSERVATIVE_RASTER=0` | 711 |

333 is the page's own text and ornaments. The count stays 333 with the `AA_EN`
condition, so the page's draws have `AA_EN` set. Scene `0x0A` starts at 11.0 s with
and without the rule.

## Verification

All runs `OGRE_NO_AUDIO=1` on `build-dist` (D3D12, RTX 4090). `lg-run.sh` (Load
Game), `q/every.sh` (every present of the logos), `q/seams.py` and `q/dots.py`
under `debug/out/session227/`.

## Probes

`probe233` in `tools/RT64/src/render/rt64_raster_shader.cpp`
(`OGRE_PROBE233_OLDPAT`, `OGRE_PROBE233_PUSH`) for the pattern and push A/B, and in
`src/hle/rt64_state.cpp` and `src/hle/rt64_workload_queue.cpp`
(`OGRE_PROBE233_NO_LATCH`) for the boot-crash A/B. Removed;
`rg probe233 tools/RT64` is empty, and the final binary was rebuilt after.

## Files changed

- `patches/rt64-ob64.patch`: `CMakeLists.txt`, `src/shaders/RasterPS.hlsl`,
  `src/render/rt64_raster_shader.{h,cpp}`, `src/render/rt64_framebuffer_renderer.cpp`,
  `src/hle/rt64_workload_queue.cpp`, `src/hle/rt64_state.{h,cpp}`,
  `src/hle/rt64_workload.{h,cpp}`, `src/hle/rt64_framebuffer.{h,cpp}`,
  `src/hle/rt64_present_queue.cpp`, `src/hle/rt64_rdp.cpp`.
- `docs/rt64-findings.md` §2.7-2.10, `docs/guides/env-knobs.md`, `docs/DECISIONS.md`,
  `PLAN.md`, this handoff.

## Open

- The mission map's edge pixels (region borders, icon outlines) change with the
  rule and have not been compared with parallel-RDP.
- A decal (`ZMODE_DEC`) drawn over a gap-filling pixel can fail RT64's coplanar
  test, because that pixel's depth is pushed back.
- Vulkan and Metal keep centre sampling. Raytraced draws are not covered.
- `plume_d3d12.cpp` ignores the `HRESULT` of `CreateGraphicsPipelineState`
  (upstream); a failed coverage pipeline would not fall back.
- `FramebufferManager::uploadRAM` reads `fb->height` rows from RDRAM without a bound
  (upstream). Other short-handle paths into `readChangeFromStorage` are bounded and
  logged, not removed.
- The RetroArch screen-validation kit (`debug/out/session227/ref/`) is not yet in the
  `test-harness` branch.
