# Open Work Backlog

Active work items extracted from [PLAN.md](../PLAN.md) and the session 217–219 handoffs so future sessions can pick a task without scanning the full open-work history. Each item links to its source section and evidence.

Update this file when an item closes or its next step changes, then run `make docs-index && make docs-check`.

## 1. Crashes

No active deterministic crashes remain. `PLAN.md` item 16 (Item Randomizer save-load `SIGBUS` at `rdram + 0x800375F0`) was fixed in session 220 ([HANDOFF-2026-12-07-session220.md](HANDOFF-2026-12-07-session220.md)). `PLAN.md` item 17 (tutorial entry `SIGBUS`, same `0x5F0` address shape) is non-reproducible and shares the same `func_800749C0` save-read hook path.

## 2. Native Rendering & Fidelity

`PLAN.md` item 3 (title sprite green border regression) was fixed in session 221 ([HANDOFF-2026-12-07-session221.md](HANDOFF-2026-12-07-session221.md)) by removing the early-return `do { ... break; } while(false)` control flow in `tools/RT64/src/shared/rt64_blender.h` that the AMD Metal compiler miscompiled in `RasterPSDynamic`.

### Credits screen (`0x11`) background artifacts (`PLAN.md` item 4)
- **State:** Closed. `config/config.toml` truncated `func_80197C94` (`.streamedC` tile-loading helper) at `size = 0x40C` right before the `beqzl` delay slot at `0x801980A0` (`lui v1, 0xfd88`), dropping the delay slot on `I4` loads (`G_NOOP` instead of `G_SETTIMG`) and clobbering `v1` on `I8` loads (leaving stale Tile 1 on the 7 candelabra light-halo quads in `bg[5]` map `0x0039`, `dl=1831`). Extending `func_80197C94` to `size = 0x95C` (`0x80197C94..0x801985F0`) fixes both paths and replaces all 7 orange squares with soft circular candle glows (`make recomp`, `make cross-bank-check`, `build-app`, `build-null` verified).
- **Evidence:** [HANDOFF-2026-09-19-session86.md](HANDOFF-2026-09-19-session86.md) §5, [HANDOFF-2026-09-19-session85.md](HANDOFF-2026-09-19-session85.md) §8.

### Opening title screen (`0x04`) fog fidelity (`OGRE_FOG` custom rewrite)
- **State:** Closed. The Session-35 white-band bug was caused by `func_80197C94` truncation (`size = 0x40C`, fixed to `0x95C` in `5e04159`), which had dropped all `I8` fog texture uploads. Two Session-35 workarounds remained harmful after that fix: `skipEmptyTile` (`lrs == uls || lrt == ult` in `tools/RT64/src/hle/rt64_rdp.cpp` and `app/src/web_renderer.cpp`) treated inclusive 1-texel-tall `G_SETTILESIZE` strips as empty and silently dropped all 448 wavy bottom-fog scanlines (`0x801D3FB8`) plus the last row of both cloud layers, while `OGRE_FOG` (`FogWalker`) misfired on Layer 1's first strip (`ult=0, lrt=0`) and overwrote it with Layer 0. Removed both hacks in `app/src/renderer.cpp`, `app/src/web_renderer.cpp`, and `patches/rt64-ob64.patch`; all three fog layers now render natively through the game's original RDP commands (`make patch-check`, `build-app`, `build-null`, `make web`, and title capture verified).

### RT64 upstream discoveries audit
- **State:** Closed. Recorded in [rt64-findings.md](rt64-findings.md) (indexed in [README.md](README.md)): 3 Plume backend bugs/gaps, 6 RT64 RDP/shader hardware-accuracy fixes, and 7 build/configuration gaps, kept as a human-maintainer reference (`skipEmptyTile` excluded after `babe5ba`).

