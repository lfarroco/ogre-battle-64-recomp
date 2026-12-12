# Session 230 handoff — both builds swap each stereo pair before playback

> **Summary.** Session 230 handoff — **both builds swap each stereo pair before playback.** The AI's left sample is the upper halfword of each 32-bit word, RDRAM holds words in host order, and so the first host `int16` of each pair is the right sample. `queue_audio_samples` in `app/src/sdl_platform.cpp` and `app/src/web_platform.cpp` passed the pairs through, so both builds played the channels reversed. `OGRE_AUDIO_SWAP=0` restores the old order for a listening check, which the developer runs in a play test. The session also measured the mission-scene audio shortfall from session 229 again: it follows host load and is not a port defect.

## Goal

Fix the findings of session 229's audio capture (`docs/HANDOFF-2026-12-12-session229.md`
on `feat/audio-capture`): the stereo order and the mission scene's low audio
production.

## Stereo order

The evidence is the word layout and another port on the same runtime:

- The AI reads 32-bit words with the left sample in the upper halfword.
- RDRAM holds words in host order. AGENTS.md rule 6 gives logical bytes at
  `addr ^ 3`, so the logical halfword at `addr` (left) sits at host `addr + 2`,
  and the host `int16` at `addr` is the right sample.
- Zelda64Recomp's `queue_samples` (`src/main/main.cpp`, `dev` branch) swaps each
  pair, with a comment that the swap corrects for the address XOR of the
  endianness handling.
- The game's output is stereo: in a title capture, left and right differ in 95%
  of the frames. The order is audible.

Changes:

- `app/src/sdl_platform.cpp` `queue_audio_samples`: always writes a scratch
  buffer, swapping each pair and applying the SOUNDS/VOLUME gain. The scratch
  buffer was already used below 100% gain, because `samples` points into RDRAM.
- `app/src/web_platform.cpp` `queue_audio_samples`: writes the pair swapped into
  the worklet's ring. The worklet (`app/web/audio-worklet.js`) plays `ring[base]`
  as left and is unchanged.
- `OGRE_AUDIO_SWAP=0` (also `off`, `false`, `no`) keeps the RDRAM order in both
  builds. The browser takes it from the query string.

Not yet confirmed by ear. The developer listens in a play test, with
`OGRE_AUDIO_SWAP=0` as the comparison.

## The mission-scene audio shortfall is host load

Session 229 measured scene `0x03` at 0.915 of real time on the suspend-save route
with `OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1`. This session ran the route 12 times,
interleaving three builds so a load on the host hits each the same way (75 s
each, `OGRE_NO_AUDIO=1`, headless):

| round | `main` runtime | PR #3 runtime, inline | PR #3 runtime, `OGRE_AUDIO_INLINE=0` |
|---|---|---|---|
| 1 | 0.967 | 1.000 | 1.000 |
| 2 | 1.000 | 0.627 (mission reached at 47.9 s) | 0.971 (at 41.8 s) |
| 3 | 0.997 | 1.000 | 1.000 |
| 4 | 0.998 | 1.000 | 1.000 |

Nine runs read 0.997-1.000. The three low runs are in all three builds, and the
lowest reached the mission about 8 s later than the others (37.9-39.6 s). An
earlier pair on the `main`-runtime build read 0.82 with the mission reached late
and 1.0 on time. The shortfall follows host load, which slows the whole run, and
not the mission scene or the audio path. No change was made for it.

## Verification

- `build-null` equivalent (clang-cl, Release, with the local CMake guard from
  `fix/windows-build-and-tools`) compiles and links with the swap.
- Not run: the output-device path. Every run sets `OGRE_NO_AUDIO=1` (rule 14),
  so no run here reaches the swap; the developer's play test does.
- Not run: `make web` (no Emscripten SDK on this machine). `web_platform.cpp`
  gained `#include <cstdlib>` for `getenv`.

## Files

- `app/src/sdl_platform.cpp`, `app/src/web_platform.cpp`.
- `docs/guides/env-knobs.md` (`OGRE_AUDIO_SWAP`), `docs/DECISIONS.md`, `PLAN.md`,
  `docs/README.md`, this handoff.

No probes.
