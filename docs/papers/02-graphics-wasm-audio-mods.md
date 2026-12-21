---
paper: 2
order: 2
status: published
date: 2026-12-20
title: Graphics Faithfulness, WebAssembly, Audio, and AOT Modding
subtitle: RDP hardware accuracy in RT64, building a WebGL2 browser renderer from scratch, audio timing traps, and ahead-of-time WebAssembly mod compilation.
summary: How Ogre Battle 64 renders faithfully across native GPUs and WebGL2: RT64 and Plume hardware fixes, an independent two-thread browser renderer, audio race and host-OS timer bugs, and ahead-of-time mod recompilation without JIT.
---

# Graphics Faithfulness, WebAssembly, Audio, and AOT Modding

## Abstract

Recompiling MIPS instructions covers CPU execution; a playable Nintendo 64 port also requires faithful Reality Display Processor (RDP), Reality Signal Processor (RSP), and Audio Interface (AI) emulation. Ogre Battle 64 exercises corners of those subsystems that expose subtle assumptions in modern GPU backends, browser sandboxes, and desktop operating systems.

This paper documents four engineering layers built on top of the recompiled game: hardware-accuracy fixes in RT64 and Plume across Metal, Vulkan, and Direct3D 12; an independent two-thread WebGL2 renderer (`app/src/web_renderer.cpp`) running under Emscripten pthreads; audio channel ordering, RSP task races, output staging, and Windows 11 timer throttling; and ahead-of-time (AOT) mod compilation for WebAssembly where writable executable memory does not exist.

---

## 1. RDP Hardware Faithfulness and RT64/Plume Findings

The native build routes `M_GFXTASK` display lists to RT64, which interprets F3DEX2, F3DEX2.NoN, and S2DEX2 lists and renders them through Plume (Direct3D 12, Vulkan, or Metal). Running Ogre Battle 64 end-to-end surfaced eleven hardware-accuracy, configuration, and backend bugs covered below (part of nineteen entries recorded in [`docs/rt64-findings.md`](../rt64-findings.md)).

### 1.1 S2DEX2 objects and YUV16 TMEM de-interleaving

Ogre Battle 64 draws its 75 `njpeg` cutscene and dialogue backdrops using S2DEX2 (`0x800A5110`, XXH3-64 `0x9300F34F3B438634` over `0x18C0` bytes). Upstream RT64 did not map `G_OBJ_MOVEMEM` (`0xDC`) or `G_OBJ_RECTANGLE_R` (`0xDA`) in S2DEX2, and its `objLoadTx*` handlers ended in `assert(false)`. Every 16×16 macroblock loaded into TMEM was dropped (session 51).

Decoding the macroblock pixels also required hardware-accurate YUV16 TMEM layout. On N64 hardware, a `G_IM_FMT_YUV` / `G_IM_SIZ_16b` `LOADTILE` splits each `[U, Y_even, V, Y_odd]` word across both halves of the 4 KiB TMEM: luma bytes in the upper half (`| 0x800`) and `U/V` chroma pairs in the lower half, with odd-row 64-bit word XOR (`^ 4`). The port added `RDP::loadYUVTileToTMEM`, forced YUV16 tiles onto the raw-TMEM hashing path (`TMEMHasher::requiresRawTMEM`), and threaded `G_SETCONVERT` `k0..k3` through `RasterPS.hlsl` and `TextureDecoder.hlsli` with 9-bit sign extension and `2*K + 1` scaling.

### 1.2 Scissor clipping on `G_FILLRECT`

In scene `0x0B` (the attract-mode lore story), the game issues a full-screen olive `G_FILLRECT` under a letterbox scissor (rows `18..193`). On N64 hardware and ParaLLEl-RDP, `G_FILLRECT` is clipped by the active scissor rectangle, leaving the top and bottom letterbox bars black. RT64 translated `G_CYC_FILL` rectangles into GPU backend clear calls, which bypass hardware scissor testing, painting the entire 320×240 frame olive (session 150). Intersecting `(ulx, uly, lrx, lry)` against the top of `scissorRectStack` in `RDP::fillRect` restored hardware behaviour.