### RESOLUTION and MSAA visual artifacts (`PLAN.md` item 14)
- **State:** A/B captured on macOS RT64/Metal (`build-app`, `OGRE_DISPLAY_EXPERIMENTS=1`) across five screens (`0x04`, `0x12`, `0x03` briefing, `0x02` cathedral, live `0x03` field) for `native`/`2x` x `off`/`4x` MSAA: zero corruption or seam artifacts reproduced. Session 213 (`8f9c355`) changed `upscale2D` from `ScaledOnly` to `Original`, which resolves session 121's stretched-`G_TEXRECT` seam slivers; `MSAA 4x` reduces the 1-px inner border gap on the `0x03` Note box.
- **Next step:** Confirm on Windows/Vulkan/D3D12 (or with player testing) before removing the `OGRE_DISPLAY_EXPERIMENTS=1` gate.
- **Evidence:** [HANDOFF-2026-10-01-session121.md](HANDOFF-2026-10-01-session121.md).

## 3. Release Hygiene, Diagnostics & Audio

`PLAN.md` item 12 (shipped debug logging, trace hook overhead, and `0x800C49E8` audio shim) is closed across commit `1f85c81`, session 222 ([HANDOFF-2026-12-08-session222.md](HANDOFF-2026-12-08-session222.md)), and session 223 ([HANDOFF-2026-12-09-session223.md](HANDOFF-2026-12-09-session223.md)).

### Windows Explorer launch empty `stdout`/`stderr` in `error.log` (`PLAN.md` item 1 residual)
- **State:** `app/src/main.cpp` now preserves redirected `stdout`/`stderr` handles in the `AttachConsole` branch and reopens missing standard handles to `"NUL"` before `ogre::crash_log::install`.
- **Next step:** Verify on Windows (NULL-handle `OGRE_CRASH_TEST=segv` and `cmd /c "ogrebattle64.exe > run.log 2>&1"`).
- **Evidence:** [HANDOFF-2026-09-30-session119.md](HANDOFF-2026-09-30-session119.md).

### Windows periodic-hitch confirmation and hang dump (`PLAN.md` item 11)
- **State:** Frame-counter-triggered hang dump (`OGRE_HANG_DUMP_MS`, default `5000` ms, `0` disables) is implemented in `app/src/main.cpp` and `app/src/renderer.cpp`/`null_renderer.cpp` at zero periodic cost (lock-free `ogre::display_list_count()` fast path, one-shot `ultramodern::debug_dump_queue_snapshot` on stall), verified on `build-app` and `build-null`.
- **Next step:** Measure `OGRE_DL_TRACE=1` on Windows with `OGRE_SNAP` unset vs `OGRE_SNAP=1`.
- **Evidence:** [HANDOFF-2026-10-01-session116.md](HANDOFF-2026-10-01-session116.md).

### Stereo channels are probably reversed in native and browser playback (session 229)
- **State:** The AI reads 32-bit words with the left sample in the upper halfword. RDRAM holds words in host order, so the first `int16` of each pair in host memory is the right sample. `queue_audio_samples` in `app/src/sdl_platform.cpp` passes the pairs to SDL unchanged, and `app/src/web_platform.cpp` plus `app/web/audio-worklet.js` play `ring[base]` as left, so both builds play the right channel on the left. The game's output is stereo: left and right differ in 95% of the title's frames (`OGRE_AUDIO_CAPTURE`). Zelda64Recomp, on the same runtime, swaps each pair in its `queue_samples` ("to correct for the address xor caused by endianness handling").
- **Next step:** Ask the developer to confirm by ear with a sound whose side is known, then swap the pair in both `queue_audio_samples` functions. The capture already writes left first.
- **Evidence:** `docs/HANDOFF-2026-12-12-session229.md`.

### The mission scene produces less audio than real time (session 229)
- **State:** On the suspend-save route (`build-null`, Windows, `OGRE_NO_AUDIO=1`), every scene before the mission produces audio at 0.997-1.005 of real time with `OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1`. Scene `0x03` produces 0.915 over 22.5 s, and 0.82-0.83 in its last 10 s. Without the device model the same window produces 0.935 and 0.852 while earlier windows read 1.035, so the shortfall is not caused by the model. A real output device would underrun there.
- **Next step:** Count audio tasks (`OGRE_RSP_TRACE=1`) and VI retraces in that window against the earlier scenes, to separate a starved audio thread from a game that generates fewer buffers. Repeat with the RT64 build.
- **Evidence:** `docs/HANDOFF-2026-12-12-session229.md`.

