# Ogre Battle 64: Person of Lordly Caliber (PC port)

![Static Recompilation: 100%](https://img.shields.io/badge/static%20recompilation-100%25-brightgreen)

Static recompilation of the N64 game *Ogre Battle 64: Person of Lordly Caliber*
(USA, Rev A) to a native PC executable, using the [N64Recomp] toolchain.

This repository contains no game data. You must supply your own ROM dump.

## Web version

An experimental browser build runs at
https://lfarroco.github.io/ogre-battle-64-recomp/. It imports and exports saves
from the native version. The four bundled mods (`Skip Boot Logos`, `EXP
Overflow`, `Item Randomizer`, and `Permanent Suspend Save`) are compiled in and
can be toggled from the Options menu; loading external `.nrm` mods is not
supported in the browser. The renderer is documented in
[docs/guides/web-renderer.md](docs/guides/web-renderer.md).

## Technical whitepapers

A three-part technical whitepaper series documents the architecture, N64
hardware discoveries, graphics/WebAssembly work, and debugging methodology
behind the port:

- Hosted site: https://lfarroco.github.io/ogre-battle-64-recomp/papers/
- Repository source: [docs/papers/index.md](docs/papers/index.md)
  - Paper 1: [Static Recompilation and N64 Internals](docs/papers/01-static-recompilation-n64.md)
  - Paper 2: [Graphics Faithfulness, WebAssembly, Audio, and AOT Modding](docs/papers/02-graphics-wasm-audio-mods.md)
  - Paper 3: [Debugging Methodology and Multi-Session Human–AI Engineering](docs/papers/03-debugging-ai-engineering.md)

## Requirements

The port needs an x86-64 CPU, or Apple Silicon on macOS. Its graphics
requirements come from RT64, which renders through Direct3D 12 (Shader Model
6.0), Vulkan 1.2 or Metal. The OS must be Windows 10/11, macOS 11 or newer, or a
glibc Linux with Vulkan 1.2. It needs 2 GB of RAM and about 150 MB of disk
space. A keyboard is sufficient to play; a gamepad and audio device are
optional.

In practice, players have needed only an up-to-date graphics driver. If the game
crashes at startup, update the driver first.

Game data is a 40 MB Ogre Battle 64 (USA, Rev A) dump in `.z64`, `.n64` or
`.v64`.

## AI disclosure

The port is largely written by AI models, as an experiment in agent-driven
recompilation.

## Status

**100% static recompilation** (`tools/recompcov.py`):

- **MIPS code:** 100.00% of the ROM code span (`0x001000..0x2B8B70`, excluding the `0x0DDF80..0x0E4910` data blob) is recompiled across 10 base sections and 45 streamed overlay records (35 bank units), totalling 5,038 registered functions (no uncompiled gaps or stubbed functions).
- **RSP microcodes:** audio (`0x8009E050`) and njpeg (`0x8009ED80`) microcodes are recompiled; F3DEX2 and S2DEX2 graphics lists are rendered by RT64 (native) and WebGL2 (browser).
- **Playthrough verification:** the native port has been played from start to finish ([full playthrough playlist](https://www.youtube.com/watch?v=Tuwyd_KH7qY&list=PLI6jUhbYKEqg)).

See [PLAN.md](PLAN.md) and [docs/BACKLOG.md](docs/BACKLOG.md) for the full plan, current status and open work.

## Directory layout

```
app/                   the port's CMake project (the executable)
assets/                your ROM (gitignored; big-endian .z64 expected)
asm/                   splat-generated disassembly
config/                every config the build reads
config/config.yaml     splat config (segments, vram mapping)
config/config.toml     N64Recomp config
config/banks/          per-unit splat and N64Recomp configs
config/symbols/        symbol addresses and relocation lists
config/rsp-*.toml      RSPRecomp configs (njpeg, audio)
debug/                 headless-browser probes for the wasm build
docs/                  documentation, guides and session handoffs
patches/               patches for N64Recomp, N64ModernRuntime and RT64
tools/rt64-plume-sdl.patch
                       SDL 2.0.22 guard for older SDL2 releases
Makefile               assemble, link and recompile
PLAN.md                the project plan
```

## Developing

Build from source: [docs/DEVELOPING.md](docs/DEVELOPING.md). Package a release:
[docs/DISTRIBUTION.md](docs/DISTRIBUTION.md).

## Legal

Ogre Battle 64 © Quest / Nintendo. This project is for preservation and
interoperability research. Do not distribute the ROM or its extracted assets.

[N64Recomp]: https://github.com/N64Recomp/N64Recomp
