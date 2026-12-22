# RT64 and Plume engineering findings

This document is a factual engineering record of bugs, hardware-accuracy fixes, and build or configuration gaps found in RT64 and Plume during the Ogre Battle 64 PC port. Upstream RT64 does not accept AI-authored contributions, so these findings are recorded here for human maintainers and reference.

All patch hunks, file paths, and line numbers are verified against `patches/rt64-ob64.patch`, `patches/rt64-plume-ob64.patch`, and the repository tree at commit `babe5ba`.

---

## 1. Plume bugs and missing backend paths

### 1.1 D3D12 `copyTextureRegion` null pointer dereference on texture-to-buffer readback

- **Patch:** `patches/rt64-plume-ob64.patch` (`plume_d3d12.cpp`, `D3D12CommandList::copyTextureRegion`)
- **Sessions:** [HANDOFF-2026-09-27-session107.md](HANDOFF-2026-09-27-session107.md), [HANDOFF-2026-09-30-session113.md](HANDOFF-2026-09-30-session113.md)
- **Root cause:** `D3D12CommandList::copyTextureRegion` unconditionally called `setSamplePositions(dstLocation.texture)` before `d3d->CopyTextureRegion`. When the destination is a `RenderTextureCopyType::PLACED_FOOTPRINT` buffer (texture-to-buffer GPU readback), `dstLocation.texture` is `nullptr`. In release builds where the assert inside `setSamplePositions` is compiled out, this caused an access violation reading address `0x6C` on the first presented-frame readback.
- **Fix:** Guard `setSamplePositions(dstLocation.texture)` with `if (dstLocation.texture != nullptr)`.

### 1.2 Metal `copyTextureRegion` missing texture-to-buffer readback

- **Patch:** `patches/rt64-plume-ob64.patch` (`plume_metal.cpp`, `MetalCommandList::copyTextureRegion`)
- **Root cause:** `MetalCommandList::copyTextureRegion` implemented buffer-to-texture and texture-to-texture copies, and fell into the texture-to-texture `else` branch for `dstLocation.type == PLACED_FOOTPRINT` with `srcLocation.type == SUBRESOURCE`. `RenderBufferDesc::ReadbackBuffer` consumers (presented-frame screenshots and render-target readback) hit `assert(dstTexture != nullptr)`.
- **Fix:** Add an `else if (dstLocation.type == RenderTextureCopyType::PLACED_FOOTPRINT && srcLocation.type == RenderTextureCopyType::SUBRESOURCE)` branch that resolves the source `MTL::Texture *` via `ExtendedRenderTexture::getTexture()` (covering both `MetalTexture` and `MetalDrawable` swap-chain textures), computes `bytesPerRow` and `bytesPerImage` from `dstLocation.placedFootprint`, and dispatches `activeBlitEncoder->copyFromTexture(...)`.

### 1.3 Metal `MAX_CLEAR_RECTS = 16` cap vs D3D12 and Vulkan

- **Files:** `tools/RT64/src/contrib/plume/plume_metal.h` (`MAX_CLEAR_RECTS = 16`), `tools/RT64/src/contrib/plume/plume_metal.cpp` (`MetalCommandList::clearColor`, `MetalCommandList::clearDepthStencil`), `tools/RT64/src/contrib/plume/plume_d3d12.cpp` (`D3D12CommandList::clearColor`), `tools/RT64/src/contrib/plume/plume_vulkan.cpp` (`VulkanCommandList::clearColor`), `app/src/renderer.cpp`
- **Commit:** `a42a54c`
- **Root cause:** Both `D3D12CommandList::clearColor` and `VulkanCommandList::clearColor` collect arbitrary numbers of rectangles into a `thread_local std::vector` (`D3D12_RECT` / `VkClearRect`). `MetalCommandList::clearColor` and `MetalCommandList::clearDepthStencil` allocate fixed stack arrays sized to `MAX_CLEAR_RECTS = 16` (`simd::float4 clearColors[MAX_CLEAR_RECTS]`, `float clearDepths[MAX_CLEAR_RECTS]`) and assert `clearRectsCount <= MAX_CLEAR_RECTS`. Any caller issuing more than 16 partial clear rectangles in one call succeeds on D3D12 and Vulkan and aborts or overflows on Metal.
- **Workaround in port:** `app/src/renderer.cpp` batches `clearColor` rectangles in chunks of at most 16 when rendering the speed badge in the `SetRenderHooks` present-pass callback.