### Native `RESTART GAME` verification in RT64/Metal (`PLAN.md` item 25)
- **State:** Verified on macOS RT64/Metal (`build-app`, `OGRE_OVERLAY_AT_MS=10000 OGRE_OVERLAY_TAB=main OGRE_OVERLAY_KEYS="down,return"`): generation 1 tore down RT64/Metal/SDL cleanly (`rc=0`), spawned generation 2 via `posix_spawn`, and generation 2 re-initialized RT64/Metal and rendered scene `0x04` display lists with no crash log.
- **Next step:** Verify the relaunch path on Windows (`_wspawnv`).
- **Evidence:** [HANDOFF-2026-11-02-session212.md](HANDOFF-2026-11-02-session212.md).

## 4. Features, Modding & Static Coverage

### True HD backgrounds via RT64 texture replacement (`PLAN.md` item 10)
- **State:** Closed. `app/src/renderer.cpp` loads RT64 replacement packs via `RT64::TextureCache::loadReplacementDirectories` (`OGRE_TEX_DIR`, `<config|exe|cwd>/mods/textures`, `OGRE_TEX_PACK=0`), and end-to-end 2x PNG replacement is verified on `build-app` using TMEM hash `601dc8c6fbe7e50f` (`320x6` -> `640x12`, `y=48..53`, `163` replacement pixels vs `0` baseline) with the `OGRE_DUMP_TEX` -> `rt64.json` -> `OGRE_TEX_DIR` workflow documented in [guides/hd-backgrounds.md](guides/hd-backgrounds.md).
- **Evidence:** [guides/hd-backgrounds.md](guides/hd-backgrounds.md).

### Bank-function hooks and base-function imports for mods (`PLAN.md` item 16, session 218)
- **State:** Closed.
  - **Bank-function hooks:** `tools/merge_mod_syms.py` (`make mod-syms`) merges all 44 bank sections into `mods/reference/dump.toml`, `BankFunctionEntry` carries `rom_size` (`tools/gen_bank_funcs.py`, `tools/stubmap.py`), `librecomp` holds a separate `bank_hook_sections_by_rom` registry outside `sections_info` (`patches/n64modernruntime-ob64.patch`, `app/src/bank_overlays.cpp`), and a test mod hooking `func_ovlE_80198D28` and `func_ovlC_801AFC2C` fired at runtime with zero `InvalidHook` errors.
  - **Base-function exports:** `app/cmake/gen_base_exports.cmake` generates `base_exports.inc` at build time for `.main`, `.streamedA`, and `.streamedB` (1,292 unique permanently resident functions / 1,339 export names including 47 stripped `*_recomp` OS bridges), registered in `app/src/overlays.cpp` (`build-null`, `build-app`, `make web` passing); verified end-to-end with a test mod calling `osGetCount`, `func_80089534`, and `func_8016F500` (`"Heal Leaf"`) via `RECOMP_IMPORT("*", ...)`.
- **Evidence:** [notes-bank-hooks.md](notes-bank-hooks.md), [HANDOFF-2026-10-03-session123.md](HANDOFF-2026-10-03-session123.md).

### Static cross-bank dispatch & 100% static recomp coverage (`PLAN.md` item 6)
- **State:** Closed (100.00% static code coverage: 45 bank records across 35 units + 10 base sections, 5,038 registered function entries, 0 uncompiled code gaps, 0 ignored/stubbed functions, 0 un-recompiled RSP microcodes). Added bank unit `AI` for 16-byte record 5 (`0x0FA5F0..0x0FA600`), flipped `kAllStreamedRecords[5]` and `[16]` to `compiled = true` in `app/src/bank_overlays.cpp`, fixed metric accuracy in `tools/recompcov.py`, `tools/cross_bank.py`, and `tools/midfunc.py`, and dispatched the 1 genuine multi-bank resident call (`func_80176FB0 -> 0x80197B90`) while auditing all 29 remaining `.streamedB -> .streamedC` calls (all verified exclusive to `0x00008000` scenes). Remaining runtime playthrough coverage (~55% of compiled entries unexercised) is ongoing.

