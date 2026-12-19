# Open Work Backlog

Open work items for the Ogre Battle 64 recompilation port. Each item links to its source section and evidence where applicable.

Remove an item when it closes, update its next step as work progresses, and run `make docs-index && make docs-check`.

## 1. Native Rendering & Fidelity

### RESOLUTION and MSAA visual artifacts
- **State:** `OGRE_DISPLAY_EXPERIMENTS=1` gates `RESOLUTION` and `MSAA` in Settings. On macOS RT64/Metal (`build-app`), five captured screens (`0x04`, `0x12`, `0x03` briefing, `0x02` cathedral, live `0x03` field) show no corruption or seam artifacts across `native`/`2x` and `off`/`4x` MSAA.
- **Next step:** Confirm on Windows/Vulkan/D3D12 (or with player testing) before removing the `OGRE_DISPLAY_EXPERIMENTS=1` gate.
- **Evidence:** [HANDOFF-2026-10-01-session121.md](HANDOFF-2026-10-01-session121.md).

## 2. Windows Verification & Diagnostics

### Windows Explorer launch empty `stdout`/`stderr` in `error.log`
- **State:** `app/src/main.cpp` preserves redirected `stdout`/`stderr` handles in the `AttachConsole` branch and reopens missing standard handles to `"NUL"` before `ogre::crash_log::install`.
- **Next step:** Verify on Windows (NULL-handle `OGRE_CRASH_TEST=segv` and `cmd /c "ogrebattle64.exe > run.log 2>&1"`).
- **Evidence:** [HANDOFF-2026-09-30-session119.md](HANDOFF-2026-09-30-session119.md).

### Windows periodic-hitch confirmation
- **State:** Frame-counter-triggered hang dump (`OGRE_HANG_DUMP_MS`, default `5000` ms) is implemented in `app/src/main.cpp`, `app/src/renderer.cpp`, and `app/src/null_renderer.cpp`.
- **Next step:** Measure `OGRE_DL_TRACE=1` on Windows with `OGRE_SNAP` unset vs `OGRE_SNAP=1`.
- **Evidence:** [HANDOFF-2026-10-01-session116.md](HANDOFF-2026-10-01-session116.md).

### Windows `RESTART GAME` verification
- **State:** macOS `posix_spawn` relaunch is verified in RT64/Metal; the Windows `_wspawnv` relaunch path is unverified.
- **Next step:** Verify the relaunch path on Windows (`_wspawnv`).
- **Evidence:** [HANDOFF-2026-11-02-session212.md](HANDOFF-2026-11-02-session212.md).

## 3. Documentation & Reference Layer

### Register high-frequency guest addresses (`HANDOFF-2026-11-23-session217.md`)
- **State:** `make docs-stats` reports 218 registered of 2,083 mentioned guest addresses (231 rows in [reference/addresses.tsv](reference/addresses.tsv)).
- **Next step:** Verify and add remaining unregistered addresses to [reference/addresses.tsv](reference/addresses.tsv) by topic as subsystems are touched.

## 4. Enhancements & Future Features

### 60+ FPS via RT64 frame interpolation
- **State:** Phase 0 (`OGRE_REFRESH_RATE`, `REFRESH RATE` Settings row, `game_speed > 1` downgrade) is implemented in `app/src/settings.{hpp,cpp}`, `app/src/ui.{hpp,cpp}`, and `app/src/renderer.cpp`.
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