---

## 2. RT64 RDP and shader hardware-accuracy fixes

### 2.1 `RDP::fillRect` scissor clipping

- **Patch:** `patches/rt64-ob64.patch` (`src/hle/rt64_rdp.cpp`, `RDP::fillRect`)
- **Session:** [HANDOFF-2026-10-16-session150.md](HANDOFF-2026-10-16-session150.md)
- **Root cause:** On N64 RDP hardware, `G_FILLRECT` is clipped by the active scissor rectangle. RT64 translates `G_CYC_FILL` rectangles into backend clear calls, which bypass hardware scissor testing. Without intersecting the fill rectangle against `scissorRectStack[scissorStackSize - 1]` in `RDP::fillRect`, a full-screen `G_FILLRECT` issued under a letterbox scissor (scene `0x0B` attract story, rows `18..193`) overwrote the entire 320x240 framebuffer with olive instead of leaving the letterbox bars black as ParaLLEl-RDP does.
- **Fix:** Intersect `(ulx, uly, lrx, lry)` with the top of `scissorRectStack` when non-null, returning early if the intersection is empty.

### 2.2 AMD Metal `Blender::run` single-return ubershader miscompilation

- **Patch:** `patches/rt64-ob64.patch` (`src/shared/rt64_blender.h`, `Blender::combineCycleCount`, `Blender::fromInputPM`, `Blender::fromInputA`, `Blender::fromInputB`, `Blender::runCycle`, `Blender::run`)
- **Session:** [HANDOFF-2026-12-07-session221.md](HANDOFF-2026-12-07-session221.md)
- **Root cause:** SPIRV-Cross lowered `Blender::run`'s multiple early `return` statements into a `do { ... break; } while (false);` block inside `RasterPSDynamic.hlsl.metal`. On the AMD Radeon Pro 560X Metal backend, that control flow with nested `switch` statements miscompiled `G_CYC_1CYCLE` + `FORCE_BL` + `blenderInputs = 0x0050` draws (`P=CC, M=FB, A=CC_A, B=1-A`), returning `finalAlpha = 1.0` instead of `combinerColor.a = 0.0`. Because specialized pipelines (`RasterPSSpecConstant`) constant-fold `OtherMode` via Metal function constants, the defect appeared as a 1–3 frame green border on a sprite's first appearance and persisted on every frame under `ubershadersOnly` (14,904 `(0, 132, 0)` pixels per title frame).
- **Fix:** Rewrite `Blender::run` as a single-return function assigning `outColor`, fold the two `runCycle` calls into one `[loop]` over `combinerCycles`, initialize `passthroughInput = PM_CC_OR_BLENDER`, replace early `return` in `runCycle` with `if`/`else`, and convert `combineCycleCount`/`fromInputPM`/`fromInputA`/`fromInputB` from `switch` statements to ternary expressions. This eliminates the `do { ... break; } while (false);` wrapper in the generated MSL. Note: `tools/RT64/CMakeLists.txt` lists only the top-level `.hlsl` file in `DEPENDS` for `.spv` targets, so `src/shaders/RasterPS.hlsl` must be touched when editing `src/shared/rt64_blender.h` during incremental builds.

### 2.3 S2DEX and S2DEX2 2D object commands

- **Patch:** `patches/rt64-ob64.patch` (`src/gbi/rt64_gbi_s2dex.h`, `src/gbi/rt64_gbi_s2dex.cpp`, `src/gbi/rt64_gbi_s2dex2.h`, `src/gbi/rt64_gbi_s2dex2.cpp`, `src/hle/rt64_rsp.h`)
- **Session:** [HANDOFF-2026-09-15-session51.md](HANDOFF-2026-09-15-session51.md)
- **Root cause:** Upstream RT64 did not map `G_OBJ_MOVEMEM`, `G_OBJ_SPRITE`, `G_OBJ_RECTANGLE`, or `G_OBJ_RECTANGLE_R` in S2DEX or S2DEX2, and its `objLoadTxSprite`, `objLoadTxRect`, and `objLoadTxRectR` handlers ended in `assert(false)`. Ogre Battle 64 draws its 320x240 njpeg backgrounds as 300 16x16 macroblocks using S2DEX2 (`0x800A5110`) `G_OBJ_MOVEMEM` (`0xDC`, sub-matrix index `2`) and `G_OBJ_RECTANGLE_R` (`0xDA`), so every macroblock loaded into TMEM was never drawn.
- **Fix:** Add `objMtx` state to `RSP::S2D` (initialized to identity on `reset`/`resetFromLoad`), decode big-endian `uObjMtx`, `uObjSubMtx`, and `uObjSprite` from RT64's host-order 32-bit RDRAM words, implement `objMoveMem`, `objSprite`, `objRectangle`, `objRectangleR`, and `drawObjRectangle` (programming `G_TX_RENDERTILE` and issuing `rdp->drawTexRect`), wire the `objLoadTx*` handlers to `drawObjRectangle`, and map the S2DEX (`0x03`, `0x04`, `0x05`, `0xB2`) and S2DEX2 (`0x01`, `0x02`, `0xDA`, `0xDC`) opcodes. Note: `uObjMtx` rotation terms are read but not applied because `drawTexRect` is axis-aligned; `G_OBJ_RECTANGLE_R` cannot rotate.

