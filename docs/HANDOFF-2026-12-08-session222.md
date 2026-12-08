# Session 222 — Gate disabled function entry/return trace hooks with a load-and-branch fast path

> **Summary.** Session 222 handoff — **fast-path gating for `recomp_trace_entry` and `recomp_trace_return`, plus renderer entry-count sweep gating.** `PLAN.md` item 12(b) tracked the unconditional calls to `recomp_trace_entry` (5,316 sites) and `recomp_trace_return` (5,301 sites) emitted in every recompiled function. `tools/N64ModernRuntime/ultramodern/src/function_trace.cpp` now exports two `volatile uint8_t` flags (`recomp_trace_entry_active`, `recomp_trace_return_active`) initialized from the existing `OGRE_TRACE_HOOKS`/`OGRE_PROFILE`/`OGRE_COVER`/`OGRE_SCHED_TRACE`/`OGRE_DEBUG_TRACES` env gates and synchronized by `checkpoint_pause_begin()`, `checkpoint_pause_end()`, `debug_profile_start()`, and `debug_cover_start()`. Wrapper macros in `tools/N64ModernRuntime/N64Recomp/include/recomp.h` and `app/src/web_mod_recomp.h` guard both calls with `__builtin_expect(!!(flag), 0)`, turning each disabled hook into a 3-instruction `leaq`/`cmpb`/`jne` with the call block sunk out of line and requiring no N64Recomp codegen change. `app/src/renderer.cpp` also moves the 256-atomic `ultramodern::debug_total_entry_count()` sweep inside `if (dl_trace || dl_count_ <= 8)`. `patches/n64modernruntime-ob64.patch` and `patches/n64modernruntime-n64recomp.patch` are updated (`make patch-check` passes), and `build-app`/`build-null` pass stock, `OGRE_COVER=1`, `OGRE_PROFILE=1`, and live checkpoint `save`/`load` verification.

Date: 2026-12-08. Follows session 221 (`docs/HANDOFF-2026-12-07-session221.md`).

## Goal

Close `PLAN.md` item 12(b) from `docs/BACKLOG.md`: eliminate the unconditional out-of-line function calls for disabled `recomp_trace_entry` and `recomp_trace_return` hooks on every recompiled function entry and return, and clean up the remaining unconditional `debug_total_entry_count()` sweep in `app/src/renderer.cpp`.

## Result

### 1. Audit of `PLAN.md` item 12(a)

Commit `1f85c81` had already gated `[rsp]` per-task logging behind `OGRE_RSP_TRACE` (logging once per microcode type by default) in `app/src/rsp.cpp`, gated per-display-list `[renderer]` lines behind `OGRE_DL_TRACE` (first 8 lists only by default) in `app/src/renderer.cpp`, and cached the `getenv` calls in `app/src/bank_overlays.cpp`. One unconditional diagnostic cost remained in `app/src/renderer.cpp`: `ultramodern::debug_total_entry_count()` swept all 256 `entry_counts` atomics on every display list before checking `if (dl_trace || dl_count_ <= 8)`. That sweep is now inside the `if (dl_trace || dl_count_ <= 8)` block.

### 2. Load-and-branch fast path for `recomp_trace_entry` and `recomp_trace_return`

Instead of modifying `tools/N64Recomp/src/cgenerator.cpp` and regenerating all 5,316 functions, the fast-path check lives in the header macros included by every recompiled C unit (`RecompiledFuncs/*.c`, `Bank*Funcs/*.c`, and `app/src/web_mods/*.cpp`):

- `tools/N64ModernRuntime/ultramodern/src/function_trace.cpp` defines `extern "C" volatile uint8_t recomp_trace_entry_active` and `recomp_trace_return_active`.
- `sync_trace_active_flags()` sets `recomp_trace_entry_active` to `1` when `trace_hooks_enabled()` or `checkpoint_pause_on` is true, sets `recomp_trace_return_active` to `1` when `heavy_traces_enabled()` is true, and issues `std::atomic_thread_fence(std::memory_order_seq_cst)`.
- Static initialization calls `sync_trace_active_flags()` before `main()`. `checkpoint_pause_begin()` and `checkpoint_pause_end()` call `sync_trace_active_flags()` around the 50 ms thread-park window so checkpoints still park game threads when trace hooks are off. `debug_profile_start()` and `debug_cover_start()` also raise the active flags.
- `tools/N64ModernRuntime/N64Recomp/include/recomp.h` and `app/src/web_mod_recomp.h` wrap `recomp_trace_entry(...)` and `recomp_trace_return(...)` in `do { if (RECOMP_TRACE_UNLIKELY(recomp_trace_*_active)) { (recomp_trace_*)(...); } } while (0)`.

### 3. Instruction-level evidence (`_func_80070F14` in `build-app/ogrebattle64`)

