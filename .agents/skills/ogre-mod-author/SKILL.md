---
name: ogre-mod-author
description: Write, compile, package, and test Ogre Battle 64 mods using mods/include/ogre64.h, RecompModTool, streamed bank hooks, and base-function imports.
---

# Ogre Battle 64 Mod Authoring

## SDK Header and Imports

Include `mods/include/ogre64.h` (via `-I ../include` or a mod-local `include/` copy). It defines:

- Hook target macros (`OGRE_FN_*`) for resident `.main` functions (e.g. `OGRE_FN_FRAME_UPDATE`, `OGRE_FN_SAVE_SLOT_ERASE`) and streamed bank functions (`OGRE_FN_BANKC_*`, `OGRE_FN_BANKM_*`, `OGRE_FN_BANKN_*`, `OGRE_FN_BANKS_*`, `OGRE_FN_BANKAH_*`).
- Hook attributes: `RECOMP_HOOK(OGRE_FN_...)`, `RECOMP_HOOK_RETURN(OGRE_FN_...)`, `RECOMP_PATCH`, `RECOMP_FORCE_PATCH`, `RECOMP_EXPORT`, `RECOMP_CALLBACK`.
- Base-game and runtime wrappers built on `RECOMP_IMPORT("*", ...)`: `ogre_log`, `ogre_recomp_alloc`, `ogre_recomp_free`, `ogre_os_get_count`, `ogre_os_get_time`, checksums, inventory helpers, asset/LZ loaders, save-slot functions, and `ogre_bzero`/`ogre_memcpy`/`ogre_malloc`/`ogre_free`.
- Verified guest-RAM addresses, volatile accessors, and structs (`OgreInventorySlot`, `OgreObjectDropEntry`, `OgreSpriteEntry`, `OgreSceneDescriptor`, `OGRE_ACTIVE_SCENE_ID`, `OGRE_PENDING_SCENE`, `OGRE_GOLD`, `OGRE_CHAOS_FRAME`, `OGRE_INVENTORY_278`, `OGRE_SAVE_IMAGE`).

Use `RECOMP_IMPORT("*", <signature>)` to call any symbol listed in `mods/reference/dump.toml`.

## Reference Symbols

Regenerate the base-game and bank symbol tables after any ELF or bank change:

```sh
make mod-syms
```

This runs `tools/merge_mod_syms.py` against `build/ogrebattle64.elf` and `build/bank*.elf`, writing `mods/reference/dump.toml` and `mods/reference/data_dump.toml`.

## Mod Layout and Manifest

Place each mod under `mods/<name>/` with `mod.toml`, `mod.ld`, and `src/*.c`. In `mod.toml`:

- Set `game_id = "ogrebattle64"` and `minimum_recomp_version = "0.1.0"`.
- Set `enabled_by_default = false` for shipped example mods unless the mod is intended to default on.
- Point `[inputs]` at `elf_path = "build/mod.elf"`, `func_reference_syms_file = "../reference/dump.toml"`, and `data_reference_syms_files = [ "../reference/data_dump.toml" ]`.

## Compiling and Packaging

Compile mod C sources as freestanding big-endian MIPS II and package with `tools/N64Recomp/build/RecompModTool`:

```sh
mips-linux-gnu-gcc -mips2 -march=mips2 -mno-check-zero-division -mabi=32 -O2 -G0 \
  -mno-abicalls -mno-odd-spreg -fno-builtin -ffreestanding -nostdinc -fno-pic -fno-pie \
  -Wall -Wextra -Wno-unused-parameter -I include -I ../include -c src/<file>.c -o build/<file>.o

mips-linux-gnu-ld -nostdlib -T mod.ld --unresolved-symbols=ignore-all --emit-relocs \
  -e 0 -o build/mod.elf build/<file>.o

tools/N64Recomp/build/RecompModTool mods/<name>/mod.toml build/mods
```

`-mno-check-zero-division` avoids `teq` traps that `RecompModTool` rejects.

To build all example mods (or a single mod) using local `mips-linux-gnu-gcc` or the Docker fallback:

```sh
make example-mods
tools/build-example-mods.sh mods/<name>
```

Outputs are written to `build/mods/<mod_filename>.nrm`.

## Testing in Native Headless Mode

Copy the `.nrm` into a temporary `OGRE_PREF_DIR/mods/` directory and run with `tools/run-headless.sh --null`:

```sh
mkdir -p /tmp/ogre-mod-test/mods
cp build/mods/<name>.nrm /tmp/ogre-mod-test/mods/
OGRE_NO_AUDIO=1 OGRE_PREF_DIR=/tmp/ogre-mod-test OGRE_SCENE=title OGRE_SCENE_LOG=1 \
  tools/run-headless.sh --null
```

Check `OGRE_PREF_DIR/mods.json` to enable a mod that has `enabled_by_default = false`.

## Bundling for the Browser Build

The WebAssembly build recompiles bundled mods ahead of time because wasm cannot live-recompile `.nrm` code. After `make example-mods`, regenerate the bundled web mod C++ and rebuild wasm:

```sh
python3 tools/gen_web_mods.py
python3 tools/web_mod_hooks.py
EM_CACHE=/Users/momo/dev/ogre/.emcache make web
```

`make web-mods` runs both Python scripts in sequence. Verify bundled mods in Chromium with a probe such as `node debug/probes/permanent_suspend.cjs`.
