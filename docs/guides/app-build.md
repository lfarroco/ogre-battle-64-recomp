# Building and running the PC port app

The app (`app/`) compiles the recompiled game code against `N64ModernRuntime`
and links the renderer (RT64), then boots the game on your ROM.


Companion guides:

- [Environment knobs and runtime flags](env-knobs.md) — every `OGRE_*` variable, browser query knobs, mouse-cursor controls, and scene/step forcing.
- [Diagnostics toolkit](diagnostics.md) — frame captures, RDRAM dumps, the live console, checkpoints, watchpoints, browser diagnostics, and offline inspection tools.

## Prerequisites

- CMake ≥ 3.20 and a C++20 compiler (clang/gcc/msvc).
- SDL2. On macOS: `brew install sdl2` (installs `sdl3` + `sdl2-compat`).
- macOS: the Xcode Metal Toolchain. Xcode 26 does not install it by default,
  and RT64's shader build then fails with `cannot execute tool 'metal' due to
  missing Metal Toolchain`. Check with `xcrun -sdk macosx metal --version` and
  install it once with `xcodebuild -downloadComponent MetalToolchain`
  (about 700 MB).
- The toolchain from the main [PLAN.md](../../PLAN.md) reproduce section
  (splat, mips binutils, the N64Recomp and N64ModernRuntime vendored clones, and
  the RT64 submodule).
- Your own big-endian `.z64` dump at `assets/ogre64.z64`.

## Regenerating the recompiled code (start here on a fresh clone)

**A fresh clone cannot build the app.** The recompiled C is *generated*, not
committed: `RecompiledFuncs/`, 34 `Bank*Funcs/`, `RspFuncs/` and
`app/src/bank_funcs.inc` are all gitignored, because they are the recompiler's
output from a ROM that cannot be redistributed. You need your own ROM and one
command:

```sh
make regenerate
```

That runs the whole pipeline in the one order that works:

| step | what it produces |
|---|---|
| `make resplit` | `asm/`, `assets/*.bin`, `ogrebattle64.ld`, `config/symbols/undefined_*_auto.txt` (splat) |
| `make` | `build/ogrebattle64.elf` (assemble + link the MIPS ELF) |
| `make bank-recomp` | `Bank*Funcs/`, `app/src/bank_funcs.inc` (the 34 streamed-bank units) |
| `make recomp` | `RecompiledFuncs/` (N64Recomp + the cross-bank dispatch) |
| `make rsp-recomp` | `RspFuncs/` (the njpeg and audio microcode) |

Verified end to end from a clean checkout of the tracked tree: the app builds
and boots, and `RecompiledFuncs/` comes out **byte-identical** to the tree the
project has been testing.

**The order near the end is load-bearing.** `make recomp`'s cross-bank dispatch
(`tools/cross_bank.py dispatch --only …`) rewrites 16 call sites that N64Recomp
otherwise binds to the wrong bank, but it can only see bank records that
`bank_funcs.inc` already lists. Recompile before regenerating the banks and the
dispatch is skipped: the build succeeds and quietly runs wrong-bank code — the
failure class of sessions 41/45/55. `make recomp` now refuses to run in that
state rather than let it through.

Two things worth knowing:

- **`make resplit` leaves tracked files modified.** The committed `asm/*.s` are
  the post-`fix-labels` form, and a re-split writes the raw splat form;
  `tools/fix_cross_overlay_labels.sh` (a prerequisite of the object rules) then
  re-applies the patch on every build, so `git status` shows `asm/1CE040.s` and
  `asm/40E80.s` as dirty with identical content. Do not commit or revert those
  files unless you are deliberately changing the label patch.
- **Regenerated bank units differ from an older tree in one cosmetic way**: the
  `recomp_trace_return(rdram, N)` depth constants in 26 files under
  `Bank{B..L}Funcs/`. They feed the shadow call-chain diagnostic only — a
  diff with those lines filtered out is empty — so a regenerated tree is
  functionally identical. Expect the difference if you diff generated output
  against a tree someone has not regenerated since the recompiler's trace
  numbering changed.

## Configure & build

Once the code above exists:

```sh
# one-time: initialize the RT64 submodule (it is the only submodule; the
# N64Recomp and N64ModernRuntime trees are gitignored vendored clones)
git submodule update --init --recursive

# apply the SDL >= 2.0.22 compatibility patch to RT64's plume submodule
# (needed on systems with older SDL2, e.g. Ubuntu 22.04's 2.0.20)
git -C tools/RT64/src/contrib/plume apply ../../../../rt64-plume-sdl.patch

# apply the runtime patches to their vendored clones
git -C tools/N64ModernRuntime apply ../../patches/n64modernruntime-ob64.patch
git -C tools/N64ModernRuntime/N64Recomp apply ../../../patches/n64modernruntime-n64recomp.patch

# apply the OGRE diagnostics (present traces, GPU readback capture, presenter
# knobs). patches/rt64-plume-ob64.patch is the texture -> buffer readback support in
# plume's Metal backend.
git -C tools/RT64 apply ../../patches/rt64-ob64.patch
git -C tools/RT64/src/contrib/plume apply ../../../../../patches/rt64-plume-ob64.patch

# build the app
cmake -S app -B build-app -DCMAKE_BUILD_TYPE=Release
cmake --build build-app -j
```

### Third-party patches

The four vendored trees carry the project's local changes as uncommitted work:
`tools/N64ModernRuntime` and `tools/RT64` are checked out at a pinned upstream
commit and left dirty. The **tracked** copy of those changes is the patch files
in `patches/`, and the two build paths use different sources:

| path | source of the changes |
|---|---|
| a developer's machine | the dirty tree; the patches were applied once at setup |
| a GitHub-hosted release runner (`vars.OGRE_DATA_REPO` set) | the patch files, applied to a pristine checkout of the same commit |

So a patch that no longer matches the tree ships old code, and the build stays
green. That happened: `patches/rt64-ob64.patch` still read
`getenv("OGRE_CAPTURE_PRESENT")` after the tree switched to
`ogre_present_capture_path()`, and `patches/rt64-plume-ob64.patch` had no
`plume_d3d12.cpp` hunk at all. Neither the presented-frame capture fix nor the
D3D12 null-texture guard was in v0.5.0 or v0.5.1, which were built on hosted
runners (session 116).

`tools/patchcheck.py` (or `make patch-check`) compares each patch against its
tree and exits 1 on any difference. It needs no worktree: for every file a patch
touches, the repository's own `git diff HEAD -- <file>` must equal the patch's
block for that file, so equality proves the patch reproduces the tree. A second
pass fails when the tree changes a file that no patch carries. `make patch-fix`
rewrites the stale patches; review `git diff patches/` before committing them.
`tools/release-build.sh` runs the check before packaging, so a developer cannot
package stale patches. An SDL2 older than 2.0.22 also needs
`tools/rt64-plume-sdl.patch`; it has no post-image in the tree and is the one
patch the check does not cover.

The executable is written to `build-app/ogrebattle64`. If it fails with
"the recompiled game code is missing", you skipped the regeneration section
above; `tools/release-build.sh` prints the same list.

`make app` is the Makefile wrapper for the same build, and it does **not** use
`build-app`: `DIST_STATIC_SDL` defaults to `1`, so `make app` builds
`build-dist/ogrebattle64` with a static SDL2. Use `make app DIST_STATIC_SDL=0`,
or `cmake --build build-app --target ogrebattle64 -j`, to refresh the
dynamically linked `build-app` binary. A plain `make app` followed by running
`./build-app/ogrebattle64` tests the previous build; compare the two files'
timestamps before interpreting a run.

### Build variants

| Variant | Configure command | Renderer |
|---|---|---|
| Native + RT64 (default) | `cmake -S app -B build-app -DCMAKE_BUILD_TYPE=Release` | RT64 (Vulkan/Metal/D3D12) |
| Native + null renderer | `cmake -S app -B build-null -DCMAKE_BUILD_TYPE=Release -DOGRE_USE_RT64=OFF` | `null_renderer.cpp` (no GPU, no RT64) |
| WebAssembly (Emscripten) | `make web` (`emcmake cmake -S app -B build-wasm -DCMAKE_BUILD_TYPE=Release`, then `cmake --build build-wasm -j`) | `web_renderer.cpp` (WebGL2 prototype; `OGRE_USE_RT64` is forced off) |

The null-renderer variant is useful for bring-up/CI on machines without a
working GPU driver; the Emscripten variant is the browser port
(`docs/WEB-PORT.md`) — it needs the Emscripten SDK (`brew install emscripten`)
and is served per `docs/WEB-PORT-DEPLOYMENT.md` (cross-origin isolation headers
required for pthreads). CI builds it in `.github/workflows/wasm.yml`.

`make web` exists because the browser target is a separate build directory that
nothing else touches: a source file both builds compile that includes a
native-only header (`sdl_platform.hpp`) fails only here, and that has left the
target unbuildable for days twice (sessions 109 and 138). Run `make web` before
finishing a change to any file in `app/CMakeLists.txt`'s Emscripten source list.
`EM_CACHE` holds the Emscripten sysroot (`~/.cache/emscripten-ogre` by default)
so a rebuild does not re-download it.

The browser build also compiles the bundled code mods in, so it refuses to
configure until `make web-mods` has written `app/src/web_mods/` (see "The browser
build: bundled code mods"). On a fresh clone the order is:

```sh
make mod-syms && make example-mods   # ROM machine only
make web-mods                        # generated mod C++ and call-site list
make recomp                          # applies the call sites
make web
```

`make web` also applies the call sites itself, so a data bundle that carries
`RecompiledFuncs/` from an earlier `make recomp` still builds; it fails if the
generated mod directory is absent.

The workflow installs the release that `latest` names, so a new emsdk can break
the third-party tree without a change in this repository. Emscripten 7.0.0
(2026-11-19) stopped declaring `malloc`/`free` through `<stdexcept>`, and
rabbitizer's `InstructionBase.cpp` calls them with only that header included;
`app/CMakeLists.txt` pre-includes `<cstdlib>` for the `rabbitizer` target's C++
sources. The same class of change removed `labs()` from RT64's `<math.h>` path
on libc++ 21, which is the `APPLE` force-include beside it. A new emsdk is
checked with `make web`.

On macOS the emsdk and `EM_CACHE` must resolve under the same `/tmp` form. When
the emsdk is at `/private/tmp/emsdk700` and `EM_CACHE` at `/private/tmp/...`,
Emscripten 7.0.0 builds its cached system libraries; mixing `/tmp` and
`/private/tmp` makes it look for `.../private/tmp/...` under the cache
directory and the link fails on `emscripten_tls_init.c`.

`make web-dist` runs `make web` and then writes `dist-web/`: one self-contained
directory a plain static host can serve (the page, the shell, the Emscripten
output, and `coi-serviceworker.js`, which supplies the COOP/COEP headers a static
host cannot send). It is what `.github/workflows/pages.yml` publishes to GitHub
Pages. No ROM data is in it. See `docs/WEB-PORT-DEPLOYMENT.md`.


### The browser options overlay

Esc, or the topbar Options button, opens the browser's version of the native Esc
panel: MAIN, MODS, CONTROLS, SETTINGS and DEBUG. The `ogreUI` shell
does not need a second window; the panel is a fixed overlay inside `#stage`, so
it stays visible when WINDOW enters browser fullscreen. Keyboard and pad drive it
(Up/Down, Left/Right, Enter/Space, Tab, pad D-pad/A/B, LB/RB switch tab).

MODS lists the four bundled code mods with an OFF/ON row each and writes the
same `mods.json` the native build writes (`_ogre_web_mods_*` exports). A code mod
is loaded when the game starts, so while a game is running the rows are disabled
and the note points at EXIT GAME: change them on the launcher, then start the
game again. See "The browser build: bundled code mods" under Mods.

GAME SPEED, WIDESCREEN and MOUSE ENABLED are the shared `settings.cfg` values:
`settings.cpp` is in the wasm target, `main_web.cpp` calls
`load_settings("/ogre")` before `recomp::start`, and `web_settings.cpp` exports
the getters/setters (`_ogre_web_settings_*`). CONTROLS is JavaScript because the
browser input path is JavaScript; its 14 rows persist in localStorage. SOUNDS and
VOLUME are the page AudioWorklet's mute and gain; sound is on by default (the
game's audio microcode is recompiled and runs), and `?audio=0` starts muted. The
`AudioContext` is created on every boot path and resumed from the first pointer
or key event, on window focus, on `pageshow` and when the tab becomes visible
again; browser autoplay policy still requires one gesture, so a
`SOUND PAUSED · CLICK TO RESUME` button appears over the screen while the
context is suspended (the stored-ROM auto-start has no gesture). The DEBUG tab
reads `_ogre_web_chaos_frame` and `_ogre_web_active_scene`.

WIDESCREEN sets a 16:9 CSS box on `#game-canvas` only while
`_ogre_web_widescreen_expand` is 1 (mission `0x03`, dialogue `0x0D`, an
HD-background scene, or `OGRE_WS_SCENES`), and the renderer counter-scales the
projection x row by 3/4 for that pass. RESOLUTION and MSAA appear only when the
native `OGRE_DISPLAY_EXPERIMENTS` gate is on, disabled as "NATIVE RENDERER ONLY".


A browser gamepad drives controller 0 as well: `updateGamepads` gives each
connected pad the lowest free slot, so the first pad lands in slot 0 (N64
controller 1, the only controller this game reads), and slot 0's mask is the
pad's buttons OR'd with the keyboard and the tap schedule, the rule
`sdl_platform.cpp` uses. The pad pass runs after the keyboard pass in the
animation frame, because it writes slot 0. `debug/probes/gamepad.cjs` checks both
halves with a synthetic pad.

The browser build reads the same `OGRE_*` environment knobs from the page query string; see [env-knobs.md](env-knobs.md). Browser RDRAM dumps and renderer diagnostics are in [diagnostics.md](diagnostics.md).

## Running

```sh
# from the repo root (the app resolves the ROM path from the config path)
./build-app/ogrebattle64 [path-to-rom.z64]
```

The app starts on its own **start screen** when it has no ROM to boot: the
`OGRE BATTLE 64: RECOMP` title over a tabbed panel (**MAIN**, **MODS**,
**CONTROLS**, **SETTINGS**, **DEBUG**). The MAIN tab carries the ROM row,
which reads `[ ] No ROM` and `PRESS SPACE TO CHOOSE A ROM, OR DROP IT IN A
WINDOW`. With no ROM loaded that row is the selected one, so `SPACE` (or a click)
opens a native file picker; a ROM can also be dropped onto the window. A ROM
placed in the app's folder (or `<app>/roms/`) is found automatically, so "put the
ROM next to the executable and launch" works with no click at all.

The ROM is validated by XXH3 hash and the runtime stores a copy in the config
directory, so **later launches skip the start screen and boot straight into the
game** — unless a mod is installed, in which case the start screen appears first
so the mods can be turned on or off (see "Mods" below). `OGRE_LAUNCHER=1` forces
the start screen even when a ROM is available; `OGRE_ROM=<path>` names one
without an argument.

**The config directory is the executable's own directory** (`SDL_GetBasePath`),
not the per-user preference dir, so a distributed build is self-contained: the
battery save lands at `saves/<game id>.bin` right beside the executable, and so
do `mods/`. Inside the macOS bundle `SDL_GetBasePath` returns the folder that
holds the `.app` (`SDL_FILESYSTEM_BASE_DIR_TYPE=parent`), which is that same
folder. `OGRE_PREF_DIR=<dir>` still overrides it (the scripted harnesses
use that), and a read-only install location falls back to the platform
preference dir automatically. The boot log prints the resolved path.

### Distribution — `make dist`

```sh
make dist        # -> dist/ogre-battle-64-recomp/  (the app + README + SDL2 license)
make dist-zip    # -> dist/ogre-battle-64-recomp-<platform>.zip
```

**The package shows no console window.** macOS wraps the executable in
`Ogre Battle 64.app` (`packaging/macos-Info.plist`), so Finder launches it
without opening Terminal, and Windows links `ogrebattle64.exe` as a GUI-subsystem
binary (`WIN32_EXECUTABLE` in `app/CMakeLists.txt`; `app/src/main.cpp` supplies
the `WinMain` forwarder that subsystem's CRT entry point needs, and attaches to
the parent's console with `AttachConsole` when one exists, so running the `.exe`
from a terminal still shows the log without ever creating a window). The app's
`[boot]`/`[bank]` log therefore has no console to reach for a double-clicked
launch, so a crash writes `error.log` next to the save file — see "Crash
reports" below.

The macOS bundle carries `SDL_FILESYSTEM_BASE_DIR_TYPE=parent`. `SDL_GetBasePath`
then returns the folder that holds the `.app`, which is the same folder the
README describes, so the ROM, `saves/`, `mods/`, `controls.cfg`, `settings.cfg`
and `error.log` all stay beside the bundle rather than inside it. The bundle is
ad-hoc signed at the end of the recipe.

**The package is a single file: SDL2 is linked statically.** Everything else is
a system framework or already static, so the executable has no non-system
dynamic dependency at all:

```sh
otool -L "dist/ogre-battle-64-recomp/Ogre Battle 64.app/Contents/MacOS/ogrebattle64" \
  | grep -v "System/Library\|/usr/lib"   # prints nothing
```

Static SDL2 needs the *real* SDL2 sources: Homebrew's `sdl2` formula on macOS is
**`sdl2-compat`**, a shim that `dlopen`s `libSDL3.0.dylib` and ships no static
library, so `make dist` first runs `make sdl2-static`, which fetches a pinned
SDL2 (`2.32.10`; API/ABI-compatible with the 2.32.70 shim, so either header set
works) into the gitignored `tools/SDL2-static/` and builds it with
`-DSDL_SHARED=OFF -DSDL_STATIC=ON`. That happens once and is reused. `dist`
builds the app in its own `build-dist/` directory against that prefix, and
copies SDL2's zlib license into the package as `SDL2-LICENSE.txt`.

On Linux the static SDL2 also needs the audio development headers:
`libasound2-dev`, `libpulse-dev` and `libpipewire-0.3-dev` (the first two are
dependencies of `libsdl2-dev`). SDL2's CMake **drops an audio backend whose
headers are missing without failing** — the configure summary prints
`SDL_ALSA (Wanted: ON): OFF` while the cache variable still reads ON — and the
OSS driver's header is the one that is always present on Linux. The result is an
SDL2 whose only output driver is `/dev/dsp`, which no PipeWire or PulseAudio
machine has: `SDL_InitSubSystem(SDL_INIT_AUDIO)` fails with
`dsp: No such audio device`, the app prints `[SDL] audio unavailable, running
silently`, and the game has no sound. The 0.3.0 Linux release was built on such
a host and shipped that binary (issue #8). `make sdl2-static` therefore verifies
the archive with `tools/check-sdl2-audio.sh` and rebuilds from scratch when a
cached copy fails, and `tools/smoke-dist.sh` checks the packaged binary for an
ALSA, PulseAudio or PipeWire backend. The system SDL2 a Linux distribution ships
always has them, which is why `DIST_STATIC_SDL=0` (system `libsdl2-dev`) is
unaffected.

The static link pulls in the frameworks SDL2 uses (Cocoa, IOKit, CoreAudio,
AudioToolbox, AVFoundation, Carbon, CoreVideo, Foundation, plus weakly
GameController/Metal/QuartzCore/CoreHaptics), which is why the package still
runs anywhere those system frameworks exist — macOS only.

`DIST_STATIC_SDL=0 make dist` skips all of that and bundles the shared SDL2
instead (two files, seconds instead of a minute) — useful for a quick local
package.

`make dist` needs **no ROM and no recompiler run** — but it does need the
recompiled code to already be present on the machine. `RecompiledFuncs/`,
`Bank*Funcs/`, `RspFuncs/` and `app/src/bank_funcs.inc` are **gitignored and
generated**, so a fresh clone has none of them and `make dist` fails with the
"recompiled game code is missing" message from `tools/release-build.sh` until
`make && make recomp && make bank-recomp` has been run once against a ROM on
that machine. Release builds therefore run on a machine with the ROM, unless the
generated code is supplied from the private data repository — see "Releases"
below.

On Windows the executable links `SDL2-static` and the static CRT
(`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`, set for every target in
`app/CMakeLists.txt`), and the package carries the MSVC runtime DLLs beside the
`.exe`. That is not optional: RT64 statically imports `dxcompiler.dll`/`dxil.dll`,
and those two Microsoft binaries import `MSVCP140.dll`/`VCRUNTIME140.dll`, so a
machine without the Visual C++ redistributable cannot start the process at all.
The 0.1.0 and 0.2.0 packages shipped neither, which `tools/pe_imports.py` now
catches on any machine — including a runner that has the redistributable
installed and where a launch would therefore succeed. `make sdl2-static` builds
SDL2 with the same runtime-library setting, and the `dist` recipe fails rather
than shipping a Windows package without the DLLs.

A first launch of the package in an empty folder is the user-facing acceptance
test: the black start screen appears, clicking/dropping a ROM boots the game,
and `saves/ogrebattle64-us-rev1.bin` is written next to the executable.

### Smoke test — `make smoke`

```sh
make dist && make smoke        # or: tools/smoke-dist.sh [dist-dir]
```

`tools/smoke-dist.sh` runs on the machine that built the package and checks
three things. The release workflow runs the same script on every runner image
between "Build and package" and "Collect the archive", so a package that cannot
start fails the release instead of reaching a player.

1. The app binary and `README.txt` exist, and on Windows the companion DLLs
   (`dxcompiler.dll`, `dxil.dll`, `msvcp140.dll`, `vcruntime140.dll`,
   `vcruntime140_1.dll`) do too.
2. The package is self-contained. On Windows, `tools/pe_imports.py` parses every
   shipped `.exe`/`.dll` and requires each imported DLL to be either shipped
   beside them or a Windows system DLL. This is the check a launch cannot make on
   a runner: the image has the Visual C++ redistributable installed, so a package
   that is missing `msvcp140.dll` still starts there (session 94 shipped exactly
   that package). macOS checks `otool -L` for non-system dependencies, Linux
   checks `ldd` for unresolved libraries and greps the binary for an ALSA,
   PulseAudio or PipeWire SDL backend. SDL2 is linked statically, so its audio
   backends are compiled in; the OSS-only build that a host without the audio
   headers produces cannot open a device on any PipeWire or PulseAudio machine,
   and the 0.3.0 Linux package shipped exactly that (session 100, issue #8).
3. The binary loads and reaches `main`: it runs with `OGRE_SMOKE=1`, which exits
   0 as soon as `main` is reached, under a deadline (`SMOKE_TIMEOUT` seconds,
   default 90) so a loader error dialog or a hang cannot stall a release run.
   The launch check is skipped when the package is for another platform (a
   Windows zip checked from macOS still gets checks 1 and 2).
4. A crash leaves a usable report: the same binary runs with
   `OGRE_CRASH_TEST=segv`, and `error.log` must exist and contain the `[boot]`
   line printed immediately before the raise. That line only reaches the report
   through the stdout/stderr capture, so an empty report (the capture never ran,
   or the handler died on a stdio lock) fails the package instead of reaching a
   player. `error.log` is removed afterwards.

### Crash reports — `error.log`

`app/src/crash_log.cpp` is what replaces the console window a distributed build
no longer has. `crash_log::install()` runs at the top of `main()` and:

* replaces fd 1 and fd 2 with the write ends of two pipes, each drained by a
  thread into its own 128 KiB ring while every byte is forwarded to the real
  descriptor. A terminal run, `... > run.log 2>&1` and `2> run.log` all behave
  as before. `stdout` is put back on line buffering with a **static buffer and a
  non-zero size**: the MSVC CRT treats `setvbuf(stream, nullptr, _IOLBF, 0)` as an
  invalid parameter, and its invalid-parameter handler fast-fails the process
  (`0xC0000409`) before any handler can run. glibc and macOS accept a zero size,
  so this only ever showed on Windows — it is what made the 0.2.0 Windows build
  do nothing at all, and why it wrote no `error.log` (session 94). The handlers
  are installed before the capture for the same reason;
* installs the fatal handlers: `SIGSEGV`/`SIGBUS`/`SIGABRT`/`SIGFPE`/`SIGILL`
  through `sigaction` on POSIX, the same through `signal` plus
  `SetUnhandledExceptionFilter` on Windows, and `std::set_terminate` on both.

A fatal event writes `<config dir>/error.log`, which is the executable's own
directory unless that one is read-only (`resolve_pref_dir`). The file holds the
reason, the **faulting instruction and the address it touched** (each with its
host module and offset on Windows and macOS; an access violation also says
whether the access was a read, a write or an execute), the RDRAM base, the N64
thread, the last recompiled function per thread, the last 200 stderr lines and
the last 100 stdout lines (the boot log, `[bank]` load lines, any
`[overlays] streamed function stub called @ ...` line), then the runtime's guest
call chain. The player attaches it to a GitHub issue.

The handler's own output uses only `open`/`write`/`close` and an atomic ring
length; the runtime's dump helpers are `printf`-based and run after the ring has
been written. The handler never calls `fflush`: a fault can arrive while the
faulting thread holds a stdio stream lock, and flushing from the handler
re-enters that lock and hangs the process instead of killing it (session 94).
The `printf`-based dumps run only after a non-blocking `ftrylockfile` probe shows
both stream locks free, and the report says when they were skipped. **Windows has
no `ftrylockfile`, so there the handler uses no stdio at all**: it writes the
fault fields, the N64 thread and the last function per thread with raw writes,
and skips the runtime's printf-based call-chain dump. Only the
first report of a fatal event is written, so a `std::terminate` that then aborts
does not overwrite it. `OGRE_DUMP_RDRAM=<path>` still adds the whole 8 MiB image,
on the crash path as on the exit path. `crash_log::flush()` restores the
descriptors and joins the threads; `atexit` calls it, and the bounded-run and
window-close `_Exit` paths call it explicitly.

`OGRE_CRASH_TEST=<segv|bus|abrt|fpe|ill>` raises that signal immediately after
the logger is armed, so a packaged build's `error.log` can be checked without
provoking a real crash.

`SDL_ShowSimpleMessageBox` errors from the runtime (its `message_box` channel)
also write `error.log`, for the same reason: a player who sees the box has no
console to copy.

`report_boot_failure()` (`app/src/sdl_platform.cpp`) is the sibling for a failure
that is not a crash: it writes `error.log` and shows the reason in a message box.
The SDL init, the game window, and the start screen's window and renderer all
call it, because a silent `EXIT_FAILURE` in a console-less build is
indistinguishable from "the program does nothing" (session 94). `init_sdl`
requires only video and events: `SDL_Init` fails the whole call when any
requested subsystem fails, and `SDL_INIT_AUDIO` can fail on a host with no usable
output device, which used to stop the app before its first window. Audio and game
controllers are initialised separately and may be absent; the game runs silently
without them.

### Closing the window

The window's close button makes SDL2 post `SDL_QUIT` (the last window's
`SDL_WINDOWEVENT_CLOSE` posts it too; `src/events/SDL_windowevents.c`).
`update_gfx` writes any requested dumps and calls `ultramodern::quit()`.

`quit()` stops the runtime's own threads, but the game's threads are host threads
running recompiled code and nothing joins them. Two things follow, and both are
needed for the window to close instead of hanging:

* `librecomp/src/recomp.cpp` no longer frees RDRAM when `exited` is set (the
  change is in `patches/n64modernruntime-ob64.patch`). It used to `munmap` the 8 MiB
  image at the end of `recomp::start`, and a game thread that touched it
  afterwards faulted — session 94's window-close freeze, whose fault address was
  inside the image. The process is about to exit, so the OS reclaims the mapping.
* `main.cpp` runs the SDL teardown and then `_Exit(EXIT_SUCCESS)` instead of
  returning. `return` runs the C++ static destructors while those threads are
  live, which is the same race from the other side. `crash_log::flush()` runs
  first, because `_Exit` skips the atexit handler.

Teardown takes about half a second after the close, exits 0, and writes no
`error.log` (a normal close is not a crash). The battery save is safe: the
runtime joins its saving thread inside `recomp::start`, before either change.

### Releases (GitHub Actions)

`.github/workflows/release.yml` builds macOS, Linux and Windows packages,
creates a GitHub release and attaches one archive per platform — `.tar.gz` on
macOS and Linux, `.zip` on Windows — so the downloads appear on the repository's
Releases page.

Prepare a release with the one command that does all of it:

```sh
make release VERSION=v0.6.0
```

`tools/release.sh` is that command. It:

1. regenerates the game code (`make bank-recomp`, `make recomp`, `make
   rsp-recomp`) and the example mods,
2. packs `files.tar.gz` with `tools/data-bundle.sh`, then unpacks it and
   compares every file against the tree, so a bundle holding code generated
   before the current inputs fails here rather than in CI,
3. commits and pushes the bundle to the private data repository, and
4. dispatches the Release workflow with `draft` and waits for all three
   platform builds.

The draft release is at `https://github.com/<repo>/releases`. Publish it after
reviewing the assets:

```sh
gh release edit v0.6.0 --draft=false
```

The tag is created by the workflow's `gh release create`, on the commit the run
built. `make release` refuses a version that already has a tag or a release, a
tracked tree with uncommitted changes, and a branch whose tip is not pushed,
because the bundle records `git rev-parse HEAD` and the hosted unpack step fails
when that differs from the commit being built.

`make release-check VERSION=v0.6.0` is the same script with `NO_PUSH=1`: it
regenerates, packs and reports the bundle, the commit it would push and the run
it would start, and changes nothing outside this tree.

The generated code is a function of the ROM and `config/`, so a commit that
changes only tooling or documentation leaves the bundle byte-identical. The
script compares the packed code with the tree (the workflow cannot: it has no
ROM) and, when they agree, repacks the archive with the commit being released,
because the workflow refuses a bundle whose recorded commit differs from the
build's.

```sh
VERSION=v0.6.0          # required only to override; default: newest tag + 1
DATA_REPO=OWNER/REPO    # default: the OGRE_DATA_REPO Actions variable
REGEN=0                 # use the generated code already in the tree
SKIP_BUNDLE=1           # reuse dist/ogre-data/files.tar.gz; for a retry after
                        # the workflow failed. The code comparison still runs
                        # and the bundle is re-recorded if it is identical
DRAFT=false             # publish instead of drafting
NO_WAIT=1               # do not wait for the run
make release
```

**`platforms` selects the matrix for a dispatched run** (`all`, `windows`,
`linux` or `macos`; a tag push always builds all three). A Windows-only run is
about 8 minutes instead of 30, which is the iteration path for a
Windows-specific bug; it still runs the smoke test and creates the release, so
that release carries only the one platform's asset. `make release` always asks
for `all`.

```sh
gh workflow run release.yml -f tag=v0.2.1-rc3 -f platforms=windows
```

A tag push runs the workflow too, and on that path the `tag` and `draft` inputs
are empty: the tag that was pushed is used and the release is published. Use
`make release` or a dispatch when the release should be a draft; the `draft`
input defaults to `true` so an unattended dispatch does not publish.

`tools/release-build.sh` is the single build entry point — the workflow just
exports `DIST_OS` and runs it, so a release artifact is byte-for-byte what
`make dist` produces locally:

```sh
tools/release-build.sh                  # this machine's platform
DIST_OS=linux tools/release-build.sh    # what CI does per runner
```

**Why the workflow uses self-hosted runners by default.** A GitHub-hosted runner
clones the repository, and the recompiled code that `make dist` links is *not in
the repository* (`RecompiledFuncs/`, `Bank*Funcs/`, `RspFuncs/`,
`app/src/bank_funcs.inc` are generated from the ROM and gitignored). Those
runners have no ROM, so they cannot produce it, and `tools/release-build.sh`
fails fast with the list of what is missing rather than a wall of compile
errors. The default `runs-on:` values therefore select self-hosted runners,
where the ROM and the generated code already are.

### Building releases on GitHub-hosted runners

A private data repository supplies the generated code, which lets the release
matrix run on hosted runners with no ROM present.

1. On a machine with the ROM and a built tree, produce the archive. `make
   release` does this and the two steps after it; the commands it runs are:

   ```sh
   make bank-recomp && make recomp && make rsp-recomp
   make example-mods
   tools/data-bundle.sh                 # -> dist/ogre-data/files.tar.gz
   ```

   The order is `make regenerate`'s: `make recomp` dispatches the cross-bank
   calls against the records `make bank-recomp` writes into
   `app/src/bank_funcs.inc`, and refuses to run without them.

   The archive holds `RecompiledFuncs/`, `Bank*Funcs/`, `RspFuncs/` and
   `app/src/bank_funcs.inc` at its root, the packaged example mods
   (`build/mods/*.nrm`), plus `ogre-data.txt` recording the public commit it was
   generated from. It refuses to run when any of them is missing.

   The mods are in the archive because a release runner cannot build them: it has
   no ROM and no `mips-linux-gnu-gcc`, and the macOS image has no Linux container
   runtime for `tools/build-example-mods.sh`'s Docker fallback. `make dist`
   requires at least one `.nrm` and fails without one,
   `tools/release-build.sh` checks for them before the app build, the workflow's
   unpack step fails a bundle that carries none, and `tools/smoke-dist.sh` fails
   a package whose `mods/` directory is empty. v0.4.0 shipped an empty `mods/`
   because the bundle omitted them and `make dist` only warned (session 108).

   The unpack step also fails when the bundle's recorded commit differs from the
   commit being built. The runner cannot recompile, so it cannot test whether an
   older bundle still matches; it prints how many commits newer the build is and
   the regeneration command. Regenerating is part of preparing a release, not an
   optional refresh.

2. Commit `files.tar.gz` to the private repository. `make release` copies it
   there, commits it as `generated code at <commit>, with the example mods` and
   pushes, then dispatches the workflow.

3. In this repository's settings, set the **Actions variable** `OGRE_DATA_REPO`
   to the private repository slug (for example `OWNER/PRIVATE-REPO`), and add the
   **secret** `OGRE_DATA_TOKEN`: a fine-grained token with `Contents: Read` on
   that private repository. Setting the variable switches every matrix job to its
   hosted runner and unpacks the archive from there; leaving it unset keeps the
   self-hosted labels. The repository's name is not recorded here; the variable
   is its only reference.

The archive is a snapshot of the recompiler's output, so regenerate it whenever
a change alters the generated code or anything under `mods/`. Regenerate it as
part of preparing a release: the workflow fails the job when the archive's
recorded commit differs from the commit being built, because nothing on the
runner can tell whether that bundle still describes this source tree. The stale
bundle left by session 108 failed three hosted jobs at the unpack step with
`build/mods/*.nrm is missing from files.tar.gz`. Hosting the generated C
in a private repository keeps it out of this repository and out of the release
archives; it does not change what the published binary contains.

On the hosted path the workflow reconstructs everything else a fresh checkout
lacks: it clones `N64ModernRuntime` at the pinned commit and applies
`patches/n64modernruntime-ob64.patch` and `patches/n64modernruntime-n64recomp.patch`, applies
`patches/rt64-ob64.patch` and `patches/rt64-plume-ob64.patch`/`tools/rt64-plume-sdl.patch` to the
RT64 submodules, and installs what the runner image is missing (`libgtk-3-dev`,
`libvulkan-dev`, `libx11-dev` on Linux; the Metal toolchain on macOS; `make` on
Windows). The self-hosted path keeps its own toolchain and dirtied submodules.

The patch step is line-ending tolerant. A Windows checkout gives both the patch
files and the RT64 tree CRLF, and `git apply` fails on a hunk whose last line has
no newline (`\ No newline at end of file`; `patches/rt64-ob64.patch` has two) in that
state. `.gitattributes` pins `*.patch` to `eol=lf` and the workflow passes
`--ignore-whitespace` to `git apply`. Keep both when editing a patch or the
`apply_patch` helper: without them the Windows job fails at
`rt64_tmem_hasher.h:203` and `rt64_native_target.cpp:369`.

Three platform properties of the hosted path are load-bearing.

- **The data bundle must not carry AppleDouble files.** macOS `tar` writes
  `._<name>` members for files with extended attributes. They are metadata on
  macOS but ordinary files on Linux, and `app/CMakeLists.txt` globs `*.c`, so
  the Linux build compiles them and fails with
  `._funcs_0.c:1:2: error: stray '\5' in program`. `tools/data-bundle.sh` sets
  `COPYFILE_DISABLE=1` and excludes `._*`; the workflow's unpack step deletes
  any that an older bundle still carries.
- **The arm64 build needs the `sse2neon` include.** `librecomp/rsp_vu.hpp`
  includes `<sse2neon.h>` under `__aarch64__` and `<nmmintrin.h>` on x86-64.
  `ultramodern` propagates `thirdparty/sse2neon` PUBLIC, which reaches the app
  target, but `ogrebattle64_rsp` does not link `ultramodern`, so
  `app/CMakeLists.txt` lists the directory for it. An x86-64 machine never
  reads the header, so a missing entry only shows on Apple Silicon.
- **A Windows runner builds with clang-cl under Ninja.** `cl.exe` rejects the
  GCC/Clang spellings the app, the runtime and RT64 use for their flags — `cl :
  command line error D8021: invalid numeric argument '/Wno-unused-variable'` —
  so the Windows job uses the configuration Zelda64Recomp uses:
  `ilammy/msvc-dev-cmd@v1` exports the MSVC headers, libraries and linker,
  `choco install ninja` provides the generator, and `CMAKE_ARGS=-G Ninja
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl` selects the
  compiler. `app/CMakeLists.txt` then adds `-Xclang -fexceptions
  -fcxx-exceptions` for clang-cl and keys its flag groups on
  `CMAKE_CXX_COMPILER_ID`, not on `MSVC` — CMake reports `MSVC` for clang-cl
  too, because it targets the MSVC ABI. Windows-only consequences: the static
  SDL2 library is `SDL2-static.lib` and its package config is in
  `<prefix>/cmake` (SDL2 uses `lib/cmake/SDL2` only off MSVC), so `make` passes
  `-DOGRE_STATIC_SDL2=ON` and the app finds the config in either directory
  before RT64 is added; `--config Release` is passed so a multi-config generator
  would not build Debug; the app defines `SDL_MAIN_HANDLED` and calls
  `SDL_SetMainReady()` so it keeps its own `main`; `create_window` returns
  RT64's `{ HWND, thread_id }` handle; `readlink` and `__attribute__((weak))`
  have Windows branches (the weak attribute is dropped for `_MSC_VER`, and the
  crash handler uses POSIX `sigaction`, so it is compiled out). The package
  carries `dxcompiler.dll` and `dxil.dll`, which RT64 copies next to its library
  and loads at runtime.

A self-hosted runner needs, per platform:

| platform | toolchain | SDL2 |
|---|---|---|
| macOS | full Xcode 26, plus the separately downloaded Metal toolchain (`xcodebuild -downloadComponent MetalToolchain`) | built by `make sdl2-static` |
| Linux | `cmake`, `ninja`, `g++`, `pkg-config`, `libgtk-3-dev`, `libvulkan-dev`, `libx11-dev` | `libsdl2-dev` (or `make sdl2-static`, which also needs `libasound2-dev libpulse-dev libpipewire-0.3-dev` so the static SDL2 has audio) |
| Windows | Visual Studio 2022 with the C++ Clang tools (`clang-cl`) and `ninja`, `make`, run from a Developer Command Prompt; MinGW is not tested | built by `make sdl2-static` |


## Saves

### Saves — the cartridge battery (SRAM), and emulator interchange (session 66)

**OB64 saves to the cartridge battery, and the chip is SRAM: 32 KiB, no
Controller Pak and no EEPROM/FlashRAM.** The Controller Pak strings
(`Controller Pak Menu`, `Data saved to Controller Pak.`) are the game's
*copy/backup* feature, not the save. `app/src/main.cpp` sets
`entry.save_type = recomp::SaveType::Sram`; the evidence is in the comment there.

The runtime keeps the image at

```
<config>/saves/<game id>.bin          # ogrebattle64-us-rev1.bin, exactly 32768 bytes
# <config> is the executable's own directory (so the save sits beside the app,
# and a distributed package carries its saves with it), unless OGRE_PREF_DIR
# relocates it or the install location is read-only — in which case the
# per-user preference dir is used (macOS: ~/Library/Application Support/ogrebattle64/)
```

and the game's own DMA path reaches it: `func_8008BC40` queues an `OSIoMesg` to
`D_800AA408`, and the runtime completes it inline in `librecomp/src/pi.cpp`
(`pi_perform_dma`) — **the device is chosen from the OSPiHandle the message
carries**, not from the address: the save handle `func_8008A040` builds has
`baseAddress 0xA8000000` (physical `0x08000000` = the SRAM window), the cart one
from `osCartRomInit` is `0xA0000000`. The game reads the whole image at boot in
256-byte DMAs at device offsets `0..0x7F00` (`func_80074CF0` and friends) and
writes it back the same way when its dirty flag is set (`func_80074BF0` →
`func_80074C58`). Save slots are `0x1850` (6224) bytes at `0x10 + n*0x1850`; the
device signature and slot-0 magic are the ASCII `QuestOG3`.

**A slot's first 4 bytes are two `u16` checksums, and their seed is the slot's own
device offset** (session 78). `func_8007541C` rejects a slot unless
`memcmp(0x800A8240, slot+4, 8)` matches `QuestOG3` **and**

```
u16[+0x00] == (sum of the bytes of slot+0x0C .. slot+0x1850) + (0x10 + n*0x1850)   // func_80075A84
u16[+0x02] == (count of their set bits)                     + (0x10 + n*0x1850)   // func_80075B00
```

So a slot is valid **only in the slot index it was checksummed for**. The game's
own copy-to-pak path uses the *un-seeded* twins (`func_80075AC4`/`func_80075B60`),
so a slot lifted out of a Controller Pak is seeded 0 and must be reseeded for the
battery slot it lands in. Any tool that moves save data between slots, or from a
pak, has to rewrite those two halfwords; `tools/sramsave.py` does, and `check`
reports each slot as `ok` or `MISMATCH (the game will reject this slot)`.

Diagnostics: the runtime prints one `[save]` line when it loads/creates the file,
one on the game's first read and first write of the window, and one when the
saving thread writes the file (`[save] wrote …`); a failed write also prints
`[save] FAILED to write …` to stderr before its message box.

**Bringing an emulator save in.** Ports/emulators all hold the same 32 KiB of
logical bytes but wrap them differently, so use `tools/sramsave.py` rather than
guessing:

```sh
tools/sramsave.py check  ~/Downloads/save.srm        # what is in the file
tools/sramsave.py import ~/Downloads/save.srm \
  "$HOME/Library/Application Support/ogrebattle64/saves/ogrebattle64-us-rev1.bin"
tools/sramsave.py export <that .bin> out.sra         # 32-bit byteswapped, .sra-style
```

`import` finds the SRAM by its magic at any offset and byte order. It was
written for a **parallel-n64** dump: 296960 bytes, SRAM at **0x20800**, every
32-bit word byte-reversed (so the magic reads `seuQ3GOt`). mupen64plus/RetroArch
`.srm` dumps are the bare logical 32 KiB (offset 0, "logical") and import
unchanged. It never invents data: a file without the magic is refused.

**DexDrive `.N64` files are Controller Pak dumps, not battery images** (session
78). A DexDrive dump is a 0x1040-byte header (`"123-456-STD"` at 0x00) followed
by a 32 KiB Controller Pak, so it is 36928 bytes — which is exactly what
`assets/saves/*.n64` are. They hold **no** battery image at any offset (scanning
every offset for the device magic finds none), but they do hold the game's
*copy/backup* notes: one 25-page (6400-byte) note per save in the pak's own PFS
filesystem, game code `NOBE`, publisher `EB`, named `OgreBATTLE64 <n>`, and each
note carries a verbatim copy of a battery slot at `note+0x20`. `import` follows
the pak's FAT to the **live** notes (a deleted note leaves its 25 pages behind,
still readable), extracts each slot and reseeds it into battery slot 0 (then 1);
the battery has **only two save slots** — slot index 2's offset `0x30B0` is where
the game's 19176-byte map record begins, and it covers the rest of the image, so
extra notes are dropped with a warning rather than written into it;
`--all` also takes the stale records, and `pak --all` lists them:

```sh
tools/sramsave.py pak --all assets/saves/prologue.n64
```

### Running with one of these saves — `OGRE_SAVE`, or `tools/run-save.sh`

```sh
# one knob: import (if needed) and boot
OGRE_SAVE=prologue ./build-app/ogrebattle64 [rom.z64]
OGRE_SAVE=~/Downloads/save.srm OGRE_SAVE_RESET=1 ./build-app/ogrebattle64

# or the wrapper, which gives each save its own config dir
tools/run-save.sh --list             # the saves in assets/saves
tools/run-save.sh prologue           # import it, then boot with it as the battery
tools/run-save.sh prologue --reset   # re-import, discarding progress saved since
```

`OGRE_SAVE` writes the converted image to `<config>/saves/<game id>.bin` — the
active config dir, i.e. the default one or whatever `OGRE_PREF_DIR` says — and
never back into the source, so a run left on a battery keeps its progress and
`OGRE_SAVE_RESET=1` starts over. `run-save.sh` does the same thing with a
per-save config dir, `.ogre-prefs-save-<name>/` (gitignored like the other
`.ogre-prefs-*` sandboxes), and its `--import-only` prints the path without
booting. Both accept the same file kinds and pass every `OGRE_*` knob through:

```sh
OGRE_SAVE=prologue OGRE_TAP_MS=1500 \
  OGRE_TAP_SCENE_BUTTON="title:start:1,0x12:a:3,0x05:a:1" \
  OGRE_EXIT_AFTER_MS=60000 ./build-app/ogrebattle64
```

Verified (session 78): with `assets/saves/prologue.n64` imported, the tap route
takes the game **title → `0x12` (the Load Game book) → `0x05` (the map)**, and
battery slot 0 stays **byte-identical** to the converted note. The *discriminator*
is what the game's own data screen reads back, not the route — a **blank** battery
also reaches `0x12`/`0x05` (pressing A on the data screen starts a new game), so
the route alone proves nothing:

| battery image in the config dir | the book's GAME DATA 1 |
|---|---|
| `assets/saves/prologue.n64` converted | `Magnus / Prologue / Alba / 0:20:42` |
| `assets/save-mission-1.srm` converted (the older import) | `Magnus / Prologue / Alba / 0:07:02` |

Same screen, same route, two config dirs, different playtime — the game is reading
the file this script installed. `OGRE_SAVE=prologue` rebuilds that battery
**byte-identically** to `tools/sramsave.py import` (device header and slot 0
compared directly), so the two entry points are one conversion. Proofs:
`docs/proofs/native-load-game-prologue.png`,
`docs/proofs/native-load-game-battery-ab.png`. The same file imported *without*
reseeding the header checksums makes the game repair the whole image to its blank
format (sha256 `ed38cfd7…`), which is what the seed rule above predicts.

Verified (session 66, all on this build): boot with no file → the game formats a
blank battery and the port writes a real 32768-byte image with the `QuestOG3`
signature; restart → the game reads it back and does **not** re-write it (it is
accepted); overwrite the file with `0xA5`-garbled bytes → the game reads,
rejects and repairs it, and the file is valid again; a converted parallel-n64
save with real progress → the game reads it and does not re-write it (accepted).
A `[save]` write is followed by `[save] wrote <path>` unless the directory is
unwritable, which raises the runtime's "Failed to write to the save file" box —
**from the saving thread**, so a run that cannot write its `saves/` directory
stalls (that is what the sandboxed first attempt of session 66 hit; use
`OGRE_PREF_DIR`).


## Controller bindings and the in-game overlay

The player's keyboard and gamepad bindings are data (`app/src/input_map.cpp`),
edited from the start screen's **CONTROLS** tab and from the in-game `ESC`
overlay, and saved as plain text at `<config>/controls.cfg`. The input callbacks
in `sdl_platform.cpp` read the map on every poll.

### The map

One row per N64 button, in libultra's bit order, with a keyboard scancode and one
gamepad source (a button, a right-stick direction, or none). The defaults are the
mapping the port used before the tab existed:

| N64 | key | gamepad |
|---|---|---|
| A | `X` | A |
| B | `Z` | B |
| Z | `C` | L-Stick |
| START | `Return` | Start |
| L | `Q` | LB |
| R | `E` | RB |
| D-pad | arrows | D-pad |
| C-UP / C-DOWN | `I` / `K` | X / Y |
| C-LEFT / C-RIGHT | `J` / `L` | (none; the right stick) |

The left stick is always the N64 analog stick, and the right stick presses the C
buttons on top of whatever the map binds to them. Both are fixed, and the
CONTROLS tab says so. SDL's left-stick Y is negative up and the N64 pad's
`stick_y` is positive up, so `get_input` negates it; the browser does the same
for the Gamepad API. `ESC` is reserved for the overlay and cannot be bound.
`=` and `-` step the game speed while the game runs, and the pad's **R3** cycles
it (see "Game speed" below); none of the three is part of this map. Binding one of
them to an N64 button would still work, but the press would change the speed as
well.

The file is line-oriented (`<n64 tag>.<key|pad> = <value>`); `-` and `none` are
unbound, and a missing file leaves the defaults. Key names are SDL's
(`SDL_GetScancodeName`), so the file is readable and survives SDL updates.

### Which N64 controller a pad drives

The game reads N64 controller 1 only, so the first connected pad fills
`Platform::controllers[0]` and the keyboard is OR'd into the same slot: both
drive player 1 at the same time. A second pad fills slot 1 (N64 controller 2) and
so on, and this game never polls those. Before session 118 a pad filled slots
1..3, so it worked in the launcher and the overlay and did nothing in game
(issue #13). SDL queues an `SDL_CONTROLLERDEVICEADDED` event for every pad that
was already connected at startup, so the app enumerates the connected set once
and skips an ADDED event for a device it already holds; the enumeration prints
one `[input] controller <n>: <name>` line per filled slot.

### The CONTROLS tab

```
A          KEY X            PAD A              - Selects the highlighted object.
B          KEY Z            PAD B              - Cancels a selection.
…
Reset bindings to defaults   Restore the default keyboard and gamepad map.
```

`SPACE` on a row arms a capture; the next keydown fills the keyboard slot and a
pad button fills the pad slot. `BACKSPACE` clears the keyboard slot, `DELETE`
clears the pad slot, `ESC` cancels. `TAB` / `SHIFT+TAB` (or a mouse click on the
tab bar) switch tabs. The second column's action text comes from the game's
controls description.

The line under the bindings is the panel's own pad controls, and is not a
binding:

```
MENU PAD NAVIGATION: D-PAD MOVE, A SELECT, SELECT MENU, LB/RB SWITCH TAB
```

`D-PAD` moves the selection and steps a radio row or slider, `A` and `START`
activate, `LB`/`RB` switch tab, and the pad's SELECT button is the overlay's
Back/toggle (it does nothing in the launcher). The line is one section row, and a
section row's title is wrapped to the whole panel width (`layout_rows` in
`app/src/ui.cpp`) because a section has no description to its right. `app/src/ui.cpp` maps the SDL button to a `Panel::PadCommand`
(`Panel::pad_command_for_button`), so the launcher and the overlay act on one
table. The events are `SDL_CONTROLLERBUTTONDOWN`, which is why a pad press
cannot auto-repeat; a rebind capture owns the pad while it is armed.

`SDL_CONTROLLER_BUTTON_BACK` (the pad's SELECT) opens and closes the in-game overlay, and only while
the live map binds nothing to it (`pad_button_is_bound`), so opening the menu
cannot also press an N64 button in the game. While the overlay is visible the
game already receives an idle pad (`get_input` in `app/src/sdl_platform.cpp`), so
navigating the panel does not move the game's own cursor. The pad's **R3** is the
game speed's own button and is likewise ignored while the overlay is visible; see
"Game speed" below.

### Game speed (the SETTINGS tab)

GAME SPEED is the runtime's emulated-clock multiplier, the same quantity
`OGRE_SPEED` sets: `1` is real time, and `n` runs the emulated CPU counter and
the VI retrace schedule `n` times faster, so a timed sequence completes in `1/n`
of the wall time. The tab offers **1, 2, 4 and 8**; 8 was dropped when the row was
added because the game's own cursor aiming is fast at that speed, and it is
offered again at the developer's request (session 137). 6 stays out.

```
GAME SPEED   [ ] 1 [ ] 2 [ ] 4 [x] 8
```

`LEFT`/`RIGHT` (or `SPACE`) step the group, and a mouse click on a marker sets
that speed. The value is applied immediately, so it can be changed from the
in-game `ESC` overlay while the game runs; the handoff's timing evidence shows
the guest clock stays continuous across a change. It is saved as plain text at
`<config>/settings.cfg` (`game_speed = <n>`, written by `app/src/settings.cpp`),
read at startup by `load_settings()` before the game boots. `OGRE_SPEED` overrides
the file for one run and does not write it; a file that names a value the tab does
not offer is loaded as the closest offered one, so a stale `6` becomes `4`.

The runtime's setter is `ultramodern::set_speed_multiplier()` (`timer.cpp`). The
clock is piecewise linear: `speed_start_us`/`speed_start_ticks` anchor where the
current multiplier took effect, and the three values are published under a
seqlock, because the game, VI and timer threads read them while the app's main
thread changes them.

**The speed hotkeys.** `=` steps the multiplier up and `-` steps it down (the
keypad `+` and `-` too), through the same four values and stopping at the ends:
1 → 2 → 4 → 8 and back, with no press doing anything at 8 while stepping up or at
1 while stepping down. They are read from the SDL event in `pump_sdl_events`
(`app/src/sdl_platform.cpp`), so they work while the game has the keyboard, and
they are ignored while the `ESC` panel is up, because the panel owns the keyboard
and has its own GAME SPEED row. A run whose starting value is not one the row
offers steps from that value, so `OGRE_SPEED=6` goes to 8 up and 4 down.
`OGRE_SPEED_KEYS` exercises them from a script.

**The pad's speed button.** Pressing **R3** (the right stick's click) cycles the
same table with one button, so it wraps: 1 → 2 → 4 → 8 → 1. R3 is what the
default pad map leaves free (`Z` is L3 and `BACK` opens the `ESC` panel), so the
press does not also press an N64 button; a player who binds R3 to an N64 button
still gets that button, because this handler only observes the event. It is read
from `SDL_CONTROLLERBUTTONDOWN` in `pump_sdl_events`, on the same rule as the
keys: ignored while the `ESC` panel is open and before the game window exists.
A run whose starting value is not in the table joins at the first offered value
above it, so `OGRE_SPEED=6` cycles to 8 and then wraps to 1. `OGRE_SPEED_PAD`
exercises it from a script.

**The speed badge.** `app/src/speed_badge.cpp` shows `2x`, `4x` and so on in the
game window's lower-right corner for two seconds whenever the multiplier changes,
from the panel, the hotkeys or the row's own value at startup being replaced.
"1x" is drawn too, so stepping back down to normal speed is visible. The game's
picture is drawn by RT64 straight to its own swap chain and the renderer has no
UI pass, so the badge is a small borderless always-on-top SDL window placed over
the corner of the game window, drawn with the same bitmap font as the panel and
0.85 uniform window opacity (SDL2 has no per-pixel window alpha). No window is
created until the first change. Two limits, both from that design: the badge is
not drawn while the WINDOW row is `fullscreen`, because fullscreen is a display
space of its own, and it hides itself when the pointer moves over it, because
SDL2's window hit test has no click-through result and a click there would
otherwise be swallowed instead of reaching the game.


### Widescreen (the SETTINGS tab)

WIDESCREEN puts RT64 into its **Expand** aspect ratio, which widens the field of
view instead of stretching the picture. `rt64_workload_queue.cpp:134-211` derives
an `aspectRatioScale` from the output window, and `ProjectionProcessor::
processScene` (`rt64_projection_processor.cpp:101`) counter-scales the game's
projection matrices by `1/scale` for the projections that cover the screen and
are wider than tall, so the 3D field keeps its proportions and gains width. The
setting reaches RT64 through the runtime: `ultramodern::renderer::
set_graphics_config` flags an `UpdateConfigAction`, the renderer thread picks it
up in `events.cpp`, and `RT64Renderer::update_config` (`app/src/renderer.cpp:917`)
forwards it to `app_->updateUserConfig`.

WIDESCREEN is a toggle, and its `ON` state is scoped by a scene gate rather than
by the aspect ratio, because the game's 2D screens are authored for 4:3:

```
WIDESCREEN   [ ] OFF [x] ON
```

* `OFF` (the default) never changes the aspect ratio.
* `ON` turns Expand on only while the dispatcher's active scene (`D_800E810E`) is
  `0x03`, the mission. The setting exists for this scene: the 3D field gains
  width, and the game's 2D blits (the boot's publisher stills, njpeg story
  backgrounds) keep their 4:3 proportions and are pillarboxed in the window.

Earlier builds offered three options, `OFF` / `MISSIONS` / `ALWAYS`. Both
widescreen options opened the same 16:9 window and pillarboxed the same 4:3
scenes, so the split is gone (developer, session 105); the retired `missions`,
`always`, `1` and `2` spellings in the file and in `OGRE_WIDESCREEN` are read as
`on`.

`app/src/widescreen.cpp` is the only writer of `ar_option`, and it is called
once per frame from `update_gfx` beside `poll_scene`, because the active scene can
change on any frame. It reads the live `GraphicsConfig` and writes only when the
wanted value differs, so a steady scene costs one comparison per frame.

`LEFT`/`RIGHT` (or `SPACE`) step the group, and a mouse click on a marker sets
that option, exactly like GAME SPEED; the value is saved at
`<config>/settings.cfg` (`widescreen = off|on`).

#### The window's shape follows the toggle, not the scene

The window is sized once, from the toggle, and never changes shape while the game
runs. `create_window` asks `widescreen_initial_window_size` (`sdl_platform.cpp`)
and then `widescreen_fit_window` re-derives the width from the height the window
actually got, because the window manager can hand back a different height than
the one requested.

| toggle | window | a 4:3 scene | the mission |
|---|---|---|---|
| `OFF` | 4:3 | fills the window, no bars | 4:3, no bars |
| `ON` | 16:9 | **pillarboxed: black bars on the sides** | fills the width |

`widescreen_update` returns whether the **toggle** changed, and only that makes the
app re-fit the window (`main.cpp`). A scene transition must not resize the
window: the first version did exactly that, and the developer rejected it —
*"the window changes its size while the game is running"*. Changing the toggle from
the launcher or the `ESC` overlay re-fits the window once, which is the one case
where the shape is expected to change. A manual resize or a double-click to fill
the screen is left alone until the toggle changes.

#### Observations

Observations from the verification runs (2026-09-25, `docs/HANDOFF-2026-09-25-session102.md`):

* Entering and leaving scene `0x03` toggles Expand and back. A mission that
  interleaves the story scenes `0x02`/`0x0D` toggles on every visit, and the run
  continues normally (`[widescreen]` lines in the log).
* With `OFF` the window opens 953x715 (4:3 at a 715 window height) and the
  4:3 picture reaches both edges — no pillarbox, which was the developer's first
  report about the old fixed 1280x720 window.
* With `ON` the window opens 1271x715 (16:9) and stays; the boot,
  the title, the Load Game book and the story cutscenes are pillarboxed inside
  it, which is what the developer asked for.
* The mission field and its projected 2D HUD (the `NOTE` tooltip, the dialogue
  box, the battle unit panels) keep their proportions and the field fills the
  width.
* The `MISSION` banner row clips at both screen edges in 4:3 as well: it is the
  game's own scrolling marquee and not an Expand artifact.
* Proofs: `native-widescreen-launcher.png` (the row) and
  `native-widescreen-overlay.png` (the same row in the `ESC` overlay),
  `native-widescreen-pillarbox.png` and `native-widescreen-43-window.png` (the
  Load Game book in `ON` and `OFF` — the identical screen with and without
  the side bars), `native-widescreen-mission-expand.png` and
  `native-widescreen-mission-43.png` (a battle in the mission, in `ON` and
  `OFF`; not the same battle frame, but the same area and camera).

```bash
# the row, as a PPM (a ROM is auto-found, so force the launcher)
OGRE_LAUNCHER=1 OGRE_LAUNCHER_TAB=settings OGRE_LAUNCHER_SHOT=/tmp/ws.ppm \
  ./build-app/ogrebattle64

# the scene gate: Expand exactly while scene 0x03 runs, and the window unchanged
OGRE_WIDESCREEN=on OGRE_SCENE_LOG=1 OGRE_EXIT_AFTER_MS=30000 \
  ./build-app/ogrebattle64 2>&1 | grep -E '\[scene\].*0x0003|\[widescreen\]'
```

### Display: window, and the experimental resolution and MSAA rows (the SETTINGS tab)

Shipped:

```
DISPLAY
WIDESCREEN   [x] OFF [ ] ON
WINDOW       [x] WINDOWED [ ] FULLSCREEN
```

`WINDOW` is `GraphicsConfig::wm_option`; the renderer calls its backend's
`setFullScreen`, so the window is not recreated and the swap chain follows the
display mode. It is saved as `window = windowed|fullscreen` and
`OGRE_WINDOW=windowed|fullscreen` overrides the file for one run.

**Fullscreen is the renderer's geometry, and the port must not touch it.** RT64's
fullscreen is a raw `SetWindowPos` to the monitor rect on Windows and
`[NSWindow toggleFullScreen:]` on macOS, and neither goes through SDL, so SDL's
idea of the window's size does not follow. The WIDESCREEN row derives the
window's shape from its height, so it must not run while fullscreen:
`widescreen_fit_window` returns early when the live config asks for fullscreen and
logs `[widescreen] fullscreen: the renderer owns the window's shape` once, and
`widescreen_update` no longer reports a mode change on its first call (the window
was created at that mode's shape already). A run that started fullscreen used to
re-fit the window on its first frame — invisible on macOS, where SDL ignores a
resize of a window it knows is fullscreen, and a 4:3 window in the display's
top-left corner on Windows, where SDL did not perform the transition and applied
the resize. Leaving fullscreen is the other direction: `RT64Renderer::update_config`
calls `widescreen_request_refit()` after it has restored the window, and the next
frame re-derives the shape, so a WIDESCREEN change made while fullscreen is
honoured on the way out.

**RESOLUTION and MSAA are experimental and off.** Both are implemented and both
reach RT64, and a player run with them produced visual artifacts (developer,
session 121), so they are hidden and inert until the artifacts are handled. With
`OGRE_DISPLAY_EXPERIMENTS=1` they appear under WINDOW and are applied:

```
DISPLAY
WIDESCREEN   [x] OFF [ ] ON
RESOLUTION   [x] NATIVE [ ] 2X [ ] AUTO
MSAA         [x] OFF [ ] 2X [ ] 4X [ ] 8X
WINDOW       [x] WINDOWED [ ] FULLSCREEN
```

| row | options | what it changes |
|---|---|---|
| `RESOLUTION` | `NATIVE` / `2X` / `AUTO` | `res_option`. `NATIVE` is RT64's `Original`, the game's own 320x240 target, and what the port drew before the row existed. `2X` is `Original2x`, which `set_application_user_config` (`app/src/renderer.cpp`) turns into RT64's `Manual` at `resolutionMultiplier 2.0`. `AUTO` is `WindowIntegerScale`, the largest integer multiple of the native resolution that fits the window |
| `MSAA` | `OFF` / `2X` / `4X` / `8X` | `msaa_option`, RT64's multisample antialiasing. A change also rebuilds the render targets (`updateMultisampling`) |

The gate is `OGRE_DISPLAY_EXPERIMENTS` (`1`/`on`/`true`/`yes`; `0`/`off`/`false`/
`no` is off). A set `OGRE_RESOLUTION` or `OGRE_MSAA` also enables it, so the debug
spellings below work on their own. While it is off:

- the rows are absent from the tab, in the launcher and in the overlay
  (`app/src/ui.cpp`, `Panel::build_rows`);
- the two values are not applied at all, whatever the file or the environment
  says (`applied_resolution`/`applied_antialias` in `app/src/settings.cpp`), and
  the boot prints
  `resolution 2x and msaa 4x are experimental and not applied; set OGRE_DISPLAY_EXPERIMENTS=1 to enable them`;
- a value already in `settings.cfg` is kept, not overwritten: the file records
  what was configured, and the flag decides whether it is used.

With the flag on they are saved as `resolution = native|2x|auto` and
`msaa = off|2x|4x|8x`, and `OGRE_RESOLUTION`/`OGRE_MSAA` override the file for one
run without writing it.

All three rows apply through `RT64Renderer::update_config`
(`app/src/renderer.cpp:917`) on the next frame, so they can be changed from the
in-game `ESC` overlay. `settings.cpp` and `widescreen.cpp` are two writers of one
`GraphicsConfig`: each starts from the live config and changes only its own
fields, so a widescreen scene transition does not reset the resolution and a
resolution change does not reset the aspect ratio. The applied values are printed
once per change:

```
[renderer] config: resolution 2x (mult 2.00), msaa 4x, window fullscreen
```

`GRAPHICS API` is not a row. It is fixed at renderer creation, so it stays an
environment variable (`OGRE_GRAPHICS_API`). `REFRESH RATE` and
`HIGH-PRECISION FRAMEBUFFER` are also in `GraphicsConfig` and remain at their
defaults.

Proofs: `native-launcher-settings.png` (shipped rows),
`native-launcher-settings-experiments.png` (`OGRE_DISPLAY_EXPERIMENTS=1`) and
`native-overlay-settings.png` (the shipped rows, with the pad script below having
set WINDOW to FULLSCREEN).

### Sounds and volume (the SETTINGS tab)
```
AUDIO
SOUNDS   [x] ON [ ] OFF
VOLUME   ----------| 100%
```

SOUNDS is the audio output's mute and VOLUME is its gain. `LEFT`/`RIGHT` (or
`SPACE`) step both: SOUNDS wraps between `ON` and `OFF` like the other radio
rows, and VOLUME moves the handle 5% per press and clamps at the ends rather than
wrapping. A mouse click sets a radio marker or the slider cell it lands on (11
cells, 10% each).

The bar is `kVolumeCells` = 11 characters with the handle on the cell nearest the
percent, so 0 renders `|----------`, 50 renders `-----|-----` and 100 renders
`----------|`.

The gain is applied in `queue_audio_samples` (`app/src/sdl_platform.cpp`): 100
queues the game's buffer unchanged, a lower gain scales a copy into a scratch
buffer, and 0 queues silence. The frame count is the same at every gain. That is
deliberate: `ultramodern::audio_dma_busy()` paces the game's audio generation
from the queued depth (`get_frames_remaining`), so a mute that queued nothing
would report the AI idle and make the game overproduce. Measured with a probe
(session 106, reverted): at gain 50 `peak_out = peak_in/2`, and at gain 0
`peak_out = 0` with 1104 samples still queued per buffer.

Both values are saved at `<config>/settings.cfg` (`sounds = off|on`,
`volume = <0..100>`). `OGRE_SOUNDS` and `OGRE_VOLUME` override the file for one
run without writing it, the same rule as `OGRE_SPEED`. A file written before the
rows existed has neither key and loads as `ON` / `100`, which is what the app did
before them. The browser build also reads `<config>/settings.cfg` for GAME SPEED,
WIDESCREEN and MOUSE ENABLED (`settings.cpp` is compiled into the wasm target and
`main_web.cpp` calls `load_settings("/ogre")` before `recomp::start`). Its
SOUNDS/VOLUME rows are different: the browser's audio path is the page's
AudioWorklet, which starts enabled (like native; `?audio=0` starts muted) and
takes its gain from the overlay (session 191; default changed in session 204).

Proofs: `native-launcher-settings.png`, `native-launcher-settings-experiments.png`
and `native-overlay-settings.png` (the tab in the launcher, the same tab with the
experimental rows enabled, and in the `ESC` overlay with the pad script above
having set WINDOW to FULLSCREEN).

### Mouse enabled (the SETTINGS tab)
```
INPUT
MOUSE ENABLED   [x] OFF [ ] ON
```

MOUSE ENABLED is the switch for the port's mouse support, and `OFF` is the
default. `ON` lets the pointer drive the two screen cursors the port implements:
the world map's (scene `0x05`) and the mission field's (scene `0x03`), with the
left click that acts as the game's `A` and the edge push that scrolls either
view. `OFF` is what every build before the row did, and the operating system
pointer is then left visible over the game window, because the game is played
with the keyboard or a pad.

The row is published to `ogre_map_cursor_set_enabled` and
`ogre_mission_cursor_set_enabled` on every change, so a change under the `ESC`
overlay takes effect on the next frame. The value is saved at
`<config>/settings.cfg` as `mouse = off|on`; `OGRE_MOUSE=off|on` overrides the
file for one run without writing it, and `OGRE_MAP_CURSOR` /
`OGRE_MISSION_CURSOR` still force one screen on or off whatever the row says.
A file written before the row existed has no key and loads as `OFF`.

Proofs: `docs/proofs/native-launcher-mouse-off.png` and
`-mouse-on.png` (the SETTINGS tab with the row off, and after the scripted key
run turned it on).

### The in-game overlay

`ESC` during play opens a borderless, always-on-top SDL window placed over the
game window (`app/src/overlay.cpp`). It draws the same `ui::Panel` with the same
bitmap font, so the two screens look identical; the tab bar shows MODS greyed and
MAIN, CONTROLS, SETTINGS and DEBUG active. MAIN stays active because it carries
the EXIT GAME row, which is the overlay's own way to end the run; MODS is the one
tab a running game cannot use, because the runtime loads mods before it boots.
`ESC` closes it and returns the keyboard to the game.

The panel opens on CONTROLS, not on MAIN: `Panel`'s Overlay constructor sets that
tab (`app/src/ui.cpp`), so the first thing a player sees is the bindings list.

EXIT GAME records a request and `update_gfx` (`app/src/main.cpp`) polls it next
to the window-close flag, so both exit paths share one teardown, its dumps and
`ultramodern::quit`. Both are checked against the game's own frame counter
(`D_800AEFA4`, read by `overlay_frames_produced`): an exit before the game has
produced frames leaves the process with `_Exit(0)` instead of running the
runtime's teardown, because `ultramodern::quit` while the game thread is inside
`ultramodern::preinit`, or while RT64 is still building its renderer, leaves
`recomp::start` blocked in `game_thread.join` or throws out of the shutdown. That
is the same reason the `OGRE_EXIT_AFTER_MS` path leaves through `_Exit`.

RESTART GAME is the MAIN tab row between ROM and EXIT GAME, and exists only in
the overlay (the launcher has no running game). It ends the run through the same
teardown as EXIT GAME and then starts a new copy of the executable with the same
arguments, so the ROM boots from the beginning with no launcher. The new process
is spawned with `posix_spawn` (Windows: `_wspawnv`) and this one leaves with
`_Exit`; `execv` replaces the image while the runtime's unjoined game threads are
alive and hangs on a libc lock they hold. `relaunch_process()` calls
`crash_log::flush()` first, which restores stdout/stderr from the capture pipe,
so the new process inherits the terminal or the redirected log file. The new
process reads `OGRE_RESTARTED=1`, which is the rule that keeps it off the start
screen when a mod is installed. The row is `docs/proofs/native-overlay-restart-row.png`.

While it is open, `get_input` reports an idle controller (`buttons=0`, stick 0),
so the game's own menus do not see the keys used to navigate the panel. The game
keeps running: the overlay does not pause emulation.

The window is created on the first `ESC`, sized and positioned from
`SDL_GetWindowPosition`/`SDL_GetWindowSize` of the game window and re-synced each
frame, and given `SDL_SetWindowOpacity` (default 0.90) because SDL has no
per-pixel alpha for a normal window. It is not covered on macOS fullscreen: a
fullscreen window lives in its own Space, which another window cannot overlay.
No RT64 change was needed.

The overlay's window is a second SDL window for the whole run, which breaks the
game window's close button unless the app handles the close event itself. SDL
synthesises `SDL_QUIT` from a window's `SDL_WINDOWEVENT_CLOSE` only while that
window is the last one in its global window list (`SDL_windowevents.c`), and the
overlay is hidden and shown again rather than destroyed, so it stays in that list.
`pump_sdl_events` (`app/src/sdl_platform.cpp`) therefore quits on a
`SDL_WINDOWEVENT_CLOSE` whose `windowID` is the game window's, and ignores a close
request for the overlay window, where `ESC` is the dismiss.

### Verifying it without a human

```bash
# every launcher tab, as a PPM
for tab in main mods controls settings debug; do
  OGRE_PREF_DIR=/tmp/ui OGRE_LAUNCHER=1 OGRE_LAUNCHER_TAB=$tab \
    OGRE_LAUNCHER_SHOT=/tmp/ui-$tab.ppm ./build-app/ogrebattle64
done

# rebind A to P through the launcher's real key handler
OGRE_PREF_DIR=/tmp/ui OGRE_LAUNCHER=1 OGRE_LAUNCHER_KEYS="Tab,Tab,Tab,Space,p" \
  OGRE_LAUNCHER_SHOT=/tmp/ui-capture.ppm ./build-app/ogrebattle64
grep '^a.key' /tmp/ui/controls.cfg      # a.key = P

# the overlay's real ESC path, and its own rebind
OGRE_PREF_DIR=/tmp/ov OGRE_ROM=assets/ogre64.z64 OGRE_OVERLAY_AT_MS=4000 \
  OGRE_OVERLAY_KEYS="Space,p" OGRE_CAPTURE_OVERLAY=/tmp/overlay.ppm \
  OGRE_EXIT_AFTER_MS=8000 ./build-app/ogrebattle64

# RESTART GAME from the overlay on the MAIN tab, with no window on screen. The
# new process repeats the same scripted keys, so the log holds one
# "[overlay] RESTART GAME" and one "[boot] init_sdl..." per generation; stop it
# when the second boot has appeared.
SDL_VIDEODRIVER=dummy OGRE_PREF_DIR=/tmp/rs OGRE_ROM=assets/ogre64.z64 \
  OGRE_OVERLAY_AT_MS=9000 OGRE_OVERLAY_TAB=main \
  OGRE_OVERLAY_KEYS="Down,Return" ./build-null/ogrebattle64
grep -c '\[boot\] init_sdl' /tmp/rs.log   # 2 after one restart

# change GAME SPEED from 1 to 4 in the overlay while the game runs
OGRE_PREF_DIR=/tmp/gs OGRE_ROM=assets/ogre64.z64 OGRE_OVERLAY_AT_MS=2500 \
  OGRE_OVERLAY_TAB=settings OGRE_OVERLAY_KEYS="Right,Right" \
  OGRE_CAPTURE_OVERLAY=/tmp/gs.ppm OGRE_OVERLAY_SHOT_MS=1200 \
  OGRE_EXIT_AFTER_MS=7000 ./build-app/ogrebattle64
grep '^game_speed' /tmp/gs/settings.cfg     # game_speed = 4

# the experimental DISPLAY rows, from keys and then from a pad, in the launcher
# (without OGRE_DISPLAY_EXPERIMENTS the two rows are absent and inert)
OGRE_PREF_DIR=/tmp/dp OGRE_DISPLAY_EXPERIMENTS=1 OGRE_LAUNCHER=1 \
  OGRE_LAUNCHER_TAB=settings \
  OGRE_LAUNCHER_KEYS="Down,Down,Right,Down,Right,Down,Right" \
  OGRE_LAUNCHER_SHOT=/tmp/dp.ppm ./build-app/ogrebattle64
grep -E '^(resolution|msaa|window)' /tmp/dp/settings.cfg
# resolution = 2x / msaa = 2x / window = fullscreen

# a pad opens the overlay and changes WINDOW; the game sees an idle pad
OGRE_PREF_DIR=/tmp/pad OGRE_ROM=assets/ogre64.z64 OGRE_OVERLAY_TAB=settings \
  OGRE_OVERLAY_PAD="back,ddown,ddown,dright" OGRE_CAPTURE_OVERLAY=/tmp/pad.ppm \
  OGRE_OVERLAY_SHOT_MS=2500 OGRE_EXIT_AFTER_MS=14000 ./build-app/ogrebattle64
# must print "[overlay] shown", then a "[renderer] config:" line with window
# fullscreen, then "[input] overlay open: game input suppressed"

# the overlay's EXIT GAME (MAIN is the tab the panel opens on with OGRE_OVERLAY)
OGRE_PREF_DIR=/tmp/ex OGRE_ROM=assets/ogre64.z64 OGRE_OVERLAY=1 \
  OGRE_OVERLAY_TAB=main OGRE_OVERLAY_KEYS="Space" \
  OGRE_EXIT_AFTER_MS=60000 ./build-dist/ogrebattle64
# must print "[overlay] EXIT GAME" and exit 0 with no error.log

# the game window's close button, after the overlay has been opened and closed
OGRE_PREF_DIR=/tmp/cl OGRE_ROM=assets/ogre64.z64 OGRE_OVERLAY=1 \
  OGRE_OVERLAY_KEYS="Escape" OGRE_WINDOW_CLOSE_AT_MS=9000 \
  OGRE_EXIT_AFTER_MS=60000 ./build-dist/ogrebattle64
# must print "[SDL] game window close requested" and exit 0 with no error.log
```

Convert a PPM with `sips -s format png <in> --out <out>` on macOS.

## Mods

The runtime (`librecomp/src/mods.cpp`) has a complete mod system: it opens every
mod it finds, recompiles a code mod's MIPS at load time, applies the function
hooks and replacements the mod declares, and persists the player's toggles and
per-mod option values. The port wires it up and gives it a UI.

**Enabling it was two lines and a screen.** `recomp::start()` already called
`initialize_mods()` and `scan_mods()`, and `wait_for_game_started()` already
loaded the enabled mods — but only when `GameEntry::mod_game_id` is non-empty,
and it was never set, so every mod in `mods/` was parsed and thrown away.
`app/src/main.cpp` now sets it to `MOD_GAME_ID` (`app/src/game.hpp`) and calls
`initialize_mods()` + `scan_mods()` before the start screen, so the screen can
list the mods and write a toggle before the game starts. The second scan inside
`recomp::start` re-reads `mods.json` and keeps the toggles.

### Where the files live

| path | what |
|---|---|
| `<config>/mods/*.nrm` | one file per mod; the packaged mod |
| `<config>/mod_config/<mod id>.json` | that mod's option values |
| `<config>/mods.json` | which mods are enabled, and their order |

`<config>` is the executable's own directory unless `OGRE_PREF_DIR` overrides it.

### The start screen

`app/src/launcher.cpp` draws the start screen's list under the wordmark. The list
is the shared tabbed `ui::Panel` (`app/src/ui.cpp`), so the in-game overlay shows
the same rows. There are five tabs:

```
[ MAIN ] [ MODS ] [ CONTROLS ] [ SETTINGS ] [ DEBUG ]
```

```
MAIN         Start Game starts the game ([ ] and not selectable until a ROM is
             loaded), then the ROM row, which reads [x] ROM loaded with the file
             name or [ ] No ROM and opens the file picker, then Exit Game, which
             quits. Exit Game is last on purpose: it is the one row a stray
             SPACE or ENTER must not land on.
MODS         one row per mod, then one row per visible option of that mod; a
             mod's short description sits in a second column
CONTROLS     one row per N64 button with its keyboard key, its gamepad source and
             the field-map action; see "Controller bindings and the in-game
             overlay"
SETTINGS     GAME SPEED, then a DISPLAY section (WIDESCREEN, WINDOW, plus the
             experimental RESOLUTION and MSAA rows when
             OGRE_DISPLAY_EXPERIMENTS=1), an AUDIO section (SOUNDS, VOLUME) and
             an INPUT section (MOUSE ENABLED); see the SETTINGS sections below
DEBUG        the live Chaos Frame readout
```

```
TAB / SHIFT+TAB  switch tab
UP / DOWN        select a row (section headings, and Start Game before a ROM is
                 loaded, are skipped)
SPACE            activate the selected row: Start Game plays, Exit Game quits, the
                 ROM row opens the file picker, a mod row toggles, an option row
                 steps, the GAME SPEED row steps, a binding row arms a rebind
LEFT / RIGHT     step the selected option's or setting's value
ENTER            play, or open the ROM picker when no ROM is loaded or the ROM
                 row is selected; on Exit Game it quits, the same as SPACE
mouse            click a tab to switch, a row to activate it, a GAME SPEED radio
                 marker to set that speed, elsewhere to play
```

Choosing a ROM — by picker or by dropping one on the window — **does not start
the game**. The ROM row shows `[x] ROM loaded` with the file name, Start Game
becomes selectable, and the selection moves to it; ENTER or SPACE then plays.
That is what makes START GAME meaningful on the first run, and the ROM row is
what makes the whole screen usable from the keyboard alone.

A toggle goes to `recomp::mods::enable_mod`, which writes `mods.json`; an option
value goes to `recomp::mods::set_mod_config_value`, which writes
`mod_config/<mod id>.json` on the runtime's config thread. The start screen
appears when no ROM is loaded and whenever a stored ROM is ready with at least
one mod installed, so the player always has a way to turn a shipped mod off. Any
mod can be removed by deleting its `.nrm`.

### Building an example mod

`mods/skip-boot-logos/` is the reference: one code mod, one entry hook on a
scene update, and the section macros in `include/`. It writes the pending-scene
word from scene `0x09`'s update so the boot goes straight to the title, skipping
the boot intro and the publisher stills (~26 s in total). Its manifest sets
`enabled_by_default = false`, so the shipped package plays the vanilla boot until
the player turns it on in the MODS section. The runtime has always read that
field from `mod.json`; `RecompModTool` did not write it, so every mod was enabled
— the tool now parses and emits it (`patches/n64recomp-ob64.patch`).

**Skip to the title from scene `0x09`, not from scene `0x0A`.** Writing the word
from scene `0x0A`'s update cuts the stills to one frame, and the title then
produces no display lists at all and the last presented frame stays on screen.
Scene `0x0A`'s enter and leave set up and tear down globals in overlay C that
only its *completed* state machine leaves consistent. Entering the title from
scene `0x09` never runs `0x0A` and renders correctly.

```sh
make mod-syms        # -> mods/reference/{dump,data_dump}.toml
make example-mods    # -> build/mods/skip-boot-logos.nrm
```

`make mod-syms` runs N64Recomp with `--dump-context` on the linked
`build/ogrebattle64.elf`; a mod names the functions it hooks and the mod tool
resolves those names against that dump. Both files are generated and gitignored,
for the same reason `RecompiledFuncs/` is: they need the ROM.

`tools/build-example-mods.sh` compiles each mod's `src/*.c` to big-endian MIPS
and runs `RecompModTool` on the result. Apple's clang has no MIPS target, so the
script uses a `mips-linux-gnu-gcc` when one is on `PATH` and otherwise runs
`gcc-mips-linux-gnu` in a `debian:bookworm-slim` container.

`make dist` requires at least one `.nrm` in `build/mods/` and fails with the
`make example-mods` instruction when there is none; it does not build mods
itself. A package built from a release bundle gets them from `files.tar.gz`
(see "Releases (GitHub Actions)"), and `tools/smoke-dist.sh` fails a package
whose `mods/` directory carries no `.nrm`.

Shipped mods: `skip-boot-logos` (boot to the title), `exp-overflow` (carry the
leftover EXP over a level up), `item-randomizer` (reroll item acquisitions) and
`permanent-suspend` (keep the suspend save after it is loaded).

`mods/permanent-suspend/` is a `RECOMP_PATCH` with a base-game call, which the
other mods do not do. A mod cannot `jal` a base function directly: the linker has
no definition for the symbol, and a 26-bit call from the mod's `0x81000000`
segment to the game's `0x800xxxxx` segment does not fit (the build fails with
`relocation truncated to fit: R_MIPS_26`). The mod calls through a `volatile`
address instead, so the compiler emits `lui`/`addiu`/`jalr`, which N64Recomp
turns into a `LOOKUP_FUNC` that the runtime resolves against the loaded game.

### What a hook can reach

A mod declares a hook as a *section ROM address + function vram* pair, and the
runtime resolves it through `get_vrom_to_section_map()` — the sections
registered by `register_base_overlays()`, which are the ELF's own sections
(`.entry`, `.main`, `.streamedA/B/C`). A hook in a streamed bank unit
(`app/src/bank_overlays.cpp`) is not covered by that map and is unproven; start
with functions in the base sections.

### Modding SDK header (`mods/include/ogre64.h`)

`mods/include/ogre64.h` is a standalone C99 freestanding header for code mods
compiled with `-nostdinc -ffreestanding`. Include it with `-I mods/include` (or
`-I ../include` from a mod directory under `mods/`).

It provides:

- Freestanding fixed-width types (`u8`..`u64`, `s8`..`s64`, `f32`, `f64`) and
  the `RECOMP_*` section macros (compatible with `modding.h`).
- Typed volatile pointers, structs (`OgreInventorySlot`, `OgreObjectDropEntry`,
  `OgreSpriteEntry`, `OgreSceneDescriptor`), and inline accessors for verified
  guest-RAM globals (`ogre_active_scene_id()`, `ogre_request_scene()`,
  `ogre_chaos_frame()`, `ogre_gold()`, `OGRE_INVENTORY_278`, `OGRE_INVENTORY_40`,
  `OGRE_SAVE_IMAGE`, etc.).
- Hook-name string macros (`OGRE_FN_*`) verified against `mods/reference/dump.toml`
  for resident base functions and streamed bank functions.
- Typed `RECOMP_IMPORT("*", ...)` declarations and `static inline` wrappers
  (`ogre_log`, `ogre_os_get_count`, `ogre_consumable_name`,
  `ogre_checksum_sum_seeded`, `ogre_asset_size`, `ogre_lz_decompress`,
  `ogre_save_slot_validate`, `ogre_memcpy`, `ogre_bzero`, `ogre_malloc`, etc.)
  backed by `base_exports.inc` and `librecomp`. Unused imports in the header are
  dropped by `RecompModTool` and add no runtime dependencies.

### Four runtime fixes this needed

All four are in `patches/n64modernruntime-ob64.patch`; without them a hook either fails
to load, corrupts memory, or the periodic snapshot kills the process.

1. **Section indices.** A generated `RelocEntry.target_section` is the
   *recompiler's* number for an ELF section (this port's code sections are
   3/6/9/12/16 of 23). `populate_reference_symbols` looks the function up by its
   *position* in the code-section table, so it found nothing and the mod failed
   with `Failed to load mod code (Code mod loading internal error)`.
   `context_from_regenerated_list` now translates the index
   (`get_code_section_index_from_section_index`).
2. **Data relocations.** A HI16/LO16 relocation against a section that holds no
   code is a data reference. This project recompiles with absolute symbols, so
   the immediate already holds the final address and the runtime has no load
   address for that section (`section_addresses[data_section]` is zero).
   Regenerating it as a reference-symbol relocation emitted a load from address
   0 and the following store ran off the end of RDRAM. Those relocations are now
   left as the immediates they are.
3. **macOS code pages.** macOS maps the executable's `__TEXT` with an `r-x`
   maxprot, so `mprotect` fails with `EACCES` and `vm_protect` returns
   `KERN_PROTECTION_FAILURE`; patching a recompiled function's entry to point at
   its hooked version is a write there, and it died with `SIGBUS` inside
   `apply_regenlist` -> `patch_func`. `unprotect` now replaces the page with a
   private anonymous copy whose maxprot is `rwx` (`vm_remap` with
   `VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE`) before making it writable.
4. **The periodic `[snap]` snapshot dereferenced 4 GiB past RDRAM.** The runtime
   dumps a message-queue snapshot every ~90 VI retraces
   (`ultramodern::debug_dump_queue_snapshot`), enabled with `OGRE_SNAP` (session
   116 made it opt-in; it ran unconditionally before that). Its guest addresses are 32-bit,
   and it converted them with `TO_PTR`/`addr - 0xFFFFFFFF80000000`, which only
   works on a value that is already sign-extended: a bare `uint32_t` zero-extends,
   so the computed host address was `rdram + addr + 0x80000000`. Whether that
   faults depends on the process address map, which is why it was intermittent —
   the snapshot had been printing garbage (`count=-1996517056`) and the
   developer's run died in `debug_dump_queue_snapshot + 0xF7` with the fault
   4 GiB past RDRAM. It now sign-extends before the map, as `function_trace.cpp`
   already did. The snapshot is a diagnostic, so this is a fix to the diagnostic;
   a `[snap]` line with an impossible count is now a bug report about the game,
   not about the snapshot.

### The browser build: bundled code mods

WebAssembly has no runtime code generation: `LiveRecomp` is sljit, which emits
x86-64 or AArch64 machine code, and a wasm function's body cannot be made
writable and executable. The native runtime also installs a hook or a
replacement by overwriting the first bytes of a recompiled function, which a wasm
build cannot do. The browser build therefore loads only the mods this port ships,
and it loads them from code compiled into the binary.

`tools/gen_web_mods.py` turns each `build/mods/*.nrm` into C++:

- it runs `tools/N64Recomp/build/OfflineModRecomp` on the archive's
  `mod_syms.bin` and `mod_binary.bin`, against `mods/reference/dump.toml`;
- it writes the result as `app/src/web_mods/<mod id>.cpp`, in a namespace,
  compiled against `app/src/web_mod_recomp.h` (`recomp_context`, the `MEM_*`
  byte rules and the reloc macros, without the game's single
  `section_addresses` global);
- it writes `app/src/web_mods/bundled_mods.cpp`, which embeds the `.nrm` bytes,
  exports `recomp_find_static_mod`, and builds a
  `recomp::mods::StaticModInfo` per mod;
- it writes `instrumented.txt`, the game functions the mods hook or replace.

The `.nrm` archives are still installed through the mod system: `web_mods.cpp`
calls `recomp::mods::register_embedded_mod` for each one, so the manifest, the
config options, the MODS tab and `mods.json` are the native ones. What changes is
`ModHandle::load_mod_code` on wasm: `StaticModCodeHandle` hands out the compiled
function table instead of asking the live recompiler for one
(`librecomp/src/mods.cpp`).

The call sites come from `tools/web_mod_hooks.py`, which `make recomp` and
`make web` run. For each instrumented function it inserts a `__EMSCRIPTEN__`
block after the generated `recomp_trace_entry`:

```c
ogre_web_mod_entry_hook(rdram, ctx, 0x80177DCC);          // a hook
if (ogre_web_mod_replace(rdram, ctx, 0x80074834)) {       // a replacement
    return;
}
```

The helpers (`app/src/web_mods.cpp`) resolve the function's vram against the
loaded mods: `run_entry_hook` finds the hook slot and calls
`recomp::mods::run_hook`, and `run_static_replacement` calls the replacement the
mod registered. An unenabled mod registers nothing, so both are no-ops. Native
builds never see the calls; the block is inside `#ifdef __EMSCRIPTEN__`.

A bundled mod with a **return** hook is refused at load (`HooksUnavailable`):
only an entry call site is generated.

`make web-mods` needs `build/mods/*.nrm` (`make example-mods`),
`mods/reference/dump.toml` (`make mod-syms`) and
`tools/N64Recomp/build/OfflineModRecomp`. Its output is gitignored; the private
data bundle carries it to CI (`tools/data-bundle.sh`).

OfflineModRecomp turns a "static function" (a fall-through or jump into a
function's interior) into a separate C function, as the normal driver does.
`emit_fallthrough_tails` is off for mod code: a mod is compiled as whole
functions, so a trailing delay slot of a branch is not a fall-through, and the
next address can be `.rodata` rather than instructions. Both changes are in
`patches/n64recomp-ob64.patch`.

## Config directory

The executable's own directory by default (`SDL_GetBasePath`), so saves and
mods live beside the app. `OGRE_PREF_DIR` overrides it; a read-only install
location falls back to the per-user preference dir:

- macOS: `~/Library/Application Support/ogrebattle64/`
- Linux: `~/.config/ogrebattle64/`
- Windows: `%APPDATA%\ogrebattle64\`

## Troubleshooting

### RT64 submodules won't check out ("Unable to find current revision")

RT64 pins contrib submodules (imgui, xxHash) to commits that aren't always
fetchable by plain `git submodule update`. Fix by fetching the pinned commit
explicitly:

```sh
git -C tools/RT64/src/contrib/imgui fetch origin <pinned-sha>
git -C tools/RT64/src/contrib/imgui checkout <pinned-sha>
```

### DXC shader compiler aborts ("Library not loaded: libz.dylib")

The bundled `dxc-macos` needs `libz.dylib` next to it (its `DYLD_LIBRARY_PATH`
includes `tools/RT64/src/contrib/dxc/lib/x64`). Install zlib and symlink it in:

```sh
brew install zlib
ln -sf "$(brew --prefix zlib)/lib/libz.dylib" tools/RT64/src/contrib/dxc/lib/x64/libz.dylib
```

### `metal` tool missing ("missing Metal Toolchain")

RT64's macOS shader build calls `xcrun -sdk macosx metal`. Xcode 26 and later
require the separate Metal toolchain component; `xcrun -sdk macosx metal
--version` fails while it is missing:

```sh
xcodebuild -downloadComponent MetalToolchain
```

### RT64 build still fails after changes

The RT64 CMake cache is sticky; after touching `tools/RT64/CMakeLists.txt` or
fixing toolchain issues, delete the `build-app` directory and reconfigure.