Baseline (`otool -tvV build-app/ogrebattle64 -p _func_80070F14` before change):

```text
0000000100235cd7  movq   %rsi, %rbx
0000000100235cda  movq   %rdi, %r14
0000000100235cdd  movl   0xf8(%rsi), %ecx
0000000100235ce3  leaq   0x145abaa(%rip), %rdx   ## "func_80070F14"
0000000100235cea  movl   $0x80070f14, %esi
0000000100235cef  callq  _recomp_trace_entry
... (4 stores) ...
0000000100235d18  movl   $0xa39, %esi
0000000100235d1d  movq   %r14, %rdi
0000000100235d20  popq   %rbx
0000000100235d21  popq   %r14
0000000100235d23  popq   %rbp
0000000100235d24  jmp    _recomp_trace_return
```

After change (`otool -tvV build-app/ogrebattle64 -p _func_80070F14`):

```text
00000001002436d7  leaq   _recomp_trace_entry_active(%rip), %rax
00000001002436de  cmpb   $0x0, (%rax)
00000001002436e1  jne    0x100243716
00000001002436e3  movw   $0x1, 0xaede2(%rdi)
00000001002436ec  movq   $0x3, 0x10(%rsi)
00000001002436f4  movq   $-0x7ff50000, 0x8(%rsi)
00000001002436fc  movw   $0x3, 0xaede0(%rdi)
0000000100243705  leaq   _recomp_trace_return_active(%rip), %rax
000000010024370c  cmpb   $0x0, (%rax)
000000010024370f  jne    0x10024373b
0000000100243711  popq   %rbx
0000000100243712  popq   %r14
0000000100243714  popq   %rbp
0000000100243715  retq
```

Both disabled hooks execute 3 instructions (`leaq`, `cmpb`, `jne`) with the call setup and `callq`/`jmp` sunk to cold blocks (`0x100243716` and `0x10024373b`), and the fast path uses `%rdi`/`%rsi` directly without saving them to callee-saved registers.

## Files changed

| file | change |
|---|---|
| `tools/N64ModernRuntime/ultramodern/src/function_trace.cpp` (vendored, tracked via patch) | export `recomp_trace_entry_active` and `recomp_trace_return_active`, sync on startup, checkpoint pause/resume, and profile/cover start |
| `tools/N64ModernRuntime/N64Recomp/include/recomp.h` (vendored, tracked via patch) | add `RECOMP_TRACE_UNLIKELY` load-and-branch macros for `recomp_trace_entry` and `recomp_trace_return` |
| `patches/n64modernruntime-ob64.patch` | regenerated via `make patch-fix` |
| `patches/n64modernruntime-n64recomp.patch` | regenerated via `make patch-fix` |
| `app/src/web_mod_recomp.h` | mirror the `recomp_trace_entry` and `recomp_trace_return` load-and-branch macros for bundled wasm mods |
| `app/src/renderer.cpp` | move `ultramodern::debug_total_entry_count()` inside `if (dl_trace || dl_count_ <= 8)` |
| `docs/BACKLOG.md`, `PLAN.md`, `docs/STATUS-LOG.md`, `docs/DECISIONS.md`, `docs/HANDOFF-2026-12-08-session222.md` | update status and record the decision |

## Verification

- `make patch-check`: `PASS` on all tracked patches.
- `cmake --build build-app -j && cmake --build build-null -j`: both compile and link cleanly.
- `otool -tvV build-app/ogrebattle64 -p _func_80070F14`: verified 3-instruction load-and-branch on entry and return with cold call blocks sunk out of line.
- `build-null` stock run (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy OGRE_SCENE=title OGRE_SPEED=4 OGRE_EXIT_AFTER_MS=5000`): exit 0, 300+ display lists rendered, empty trace/call-chain dumps.
- `build-null` coverage run (`OGRE_COVER=1`, same args): exit 0, `[cover] 359 distinct recompiled function(s) entered (359/8192 table slots)`.
- `build-null` profile run (`OGRE_PROFILE=1`, same args): exit 0, per-second `[prof]` hot functions and `entries/s` reported, live call chains at exit depth 1–4.
- `build-null` checkpoint run (`OGRE_LIVE_CONSOLE=1 OGRE_CONSOLE_AT_MS=2500`, trace hooks off): exit 0, `save` parked 1 thread and wrote an 8.0M checkpoint, `load` parked 1 thread and restored `scene 0x0004 step=0`.
- `build-app` RT64/Metal run (`SDL_AUDIODRIVER=dummy OGRE_SCENE=title OGRE_SPEED=4 OGRE_EXIT_AFTER_MS=5000`): exit 0, `RT64 renderer initialized (api=3)`, `forced scene 0x04 is active`, display lists 1–8 logged.
- No temporary probes were added to generated code.
