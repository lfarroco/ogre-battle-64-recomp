#pragma once

// The native build's audio output stage (session 231): a ring the game thread
// fills and the SDL device callback drains. It replaces SDL_QueueAudio so the
// port decides what the device plays when the game falls behind.
//
// The game makes its audio one buffer per frame. When the host cannot hold the
// frame rate (CPU load, a minimised window), it makes less audio than the device
// plays, and SDL's own queue then pads with silence: each short gap is a hard
// edge, and a run of them sounds crunchy. This stage does three things:
//
//  * Depth. `get_frames_remaining` reports the queue minus an offset, so the
//    runtime's 52 ms cushion (`ultramodern::audio_dma_busy`) keeps `target_ms`
//    queued instead (Zelda64Recomp offsets the same report). Short frame drops
//    are absorbed by the extra depth.
//  * Rate control. Below 35 % of the target, playback slows by up to
//    `max_slowdown` (a resampling step below 1.0), so a sustained shortfall of a
//    few percent drains the queue slowly instead of emptying it. At or above
//    35 % of the target the step is exactly 1 and the samples pass through
//    unchanged.
//  * Concealment. When the ring is empty the output fades from the last sample
//    to zero over `fade_frames`, and when audio returns it waits for
//    `resume_ms` of it and fades in. A gap becomes a soft dip instead of a click.
//
// No SDL here, so the stage can be driven offline with a recorded session's
// timing: an OGRE_AUDIO_CAPTURE WAV and its .idx give every buffer the game
// made and when.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace ogre {
namespace audio_out {

struct Config {
    uint32_t target_ms = 80;      // queue depth the game is asked to keep
    uint32_t resume_ms = 24;      // depth that ends a concealed gap
    double max_slowdown = 0.08;   // largest step reduction (8 %)
    double slow_below = 0.35;     // rate control starts below this fraction of the target
    uint32_t fade_frames = 96;    // 3 ms at 32 kHz
};

// Reads OGRE_AUDIO_BUFFER_MS (target, at least 52) and OGRE_AUDIO_SMOOTH=0
// (no rate control and no concealment: the stage behaves like SDL's queue).
Config config_from_env();

struct Stats {
    uint64_t pulled_frames = 0;
    uint64_t gaps = 0;              // times the ring ran dry
    uint64_t concealed_frames = 0;  // frames output while dry (fade + silence + fade-in wait)
    uint64_t slowed_frames = 0;     // frames output with a step below 1
};

class Stream {
public:
    void reset(uint32_t rate, const Config& config);
    // Game thread: interleaved stereo, left first, `frames` frames.
    void push(const int16_t* lr, size_t frames);
    // Device thread: fills `frames` interleaved stereo frames.
    void pull(int16_t* out, size_t frames);
    size_t queued_frames();
    // The report for the runtime's AI pacing, in samples (frames * 2).
    size_t reported_samples();
    Stats take_stats();
    const Config& config() const { return config_; }

private:
    double sample(size_t index, int channel) const;  // ring index relative to the read head
    void drop_front(size_t frames);

    std::mutex mutex_;
    Config config_{};
    uint32_t rate_ = 32000;
    bool smooth_ = true;
    std::vector<int16_t> ring_;  // capacity_ frames
    size_t capacity_ = 0;
    size_t head_ = 0;   // first unread frame
    size_t count_ = 0;  // unread frames
    double frac_ = 0.0;
    double step_ = 1.0;
    bool dry_ = true;       // concealing; starts dry so the first audio fades in
    double env_ = 0.0;      // output envelope, 0..1
    double hold_[2] = {0.0, 0.0};
    Stats stats_{};
};

}  // namespace audio_out
}  // namespace ogre