### 1.3 Stale framebuffer tile copies painting sprite parts black

Ogre Battle 64 reuses RDRAM ranges aggressively: an address range that held a depth buffer or an earlier scene's colour target is later reclaimed by the heap for CPU-built character sprite bitmaps. When the RDP loaded a sprite tile from such an address, RT64 matched the address to an old GPU framebuffer and served a stale GPU tile copy instead of reading RDRAM, painting animated character heads and body parts flat black (sessions 130–136).

Three separate guards were missing in `RDP::loadTileOperation` and `FramebufferManager::checkRegionsTMEM`:

1. `RDP::loadTileOperation` accepted a framebuffer tile copy without checking whether the RDRAM bytes still matched `fb->RAMHash`.
2. `checkRegionsTMEM` served a tile copy whose `fbTile` lay outside `copyFb->lastWriteRect`, sampling unwritten GPU target memory.
3. `checkRegionsTMEM` served a tile copy from a framebuffer written in an earlier workload (missing the `copyFb->lastWriteWorkload == usedTimestamp` check).

Enforcing all three checks eliminated the black sprite parts while keeping legitimate same-workload framebuffer-as-texture effects intact.

### 1.4 2D rectangle snapping and native-resolution texel sampling

Two RT64 defaults designed for 3D games introduced 2D UI artifacts in Ogre Battle 64:

- **`fixRectLR = true` (session 101)**: when a rectangle's right edge lies within 4 subpixels of the scissor edge, RT64 snaps `lrx` to the scissor to hide 1-px gaps on backgrounds. In the Organize Screen (scene `0x06`, display list `0x80257E50`), the rightmost 6×7 stat digit sits 1 px inside the panel scissor (`lrx = 1176`, `scissorRect.lrx = 1180`). Snapping widened the glyph to 7 px, sampling column 0 of the adjacent digit on the 64×64 CI4 font sheet (`0x801FFCF8`). Setting `fixRectLR = false` removed the extra digit sliver.
- **`upscale2D = ScaledOnly` (session 213)**: Ogre Battle 64 draws dialogue boxes as `G_TEXRECT`s stretched by `1026..1169 / 1024`. Evaluating UVs at 3× internal resolution sampled one texel past the 16×61 art window, producing a dashed line under the box shadow and a dark sliver beside character portraits. Switching to `Upscale2D::Original` snaps 2D rectangle UVs to native console pixel positions (`lowResUV`) while keeping 3D geometry and HD texture replacements at full resolution.

### 1.5 Cross-backend GPU and threading faults

Shipping on macOS (Metal), Windows (D3D12/Vulkan), and Linux (Vulkan) exposed backend-specific bugs that no single platform would catch:

| Platform / Backend | Symptom | Root Cause and Fix |
|---|---|---|
| AMD Radeon Pro 560X (Metal) | 1–3 frame green border `(0, 132, 0)` on a sprite's first appearance (14,904 px/frame under `ubershadersOnly`) | SPIRV-Cross lowered multiple early `return`s in `Blender::run` into `do { ... break; } while(false)` inside the 6,500-line `RasterPSDynamic` ubershader; the AMD Metal backend miscompiled `G_CYC_1CYCLE` + `FORCE_BL` + `0x0050` (`finalAlpha = 1.0` instead of `0.0`). Rewriting `Blender::run` as single-return with branchless selectors fixed it (session 221). |
| Windows (D3D12) | Access violation at `0x6C` on first frame readback (`v0.4.0`) | `D3D12CommandList::copyTextureRegion` called `setSamplePositions(dstLocation.texture)` unconditionally, even when `dstLocation` was a `PLACED_FOOTPRINT` readback buffer (`texture == nullptr`) (sessions 107, 113). |
| Windows (D3D12) | `OGRE_CAPTURE_TARGET` triggered device removal (`0x887A0005`) | Diagnostic copied an `R16G16B16A16_UNORM` render target through an `R8G8B8A8_UNORM` footprint; Metal accepted the mismatch, D3D12 rejected it (session 233). |
| macOS (Metal) | Assert abort on > 16 partial clears | `MetalCommandList::clearColor` uses a fixed `MAX_CLEAR_RECTS = 16` stack array, whereas D3D12 and Vulkan use `std::vector`; the port batches clear rects in chunks of 16. |
| All native platforms | Intermittent boot crash (~2 in 30 runs, 1.7 s in) | State thread sized `workload.fbStorage` from `workload.viFbSize` (stale from 4 ring slots earlier) while the workload thread read back using the updated height (240 rows requested from 239 stored). Latching one VI height per workload and bounding `copyRAMToNativeAndChanges` dropped short reads and crashes to 0 in 30 boots (session 233). |

