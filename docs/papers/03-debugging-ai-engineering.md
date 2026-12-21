---
paper: 3
order: 3
status: published
date: 2026-12-20
title: Debugging Methodology and Multi-Session Human–AI Engineering
subtitle: Emulator-first faithfulness checks, custom diagnostic tooling, and how 230+ AI-driven sessions stayed coherent.
summary: Engineering methodology learned across 230+ sessions of agent-driven recompilation: the five faithfulness checks, reusable offline and live diagnostic tools, hotkey-armed captures, experimental isolation, and the three-layer in-repo documentation system.
---

# Debugging Methodology and Multi-Session Human–AI Engineering

## Abstract

*Ogre Battle 64* was statically recompiled across more than 230 development sessions, largely written by AI models working with one human developer. Across that span, repeated stalls came from four methodological failures: inferring game intent from assembly, trusting port output as evidence of retail behaviour, parsing multi-megabyte logs to locate a single failing frame, and losing verified facts between sessions.

This paper records the debugging practices, diagnostic tooling, and documentation architecture codified in [`AGENTS.md`](../../AGENTS.md) and [`docs/guides/emulator-first.md`](../guides/emulator-first.md) that turned repeated stalls into repeatable engineering loops.

---

## 1. Emulator-First Debugging and the Five Faithfulness Checks

### The failure mode: reading port output as retail truth

Sessions 60–63 spent four sessions investigating broken unit sprites on the world map (scene `0x05`). Those sessions decoded the port's display lists, noticed a `144×23` rectangle sampling a `7×10` window and a zeroed texture buffer, concluded the game's own data was unusual, and wrote a script patching generated C constants so the picture looked better.

None of that addressed the cause. In session 65, checking the linker layout showed that bank unit M's `.data` labels were linked 8 bytes high, so every sprite descriptor was read one entry late.

An emulator never asks what a game meant by a display list; it executes the game's instructions and runs a faithful RDP over the result. A display list or buffer produced by a static recompilation port is evidence about the port alone until faithfulness is established.

### The five faithfulness checks

Before theorizing about game logic or patching code, [`docs/guides/emulator-first.md`](../guides/emulator-first.md) mandates five cheap checks that partition any discrepancy into recompiler, ucode dispatch, renderer, RDRAM contents, or game state:

| # | Question | Tool / Check | Failure Class Caught |
|---|---|---|---|
| 1 | **Which GBI did this list get?** | `OGRE_DL_TRACE=1` + XXH3-64 hash of ucode text/data against RT64's database | Decoding an S2DEX2 list as F3DEX2 (`OGRE_DL_DECODE` assumes F3DEX2 and prints plausible wrong geometry; session 50–51). |
| 2 | **Did an RSP task go missing?** | `tools/runlog.py <run.log> --check` | Non-gfx tasks swallowed by the RSP stub (produces zero output silently). |
| 3 | **Is the code the code we compiled?** | `tools/rdram.py <dump> banks` and `make midfunc` | Wrong streamed overlay resident in a shared RAM window, or a prologue-less merged tail. |
| 4 | **Are the bytes what hardware would have?** | Independent offline decode (`tools/ogrelz.py`), verifying the token stream ends on the declared payload boundary (`consumed == payload`) | Subtle decompressor or asset-loader bugs (verified 13/13 on map assets, session 64). |
| 5 | **Is the recompiler faithful at this call?** | Compare generated C at the `jal`, `objdump -d` of the bank ELF, and raw ROM bytes | Misreading N64Recomp's dead-code delay-slot copy after `goto after_N` (session 62 built a theory on a false claim that delay slots ran twice). |

When those five checks pass and a question remains, the next step is borrowing ground truth from a reference emulator (RetroArch with Mupen64Plus-Next or ParaLLEl-N64) — either by extracting RDRAM from a savestate to diff at the exact guest address, or by checking per-game workarounds already documented in `GLideN64` and `mupen64plus-rsp-hle`.

---

## 2. Diagnostic Tooling

Early sessions wrote throwaway Python scripts and parsed huge stdout logs to answer recurring questions. By session 46, replacing one-off scripts with a permanent diagnostic toolkit cut investigation time from hours to seconds ([`docs/guides/diagnostics.md`](../guides/diagnostics.md)).

### Offline inspection tools