### 2.4 YUV16 `LOADTILE` de-interleaving, raw-TMEM hashing, and `G_SETCONVERT` matrix decoding

- **Patch:** `patches/rt64-ob64.patch` (`src/hle/rt64_rdp.h`, `src/hle/rt64_rdp.cpp`, `src/common/rt64_tmem_hasher.h`, `src/shaders/RasterPS.hlsl`, `src/shaders/TextureDecoder.hlsli`, `src/shaders/TextureSampler.hlsli`)
- **Sessions:** [HANDOFF-2026-09-15-session51.md](HANDOFF-2026-09-15-session51.md), [reference/gbi.md](reference/gbi.md)
- **Root cause:** On N64 RDP hardware, a `G_IM_FMT_YUV` / `G_IM_SIZ_16b` `LOADTILE` de-interleaves `[U, Y_even, V, Y_odd]` words into both halves of TMEM: one luma byte per texel in the upper half (`| 0x800`) and one `U/V` pair per two texels in the lower half, both at the tile's row stride with the odd-row 64-bit word XOR (`^ 4`). RT64's linear `loadToTMEMCommon` did not de-interleave YUV16 tiles, `TMEMHasher::requiresRawTMEM` did not force YUV16 onto the raw-TMEM path, and `TextureDecoder.hlsli` had no YUV16 texel fetcher or `G_SETCONVERT` matrix decode.
- **Fix:**
  - Add `RDP::loadYUVTileToTMEM` in `src/hle/rt64_rdp.cpp` and dispatch to it from `RDP::loadTileOperation` when `fmt == G_IM_FMT_YUV && siz == G_IM_SIZ_16b`.
  - Return `true` from `TMEMHasher::requiresRawTMEM` (`src/common/rt64_tmem_hasher.h`) for YUV16 tiles so both TMEM halves are preserved for raw-TMEM sampling.
  - Thread `instanceRDPParams[instanceIndex].convertK[0..3]` through `RasterPS.hlsl` and `TextureSampler.hlsli` into `sampleTMEMWithConvert` / `sampleTMEMYUV16` (`src/shaders/TextureDecoder.hlsli`), sign-extending the 9-bit `k0..k3` fields and applying the hardware `2*K + 1` scaling (`R = Y + K0*V'`, `G = Y + K1*U' + K2*V'`, `B = Y + K3*U'`, falling back to `k0=175, k1=469, k2=423, k3=222` when unprogrammed).

### 2.5 Stale framebuffer tile-copy reuse checks in `checkRegionsTMEM` and `loadTileOperation`