---

## 2. Building an Independent WebGL2 Renderer for WebAssembly

RT64 targets Direct3D 12, Vulkan, and Metal via Plume and shader cross-compilation, none of which run directly in a WebGL2 browser canvas. The browser build compiles an independent high-level RDP/GBI renderer in [`app/src/web_renderer.cpp`](../../app/src/web_renderer.cpp), validated pixel-by-pixel against RT64's render targets ([`docs/guides/web-renderer.md`](../guides/web-renderer.md)).

### 2.1 Two-thread split under Emscripten pthreads

The browser build compiles the same recompiled game code and `N64ModernRuntime` with Emscripten pthreads, requiring `SharedArrayBuffer` and cross-origin isolation (`coi-serviceworker.js` supplies COOP/COEP headers on static hosts like GitHub Pages).

To avoid Emscripten's slow pthread-to-main-thread WebGL proxying, `web_renderer.cpp` splits work cleanly across two threads:

```
gfx pthread: send_dl(task)
  -> identify_gbi (XXH3-64)
  -> gbi::walk_dl -> RSP transforms, lighting, tile decode
  -> record DrawCmd + TexUpload vectors
  -> publish_exec (short mutex swap)

browser main thread: ogre_gfx_flush() (16 ms timer)
  -> try_lock swap queues (never blocks the browser UI)
  -> upload GL textures
  -> execute DrawCmds into FBOs with one unified GLSL program
  -> present VI scanout buffer to #game-canvas
  -> write colour images back to RDRAM on ogre_sync_framebuffers()
```

Because a browser main thread cannot legally block on a pthread mutex without risking UI freezes or deadlocks, `flush_commands` acquires `mutex_` with `try_lock`. If the gfx pthread is mid-swap, the flush skips and drains on the next tick.

### 2.2 Per-row XXH3 writeback guards for overlapping framebuffers

Ogre Battle 64's `njpeg` backdrop assembler renders into framebuffer `0x025C00` at `320×476` (spanning `0x025C00..0x070200`). The next framebuffer, `0x04B400`, sits inside that exact range at row 240 (`0x04B400 - 0x025C00 = 0x25800 = 640 × 240`).

When `web_renderer.cpp` guarded deferred GPU-to-RDRAM writebacks by hashing the entire colour image range, writing back `0x04B400` changed the hash of `0x025C00`. The guard concluded the CPU had modified `0x025C00` and dropped pass 0 of the cathedral backdrop assembly, leaving the top-left quadrant black (session 207).

The fix moved tracking granularity from whole images to individual guest rows: `GlFramebuffer::era_row_hash` stores one `XXH3_64bits` digest per guest row, refreshed before each draw into that row. On readback, `readback_framebuffer` skips only rows the CPU actually modified after their last draw.

### 2.3 Eliminating lock contention and 1.87M uniform calls/s

At `GAME SPEED 4×` (240 guest frames/s), the browser build initially stalled at 188.8 fps with `requestAnimationFrame` p95 latency hitting 50 ms (session 208). Profiling revealed two bottlenecks:

1. **Mutex held across the entire GL batch**: `flush_commands()` held `mutex_` for 8–12 ms (up to 280 ms at 4×), blocking `publish_exec` on the gfx pthread and pacing the guest because `dp_complete` fires only when `send_dl` returns. Narrowing the lock to queue pointer swaps and making pending flags atomic decoupled guest pacing from GL execution.
2. **Redundant uniform uploads**: the draw loop uploaded ~66 WebGL uniforms per draw call — 1,875,153 `glUniform*` calls/s at 4×. Computing an FNV-1a `draw_uniform_key()` over the per-draw uniform state skipped uploads whenever consecutive draws shared state.

