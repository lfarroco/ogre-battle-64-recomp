# Session 223 — Remove obsolete `0x800C49E8` audio auto-response shim (`PLAN.md` item 12 closed)

> **Summary.** Session 223 handoff — **removed the `0x800C49E8` audio auto-response shim and closed `PLAN.md` item 12.** Runtime tracing (`OGRE_DEBUG_TRACES=1`) corrected the earlier assumption from sessions 15/75/117: the game never calls `osSetEventMesg(OS_EVENT_AI, ...)`, and `0x800C49E8` is the audio RSP task's `done_mq` (`osSpTaskStartGo`, `task=0x800C4B60`, `type=2`, `ucode=0x8009E050`), which Thread 18 already completes when `OS_EVENT_SP` fires. The bring-up shim in `tools/N64ModernRuntime/ultramodern/src/mesgqueue.cpp` fired when Thread 3 blocked on `0x800C49E8` before the first audio task finished, injecting a spurious message ahead of the real `OS_EVENT_SP` completion. Removing the shim and adding an atomic empty check (`pending_direct_sends_count`) to `deliver_pending_direct_sends()` eliminates both the spurious wake and the per-message-call mutex/vector overhead (session 117 audit items 9, 10, 17). Also verified that `Makefile`, `tools/smoke-dist.sh`, and `.github/workflows/` do not parse `[rsp]` or per-display-list `[renderer]` lines, closing `PLAN.md` item 12 completely.

Date: 2026-12-09. Follows session 222 (`docs/HANDOFF-2026-12-08-session222.md`).

## Goal

Close `PLAN.md` item 12(a) and 12(c) from `docs/BACKLOG.md`: remove the `0x800C49E8` audio auto-response shim in `mesgqueue.cpp` and verify whether `make smoke`, `tools/smoke-dist.sh`, or CI workflows depend on the gated `[rsp]`/`[renderer]` log lines.

## Result

### 1. Correction of previous handoffs (sessions 15, 75, 76, 117)

Sessions 15, 75, 76, and 117 described `0x800C49E8` as an `OS_EVENT_AI` wait queue requiring synthetic `OS_EVENT_AI` delivery on buffer drain. Runtime trace (`OGRE_DEBUG_TRACES=1` on `build-null`) shows:

- `osSetEventMesg` is called only for `event=4` (`OS_EVENT_SP`, `mq=0x800E8BBC`), `event=9` (`OS_EVENT_DP`, `mq=0x800E8BF4`), `event=14` (`OS_EVENT_PRENMI`, `mq=0x800E8B84`), and `event=5` (`OS_EVENT_SI`, `mq=0x800E9B88`). `OS_EVENT_AI` (`event=6`) is never registered.
- At `T=43`, Thread 3 creates `mq=0x800C49E8` (`count=1`).
- At `T=45`, Thread 18 submits `osSpTaskStartGo(task=0x800C4B60 type=2 ucode=0x8009E050 done_mq=0x800C49E8 done_msg=0x0)` and blocks on `0x800E8BBC` (`OS_EVENT_SP`).
- Thread 3 then blocks on `0x800C49E8`. The bring-up shim immediately queued a dummy message to `0x800C49E8` before `sp_complete()` delivered `OS_EVENT_SP`, leaving `0x800C49E8` one message ahead of the audio task stream.

### 2. Code changes

- `tools/N64ModernRuntime/ultramodern/src/mesgqueue.cpp`:
  - Removed the `if (mq_ == (PTR(OSMesgQueue))(int32_t)0x800C49E8)` auto-response block in `do_recv()`.
  - Added `static std::atomic<size_t> pending_direct_sends_count{0}` so `deliver_pending_direct_sends()` returns on a single relaxed atomic load when empty, skipping the mutex lock and two `std::vector` constructions on every `osSendMesg`/`osJamMesg`/`osRecvMesg` (session 117 audit item 17).
- `patches/n64modernruntime-ob64.patch`: regenerated via `make patch-fix`.

### 3. Verification of `PLAN.md` item 12(a)

`grep -rn 'runlog\|OGRE_RSP_TRACE\|OGRE_DL_TRACE' Makefile tools/smoke-dist.sh .github/workflows/` returned zero matches. `tools/smoke-dist.sh` checks only `OGRE_SMOKE=1` and `OGRE_CRASH_TEST=segv`. Item 12(a) needs no script changes.

## Files changed

| file | change |
|---|---|
| `tools/N64ModernRuntime/ultramodern/src/mesgqueue.cpp` (vendored, tracked via patch) | remove `0x800C49E8` auto-response shim in `do_recv()`; add `pending_direct_sends_count` fast path in `deliver_pending_direct_sends()` |
| `patches/n64modernruntime-ob64.patch` | regenerated via `make patch-fix` |
| `docs/BACKLOG.md`, `PLAN.md`, `docs/STATUS-LOG.md`, `docs/DECISIONS.md`, `docs/HANDOFF-2026-12-09-session223.md` | close `PLAN.md` item 12 and record the correction |

## Verification

- `make patch-check`: `PASS` on all tracked patches.
- `cmake --build build-app -j && cmake --build build-null -j`: both clean.
- `build-null` default audio (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy OGRE_SCENE=title OGRE_SPEED=4 OGRE_EXIT_AFTER_MS=5000 OGRE_RSP_TRACE=1`): exit 0, 250 audio microcode tasks submitted and completed, 0 `[dbg]` lines.
- `build-null` task-thread audio (`OGRE_AUDIO_INLINE=0`, same args): exit 0, 245 audio microcode tasks submitted and completed, 0 `[dbg]` lines.
- `build-app` RT64/Metal (`SDL_AUDIODRIVER=dummy OGRE_SCENE=title OGRE_SPEED=4 OGRE_EXIT_AFTER_MS=5000`): exit 0, `forced scene 0x04 is active`, 0 `[dbg]` lines.
- No temporary probes were added to generated code.
