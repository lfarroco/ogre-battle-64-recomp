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
(`OGRE_PROBE233_OLDPAT`, `OGRE_PROBE233_PUSH`) for the pattern and push A/B. Removed;
`rg probe233 tools/RT64` is empty, and the final binary was rebuilt after.

## Files changed

- `patches/rt64-ob64.patch`: `CMakeLists.txt`, `src/shaders/RasterPS.hlsl`,
  `src/render/rt64_raster_shader.{h,cpp}`, `src/render/rt64_framebuffer_renderer.cpp`,
  `src/hle/rt64_workload_queue.cpp`, `src/hle/rt64_state.cpp`.
- `docs/rt64-findings.md` §2.7, `docs/guides/env-knobs.md`, `docs/DECISIONS.md`,
  `PLAN.md`, this handoff.

## Open

- The mission map's edge pixels (region borders, icon outlines) change with the
  rule and have not been compared with parallel-RDP.
- A decal (`ZMODE_DEC`) drawn over a gap-filling pixel can fail RT64's coplanar
  test, because that pixel's depth is pushed back.
- Vulkan and Metal keep centre sampling. Raytraced draws are not covered.
- `plume_d3d12.cpp` ignores the `HRESULT` of `CreateGraphicsPipelineState`
  (upstream); a failed coverage pipeline would not fall back.

## Follow-up, 2026-12-22 (pull request 36 review)

Two corrections, and a D3D12 run of the final shaders on an RTX 4090. The branch
is rebased onto `3f2aee3`.

- The submitted commit declared `SV_Barycentrics` as `noperspective` in
  `generateShaderText` and in `RasterPS.hlsl`, against this handoff and
  session 232's. Both now use the default perspective-correct interpolation.
- `n64CoverageMode` logged once through a plain `static bool` that the render
  thread and the shader compilation threads both wrote. It is a
  `std::atomic<bool>` with `exchange`.

Mission terrain, `assets/saves/suspend-mission1.sav`, the "Losing condition" note
over Zemio, green mean over the top 72 % of a 960x720 capture:

| build | rule applied to | green mean |
|---|---|---|
| `OGRE_CONSERVATIVE_RASTER=0` | nothing | 108.9 |
| `noperspective` | `AA_EN` draws | 108.7 |
| perspective-correct (final) | `AA_EN` draws | 108.7 |
| perspective-correct, `OGRE_UBERSHADERS_ONLY=1` | `AA_EN` draws | 108.7 |
| `noperspective`, probe | draws with and without `AA_EN` | 103.8 |
| perspective-correct, probe | draws with and without `AA_EN` | 109.2 |

The grass draws have no `AA_EN`. The condition added in this session therefore
hides the `noperspective` fault in this view and does not remove it.

Final shaders, same counters as the tables above:

| screen | rule off | final | final, `OGRE_UBERSHADERS_ONLY=1` |
|---|---|---|---|
| Quest logo, seam px / isolated dark px, frames 640-780 | 231 / 752 | 82 / 807 | 82 / 807 |
| Load Game right page, thin dark px | 711 | 333 | 333 |

All runs set `OGRE_NO_AUDIO=1`. The probe was `PROBE36_NOAA` and `PROBE36_NP` in
`tools/RT64/src/render/rt64_raster_shader.cpp`. It is removed, and
`grep -r PROBE36 tools/RT64/src` is empty.
