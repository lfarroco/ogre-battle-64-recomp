# Ogre Battle 64: Person of Lordly Caliber — PC Port Plan

Goal: a native Windows/Linux/macOS and WebAssembly port of **Ogre Battle 64:
Person of Lordly Caliber** (USA, Rev A) using static recompilation (`N64Recomp`,
`N64ModernRuntime`, `RT64`), with modern enhancements and modding support. This
is a bring-your-own-ROM port, not a matching decompilation.

This file lists planned future work. Past session work is recorded in
[docs/STATUS-LOG.md](docs/STATUS-LOG.md) and the per-session handoffs under
`docs/HANDOFF-*.md`. Active actionable tasks and their next steps are tracked in
[docs/BACKLOG.md](docs/BACKLOG.md). Working rules for AI agents are in
[AGENTS.md](AGENTS.md).

---

## Planned Work

### 1. Native Rendering & Display

- **60+ FPS via RT64 frame interpolation (Phase 1).** Stabilize
  `viOriginalRate` via `app_->state->setRefreshRate` on 2↔3 VI jitter, and tag
  mission (`0x03`, `BankN`) and battle (`0x0E`, `BankW`/`BankX`) camera cuts and
  unit squads with `G_EX_MATRIXGROUP_V1` via `0x800E9BA0`.
- **Widescreen / ultrawide frustum uncropping and HUD anchoring.** Locate and
  widen 3D frustum culling checks in mission (`0x03`) and battle (`0x0E`) banks
  so terrain and units do not pop in at 4:3 edges, and evaluate RT64
  `G_EX_SET_RECT_ALIGN` for 2D HUD elements.
- **Ungate `RESOLUTION` and `MSAA` settings.** Confirm zero visual artifacts on
  Windows/Vulkan/D3D12 (or via player testing) before removing the
  `OGRE_DISPLAY_EXPERIMENTS=1` gate.

### 2. Windows Release Verification

- **Explorer launch `error.log` capture.** Verify `app/src/main.cpp` preserves
  redirected `stdout`/`stderr` handles and reopens missing standard handles to
  `"NUL"` on Windows (`OGRE_CRASH_TEST=segv` and `cmd` redirection).
- **Periodic-hitch confirmation.** Measure `OGRE_DL_TRACE=1` on Windows with
  `OGRE_SNAP` unset vs `OGRE_SNAP=1`.
- **`RESTART GAME` relaunch.** Verify the Windows `_wspawnv` relaunch path.

### 3. Controls, UX & Saves

- **Native PC RTS mouse and keyboard controls.** Expand `app/src/map_cursor.cpp`
  and `app/src/mission_cursor.cpp` into optional PC-RTS ergonomics (left-click
  select/command, right-click cancel, drag/edge-pan, scroll-wheel zoom/speed,
  and unit/pause hotkeys) alongside gamepad input.
- **Quick-save / save-state UX (`F5` / `F9`).** Wrap the existing thread-parked
  RDRAM + overlay-map checkpoint mechanism
  (`ultramodern::checkpoint_pause_begin`) into versioned user-facing quick-save
  and quick-load slots.
- **Controller Pak copy/backup flow (low priority, deferred).** Implement the
  cartridge battery ↔ Controller Pak `Save`/`Load`/`Erase` flow on top of the
  existing `osPfs*` and `.mpk` device layer.
- **Audio above 1× game speed (deferred).** Test and support audio output when
  `GAME SPEED` is above `1×`.

### 4. Modding, Content & Assets

- **Showcase QoL mods and mod configuration UI.** Author QoL mods on top of
  [mods/include/ogre64.h](mods/include/ogre64.h) (live Chaos Frame / liberation
  HUD, fast battle animations, hidden class requirements) and expose `mod.toml`
  options in the Esc overlay.
- **Content browser (compendium and sound test).** Document ROM table layouts
  for classes, characters, items, drop tables, missions, and BGM tracks
  (libaudio soundbank at `0x2B8B70`), then build an in-game overlay tab or
  companion browser.
- **HD texture packs.** Build packs for backdrops, UI/HUD frames, fonts, and
  portraits first; composite multi-piece character sprites into full sheets
  before upscaling and slicing back to avoid tile-seam mismatches.

### 5. Infrastructure & Documentation

- **CI automated smoke and regression suite.** Wire `make preflight`,
  `tools/run-headless.sh` (`build-null`), and
  `debug/probes/{testdraw,permanent_suspend}.cjs` into GitHub Actions.
- **Guest address registry coverage.** Continue verifying and registering
  unregistered guest addresses in
  [docs/reference/addresses.tsv](docs/reference/addresses.tsv) as subsystems are
  touched.

---

## Working Documents

| Document | Holds |
|---|---|
| [AGENTS.md](AGENTS.md) | working rules and durable verified facts |
| [docs/BACKLOG.md](docs/BACKLOG.md) | active open items with current state and next steps |
| [docs/STATUS-LOG.md](docs/STATUS-LOG.md) | historical per-session status log |
| [docs/DECISIONS.md](docs/DECISIONS.md) | decision log and durable-decisions table |
| [docs/README.md](docs/README.md) | generated documentation index |
| [docs/guides/app-build.md](docs/guides/app-build.md) | build, run, saves, controls, overlay, and mods |
| [docs/guides/env-knobs.md](docs/guides/env-knobs.md) | `OGRE_*` environment variables and runtime flags |
| [docs/guides/diagnostics.md](docs/guides/diagnostics.md) | diagnostics toolkit, live console, checkpoints, RDRAM dumps |
