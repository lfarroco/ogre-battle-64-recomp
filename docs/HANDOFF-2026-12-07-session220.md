# Session 220 handoff — Item Randomizer save-load SIGBUS fixed and open-work backlog documented

> **Summary.** Session 220 handoff — **Item Randomizer save-load SIGBUS fixed and open-work backlog documented.** `context_from_regenerated_list` in `tools/N64ModernRuntime/librecomp/src/mods.cpp` translated every code-section relocation's `target_section` from its ELF section index (`6` for `.main`) to its `code_sections` table index (`1`). `LiveRecompilerCodeHandle::populate_reference_symbols` needs `code_section_index` for `R_MIPS_26` function calls, while `LiveGenerator` indexes `section_addresses[target_section]` (keyed by ELF section index) for `R_MIPS_HI16`/`R_MIPS_LO16`. Translating `HI16`/`LO16` made the live-recompiled `func_800749C0` read `section_addresses[1]` (`0`) instead of `section_addresses[6]` (`0x80070C60`), turning `0x80074A68`/`0x80074A70` (`RELOC_HI16/LO16(6, 0x375F0)`) into `0x000375F0` and faulting at `rdram + 0x800375F0`. Restricting the translation to `R_MIPS_26` fixes the crash; `patches/n64modernruntime-ob64.patch` is updated, `make patch-check` passes, and `build-null` loads slot 0 (`0x0012 -> 0x0005`, `EXIT=0`) with `ogre_item_randomizer` alone and with all four bundled mods enabled. Active open items are summarized in `docs/BACKLOG.md`.

## Goal

Document the project's active open-work items for future sessions, then root-cause and fix the Item Randomizer save-load `SIGBUS` (`PLAN.md` item 16).

## Result

1. **Backlog documented (`docs/BACKLOG.md`).** Active open items from `PLAN.md` and sessions 217–219 are collected in `docs/BACKLOG.md` by category (crashes, native rendering, release hygiene, features/modding, browser follow-ups, documentation) and indexed in `docs/README.md`.

2. **Item Randomizer save-load `SIGBUS` root-caused and fixed (`tools/N64ModernRuntime/librecomp/src/mods.cpp`, `patches/n64modernruntime-ob64.patch`).**
   - `mods/item-randomizer/src/item_randomizer.c` attaches `RECOMP_HOOK("func_800749C0")`, so `N64ModernRuntime` live-recompiles `func_800749C0` through `context_from_regenerated_list` (`tools/N64ModernRuntime/librecomp/src/mods.cpp:1472`) and `LiveGenerator` (`tools/N64ModernRuntime/N64Recomp/LiveRecomp/live_generator.cpp`).
   - In `func_800749C0` (`build/ogrebattle64.elf`), slots 15 (suspend) and 14 (config) return before the normal-slot field loop at `0x80074A68`. Loading a normal save slot (slot 0 or 1) enters `0x80074A68`:
     - `0x80074A68`: `lui $v0, 0x800B` (`RELOC_HI16(6, 0x375F0)`)
     - `0x80074A6C`: `addu $v0, $v0, $s0`
     - `0x80074A70`: `lw $v0, -0x7DB0($v0)` (`RELOC_LO16(6, 0x375F0)`)
   - `recomp::overlays::init_overlays` (`tools/N64ModernRuntime/librecomp/src/overlays.cpp:613`) writes `section_addresses[code_section.index] = code_section.ram_addr`, so `section_addresses` is indexed by ELF section index (`6` for `.main` -> `0x80070C60`; `section_addresses[1]` is `0`).
   - `LiveGenerator` (`live_generator.cpp:881`) computes `inputs.reference_section_addresses + ctx.reloc_section_index`, where `inputs.reference_section_addresses` is `section_addresses` (`mods.cpp:2207`).
   - `context_from_regenerated_list` (`mods.cpp:1563-1570`) translated `reloc_in.target_section` via `get_code_section_index_from_section_index` (`6 -> 1`) for every relocation targeting a code section. `populate_reference_symbols` (`mods.cpp:661`) requires `code_section_index` only for `R_MIPS_26` function calls. Translating `R_MIPS_HI16`/`R_MIPS_LO16` made `LiveGenerator` read `section_addresses[1]` (`0`), computing guest address `0x000375F0` and faulting on host read `rdram + 0x800375F0`.
   - `context_from_regenerated_list` now applies `translated_section = code_section_index` only when `reloc_out.type == N64Recomp::RelocType::R_MIPS_26`, leaving `R_MIPS_HI16`/`R_MIPS_LO16` on their ELF section index.

## Evidence and Verification

- **Before fix (`build-null/ogrebattle64`, pre-patch):** loading a slot-0-only copy of `build-app/saves/ogrebattle64-us-rev1.bin` (`0x30B0..0x30BF` zeroed so Load Game selects slot 0 instead of the suspend record) with `OGRE_MOD_TEST=1 OGRE_SCENE=title OGRE_SPEED=8 OGRE_NO_AUDIO=1 SDL_VIDEODRIVER=dummy OGRE_TAP_MS=300 OGRE_TAP_SCENE_BUTTON="title:start:6,0x12:a:6"` and `ogre_item_randomizer` enabled exited with `EXIT=138` (`SIGBUS`), `n64 thread: 4`, fault address `0x184E4A5F0` (ending in `0x5F0`).
- **After fix (`build-null/ogrebattle64`, patched):**
  - Same route with `ogre_item_randomizer` enabled: `EXIT=0`, `[scene] t=1772ms id=0x0012` -> `[scene] t=2633ms id=0x0005` (world map), ran cleanly to `exit_after_ms=8000`.
  - Same route with all four bundled mods enabled (`ogre_exp_overflow`, `ogre_skip_boot_logos`, `ogre_permanent_suspend`, `ogre_item_randomizer`): `EXIT=0`, `0x0009 -> 0x0004` (boot logos skipped) -> `0x0012 -> 0x0005`, ran cleanly to `exit_after_ms=8000`.
- **`make patch-check`:** `PASS` (patch regenerated via `make patch-fix`).
- **`make docs-index && make docs-check`:** `PASS`.
- **Not built on this host:** `build-app` failed during RT64 Metal shader compilation (`cannot execute tool 'metal' due to missing Metal Toolchain; use: xcodebuild -downloadComponent MetalToolchain`). `build-null` compiled `librecomp` and linked cleanly.

## Files changed

- `tools/N64ModernRuntime/librecomp/src/mods.cpp` (vendored, gitignored): restrict `code_section_index` translation in `context_from_regenerated_list` to `R_MIPS_26`.
- `patches/n64modernruntime-ob64.patch`: updated patch carrying the `mods.cpp` fix.
- `docs/BACKLOG.md`: new active open-work summary for future sessions.
- `PLAN.md`, `docs/STATUS-LOG.md`, `docs/README.md`, `docs/HANDOFF-2026-12-07-session220.md`.

## Probes

None. No game code or recompiled C was instrumented. Temporary scratch files under `/tmp/ogre-repro-220*` and `/tmp/ogre-slot0-only.bin` were deleted.