- **Patch:** `patches/rt64-ob64.patch` (`src/hle/rt64_framebuffer.h`, `src/hle/rt64_framebuffer.cpp`, `src/hle/rt64_framebuffer_manager.cpp`, `src/hle/rt64_rdp.cpp`, `src/hle/rt64_state.cpp`)
- **Sessions:** [HANDOFF-2026-10-11-session134.md](HANDOFF-2026-10-11-session134.md), [HANDOFF-2026-10-12-session136.md](HANDOFF-2026-10-12-session136.md)
- **Root cause:** When a texture load overlaps an address range previously registered as a framebuffer (for example, a depth buffer or an earlier scene's colour buffer whose heap range the game later reuses for CPU-built sprite bitmaps), RT64 served a GPU framebuffer tile copy instead of reading RDRAM. Three failure cases occurred in Ogre Battle 64, painting character sprite parts flat black:
  1. `RDP::loadTileOperation` created a tile copy without verifying that the framebuffer's RDRAM range still matched `fb->RAMHash` (the game had overwritten that memory with the CPU).
  2. `FramebufferManager::checkRegionsTMEM` accepted a tile copy whose `fbTile` lay outside `copyFb->lastWriteRect`, sampling unwritten GPU target memory.
  3. `FramebufferManager::checkRegionsTMEM` accepted a tile copy from a leftover framebuffer written in an earlier workload, even when that framebuffer was not rendered in the current workload.
- **Fix:**
  - Track `Framebuffer::lastWriteWorkload` (set to `framebufferManager.getUsedTimestamp()` when a colour or depth framebuffer is submitted in `State::submitFramebufferPair`).
  - In `RDP::loadTileOperation`, verify `fb->RAMBytes > 0 && XXH3_64bits(&state->RDRAM[fb->addressStart], fb->RAMBytes) == fb->RAMHash` before accepting `couldMakeTile`.
  - In `FramebufferManager::checkRegionsTMEM`, require `copyFb->lastWriteRect.fullyInside(tileRect)` and `copyFb->lastWriteWorkload == usedTimestamp` before serving a tile copy, falling back to RDRAM otherwise.

### 2.6 Confirmed `F3DEX2 2.08` microcode hashes

- **File:** `tools/RT64/src/gbi/rt64_gbi.cpp` (lines 213 and 229, marked `// Needs confirmation.`)
- **Sessions:** [HANDOFF-2026-09-15-session51.md](HANDOFF-2026-09-15-session51.md), [HANDOFF-2026-09-17-session64.md](HANDOFF-2026-09-17-session64.md), [HANDOFF-2026-10-25-session192.md](HANDOFF-2026-10-25-session192.md), [reference/gbi.md](reference/gbi.md)
- **Finding:** Ogre Battle 64 (USA, Rev A) uses both microcodes in retail display lists and confirms both `// Needs confirmation.` entries in `rt64_gbi.cpp`:
  - `0xCF55FAE288BFE48D` over `0x1390` text bytes (`0x8009F540`, ROM `0x2F940`) is `F3DEX2_FIFO_2_08` (used by the map and most scenes).
  - `0x4C12DAE0534D7135` over `0x1390` text bytes (`0x800A08D0`) is `F3DEX2_NON_FIFO_2_08` (used by mission scene `0x03`, where `NoN` disables near-depth clipping).

### 2.7 RDP coverage rule: sub-pixel gaps between triangles

- **Patch:** `patches/rt64-ob64.patch` (`src/render/rt64_raster_shader.cpp`: `RasterShader::n64CoverageMode`, `generateShaderText`, `createPipeline`, the `RasterShaderUber` coverage variant; `src/shaders/RasterPS.hlsl` built as `RasterPSDynamicN64` with `-D N64_COVERAGE` in `CMakeLists.txt`; `src/render/rt64_framebuffer_renderer.cpp`: ubershader pipeline choice; `src/hle/rt64_workload_queue.cpp` and `rt64_state.cpp`: `OGRE_UBERSHADERS_ONLY`) and `patches/rt64-plume-ob64.patch` (`plume_d3d12.cpp`: capability query and `RasterizerState.ConservativeRaster`; `plume_render_interface_types.h`: `RenderDeviceCapabilities::conservativeRasterization`/`barycentrics`, `RenderGraphicsPipelineDesc::conservativeRasterEnabled`)
- **Sessions:** [HANDOFF-2026-12-13-session232.md](HANDOFF-2026-12-13-session232.md), [HANDOFF-2026-12-13-session233.md](HANDOFF-2026-12-13-session233.md)
- **Hardware rule:** The RDP computes 8 coverage samples per pixel: 4 subscanlines at y + 0, 1/4, 1/2 and 3/4, with samples at x + 0 and 1/2 on even subscanlines and x + 1/4 and 3/4 on odd ones (angrylion-rdp-plus `coverage.c`, `compute_cvg_noflip`: `fmask = 0xa >> (i & 1)`, quarter-pixel columns from `leftcvghex`/`rightcvghex`). The blender writes a pixel when `antialias_en ? curpixel_cvg : curpixel_cvbit` is non-zero (`blender.c`, `blender_1cycle` and `blender_2cycle_cycle0`); `cvbit` is bit 7 of the mask, the first sample at (x, y). RT64's half-pixel offset (`rt64_framebuffer_renderer.cpp`, `halfPixelOffset`) puts the GPU pixel centre on (x, y), so centre sampling matches a draw without `AA_EN`. A draw with `AA_EN` writes a pixel when any sample is covered, and a GPU leaves it unwritten when the centre is not.
- **Defect:** Where two neighbouring triangles of an `AA_EN` mesh leave a gap narrower than a pixel, the GPU leaves the pixels whose centre falls in the gap unwritten and the background shows through. The boot Quest logo (scene `0x0A`) draws 1 px white lines along the red and yellow Q's bevels; the Load Game book (scene `0x12`) draws scattered dark 1 px dashes on its right page. parallel-RDP (RetroArch mupen64plus_next, 1x) draws neither.
- **Evidence:** With every `G_TEXRECT` removed (`OGRE_NOP_RECT=any`) the dashes stay on the bare page (567 thin dark pixels at 1x), so the page mesh draws them. 8x MSAA turns them into faint lines at the page strips' seams. Quantizing vertex positions to the RSP's quarter-pixel grid only reduces them (711 to 582). The rule removes them (711 to 333 on the full page, which is the page's own text and ornaments; 567 to 0 on the bare page). Adding the `AA_EN` condition leaves 333, so the page's draws have `AA_EN` set.
- **Fix:** Mode 2 of `n64CoverageMode`, the default on D3D12 devices with conservative rasterization and `SV_Barycentrics`. It applies to draws with `AA_EN` that are not copy mode, rectangles, decals (`ZMODE_DEC`), coverage wrap or blended, and not under MSAA. Their triangles are rasterized conservatively, and the pixel shader keeps a pixel when one of the RDP's 8 samples is inside the triangle (perspective-correct barycentrics extrapolated with `ddx_fine`/`ddy_fine`). A pixel whose centre is outside writes its depth plus one pixel's depth change of its triangle (at least 1/65536), so it loses to a neighbouring surface within that distance. Pixels whose barycentrics are not finite are dropped: conservative rasterization (tier 2 and up) does not cull zero-area triangles. RT64 draws a call with the precompiled ubershader until its specialized shader is compiled; the ubershader has a variant with the same rule (`RasterPSDynamicN64`, four conservative pipelines). Without it the seams showed for one frame when the logo first appeared (session 233). `OGRE_UBERSHADERS_ONLY=1` draws every call with the ubershader, so a test can check that path. `OGRE_CONSERVATIVE_RASTER=0` restores centre sampling.
- **Rejected:** RT64's 8x MSAA sample pattern as the sample set (session 232): it spans 0 to 7/16 of a pixel instead of 0 to 3/4. A fixed depth push (1/4096 in session 232, 1/32768): the fringe of a bevel won against the face it meets and left dark dots on the Quest logo's bevels during the animation (frames 640 to 780: 1275 and 1153 isolated dark pixels against 752 with the rule off; the per-pixel push gives 746). Plain conservative rasterization (mode 1, a diagnostic for specialized shaders only) thickens the Q bevels. Screen-space (`noperspective`) barycentrics are wrong for the mission terrain's near-clipped triangles. The terrain's grass draws have no `AA_EN`, so the `AA_EN` condition hides the fault in that view. With the condition removed by a probe, `noperspective` darkens the grass (green mean 103.8 against 108.9 with the rule off) and perspective-correct barycentrics do not (109.2). The shaders use perspective-correct barycentrics so that an `AA_EN` draw clipped at the near plane is also correct.
- **Limits:** D3D12 only; Vulkan and Metal compile the raster shaders ahead of time and keep centre sampling. Raytraced draws are not covered. The depth push is a heuristic: hardware evaluates z at the covered sample and blends an edge pixel by coverage when the depths are within its `dz`. A decal (`ZMODE_DEC`) drawn over a gap-filling pixel can fail RT64's coplanar test. Above 1x the sample pattern applies per output pixel, so the rule closes gaps narrower than 3/4 of an output pixel. The barycentric extrapolation is first order. The mission map's edge pixels (region borders, icon outlines) change and have not been compared with parallel-RDP.

### 2.8 Boot crash: the workload thread read past the stored framebuffer rows

- **Patch:** `patches/rt64-ob64.patch` (`src/hle/rt64_state.{h,cpp}`: `ogreLatchedViHeight`; `src/hle/rt64_workload.{h,cpp}`: `ogreViHeight`; `src/hle/rt64_workload_queue.cpp`; `src/hle/rt64_framebuffer.{h,cpp}`: the `srcSize` bound; `src/hle/rt64_present_queue.cpp`: the scratch path passes its size)
- **Session:** 233 ([DECISIONS.md](DECISIONS.md))
- **Defect:** 2 of about 30 boots faulted about 1.7 s in, reading a page-aligned address past the heap (`0xC0000005`, host thread). The faulting loop is the vectorized `_byteswap_ulong` loop of `Framebuffer::copyRAMToNativeAndChanges`, inlined into `readChangeFromBytes` (found by matching the instruction bytes at `ogrebattle64.exe+0x10BA7C0` against `rt64_framebuffer.cpp.obj`; the Release exe has no PDB).
- **Root cause:** Session 81's `framebufferHeightForDisplay(drawnBottom, workload.viFbSize[1])` sized each framebuffer on both threads: the State thread while it processes the display list (it stores that many rows in `workload.fbStorage`) and the workload thread when it reads them back (`readChangeFromStorage`). `workload.viFbSize` is written only at the end of `State::fullSync`, and `Workload::reset` does not clear it, so the State used the value the ring slot held four workloads earlier (zero on a fresh slot) and the workload thread used the current one. Upstream RT64 sized both from `drawColorRect.bottom(true)` and had no such mismatch.
- **Evidence:** A probe that restored the old heights logged a short read on every one of 10 boots: 240 rows (153600 bytes) requested from 152960 stored, one 640-byte row past the data. The fault needs that row to cross the end of the storage vector's last page, which fits 2 crashes in 30 runs. With the latch: 0 short reads and 0 crashes in 30 boots.
- **Fix:** The State latches one VI height per workload on first use (`ogreLatchedViHeight`; a blanked VI keeps the last visible height, as `viFbSize` did) and both threads use it. `copyRAMToNativeAndChanges` takes the source size and never reads past it; a short source is logged as `[RT64] framebuffer 0x… read … row(s) …: … bytes needed, … available (short read n)` and its tail reads as zero. The bound also covers the other paths a review found that can still hand the workload thread a short handle: `storeRAM` stores `RAMBytes` from the previous workload, and the State's and workload thread's `readHeight` bookkeeping is separate.
- **Limit:** `FramebufferManager::uploadRAM` still reads `fb->height` rows from RDRAM without a bound (upstream).

### 2.9 `OGRE_CAPTURE_TARGET` removed the D3D12 device

- **Patch:** `patches/rt64-ob64.patch` (`src/hle/rt64_present_queue.cpp`)
- **Session:** 233 ([DECISIONS.md](DECISIONS.md))
- **Defect:** `OGRE_CAPTURE_TARGET` alone crashed the Windows build: the device was removed (`0x887A0005`) and the run faulted. The diagnostic copied the VI's source render target, which is `R16G16B16A16_UNORM`, through an `R8G8B8A8_UNORM` placed footprint. D3D12 requires the footprint's texel size to match the texture's; Metal, where the diagnostic was written, accepted it.
- **Fix:** The copy uses the target's own format and a row pitch aligned to 256 bytes, transitions the target back to `SHADER_READ` after the copy, and writes the file only on a present that recorded a copy (before, a skipped copy re-wrote the previous frame). The file keeps `tools/rt64_target.py`'s layout: tightly packed rows of 8-byte texels; a 4-byte texel is written with 4 zero bytes. `OGRE_CAPTURE_PRESENT` also aligns its row pitch to 256 bytes, so a window width that is not a multiple of 64 no longer breaks it.
- **Verification:** A boot with `OGRE_CAPTURE_TARGET` wrote 35 files with no crash; `tools/rt64_target.py` decodes them to the title scene.

### 2.10 TMEM row skip added the start address twice

- **Patch:** `patches/rt64-ob64.patch` (`src/hle/rt64_rdp.cpp`, `RDP::loadToTMEMCommon`, upstream code)
- **Session:** 233 ([DECISIONS.md](DECISIONS.md))
- **Defect:** For a load larger than TMEM, RT64 skips rows that a later row overwrites. It set `tmemAddressRow += (tmemAddressRow + tmemStride * rowsToSkip) & tmemMask`, which adds the start address twice: with a non-zero TMEM start every kept row landed `tmem` bytes too far, and the first word's byte address was not masked, so it could pass the 4 KiB TMEM array. The skip was also not exact for every stride: with a 24-byte stride and 16-byte rows, bytes 0-7 are written only by a skipped row.
- **Reference:** angrylion `tmem.c`, `get_tmem_idx`: `tbase = (line * t) & 0x1ff; tbase += tmem`. A research agent and both reviewers checked the line; the review also found that an RGBA32 load with a stride of 2048 bytes and an odd word count has an odd wrap period.
- **Fix:** `=` instead of `+=`, and the skip is taken only when rows fill their stride or the stride is a power of two of at most half the TMEM region.
- **Trigger:** `LOADTILE` with `tmem != 0` and more rows than fit in TMEM. libultra's `gDPLoadTextureTile` loads sized to fit TMEM never reach it. Not observed in Ogre Battle 64.
- **Rejected leads:** Antigravity's other two leads in the same file are not bugs: LOADBLOCK's `line` stride on a dxt carry matches angrylion and parallel-rdp, and LOADTILE's 4-bit `uls` truncation only matters for a 4-bit texture image, which the RDP cannot load.

---

## 3. Build and configuration gaps

### 3.1 Apple Silicon libc++ 21 `hlslpp` `labs()` missing `<stdlib.h>`

- **Files:** `app/CMakeLists.txt` (lines 197–210, 482–486), `tools/RT64/src/common/rt64_hlslpp.h`, `tools/RT64/src/contrib/hlslpp/include/hlsl++/platforms/scalar.h`
- **Root cause:** `rt64_hlslpp.h` defines `HLSLPP_SCALAR` for `__APPLE__ && __aarch64__`. The pinned `hlslpp` submodule's `scalar.h` calls `labs()` while including only `<math.h>` and `<stdint.h>`. Starting with libc++ 21, `<math.h>` no longer transitively includes `<stdlib.h>`, so `rt64_projection.cpp` and any app translation unit including `hlslpp` fail with `use of undeclared identifier 'labs'`.
- **Workaround in port:** `app/CMakeLists.txt` passes `-include stdlib.h` to `rt64` and the app target on `APPLE`. Upstream `hlslpp` no longer calls `labs()`, so updating the `hlslpp` submodule in RT64 resolves this.

### 3.2 `enhancementConfig.rect.fixRectLR` snapping 1-px-inset UI glyphs

- **Files:** `app/src/renderer.cpp` (lines 1403–1425), `tools/RT64/src/hle/rt64_rdp.cpp` (`RDP::drawRect`)
- **Session:** [HANDOFF-2026-09-25-session101.md](HANDOFF-2026-09-25-session101.md)
- **Root cause:** `EnhancementConfiguration::Rect::fixRectLR` defaults to `true`. In `RDP::drawRect`, when `abs(scissorRect.lrx - lrx) <= 4 && ulx < scissorRect.lrx`, RT64 snaps `lrx` to `scissorRect.lrx` to hide 1-px under-draws on full-screen backgrounds. In Ogre Battle 64's Organize Screen (scene `0x06`, display list `0x80257E50`), the rightmost 6x7-px stat digit sits 1 px inside the panel scissor (`lrx = 1176`, `scissorRect.lrx = 1180`, `dsdx = 1024`). Snapping widened the glyph rectangle to 7 px, causing the seventh pixel to sample column 0 of the next 6-texel cell on the 64x64 CI4 font sheet (`0x801FFCF8`).
- **Workaround in port:** `app/src/renderer.cpp` sets `app_->enhancementConfig.rect.fixRectLR = false` and calls `app_->updateEnhancementConfig()` after `app_->setup(...)` (`OGRE_RECT_LR_FIX=1` restores the default for A/B testing).

### 3.3 `upscale2D = ScaledOnly` 1-texel seam slivers on stretched `G_TEXRECT`s

- **Files:** `app/src/renderer.cpp` (lines 400–423), `tools/RT64/src/shaders/RasterPS.hlsl` (`lowResUV`)
- **Session / Commit:** [HANDOFF-2026-11-02-session213.md](HANDOFF-2026-11-02-session213.md), `8f9c355`
- **Root cause:** Under `UserConfiguration::Upscale2D::ScaledOnly` at higher internal resolutions, stretched 2D `G_TEXRECT`s evaluate UVs at high-resolution fragment positions, causing 1-texel seam slivers at tile boundaries (a dashed row under the dialogue box's shadow and a dark vertical sliver beside the portrait on the 3x cathedral screen).
- **Workaround in port:** `app/src/renderer.cpp` defaults `app->userConfig.upscale2D` to `RT64::UserConfiguration::Upscale2D::Original`, which snaps 2D rectangle UVs to native pixel positions (`lowResUV`) while keeping 3D triangles and HD replacement textures at full resolution (`OGRE_UPSCALE_2D=scaled|all` overrides for A/B testing).

### 3.4 Framebuffer height churn between `drawColorRect.bottom` and VI height

- **Patch:** `patches/rt64-ob64.patch` (`src/hle/rt64_framebuffer.h`, `src/hle/rt64_state.cpp`, `src/hle/rt64_workload_queue.cpp`)
- **Session:** [HANDOFF-2026-09-18-session81.md](HANDOFF-2026-09-18-session81.md)
- **Root cause:** RT64 sized colour framebuffers solely from `fbPair.drawColorRect.bottom(true)`. Because the RDP sets `lry |= 3` on copy/fill rectangles, a 320x240 clear reports a bottom of `240.75` (`241`), while workloads without that clear report `240` or `239`. This caused the render target height to churn between frames while the VI presenter sampled the whole target, producing flickering edge pixels.
- **Fix:** Add `framebufferHeightForDisplay(uint32_t drawnBottom, uint32_t viHeight)` in `src/hle/rt64_framebuffer.h` returning `std::max(drawnBottom, std::min<uint32_t>(viHeight, 1024))` and use it in `State::submitFramebufferPair`, `State::renderAndSynchronize`, and `WorkloadQueue::threadAdvance`.

### 3.5 Windows external `SDL2_DIR` in RT64 `CMakeLists.txt`

- **Patch:** `patches/rt64-ob64.patch` (`CMakeLists.txt`, lines 285–298)
- **Root cause:** RT64's `CMakeLists.txt` unconditionally forced `src/contrib/mupen64plus-win32-deps/SDL2-2.26.3` (shared `SDL2.dll`) on `WIN32`. When an embedding application links its own static or newer SDL2 via `SDL2_DIR`, creates the window with that SDL2, and passes the handle to RT64, the two SDL2 copies conflict in the same process and introduce a stray `SDL2.dll` runtime dependency.
- **Fix:** Change `if (WIN32)` to `if (WIN32 AND NOT DEFINED SDL2_DIR)` so standalone RT64 builds keep the bundled copy while embedding projects can supply `SDL2_DIR`.

### 3.6 Missing `imgui_impl_metal` backend in RT64's build and inspector

- **Files:** `tools/RT64/CMakeLists.txt` (lines 410–421, 459–475), `tools/RT64/src/gui/rt64_inspector.cpp`, `tools/RT64/src/contrib/imgui/backends/imgui_impl_metal.mm`
- **Root cause:** RT64's vendored ImGui tree includes `imgui_impl_metal.h` and `imgui_impl_metal.mm`, but `CMakeLists.txt` compiles only `imgui_impl_vulkan.cpp` (all platforms) and `imgui_impl_dx12.cpp` / `imgui_impl_win32.cpp` (Windows). `rt64_inspector.cpp` initializes and renders ImGui only for D3D12 and Vulkan, leaving the inspector unavailable on the Metal backend.

### 3.7 `NativeTarget::copyToRAM` missing `writeBufferHistoryIndex` bounds assert

- **Patch:** `patches/rt64-ob64.patch` (`src/render/rt64_native_target.h`, `src/render/rt64_native_target.cpp`, `NativeTarget::copyToRAM`)
- **Session:** [HANDOFF-2026-09-15-session53.md](HANDOFF-2026-09-15-session53.md)
- **Root cause:** `NativeTarget::copyToRAM` asserted `writeBufferHistoryCount > 0` before indexing `writeBufferHistory[writeBufferHistoryIndex]` and incrementing `writeBufferHistoryIndex`, but did not assert `writeBufferHistoryIndex < writeBufferHistoryCount`. If a caller invokes `copyToRAM` after the workload's writeback loop has already consumed all slots in `writeBufferHistory`, it indexes past the valid entries and faults (observed as a segfault on reaching the name-entry screen when a CPU-readback hook called `copyNativeToRAM`).
- **Fix:** Add `assert(writeBufferHistoryIndex < writeBufferHistoryCount)` in `NativeTarget::copyToRAM`. For non-consuming readbacks after workload retirement, the port adds `lastWrittenBufferSlot` and `NativeTarget::copyLastToRAM`.
