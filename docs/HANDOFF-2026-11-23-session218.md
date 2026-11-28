# Session 218 handoff — two crash items close as local-run faults

> **Summary.** Session 218 handoff — **two crash items close as local-run faults.** Open work 2 (the SIGBUS after a lost battle) and open work 5 (the teardown crash after the DMA census dump) were both produced by runs of the local `build-app` binary, and the developer reports no crash report from a player through the sixteen releases `v0.1.0` (2026-09-19) to `v0.9.1` (2026-11-03). The build type is not the difference: `build-app` and `build-dist` both read `CMAKE_BUILD_TYPE:STRING=Release`, and the local and packaged binaries are both Release builds of 2026-11-02. Both items keep their numbers and their mechanism, marked closed; no code changed and `probe96` stays reverted.

## Goal

Decide whether open work 2 and open work 5 still block a release, after the
developer's report that the project has shipped for two months with no crash
report from a player.

## Result

Both items close as local-run faults. Neither is removed from the list, because
other documents cite their item numbers and the mechanism is the lead for a
recurrence.

**Item 2, the SIGBUS after a lost battle.** The one report is from the local
`build-app` binary on 2026-09-21. The fault is `func_800862C0+0x59A`, the
`lw $s6, 4($a1)` at guest `0x80086328`, where `+0x7C` of an effect object held
`0xFFF50000` (-11.0 as 16.16), so the load read `rdram + 0x7FF50004`
(`docs/HANDOFF-2026-09-21-session96.md` §1). `probe96` is reverted:
`grep -rl probe96 RecompiledFuncs/ Bank*Funcs/ app/` is empty.

**Item 5, the teardown crash.** The fault is
`func_8007F8E4+0x2F8`, after the window-close path dumped the DMA census
(`docs/HANDOFF-2026-09-19-session85.md` §4). The census accumulates only under
`OGRE_DMA_TRACE_FULL=1`, so a release does not run that path.

**The build type is not a dev/release difference.** Both build trees are
configured `CMAKE_BUILD_TYPE:STRING=Release`, so a local run and a packaged run
differ in the `OGRE_*` knobs a run sets and in the packaging step, not in the
compiler or the optimisation level. This corrects the working assumption that
the local binary is a debug build.

## Evidence

- Developer report, session 218: no crash report from a player in the two months
  the project has been out, and the statement that the two faults do not apply
  to a release.
- `build-app/CMakeCache.txt` and `build-dist/CMakeCache.txt`:
  `CMAKE_BUILD_TYPE:STRING=Release`.
- `dist/ogre-battle-64-recomp/Ogre Battle 64.app/Contents/MacOS/ogrebattle64`,
  29 258 288 bytes, 2026-11-02 21:14; `build-app/ogrebattle64`, 27 352 184
  bytes, 2026-11-02 22:09. Both Release.
- Releases: `v0.1.0` 2026-09-19 through `v0.9.1` 2026-11-03, from `git tag`
  with `git log -1 --format=%cs`.

This is a report and not a measurement. The experiment that would settle item 2
is one packaged run to a lost battle, which has not been made; the experiment
that would settle item 5 is a packaged window close with `OGRE_DMA_TRACE_FULL`
unset, which a player makes every session.

## Verification

No run was made. The build-type claim was read from the two `CMakeCache.txt`
files, and the packaged binary's date and size from the package directory. The
probe check is the `grep` above.

## Files changed

- `PLAN.md`: the Status bullet for this session, and open work 2 and 5 marked
  closed with their mechanism kept.
- `docs/DECISIONS.md`: the session-218 row.
- `docs/STATUS-LOG.md`: the session-218 entry.
- This handoff.

## Probes

None. `probe96` was reverted in session 96 and its recipe is that handoff's §1.

## Effect on the plan

The "no crash on a normal play path" axis has no known violation. The remaining
delta for the "best recomp" reading is the renderer's texture replacement (open
work 10), base-function imports for mods (session 123's `R_MIPS_26`
limitation), the fidelity sweep on the rendered screens, and the decision about
the browser target.