### Speed badge in fullscreen and hover handling (`PLAN.md` item 18)
- **State:** Closed. Replaced the separate borderless SDL window in `app/src/speed_badge.cpp` with an RT64 `SetRenderHooks` present-pass callback in `app/src/renderer.cpp` using `clearColor` rects (batched `<= 16` for Metal) and `font_glyph_rows`, removing the fullscreen skip and hover-hide logic. Verified on `build-app` via `OGRE_CAPTURE_PRESENT` (`1989/1989` exact badge pixels while `4x` active, `0` before/after) and `build-null`.

## 5. Browser (WebAssembly) Follow-ups

### Verify `permanent-suspend` mod in the browser (`PLAN.md` item 26)
- **State:** Closed. Verified via `node debug/probes/permanent_suspend.cjs` (headless and `--headed`): Run A (vanilla) blanks `0x30B0..0x30B3` to `00 00 00 00` (`4/32768` bytes changed); Run B (`ogre_permanent_suspend` enabled) reaches `0x0012 -> 0x0003` and keeps `0x30B0..0x30BB` at `98 da 84 20 51 75 65 73 74 4f 47 33` (`0/32768` bytes changed vs `assets/escort_suspend.bin`). Also fixed a startup race in `app/web/index.html` and `app/web/web.js` where `moduleReady()` fired before `onRuntimeInitialized` ran `__wasm_call_ctors` (10/10 sequential loads clean).
- **Evidence:** [HANDOFF-2026-11-23-session216.md](HANDOFF-2026-11-23-session216.md).

### Browser tutorial-field overlay (`PLAN.md` item 8(y))
- **State:** Closed. `testdraw`'s scratch range was moved below 8 MiB RDRAM (`0x00500000..0x00615800`) in session 224 ([HANDOFF-2026-12-09-session224.md](HANDOFF-2026-12-09-session224.md)). The low alpha (~0..4/255) on `comb=FCFF99FF/FF0DFE3F` over `0x37E5A8` (`fmt=4 siz=1`, 64x64 I8, not CI8) is retail behaviour: Cycle 0 computes `TEXEL0 * SHADE`, Cycle 1 multiplies by `PRIM.a`, and the game sets `PRIM.a = 6/255..11/255` on the tutorial field, matching RT64 and `docs/proofs/native-tutorial-practice-field.png`.
- **Evidence:** [HANDOFF-2026-10-31-session207.md](HANDOFF-2026-10-31-session207.md), [HANDOFF-2026-10-26-session201.md](HANDOFF-2026-10-26-session201.md), [HANDOFF-2026-12-09-session224.md](HANDOFF-2026-12-09-session224.md).

### Browser 3D widescreen capture and deployed site check (`PLAN.md` items 21, 24)
- **State:** Closed.
  - **Item 21 (3D widescreen):** Fixed `app/src/web_renderer.cpp` (`vertex_clip`) to gate the `0.75f` x-counter-scale to perspective projections only (`|m[3]| + |m[7]| + |m[11]| > 1e-6f`) so orthographic UI quads (such as the scene `0x0003` `NOTE` box parchment fill) no longer shrink inside their 2D borders. Verified via `make web`, `testdraw.cjs --flags 1024 --expect-dither`, and captured proof [proofs/web-mission-widescreen.png](proofs/web-mission-widescreen.png) (`851.77x480` 16:9 canvas, unstretched 3D terrain, full-width `NOTE` box).
  - **Item 24 (GitHub Pages):** Verified `https://lfarroco.github.io/ogre-battle-64-recomp/` matches `origin/main` across all 6 assets by SHA-256 with `crossOriginIsolated: true`, `sharedArrayBuffer: true`, `swControlled: true`, and zero console/network errors.
- **Evidence:** [HANDOFF-2026-10-25-session191.md](HANDOFF-2026-10-25-session191.md), [HANDOFF-2026-11-01-session209.md](HANDOFF-2026-11-01-session209.md).

## 6. Documentation & Reference Layer

