---
name: ogre-web-probe
description: Build, serve, and verify the Ogre Battle 64 WebAssembly browser port with Emscripten and Playwright probes.
---

# Ogre Battle 64 Web Build and Probes

## Building the WebAssembly Target

Build `build-wasm/ogrebattle64.js` and `build-wasm/ogrebattle64.wasm` with Emscripten:

```sh
EM_CACHE=/Users/momo/dev/ogre/.emcache make web
```

`make web` runs `web-mods-check` first. If `app/src/web_mods/bundled_mods.cpp` is missing, run `make example-mods && make web-mods` first.

Do not run concurrent `make web` builds or concurrent Playwright probe runs. Emscripten cache locking and shared Chromium/SwiftShader CPU load corrupt or time out parallel runs.

## Rule 15 Shared-Source Guard

Any file compiled by both native and Emscripten targets (listed in `app/CMakeLists.txt`'s `EMSCRIPTEN` source list, plus `app/src/gbi.cpp`, `app/src/bank_overlays.cpp`, `app/src/ram_key.cpp`) must not include native-only headers such as `sdl_platform.hpp`.

Guard native-only includes and their call sites with:

```cpp
#ifndef __EMSCRIPTEN__
#include "sdl_platform.hpp"
#endif
```

Run `EM_CACHE=/Users/momo/dev/ogre/.emcache make web` before finishing any edit to shared sources, `app/src/web_renderer.cpp`, `app/src/web_platform.cpp`, or `app/web/*`.

## Serving Locally

Wasm pthreads require `SharedArrayBuffer`, which requires COOP and COEP headers. Serve the repository root with:

```sh
python3 debug/server.py
```

This listens on `http://127.0.0.1:8931` with `Cross-Origin-Opener-Policy`, `Cross-Origin-Embedder-Policy`, `application/wasm`, and `Cache-Control: no-store`.

## Query-String Knobs

The browser build reads `OGRE_*` environment knobs from the page query string (`docs/guides/env-knobs.md`). Always include `OGRE_NO_AUDIO=1` (Rule 14):

```text
http://127.0.0.1:8931/app/web/?OGRE_NO_AUDIO=1&OGRE_SCENE=title&OGRE_SCENE_LOG=1
```

Common knobs: `OGRE_SCENE`, `OGRE_SAVE`, `OGRE_TAP_MS`, `OGRE_TAP_BUTTON`, `OGRE_TAP_SCENE_BUTTON`, `OGRE_S2D_TRACE`.

## Running Playwright Probes

All probes live in `debug/probes/` (documented in `docs/guides/web-probes.md`):

```sh
node debug/probes/scene.cjs --route tutorial-field --out /tmp/field
node debug/probes/testdraw.cjs
node debug/probes/testdraw.cjs --flags 32 --expect-fbtex
node debug/probes/permanent_suspend.cjs
node debug/probes/audio.cjs
node debug/probes/gamepad.cjs --secs 14
node debug/probes/save.cjs
```

Add new routes to `debug/probes/scene.cjs` instead of writing throwaway Playwright scripts. Use `--headed` with `audio.cjs` when measuring real frame-paced audio rates rather than headless SwiftShader rates.

## Live Page Inspection

When the page stays responsive but the game stops drawing (`tasks=` freezes), inspect guest state from the page context:

- `Module._ogre_guest_rdram(0)` reads guest RDRAM bytes.
- `Module._ogre_debug_threads()` dumps thread call chains, the running queue, and the scheduler ring.
