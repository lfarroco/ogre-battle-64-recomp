# Environment knobs and runtime flags

Every `OGRE_*` environment variable the native and browser builds read, including scripted-run schedules, mouse-cursor controls, renderer switches, and scene forcing.

Companion guides:

- [Building and running the PC port app](app-build.md) — prerequisites, build variants, saves, controls, overlay, mods, and troubleshooting.
- [Diagnostics toolkit](diagnostics.md) — frame captures, RDRAM dumps, the live console, checkpoints, watchpoints, and offline tools.

## Scripted runs and environment variables

Environment variables make a run self-driving and bounded, for measurements and
captures without a human at the keyboard (see `docs/DECISIONS.md`, sessions 25,
26 and 27). All default to off.

| Variable | Effect |
|---|---|
| `OGRE_TAP_MS=<n>` | controller 0 presses Start for 150 ms out of every `n` ms (the native equivalent of the web probes' Enter tap) |
| `OGRE_TAP_SCENE=<list>` | press `OGRE_TAP_MS`/`OGRE_TAP_BUTTON` only while the dispatcher's scene (`D_800E810E`) is in the list — names from `kScenes` (`title`, `new-game`, …) or hex, `,`/`+`-separated. Scopes a scripted tap to **game state instead of wall time**, so `OGRE_SPEED` and capture readback no longer break the schedule |
| `OGRE_TAP_NOT_SCENE=<list>` | the complement of the above. `OGRE_TAP_MS=1500 OGRE_TAP_NOT_SCENE=new-game` presses Start through the title and goes silent the moment New Game is confirmed — no `OGRE_TAP_MAX` tuning |
| `OGRE_TAP_BUTTON=<list>` | which pad buttons the synthetic taps press, one slot per tap (`start`, `a`, `b`, `down`, …; `none` skips a tap). **The last slot sticks** once the list is exhausted (`slot = tap < count ? tap : count - 1`, `app/src/sdl_platform.cpp`), so `"start,start,none"` presses Start twice and then stops tapping while the run continues; `OGRE_TAP_MAX=<n>` stops after n presses. The browser build implements the same rule in `app/web/web.js` (session 151; it used to cycle the list forever). **The list shape matters, and so does the form (developer, session 64): a tap that lands while the cursor is in a text field opens a *tooltip*, and the tooltip blocks the sequence from advancing.** The name-entry form (scene `0x07`) is where this bites. The recorded working shape is **a few `start,a` pairs then a long run of plain `a`** — e.g. `"start,a,start,a,start,a,a,a,a,a,a,a,a,a,a,a,a,a,a,a,a"` (see the checkpoint and `OGRE_NJREAD_LOG` recipes in [diagnostics.md](diagnostics.md)). An *endless* `start,a` alternation stalls there forever: a scripted run that shows no crash, no stub call, and a final scene of `0x07` is almost always this. If a schedule keeps stalling, drive the run by hand and take a checkpoint instead |
| `OGRE_TAP_SCENE_BUTTON=<scene>:<button>[:<count>],…` | the **scene-keyed** sibling of `OGRE_TAP_BUTTON` (session 68). `OGRE_TAP_BUTTON`'s slot index advances with **wall time**, so a route across several scenes has to be hand-tuned to how long each takes — the same "title → Load Game → map" schedule landed on the map in one run and in the attract loop in the next, because the boot reaches the title anywhere between 1.6 s and 15 s (the forced-scene request lands at the next scene change). This one keys the button on the dispatcher's active scene (`D_800E810E`; names from `kScenes` or hex) and presses it every `OGRE_TAP_MS` while that scene runs, at most `<count>` times (default unlimited). Entries in one scene are consumed in order, so `OGRE_TAP_MS=1500 OGRE_TAP_SCENE_BUTTON="title:start:5,0x12:a:3,0x05:right:3,0x05:a:1"` is "Start up to five times on the title (early presses are sometimes swallowed; the scene change stops it), A three times on the Load Game screen, then walk the map cursor right three times and press A". Requires `OGRE_TAP_MS`; it replaces the slot schedule entirely |
| `OGRE_EXIT_AFTER_MS=<n>` | after `n` ms the app prints the last recompiled function *and the live call chain* of every game thread, then exits 0 (a scripted run does not unwind on purpose: the graceful path tears threads down mid-call and segfaults intermittently) |
| `OGRE_PREF_DIR=<dir>` | use `<dir>` as the runtime config dir instead of the executable's own folder, so a run keeps its `saves/` and `mods/` where you choose (e.g. inside the repo, or on a sandbox that cannot write next to the app). The boot log prints the resolved path |
| `OGRE_ROM=<path>` | boot this ROM without passing it as an argument (validated and stored like an argument; the start screen is skipped) |
| `OGRE_LAUNCHER=1` | force the start screen even when a ROM is available (testing the first-launch experience) |
| `OGRE_MOD_TEST=1` | start the game with `mods.json` as it stands, with no start screen. An installed mod normally forces the start screen, because the mod toggles live there, and `build-app/mods/` holds four `.nrm` mods, so **a scripted native run needs this**: without it the app prints `[launcher] waiting for a ROM` and writes no capture even when the ROM is on the command line. `OGRE_LAUNCHER=1` still wins over it |
| `OGRE_RESTARTED=1` | boot straight past the start screen, as RESTART GAME's new process does. It overrides both the installed-mod rule and `OGRE_LAUNCHER=1`, so a restart lands in the game rather than on the launcher |
| `OGRE_TEST_DROP=<path>` | feed one synthetic ROM drop to the start screen, exercising the drop handler without a human drag (SDL cannot synthesize a Finder drag) |
| `OGRE_LAUNCHER_TAB=<main\|mods\|controls\|settings>` | open the start screen on that tab (screenshot and scripted-run aid) |
| `OGRE_LAUNCHER_KEYS=<name>,…` | push one synthetic keydown per 150 ms through the start screen's real key handler. Names are SDL scancode names (`Tab`, `Down`, `Space`, `p`, `Return`), so `Tab,Tab,Tab,Space,p` opens CONTROLS, arms the A row's rebind and binds `P` |
| `OGRE_LAUNCHER_SHOT=<path>` | after drawing a frame, write the start screen's renderer as a PPM and quit. `OGRE_LAUNCHER_SHOT_MS=<n>` delays it (default: after all `OGRE_LAUNCHER_KEYS` and `OGRE_LAUNCHER_PAD` entries) |
| `OGRE_LAUNCHER_PAD=<tag>,…` | push one synthetic `SDL_CONTROLLERBUTTONDOWN` per 150 ms through the panel's real pad handler, so the pad path is exercised on a machine with no gamepad. Tags are the gamepad tags `controls.cfg` uses (`a`, `b`, `back`, `dup`, `dleft`, `lb`, …) |
| `OGRE_OVERLAY=1` | open the in-game overlay at startup |
| `OGRE_OVERLAY_AT_MS=<n>` | push one synthetic `ESC` down `n` ms after the overlay is initialised, so the real open path runs without a human |
| `OGRE_OVERLAY_TAB=<main\|controls\|settings\|debug>` | open the overlay's panel on that tab (`start` is accepted as an alias for `main`, which carries EXIT GAME) |
| `OGRE_OVERLAY_KEYS=<name>,…` | push one synthetic keydown per 150 ms while the overlay is visible (same names as `OGRE_LAUNCHER_KEYS`). `main` + `Space` activates EXIT GAME |
| `OGRE_OVERLAY_PAD=<tag>,…` | the same for the pad (same tags as `OGRE_LAUNCHER_PAD`), delivered whether or not the overlay is visible, so a script's first `back` opens it |
| `OGRE_OVERLAY_OPACITY=<0.2..1.0>` | the overlay window's opacity (default 0.90) |
| `OGRE_WINDOW_CLOSE_AT_MS=<n>` | push one `SDL_WINDOWEVENT_CLOSE` for the game window `n` ms after the platform was configured, so the window's close path can be exercised without a human clicking the button. Pair it with `OGRE_OVERLAY_AT_MS` and `OGRE_OVERLAY_KEYS="Escape"` to have the overlay's second SDL window open and close first, which is the state the close button used to stop working in |
| `OGRE_CAPTURE_OVERLAY=<path>` | write the overlay's renderer as a PPM once, after its first frame. `OGRE_OVERLAY_SHOT_MS=<n>` delays it, so the capture can show what `OGRE_OVERLAY_KEYS` changed |
| `OGRE_SPEED_KEYS=<up\|down>,…` | push one synthetic `=` or `-` keydown per 150 ms, through the same SDL event path a real press takes, so a scripted run exercises the GAME SPEED hotkeys. `OGRE_SPEED_KEYS_AT_MS=<n>` is the delay before the first press (default 1000). `up`/`+`/`=` and `down`/`-` are the names |
| `OGRE_SPEED_PAD=<tag>,…` | the same for the pad's R3 speed button, as synthetic `SDL_CONTROLLERBUTTONDOWN` events. Tags are the CONTROLS tab's (`r3`/`rstick` for the right stick's click). `OGRE_SPEED_PAD_AT_MS=<n>` is the delay before the first press (default 1000); both scripts use one clock, and a frame delivers the key script first when both are due |
| `OGRE_CAPTURE_BADGE=<path>` | write the speed badge's window as a PPM, one file per show, so the file holds the last badge the run put up (session 137) |
| `OGRE_SAVE=<name\|path>` | start the run from that save as the cartridge battery (session 78). A bare name is looked up as the path, then `<rom dir>/saves/<name>[.n64\|.bin]`, then `assets/saves/<name>[.n64\|.bin]`, so `OGRE_SAVE=prologue` finds `assets/saves/prologue.n64`. Accepts the port's 32 KiB image, an emulator wrapper of it (in either byte order, at any offset), a **DexDrive `.N64` Controller Pak dump** — converted through its notes' battery slots, checksums reseeded — or a bare pak. The result is written to `<config>/saves/<game id>.bin`, never back into the source |
| `OGRE_SAVE_RESET=1` | re-import even when the battery in the config dir is newer than the source. Without it a run **keeps** that battery, so progress the game wrote back survives a re-run, and swapping a save file in re-imports it (its mtime is newer) |
| `OGRE_SAVE_ALL=1` | with `OGRE_SAVE`, also take the stale records a deleted Controller Pak note leaves behind (still capped at the battery's two save slots) |
| `OGRE_DEBUG_TRACES=1` | the runtime's `[ev]`/`[mq]`/`[sch]`/`[vi-debug]` traces, including `[pi] inline DMA` for every streamed-overlay load (very chatty) |
| `OGRE_DEBUG_VI=1` | with `OGRE_DEBUG_TRACES`, log every `osViSetMode` (mode pointer + decoded geometry) and every VI geometry change (`[vi-debug]`) |
| `OGRE_DL_ANALYZE=1` | per-submission F3DEX2 workload counts (commands, triangles, texrects, textures) |
| `OGRE_DL_DECODE=<n>\|all` | dump the decoded command stream of display list `<n>` (or all): `SETTIMG`/`SETTILE`/`SETTILESIZE`/`LOAD*`/`TEXRECT` with its `RDPHALF` halves/`FILLRECT`/`SETSCISSOR`/combiner/othermode. The ground truth for "which RDP command draws this" |
| `OGRE_RAM_KEY=<1..9>` (`_ADDR`, `_LEN`, `_OUT`, `_STRIDE`, `_AT_MS`, `_FULL`) | press that key and the run dumps guest RDRAM to `<OGRE_PREF_DIR>/ram-<n>.bin` and `.txt`, so a bug can be investigated offline with nothing copied out of a terminal. `_ADDR` defaults to `0x802696C8` (the sprite-part pool session 130 dumped), `_LEN` to `0x1000`, `_STRIDE` sets the slot size the `.txt` summary reports (default `0x80`), and `_AT_MS` takes one dump at that time for a scripted run. `_FULL=1` writes the whole 8 MiB image to `ram-<n>-full.bin` instead of the window; `tools/ogre_ram.py` then answers the questions a window cannot (`find-ptr` = every word equal to an address, which names the table that chose a buffer; `cell` = one slot printed as the game's own CI4 image; `empty-cells` = which slots in a range are all zero). Read-only: nothing is written to guest RDRAM |
| `OGRE_DUMP_RDRAM=<path>` | write the whole 8 MiB RDRAM image for offline analysis: on the exit path (`OGRE_EXIT_AFTER_MS` or a closed window) and beside `error.log` on the crash path |
| `OGRE_TEX_TRACE=1` (`_DUMP`, `_KEY`, `_KEY2`, `_MS`, `_AFTER_MS`, `_DRAW`, `_MAX`, `_MIN_PX`, `_IMAGES`, `_COLOUR`, `_BLACK`) | **what every textured rectangle samples** (session 130), the tool for "one part of a sprite draws as a black rectangle". The submitted display list is walked before RT64 parses it and each `G_TEXRECT` prints one `[tex]` line: the rectangle, its `s`/`t`/`dsdx`/`dtdy`, the `SETTILESIZE` window, the tile's line and palette, and the `SETTIMG` address/format/size/width. `OGRE_TEX_TRACE_DUMP=<dir>` also writes the RDRAM the draw reads to `<dir>/tex/<n>_src.bin` (and `_pal.bin` for an indexed image) beside a `.json`, with a byte summary on `[tex]   src:` lines. **`OGRE_TEX_TRACE_COLOUR=1` decodes each sampled window through its palette (CI4/CI8) or as RGBA16 and prints `[tex]   colour: mean N/255 …`**, plus one `[tex] BLACK DRAW: dl=… n=… rect=… timg=…` line for the first draw whose mean is at or below `OGRE_TEX_TRACE_BLACK` (default 4 of 255, with at least 32 opaque texels) — that is the line that names a part which samples a correct cutout and paints it black. `OGRE_TEX_TRACE_KEY=<1..9>` arms the capture when that digit key is pressed, which is the way to capture a bad frame: press it while the frame is on screen, and `OGRE_TEX_TRACE_MS=<n>` (default 2000) closes the capture by itself; each press re-arms, so several captures fit in one run. `OGRE_TEX_TRACE_MS=0` holds the capture until the window closes, so every frame after the press is in the log by construction, and `OGRE_TEX_TRACE_KEY2=<1..9>` arms the same capture on a second key with its own edge state (a press that was too early does not consume the next one). `OGRE_TEX_TRACE_AFTER_MS=<n>` is the timer alternative (one-shot). `_DRAW=<n>` reports only the nth rectangle of the run and `_MAX=<n>` caps the rest. `tools/ogre_tex_uv.py <dir>` decodes the dump into a per-draw summary (`--top N` = the N darkest samples, `--dark`, `--png`). Read-only: nothing is patched. The directory named by `OGRE_TEX_TRACE_DUMP` is created on demand |
| `OGRE_CRASH_TEST=<segv\|bus\|abrt\|fpe\|ill>` | raise that signal right after the crash logger is armed, so a packaged build's `error.log` can be verified without provoking a real crash |
| `OGRE_SMOKE=1` | print `[smoke] main reached`, try SDL once (reported, not required) and exit 0. `tools/smoke-dist.sh` and `make smoke` use it to prove a package loads and reaches `main` |
| `OGRE_CONSOLE=1` | Windows: `AllocConsole()` and point stdin/stdout/stderr at it, so a double-clicked GUI build shows the `[boot]` log (the same switch Zelda64Recomp's Windows build calls `--show-console`) |
| `OGRE_LIVE_CONSOLE=1` | turn on the **live debug console** (session 117). Off by default: with no variable set a stock run polls no path and reads no keyboard, because a console command can write guest RAM (`w`) and restore a checkpoint (`load`). Either trigger can also be turned on on its own by naming its own variable (`OGRE_CONSOLE_FILE`/`OGRE_CONSOLE_AT_MS`, `OGRE_KEY_<n>`). See "The live console" in [diagnostics.md](diagnostics.md) |
| `OGRE_GRAPHICS_API=<auto\|d3d12\|vulkan\|metal>` | pin RT64's backend instead of `auto`. RT64 switches D3D12 to Vulkan on an old driver (NVIDIA ≤ 475.14, AMD ≤ Jan 2019, Intel 6th-gen ≤ 31.0.101.2115) and that transition rebuilds the interface on the same window; `vulkan` skips it and `d3d12` is the other side of the A/B. The boot log names the GPU and whether the fallback ran |
| `OGRE_CHAIN_HISTORY=<tid>` | record and print the ordered sequence of live call chains thread `<tid>` goes through |
| `OGRE_SNAP=1\|<frames>` | the runtime's **periodic message-queue snapshot** (`[snap]`, `ultramodern::debug_dump_queue_snapshot`), which is what shows a frozen boot's full/blocked queues when every game thread is parked. **Off by default** (session 116): the snapshot samples `last_func_vram` 100 times at 200 us, dumps every parked thread's call chain, walks the malloc graph and prints ~80 lines, all on the Critical-priority VI thread, so it delays the retrace it observes — 26 ms of frame hitch every 1.5 s on macOS, and more on Windows where `sleep_for(200us)` resolves to the 1 ms system timer that SDL's `timeBeginPeriod(1)` sets. `=1` uses the default 90 VI frames (~1.5 s at 60 VI/s), a number sets its own period in VI frames |
| `OGRE_COVER=1\|<path>` | recompiled-function **coverage census** (session 83): at exit, when the window is closed, or on the live console's `cover`, print every distinct recompiled function the run entered, one `[cover] 0xADDR count` line per function, for `tools/recompcov.py --log`. **Give it a path** (`OGRE_COVER=/tmp/cover.txt`) for a session played by hand — the census then lands in its own file instead of the end of a very chatty stdout, and the app prints one line saying so. `=1` keeps it on stdout for scripted runs. Unlike `OGRE_PROFILE=1` it starts no sampling thread and skips the shadow call chain, so the entry hooks cost one hash insert per call and a playthrough stays near normal speed |
| `OGRE_SYNTH_FRAME=1` | submit a synthetic F3DEX2 display list (seven colour bars) through the normal task path, as a renderer-path probe. Also turns on the two presenter diagnostics below |
| `OGRE_SYNTH_AT_MS=<n>` / `OGRE_SYNTH_PERIOD=<n>` | when the probe first submits, and how many VIs between re-submits (default 30; 0 = every VI). Keep `AT_MS` above ~600 ms: before that the game's ucode is not in RDRAM yet and RT64 cannot identify the GBI |
| `OGRE_NO_DUMMY_VI=1` | skip the pre-start dummy VI workload (it clears the screen black every VI and would hide a diagnostic draw) |
| `OGRE_SYNTH_RAW=1` | also write the bars straight into the VI framebuffer in RDRAM, bypassing the RDP (isolates the presenter from the display list) |
| `OGRE_SYNTH_ANIMATE=1` | rotate the raw palette every VI so RT64's change-driven presenter keeps presenting |
| `OGRE_SYNTH_NO_DL=1` | with `OGRE_SYNTH_RAW`, do not submit the display list (RAM path only) |
| `OGRE_SYNTH_FORCE_VI=0` | do not pin the VI to the probe's framebuffer (the pin is on by default; without it the probe is timing-dependent, because the game may have repointed the VI at one of its own framebuffers) |
| `OGRE_CAPTURE_PRESENT=<path>` | at present time, GPU-read back the exact swap-chain texture and write `<path>.<n>.ppm` (see "Capturing the native output" in [diagnostics.md](diagnostics.md)) |
| `OGRE_CAPTURE_TARGET=<path>` | same, for the render target the VI renderer sampled (`<path>.<n>.bin`, tightly packed 8-byte texels: `R16G16B16A16_UNORM` as is, a 4-byte format padded with 4 zero bytes; the log line names the format). Read it with `tools/rt64_target.py <bin> <png> <w> <h>`; the width and height are not in the file. Works on D3D12 since session 233 (it removed the device before; `docs/rt64-findings.md` §2.9) |
| `OGRE_CAPTURE_AFTER=<n>` | skip the first `n` presents before capturing |
| `OGRE_CAPTURE_EVERY=<n>` | with `OGRE_CAPTURE_PRESENT`, capture only every `n`th present — a multi-minute run becomes a slideshow instead of one 3 MB PPM per frame (files stay numbered by present index) |
| `OGRE_CAPTURE_EVERY_MS=<n>` | capture the first present and then one present every `n` ms of wall time. Use this when the interval has to be a real second: RT64 presents per VI field in the 320x476 mode and per frame in the 320x240 one, so one `OGRE_CAPTURE_EVERY` value is 1 Hz in one scene and 2 Hz in another (measured, session 182). With `OGRE_SPEED=1` the wall clock is the game clock. `tools/intro_capture.py` uses 1000 |
| `OGRE_SPEED=<n>` | scale the emulated clock (CPU counter **and** VI retrace schedule) by `n` (1..64), so timed sequences — the attract loop, songs — complete in `1/n` of the wall time. Semantics are unchanged: every timer scales together (audio is off in these runs). `OGRE_SPEED=8` reaches the attract loop's second variant in ~42 s instead of ~360 s. This is the debug spelling of **GAME SPEED**: with the variable unset the runtime takes its starting value from `<config>/settings.cfg`, and `OGRE_SPEED` overrides that file for one run without writing it |
| `OGRE_WIDESCREEN=off\|on` | debug spelling of **WIDESCREEN**: `on` turns RT64's Expand aspect ratio on only while the dispatcher runs the mission scene `0x03`. The retired `missions` and `always` spellings are read as `on`. Overrides `<config>/settings.cfg` for one run without writing it, the same rule as `OGRE_SPEED`. Every transition prints a `[widescreen]` line |
| `OGRE_DISPLAY_EXPERIMENTS=1` | turn on the two experimental DISPLAY rows, RESOLUTION and MSAA, which are hidden and not applied without it. A set `OGRE_RESOLUTION` or `OGRE_MSAA` enables it too |
| `OGRE_RESOLUTION=native\|2x\|auto` | debug spelling of **RESOLUTION** (experimental; enables the row). `2x` renders at twice the native resolution in each axis and `auto` at the largest integer multiple that fits the window |
| `OGRE_UPSCALE_2D=original\|scaled\|all` | RT64's `upscale2D` for `G_TEXRECT`: `original` (the default) samples each rectangle at the console's pixel positions, `scaled` restores RT64's `ScaledOnly` and `all` its `All` for an A/B. OB64 draws the dialogue box as three rectangles stretched by 1026..1169/1024 over a 16x61 texel window; with `scaled` at 3x or more the box gets a light dashed row under its shadow and a dark column beside the portrait (`docs/proofs/native-dialogue-upscale2d-scaled.png` against `-original.png`). Triangles (3D) and HD replacement textures are full resolution in every mode. See `docs/DECISIONS.md` session 213 |
| `OGRE_MSAA=off\|2x\|4x\|8x` | debug spelling of **MSAA** (experimental; enables the row) |
| `OGRE_CONSERVATIVE_RASTER=0\|1\|2` | how RT64 rasterizes 3D triangles on D3D12 (sessions 232-233). `2`, the default where the device supports conservative rasterization and `SV_Barycentrics`, emulates the RDP coverage rule for draws with `AA_EN`: a pixel is drawn when one of the RDP's 8 coverage samples is inside the triangle, and a pixel whose centre is outside writes its depth one pixel's depth change behind, so it loses to a neighbouring surface. It removes the white seams on the boot Quest logo and the dark dashes on the Load Game book. Draws without `AA_EN` keep centre sampling, which matches the RDP for them; so do copy mode, rectangles, decals, coverage wrap and blended draws, and everything under MSAA. The ubershader that draws a call before its specialized shader compiles applies the same rule. `0` restores centre sampling, `1` is plain conservative rasterization for specialized shaders (a diagnostic that thickens edges). The run log prints `[RT64] N64 coverage: mode … requested, conservative rasterization …, barycentrics …, DXIL …` once, `[RT64] N64 coverage: ubershader variant on\|off`, and `[RT64] N64 coverage: <n> draw(s) used the ubershader variant` at the 1st, 2nd, 4th, 8th … such draw. See `docs/rt64-findings.md` §2.7 |
| `OGRE_UBERSHADERS_ONLY=1` | RT64 draws every call with its precompiled ubershader instead of the specialized shaders it compiles at runtime (the inspector's "Ubershaders Only"), on both the display renderer and the RDRAM write-back renderer. A test uses it to check the ubershader path on every frame; normally that path draws only the first frames of a new shader. Logs `[RT64] OGRE_UBERSHADERS_ONLY=1: every draw uses the ubershader` |
| `OGRE_WINDOW=windowed\|fullscreen` | debug spelling of **WINDOW**, the same override rule |
| `OGRE_ALWAYS_ON_TOP=off\|on` | debug spelling of **ALWAYS ON TOP**, the same override rule; keeps the game window above other windows (`SDL_SetWindowAlwaysOnTop`) |
| `OGRE_REFRESH_RATE=original\|display\|<hz>` | debug spelling of **REFRESH RATE**. `original` (`0`, `off`) keeps the game's original cadence, `display` (`native`, `auto`) targets the display refresh rate, and a positive integer `<hz>` (such as `60`, `120`, `144`) sets RT64 `Manual` with that target Hz. Overrides `<config>/settings.cfg` for one run without writing it. Automatically downgrades to `Original` while `OGRE_SPEED > 1` so present pacing does not throttle fast-forward |
| `OGRE_SOUNDS=off\|on` | debug spelling of **SOUNDS**: `off` queues silence. Overrides `<config>/settings.cfg` for one run without writing it, the same rule as `OGRE_SPEED` |
| `OGRE_VOLUME=<0..100>` | debug spelling of **VOLUME**, the output gain in percent, clamped. Same override rule |
| `OGRE_MOUSE=off\|on` | debug spelling of **MOUSE ENABLED**, the switch for both screen cursors. Overrides `<config>/settings.cfg` for one run without writing it. `OGRE_MAP_CURSOR` / `OGRE_MISSION_CURSOR` then override one screen on top of it |
| `OGRE_FORCE_SCENE=<hex>` | switch a run to attract scene `<hex>` by storing the game's own scene request (`0x8000 \| id` into `D_800C4C26`) at the next scene change — no need to wait out the attract loop. `OGRE_FORCE_SCENE_AFTER_MS` delays the first request |
| `OGRE_PRESENT_ALWAYS=1` | push a present on every VI even when nothing changed (a stalled boot changes nothing, so the window otherwise freezes on an old frame) |
| `OGRE_PRESENT_FBTARGET=1` | if the framebuffer manager has no framebuffer at the VI address, present a non-empty render target there instead of the RDRAM copy |
| `OGRE_INSTANT_PRESENT=1` | switch RT64 to `PresentEarly` (a display list presents the framebuffer it drew) |
| `OGRE_PERSP=0` | turn off perspective-correct texture-coordinate interpolation for triangles. On by default since session 201: the vertex shader writes `vec4(a_pos * a_w, a_z * a_w, a_w)` so the rasterizer interpolates the coordinate the way RT64 and the hardware do (`hle/rt64_rsp.cpp:748-755` stores it undivided, `shaders/RasterVS.hlsl` does `ndcPos.xyz *= ndcPos.w`), and the window depth is unchanged because a clip-space z of `a_z * w` maps back to `a_z`. `=0` restores session 172's screen-space path. A large triangle needs the default: scene `0x0003`'s ground is one 76-unit quad whose corners differ in `w` by more than 30, and screen-space interpolation stretched its tile into straight bands. Browser build only. See `docs/HANDOFF-2026-10-26-session201.md` |
| `OGRE_DRAW_PROBE=x,y` | log every draw whose screen span covers that target pixel, in walk order: kind (triangle/fill/texrect), screen span, tile, tile rect, masks/shifts, combiner raw words, PRIM, and for a triangle the UV/shade/depth range and the decoded mux. `OGRE_DRAW_PROBE_SCENE=<hex>` limits it to one scene and `OGRE_DRAW_PROBE_AFTER_TASK=<n>` counts from the start but logs only after that task counter, so a settled screen is what the log holds. The first six draws of the scene are logged whatever their span, which states the coordinate space the walk produces. Browser build only. See `docs/HANDOFF-2026-10-26-session201.md` |
| `OGRE_ONLY_COMB=0x........` | draw only the triangles whose combiner low word (`G_SETCOMBINE` word 0) is that value, over the normal fills and rectangles. It shows where one draw family lands on screen. Browser build only |
| `ogre_gfx_debug_flags(1<<17)` | fragment output becomes `(combiner alpha, blender alpha, 0)`, so a texture used as an alpha map is visible: a texel the combiner makes transparent reads red 0, and one the blender discards reads green 0. The red channel is written to the 16-bit colour image, so it is read back at 5-bit precision. Browser build only |
| `[GFX-FAMILY]` (with `OGRE_DRAW_PROBE`) | for the probe's scene, the first eight non-empty flushes print one line per (kind, textured, tile image, combiner) family with count, on-screen count, the draws whose span covers the probe pixel, the union bbox and the depth range. It states what one frame is made of without a per-draw trace. Browser build only |
| `OGRE_TEXWINCLAMP=1` | bound a wrapped texture sample to the tile's own rect (`lrs`/`lrt`) instead of the wrap mask, the web renderer's switch for the mission intro's picture strips. Off by default: it removes the hairlines at the seams of the 91x4 bands the frame is drawn from (each band is 4 rows over 4 pixels, so the last pixel's centre `t=3.5` blends row 3 with row 4, which is outside the art) and the green stripes in the frame's notch, but not the frame's own green outline, which is filtered across the boundary between opaque art and the image's transparent green texels. It changes every tile whose rect is smaller than its wrap mask, so compare the `OGRE_FOG` layers and the map's water before defaulting it on. Session 195 found the cause and this switch is not it: the renderer sampled rectangles half a texel low and right, and `OGRE_RECT_HALFPIX` (on by default) removes both the seams and the frame's own outline. `OGRE_TEXWINCLAMP` stays an off-by-default diagnostic. Browser build only. See `docs/HANDOFF-2026-10-25-session194.md` and `-session195.md` |
| `OGRE_RECT_HALFPIX=0` | turn off the half-texel alignment of rectangle draws. On by default: a rectangle's corner UVs are reduced by half a step, which is the sample coordinate RT64 gets from shifting every rectangle half a pixel right and down (`halfPixelOffset`), so pixel `i` of a 1:1 `G_TEXRECT` samples texel `i`. `=0` restores the pre-session-195 behaviour, where every filtered rectangle sampled half a texel low and right. This is the fix for the mission briefing's green hairlines and green frame outline; compare the `OGRE_FOG` layers and the map's water with `=0` before assuming a new difference is this switch. Debug flag bit 15 (`ogre_gfx_debug_flags(32768)`) is the same off switch read per draw, so one screen can be captured both ways in one run; the env switch is read once at construction. Browser build only. See `docs/HANDOFF-2026-10-25-session195.md`, `-2026-10-26-session196.md` and `-2026-10-26-session197.md` |
| `OGRE_FBTEX=1` | serve a texture load whose source lies inside a colour image the RDP has drawn from a private shadow of that image instead of RDRAM. Off by default. The shadow is RDRAM with the image's drawn rectangles substituted from the GPU, and it is refused when the image's RDRAM bytes changed since its last upload/writeback (XXH3-64 against RT64's `checkRAM`/`RAMHash` rule); the load then reads RDRAM. `[GFX-FBTEX-STALE]` names each refusal. `=2` publishes the draws mid-list without the copy; `=3` serves the shadow from RDRAM (the control). On the scene-0x03 briefing with the guard, the NOTE and label match the copy-off frame to `meanAbs 0.057`/`0.024`; before the guard they were white bars. `OGRE_FBWRITE=0` makes `ogre_sync_framebuffers()` a no-op for an A/B. Browser build only. See `docs/HANDOFF-2026-10-25-session193.md` and `-2026-10-26-session197.md` |
| `OGRE_GL_CHECK=1` | restore the per-flush `glGetError` guard in the browser renderer. Off by default: the call synchronises with the GPU, and on the mission field it cost about a tenth of the main thread. Use it when a draw may be rejected silently (the guard logs `[GFX-GLERR]`). Browser build only. |
| `OGRE_FRAME_DUMP=1` | at the draw that samples a mission-intro picture band, write `<OGRE_PREF_DIR>/texsrc-<n>.bin` (the band image's bytes in guest order), `tmem-<n>.bin` (the 4 KiB TMEM the load left) and `texdec-<n>.bin` (the decoded RGBA8 image the draw samples), and one `[GFX-FRAME-DUMP]` line. Two dumps per run. Read them with `debug/probes/framedump.cjs`; a timed RDRAM dump cannot bracket the draw because the heap buffer is reused. Browser build only. See `docs/HANDOFF-2026-10-25-session194.md` |
| `OGRE_RECT_LR_FIX=1` | restore RT64's **"Fix LR with Scissor"** rect enhancement, which is **off** by default here. RT64's `RDP::drawRect` (`rt64_rdp.cpp`) rewrites a rectangle's right edge to the scissor's right edge whenever the two are within one pixel, on the assumption that a game under-drew a full-screen background. OB64's rectangles are correct, and the unit profile's rightmost DEF/MDEF digit sits exactly one pixel inside the panel scissor, so the snap widened a 6-px glyph rectangle to 7 px and it sampled the next font cell's first column (`28` read as a cropped `9`, `11` as a cropped `2`). `OGRE_RECT_LR_FIX=1` A/Bs the old behaviour. See `docs/HANDOFF-2026-09-25-session101.md` |
| `OGRE_PRESENT_TRACE=1` | `[present]`/`[state]` traces: what each present carries and which path it took |
| `OGRE_RDP_TRACE=1` | `[rdp]` traces: `setColorImage`, `fillRect`, `drawRect` (with the scissor/empty checks) |
| `OGRE_WORKLOAD_TRACE=1` | `[workload]` traces: the framebuffer pair RT64 built (colour image, scissor, call count) |
| `OGRE_FBRENDER_TRACE=1` | `[fbrender]` traces: the renderer's per-call view (cycle type, fill colour, rect) |
| `OGRE_VI_TRACE=1` | `[vi]` trace of the decoded VI RT64 is about to present |
| `OGRE_OVERSCAN=<0..8>` | how much the presenter crops off the framebuffer's right/bottom edge (default **1 px**; `0` = present the full framebuffer, the pre-session-81 behaviour). OB64's own scissor and clear are `(0,0)-(1276,956)` = 319x239 of its 320x240 buffer, so the last row/column are never written by the scene and keep leftovers from the boot's njpeg draws; the VI's three-buffer rotation then toggled them into a flickering edge line. A CRT's overscan hid the game's off-by-one. Session 81's other half is **not** a knob — a game framebuffer is now sized from the VI rather than from the rectangle the frame drew (`framebufferHeightForDisplay`), because the RDP snaps a copy/fill rect's fractional bits and frames alternated between 239/240/241-row targets. See `docs/HANDOFF-2026-09-18-session81.md` §5-§7 |
| `OGRE_SCHED_TRACE=1` | enable the scheduler traces and, at exit, dump the race-free scheduler event ring (`[sched-ring]`): every insert/pop/remove/resume/park/wake/swap with a global sequence number and the running queue after it. This is how a thread that yielded and was never resumed is read off a run |
| `OGRE_SCHED_TRACE_TID=<tid>` | with `OGRE_SCHED_TRACE`, filter the ring dump to events involving thread `<tid>` |
| `OGRE_NOP_RECT=<selectors>` | app-side bisect aid: walk the display list before RT64 parses it and replace matching `G_TEXRECT`s (and their `RDPHALF_1`/`RDPHALF_2` pair) with `G_SPNOOP`, so a suspected draw disappears and the layers under it show. Selectors: `any`, `tex:<hex>` (the current `SETTIMG` address), `flip` (`dsdx < 0`), `x:<a>-<b>`, `y:<a>-<b>`, `n:<index>` |
| `OGRE_FOG=0` | disable the session-35 repair that rewrites OB64's fog/cloud "wrap" rectangles to sample the layer's own image (found through the game's layer table at `D_801B80E0`). On by default. The repair was a no-op until session 36 (its `G_SETTILESIZE`/`G_LOADTILE` extents were in texels, not the GBI's quarter-texels); it now draws the title's logo-band fog and the `©1999 QUEST` sweep (`docs/HANDOFF-2026-09-14-session36.md` §3). The browser build performs the same repair (`app/src/web_renderer.cpp` `FogWalker`, session 162) and `?OGRE_FOG=0` disables it there |
| `OGRE_FOG_TRACE=1` | report each repaired fog rectangle group (layer, image address, dimensions and the rectangle's `s`/`t`) |
| `OGRE_FOG_SCALE=<percent>` | scale the fog image's intensity when it is staged for the fog group (**default 100 = the game's own asset**, which is the right level: the combiner is `RGB=ONE, ALPHA=TEXEL0`, so the overlay is white modulated by the layer image's intensity, mean 5.1% / peak 20.4%). Lower values stage a scaled copy in the last 64 KiB of RDRAM, which OB64 leaves untouched (the first use reports it if that area is not zero); `45` gives a softer, non-retail look |
| `OGRE_FOG_SUMMARY=1` | one `[fog-summary]` line per display list (groups repaired, layer/image used) plus one `[fog-group]` line per white group (`s`, `t`, the inherited tile, layer, image installed). This is how the `©1999 QUEST` blink was traced |
| `OGRE_NO_AUDIO=1` | skip opening an audio output device; the boot logs `[SDL] OGRE_NO_AUDIO: no output device opened`. Every run of the game sets it (AGENTS.md rule 14). The audio microcode still runs, so a result that depends on the audio task is unaffected |
| `OGRE_TIMER_THROTTLE=1` | Windows only: keep Windows 11's default, which lowers the process's timer resolution while its window is minimised or fully covered. By default the app opts out at startup and logs a `[timer]` line, because the runtime's VI wait is a `Sleep(ms)` and a 15.6 ms tick makes the game skip frames and run short of audio (pops). For an A/B; see `docs/DECISIONS.md` (231) |
| `OGRE_AUDIO_INLINE=0` | run the audio microcode (`M_AUDTASK`, type 2) on the runtime's SP task thread. By default the runtime runs each audio task on the game thread that submits it and queues the SP completion after the task returns, in the native build (session 227) and the browser build (session 205). On the task thread, `sp_complete()` posts the same `OS_EVENT_SP` message for a graphics task, so the audio thread `func_80080F78` can return from its wait on `0x800C49E8` before its own task has finished and write the next command list at `0x80136110` while the microcode reads it (350 of 4500 waits at `OGRE_SPEED=4`). For an A/B only (`docs/HANDOFF-2026-12-07-session227.md`) |
| `OGRE_AUDIO_SWAP=0` | play each stereo pair in RDRAM order, as before session 230 (`off`, `false` and `no` also work). By default both builds swap each pair, because the AI's left sample is the upper halfword of each word and the first host `int16` is the right sample. For a listening comparison; the browser reads it from the query string (`?OGRE_AUDIO_SWAP=0`) |
| `OGRE_AUDIO_BUFFER_MS=<n>` | native build: the audio output stage's queue target in ms (default 80, at least 52). A deeper queue absorbs longer frame drops and adds that much delay between the picture and its sound. See `app/src/audio_output.hpp` |
| `OGRE_AUDIO_SMOOTH=0` | native build: turn off the output stage's rate control and gap fades, so a shortfall plays as silence, as with SDL's queue before session 231 (`off`, `false` and `no` also work). For a listening A/B |
| `OGRE_AUDIO_CAPTURE=<path.wav>` | native: write every AI buffer the game queues to a 16-bit stereo WAV, left channel first, before the SOUNDS/VOLUME gain and before the output-device check, so it works with `OGRE_NO_AUDIO=1`. `<path.wav>.idx` gets one line per buffer: `frame_offset frames t_ms scene`. The header is rewritten after each buffer, so a run that ends through `_exit` still leaves a readable file. `tools/audiocheck.py` measures it; see `docs/guides/diagnostics.md` -> "Audio capture" |
| `OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1` | native, no output device: report the queue depth an output device would have, draining in wall-clock time at the AI rate. Without it a deviceless run reports an empty queue, the AI never reads busy, and the title produces about 3.5% more audio than real time (2026-12-12). With it the title produces 1.002 of real time |
| `OGRE_NJPEG=0` | force the **stub** for the Nintendo-JPEG decoder (`M_NJPEGTASK`, type 4: the New Game step ≥ 2 background decode). On by default since session 47, when the recompiled microcode was fixed (`text_address` is a label base — see `docs/guides/rsp-microcode.md`); it costs 0–1 ms per image |
| `OGRE_NJPEG_TRACE=1` | `[njpeg]` lines: the colour image the YUV macroblock draw landed in. RT64 records it in the scratch word, but it is only *re*set by a YUV-texture-then-colour-image pair and never cleared, so it can be stale — the readback trusts the game's own `state[0x64]` instead (`tools/njpeg_readback.py`, `docs/HANDOFF-2026-09-16-session57.md` §1) |
| `OGRE_NJREAD_LOG=1` | `[njread]` one line per njpeg stage-3 pass (`func_ovlE_8019976C`): the pass number, scene/step, the framebuffer the game's `state[0x64]` selects, which rule the `njpeg_readback.py` patch applied (`game` or `scratch`), the scratch word (`cimg`/`njpeg`/`lastfb`), the display word `D_800C4BB8`, and the pass's destination/size. This is how the stale-source artifact was found and is the before/after check for it |
| `OGRE_YUV_TRACE=1` | native: `[yuv]` one line per `G_SETTIMG` with `fmt=YUV` (the njpeg macroblock texture image), which confirms the `0x800A5110` draws reach RT64 at all. Browser: `[GFX-YUVLOAD]` the first six YUV16 tile loads with the 24 source bytes they read, the row stride, rows, TMEM base/line and the `G_SETCONVERT` fields, then `[GFX-YUVDEC]` the TMEM bytes and the decoded RGB of the first six decodes. A macroblock's chroma is one U/V pair per two texels and is near-constant over 16x16, so the byte pattern says whether the load reads the game's interleaved layout or another plane. This is what identified the exchanged luma/chroma in `tmem_load_yuv` (session 203); the `[GFX-S2D]` line next to it prints one rectangle per S2DEX2 task with the target colour image |
| `OGRE_BG=0` | run **without** the `mods/backgrounds/` HD-background pack (`off`, `false` and `no` also work). The pack is otherwise loaded automatically from the first folder that has a `backgrounds.txt` (`docs/guides/hd-backgrounds.md`) |
| `OGRE_BG_DIR=<dir>` | use **only** this folder as the pack, instead of `<config>/mods/backgrounds`, `<config>/../mods/backgrounds` and `<cwd>/mods/backgrounds`. Pointing it at an empty folder is the other way to run without a pack |
| `OGRE_BG_LOG=1` | `[hdbg]` one line per njpeg readback pass and per applied chunk: the scene/step, the destination, and which image (`01` or `01 wide`) |
| `OGRE_BG_DEBUG=1` | paint each readback pass a solid colour (320x240 red, 176x240 green, 320x144 blue, 176x144 yellow) instead of the pack image, so a capture reads the four-pass composition |
| `OGRE_BG_DUMP=<dir>` | write the game's own backdrop — the four sub-images assembled into the 496x384 canvas — as `original-step<NNNN>.png`, before the pack replaces anything. `tools/backgrounds.py` and `make bg-extract` drive this and file the result |
| `OGRE_WS_SCENES=<hex>[,<hex>…]` | the scenes RT64's Expand is used for when WIDESCREEN is on (default the mission `0x03` and the dialogue/cutscene scene `0x0D`); a scene the HD-background pack covers is always added |
| ~~`OGRE_NJ_WAIT_MS=<n>`~~ **removed (session 77)** | this used to make the **RSP worker** wait after *every* display list for the game's njpeg framebuffers (`0x400`/`0x25C00`/`0x4B400`) to appear in RT64's framebuffer manager, 500 ms timeout. Session 57 measured it as a no-op in the njpeg path (`[njwait] spins=1 found=1 ms=0`) but session 77 found its real cost: any scene that renders into neither of those three **fixed** addresses can never satisfy the condition, so the poll burned the whole 500 ms on every submitted list. The boot's **publisher stills (scene `0x0A`, the Nintendo/ATLUS/QUEST logos, which use a 640x480 image buffer) ran at 2 display lists/s instead of 30** — a visible ~16× slowdown. The readback never needed the wait (the game's own DP-completion wait plus `ogre_sync_framebuffers()` order the copy), so the call was deleted. `OGRE_SYNC_TRACE=1` no longer prints `[njwait]` lines, only `[syncfb]`. See `docs/HANDOFF-2026-09-18-session77.md` |
| `OGRE_SYNC_TRACE=1` | `[njwait]` (the RSP-worker render wait: spins, found, ms, queue/workload ids), `[syncfb]` (the framebuffer manager at the game's CPU readback) and `[njpair]` (the framebuffer pairs RT64 builds for `0x400`/`0x25C00`/`0x4B400`) |
| `OGRE_S2D_TRACE=1` | `[s2d]` the first 40 S2DEX 2D-object commands (`G_OBJ_RECTANGLE`/`_R`/`G_OBJ_SPRITE`), with the decoded `uObjSprite` (fmt/siz/image size/stride/TMEM address), the matrix-derived destination rectangle, the target colour image and the current texture image address. This is the diagnostic that showed Ogre Battle 64's 300 macroblock rectangles tiling its 320x240 njpeg framebuffer (session 51) — without the S2DEX2 object commands implemented, the same list looks like "texture loads only" |
| `OGRE_CONVERT_TRACE=1` | `[convert]` the raw 9-bit `G_SETCONVERT` fields the game programs (`k0..k5`). The YUV16 decode sign-extends and scales them `2*K+1` and converts with `R = Y+K0*V'`, `G = Y+K1*U'+K2*V'`, `B = Y+K3*U'` (`U'=U-128`, `V'=V-128`) — the game sets `k0=175 k1=469 k2=423 k3=222 k4=114 k5=42`, i.e. coefficients `351/−85/−177/445` (session 52; `k4`/`k5` are the combiner's `K4`/`K5`, used raw over 255) |
| `OGRE_FB_WRITEBACK=1` | `[fbpair]` (which framebuffer pairs RT64 renders, with their rows) and `[fbwrite]` (the CPU-visible RDP→RDRAM writeback, with the first pixels). This is how "does a rendered framebuffer reach RDRAM for a CPU read" is answered |
| `OGRE_RDP_TRACE=2` | instead of the first-20 `[rdp]` lines, a `[cimg]` histogram of every colour-image address plus a `[cimgseq]` ordered list of the game's framebuffer targets — the ground truth for "which buffers does the game render into" |
| `OGRE_FOG=alternate` | apply the repair on every other display list. On screens the game redraws every list this A/Bs the fog; it cannot say *which* screen a pair is on (session 35's isolation image was the story screen), and on the static title it shows nothing because no display list changes |
| `OGRE_SCENE=<name\|hex>` | boot straight into a screen: `title` (0x04: the attract title — logo plus the New Game / Tutorial / Stereo menu over the clouds), `intro` (0x09), `publishers` (0x0A), `story` (0x0B), `unit-info` (0x0C), `tutorial` (0x17: Deneb's "Is this your first time here?" dialogue, the title's Tutorial entry), `menu` (0x18), `new-game` (0x02), or any hex id (`OGRE_FORCE_SCENE` still works). The request (`0x8000 \| id` into `D_800C4C26`) is stored at a scene change: the dispatcher spins on that word (`0x80075FB8`), clears bit 15 and enters the id as a natural transition, so the previous scene's leave hook runs and the next enter loads its banks. The boot's `0x00` scene runs first, so a forced screen arrives at the first transition after it (session 213) |
| `OGRE_STEP=<n>` | **seed** the New Game opening's **step** at `n` for the selected scene — the scene-script step lives in `D_8018F1C0` and scene `0x0D` branches on it, so the movie (step 1, ~28.7 s) can be skipped. `OGRE_SPEED=8 OGRE_SCENE=new-game OGRE_STEP=2 OGRE_NJPEG=1 ./build-app/ogrebattle64` lands in the cathedral ~2.2 s after boot (step table: `docs/HANDOFF-2026-09-15-session44.md` §1, what each step shows: `docs/scenes.md`). The seed is written **once** on the first frame the target scene is active, then released as soon as the live step moves off it (or after a 1500 ms window). It is *not* held every frame: the VM writes the step itself when the sequence advances, and a per-frame hold overwrites that advance, so the opening loops on the seeded step forever (session 53) |
| `OGRE_SCENE_AFTER_MS=<n>` | delay before the first scene request (**default 0**). A delay lets the screen the boot reached run for that long; the request itself still lands at the next scene change |
| `OGRE_RSP_TRACE=1` | print every RSP task submission (`[rsp] task type=...` and microcode selected) instead of only logging each task kind once and stubbed non-gfx tasks |
| ~~`OGRE_PROBE55=1`~~ **removed** | previously printed `[probe55]` sequence state in `poll_scene()` |
| `OGRE_SCENE_LOG=1` | log every scene change with its descriptor and record mask — how the scene ids above were identified |
| ~~`OGRE_PROBE57=1`~~ **removed** | previously printed `[probe57]` New Game handoff state in `poll_scene()` |
| `OGRE_DMA_TRACE=1` | at `OGRE_EXIT_AFTER_MS`, dump **every** streamed PI DMA the game issued, grouped by `(rom, ram)` base with a `first`/`last` event index and a chunk count. The `[bank]` line only covers records the port compiled, so this is how a module the game loads but the port has no record for is found (session 54: the scene-`0x07` black screen). Prints only bases in overlay C's window `0x80190000..0x801C0000`; `OGRE_DMA_TRACE_FULL=1` prints every base (≈17k in a 26 s run) |
| `OGRE_STEP` (corrected) | the `OGRE_STEP` seed is a **shortcut that changes the sequence's own state**, not just an entry point: entering `0x0D` at step 2 with no step-1 visit makes the exit take its `otherwise` arm and re-enter at step 0, which selects the movie-mode branch and crashes (session 53's wall). For a real New Game repro, drive the title instead: `OGRE_SCENE=title OGRE_TAP_MS=1000 OGRE_TAP_BUTTON="start,a,start,a,…"` (session 54) |
| `OGRE_SCENE_TRACE=1` | the forcing state every 500 ms (`active`, `request(D_800C4C26)`, `root(D_800E8214)`, the state block and its id, and whether the target is active) — use this when a jump "does nothing" |
| `OGRE_EMPTY_TILE=draw` | restore the pre-session-35 behaviour of drawing rectangles whose tile covers zero texels (`lrs == uls` or `lrt == ult`) instead of skipping them |
| `OGRE_EMPTY_TILE_TRACE=1` | name every rectangle skipped because its tile covers no texels |
| `OGRE_RECT_STATE=<y0>-<y1>` | per-rectangle render state for rectangles contained in rows `[y0,y1)`: cycle type, both combiner cycles (decoded by RT64's own `ColorCombiner::cycleColorText`/`cycleAlphaText`), the blender inputs, the primitive colour and the tile descriptor it samples |
| `OGRE_TILE_TRACE=1` | every tile whose sampling rectangle is degenerate (`sampleHeight <= 1`), with the texture the cache returned (`hash`, index, dimensions, `tcScale`, `rawTMEM`) |
| `OGRE_TILE_TRACE_ALL=1` (`_MAX`, `_MAXH`, `_MISS`, `_COPY`) | the same `[gpu-tile]` line for every tile (`_MAXH=<n>` keeps only tiles whose sample is at most n by n, so a scene's 320-wide layers do not consume the cap; `_MISS=1` prints only tiles whose texture-cache lookup failed; `_COPY=1` also prints the tiles served by a framebuffer tile copy, which otherwise print nothing) |
| `OGRE_SPRITE_TRACE=1` | one `[spr]` line per tile of a two-texture draw, printed **after** the upload decision: the draw's `call` index, the tile's position and its count, the cycle type, the combiner, PRIM and ENV, the tile descriptor (`fmt`/`siz`/`line`/`tmem`), the sample size, `tileCopy`, `rawTMEM`, the hash it resolved to, and the RDP tile's `address`/`stride`/masks/`nativeSampler`. This is the line that says which path a tile took; `[dec]` below says what that path read (session 134) |
| `OGRE_TILE_DECODE=1` | for every tile the texture cache hashes, the RGBA the renderer would decode out of the TMEM snapshot it is hashing, computed with the same rules as `TextureDecodeCS.hlsl` (`nz`, `mean`, three sample pixels, once per hash); the raw-TMEM path, which never reaches `uploadTexture`, prints its own line; and `[fbcopy]`/`[fbcopy-stale]`/`[fbcopy-outside]`/`[fbcopy-nowrite]` name every tile served by a framebuffer copy and every copy that was refused: `[fbcopy-stale]` the source framebuffer is out of sync with RDRAM, `[fbcopy-outside]` the tile's texels are not inside the framebuffer's `lastWriteRect`, `[fbcopy-nowrite]` the framebuffer was not written in the workload being processed (`fbWorkload` against `workload`) (sessions 134, 136) |
| `OGRE_FB_GPU_COPY=0` | turn RT64's `emulatorConfig.framebuffer.copyWithGPU` off for one run, which removes the framebuffer tile-copy path entirely and makes every texture load read RDRAM. The A/B for the black-head fix; `1` restores RT64's default |
| `OGRE_DUMP_TEX=<dir>` | write RT64's decoded-texture dump (a 4 KiB `.tmem` plus `.tile.json` per texture) into `<dir>` instead of opening its file dialog |

```sh
# a bounded run with taps, and the per-thread call chains
OGRE_TAP_MS=5000 OGRE_EXIT_AFTER_MS=60000 ./build-app/ogrebattle64 > /tmp/ogre.out 2>&1
grep -A 12 "per-thread last" /tmp/ogre.out

# where the boot thread actually goes (the session-26 measurement)
OGRE_CHAIN_HISTORY=3 OGRE_EXIT_AFTER_MS=3000 ./build-app/ogrebattle64 2>&1 | \
  sed -n '/chainhistory/,/callchain t1/p'

# renderer-path probe: build and submit a real display list while the boot is stuck
OGRE_SYNTH_FRAME=1 OGRE_SYNTH_AT_MS=1000 OGRE_SYNTH_PERIOD=30 \
  OGRE_EXIT_AFTER_MS=20000 ./build-app/ogrebattle64
```


## Jumping straight into a screen

The attract loop takes minutes at 1×. `OGRE_SCENE` enters a screen at the next
scene load instead, and `OGRE_SPEED` compresses whatever waits inside it:

```sh
# boot into the attract title (logo + PRESS START over the clouds)
OGRE_SCENE=title ./build-app/ogrebattle64

# a bounded title-screen capture: the title arrives ~17 s in at 4× and lasts
# ~10 s, so capture a window across it
OGRE_SCENE=title OGRE_SPEED=4 OGRE_CAPTURE_PRESENT=/tmp/title \
  OGRE_CAPTURE_AFTER=1700 OGRE_CAPTURE_EVERY=10 OGRE_EXIT_AFTER_MS=26000 \
  ./build-app/ogrebattle64

# if a jump "does nothing", this says whether the request landed
OGRE_SCENE=title OGRE_SCENE_TRACE=1 OGRE_EXIT_AFTER_MS=6000 ./build-app/ogrebattle64
```

The request lands at a scene change, so `OGRE_SCENE=title` arrives when the
boot's first scene hands over (`~2.7 s` at 8x, `~6.4 s` at 1x on this machine),
not at `~1.1 s`; leave `OGRE_SCENE_AFTER_MS` at its 0 default. See session 213 in
`docs/DECISIONS.md` for the dispatcher instructions.


## The browser build reads the same environment knobs

The browser build takes the native environment knobs from the page's query
string: `app/web/web.js` copies every `OGRE_*` parameter into the `ENV` object
Emscripten's `getenv` reads, before the wasm runtime initialises its
environment. So `OGRE_SCENE`, `OGRE_STEP`, `OGRE_TRACE_DL`, `OGRE_S2D_TRACE`,
`OGRE_DUMP_RDRAM` and the rest work unchanged, and one URL reaches a scene:

```
http://127.0.0.1:8931/app/web/index.html?OGRE_SCENE_LOG=1&OGRE_TAP_MS=1500&OGRE_TAP_BUTTON=start,a,start,a,start,a,a,a,a,a,a,a,a
```

`OGRE_TAP_MS`/`OGRE_TAP_BUTTON`/`OGRE_TAP_MAX` are implemented in `web.js` for
controller 0, with the native last-slot-sticks rule, the native button
vocabulary and the native 150 ms press. `OGRE_TAP_SCENE_BUTTON` is implemented
there too (session 168): the page reads the active scene id from its own
`[scene]` lines and mirrors the native `<scene>:<buttons>[:<count>]` schedule,
so `?OGRE_SCENE=title&OGRE_TAP_MS=1000&OGRE_TAP_SCENE_BUTTON=title:start:5,0x12:a:3`
drives the forced title -> Load Game -> mission route without wall-clock tuning.

To capture a screen instead of running a URL by hand, use
`debug/probes/scene.cjs`: it boots the build, drives a named route, waits for
the `[scene]` line and writes the frame, its pixel samples and the page log in
one command. See `web-probes.md` -> "Capturing a screen".
`OGRE_TAP_SCENE`/`OGRE_TAP_NOT_SCENE` remain native-only. Only the tap knobs are
JS-side; they drive the same `ogre_input_set` the keyboard does.


`OGRE_TEX_TRACE=1` prints the browser's `[GFX-TEXTRACE]` line for each textured
rectangle, and it takes the native renderer's `OGRE_TEX_TRACE_AFTER_MS` /
`OGRE_TEX_TRACE_MS` window (milliseconds since the runtime started). Without the
window a natural boot spends the 1500-line budget on the publisher stills before
the title, which is why the natural title's texture trace was not visible
(session 186).

`OGRE_SAVE=<url>` is the page's battery import (session 168): the image is
fetched, written to `/ogre/saves/ogrebattle64-us-rev1.bin` after the IDBFS load,
synced and the boot waits for it, so `[save] loaded /ogre/saves/...` appears in
the page log. See `docs/guides/web-probes.md` -> "Boot from a battery save".

`OGRE_FOG` works the same way. The browser performs the native fog/cloud
display-list repair (rewrites each stale-tile white-combiner rectangle to sample
its layer image from `D_801B80E0`) by default, and `?OGRE_FOG=0` disables it.
`OGRE_FOG_TRACE=1` and `OGRE_FOG_SUMMARY=1` log the repairs. `OGRE_FOG_SCALE` is
native-only: the browser always samples the game's own image (the native default
`100`), and the scratch-staged scaled copy is not implemented there.

`OGRE_TEXF` selects the browser's texture sampler. `rt64` (the default) ports
RT64's `TextureSampler.hlsli` into the fragment shader: the tile-window clamp,
the `masks`/`maskt` wrap and mirror, point/bilerp/average from the draw's
`G_TF_*`, RT64's default three-point filter, and `round(uv * 128) / 128` on the
interpolated coordinate. `1` (or `bilinear`) runs the same shader sampler with
true bilinear, and `gl` restores the fixed-function sampler this renderer used
before, which is the one-variable control for a sampler A/B. The filter is draw
state now, so a texture shared by a bilerp and a point draw is filtered per draw.
The `[GFX-SAMPLER]` page-log line counts the run's textured draws by filter,
mask and whether the tile asks for a `G_TX` shift the browser does not apply
(`textured draws=591 point=591 bilerp=0 average=0 masked=456 shifted=0
persp=0 nonpersp=0` on the forced title). `persp=` counts triangle draws whose
vertex clip `w`'s differ and `nonpersp=` counts draws with `G_TP_NONE`. It prints on the first textured batch and every 400 textured
draws, so a long screen still reports itself. `[GFX-FOG-DRAW]` states a repaired
fog group's size, filter, clamp and mask.

The browser attaches each colour image as an RGBA16F texture when the context
exposes `EXT_color_buffer_float`, and as RGBA8 otherwise. RT64's colour targets
are `R16G16B16A16_UNORM` in its default `internalColorFormat` (Automatic resolves
to High when the device reports `preferHDR`, which the native runs on this
machine do), so a stack of translucent draws quantizes once, when the framebuffer
is written back to RDRAM, rather than at every blend. WebGL2 has no 16-bit UNORM
colour attachment without `EXT_texture_norm16`, which Chromium does not expose,
so RGBA16F is the closest renderable format. `?OGRE_HPFB=0` forces RGBA8 for an
A/B, and the `[RENDERER] colour attachment:` page-log line says which one a run
used. The RDRAM writeback still converts to the RDP's RGBA5551 through RT64's
`Float4ToRGBA16` rule (8-bit rounding for RGB, the 16-bit `usesHDR` coverage test
for alpha) and an RGBA32 target still rounds through 8 bits.


## Mouse cursor controls

### The world map's mouse cursor (scene `0x05`)

The world map's cursor follows the pointer, and a left click confirms the
location under it. The cursor is a `Flama` sprite at screen pixels in the map
module's state object (`*(u32*)0x80197B18`): the state machine
`func_ovlM_8019AF0C` keeps `state+0x52`/`+0x54` and clamps them to its play area
(x `0x28..0x110`, y `0x28..0xC0`), and the scene hook's cursor draw
(`func_ovlM_801A103C`) reads the pair at `0x801A1C48`/`0x801A1C4C` and emits the
sprite there.

`app/src/map_cursor.cpp` samples `SDL_MOUSEMOTION`, aspect-fits the 320x240
framebuffer inside the drawable, and writes the pixel into that pair at the draw
site. The draw site is bank code, which is outside the mod hook map, so
`tools/map_cursor.py` inserts the call and `make bank-recomp` re-applies it.

A click does not move the cursor: it ORs the N64 `A` bit into controller 0 for a
few pad polls in `get_input`, the same path the keyboard and the live console's
`press` command use. The map's `A` selects the location under the cursor.

The pointer scrolls the map by pushing past the view's edge. The map's state
machine clamps the cursor to x `0x28..0x110`, y `0x28..0xC0`, so a pointer beyond
a bound cannot place the sprite there; instead a pointer within 24 pixels of a
bound holds the matching **D-pad** bit in `get_input`, which is what the map
scrolls its view with. The direction is computed from the pointer's pixel clamped
into the framebuffer, so a pointer in the pillarbox or in the black border of a
fullscreen window still scrolls.

Both cursors are off until the player turns on **SETTINGS > INPUT > MOUSE
ENABLED** (`Off` by default; `mouse = on` in `<config>/settings.cfg`). The
setting is the player-facing switch; the per-screen `OGRE_*` variables below
override it for one run, and `OGRE_MOUSE=off|on` sets the row itself.

| Variable | Effect |
|---|---|
| `MOUSE ENABLED` (SETTINGS, default `OFF`) | the player-facing switch for both cursors: the world map's and the mission field's, with the click and the edge scroll. `Off` is what every build before the row did |
| `OGRE_MOUSE=off\|on` | set the row for one run without the UI |
| `OGRE_MAP_CURSOR=1` / `=0` | force the map's cursor on / off for one run, whatever the row says (`off`, `false` and `no` also work for 0) |
| `OGRE_MAP_CURSOR_LOG=1` | print one `[mapcursor]` line on every change of the game's cursor position, the pointer position, the draw flag or the edge push, and one `[cursor] hidden/shown` line on every change of the operating system pointer |
| `OGRE_MAP_CURSOR_CONFIRM_POLLS=<n>` | how many pad polls a click holds `A` (default 8) |
| `OGRE_MAP_CURSOR_EDGE=<n>` | how close to a bound the pointer must be to scroll (default 24 pixels) |
| `OGRE_MAP_CURSOR_EDGE_FORCE=<mask>` | hold that raw D-pad mask (hex or decimal, e.g. `0x100` for right) as if the pointer were at that edge, with no mouse event. A measurement aid, so a scripted run can scroll with nobody at the mouse |
| `OGRE_CURSOR=0` | keep the operating system pointer visible over the game window (`off`, `false` and `no` also work). It is hidden while the pointer is over the **game** window, and shown again while the pointer is over the Esc overlay window or outside the game window |

The operating system pointer belongs to the whole application, not to one window:
`pump_sdl_events` owns the hide and show of it, since whoever hides SDL's single
cursor has to be the one that shows it again. The state is derived from
`SDL_GetMouseFocus()` and `overlay_visible()` rather than from ENTER/LEAVE
events, so a window that opens under a stationary pointer is handled too. The
close path restores the pointer before the process exits.

### The mission field's mouse cursor (scene `0x03`)

The mission field's cursor follows the pointer, and a left click is the game's
`A`. The cursor is two **f32 framebuffer pixels** at `state+0x08` (x) and
`state+0x0C` (y) in the mission field's state object, where
`state = *(u32*)0x801AB870 = 0x800E91D0` — a **fixed** address (in the main ELF's
BSS) that the mission's modules each hold as a pointer constant in their data
(record 7's `0x801AB870`, record 9's `0x80213690`, record 2's `0x8019E1B4`,
record 3's `0x801AB870`). Session 115 read the same object through
`*(0x80213690)` and recorded it as a heap pointer; it is fixed. The object is
re-laid-out per phase, so the hook is gated by its call site, not by the object's
contents.

`func_ovlN_801BE4E0` (bank unit N, record 7) is the mover. It reads the **held**
button word `*(0x800E8108)` (the base ELF fills that slot with `&D_800E79B0`)
and the D-pad masks of the input profile at `*(0x801F0CC0)`, integrates a
per-frame delta (a ramp of `±26` then `±8*counter`, divided by 128 and multiplied
by 32.0), stores the pair at `0x801BE974`/`0x801BE988`, and clamps it to x
40.0..280.0 and y 30.0..210.0 (`0x801BEB98`/`0x801BEBB8`,
`0x801BEBE0`/`0x801BEC00`).

**The mission's cursor is digital (D-pad) where the world map's is analog.** No
mission bank reads the stick; the map reads it at `*(0x800C47F0)+2`/`+3`.

**The cursor is also a servo the game runs continuously.** Over a played run the
pair moves 1-9 px (median 3.6) on nearly every frame with nothing held, from the
mover's own integration, its pull toward the screen centre, and the snap-to-unit
writers. So the mouse cannot simply follow whatever the game does — that locks it
out — and it cannot always overwrite the game either, because a command recentres
the camera and carries the cursor with it, which is what leaves the cursor on the
place that was just acted on. The arbitration is by explicit signal:

| the game moves the cursor when | log |
|---|---|
| a D-pad direction is held | `pad=1` |
| C-LEFT is held in a mode that centres (profile `+0x1C`, field mode `*(0x801F0E00)` < 2 or == 42) | `centre=1` |
| the mover integrated a delta on this call (`state+0x06`/`+0x07`) | `nudge=1` |
| the window after a click is still running | `yield=1` |

In all four cases the pointer **adopts** the game's position instead of writing;
otherwise it places the cursor at the pointer's pixel.

The two insertions are in the mover: `ogre_mission_cursor_note_move` at the
generated label `L_801BEC04` (the only point where the per-frame delta bytes still
hold this call's values — the mover zeroes them at `0x801BEC48`-`0x801BEC58`), and
`ogre_mission_cursor` at the epilogue `L_801BECC8`, which both of the mover's
paths reach, including the screen-centring branch at `0x801BE890`. The sites are
bank code, so `tools/mission_cursor.py` inserts both calls (it finds the unit that
defines `func_ovlN_801BE4E0`) and `make bank-recomp` re-applies them.

A click does not move the cursor: it ORs the N64 `A` bit into controller 0 for a
few pad polls in `get_input`, the same path the keyboard and the live console's
`press` command use. One click arms both the map's and the mission's confirm, and
each armed count is consumed on every poll whatever screen is up, so an `A` armed
on one screen cannot fire later on the other.

**The field's view scrolls when the pointer is close to a play-area edge.** The
camera pans with the cursor, not with a held direction: the mover converts the
held D-pad into the per-frame delta bytes `state+0x06`/`+0x07` (`0x801BE5A8`
`li $v1,26`, then the ramp at `0x801BE6D4`), and `func_ovlN_801BECF0` — called
right after the mover at `0x801AF130` — reads those same bytes and adds
`delta/128 * 8.5 * table[e]` to the eye x and the look-at x of the camera at
`*(u32*)0x8018F5AC` (`0x801BEE04`-`0x801BEE1C`), with the same for z
(`0x801BEE9C`-`0x801BEF5C`), and clamps the result to the map's world rect at
`0x801F0DD8`. It only runs while `*(0x801F3630)` is set, which the mover sets only
when the cursor pair actually changed on that call (`0x801BEC3C`-`0x801BEC70`), so
the pan is coupled to cursor movement. The pointer's own pixel is clamped by the
mover to 40..280 / 30..210, so a pointer past that bound cannot place the cursor
there and the intent arrives as a held direction instead: a pointer within
`OGRE_MISSION_CURSOR_EDGE` pixels (default 24) of a play-area bound holds the
matching D-pad bit, which the mover decodes through the profile `*(0x801F0CC0)`.
The masks this mode's profile uses are the N64 D-pad bits (right `0x100`, left
`0x200`, up `0x800`, down `0x400`), which the hook prints once per run beside
`hook active`. This is the world map's mechanism, and the arbitration already
adopts the game's cursor while a direction is held, so the push and the pointer
do not fight. Developer-confirmed: the camera could be moved around by moving the
cursor close to the edges (session 129).

| Variable | Effect |
|---|---|
| `OGRE_MISSION_CURSOR=1` / `=0` | force the mission's cursor on / off for one run, whatever the MOUSE ENABLED row says (`off`, `false` and `no` also work for 0) |
| `OGRE_MISSION_CURSOR_LOG=1` | print one `[missioncursor]` line on every change of the game's cursor position, the pointer position, the D-pad state or the camera, one line per edge push, one line per confirm poll, and one line per click |
| `OGRE_MISSION_CURSOR_CONFIRM_POLLS=<n>` | how many pad polls a click holds `A` (default 8) |
| `OGRE_MISSION_CURSOR_YIELD=<n>` | frames after a click during which the pointer adopts the game's cursor instead of placing it (default 15, ~0.25 s). It has to cover the camera coming to rest after a command; the cost is that the pointer does not respond during the window, so the player moves the mouse afterwards to re-sync it |
| `OGRE_MISSION_CURSOR_AT=<x>,<y>` | park the pointer at that framebuffer pixel **once**, with no mouse event, as if it had been moved there. A measurement aid, so a scripted run can place the cursor with nobody at the mouse. Do not run it while someone is testing with a real mouse: the parked pointer is what the placement uses |
| `OGRE_MISSION_CURSOR_EDGE=<n>` | how close to a play-area bound (40/280 x, 30/210 y) the pointer may be before it pushes that direction (default 24 px) |
| `OGRE_MISSION_CURSOR_EDGE_FORCE=<mask>` | hold that raw D-pad mask (hex or decimal, e.g. `0x100` for right) as if the pointer were at that edge, with no mouse event. A measurement aid, so a scripted run can hold a direction with nobody at the mouse |

The `[missioncursor]` line carries the field's camera as
`cam=<eye x>,<eye z>/<look x>,<look z>`. `*(u32*)0x8018F5AC` is the camera the
mover and `func_ovlA_801AAE30` both use, `+0x14` is the eye (its height is
`+0x18`) and `+0x20` the point it looks at, and `func_ovlN_801BECF0` moves both
to pan. `edge=` is the D-pad mask the pointer is currently pushing.