### Register high-frequency guest addresses (`HANDOFF-2026-11-23-session217.md`)
- **State:** `make docs-stats` reports 218 registered of 2,083 mentioned guest addresses (231 total rows in [reference/addresses.tsv](reference/addresses.tsv); top 61 high-frequency addresses including `0x80214FA0`, `0x80197B90`, `0x801D0860`, `0x801AD5C0`, `0x80243E28`, `0x80243E10` are registered).
- **Next step:** Continue verifying and adding remaining unregistered addresses to [reference/addresses.tsv](reference/addresses.tsv) by topic as subsystems are touched.

### Split `docs/guides/app-build.md` (`HANDOFF-2026-11-23-session217.md`)
- **State:** Closed. Split [guides/app-build.md](guides/app-build.md) (1,688 lines) into build/run, [guides/env-knobs.md](guides/env-knobs.md) (413 lines), and [guides/diagnostics.md](guides/diagnostics.md) (900 lines), and updated links across `AGENTS.md`, `docs/README.md`, and `docs/guides/*` (`make docs-check` passing).

## 7. Enhancements & Future Features

### 60+ FPS via RT64 frame interpolation
- **State:** Phase 0 implemented (`OGRE_REFRESH_RATE=original|display|<hz>`, `REFRESH RATE` Settings row `ORIGINAL` / `60 HZ` / `DISPLAY` in `app/src/settings.{hpp,cpp}` and `app/src/ui.{hpp,cpp}`, automatic downgrade to `Original` when `game_speed > 1`, `[renderer] config:` logging in `app/src/renderer.cpp`, documented in [guides/env-knobs.md](guides/env-knobs.md)). Verified across `build-null`, `build-app`, `make web`, and RT64/Metal runs.
- **Next step:** Phase 1 — stabilize `viOriginalRate` via `app_->state->setRefreshRate` on 2↔3 VI jitter, and tag mission (`0x03`, `BankN`) and battle (`0x0E`, `BankW`/`BankX`) camera cuts and unit squads with `G_EX_MATRIXGROUP_V1` via `0x800E9BA0`.

### Widescreen / ultrawide frustum uncropping and HUD anchoring
- **Goal:** Widen 3D frustum culling on 16:9 / 21:9 so terrain and units do not pop in at 4:3 edges, and anchor 2D HUD elements cleanly to widescreen edges.
- **Next step:** Locate 3D culling checks in mission (`0x03`) and battle (`0x0E`) banks, and evaluate RT64 `G_EX_SET_RECT_ALIGN` for HUD elements.

### Native PC RTS mouse and keyboard controls
- **Goal:** Expand `map_cursor.cpp` and `mission_cursor.cpp` into optional PC-RTS ergonomics (left-click select/command, right-click cancel, drag/edge-pan, scroll-wheel zoom/speed, and unit/pause hotkeys) alongside gamepad input.

### Content browser (compendium and sound test)
- **Goal:** Build a browser (in-game overlay tab or companion tool) reading ROM tables to list units, classes, stats, items, drop tables, missions, and music (libaudio soundbank at `0x2B8B70`).
- **Next step:** Document ROM table layouts for classes, characters, items, missions, and BGM tracks.

### Showcase QoL mods and mod configuration UI
- **Goal:** Author QoL mods on top of [mods/include/ogre64.h](../mods/include/ogre64.h) (live Chaos Frame / liberation HUD, fast battle animations, hidden class requirements) and expose `mod.toml` options in the Esc overlay.

### HD texture packs (UI, fonts, portraits, backdrops)
- **Constraint:** Character sprites are composed of separate body pieces (head, arm, leg, torso), so naive per-tile AI upscaling introduces seam mismatches from missing context. Prioritize full backdrops, UI/HUD frames, fonts, and portraits first, or composite character pieces into full sheets before upscaling and slicing back.

### Quick-save / save-state UX (F5 / F9)
- **Goal:** Wrap the existing thread-parked RDRAM + overlay-map checkpoint mechanism (`ultramodern::checkpoint_pause_begin`) into versioned user-facing quick-save / quick-load slots.

### CI automated smoke and regression suite
- **Goal:** Wire `make preflight`, `tools/run-headless.sh` (`build-null`), and `debug/probes/{testdraw,permanent_suspend}.cjs` into GitHub Actions.
