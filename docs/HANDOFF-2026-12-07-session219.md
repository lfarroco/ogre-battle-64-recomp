# Session 219 handoff — WebGL2 flush optimization and browser shell cleanup

> **Summary.** Session 219 handoff — **WebGL2 flush optimization and browser shell cleanup.** `reference_era_rows` in `app/src/web_renderer.cpp` now deduplicates per-row `XXH3_64bits` hashes once per flush via `GlFramebuffer::era_row_seq` and `fb_batch_seq_`. `flush_commands` tracks viewport, scissor, blend, depth and texture-unit bindings per flush, sets `u_tex0`/`u_tex1` once per flush, uploads all vertices for a flush in one `glBufferData` call (`batch_vbuf_`), and reads pre-cached uniform locations (`UniformLocs`). `app/src/web_renderer.cpp` exports `ogre_gfx_tasks`, `ogre_gfx_rect_draws` and `ogre_gfx_is_active` (`app/CMakeLists.txt`), and `app/web/web.js` uses them in `updateGfxStatus` and `watchBootStall` instead of parsing `#gfxstats` with regular expressions. `app/web/web.js` tracks and clears the `tapMask` release timeout handle (`tapReleaseTimer`) in both tap schedules. Measured on `mission-briefing` (scene `0x0003`): `ogre_gfx_flush` mean fell from `6.80/12.71/15.03/13.44 ms` to `1.03/2.00/3.53/3.69 ms` across 1x/2x/4x/8x, `rAF` p95 and max held at `16.67 ms` across all four speeds, 8x display-list throughput rose from `38.9/s` to `119.3/s`, and 8x main-thread idle rose from `27.7%` to `68.4%`. `scene.cjs` on `title` and `mission-briefing` with `OGRE_GL_CHECK=1`, `logmode.cjs`, and `make web-dist` pass.

## Goal

Reduce per-draw overhead in `reference_era_rows` and `flush_commands` (`app/src/web_renderer.cpp`), clean up `tapMask` release timeout tracking and `#gfxstats` regex parsing (`app/web/web.js`), verify visual parity and frame pacing with `debug/probes/scene.cjs`, and rebuild `make web-dist`.

## Result

1. **`reference_era_rows` per-batch row deduplication (`app/src/web_renderer.cpp`).**
   `GlFramebuffer` now stores `era_row_seq` alongside `era_row_hash`, cleared in `clear_era_rows`. `reference_era_rows` skips rows where `fb.era_row_seq[gy] == fb_batch_seq_` and stamps each hashed row with `fb_batch_seq_`. `flush_commands` computes `wy_lo`/`wy_hi` once per draw and reuses the bounds for both `reference_era_rows` and `min_row`/`max_row`.

2. **`flush_commands` GL state tracking, batched VBO upload, and direct uniform locations (`app/src/web_renderer.cpp`).**
   - All vertex data for `cmds` is packed into `batch_vbuf_` and uploaded in one `glBufferData` call before the draw loop; each draw issues `glDrawArrays(GL_TRIANGLES, draw_first, count)`.
   - `u_tex0` (0) and `u_tex1` (1) are bound once per flush before the draw loop instead of 2–4 times per draw.
   - Local per-flush state tracks viewport, scissor enable/rect, blend enable/func, depth test/func/mask, and texture unit 0/1 bindings (invalidated when `ensure_framebuffer` binds a new framebuffer or `depth_needs_clear_` clears depth). `depth_needs_clear_` drops `glIsEnabled(GL_SCISSOR_TEST)`.
   - Uniform locations are cached once at program link in `UniformLocs u_`, replacing per-uniform `std::unordered_map<std::string_view, GLint>` lookups in `flush_commands`.

3. **Structured stats exports and `web.js` cleanup (`app/src/web_renderer.cpp`, `app/CMakeLists.txt`, `app/web/web.js`).**
   - `refresh_stats_snapshot` publishes `g_stats_tasks` and `g_stats_rects` atomically; `ogre_gfx_tasks`, `ogre_gfx_rect_draws`, and `ogre_gfx_is_active` are exported from wasm (`app/CMakeLists.txt`).
   - `app/web/web.js` reads those exports in `readStructuredGfxStats` for `updateGfxStatus` and `watchBootStall`, replacing `#gfxstats` regex parsing and removing `updateGfxStatus`'s fallback `ogre_gfx_flush` call. `#gfxstats` still updates at 1 Hz for the probes.
   - `app/web/web.js` tracks `tapReleaseTimer` via `clearTapMask` and `pulseTapMask` in both `initWallClockTapSchedule` and `initSceneTapSchedule`.

