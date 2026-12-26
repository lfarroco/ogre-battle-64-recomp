# Session 234 handoff — browser S2DEX2 target writeback fixes scene `0x0C` black background

> **Summary.** Session 234 handoff — **the browser renderer now flushes and writes back an S2DEX2 display list's colour target(s) before `send_dl()` returns, fixing the black background on attract unit-info (scene `0x0C`).** Scene `0x0C` (descriptor `0x8018FB58`, bank mask `0x00003C00`) decodes its 320x240 dark woven backdrop via `M_NJPEGTASK` (`0x80276530`) and renders 300 YUV16 macroblocks with S2DEX2 (`ucode 0x800A5110`) into `0x000400`, then copies `0x80000400` to `0x80250D08` with its own copier rather than `bankE`'s `func_ovlE_8019976C`. Because only `bankE` is patched by `tools/njpeg_readback.py` to call `ogre_sync_framebuffers()`, `0x000400` was never written back to RDRAM before `dp_complete()`, leaving `0x80250D08` all zeros. `app/src/web_renderer.cpp` now records the S2DEX2 list's `fb_address` target(s) in `ExecCtx::s2d_targets`, queues them into `sync_target_addrs_` under `mutex_` inside `publish_exec`, writes back only those targets in `flush_commands` (`readback_target_framebuffers`), and waits in `send_dl` via `wait_for_sync` before `dp_complete()` fires.

## Goal

Diagnose and fix the black background reported on the live web build's attract unit-info scene (`0x0C`).

## Root cause and evidence

The developer ran the live GitHub Pages build (`0bf0c90`) with:

```text
?OGRE_SCENE=unit-info&OGRE_NO_AUDIO=1&OGRE_SCENE_LOG=1&OGRE_DRAW_PROBE_SCENE=0x0C&OGRE_DRAW_PROBE=20,20&OGRE_TEX_TRACE=1&OGRE_TEX_TRACE_AFTER_MS=9000&OGRE_TEX_TRACE_MS=2000
```

The captured `ogre.log` shows the exact sequence:

1. Scene `0x0C` enters at `t=1428ms` (`descriptor=0x8018FB58 mask=0x00003C00`) and loads records 10, 11, 12, 13 plus `bankRec10a` (`0x213AE0`) and `bankRec10b` (`0x23B1F0`). It does not load record 0 (`bankE`, where `tools/njpeg_readback.py` injects `ogre_sync_framebuffers()` into `func_ovlE_8019976C`).
2. `M_NJPEGTASK` (`task type=4`, `data_ptr=0x80276530`, `data_size=0x12C` = 300 macroblocks) runs.
3. Task 2 (`ucode=0x800A5110`, S2DEX2, `data_ptr=0x80025C00`, 1820 commands) renders 300 `16x16` YUV16 macroblocks (`0xDA=300`, `0xDC=300`) into `cimg=0x000400` (`320x241`, pitch 640). The decoded textures are non-black (`nonzero=256/256 avgRGB=48..52`, matching the dark woven pattern in `docs/proofs/native-unit-info-dragon-tamer.png`).
4. Zero `[GFX-FBSYNC]` and zero `[GFX-FBREAD]` lines appear in the entire 4851-line log. `send_dl()` returned immediately after queuing Task 2, `dp_complete()` woke scene `0x0C`, and its CPU copied all-zero RDRAM from `0x80000400` into `0x80250D08`.
5. Task 3 onward draws 40 `320x6` `G_TEXRECT` strips from `img=0x250D08` (`fmt=0 siz=2 line=80`). Every strip decodes to all-zero pixels (`texel0=(0,0,0,0)`, `mean=0.0 opaque=0`, identical key `0x784876A54EEFBAC2` across all 40 strips), while the 3D book (`0x2258F8`/`0x22D908`/`0x235918`), stat panel (`0x1A3768`), and sprites (`0x2E7AB0`/`0x2E71E8`) render normally on top.

## Fix

In `app/src/web_renderer.cpp`:

