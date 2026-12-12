# Diagnostics toolkit

Frame capture workflows, RDRAM dumps, the live console, checkpoints, watchpoints, browser diagnostics, and the offline inspection tools under `tools/`.

Companion guides:

- [Building and running the PC port app](app-build.md) — prerequisites, build variants, saves, controls, overlay, mods, and troubleshooting.
- [Environment knobs and runtime flags](env-knobs.md) — every `OGRE_*` variable, browser query knobs, and scene/step forcing.

## Capturing and comparing frames

### Capturing the native output

Do **not** use `screencapture` to decide whether the renderer works. On a locked
or asleep display it returns the last frame the window server committed, which
can be seconds old (a cycling clear colour stays one colour across many
captures), and the session-26 "the window is black" conclusion came from exactly
that. Measure the presented texture instead:

```sh
# one command: submit the probe every 30 VIs and read back what is presented
OGRE_SYNTH_FRAME=1 OGRE_SYNTH_AT_MS=900 OGRE_SYNTH_PERIOD=30 OGRE_NO_DUMMY_VI=1 \
  OGRE_CAPTURE_PRESENT=/tmp/frame OGRE_CAPTURE_AFTER=200 \
  OGRE_EXIT_AFTER_MS=8000 ./build-app/ogrebattle64
# -> /tmp/frame.201.ppm, /tmp/frame.202.ppm, ... (P6; the swap chain is BGRA8)
```

`OGRE_CAPTURE_PRESENT` is the ground truth for "what does RT64 present": it is
the swap-chain texture itself, with no window server in the path. Add
`OGRE_CAPTURE_TARGET=/tmp/target` to also dump the render target the VI renderer
sampled, which separates "the RDP did not draw" from "the presenter dropped it".
The port reads `OGRE_CAPTURE_PRESENT` **once** at startup and passes the path to
RT64 through `ogre_present_capture_path()`; the console's `snap` command toggles
it without touching the environment, because the UCRT's `putenv` copies the
string and hiding an entry by rewriting its name is a POSIX-only trick (that
copy left the capture on in v0.4.0's Windows build and crashed the D3D12 backend
on the first present — session 107). A value you set in the environment wins over
`snap`, and `snap` says so.

`OGRE_SYNTH_FRAME` turns on `OGRE_PRESENT_ALWAYS` and `OGRE_PRESENT_FBTARGET` for
you (with `setenv(..., overwrite=0)`, so an explicit value still wins); with
`OGRE_SYNTH_NO_DL` it turns on only `OGRE_PRESENT_ALWAYS`, because the
render-target fallback would bypass the RAM upload path the raw probe is testing.
The probe also pins the VI to its own framebuffer every VI (`osViSwapBuffer`), so
the presented frame is the probe's and not whichever of the game's framebuffers
the VI happened to point at; `OGRE_SYNTH_FORCE_VI=0` turns that off.

Without `OGRE_PRESENT_ALWAYS` a stalled boot never re-presents and the window
keeps an old black frame even though the render path works, and without
`OGRE_PRESENT_FBTARGET` an RDP-only fill has no framebuffer in the manager so the
presenter uploads empty RDRAM instead of the drawn target.

### Capturing the opening, native and in the browser

`tools/intro_capture.py` writes one PNG per second for the first 30 s of the
game in both renderers, plus a contact sheet and a per-frame pixel report:

```sh
python3 tools/intro_capture.py              # both, 30 s, 1 fps
python3 tools/intro_capture.py --mode native
python3 tools/intro_capture.py --mode web --seconds 40
python3 tools/intro_capture.py --mode web --seconds 8 --interval-ms 100
```

`--interval-ms` (minimum 20, default 1000) samples the window more densely; the
frame count is `seconds * 1000 / interval-ms`. The native side passes it to
RT64 as `OGRE_CAPTURE_EVERY_MS`, and the browser probe schedules its captures on
the same absolute millisecond grid. The publisher stills need it: the QUEST hold
is 1.6-1.9 s long, so a 1 fps series samples it once or twice, and a 100 ms
series measures every present-like instant of the hold (session 183). A series
longer than 60 frames is laid out in 12 columns in the contact sheet.

`t = 0` is the first frame of the game's first scene, and not the runtime's
first (blank) present. The native side runs `build-app/ogrebattle64` with
`OGRE_SPEED=1 OGRE_NO_AUDIO=1 OGRE_CAPTURE_EVERY_MS=1000` and converts RT64's
`OGRE_CAPTURE_TARGET` readbacks, so the series is the VI-sampled image rather
than a window capture. The browser side is `debug/probes/intro-capture.cjs`: it
boots the wasm build with the GPU backend, captures the canvas in-page with
`canvas.toDataURL`, and starts `debug/server.py` itself when nothing answers the
URL.

The report is the point. A capture that is blank, stretched, or taken at the
wrong moment looks like a rendering bug, and that failure has cost this project
several sessions. Every frame is reported with `nonBlack / colourful / white`
counts from a 160x120 sample of the same frame, and the run prints each frame's
wall time and the scene timeline. `contact-native.png` and `contact-web.png` are
the whole series as a 6x5 grid.

Measured at `OGRE_SPEED=1` on this machine: the native series starts at the
first frame of scene `0x09` (about 3 s after launch), reaches the publisher
stills (`0x0A`) 9 s into the series and holds the QUEST logo at 22-24 s. The GPU
browser series also starts at its first scene, reaches `0x0A` 15 s in (its intro
runs longer) and holds the QUEST logo at 24-25 s. Without the GPU backend
(`--software-gl`) the boot is much slower: one 40 s run presented its first
non-black frame at 22.8 s and entered scene `0x09` at game time 27.6 s, so a
30 s window never reaches the publisher stills.

### Comparing a browser frame with a native capture

`tools/web_frame_cmp.py CANVAS.png TARGET.bin` is the comparator between a
`#game-canvas` screenshot (see `docs/guides/web-probes.md`) and an
`OGRE_CAPTURE_TARGET` `.bin` of the same screen. It crops the element's 1 px
border, undoes the CSS upscale of the drawing buffer, and prints the mean
absolute / mean signed difference per channel and the fraction of channel
samples that match exactly.

The element's drawing buffer is the VI's visible area (`fbSize` minus the
overscan crop; session 160), and `resize_canvas` (`app/src/web_renderer.cpp`)
sets the box to an integer multiple of the buffer (`[GFX-PRESENT] canvas resized
to 639x475 (css 639x475, x1)`), so a screenshot's inner size is that multiple of
the buffer and the tool undoes a 2x upscale by itself. Every pixel of the buffer
is written by the present blit, so a whole-canvas measurement no longer needs
`--inset`. A capture from a build whose box did not match its buffer needs the
buffer named: `--buffer 640x476` reconstructs it from the box by the inverse of
`floor((Y + 0.5) * buffer_h / box_h)`, which is the scale a browser applies to a
`<canvas>` whose CSS size differs from its drawing buffer.

