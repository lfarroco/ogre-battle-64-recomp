# Handoff — session 232 (2026-12-13): sub-pixel gaps between triangles

Session 232 handoff — RT64 now emulates the RDP coverage rule for 3D triangles on D3D12, which removes the Quest logo's white seams and the Load Game book's dark dashes.

## Goal

The developer reported two rendering defects after the session 231 play test:

- the Load Game book's pages "still have those black random pixels";
- the "Q" in the opening (the Quest logo in the boot publisher stills, scene
  `0x0A`) shows white pixels that the real opening does not, and many emulators
  show the same white pixels.

## Result

Both defects are one mechanism: sub-pixel gaps between neighbouring triangles.
The RDP writes a pixel when any of its sub-pixel sample points is inside a
triangle; a GPU writes it only when the pixel centre is inside. RT64 now emulates
the RDP rule for 3D triangles on D3D12 (`OGRE_CONSERVATIVE_RASTER`, default mode
2). Both screens match parallel-RDP at 1x after the change.

## Reference captures

The reference is RetroArch 1.22.2 with `mupen64plus_next_libretro.dll`,
parallel-RDP and parallel-RSP at 1x, VI filters at their defaults, run from
copies of the developer's RetroArch configuration (audio off,
`config_save_on_exit` off). A local driver (`debug/out/session227/ref/refcap.py`,
not committed) reads the dispatcher scene (`0x800E810E`) and the VI counter
(`0x800C4BCC`) through RetroArch's `READ_CORE_MEMORY` network command, presses
pad buttons through the network remote-pad port, pauses at a game state and
takes a `SCREENSHOT`. Captures are anchored on game state, not on frame counts:
RetroArch's `--max-frames` screenshots landed on the wrong screen twice because
the game runs about 3x faster than real time there. A battery image becomes a
mupen64plus_next `.srm` by placing the byteswapped SRAM at `0x20800` of a
`0x48800`-byte file in `saves/Mupen64Plus-Next/`. RetroPad B is the N64 A button.

## Evidence

Load Game (scene `0x12`, `assets/saves/world-map-sombra1.sav`, 1x, the session
230 dark-pixel counter over the right page):

| run | thin dark pixels |
|---|---|
| port, centre sampling | 711 |
| port, `OGRE_NOP_RECT=any` (every `G_TEXRECT` removed) | 567 |
| port, 4x or 8x MSAA | 333 |
| port, vertex X/Y quantized to quarter pixels in `RSPProcessCS.hlsl` | 582 |
| port, mode 2 | 333 |
| port, mode 2 with `OGRE_NOP_RECT=any` | 0 |
| port at 2x, centre sampling / mode 2 / mode 2 with `OGRE_NOP_RECT=any` | 726 / 333 / 0 |

333 is the count of thin dark strokes in the page's own text and ornaments; with
the rectangles removed the bare page reads 0. The dashes survive the removal of
every `G_TEXRECT`, so the page mesh draws them. With 8x MSAA they become faint
lines along the seams between the page's vertical strips. Quarter-pixel snapping
only reduces them, so the gaps are wider than the RSP's rounding. parallel-RDP
draws the same page with no dashes, and the mode 2 capture matches it.

Quest logo: the port draws a 1 px white line along the left edge of the red and
the yellow Q where the front face meets the bevel. parallel-RDP draws none. Plain
conservative rasterization (mode 1) removes the line and thickens the bevel edges
(a doubled line inside the yellow Q). Mode 2 removes the line without the
thickening.

Regression check, mission scene `0x03` from `assets/saves/suspend-mission1.sav`:
the first mode 2 build used screen-space (`noperspective`) barycentrics and
darkened the terrain (green mean over a fixed region 109 to 100, stable across
frames). The terrain's large triangles are clipped at the near plane, where
screen-space barycentrics of the original triangle are wrong, so centre-covered
pixels were discarded. Perspective-correct barycentrics restore 108 to 110. The
remaining difference against centre sampling is 1 px borders between terrain
regions, the NOTE box edge and icon outlines. A parallel-RDP capture of the same
view was not obtained (the mission's note waits for a button the driver did not
deliver), so those border pixels are not yet checked against the reference.