## Evidence

Measured on `mission-briefing` (scene `0x0003`, `assets/escort_suspend.bin`, headless Chromium with `--enable-gpu --use-angle=metal`, viewport 900x700), 5 s windows per speed on one page:

| Speed | Guest fps (before -> after) | DL/s (before -> after) | `rAF` p95 / max (before -> after) | `ogre_gfx_flush` mean / p95 / max (before -> after) |
|---|---|---|---|---|
| 1x | 60.0 -> 59.9 | 30.0 -> 30.0 | 16.67 / 16.67 -> 16.67 / 16.67 ms | 6.80 / 14.69 / 17.15 -> 1.03 / 2.16 / 3.00 ms |
| 2x | 120.3 -> 119.7 | 45.0 -> 60.0 | 33.33 / 50.00 -> 16.67 / 16.67 ms | 12.71 / 44.19 / 60.79 -> 2.00 / 2.38 / 5.98 ms |
| 4x | 238.6 -> 240.1 | 41.8 -> 115.1 | 16.67 / 50.00 -> 16.67 / 16.67 ms | 15.03 / 33.71 / 63.60 -> 3.53 / 5.67 / 14.99 ms |
| 8x | 480.0 -> 479.2 | 38.9 -> 119.3 | 16.67 / 66.67 -> 16.67 / 16.67 ms | 13.44 / 35.73 / 81.36 -> 3.69 / 5.89 / 9.38 ms |

GL calls/s at 1x (same 30.0 DL/s, ~48.6k draws/s):

- `viewport`: 48 882 -> 89
- `scissor`: 48 823 -> 208
- `enable`: 75 913 -> 149
- `disable`: 70 823 -> 356
- `depthMask`: 48 942 -> 297
- `depthFunc`: 23 381 -> 30
- `blendFunc`: 3 679 -> 30
- `activeTexture`: 292 635 -> 1 339
- `bindTexture`: 195 110 -> 4 882
- `uniform1i`: 242 740 -> 46 665
- `bufferData`: 48 882 -> 89

CDP main-thread CPU profile at 8x (200 us sampling, 4 s window): main-thread `(idle)` rose from `27.7%` (3 835 / 13 843 samples) to `68.4%` (10 245 / 14 985 samples).

## Verification

- `make web-dist`: clean (`dist-web`, 20M).
- `node debug/probes/scene.cjs --route title --points '160,120;240,200' --query 'OGRE_GL_CHECK=1'`: reached `0x0004`, `29.88` DL/s, zero `GFX-GLERR` / page errors, visual match with baseline.
- `node debug/probes/scene.cjs --route mission-briefing --points '160,120;80,80' --query 'OGRE_GL_CHECK=1'`: reached `0x0003` via `OGRE_TAP_SCENE_BUTTON=title:start:6,0x12:a:6`, `29.70` DL/s, zero `GFX-GLERR` / page errors, sampled points `(160,120)=[132,115,82,255]` and `(80,80)=[26,28,0,255]` match baseline exactly, `#status` reads `"Running"`.
- `node debug/probes/logmode.cjs`: `PASS`, 0 errors.
- `make docs-index && make docs-check && make patch-check && make web-mods-check`: pass.

## Files changed

- `app/src/web_renderer.cpp`: `era_row_seq` deduplication in `reference_era_rows`/`clear_era_rows`, per-flush GL state and texture tracking, `batch_vbuf_` single-upload vertex batching, `UniformLocs` cache, and `ogre_gfx_tasks`/`ogre_gfx_rect_draws`/`ogre_gfx_is_active` exports.
- `app/CMakeLists.txt`: export `_ogre_gfx_tasks`, `_ogre_gfx_rect_draws`, and `_ogre_gfx_is_active`.
- `app/web/web.js`: `tapReleaseTimer` tracking (`clearTapMask`/`pulseTapMask`) and `readStructuredGfxStats` in `updateGfxStatus` and `watchBootStall`.
- `PLAN.md`, `docs/STATUS-LOG.md`, `docs/HANDOFF-2026-12-07-session219.md`.

## Probes

No probes were added to the repository. Measurement used a temporary scratch script outside the workspace (`profile_pacing.cjs`) and the existing `debug/probes/scene.cjs` and `debug/probes/logmode.cjs`. Nothing to revert.
