#pragma once

#include <cstddef>
#include <cstdint>

// OGRE_AUDIO_CAPTURE=<path.wav>: write every AI buffer the game queues to a WAV
// file, plus one index line per buffer in <path.wav>.idx. The capture runs
// before the output-device check, so it works with OGRE_NO_AUDIO=1 (AGENTS.md
// rule 14) and records the game's samples before the SOUNDS/VOLUME gain.
//
// Channel order: the AI reads 32-bit words with the left sample in the upper
// halfword. RDRAM holds those words in host order, so on a little-endian host
// the first int16 in memory is the right sample. The capture swaps each pair
// and writes left first, as a WAV file stores it.
//
// The WAV header is rewritten after every buffer, so a run that leaves through
// _exit (OGRE_EXIT_AFTER_MS, a crash) still leaves a readable file.
//
// The index file has a header line and then one line per buffer:
//   frame_offset frames t_ms scene
// `frame_offset` counts stereo frames from the start of the data chunk, `t_ms` is
// wall-clock milliseconds since the first buffer, and `scene` is the active scene
// id (hex) when the buffer was queued. A `rate <hz>` line marks a frequency
// change; the WAV header keeps the first rate.
//
// OGRE_AUDIO_CAPTURE_DEVICE_MODEL=1 makes a run without an output device report
// the queue depth a device would have, draining in wall-clock time at the AI
// rate (see audio_capture::model_frames_remaining). Without it a deviceless run
// reports an empty queue, as before.
namespace ogre::audio_capture {

// True when OGRE_AUDIO_CAPTURE names a file.
bool enabled();

// Append one AI buffer: `count` int16 samples, interleaved, in RDRAM order.
void write(const int16_t* samples, size_t count, uint32_t frequency);

// A frequency change from the game.
void note_frequency(uint32_t frequency);

// True when OGRE_AUDIO_CAPTURE_DEVICE_MODEL is set.
bool device_model_enabled();

// int16 samples (both channels) still queued on the modelled device.
size_t model_frames_remaining(uint32_t frequency);

}  // namespace ogre::audio_capture