Antigravity (`agy`, Gemini 4 Neon High, read-only) reviewed the RT64 source for
both defects. It found no conservative rasterization, coverage or VI
anti-aliasing emulation in RT64, ranked centre sampling first for the Quest
seams, and listed TMEM and texture-coordinate candidates for the page. The
`OGRE_NOP_RECT` and MSAA runs above rule its texture candidates out for the page.

## The change

`patches/rt64-plume-ob64.patch`:

- `plume_render_interface_types.h`: `RenderDeviceCapabilities::conservativeRasterization`
  and `::barycentrics`; `RenderGraphicsPipelineDesc::conservativeRasterEnabled`.
- `plume_d3d12.cpp`: query `D3D12_FEATURE_D3D12_OPTIONS.ConservativeRasterizationTier`
  and `D3D12_FEATURE_D3D12_OPTIONS3.BarycentricsSupported`; set
  `RasterizerState.ConservativeRaster` from the pipeline description.

`patches/rt64-ob64.patch` (`src/render/rt64_raster_shader.{h,cpp}`):

- `RasterShader::n64CoverageMode` picks the mode per shader description:
  `OGRE_CONSERVATIVE_RASTER` (default 2), DXIL only, both capabilities required.
  Copy mode, rectangles, decals (`ZMODE_DEC`), coverage-wrap and blended draws
  keep centre sampling; a blended fringe would be blended twice along every
  shared edge.
- Mode 2 adds `SV_Barycentrics` to the generated pixel shader, keeps a pixel when
  its centre or one of the 8 sample points of RT64's N64-aligned MSAA pattern is
  inside the triangle, and, on pipelines that test or write depth, writes
  `SV_Depth` 1/4096 behind the interpolated depth for a pixel whose
  centre is outside. Such a pixel fills a gap and loses to any surface that covers
  the pixel centre.
- The run log prints `[RT64] N64 coverage: mode … requested, conservative
  rasterization …, barycentrics …, DXIL …` once.
- `SV_DepthGreaterEqual` (conservative depth, which would keep early depth
  rejection) failed: the process ended with `0xC0000409` when the first such
  pipeline was built (entering scene `0x12`, and during the Quest logo), with no
  error line and no crash report. The shader writes `SV_Depth`.

Vulkan and Metal compile the raster shaders ahead of time and keep centre
sampling.

## Verification

- `build-dist` (clang-cl, D3D12) builds; every run above used it. The final
  build, with mode 2 as the default: Load Game 333 (text and ornaments only),
  0 with `OGRE_NOP_RECT=any`, 711 with `OGRE_CONSERVATIVE_RASTER=0`; the Quest
  logo has no seam; the mission terrain reads 108 to 110 with the mode on and off.
- `tools/patchcheck.py`: both RT64 patches describe their trees.
  `patches/n64recomp-ob64.patch` reports drift in `tools/N64Recomp/src/main.cpp`;
  that drift predates this session.
- `make web` was not run: there is no Emscripten on this machine, and the change
  touches no file in the browser build.

## Experiments and probes

No probe touched generated code. Two experiments edited the vendored RT64 tree
and were reverted before the final change: quarter-pixel vertex quantization in
`src/shaders/RSPProcessCS.hlsl` (restored with `git checkout`), and the first
conservative-rasterization edits tagged `experiment232` (restored from copies
taken before the edit; `grep -r experiment232 tools/RT64/src` is empty).

## Other findings

- `OGRE_CAPTURE_TARGET` on its own removes the D3D12 device on the first present
  (`0x887A0005`), then the run crashes. The RT64 patch copies the render target
  into a readback buffer through an `R8G8B8A8_UNORM` footprint while the target
  is `R16G16B16A16_UNORM` (`rt64_present_queue.cpp`, the OGRE diagnostic block).
- An intermittent boot crash: two runs ended at about 1 s (after display list 4)
  with an access violation in `ogrebattle64.exe` (`+0x10BA370` in one binary,
  `+0x10BA7C0` in the next), reading far outside RDRAM (`0x23D36E84000` with RDRAM
  at `0x23BA0330000`). One run had `OGRE_FB_GPU_COPY=0` and the coverage change
  off, the other had the coverage change on, so neither setting is the cause. The
  Release build has no PDB, so the address is not symbolized. Not investigated
  further.