After both changes, mission frames reached 60.0 fps at 1×, 119.7–120.2 fps at 2×, 234.5–240.7 fps at 4× (with `requestAnimationFrame` p95 at 16.67 ms across all three), and 414.8 fps at 8×.

### 2.4 Pixel-by-pixel parity against RT64

Every browser rendering bug was closed by comparing `#game-canvas` screenshots against native `OGRE_CAPTURE_TARGET` dumps with [`tools/web_frame_cmp.py`](../../tools/web_frame_cmp.py) and headless Playwright probes ([`docs/guides/web-probes.md`](../guides/web-probes.md)). That process caught and fixed:

- Half-texel `G_TEXRECT` sampling offset causing green hairlines on the mission briefing (session 195).
- Inverted `G_GEOMETRYMODE` keep mask flattening the spinning QUEST logo (session 185).
- Stale depth renderbuffer dimensions (`640×481` attached to `320×476` colour target) corrupting the title screen (session 186).
- Blanked VI frames (`hStart = 0`) using the previous visible mode's size and presenting unrendered RDRAM rows instead of black (session 206).
- Unbounded WebGL texture cache leaking textures until the browser froze after 2–3 minutes idle (session 188).

---

## 3. Audio Threading, Endianness, and Host OS Traps

Audio required four distinct fixes spanning guest endianness, runtime thread synchronization, DSP output buffering, and Windows power management.

### 3.1 XOR-2 stereo channel swap

On the N64, the Audio Interface reads 32-bit words with the left sample in the upper 16 bits and the right sample in the lower 16 bits. Because `N64ModernRuntime` stores 32-bit RDRAM words in host little-endian order (logical halfwords at `addr ^ 2`), host `int16[0]` is the right channel and `int16[1]` is the left channel. Both `sdl_platform.cpp` and `web_platform.cpp` passed sample pairs straight through, swapping stereo channels until session 230 added pair swapping (verified with `OGRE_AUDIO_CAPTURE` WAV dumps where 95% of title frames differ between L and R).

### 3.2 `OS_EVENT_SP` completion race and inline `M_AUDTASK`

The game's audio thread (`func_80080F78`) builds one command list at `0x80136110`, sends task message `0x800C4B50` to the task manager (`func_80089200`), and waits on message queue `0x800C49E8`. The task manager starts the RSP task, waits on the SP event queue (`0x800E8BBC`), and replies on `0x800C49E8`.

In `N64ModernRuntime`, `sp_complete()` posts the same `OS_EVENT_SP` message for both graphics tasks (`M_GFXTASK`) and audio tasks (`M_AUDTASK`). When `M_AUDTASK` ran asynchronously on the SP task thread, a concurrent graphics completion could satisfy the task manager's wait and release the audio thread while the recompiled audio microcode was still reading `0x80136110`. A probe measured 350 premature releases in 4,500 waits at `OGRE_SPEED=4` and 98 in 2,250 under `OGRE_TRACE_HOOKS=1` (session 227).

Running `M_AUDTASK` inline on the submitting game thread (in the browser since session 205, native since session 227) guarantees the microcode finishes before any SP completion reaches the task manager. Premature releases dropped to 0 across every test run.

### 3.3 Port-owned audio output stage

When CPU load briefly dropped frame production, SDL's audio queue ran dry and padded missing samples with hard zeros, producing sharp audible clicks. Session 231 replaced SDL's queue with a port-owned output stage (`app/src/audio_output.cpp`):