- Added `ExecCtx::s2d_targets` populated in `queue_triangles` whenever `ctx->st->gbi == GbiKind::S2DEX2 && cmd.fb_address != 0`.
- Added `sync_all_requested_` and `sync_target_addrs_` (protected by `mutex_`), plus `readback_target_framebuffers()` to write back only the requested target(s) without touching older dirty framebuffers (preserving heap/DL safety for reused ranges such as `0x025C00` or `0x1BA780`).
- Extended `publish_exec` with an optional `uint32_t* out_sync_request` so S2DEX2 draws and their target writeback request publish under the same `mutex_` lock and complete in one main-thread flush.
- Extracted `wait_for_sync(uint32_t request)` and called it from `send_dl()` after `publish_exec` for S2DEX2 lists, so the target colour image is in RDRAM before `dp_complete()` fires.
- Serialized `sync_all_requested_` and `sync_request_` inside `mutex_` in `sync_framebuffers()` so `bankE`'s `ogre_sync_framebuffers()` fast path stays race-free alongside targeted S2DEX2 syncs.

## Follow-up fixes (same session)

Four additional defects found in `app/src/web_renderer.cpp` during the audit were fixed in the follow-up commit:

1. **`OP_TEXRECTFLIP` arming (`OP_TEXRECT`/`OP_TEXRECTFLIP`):** set `ctx->pending_texrect = true` for both `OP_TEXRECT` and `OP_TEXRECTFLIP` (keeping `ctx->pending_texrect_flip = (op == gbi::OP_TEXRECTFLIP)`). Previously `pending_texrect` was set to `false` on `OP_TEXRECTFLIP`, so `OP_RDPHALF_1` and `OP_RDPHALF_2` dropped every flipped texrect.
2. **`G_TEXRECTFLIP` UV mapping and half-pixel offset (`draw_texrect`):** computed flipped corner UVs using `s(x, y) = us + du * (y - yl)` and `t(x, y) = vs + dv * (x - xl)` (`uv[1] = (us, vs + dv * w)`, `uv[2] = (us + du * h, vs)`), subtracted `0.5f * du` from `u` and `0.5f * dv` from `v` in both flipped and unflipped cases, and swapped `px_h`/`px_w` for `s_end`/`t_end` in the `GFX-TEXTRACE` span log. Previously flipped rects varied `u` along `x` with `dv * h`, varied `v` along `y` with `du * w`, and swapped the half-pixel shift steps.
3. **Tile origin refresh and `G_SETTILE` invalidation (`OP_SETTILE`, `ensure_tile_image`):** cleared `t.image_valid = false` unconditionally in `OP_SETTILE` before `claim_tile_load(st, tile)` so wrap/mask/format changes without a preceding `G_LOADTILE` refresh the tile binding (while still hitting `decoded_tiles_` and `gl_textures_`), and updated `t.image.origin_s = x0; t.image.origin_t = y0;` on `ensure_tile_image`'s `decode_key == source_key` fast return so `G_SETTILESIZE` origin shifts never remain stale.
4. **Combined clamp+mirror sampling (`sampler_texel`):** changed `cm.x == 2` / `cm.x == 1` (and `cm.y`) to bitwise `(cm.x & 2) != 0` and `(cm.x & 1) != 0`, so `G_TX_CLAMP | G_TX_MIRROR` (`3`) applies both clamp and mirror.

## Files changed

| file | change |
|---|---|
| `app/src/web_renderer.cpp` | targeted S2DEX2 framebuffer writeback before `send_dl()` returns (`59cc037`); follow-up fixes for `OP_TEXRECTFLIP`, `OP_SETTILE`/`G_SETTILESIZE`, and `sampler_texel` clamp+mirror |
| `docs/guides/web-renderer.md` | document S2DEX2 target writeback in §2 and §7 |
| `docs/guides/njpeg-backgrounds.md` | document non-`bankE` scene `0x0C` readback behaviour |
| `docs/scenes.md` | update attract unit-info (`0x0C`) row with session 234 browser fix |
| `docs/DECISIONS.md` | add session 234 durable decision row |
| `docs/HANDOFF-2026-12-25-session234.md` | this handoff |
| `docs/README.md` | regenerated via `make docs-index` |

## Verification

- Commit `59cc037` (S2DEX2 writeback): GitHub Actions `WebAssembly` (run `51866200076`) and `Deploy the browser build to GitHub Pages` (run `51866200043`) both passed; the developer confirmed scene `0x0C` renders its dark woven background on the live GitHub Pages site.
- Follow-up fixes (`app/src/web_renderer.cpp`): `make docs-index` passed (`docs/README.md` clean); `make docs-check` reported zero issues in any modified or added doc (only the 5 pre-existing uncloned `tools/RT64` links in `docs/HANDOFF-2026-10-12-session136.md`). Local `make web` and browser probes were not run in this VM (no Emscripten SDK and no ROM image); compilation and deployment are verified through GitHub Actions (`wasm.yml` and `pages.yml`).
- No temporary probes were added.

