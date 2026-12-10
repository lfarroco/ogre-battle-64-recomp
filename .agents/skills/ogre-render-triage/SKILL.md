---
name: ogre-render-triage
description: Diagnose native RT64 and WebGL2 rendering or RDP bugs in Ogre Battle 64 using Rule 8 faithfulness checks, display-list decoding, and RT64 patch sync.
---

# Ogre Battle 64 Rendering Triage

## Rule 8 Faithfulness Checks

Run these five checks before blaming game logic or patching rendering code (full recipes in `docs/guides/emulator-first.md`):

1. **GBI ucode identity**: Hash the task's ucode with XXH3-64 and look it up in RT64's database. `OGRE_DL_DECODE` and `OGRE_DL_ANALYZE` decode every list as F3DEX2; do not infer a ucode from their output.
2. **Swallowed RSP tasks**: Run `python3 tools/runlog.py <run.log>` to flag non-gfx tasks stubbed by `app/src/rsp.cpp` (only recompiled njpeg and audio microcodes run).
3. **Resident code and tails**: Run `python3 tools/rdram.py <dump.bin> banks` to confirm which bank module is resident in each swappable RAM window, and run `make midfunc` to check for prologue-less shared tails.
4. **Asset bytes**: Decode compressed assets independently with `python3 tools/ogrelz.py` and verify the stream ends on its declared payload boundary before blaming buffer contents.
5. **Recompiler faithfulness**: Disassemble the ELF (`mips-linux-gnu-objdump -d build/ogrebattle64.elf --start-address=0x... --stop-address=0x...` or `build/bank*.elf`) and compare against generated C and raw ROM bytes. A `jal` delay slot runs once before the callee.

## Native Capture and Display-List Decoding

Always set `OGRE_NO_AUDIO=1` on every run (Rule 14). Start at the title screen with `OGRE_SCENE=title` when full boot is unneeded (Rule 13).

Capture the RT64 VI render target and decode display lists:

```sh
OGRE_NO_AUDIO=1 OGRE_SCENE=title OGRE_CAPTURE_TARGET=/tmp/rt64-cap \
  OGRE_DL_DECODE=all OGRE_EXIT_AFTER_MS=12000 \
  tools/run-headless.sh --app > /tmp/rt64-run.log 2>&1
```

Convert the captured `R16G16B16A16_UNORM` readback (`<path>.<n>.bin`, 8 bytes/texel) into a PNG by passing the target width and height:

```sh
python3 tools/rt64_target.py /tmp/rt64-cap.<n>.bin /tmp/rt64-cap.<n>.png 320 240
```

For played-state texture bugs, arm a bounded capture key (`OGRE_TEX_TRACE_KEY=<1..9>`, `OGRE_TEX_TRACE_MS=<n>`, `OGRE_TEX_TRACE_IMAGES=1`, `OGRE_RAM_KEY=<1..9>`) and read the written files from disk (`docs/guides/env-knobs.md`).

## RT64 Texture Pack Dumping and Loading

Dump RT64's decoded textures (4 KiB `.tmem` and `.tile.json` per texture) into a directory without opening a dialog:

```sh
OGRE_NO_AUDIO=1 OGRE_DUMP_TEX=/tmp/ogre-tex-dump tools/run-headless.sh --app
```

Test a replacement texture pack (`.rtz`, `.zip`, or folder with `rt64.json`) by pointing `OGRE_TEX_DIR` at it:

```sh
OGRE_NO_AUDIO=1 OGRE_TEX_DIR=/path/to/pack OGRE_CAPTURE_TARGET=/tmp/tex-cap \
  tools/run-headless.sh --app
```

See `docs/guides/hd-backgrounds.md` for `rt64.json` format and verification steps.

## Syncing RT64 and Plume Patches

`tools/RT64` is a gitignored submodule. Never stage or commit changes inside `tools/RT64`.

After editing any file under `tools/RT64` (including Plume), sync the tracked patch files and verify they match pristine upstream:

```sh
make patch-fix && make patch-check
```

`tools/patchcheck.py` rewrites the tracked patch files in the repository so CI and release builds apply the same changes to a clean checkout.