- Holds an 80 ms target queue (`get_frames_remaining` reports `queued - 28 ms` to the runtime's 52 ms cushion).
- Gently slows playback by up to 8% when the queue drops below 35% of target.
- Fades from the last sample to zero on underrun and fades back in once 24 ms of audio returns.

Measured with SDL's disk driver under 25 s of CPU load, clicks dropped from 105 to 0; offline on a 281 s developer session, clicks dropped from 45 to 0, while healthy audio remained bit-exact (0 differing frames out of 1.6M over 50 s).

### 3.4 Windows 11 timer-resolution throttling

On Windows 11, the OS stops honouring a process's 1 ms timer-resolution request whenever its window is minimised or fully occluded. Because the runtime's VI pacing thread waits with `Sleep(ms)` (`ultramodern::sleep_until`), reverting to the default 15.6 ms system tick caused the VI thread to miss retraces and starve audio production (45.6 buffers/s, 0.787× real-time rate), heard as audio pops whenever the window lost visibility. Opting out via `SetProcessInformation(ProcessPowerThrottling)` with `PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION` restored 57.9 buffers/s and 1.000× production while minimised (session 231).

---

## 4. Modding Without JIT: Ahead-of-Time WebAssembly Mods

The native port supports dynamic `.nrm` code mods authored in C against [`mods/include/ogre64.h`](../../mods/include/ogre64.h) using `RECOMP_PATCH` and `RECOMP_HOOK`. At startup, `librecomp` compiles each mod's MIPS code with `LiveRecomp` (`sljit`) and overwrites target function prologues in executable memory (`patch_func`).

WebAssembly cannot execute either step: there is no writable executable memory (`W^X` is enforced by the engine) and no runtime JIT target for `sljit`.

Session 216 brought all four bundled code mods (`Skip Boot Logos`, `EXP Overflow`, `Item Randomizer`, `Permanent Suspend Save`) to the browser by shifting mod compilation to build time:

1. **Ahead-of-time recompilation (`tools/gen_web_mods.py` + `OfflineModRecomp`)**: compiles each `build/mods/*.nrm` against `mods/reference/dump.toml` into static C++ under `app/src/web_mods/` and embeds the `.nrm` archives so the runtime's manifest parser, `mods.json` persistence, and Options MODS tab work unchanged.
2. **Disabling fall-through tails for mods**: `OfflineModRecomp` gained an `emit_fallthrough_tails = false` mode because a mod contains discrete compiled functions whose trailing delay slot must not fall through into an adjacent `.rodata` section.
3. **Static hook dispatch (`tools/web_mod_hooks.py` + `StaticModCodeHandle`)**: inserts `#ifdef __EMSCRIPTEN__` calls (`ogre_web_mod_entry_hook(rdram, ctx, vram)` / `ogre_web_mod_replace(rdram, ctx, vram)`) immediately after `recomp_trace_entry` at each patched base function. At boot, `StaticModCodeHandle` registers the enabled mod's hooks and replacements without touching code memory.

External user-supplied `.nrm` loading remains native-only, while the four bundled mods behave identically on desktop and browser builds.

---

## 5. Engineering Takeaways

1. **Match N64 hardware semantics.** Scissor-clipped `G_FILLRECT`, YUV16 TMEM planes, `Upscale2D::Original`, and `fixRectLR = false` each resolved visual bugs by implementing the RDP specification directly.
2. **Track memory ownership at the granularity the guest mutates it.** Both the native black-sprite bug (`lastWriteRect` + `lastWriteWorkload` + `RAMHash`) and the browser cathedral bug (`era_row_hash` per guest row) came from coarse address-range tracking colliding with N64 memory reuse.
3. **Never share one completion signal across concurrent producer queues.** Folding graphics and audio tasks into a single `OS_EVENT_SP` notification created a race that only appeared under load or fast-forward; inline execution removed the race class completely.
4. **Decouple guest simulation from host presentation and OS scheduling.** Narrowing the WebGL flush mutex, caching uniform state, staging audio output with rate control, and opting out of Windows 11 timer throttling all protected real-time guest pacing from host-side jitter.

---

## References

- [`docs/rt64-findings.md`](../rt64-findings.md) — Verified RT64 and Plume bugs, patches, and backend notes
- [`docs/guides/web-renderer.md`](../guides/web-renderer.md) — Architecture of `app/src/web_renderer.cpp`
- [`docs/guides/web-probes.md`](../guides/web-probes.md) — Headless Chromium Playwright probes and pixel comparators
- [`docs/reference/runtime.md`](../reference/runtime.md) — Threads, RSP task routing, and inline `M_AUDTASK`
- [`docs/DECISIONS.md`](../DECISIONS.md) — Session measurements and decision records (sessions 51–233)
