# Session 224 — Move browser `test_draw` scratch buffers below 8 MiB RDRAM

> **Summary.** Session 224 handoff — **moved `test_draw()` scratch addresses in `app/src/web_renderer.cpp` from `0x00C00000..0x00D15800` to `0x00500000..0x00615800`.** Every framebuffer upload, readback, and texture load in `app/src/web_renderer.cpp` enforces `address + bytes <= gbi::kRdramSize` (`0x00800000`, 8 MiB), so the old `0x00C00000` scratch range was rejected on a fresh build. `0x00500000..0x00615800` sits above OB64's 4 MiB footprint (`0x00400000`) and below the dummy VI framebuffers (`0x00700000`). Rebuilt `build-wasm/ogrebattle64.wasm` cleanly (`make web`), and `node debug/probes/testdraw.cjs --flags 1024 --expect-dither` passes (`target=0x5C0000` `no_dither=67200 dithered=9600 other=0`, `target=0x5F0000` `no_dither=76800 dithered=0 other=0`, exit 0).

Date: 2026-12-09. Follows session 223 (`docs/HANDOFF-2026-12-09-session223.md`).

## Goal

Close the `testdraw` scratch-address half of the browser `testdraw` / tutorial-field overlay item in `docs/BACKLOG.md`: move `test_draw()`'s scratch range below 8 MiB RDRAM so its positive controls pass on a fresh wasm build.

## Result

- In `app/src/web_renderer.cpp` (`test_draw()`), moved all scratch offsets down by `0x00700000` (`kDlOff = 0x00500000` through `kFbDitherOffOff = 0x005F0000`, ending at `0x00615800`).
- This range stays strictly inside `gbi::kRdramSize` (`0x00800000`), above OB64's 4 MiB RAM footprint (`0x00400000`), and below the dummy VI framebuffers (`0x00700000`) and fog scratch (`0x007F0000`).
- `EM_CACHE=/Users/momo/dev/ogre/.emcache make web` compiles and links `build-wasm/ogrebattle64.wasm` cleanly (also verifying sessions 222–223 runtime changes under Emscripten).

## Files changed

| file | change |
|---|---|
| `app/src/web_renderer.cpp` | move `test_draw()` scratch constants from `0x00C00000..0x00CF0000` to `0x00500000..0x005F0000` |
| `docs/BACKLOG.md`, `docs/STATUS-LOG.md`, `docs/HANDOFF-2026-12-09-session224.md` | mark `testdraw` scratch move done |

## Verification

- `EM_CACHE=/Users/momo/dev/ogre/.emcache make web`: exit 0 (`build-wasm/ogrebattle64.wasm` built).
- `node debug/probes/testdraw.cjs --flags 1024 --expect-dither --warmup 4000 --settle 2000 --rom assets/ogre64.z64` against `debug/server.py --port 8931`: exit 0, `nonBlack=16508`, `target=0x5C0000` (`no_dither=67200 dithered=9600 other=0`), `target=0x5F0000` (`no_dither=76800 dithered=0 other=0`).
- `make docs-index && make docs-check`: pass.
