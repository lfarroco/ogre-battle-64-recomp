# Session 227 handoff — the native build runs the audio task on the submitting thread

> **Summary.** Session 227 handoff — **the native runtime runs `M_AUDTASK` on the game thread that submits it, as the browser build has since session 205.** This is pull request 3 (`fix/native-audio-sync-task`, first numbered session 221 in its own branch) rebased onto `origin/main` `29d4436`. Upstream session 223 already removed the bring-up dummy reply on `0x800C49E8`, so the rebased change is the inline audio path only: `submit_rsp_task` in `patches/n64modernruntime-ob64.patch` loses its `#if defined(__EMSCRIPTEN__)` guard. With the dummy removed and the audio task on the SP task thread (upstream's current native path), the pull request's probe counted 350 of 4500 (`OGRE_SPEED=4`) and 98 of 2250 (`OGRE_TRACE_HOOKS=1`) audio-thread waits that returned before their own task finished, because `sp_complete()` posts the same `OS_EVENT_SP` message for graphics and audio tasks. With the task inline the count was 0 in every run. The rebased build boots to the title, submits audio tasks at the same rate, reaches mission scene `0x03` from the suspend save, and 10 of 10 trace-hooks boots ran 40 s with no audio bail and no crash. The title arrives about 0.4 s later at 1x.

Date: 2026-12-07 (the pull request's measurement date; rebased 2026-12-12).
Follows session 224 (`docs/HANDOFF-2026-12-09-session224.md`).

## Goal

Rebase pull request 3 onto upstream `main` (`29d4436`) and keep only the part
upstream does not already have.

## Result

`patches/n64modernruntime-ob64.patch` differs from `29d4436`'s patch in two
file blocks:

- `ultramodern/src/events.cpp`, `submit_rsp_task`: the inline `M_AUDTASK` path
  that session 205 added under `#if defined(__EMSCRIPTEN__)` now compiles in
  both builds. The task runs on the submitting game thread, and `sp_complete()`
  is queued after `run_task` returns. The comment names the game's audio
  handshake (below). `OGRE_AUDIO_INLINE=0` restores the task-thread path in
  both builds.
- `librecomp/src/rsp.cpp`: comment only. The comment on `rsp_task_mutex` says
  that audio tasks run on the submitting thread and njpeg tasks on the task
  thread. The mutex stays, because both microcodes share the DMEM image.

`ultramodern/src/mesgqueue.cpp` is upstream's (session 223), unchanged.

### Correction: upstream session 223 already removed the dummy reply

Pull request 3 deleted the `0x800C49E8` dummy reply in `do_recv`. Upstream
session 223 (`docs/HANDOFF-2026-12-09-session223.md`) removed the same block and
added the `pending_direct_sends_count` fast path, so the rebased branch carries
no `mesgqueue.cpp` change. The pull request's statement that the dummy put the
audio thread one reply ahead for the whole run (one `[dbg] audio-response` line
per run, every later wait early) agrees with session 223's trace.

Session 223's verification lists a `build-null` run with `OGRE_AUDIO_INLINE=0`
as "task-thread audio". In the native build at `29d4436` that knob is read only
inside `#if defined(__EMSCRIPTEN__)`, so both of session 223's native runs used
the task thread. The knob has an effect in the native build from this change on.

### Instruction-level evidence

From the disassembly comments in the generated `RecompiledFuncs/` C (no MIPS
objdump on this machine; the same instructions the pull request read with
rabbitizer from `build/ogrebattle64.elf`):

- `func_80080F78` stores the list pointer and size into `0x800C4B90` and
  `0x800C4B94` (`OSTask.data_ptr`/`data_size` of the task at `0x800C4B60`),
  forms `a1 = 0x800C4B90 - 0x40 = 0x800C4B50` (`0x80080FC8`), and calls
  `func_80093810` (`osSendMesg`) at `0x80080FD4` with `a2 = 1`. It then calls
  `func_800936E0` (`osRecvMesg`) at `0x80080FE8` with `a0 = 0x800C49E8`,
  `a1 = 0`, `a2 = 1`.
- `func_80089200` sets `s3 = 0x800E8B14` and `s4 = s3 + 0xA8 = 0x800E8BBC`
  (`0x80089208`-`0x8008921C`), receives a message on `s3` at `0x8008923C`,
  passes `msg + 0x10` (the `OSTask`) to `func_80093A00` and `func_80093C0C`
  (`0x800892B4`, `0x800892C0`), waits on `s4` with `osRecvMesg` at
  `0x800892D0`, and sends
  `*(msg + 0x54)` to `*(msg + 0x50)` at `0x80089318`-`0x80089324`. For the audio
  task `*(msg + 0x50)` is `0x800C49E8` (session 223's trace:
  `done_mq=0x800C49E8`).
- Every audio task's `data_ptr` is `0x80136110` (`[rsp] task type=2 ...
  data_ptr=0x80136110` in every run of this session).

The runtime side: `sp_complete()` posts `events_context.sp.mq`/`msg` for a
graphics task at `send_dl` (gfx thread) and for an audio task after `run_task`
(task thread), and `osSpGetStatus` always returns `SP_STATUS_HALTED`
(`librecomp/src/sp.cpp`). On the task thread a graphics completion can therefore
release `func_80089200`, and through it the audio thread, while the audio
microcode still reads `0x80136110`.

## Measurements carried from pull request 3

`probe220b` lived in a scratch copy of the `1f85c81` runtime only. It counted,
per audio task, whether the bytes at `data_ptr` changed between `run_task` entry
and exit (`changed`), and per return from `osRecvMesg(0x800C49E8)` whether the
number of finished audio tasks was below the number of waits (`before finish`)
and whether a submitted audio task had not finished (`in flight`). Boot runs, no
input, `OGRE_NO_AUDIO=1`, headless build, one game run at a time.

| run | build | tasks | changed | waits before finish | waits while in flight |
|---|---|---|---|---|---|
| `OGRE_SPEED=4`, 20 s | dummy, task thread | 4500 | 0 | 4500 | 4500 |
| `OGRE_SPEED=4`, 20 s | no dummy, inline | 4500 | 0 | 0 | 0 |
| `OGRE_SPEED=4`, 20 s | no dummy, task thread | 4500 | 0 | 350 | 350 |
| `OGRE_TRACE_HOOKS=1`, 40 s | dummy, task thread | 2250 | 0 | 2250 | 2250 |
| `OGRE_TRACE_HOOKS=1`, 40 s | no dummy, inline | 2250 | 0 | 0 | 0 |
| `OGRE_TRACE_HOOKS=1`, 40 s | no dummy, task thread | 2250 | 0 | 98 | 98 |
| trace hooks + 40 busy loops, run 1 | dummy, task thread | 1750 | 2 | 1750 | 354 |
| trace hooks + 40 busy loops, run 1 | no dummy, inline | 1250 | 0 | 0 | 0 |
| trace hooks + 40 busy loops, run 2 | dummy, task thread | 1500 | 4 | 1500 | 108 |
| trace hooks + 40 busy loops, run 2 | no dummy, inline | 2250 | 0 | 0 | 0 |

"No dummy, task thread" is `OGRE_AUDIO_INLINE=0` on the pull request's build,
which is the path upstream's native build runs at `29d4436`. It was measured on
the `1f85c81` runtime, before session 223's `pending_direct_sends_count` change;
the probe was not re-run on the rebased runtime. The busy-loop runs are 40 shell
loops on a 32-thread machine; their task counts are not comparable between
builds. A list rewritten mid-task (`changed`) was seen only with the dummy.

## Verification in this session

Rebased build: `build-null`-equivalent (`OGRE_USE_RT64=OFF`,
`OGRE_STATIC_SDL2=ON`, Release, clang-cl, Ninja) in
`debug/out/session227/pr3-build-null`. Every run: `OGRE_NO_AUDIO=1`,
`SDL_VIDEODRIVER=dummy`, a fresh `OGRE_PREF_DIR`, and the copied ROM deleted from
it afterwards.

| check | inline (default) | `OGRE_AUDIO_INLINE=0` |
|---|---|---|
| `OGRE_SCENE=title`, `OGRE_EXIT_AFTER_MS=20000`, `OGRE_RSP_TRACE=1`: exit, forced title, audio tasks | exit 0, title `id=0x0004` at 1386 ms, 1168 `task type 2 submitted` | exit 0, title at 1184 ms, 1167 |
| `[dbg] audio-response` lines | 0 | 0 |
| save route: title / `0x12` / `0x03` (ms) | 27103 / 30869 / 39404 | 26684 / 29369 / 37900 |
| 10 boots, `OGRE_TRACE_HOOKS=1 OGRE_SPEED=4 OGRE_EXIT_AFTER_MS=40000`, no forced scene | 10/10 exit 0, 10/10 title (7428-8340 ms), 0 `audio microcode bailed` or `Unhandled jump target` lines, 0 `crash report` | not run |

The save route was `OGRE_SAVE=<copy of assets/saves/suspend-mission1.sav>
OGRE_SAVE_RESET=1 OGRE_TAP_MS=1500
OGRE_TAP_SCENE_BUTTON="title:start:6,0x12:a:6,0x03:a:2" OGRE_SCENE_LOG=1`,
60 s. The pull request measured 26735 / 29452 / 37984 (task thread with the
dummy) and 27203 / 30919 / 39452 (inline) on the same route, and 1167 audio
tasks in 20 s at 1x in both builds.

The inline path reaches the title about 0.4 s later at 1x here and in the pull
request's three boot pairs (27.15-27.19 s against 26.72-26.77 s). The cause is
not established. The audio task now runs on the task manager's game thread, so
that thread holds the cooperative scheduler for the length of each task; that is
a candidate, not a measurement.

## Not tested

- The browser build (`make web`; AGENTS.md rule 15). This machine has no
  Emscripten SDK. For the browser the change removes a preprocessor guard
  around code it already compiled, and rewrites two comments.
- Audio output. Every run had `OGRE_NO_AUDIO=1`; the microcode ran, but no
  device played the buffers.
- The RT64 build, macOS and Linux.
- `probe220b` on the rebased runtime (see above).
- The `func_80087A90` audio bail of sessions 220 and 226. No run in this session
  or in the pull request produced it, so its link to the early wake is not
  proven.

## How it was built

- Worktree `debug/out/session227/pr3-wt` on branch
  `fix/native-audio-sync-task-v2` from `origin/main` (`29d4436`).
- Runtime: a clean clone of `tools/N64ModernRuntime` at `589bbf0` in
  `debug/out/session227/pr3-rt`, its submodules initialised from the main
  checkout's copies at their recorded commits, plus `29d4436`'s
  `patches/n64modernruntime-ob64.patch` and
  `patches/n64modernruntime-n64recomp.patch` applied with `git apply`. The three
  runtime files this change touches were byte-identical to the main checkout's
  synced runtime before the edit.
- The new patch is `29d4436`'s patch with the `librecomp/src/rsp.cpp` and
  `ultramodern/src/events.cpp` blocks replaced by `tools/patchcheck.py`'s
  `tree_changes()` output for the clone, so file order and every other block are
  unchanged. `git apply --check` passes on a fresh clone at `589bbf0`, the
  applied tree matches the build clone byte for byte, and `patchcheck`'s
  per-file comparison reports both runtime patches as describing the clone.
- Generated code (`RecompiledFuncs/`, `Bank*Funcs/`, `RspFuncs/`, `build/`,
  `app/src/bank_funcs.inc`), `tools/N64Recomp`, `tools/SDL2-static` and
  `tools/RT64/src/contrib` came from the main checkout through junctions or a
  copy. The change does not touch `config/`.
- Local only, not committed: `app/CMakeLists.txt` at `29d4436` passes
  `-include cstdlib` to rabbitizer under clang-cl, which fails
  (`no such file or directory: 'cstdlib'`). The `session-harness` branch guards
  it on `CMAKE_CXX_COMPILER_FRONTEND_VARIANT`; that guard was applied in the
  worktree for the build and reverted before the commit.

## Probes

None in this session. `probe220b` was the pull request's, in its scratch
runtime only.

## Files changed

- `patches/n64modernruntime-ob64.patch` — the inline audio path in both builds.
- `docs/guides/env-knobs.md` — `OGRE_AUDIO_INLINE=0` row.
- `docs/reference/runtime.md` — the audio task path.
- `docs/reference/addresses.tsv` — `0x80080F78`, `0x80089200`, `0x800C4B50`,
  `0x800E8BBC`, `0x80136110`.
- `PLAN.md`, `docs/DECISIONS.md`, `docs/STATUS-LOG.md`, this handoff, and the
  generated indexes from `make docs-index`.
