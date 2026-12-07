# Open Work Backlog

Active work items extracted from [PLAN.md](../PLAN.md) and the session 217–219 handoffs so future sessions can pick a task without scanning the full open-work history. Each item links to its source section and evidence.

Update this file when an item closes or its next step changes, then run `make docs-index && make docs-check`.

## 1. Crashes

No active deterministic crashes remain. `PLAN.md` item 16 (Item Randomizer save-load `SIGBUS` at `rdram + 0x800375F0`) was fixed in session 220 ([HANDOFF-2026-12-07-session220.md](HANDOFF-2026-12-07-session220.md)). `PLAN.md` item 17 (tutorial entry `SIGBUS`, same `0x5F0` address shape) is non-reproducible and shares the same `func_800749C0` save-read hook path.

## 2. Native Rendering & Fidelity

### Title sprite green border regression (`PLAN.md` item 3)
- **Symptom:** A transparent sprite composites opaquely for 1–3 presents on a type's first appearance, showing a `(0,132,0)` border.
- **Lead:** The failing draw reaches `M == PM_FRAMEBUFFER_COLOR` with `forceBlend` set and returns `finalAlpha = 1` instead of the combiner alpha (`rt64_blender.h`). Present across all buildable RT64 states back to `52f7160`.
- **Next step:** Log `otherMode.forceBlend()`, `cycleType()`, `combinerCycles`, and `blenderInputs()` in the shader at the tagged draws and compare with the CPU's values for the same `omL`.
- **Evidence:** [HANDOFF-2026-09-21-session96.md](HANDOFF-2026-09-21-session96.md) §2–§3.

### Credits screen (`0x11`) artifacts and three leak-shaped `jal`s (`PLAN.md` item 4)
- **Symptom:** The credits screen plays, but its backgrounds carry artifacts. Three `jal` sites emit the call-plus-early-`return` shape that leaks the frame-pump stack if reached.
- **Evidence:** [HANDOFF-2026-09-19-session86.md](HANDOFF-2026-09-19-session86.md) §5, [HANDOFF-2026-09-19-session85.md](HANDOFF-2026-09-19-session85.md) §8.

### RESOLUTION and MSAA visual artifacts (`PLAN.md` item 14)
- **Symptom:** Both settings reach RT64, but player runs showed uncharacterised visual artifacts. Both ship gated behind `OGRE_DISPLAY_EXPERIMENTS=1`.
- **Next step:** Capture an A/B of a named screen at native vs `2x` resolution and MSAA off vs `4x`.
- **Evidence:** [HANDOFF-2026-10-01-session121.md](HANDOFF-2026-10-01-session121.md).

## 3. Release Hygiene, Diagnostics & Audio

### Gate shipped debug logging, trace hooks, and audio shim (`PLAN.md` item 12)
- **(a) Log gating:** Gate `[rsp]` (116 lines/s) and per-display-list `[renderer]` stdout lines, and opt into them in `make smoke`, `tools/smoke-dist.sh`, and CI `runlog.py --check`.
- **(b) Trace hook overhead:** Make disabled function entry/return trace hooks (28 + 4 instructions at 5,316 sites) a load-and-branch in `patches/n64recomp-ob64.patch`, regenerate game code, and re-measure stutter.
- **(c) Audio shim:** Fire real `OS_EVENT_AI` when a buffer drains so the `0x800C49E8` auto-response shim can be removed.
- **Evidence:** [HANDOFF-2026-10-01-session117.md](HANDOFF-2026-10-01-session117.md).

### Windows Explorer launch empty `stdout`/`stderr` in `error.log` (`PLAN.md` item 1 residual)
- **Symptom:** Windows crashes launched from Explorer start with NULL standard handles, so `crash_log` captures 0 lines of `stdout`/`stderr` and omits device/driver info.
- **Next step:** Assign fds 1/2 a real destination before `crash_log::install`, and stop the `AttachConsole` branch from freopening `CONOUT$` over an inherited redirection.
- **Evidence:** [HANDOFF-2026-09-30-session119.md](HANDOFF-2026-09-30-session119.md).

### Windows periodic-hitch confirmation and hang dump (`PLAN.md` item 11)
- **Next step:** Measure `OGRE_DL_TRACE=1` on Windows with `OGRE_SNAP` unset vs `OGRE_SNAP=1`. Add a frame-counter-triggered hang dump at zero periodic cost.
- **Evidence:** [HANDOFF-2026-10-01-session116.md](HANDOFF-2026-10-01-session116.md).