| Tool | Runtime | Question Answered |
|---|---|---|
| [`tools/runlog.py`](../../tools/runlog.py) | < 1 s | Summarizes scene timeline, RSP tasks by type, bank loads, and stubbed tasks (`--check` exits non-zero on failure). |
| [`tools/guestmap.py`](../../tools/guestmap.py) | < 1 s | Maps ROM <-> VRAM, owning bank unit, function-entry validity, and overlapping records at that RAM address. |
| [`tools/rdram.py`](../../tools/rdram.py) | < 1 s | Reads words/halfwords/bytes/strings, renders N64 textures, diffs two dumps by module, and reports which bank is resident in each window (`banks`). Auto-detects ROM vs host byte order by counting `jr $ra` (`03E00008` vs `0800E003`) in the first MiB (session 226). |
| [`tools/scenemap.py`](../../tools/scenemap.py) | ~3 s | Enumerates all 25 scene descriptors, all 39 writers of `D_800C4C26`, and the 1,693-entry step table from the ROM alone. |
| [`tools/arenamap.py`](../../tools/arenamap.py) | ~10 s | Extracts every streamed bank's ROM range, RAM base, code/data split, and BSS from the icache/dcache loader brackets (`--verify`, `--coverage`). |
| [`tools/stubmap.py`](../../tools/stubmap.py) | ~3 s | Distinguishes real missing function entries from body interiors and cross-bank candidates (`report --strict`). |
| [`tools/audiocheck.py`](../../tools/audiocheck.py) | < 1 s | Measures clicks, gaps, clipping, and stereo channel differences on `OGRE_AUDIO_CAPTURE` WAV dumps. |

### Ground-truth frame capture

OS-level `screencapture` proved unreliable for renderer debugging: on a locked or asleep display, macOS returns the last frame the window server committed, which can be seconds old (leading session 26 to misdiagnose a working renderer as a black window). Instead, the port reads directly off the GPU pipeline:

- `OGRE_CAPTURE_PRESENT` dumps the presented swap-chain texture (`.ppm`).
- `OGRE_CAPTURE_TARGET` dumps the VI-sampled render target before presentation, separating "the RDP did not draw" from "the presenter dropped it".
- `tools/intro_capture.py` captures synchronized time series on native and browser builds; `tools/web_frame_cmp.py` compares a browser canvas PNG against an `OGRE_CAPTURE_TARGET` `.bin` capture with per-channel differences and `--shift-search` alignment.

### Live console and thread-parked checkpoints

An exit RDRAM dump (`OGRE_DUMP_RDRAM`) is almost always taken at the wrong instant — either after the failing state has been overwritten or before it was allocated. Two live runtime tools solved this:

1. **Live console (`OGRE_LIVE_CONSOLE=1`)**: watches a command file (`/tmp/ogre-console.txt`) or hotkeys `1..9` to inspect memory (`r`, `d`, `f`, `k`), print the active scene/descriptor/step (`c`), or dump 8 MiB of RDRAM (`dump`) at the exact moment a state occurs.
2. **Thread-parked checkpoints (`save` / `load`, session 58)**: replaying a 45-second opening sequence for every experiment was the slowest part of debugging. Because N64 threads map 1:1 to native host threads, dumping RDRAM while game threads ran produced torn images whose own checksums failed. Wrapping `save` and `load` in `ultramodern::checkpoint_pause_begin()` / `checkpoint_pause_end()` parks all recompiled threads at function-entry boundaries, saves both the 8 MiB RDRAM image and the runtime's overlay function map (RDRAM alone would restore data under a later bank's function pointers), and verifies an FNV-1a hash of the running binary on restore.

### Hotkey-armed, self-stopping captures

In session 130, scripting button taps to reach a mid-game cutscene failed twice: with tracing enabled, 70 seconds of wall clock produced only 5.9 seconds of game time, so timed taps landed in the wrong scene. The developer reached the bug in one try from a battery save.

That session established the instrumentation pattern for played-state bugs (`OGRE_TEX_TRACE_KEY`, `OGRE_RAM_KEY`):

- **A single key arms the capture**, and a fixed window (`OGRE_TEX_TRACE_MS`) closes it automatically — capturing one failing frame and a second of context (avoiding the 7.6 MB log an unstopped capture produced in session 130).
- **Captures write directly to files on disk** (`ram-<n>.bin` and `.txt` with per-slot summaries), so nothing is ever copy-pasted from a terminal.
- **Deduplicate and filter at the source** (`OGRE_TEX_TRACE_IMAGES` logs each bound image once with a nonzero-byte count).
- **Bracket the transition**: press once before the bad pose/transition and once after, settling "empty from the start" versus "emptied later" in a single play session.

---

## 3. Experimental Discipline

Four standing rules in [`AGENTS.md`](../../AGENTS.md) prevented false conclusions during debugging:

1. **Isolate one variable per A/B experiment (Rule 5).** Poking `D_8018F1C0` at scene `0x02` to test scene `0x0D`'s engine selector also changed scene `0x02`'s loader, which reads the same word. The resulting crash came from scene `0x02`'s loader. Changing one branch in isolation produced a clean signal.
2. **Do not fabricate state to get past a crash (Rule 7).** Inventing a buffer, flag, or fallback branch hides the real fault and diverges from retail. A repair is valid only when it reproduces what the game's own code or hardware does.
3. **Tag probes, regenerate to revert, and prove the revert (Rule 6).** Every temporary instrumentation edit carries a unique tag (`// probeN`), is reverted by regenerating (`make recomp && make bank-recomp`), and is verified absent with `grep -rl probeN`.
4. **Know your profiler's semantics (sessions 112, 115).** `OGRE_PROFILE=1` records `last_func_vram[tid]` on function entry and does not restore it on return, so it reports the most recently entered leaf; host stack sampling (`sample`) locates the actual hot loop.

