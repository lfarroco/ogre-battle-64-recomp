# Session 229 handoff — the game's audio can be captured and checked without an output device

> **Summary.** Session 229 handoff — **the game's audio can be captured and checked without an output device.** `OGRE_AUDIO_CAPTURE=<path.wav>` writes every AI buffer to a WAV file, left channel first, before the SOUNDS/VOLUME gain and before the device check, so it works under `OGRE_NO_AUDIO=1`. A `.idx` file next to it records each buffer's wall-clock time and scene. `OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1` makes a deviceless run report the queue depth an output device would have. `tools/audiocheck.py` measures a capture and `--check` turns it into an assertion. Two findings: stereo is probably reversed in both builds, and the mission scene produces 0.915 of real time.

## Goal

Before this session no run checked the game's audio. Every run sets
`OGRE_NO_AUDIO=1` (AGENTS.md rule 14). `queue_audio_samples` returned before
touching the samples when no device was open, so they were discarded. The
browser probe `debug/probes/audio.cjs` measures levels only.

## Result

### The capture

`app/src/audio_capture.cpp` is called from `queue_audio_samples`
(`app/src/sdl_platform.cpp`) ahead of the device check and the gain.

- WAV: 16-bit stereo PCM at the AI rate. The header is rewritten and the file
  flushed after every buffer, so `OGRE_EXIT_AFTER_MS` (which leaves through
  `_exit`) and a crash still leave a readable file.
- Index `<path.wav>.idx`: `frame_offset frames t_ms scene` per buffer, plus
  `rate <hz>` lines. A rate change is logged; the header keeps the first rate.
- Channel order: the AI reads 32-bit words with the left sample in the upper
  halfword. RDRAM holds the words in host order (AGENTS.md rule 6: words are
  little-endian and logical bytes sit at `addr ^ 3`, so logical halfwords sit at
  `addr ^ 2`), and the first host `int16` of each pair is the right sample. The capture swaps each pair. Zelda64Recomp's
  `queue_samples` (`src/main/main.cpp`, `dev` branch) swaps the same way; its
  comment says the swap corrects for the address XOR of the endianness
  handling.

### The device model

With no output device `get_audio_frames_remaining` returned 0, so `osAiGetLength`
reported an empty queue and `audio_dma_busy()` never read busy. The game then
produces more audio than real time. `OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1` keeps a
modelled queue: each buffer adds its samples, and the queue drains at the AI
rate in wall-clock time. It is opt-in because it changes deviceless pacing, which
every existing test was recorded with.

### `tools/audiocheck.py`

Standard library only. It reports frames, seconds, wall seconds, production
(audio seconds over wall seconds), buffer sizes, the longest gap between
buffers, RMS, peak, DC, clipping runs, buffer-boundary clicks, silence, the
longest silence, the stereo fraction, and per-scene seconds/RMS/peak/silence.
`--check` with `--expect-sound`, `--expect-silence`, `--min-dbfs`,
`--rate-tolerance`, `--max-gap-ms`, `--max-clicks`, `--max-clip-runs` and
`--min-seconds` exits 1 on a failure. An unreadable file exits 2.

## Measurements

`build-null` equivalent (clang-cl, Release, `OGRE_USE_RT64=OFF`,
`OGRE_STATIC_SDL2=ON`) on `29d4436` plus this change and the local CMake guard
from `fix/windows-build-and-tools`. Every run: `OGRE_NO_AUDIO=1`,
`SDL_VIDEODRIVER=dummy`, a fresh `OGRE_PREF_DIR`.

| run | frames | wall s | production | max gap | clip runs | clicks |
|---|---|---|---|---|---|---|
| forced title, 30 s, no model | 975568 | 29.47 | 1.0346 | 40 ms | 0 | 0 |
| forced title, 30 s, model | 943552 | 29.43 | 1.0018 | 34 ms | 0 | 0 |
| suspend-save route, 60 s, model | 1844416 | 59.50 | 0.9687 | 80 ms | 0 | 0 |

The title is stereo: left and right differ in 0.948-0.95 of the frames. It reads
-19.8 dBFS RMS with a 1.5 s longest silence.

The route was `OGRE_SAVE=<copy of suspend-mission1.sav> OGRE_SAVE_RESET=1
OGRE_TAP_MS=1500 OGRE_TAP_SCENE_BUTTON="title:start:6,0x12:a:6,0x03:a:2"`.
`runlog --check` passed. Per scene with the model:

| scene | wall s | audio s | production |
|---|---|---|---|
| `0x09` | 9.43 | 9.48 | 1.005 |
| `0x0A` | 16.30 | 16.30 | 1.000 |
| `0x04` | 2.73 | 2.73 | 0.997 |
| `0x12` | 8.53 | 8.54 | 1.001 |
| `0x03` | 22.50 | 20.60 | 0.915 |

Production per 5 s window from 35 s on: 0.964, 0.943, 0.960, 0.818, 0.831 with
the model; 1.035, 1.035, 1.035, 0.935, 0.852 without it. The last 10 s of the
mission produce less than real time in both runs, so the device model does not
cause the shortfall. With the model, the 3.5% surplus no longer hides the
earlier deficit.

## Findings (in `docs/BACKLOG.md` §3)

1. **Stereo is probably reversed in both builds.** `queue_audio_samples` in
   `app/src/sdl_platform.cpp` passes pairs to SDL unchanged, and
   `app/src/web_platform.cpp` with `app/web/audio-worklet.js` plays `ring[base]`
   as left. By the word layout above, both play the right sample on the left.
   This rests on the AI word layout and Zelda64Recomp's code, not on a listening
   test. Playback is unchanged; the developer should confirm by ear first.
2. **The mission scene produces 0.915 of real time.** A real output device would
   underrun there. The cause is not established.

## Verification

- `python -m unittest tests/unit/test_audiocheck.py`: 8 pass. The fixtures cover
  a clean tone, 3.5% overproduction, a clipping run, a half-period jump at a
  buffer boundary, a silent scene, a 400 ms gap, a missing index file and an
  unreadable file.
- The three runs above. `tools/audiocheck.py` took about 0.5 s on a 30 s capture.
- `python tools/docindex.py check` with the sort fix from
  `fix/windows-build-and-tools`: ok.
- Not run: `make web`. No Emscripten SDK on this machine; the browser build does
  not compile `audio_capture.cpp` or `sdl_platform.cpp`.

## Files

- `app/src/audio_capture.hpp`, `app/src/audio_capture.cpp` (new).
- `app/src/sdl_platform.cpp`: the capture call in `queue_audio_samples`, the
  model in `get_audio_frames_remaining`, the rate note in `set_audio_frequency`.
- `app/CMakeLists.txt`: `src/audio_capture.cpp` in the native source list.
- `tools/audiocheck.py`, `tests/unit/test_audiocheck.py` (new).
- `docs/guides/env-knobs.md`, `docs/guides/diagnostics.md`, `docs/BACKLOG.md`,
  `docs/DECISIONS.md`, `PLAN.md`, `docs/README.md`, this handoff.

No probes.