### Native `RESTART GAME` verification in RT64/Metal (`PLAN.md` item 25)
- **Symptom:** `RESTART GAME` is verified on `build-null` (`SDL_VIDEODRIVER=dummy`) only.
- **Next step:** Verify the relaunch path in the real RT64/Metal window on macOS and on Windows (`_wspawnv`).
- **Evidence:** [HANDOFF-2026-11-02-session212.md](HANDOFF-2026-11-02-session212.md).

## 4. Features, Modding & Static Coverage

### True HD backgrounds via RT64 texture replacement (`PLAN.md` item 10)
- **Symptom:** `mods/backgrounds/` reskins backdrops at native 320x240 and hardcodes the cathedral's four-chunk layout.
- **Next step:** Wire RT64 `TextureCache::loadReplacementDirectory` (TMEM-hash keyed) and record a backdrop hash from a run.
- **Evidence:** [guides/hd-backgrounds.md](guides/hd-backgrounds.md).

### Bank-function hooks and base-function imports for mods (`PLAN.md` item 16, session 218)
- **Symptom:** Mods cannot call `.main` functions directly (`R_MIPS_26` from `0x81000000` to `0x80xxxxxx`) and cannot hook streamed bank functions.
- **Next step:** Implement merged `mod-syms` dump, hook-section registry outside `sections_info`, and `rom_size` on `BankFunctionEntry`.
- **Evidence:** [notes-bank-hooks.md](notes-bank-hooks.md), [HANDOFF-2026-10-03-session123.md](HANDOFF-2026-10-03-session123.md).

### Static cross-bank dispatch backlog (`PLAN.md` item 6)
- **State:** `make cross-bank-check` reports 949 direct calls from `.main` into swappable RAM across 235 targets; `tools/stubmap.py report` lists 282 bank-selection candidates.
- **Next step:** Convert targets to `LOOKUP_FUNC` via `python3 tools/cross_bank.py dispatch --only …` as paths are exercised.

### Speed badge in fullscreen and hover handling (`PLAN.md` item 18)
- **Symptom:** The speed badge is a separate borderless SDL window, so it does not appear in fullscreen and hides on pointer hover.
- **Next step:** Render the badge inside RT64's frame or via a port-submitted display list.

## 5. Browser (WebAssembly) Follow-ups

### Verify `permanent-suspend` mod in the browser (`PLAN.md` item 26)
- **State:** `RECOMP_PATCH` on `func_80074834` is registered and injected in wasm, but loading a suspend save and verifying SRAM `0x30B0` remains intact has not been played through in the browser.
- **Evidence:** [HANDOFF-2026-11-23-session216.md](HANDOFF-2026-11-23-session216.md).

### Browser `testdraw` scratch address and tutorial-field overlay (`PLAN.md` items 8(y), 22)
- **Next step:** Move `testdraw`'s scratch below 8 MiB RDRAM so its positive control passes on a fresh build. Investigate why the whole-field overlay (`comb=FCFF99FF`, 64x64 CI8 tile `0x37E5A8`) contributes alpha ~0 on the tutorial field.
- **Evidence:** [HANDOFF-2026-10-31-session207.md](HANDOFF-2026-10-31-session207.md), [HANDOFF-2026-10-26-session201.md](HANDOFF-2026-10-26-session201.md).

### Browser 3D widescreen capture and deployed site check (`PLAN.md` items 21, 24)
- **Next step:** Capture the 3D widescreen frame on an idle host (mission/dialogue route), and re-verify the deployed GitHub Pages bundle after session 219's `dist-web/` rebuild.
- **Evidence:** [HANDOFF-2026-10-25-session191.md](HANDOFF-2026-10-25-session191.md), [HANDOFF-2026-11-01-session209.md](HANDOFF-2026-11-01-session209.md).

## 6. Documentation & Reference Layer

### Register high-frequency guest addresses (`HANDOFF-2026-11-23-session217.md`)
- **State:** `make docs-stats` reports 157 registered of 2,077 mentioned guest addresses. Top unregistered addresses: `0x80214FA0` (x85), `0x80197B90` (x71), `0x801D0860` (x67), `0x801AD5C0` (x66), `0x80243E28` (x63), `0x80243E10` (x49).
- **Next step:** Verify and add rows to [reference/addresses.tsv](reference/addresses.tsv) by topic.

### Split `docs/guides/app-build.md` (`HANDOFF-2026-11-23-session217.md`)
- **State:** [guides/app-build.md](guides/app-build.md) is 2,953 lines covering build setup, `OGRE_*` knobs, and diagnostics.
- **Next step:** Split into build, knobs, and diagnostics guides and update links.