---

## 4. Sustaining Context Across 230+ Human–AI Sessions

An AI agent starts every session with a blank context window. Without deliberate external memory, session 150 repeats mistakes already solved in session 42, or builds on an outdated handoff claim. Three structures kept the repository coherent across 230+ sessions.

### 4.1 `AGENTS.md` as an executable failure log

Every rule in [`AGENTS.md`](../../AGENTS.md) was added after a concrete multi-session setback:

- Rule 1 (ask the developer what a scene should display) came from sessions 40–42 misclassifying the New Game sequence as an attract loop.
- Rule 2 (verify handoffs at instruction level) came from repeated propagation of unverified guesses.
- Rule 4 (check mis-binding before blaming game logic) came from session 45 spending five sessions on a cross-bank call that `rdram.py banks` answers in seconds.
- Rule 8 (emulator-first faithfulness checks) came from sessions 60–63 patching generated C for a linker-offset bug.
- Rules 11–12 (do not drive the game yourself; arm captures with a hotkey) came from session 130's failed tap schedules.

Storing the specific failure alongside each rule makes the constraint concrete enough for a fresh agent session to follow.

### 4.2 Human-as-oracle division of labor

The workflow split responsibilities along comparative advantage:

- **The developer** acts as the oracle for game intent (what a screen should show, whether a sequence is a cutscene or a menu, what retail hardware does), drives the game to mid-campaign states, supplies battery saves (`OGRE_SAVE=<path>`), and triggers hotkey captures.
- **Agents** perform offline disassembly and static analysis, build reusable diagnostic tools, run isolated A/B checks on short boot/save routes, and maintain the build, patches, and documentation.

### 4.3 Three-layer in-repo documentation with automated checks

By session 217, facts scattered across 200+ chronological handoffs were hard to find and easy to contradict. An external wiki was rejected because a separate git repository is invisible to `git clone`, `grep`, and `git log -- docs`, and cannot land atomically with a code commit.

Instead, the repository uses three layers under `docs/` enforced by [`tools/docindex.py`](../../tools/docindex.py) (`make docs-index && make docs-check`):

| Layer | Location | Mutability | Role |
|---|---|---|---|
| **Reference** | `docs/reference/*.md`, `docs/reference/addresses.tsv`, `docs/scenes.md`, `docs/symbols.md` | Edited in place | Canonical facts and the 236-row guest address registry; one home per fact. |
| **Guides** | `docs/guides/*.md` | Edited in place | Build steps, environment knobs, diagnostics, and renderer design. |
| **Log** | `docs/HANDOFF-*.md`, `docs/DECISIONS.md`, `docs/STATUS-LOG.md` | Append-only | Per-session evidence, measurements, and durable decision reasoning. |

`tools/docindex.py` renders `docs/reference/addresses.tsv` directly into the reference pages, regenerates `docs/README.md` and `docs/reference/README.md`, and fails `make docs-check` if any relative markdown link breaks, if an address is registered with conflicting names for the same kind, or if a generated block is stale.

---

## 5. Engineering Takeaways

1. **Prove the measurement chain before theorizing.** Whether debugging a static recompilation, a compiler, or a distributed system, verifying that your decoder, profiler, and capture tool are faithful avoids multi-day detours on phantom bugs.
2. **Invest in small, composable inspection tools early.** Focused offline and live stdlib Python scripts (`rdram.py`, `runlog.py`, `scenemap.py`, `arenamap.py`) paid back their writing cost dozens of times over across 200+ sessions.
3. **Keep institutional memory in the repository and test it in CI.** A three-layer doc structure with a machine-checked address registry and link validator scales human and AI collaboration far better than append-only notes or an external wiki.
4. **Codify failures into concrete rules.** Operational rules anchored to real incidents and exact tool commands prevent recurring failure modes without slowing down normal work.

---

## References

- [`AGENTS.md`](../../AGENTS.md) — Operational rules and verified-facts contract
- [`docs/guides/emulator-first.md`](../guides/emulator-first.md) — The five faithfulness checks and reference-emulator workflow
- [`docs/guides/diagnostics.md`](../guides/diagnostics.md) — Capture recipes, live console, checkpoints, and offline tools
- [`docs/reference/README.md`](../reference/README.md) — Reference layer overview and address registry
- [`tools/docindex.py`](../../tools/docindex.py) — Reference index generator and documentation integrity checker