| flag | meaning |
|---|---|
| `--target-size WxH` | the `.bin`'s size (default 320x240; it is not in the file) |
| `--canvas-size WxH` | the drawing buffer the screenshot shows, when it is not the target size or its 2x |
| `--buffer WxH` | the drawing buffer the element's CSS box scaled (undo a non-integer scale) |
| `--inset N` | drop N pixels from every side of both grids, e.g. when comparing against a target larger than the buffer |
| `--shift-search N` | the mean abs difference for every whole-pixel shift in `[-N, N]`, which separates an offset from a resample |
| `--diff-out PATH` | write `|difference| x 8` as a PNG |

Read the `--shift-search` minimum and the per-pixel histogram, not the single
mean: the publisher still's session-147 capture reads `meanAbs=8.26` at `(0,0)`
and `6.35` one row away, and the true model was neither - the drawing buffer was
being resampled into a larger CSS box, which `--buffer` undoes to
`[0.87,0.84,0.75]` and 99.6% exact (`docs/HANDOFF-2026-10-16-session148.md`).

### The game's own frames

The game drives its own double-buffered VI, so none of the probe knobs are
needed to see it - only the capture. This is the end-to-end check that the port
renders the game (it should show the title scene's ring of soldiers):

```sh
# title scene, captured straight off the presented swap chain
OGRE_TAP_MS=4000 OGRE_CAPTURE_PRESENT=/tmp/game OGRE_CAPTURE_AFTER=30 \
  OGRE_EXIT_AFTER_MS=25000 ./build-app/ogrebattle64
# -> /tmp/game.31.ppm ... : the twelve soldiers of the title screen
```

`docs/proofs/native-game-title.png` and `native-game-title-still.png` are captures
of that run. A healthy run submits the game's real display lists
(`data=0x801C1520` / `0x801C80A0` alternating, ~2.5/s) rather than only the boot
blanking list at `0x800C6500`.


## Reading a dump

**The image is stored in ROM order** (verified session 132): the four file bytes
at offset `a & 0x1FFFFFFF`, read **big-endian**, are the guest word, and the file
byte at that offset is the logical byte the game holds at guest `a`. So a Python
read is `int.from_bytes(data[a & 0x1FFFFFFF : +4], 'big')` for words and
`data[a & 0x1FFFFFFF]` for logical bytes.

The check that settles it: the part cache's own layout words. `D_8018FC88` must
read `0x80269640`-style (a KSEG0 heap pointer) and `D_80190F70` must be eight
bytes past it plus `0x8000`. An earlier reading used
`struct.unpack_from('<I', ...)` and `data[off ^ 3]`, which returns the
byte-reversed value (`0x40962680`) and transposes every multi-byte field; that
reading produced session 131's withdrawn "12x16 cell with a palette at `+0x60`".
`tools/rdram.py` and `tools/ogre_ram.py` read ROM order now.

`tools/rdram.py` does all of that for you (`word`/`half`/`byte`/`string`/
`hexdump`/`find`/`ptr`), and one mode answers the question mis-binding walls turn
on:

```sh
tools/rdram.py /tmp/rdram.bin banks        # which module is resident in each window
```

It compares the dump against every record in `app/src/bank_funcs.inc` (+ the
uncompiled segment-table records) and says which ROM offset is *actually* live at
each streamed RAM base. Streamed RAM holds different modules at different times
(`0x802395E0` is `bankRec14b` for the movie visit and `bankRec14c` for the steps
after it), so "the port called the wrong function" usually shows up here as
"the bytes at the faulting address are a different module's".

The black canvas a stalled boot produces is the game's idle trajectory, not a
renderer failure - but do not conclude that from a screen capture; see
"Capturing the native output".


## Offline and live diagnostics

Four offline tools answer the questions every session otherwise re-derives by
hand. None of them needs a CUDA/GPU/game run except where noted. The **live
console** below is the fifth, and the only one that queries a *running* game.

### A slow screen — a host stack sample, not the profiler (sessions 112, 115)

`OGRE_PROFILE=1`'s per-thread function is the **most recently entered** function:
`recomp_trace_entry` writes `last_func_vram[tid]` on every entry and
`recomp_trace_return` never restores it
(`tools/N64ModernRuntime/ultramodern/src/function_trace.cpp:262`). Read its `t4`
line as a lead, and take a host stack sample while the screen is slow:

```sh
debug/menu-probe.sh                    # PROBE_DIR/APP/ROM/EXTRA_ENV overridable
sample <pid> 4 -file /tmp/slow.txt     # or by hand, against a running window
```

`sample` names the recompiled function each game thread is in, so a chain through
`yield_self` says the frame period is a recompiler-injected poll-loop wait.
`debug/menu-probe.sh` runs the app with `OGRE_SCENE_LOG`, `OGRE_DL_TRACE`,
`OGRE_PROFILE` and `OGRE_COVER`, keeps `sample <pid> 1` running for the life of
the process, and binds the number keys to `snap` (RDRAM + presented frames),
`save`, `cover` and `dump`, so a slow second is captured whether or not anyone is
watching for it. `[renderer] display list N at t=<ms>ms entries=<n>` gives the
same window as a period series; `entries` is what the list cost in recompiled
function entries.

A candidate is a **work loop** whose backward branch the heuristic
(`is_yield_poll_loop`, `tools/N64Recomp/src/recompilation.cpp`) has mistaken for
a poll: it terminates on a counter or on data already present, and not on a value
another thread produces. The landed fixes are the branches in
`config/banks/config-bankN.toml`'s `yield_work_loop_branches`
(`0x801B3008`, `0x801DA2C0`, `0x801D0C08`, `0x8020A910`, `0x80204C48`; sessions
80, 90, 98, 112, 115).

### A repeated stutter — `tools/dlgaps.py` (session 116)

A stutter that repeats at a constant period is one piece of periodic work, and
not a slow screen. `tools/dlgaps.py` reads the `OGRE_DL_TRACE=1` series and
reports the gap distribution plus the phase of every spike, which is what names
the period:

```sh
OGRE_DL_TRACE=1 OGRE_EXIT_AFTER_MS=40000 ./build-app/ogrebattle64 assets/ogre64.z64 > /tmp/run.log 2>&1
tools/dlgaps.py /tmp/run.log                 # summary + phase histogram
tools/dlgaps.py /tmp/run.log --check         # exit 1 when the spikes are periodic
tools/dlgaps.py /tmp/run.log --period 3000   # test another period
```

It skips the first 3 s by default (`--after`), because the boot's module
streaming produces gaps that are not a stutter, and it treats a gap above
`--spike` x p50 as a spike. `--check` fails when 5 or more spikes put at least
60 % of themselves in one tenth of `--period`; that is the signature of the
runtime's periodic `[snap]` snapshot (session 116) and of a
`yield_work_loop_branches` misfire (sessions 80, 90, 98, 112, 115), and it is
what a self-driving run should assert before and after a fix. The tool is a
heuristic: a degraded run whose slow frames are spread across many phases
reports `not periodic` even when the work is still there, so read the p90 and
the spike count next to it.

### `make elf-rom-check` — is the linked code the ROM's code? (session 65)

`tools/elfcheck.py` compares every `CONTENTS` section of every linked ELF
(`build/bank*.elf`, `build/ogrebattle64.elf`) with the ROM at the same ROM offset,
and `--syms` (what the target passes) also asserts that every symbol whose *name*
ends in eight hex digits is defined at that address — free, because the project
names labels `D_ovlM_801A6FD8` / `func_ovlM_801A2A7C`.

```
$ make elf-rom-check
bankM.elf: 0 differing bytes of 553504
bankM.elf: 479 address-named symbols all at their named address
ogrebattle64.elf: 0 differing bytes of 41943040
ogrebattle64.elf: 4224 address-named symbols all at their named address
```

Run it whenever a scene draws the wrong *size*, the wrong *slice* or the wrong
*string* from a table — before blaming the renderer or the game's data. Session 65
found unit M's whole `.data` subsegment 8 bytes high this way: `mips-linux-gnu-as`
pads `.text` to 16 bytes, unit M's code/data boundary is only 8-byte aligned, so
the data subsegment moved up 8 and **every** `lui/%lo` data reference in the
recompiled module read 8 bytes too high — which put the map's sprite table one
entry late and made the party, the shadow, the cursor and the date panel all draw
their neighbours' sizes for four sessions. A misalignment is fixed in the unit's
config (`align`/`subalign`, or by ending the `asm` subsegment on the 16-byte
boundary as unit M's now does), never in the generated `.s` or the generated C.
`make bank-recomp` runs the check before recompiling, so a misaligned link fails
the build instead of producing a scene that looks wrong.

### The live console — query a running game (session 56)

The offline tools can only look at a dump, and a bounded run can only dump at its
exit; by then the buffer that mattered has usually been overwritten (session 56
lost an afternoon to a framebuffer readback that had to be caught mid-frame).
The console executes commands inside the running game, on the **main thread**,
where RDRAM is available and a multi-megabyte write cannot race the game thread.

**The console is off unless a run asks for it.** It is a development tool, and a
command can write guest RAM (`w`) or restore a checkpoint (`load`), so a stock run
does not poll any path and does not read the keyboard. Turn both triggers on with
`OGRE_LIVE_CONSOLE=1`. Naming a trigger's own variable also turns that trigger on
by itself: `OGRE_CONSOLE_FILE` (or `OGRE_CONSOLE_AT_MS`) for the file,
`OGRE_KEY_<n>` for the keys. `OGRE_LIVE_CONSOLE=0` is an explicit off. Recipes
written before session 117 write `/tmp/ogre-console.txt` with no variable set and
need `OGRE_LIVE_CONSOLE=1` added. `OGRE_CONSOLE_ON_CMD` below is unaffected: it
calls the console directly.

Two triggers, both landing in the same command set:

* **a watched command file** (default `/tmp/ogre-console.txt`, override with
  `OGRE_CONSOLE_FILE`): when the file exists its lines are executed and the file
  is **removed**, so an external tool can drive a live run:

  ```sh
  OGRE_LIVE_CONSOLE=1 OGRE_EXIT_AFTER_MS=600000 \
    ./build-app/ogrebattle64 assets/ogre64.z64 | tee /tmp/live.log
  # in another shell (or from an agent):
  printf 'c\nr 0x8018FDAC 8\nk 0x80243E00 8192\ndump /tmp/at-now.bin\n' > /tmp/ogre-console.txt
  ```

* **number keys `1`..`9`** run `OGRE_KEY_1`..`OGRE_KEY_9` (edge-triggered, one
  command per press), e.g.
  `OGRE_KEY_1='dump /tmp/here.bin' OGRE_KEY_2='c' ./build-app/ogrebattle64 …`.

Commands (all addresses are guest `0x80xxxxxx`; output goes to stdout prefixed
`[console]` and is flushed):

| command | what it does |
|---|---|
| `r <addr> [n]` | `n` words in the runtime's dump order (what `tools/rdram.py word` prints) |
| `rh` / `rb` / `rk` | halfwords / logical bytes (`addr ^ 3`) / **raw** host-order words |
| `d <addr> [len]` | hex + ASCII dump of a byte range |
| `f <value> [max]` | find a 32-bit word anywhere in RDRAM (guest + file offset) |
| `fb <hexbytes> [max]` | find a byte pattern |
| `s <addr> [len] [max]` | strings in a range |
| `k <addr> [len]` | fnv1a checksum of a range — the cheap before/after for A/B runs |
| `w <addr> <value>` | store a word (A/B experiments; it is a real write) |
| `c` | scene, pending scene, current descriptor + its record mask, step, next, spin |
| `cover` | the recompiled functions entered so far (needs `OGRE_COVER=1`), one per line — a mid-run coverage snapshot without ending the run; `tools/recompcov.py --log` reads the same lines |
| `dump [path]` | write the whole 8 MiB RDRAM image **at this instant**. A bare `dump` never overwrites: it writes `/tmp/ogre-rdram-NNNN.bin`, one new file per press, so the bound key can be hit as often as you like and every snapshot is kept |
| `snap [prefix] [ms]` | **the one-key report for "something looks wrong on screen"**: writes the whole 8 MiB RDRAM image **at this instant** to `<prefix>.bin` (bare: `/tmp/ogre-snap-NNNN.bin`) with the game threads parked so the image is one instant, and turns RT64's presented-frame capture on for `ms` (default 400) so `<prefix>.<present>.ppm` files land for the same screen. The PPM path is fixed at `/tmp/ogre-shot.<present>.ppm`; the toggle sets a flag the app owns and never frees the path the present thread holds, so `OGRE_CAPTURE_PRESENT` is read once at startup and a value you set wins over `snap` (see the block comment in `sdl_platform.cpp`). Add `OGRE_VI_TRACE=1` to the run and the same log names the framebuffer, which renders out of the dump with `tools/rdram.py <dump> image <addr> <w> <h> --fmt rgba16` |
| `save [path]` | write a **checkpoint** (whole RDRAM + the runtime's overlay state). A bare `save` writes `/tmp/ogre-checkpoint-NNNN.ckpt` and remembers it |
| `load [path]` | **restore** a checkpoint this build wrote — the machine rewinds to the instant of the save and the game re-runs from there. A bare `load` uses the most recent bare `save` |
| `press <buttons> [polls] [x] [y]` | **hold a synthetic pad press** for `polls` input polls and then release it, so an external tool can walk a menu interactively ("press right", look at the capture, "press a") instead of guessing a wall-clock tap schedule (session 68). `<buttons>` is the `+`-joined `OGRE_TAP_BUTTON` vocabulary (`start`, `a`, `up`, `left`, …), `polls` and the stick values are parsed as **hex** for the poll count and `atof` for `x`/`y`, so `press a 400` is 1024 polls and `press none 60 -1 0` is a full-left analog stick. **A short press is much shorter than it looks: the game polls input about once per VI retrace (measured, session 70: `min=1 max=2 mean=1.01` calls per retrace), so `polls` ≈ emulated frames — `press right 8` is invisible, `press right 2000` walks the map cursor across the world; budget a few hundred polls per cursor step** |
| `help` | the list |

`dump` is the one that fixes the "wrong moment" problem: run the game until the
screen is in the state you want, then drop the command file (or press the bound
key) and the image is written while that state is live. Pair it with
`tools/rdram.py <dump> image …` / `diff …` as usual.

`OGRE_CONSOLE_AT_MS=<n>` delays every watched-file read until `n` ms of wall
clock have elapsed, so a scripted run can leave the command file in place at
launch instead of racing it from a background writer.

**Write the watched file atomically** (`printf … > f.tmp && mv f.tmp f`). The app
polls the path, opens, reads and **removes** it; a plain `> f` truncates before
the write, so the reader can catch an empty file, delete it and the bytes land in
an unlinked inode — the command silently never runs (session 68 lost two rounds
to this).

**`OGRE_CONSOLE_ON_SCENE` / `OGRE_CONSOLE_ON_STEP` / `OGRE_CONSOLE_ON_CMD`** run
one console command on the first frame a chosen scene (and optionally that exact
sequence step) is active — the deterministic alternative to timing a command
against wall-clock taps:

```sh
OGRE_CONSOLE_ON_SCENE=0x0D OGRE_CONSOLE_ON_STEP=974 \
  OGRE_CONSOLE_ON_CMD='save /tmp/ck.ckpt' ./build-app/ogrebattle64 assets/ogre64.z64
# [scene] console trigger: scene 0x000D step 974 -> save /tmp/ck.ckpt
```

`OGRE_CONSOLE_ON_SCENE` takes a name from the scene table (`new-game`, `tutorial`,
`title`, …) or a hex id; `OGRE_CONSOLE_ON_STEP` is the value of the sequence step
word `D_8018F1C0` (`docs/scenes.md` lists the opening's steps). It fires once per
process. This exists because every tap route in this project is wall-clock while
the game's own progress is not: a schedule tuned for a 2 s title lands in the
attract loop when the title takes 9 s, and the trigger removes that failure mode
(session 58).

### Checkpoints — `save` / `load` (session 58)

A checkpoint is a **full machine rewind**, so a long scripted path only has to be
played once: reach the scene you are working on, `save`, then `load` it instead
of replaying the New Game opening every run (the opening is ~45 s at 4x before
the first form and ~60 s to the closing movie).

```sh
# leave `c\nsave /tmp/ck.ckpt\nc\n` in the watched file before launch:
printf 'c\nsave /tmp/ck.ckpt\nc\n' > /tmp/ogre-console.txt
OGRE_LIVE_CONSOLE=1 OGRE_SCENE=title OGRE_SPEED=4 OGRE_TAP_MS=1500 \
  OGRE_TAP_BUTTON="start,a,start,a,start,a,a,a,a,a,a,a,a,a,a,a,a,a,a,a,a" \
  OGRE_CONSOLE_AT_MS=30000 OGRE_EXIT_AFTER_MS=600000 \
  ./build-app/ogrebattle64 assets/ogre64.z64 | tee /tmp/live.log
# later, from another shell:
printf 'load /tmp/ck.ckpt\nc\n' > /tmp/ogre-console.txt
```

The file is `[8-byte magic][u32 version][u32 rdram_size][u32 host_size][u32
flags][u64 fnv1a][overlay-state blob][whole RDRAM image]` (8 MiB + a few KiB).
`load` verifies magic/version/sizes/checksum and refuses a file from another
build; a bare `dump` is still the plain image `tools/rdram.py` reads.

Why it is not just "write RDRAM to a file":

* **The function map is host state.** Which recompiled body runs at each RAM
  address is the runtime's `func_map`, not RDRAM. Restoring RDRAM alone would
  rewind the game's data but leave the map on a later bank, so the restored
  scene would run the wrong module's bodies at those addresses (the
  session-45/55 mis-binding class). The blob carries the loaded section and
  function-bank records and rebuilds the map from them
  (`recomp::overlays::get_overlay_state_blob` / `restore_overlay_state_blob`).
* **The game runs on its own host threads**, so reading or writing 8 MiB from
  the console's main thread raced the game thread that was mid-frame. Session
  58's first attempts produced **torn images**: the visible symptoms were a
  checkpoint whose own checksum did not match its bytes and whose first `0x300`
  bytes were zeros while the game kept submitting RSP tasks and building frames
  during the write. `save`/`load` now wrap the file I/O in
  `ultramodern::checkpoint_pause_begin()` / `checkpoint_pause_end()`, which
  parks every thread executing recompiled code at a function-entry boundary
  (`recomp_trace_entry`, the hook the recompiler emits at every function start)
  for the duration, then releases it. The console reports how many threads
  parked.

Verified (session 58): a checkpoint's stored checksum matches its own bytes; a
`load` 20 s later puts scene/step back to the saved values and the game
**continues from there** (a checkpoint taken at the personality questions
replays forward into scene `0x16`, the closing movie); a save/load pair in the
*same* run reproduces the rewind.

Verified again, and bounded, at the map (session 65): a `save` + `load` pair in
the **same run**, taken on the live map (scene `0x05`, a busy screen with every
N64 thread active), restores and continues with no crash. Loading the *same
bytes* written by an **earlier process** (the developer's run, same binary)
crashes deterministically and immediately in `do_send` (`SIGSEGV` at
`do_send + 0x54C`, on an N64 thread, with a garbage host address) even though the
load reports success and `c` shows the restored scene. Reason: the image holds
**host pointers** — `OSThread::context` is "an actual pointer regardless of
platform" and is written into guest RDRAM, one per N64 thread (~10 in a map
image, values in the `0x00007F…` range in the file). Same process ⇒ still valid;
another process ⇒ a stale address the scheduler dereferences. So a checkpoint
is **not transferable between runs** yet — a session cannot hand one to the next
one, and a `load` recipe must `save` and `load` in the same run. Making it
transferable means rebuilding the runtime's host state from the restored guest
state after the rewind (rebind a per-thread context registry, and reset the
scheduler/blocked-thread host state), not just the RDRAM image.

Limits: valid only in the process that wrote it (function pointers are
process-local) and for the same binary — the file carries an FNV-1a hash of the
running executable (`version 2`), so a **rebuild invalidates every checkpoint**
and `load` says so. The app's own knobs (`OGRE_TAP_BUTTON` position,
`OGRE_SCENE`, `OGRE_STEP`) are not part of the snapshot, and RT64's own render
state is not rewound (the next frame redraws from the restored RDRAM).
**Where** you save matters: a checkpoint taken while a *stable step* is live
resumes and replays (verified at the cathedral and at the personality
questions), but one taken at a scene/step **transition** (e.g. during the brief
`0x02` loader visit, when the engine has already reset the step word to 0)
restores into the "no step" movie-mode branch and the sequence bounces between
`0x00` and `0x0D` instead of continuing — so save *inside* the step you want to
replay, and check `c` reports the step you expect before `save` (session 58).


### `tools/runlog.py <run.log>` — one screen per run

```sh
OGRE_SPEED=4 OGRE_TAP_MS=1500 OGRE_TAP_NOT_SCENE=new-game,0x0D OGRE_SCENE_LOG=1 \
  OGRE_EXIT_AFTER_MS=45000 ./build-null/ogrebattle64 > /tmp/run.log 2>&1
tools/runlog.py /tmp/run.log              # scene timeline, RSP tasks, bank loads, problems
tools/runlog.py /tmp/run.log --check      # exit 1 on crash / stub call / unknown module
tools/runlog.py /tmp/run.log --json       # machine-readable
```

The **non-gfx RSP task table** is the part that matters: graphics tasks go to
RT64 regardless, but a non-gfx task served by `stub microcode` is work the port
silently drops. Session 46's four `M_NJPEGTASK` background-decode tasks were
invisible inside 23k lines of gfx chatter and this prints them with their ucode,
data and `data_ptr` on one screen. `--check` is the assertion a future
`make smoke` should use.

### Audio capture — `OGRE_AUDIO_CAPTURE` and `tools/audiocheck.py` (session 229)

The game's audio can be recorded and measured without an output device:

```sh
OGRE_NO_AUDIO=1 OGRE_SCENE=title OGRE_EXIT_AFTER_MS=30000 \
OGRE_AUDIO_CAPTURE=/tmp/title.wav OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1 \
  ./build-null/ogrebattle64 assets/ogre64.z64
python3 tools/audiocheck.py /tmp/title.wav --check --expect-sound 04 --rate-tolerance 0.02
```

`app/src/audio_capture.cpp` writes each AI buffer from `queue_audio_samples`
(`app/src/sdl_platform.cpp`) before the device check and before the gain, and
one index line per buffer with the wall-clock time and the active scene.

Channel order: the AI reads 32-bit words with the left sample in the upper
halfword, and RDRAM holds those words in host order, so the first `int16` of
each pair in host memory is the right sample. The capture swaps each pair.
Zelda64Recomp, on the same runtime, swaps the same way in its `queue_samples`.

`tools/audiocheck.py` (standard library only) reports the length, the
production rate (audio seconds over wall seconds), the longest gap between
buffers, clipping runs, clicks at buffer boundaries, silence, how much of the
signal is stereo, and RMS/peak/silence per scene. `--check` applies limits
(`--expect-sound`, `--expect-silence`, `--rate-tolerance`, `--max-gap-ms`,
`--max-clicks`, `--max-clip-runs`) and exits 1 on a failure, 2 on an unreadable
file. `tests/unit/test_audiocheck.py` covers it with synthetic captures.

The production rate is meaningful only with `OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1`
or a real device. Without either, the runtime reports an empty AI queue
(`get_frames_remaining` returns 0), `osAiGetStatus` never reads busy, and the
game produces about 3.5% more audio than real time.

### `tools/rdram.py ... image` — is the buffer blank or an image?

```sh
tools/rdram.py /tmp/rdram.bin image 0x80243E28 --width 320 -o /tmp/bg.png
tools/rdram.py /tmp/rdram.bin image 0x80243E28 --fmt ia8 --width 320
tools/rdram.py /tmp/rdram.bin image 0x800D0000 --offset 0x18 --scale 3
```

Renders a region as an N64 texture (`rgba16`, `rgba32`, `ia16`, `ia8`, `ia4`,
`i8`, `i4`, `ci8` + `--palette`) to an RGBA PNG (zlib only, no Pillow) and
prints a luminance summary with a **`(near-)uniform` note** — the difference
between "nobody drew this" and "an asset failed to decode".

### `OGRE_NJREAD_LOG=1` — which framebuffer the njpeg readback copies

```sh
OGRE_NJREAD_LOG=1 OGRE_SCENE=title OGRE_SPEED=4 OGRE_TAP_MS=1000 \
  OGRE_TAP_BUTTON="start,a,start,a,start,a,start,a,start,a,a,a,a" \
  OGRE_SCENE_LOG=1 OGRE_EXIT_AFTER_MS=25000 ./build-app/ogrebattle64 assets/ogre64.z64 \
  > /dev/null 2> /tmp/njread.log
grep njread /tmp/njread.log
```

One `[njread]` line per stage-3 pass. Each New Game njpeg assembly runs four
passes — the four tiles of the backdrop's 2x2 grid, `width x height` 240x320
(top-left, destination `0x801AAE90`), 240x176 (`0x801D06B0`, bottom-left),
144x320 (`0x801E50D0`, top-right), 144x176 (`0x801FB8F0`, bottom-right) — each
with its own YUV draw. The four correct sources are the deterministic frames
`573FF47B8A5A3279`, `48892A76C362A4BA`, `3F79B6732153B2FD`, `38BCBEBE5B555C3C`
in that order, so an off-by-one read shows as a frame mismatch. **Pass 0 (the
top-left tile) is where a stale selection shows**: the scratch word still names
the previous step's target while `gameSrc` is the current one. See
`docs/HANDOFF-2026-09-16-session57.md` §1.

To check the *result* rather than the selection — the assembled backdrop the game
blits — drive the live console from game state, not wall time (the 8 MiB dumps
shift the tap schedule, so a fixed-time schedule does not reproduce):

```sh
# poll `c` and dump only while the dispatcher is on a chosen scene+step
OGRE_LIVE_CONSOLE=1 OGRE_EXIT_AFTER_MS=600000 ./build-app/ogrebattle64 assets/ogre64.z64
printf 'c\n' > /tmp/ogre-console.txt            # read state...
printf 'dump /tmp/at-cathedral.bin\n' > /tmp/ogre-console.txt   # ...then dump
tools/rdram.py /tmp/at-cathedral.bin image 0x80243E28 --width 320 -o /tmp/dst.png
```

With the console reading `desc=0x8018FC3C` and `step=0x021D8002` (the cathedral
step after the name form), `0x80243E28` is the backdrop: the fix shows the
cathedral, the old scratch-first rule showed the name-entry form — that is the
intermittent artifact (`docs/proofs/native-newgame-backdrop-old-rule.png` vs
`-backdrop-fixed.png`).

### `tools/rdram.py diff A.bin B.bin` — what did a run change, by module?

```sh
tools/rdram.py diff /tmp/stub.bin /tmp/with-fix.bin --min-run 16 --limit 20
```

Clusters changed bytes into runs, merges runs within `--gap`, and prints the
running total **grouped by owning record/overlay** (from `tools/n64map.py`),
flagging RAM that several records share. This replaces "add a probe to `rsp.cpp`
that dumps a region before and after a call".

### `tools/guestmap.py <addr>` — which module is this?

```sh
tools/guestmap.py 0x801B7EBC 0x802395E0 0x2F180    # vram or rom, auto-detected
tools/guestmap.py 0x801B7EBC --context 4           # +-symbols
tools/guestmap.py --list                           # the whole segment/record table
```

Prints the ROM offset (`vram - 0x80070C60 + 0x1060` and back), the owning
segment/record and unit, whether the address is a **function entry in the ELF
that owns that layout**, and — the mis-binding warning — the other records that
map the same RAM. Example: `0x801B7EBC` is `func_801B7B9C + 0x320` (not an
entry) in `ogrebattle64.elf`, but `func_ovlC_801B7EBC` (an entry) in `bankC.elf`
and `func_ovlG_801B7EBC` in `bankG.elf`; which one is live is decided by the
game's DMA.

### `tools/scenemap.py` — the scene registry, the transitions, the script (session 64)

```sh
tools/scenemap.py                 # all three tables (~3 s, ROM-only, no run)
tools/scenemap.py scenes          # 25 scene types -> accessor -> descriptor words
tools/scenemap.py transitions     # every writer of the pending-scene word
tools/scenemap.py steps           # the scripted step table summary
tools/scenemap.py scenes --dump /tmp/map3.bin   # read descriptors from a live image
```

Answers *"do we have to link the scenes by hand?"* with numbers, and replaces
hunting a scene's address one at a time. Three layers, only the first two code:

1. **The registry** — `func_80075BC0` writes **25** accessor pointers into
   `D_800AF028[0..24]`; each accessor is a 1-3 instruction stub returning a
   descriptor, and the descriptor table is **static ROM data** (`streamedB`).
   `scenes` prints `id → accessor → descriptor → enter/update/hook/leave/mask`
   (20 resolve statically; ids 2, 3, 6, 8, 23 branch and say
   `(indirect accessor)`). It reproduces every address earlier sessions found by
   hand — id 5 → `0x8018FD70` (map), id 7 → `0x8018FDAC` (form), id 13 →
   `0x8018FC3C` (the `0x0D` movie/dialogue engine).
2. **The transitions** — every store into `D_800C4C26` in the game is
   **39 sites in 30 functions**; 21 carry a statically-known value, the rest are
   script-driven. That is the whole scene-to-scene *code*, so there is no graph
   to author.
3. **The content** — the scripted step table (asset `0x19A8804`, ROM
   `0x1F3CA54`) holds **1693** per-step asset ids (1499 distinct), so the 200+
   dialogues are *entries in one table* driven by the same few scene types, not
   200 scene links.

Pair it with `tools/guestmap.py <descriptor>` for the ROM offset and owning
segment of a descriptor, and `tools/runlog.py` for which scenes a run actually
entered.

### `tools/arenamap.py` — every streamed arena, and whether we have it (session 73)

```sh
tools/arenamap.py                      # every arena, every bank (~10 s, offline)
tools/arenamap.py --missing            # banks no unit links
tools/arenamap.py --arena 0x80214FA0   # one RAM window
tools/arenamap.py --verify             # every unit vs the loader that DMA's it
tools/arenamap.py --coverage           # the ROM the scanned ELFs disassemble
tools/arenamap.py --entries            # cross-record entry candidates
tools/arenamap.py --md                 # markdown table (docs/scenes.md)
```

Answers *"what is this bank's size, and is it compiled?"* without a run, from the
loader's own instructions. Every bank DMA is

```
lui/addiu x3  ->  jal func_8009DA50  ->  subu a2,a2,a0   (the size)
func_800900C0(ram_base, code_size)   icache   (the brackets)
func_80090010(code_end, data_size)   dcache
func_80093380(data_end, bss_size)    bss
```

so the block yields ROM start, RAM base, size and the code/data boundary. **The
size is the loader's `subu`, never the chunk count**; the tool reads the `subu`'s
own operands because the assembler sometimes hoists it above the `jal`, and it
evaluates each block in ascending address order because `addiu a1,a1,%lo` must run
*after* the `lui` that gives it its base.

`--verify` cross-checks every compiled record against the loader that DMA's it.
A **split** difference is not automatically a bug: `mips-linux-gnu-as` pads
`.text` to 16 bytes, so a record whose data starts on an 8-byte boundary links its
data subsegment up to 8 bytes high (session 65's unit M), and several units'
linker scripts declare their record as one subsegment; `make elf-rom-check` is
what proves the bytes. `--coverage` is the negative check that matters: a loader
can only be found in code some ELF disassembles, so it lists the uncovered ROM
gaps and any `jal 0x8009DA50` inside them.

Current answer: **27 bank loads across 5 arena RAM windows, 26 compiled**, the one
gap being a `0xE80` scene-`0x14` setup fragment whose RAM another unit's record
already owns (see `docs/scenes.md`).

### `tools/stubmap.py` — which dispatches can find nothing, and who points at them

```sh
tools/stubmap.py report                 # every statically dispatched target, ranked
tools/stubmap.py report --verbose       # also list inert gaps and resolved targets
tools/stubmap.py report --json          # machine-readable, for triage scripts
tools/stubmap.py report --strict        # exit 1 on a definite/unresolvable/likely gap
tools/stubmap.py target 0x80219594      # one address: owners, bodies, callers, scenes
tools/stubmap.py log /tmp/run.log       # attribute a run's stub hits
tools/stubmap.py pointers               # data words pointing at risky targets (jalr)
```

`arenamap.py` answers *"is this bank compiled?"*; this answers the next question,
*"does the function map have the address a call dispatches to?"* — the half of the
whack-a-mole that a run only shows you one hit at a time as
`[overlays] streamed function stub called @ 0xADDR (not yet loaded)`.

It reads the runtime's own registration tables, not the generated C: the bank
side from `app/src/bank_funcs.inc` (what `on_streamed_dma` registers), the base
side from `RecompiledFuncs/recomp_overlays.inl`'s section table (what
`load_overlays(0x1000, entrypoint, 0x3E1B0)` installs — the only place a
*reimplemented* function such as `osSetIntMask_recomp` appears, because it has no
generated body). Call sites come from the generated C's `jal` comments, so each
finding names the caller, its unit and the file:line.

The buckets are ordered by how much is actually known, and the tool refuses to
claim more:

* **DEFINITE** — either **no module registers the address at all**, or the bank
  the caller executes from has no entry at the target while the target is inside
  that bank's own DMA'd code. The first is the strongest form: `func_map` is
  only ever filled from the registration tables, so if nothing in the model
  lists the address, *no run state* can resolve the lookup — this is the
  session-82 shape (a bank the port has no record for is resident, and the call
  lands where a compiled module's layout has no function). Replayed against the
  pre-session-82 tree, the tool marks both of that bug's call targets
  (`0x801D1508`, `0x801D0AAC`) DEFINITE.
* **MISSING FUNCTION** — a bank that can be resident lacks the entry, but its own
  ROM bytes there open like a function prologue. That is either a function the
  split missed (an indirect-only entry, which a disassembler cannot find) or a
  bank the port has no record for. **The shortest list to act on.**
* **UNRESOLVABLE** — no compiled module's *code* covers the address at all.
* **BANK SELECTION** — the missing bank's bytes there are a body interior: the
  caller disposed of another bank's address. Which bank of an arena the game
  streams is scene data, so a run confirms these.
* **INERT** — the missing bank's segment-table record is never loaded by a scene
  that also loads the caller's record, so it cannot be resident when the call
  runs (the scene-descriptor record-mask model from `cross_bank.py check`).
* **RSP IMEM** — `0x84000000..`: recompiled microcode text the CPU never runs;
  `get_function` accepts the window, so it would log as a stub.

Current answer (session 83): **985 static dispatch targets, 0 definite, 0
unresolvable, 129 missing-function candidates, 152 bank-selection candidates, 369
inert, 332 resolvable** — i.e. every static `jal` target is registered by *some*
compiled module, so the remaining whack-a-mole is `jalr` (288 indirect sites,
which no static pass can name), a bank the port has no record for, or a load that
missed `on_streamed_dma`. `log` mode covers all three.

**`log` mode is the arbiter for a real hit.** The runtime already prints the live
first words at a stub address (`[overlays] @0xADDR: …`); the tool matches them
against every candidate module's ROM image, so it names the module that was
*actually resident*, and then — using the run's own `loading overlay record`
lines — says which of the two bugs it is:

* the resident module **does** register the address → the bank was up but its load
  never matched `kBankRecords` (`UNKNOWN module`), or it was registered and then
  evicted by a later overlapping load (the tool says which, from the log);
* it **does not** → the caller dispatched an address that does not exist in that
  bank's layout, and the tool names the body it landed in.

Worked example (the session-73 settings-menu stub, `ogre-s73-r5.log`):

```
0x80226B7C  1 hit(s)  status: partial
    live words: 27BDFFE824020029AFBF0014AFB00010
    RESIDENT: bankRec16b (unit AG, record 16) rom=0x279FF0 ram=0x802258B0 -- bytes
      match its ROM image, it registers this address
      the run has NO `loading overlay record` line for it: the DMA never matched
      kBankRecords, so its load bypassed on_streamed_dma
    dispatched from func_80178130(0x80178130)  RecompiledFuncs/funcs_11.c:8321
```

The log's own `UNCOMPILED streamed record 16` line says the port had no record
for it that day; unit AG is that record, and the byte match proves it was the
resident module. **A stub whose bytes match nothing compiled is a bank the port
still has no record for** — the tool then searches the ROM for those bytes and
names the record they belong to, which is the unit to add. The same day's
`enc2.log` (session 82's pre-fix neutral encounter) reads the mirror image: 18
records registered, none of them `bankRec10s`'s `0x23A370 → 0x801D0860`, and the
stub at `0x801D1508` matches that record's own bytes.

### `tools/recompcov.py` — how complete is the recompilation? (session 83)

```sh
tools/recompcov.py                       # the offline measurement (~20 s)
tools/recompcov.py --no-scan             # fast: modules + dispatch only
tools/recompcov.py --log /tmp/run.log    # + what a run executed (OGRE_COVER=1)
tools/recompcov.py --json
```

There is no single "recomp %", because the question has four answers with
different certainty. This tool reports all four and says which is which:

| measure | value today | how |
|---|---|---|
| **code bytes** | **99.05%** — `0x2B11D0` of the code span `0x001000..0x2B8B70` | the ELFs' `CODE` `CONTENTS` sections vs the ROM; the one `0x6990`-byte gap (`0x0DDF80..0x0E4910`) classifies as data |
| **modules** | **28/28** loader-pattern arenas have a unit; 44 bank records across 34 units + 10 base sections | `tools/arenamap.py`'s scan + `app/src/bank_funcs.inc` |
| **dispatch** | **985 static targets, 0 unresolvable**; 288 `jalr` sites unmeasurable statically | `tools/stubmap.py`'s model |
| **execution** | per run, from `OGRE_COVER=1` | the runtime prints every recompiled function it entered; the tool joins that with the registered set |

`OGRE_COVER=1` is the one piece that needs the game. The runtime already kept a
per-function entry counter for `OGRE_PROFILE`'s hot list, but only ever printed
the per-second top 8; the counters' *keys* are never cleared, so their occupied
slots are exactly the set of functions the run entered. `OGRE_COVER=<path>` dumps
that set at exit — or when the window is closed, or on demand from the live
console's `cover` — without starting the sampling thread.

**The measurement is a session played by hand**, not a scripted run:

```sh
OGRE_COVER=/tmp/cover.txt ./build-app/ogrebattle64 assets/ogre64.z64
# … play as long as you like, then close the window …
tools/recompcov.py --log /tmp/cover.txt
```

Scripting it is a trap this session hit twice: taps drive the game to one screen
and then stop, so the window sits idle, and `OGRE_EXIT_AFTER_MS` then kills a
human's play mid-session. What it answers is *which parts of the port this route
executed* — and the modules at 0% are the untested surface, which no offline
measure can see.

### Adding a streamed bank unit (the session-67 recipe)

When a scene reaches RAM the port has no code for, the run says so — take it in
this order, because each step is cheaper than the next and the later ones
mislead if the earlier one is skipped.

1. **The port names the missing module by itself.**
   `[bank] UNKNOWN module rom=0x… ram=0x…` (a *segment-table* record the port
   has no unit for) or `[overlays] streamed function stub called @ 0x…` (a
   `LOOKUP_FUNC` onto an address nothing registered). Run it, read the address,
   and only then look for the DMA.
2. **Add the unit.** `config/banks/config-bank<U>.yaml` (splat: `type: code`, `start`/`vram`,
   `[start, asm]` + `[<code end>, data]`, `symbol_name_format: "ovl<U>_$VRAM"`)
   and `config/banks/config-bank<U>.toml` (N64Recomp), then `BANK_UNITS += <U>` in the
   `Makefile`. A **bank's size is its DMA size**, and the code/data boundary is
   its last `jr ra` **rounded up to a 16-byte boundary** — otherwise the
   assembler pads `.text` and `make bank-recomp`'s ELF check fails loudly (the
   session-65 trap; that is exactly what it is for).
3. **Give records their BSS.** If the segment table's `ram_end` word is past
   `ram start + rom size`, add the record to `RAM_END` in
   `tools/gen_bank_funcs.py`; the runtime then zeroes it on load as the game's
   loader does.
4. **Declare cross-record function entries.** `config/symbols/symbol_addrs-bank<U>.txt`
   (`name = 0xADDR; // type:func`, wired with `symbol_addrs_path` in the splat
   config) for every address the game *calls* that the target record never `jal`s
   from inside itself. Each record is disassembled as its own segment, so such an
   address is emitted as a label inside the preceding body, N64Recomp has no
   entry there, and `LOOKUP_FUNC` becomes the **no-op** streamed stub
   (`get_function` has no interior fallback). Derive the list mechanically —
   every `LOOKUP_FUNC(0x…)` in `Bank<U>Funcs/` whose target is inside the unit's
   own RAM ranges and is not already a `recomp_trace_entry`. Do **not** try a
   subsegment split at the same address: the assembler's 16-byte `.text` padding
   breaks the ELF-vs-ROM identity.
5. **Watch for a bank the trace cannot see.** `OGRE_DMA_TRACE=1
   OGRE_DMA_TRACE_FULL=1` names the transfers, but its own overhead changes which
   path the run takes — in session 67 it showed one arena bank and the clean runs
   loaded a different one. A one-line probe in `recomp::do_rom_read` (log reads
   whose destination is the arena, or whose source is the ROM region) is
   lighter and found the second bank immediately.
6. **Fix the binding, not the symptom.** If a call runs the wrong bank's body,
   the unit that *contains* the target record is the problem: move the target
   record to a unit that does not call it, so the caller compiles as
   `LOOKUP_FUNC`. `make cross-bank-check` is the audit, and
   `tools/cross_bank_known_hazards.txt` is the explicit allowlist of accepted
   pre-existing hazards (a *new* one still fails `make bank-recomp`).

### `tools/watch.sh <guest-addr>` — who writes this address?

```sh
OGRE_SPEED=4 OGRE_TAP_MS=1500 OGRE_TAP_NOT_SCENE=new-game,0x0D \
  tools/watch.sh 0x80243E28 --after func_80178920 --ignore 1 --hits 3
```

Arms an lldb watchpoint on `rdram + (guest - 0x80000000)` after a given guest
symbol (skip its first `--ignore` hits to pick a later visit), and prints a
backtrace per write.

`--value <n>` makes it conditional: it keeps running until the watched word
holds `<n>`, which is how a *specific* write is caught on an address that is
written many times with different values (session 48 used
`tools/watch.sh 0x800C4BB8 --value 0x80000400 --hits 2 --size 4` to catch the VI
manager writing a placeholder into the display word, with the caller chain
`func_8007307C ← func_80089540`).

The app, the recompiled code and `librecomp`/`ultramodern` are built with
`-fno-omit-frame-pointer` (RT64 is not), because the runtime's shadow *guest*
call chain is empty when a fault happens inside runtime code reached through a
bridge. With frame pointers a breakpoint in the runtime unwinds across the
bridge to the guest caller:

```
frame #0  do_recv            frame #2  osRecvMesg_recomp
frame #1  osRecvMesg         frame #3  func_80088F08 + 717   <- the guest caller
```

(`bt` at a *signal* stop can still print only the faulting frame — if the crash
is a `SIGFPE`/`SIGBUS` inside the runtime, break on that function instead:
`lldb -b -o "breakpoint set -n do_recv" -o run -o "bt 14" -- ./build-null/ogrebattle64`.)


## Browser diagnostics

`debug/probes/atmark.cjs` waits for a regular expression in the page log and
captures a canvas series around it, which is how a scene that lasts about a
second is photographed (`--wait 'GFX-S2D'`, for example).

The per-frame work that hangs off the native `update_gfx` callback runs in the
browser from `ogre_gfx_flush()` (`app/src/web_renderer.cpp`), which the page
calls every animation frame: `ogre::poll_scene()` (`OGRE_SCENE` forcing,
`OGRE_SCENE_LOG`, `OGRE_SCENE_TRACE`) and `ogre::ram_key_tick()`
(`OGRE_RAM_KEY_AT_MS`). Until session 142 the browser build had no such call, so
those knobs read as no-ops there.

A guest-RDRAM image is therefore available in the browser as well, and only the
transfer out of the wasm filesystem is new: `ram_key_tick` writes
`<OGRE_RAM_KEY_OUT>/ram-<n>-full.bin` (`OGRE_RAM_KEY_FULL=1`) into the page's own
filesystem, and `debug/probes/rdram.cjs` reads it back through `Module.FS` and
writes it next to the page log, ready for `tools/rdram.py`:

```sh
node debug/probes/rdram.cjs --secs 120 --out /tmp/browser \
  --query 'OGRE_RAM_KEY_AT_MS=52000&OGRE_RAM_KEY_FULL=1&OGRE_RAM_KEY_OUT=/tmp&OGRE_SCENE_LOG=1'
python3 tools/rdram.py /tmp/browser-rdram.bin word 0x802507F8
```

`OGRE_RAM_KEY_AT_MS` takes one dump per run, so a dump has to bracket the
fault: a trap ends the wasm instance and nothing can be read from it afterwards.

The browser renderer's own diagnostics are milestone lines in the page log plus
one counter block in `#gfxstats`. The framebuffer-as-texture check
(`app/src/web_renderer.cpp`, `fb_written_`/`note_fb_texture`) prints
`[GFX-FBTEX]` when a texture load reads bytes a recorded draw wrote into a
colour image that has not been written back to RDRAM yet, and counts them as
`fbtex: hits=N`; `debug/probes/fbtex.cjs` sweeps for it, and
`testdraw.cjs --flags 32 --expect-fbtex` is its positive control (debug flag bit
5, `ogre_gfx_debug_flags(32)`, renders into a colour image and loads a tile back
out of the same address). The check tests the drawn rows and the drawn columns;
debug flag bit 6 (64) adds two negative controls, a load from the same image in
the drawn rows and outside the drawn columns and a load from a second image in a
row its fill never drew, so `testdraw.cjs --flags 96 --expect-hits 1` fails if
either axis stops being tested or the row inversion is off by one. See
[web-probes.md](web-probes.md) -> "The framebuffer-as-texture check".

`[GFX-FBWRITE-STALE]` reports a framebuffer writeback the renderer skipped
because RDRAM changed since the bytes the GPU copy was made from; the log names
the image, its size and both XXH3-64 values. It is the writeback-side
application of the same `checkRAM` rule as `[GFX-FBTEX-STALE]`, and it is what
keeps a stale screen image from overwriting heap data the game has since
reallocated (session 202).

Two web-only exports read the live guest state after the page has stopped
drawing. They are exported from `app/src/main_web.cpp` and listed in
`app/CMakeLists.txt`:

```js
// guest address -> RDRAM base + (addr & 0x1FFFFFFF); guest words are
// little-endian at that offset and logical bytes are at (offset ^ 3).
const base = Module._ogre_guest_rdram(0) >>> 0;
const state = new DataView(Module.HEAPU8.buffer).getUint32(base + 0x19A680, true);
// call chains (needs OGRE_TRACE_HOOKS=1 at boot), the running queue and the
// scheduler ring:
Module._ogre_debug_threads();
```

The reader is what named the scene-0x02 njpeg buffers in session 202; the thread
dump is the web counterpart of the native `snap` command for a wedged game.

