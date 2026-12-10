---
name: ogre-session-close
description: Run pre-commit verification, update documentation and address registry, and leave the Ogre Battle 64 repository clean before pushing.
---

# Ogre Battle 64 Session Close

## 1. Revert Temporary Probes

If any temporary probe was added to generated C (`RecompiledFuncs/*.c`, `Bank*Funcs/*.c`) or `app/`, revert generated code and verify zero probe tags remain (Rule 6):

```sh
make bank-recomp && make recomp
grep -rl "<probe_tag>" RecompiledFuncs/ Bank*Funcs/ app/
```

The `grep` must return empty. Rebuild `build-null` and `build-app` (and `EM_CACHE=/Users/momo/dev/ogre/.emcache make web` if any shared or web file changed).

## 2. Update Documentation and Address Registry

Keep durable facts in the reference layer, not only in a handoff (Rule 10):

- Add newly verified guest addresses to `docs/reference/addresses.tsv` and document the mechanism on the owning page (`docs/reference/`, `docs/scenes.md`, `docs/symbols.md`).
- Regenerate the doc tables and indexes:

```sh
make docs-index
```

- Update `docs/BACKLOG.md` for closed, added, or changed backlog items.
- Update `PLAN.md` (**Status** and **Open work** lists).
- Add or update `docs/DECISIONS.md` when an architectural or build choice was made.
- Write `docs/HANDOFF-YYYY-MM-DD-sessionN.md` with: goal, result, instruction-level evidence, verification commands run, files changed, and probes reverted.

## 3. Run Pre-Commit Checks

Run the preflight gate:

```sh
make preflight
```

If shared or browser files changed, also verify the Emscripten build:

```sh
EM_CACHE=/Users/momo/dev/ogre/.emcache make web
```

If any file in `tools/RT64` or another patched submodule was edited, sync and verify patches:

```sh
make patch-fix && make patch-check
```

## 4. Verify Repository Cleanliness

Inspect the working tree before committing:

```sh
git status --short
git diff --stat
```

Confirm:
- Only intended source, config, and documentation files are modified or untracked.
- No ROM dumps (`assets/ogre64.z64`), extracted assets, screenshots, or scratch binaries are staged.
- No changes inside `tools/` submodules (`tools/RT64`, `tools/N64Recomp`, `tools/N64ModernRuntime`, `tools/RecompFrontend`) are staged.

## 5. Commit Message Style

Write a concise, technical commit message in plain English (`AGENTS.md` writing style):

- Imperative subject line naming the subsystem and concrete change.
- Body bullets stating the mechanism, affected addresses or files, and verification run.
- No filler phrases or contrast mannerisms.
