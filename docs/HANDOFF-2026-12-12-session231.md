# Session 231 handoff — the developer's play test, and an output stage that fades audio gaps

> **Summary.** Session 231 handoff — **the native build's audio device now pulls from a port-owned output stage (`app/src/audio_output.cpp`) instead of SDL's queue.** The stage keeps 80 ms queued, slows playback by up to 8 % when the queue runs low, and fades out and back in when it runs dry. Under CPU load the device output had 105 clicks with SDL's behaviour and 0 with the stage. The developer's play test of every fix PR confirmed the stereo order by ear, reported pops when the window lost the screen (fixed on `fix/timer-resolution-hidden`), and reported the Load Game black dashes as artifacts.

## Goal

The developer played a build with every open fix PR merged (#3, #4, #5, #7, #8,
#9, plus the harness recorder) from `world-map-sombra1.sav`, with sound on and
tracking on. The session's goals were to hear the stereo fix, to record the play
and replay it with the harness, and to fix what the play test found.

## What the developer reported

1. **The stereo side is correct now.** PR #8's swap is confirmed by ear.
2. **Audio pops when the game window loses focus.**
3. **The audio gets crunchy or broken under load, when the frame rate drops.**
4. **The Load Game path has black pixel artifacts all over.** The developer reports
   the dashes as artifacts, which answers session 230's question of whether the real
   game shows them. Investigation is open (`docs/BACKLOG.md` §3).

## Why the audio broke up

The capture of the play session (`OGRE_AUDIO_CAPTURE`, 281 s) holds the game's own
samples. They have no clicks, and production is 0.997. The faults are between the
game and the speaker:

- Feeding the capture's buffer times into a model of the device queue (32 frames
  per ms drained, the recorded pushes added) gives 111 underruns, 947 ms in total,
  all inside four windows: 104-108 s, 119 s, 244-246 s and 250-259 s. Outside them
  there are none.
- In those windows the game made 45-55 audio buffers per second against 58-60
  elsewhere, and per-second production fell to 0.78-0.93. The game itself ran
  slow. Every slow frame is a missing audio buffer, and SDL's queue padded the
  shortfall with silence, one hard edge per gap.

Two causes, two fixes:

- **A hidden window (`fix/timer-resolution-hidden`).** Windows 11 stops honouring a
  process's timer-resolution request while its window is minimised or fully
  covered. The runtime's VI wait is a `Sleep(ms)` (`ultramodern::sleep_until`), so
  at the 15.6 ms default tick the VI thread skips retraces. One binary, GPU build at
  the title, window minimised for 25 s: 45.6 buffers/s and production 0.787 with
  `OGRE_TIMER_THROTTLE=1`, and 57.9 buffers/s and 1.000 with the opt-out
  (`SetProcessInformation(ProcessPowerThrottling)`,
  `PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION`). That branch is a separate PR
  from `main`.
- **Load in general (this branch).** No fix keeps the game at full speed on a
  loaded host, so the output stage makes the shortfall sound smooth instead.

## The output stage

`app/src/audio_output.{hpp,cpp}`, no SDL dependency. The game's audio thread pushes
into a one-second ring from `queue_audio_samples`, and the SDL device callback
pulls from it (`audio_device_callback` in `app/src/sdl_platform.cpp`).
`SDL_QueueAudio` is no longer called.

- **Depth.** `get_audio_frames_remaining` returns `Stream::reported_samples()`: the
  queue minus `target_ms - 52` ms. The runtime's AI reads busy above 52 ms
  (`ultramodern::audio_dma_busy`), so the game keeps `target_ms` queued. The default
  is 80 ms, which adds about 28 ms of delay between the picture and its sound.
  Zelda64Recomp offsets the same report.
- **Rate control.** Below 35 % of the target, the read step falls linearly to
  `1 - 0.08` at an empty ring, and moves a fifth of the way per device pull
  (~16 ms). The samples are read with Catmull-Rom interpolation. At or above 35 %
  of the target the step is exactly 1, a leftover fraction is walked to the next
  whole frame, and the output is the input samples unchanged.
- **Concealment.** When fewer than 4 frames remain, the output fades from the last
  sample to zero over 96 frames (3 ms) and then plays silence. It resumes once
  24 ms of audio is queued and fades in over 96 frames.
- **Log.** One `[audio] t=... last 10 s: N gap(s), M ms concealed, S ms slowed`
  line per 10 s of output in which the stage stepped in.
- **Knobs.** `OGRE_AUDIO_BUFFER_MS=<n>` sets the target (at least 52).
  `OGRE_AUDIO_SMOOTH=0` turns off the rate control and the fades, so a shortfall
  is silence as with SDL's queue.

The browser build has its own ring and worklet (`app/web/audio-worklet.js`) and is
unchanged.

## Verification

All runs set `OGRE_NO_AUDIO=1` or used SDL's disk driver. The machine's sound
device was not opened.

- **Offline, the developer's session.** A test program drove the stage with the
  capture's samples and buffer times, the device pulling 512 frames every 16 ms.
  SDL's behaviour: 94 gaps and 45 clicks in the output. The stage: 36 faded gaps,
  0 clicks. Healthy audio passes through bit-exact: over 50 s of title and Load Game
  audio, 0 of 1.6 M frames differ from the capture. The shortfall itself
  (~0.9 s) is unchanged, because the game did not make that audio.
- **The device path, under load.** `SDL_AUDIODRIVER=disk` runs the real callback
  at the device rate and writes its output to a file. GPU build at the title, 48
  busy processes from 20 s to 45 s:

  | | `OGRE_AUDIO_SMOOTH=0` | stage |
  |---|---|---|
  | gaps during the load (from the `[audio]` lines) | 124, 1.6 s of silence | 28, 0.95 s concealed |
  | clicks in the device output | 105 | 0 |
  | clicks in the game's own samples | 0 | 0 |

  Clicks are counted as a step above 4000 that is also above 8x the mean step of
  the 32 frames on each side.
- **Not verified:** a listening test. The developer runs it in the next play test,
  with `OGRE_AUDIO_SMOOTH=0` as the comparison. `make web` was not run
  (Emscripten is not installed), and this change touches no file in the
  Emscripten source list.

## The harness replayed the play session

On `test-harness` (not part of this PR): the tracked session
(1,639 segments, 16,829 polls, 4 min 43 s, title → Load Game → world map → scene
`0x06` and back twice → scene `0x0D`) replayed on the headless build with
`ogretest replay` and passed every segment. The scene timeline matched the play
run's within about 1 s, and the battery was unchanged in both. The session
entered no battle, so it did not test the unanchored `rand` seed.

## Saves

No save was downloaded. GameFAQs refused automated downloads in session 228, and
the browser extension was not connected in this session. The play test used
`world-map-sombra1.sav`, made in session 226.

## Files

- `app/src/audio_output.hpp`, `app/src/audio_output.cpp` (new)
- `app/src/sdl_platform.cpp`: the device callback, the stage in
  `queue_audio_samples` and `get_audio_frames_remaining`
- `app/CMakeLists.txt`: `src/audio_output.cpp` in the native source list
- Docs: `docs/guides/env-knobs.md` (two rows), `docs/DECISIONS.md` (231),
  `PLAN.md` (status), `docs/README.md` (index)

No probes were used. The play build was a local branch (`playtest`) and was not
pushed. It ran against the PR #3 runtime: `tools/N64ModernRuntime`'s
`ultramodern/src/events.cpp` and `librecomp/src/rsp.cpp` were replaced with PR #3's
versions in the working tree, and the originals are kept in
`debug/out/session227/rt-backup/`.
