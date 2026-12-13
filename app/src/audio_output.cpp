#include "audio_output.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ogre {
namespace audio_out {

namespace {

// The runtime's cushion (`kCushionMs` in ultramodern's audio_dma_busy): the AI
// reads busy while the reported queue is above it.
constexpr uint32_t kRuntimeCushionMs = 52;

bool env_off(const char* name) {
    const char* v = getenv(name);
    return v != nullptr && (strcmp(v, "0") == 0 || strcmp(v, "off") == 0 || strcmp(v, "false") == 0 ||
                            strcmp(v, "no") == 0);
}

int16_t clamp16(double v) {
    if (v > 32767.0) {
        return 32767;
    }
    if (v < -32768.0) {
        return -32768;
    }
    return static_cast<int16_t>(std::lrint(v));
}

}  // namespace

Config config_from_env() {
    Config c;
    if (const char* v = getenv("OGRE_AUDIO_BUFFER_MS")) {
        const int ms = atoi(v);
        if (ms > 0) {
            c.target_ms = static_cast<uint32_t>(std::max<int>(ms, static_cast<int>(kRuntimeCushionMs)));
        }
    }
    if (env_off("OGRE_AUDIO_SMOOTH")) {
        c.max_slowdown = 0.0;
        c.fade_frames = 0;
        c.resume_ms = 0;
    }
    return c;
}

void Stream::reset(uint32_t rate, const Config& config) {
    std::lock_guard lock{mutex_};
    config_ = config;
    rate_ = rate != 0 ? rate : 32000;
    smooth_ = config.fade_frames != 0;
    capacity_ = rate_;  // one second
    ring_.assign(capacity_ * 2, 0);
    head_ = 0;
    count_ = 0;
    frac_ = 0.0;
    step_ = 1.0;
    dry_ = smooth_;
    env_ = smooth_ ? 0.0 : 1.0;
    hold_[0] = hold_[1] = 0.0;
    stats_ = {};
}

void Stream::push(const int16_t* lr, size_t frames) {
    std::lock_guard lock{mutex_};
    if (capacity_ == 0) {
        return;
    }
    // A full ring drops the oldest audio. The game's pacing keeps the queue near
    // the target, far below one second, so this only guards a runaway producer.
    if (frames > capacity_) {
        lr += (frames - capacity_) * 2;
        frames = capacity_;
    }
    if (count_ + frames > capacity_) {
        drop_front(count_ + frames - capacity_);
    }
    size_t tail = (head_ + count_) % capacity_;
    for (size_t i = 0; i < frames; i++) {
        ring_[tail * 2 + 0] = lr[i * 2 + 0];
        ring_[tail * 2 + 1] = lr[i * 2 + 1];
        tail = tail + 1 == capacity_ ? 0 : tail + 1;
    }
    count_ += frames;
}

void Stream::drop_front(size_t frames) {
    frames = std::min(frames, count_);
    head_ = (head_ + frames) % capacity_;
    count_ -= frames;
}

double Stream::sample(size_t index, int channel) const {
    return ring_[((head_ + index) % capacity_) * 2 + channel];
}

void Stream::pull(int16_t* out, size_t frames) {
    std::lock_guard lock{mutex_};
    stats_.pulled_frames += frames;
    if (capacity_ == 0) {
        std::memset(out, 0, frames * 2 * sizeof(int16_t));
        return;
    }
    if (!smooth_) {
        // OGRE_AUDIO_SMOOTH=0: SDL_QueueAudio's behaviour, silence when short.
        const size_t n = std::min(frames, count_);
        for (size_t i = 0; i < n; i++) {
            out[i * 2 + 0] = static_cast<int16_t>(sample(i, 0));
            out[i * 2 + 1] = static_cast<int16_t>(sample(i, 1));
        }
        drop_front(n);
        if (n < frames) {
            std::memset(out + n * 2, 0, (frames - n) * 2 * sizeof(int16_t));
            stats_.gaps++;
            stats_.concealed_frames += frames - n;
        }
        return;
    }

    // Rate control, once per pull. At or above `slow_below` of the target the step is
    // exactly 1; below it the step falls linearly to 1 - max_slowdown at an
    // empty ring. The step moves a fifth of the way per pull (a pull is ~16 ms),
    // so a change takes ~80 ms and is not heard as a wobble.
    const double target = static_cast<double>(rate_) * config_.target_ms / 1000.0;
    const double low = target * config_.slow_below;
    double want = 1.0;
    if (static_cast<double>(count_) < low) {
        want = 1.0 - config_.max_slowdown * (low - static_cast<double>(count_)) / low;
    }
    step_ += (want - step_) * 0.2;
    if (std::fabs(step_ - 1.0) < 1e-4 && want == 1.0) {
        step_ = 1.0;
    }
    const double fade_step = 1.0 / static_cast<double>(config_.fade_frames);
    const size_t resume = static_cast<size_t>(rate_) * config_.resume_ms / 1000;

    for (size_t i = 0; i < frames; i++) {
        if (dry_) {
            if (count_ >= std::max<size_t>(resume, 4)) {
                dry_ = false;
                frac_ = 0.0;
            } else {
                // Fade the held sample to zero, then silence.
                env_ = std::max(0.0, env_ - fade_step);
                out[i * 2 + 0] = clamp16(hold_[0] * env_);
                out[i * 2 + 1] = clamp16(hold_[1] * env_);
                stats_.concealed_frames++;
                continue;
            }
        }
        // Catmull-Rom between frames 1 and 2 of the four the read head needs
        // (frame 0 is the previous one). At frac 0 it returns frame 1 exactly.
        if (count_ < 4) {
            dry_ = true;
            stats_.gaps++;
            env_ = std::max(0.0, env_ - fade_step);
            out[i * 2 + 0] = clamp16(hold_[0] * env_);
            out[i * 2 + 1] = clamp16(hold_[1] * env_);
            stats_.concealed_frames++;
            continue;
        }
        const double t = frac_;
        for (int c = 0; c < 2; c++) {
            const double p0 = sample(0, c);
            const double p1 = sample(1, c);
            const double p2 = sample(2, c);
            const double p3 = sample(3, c);
            double v = p1;
            if (t != 0.0) {
                v = p1 + 0.5 * t *
                             (p2 - p0 + t * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + t * (3.0 * (p1 - p2) + p3 - p0)));
            }
            hold_[c] = v;
        }
        env_ = std::min(1.0, env_ + fade_step);
        out[i * 2 + 0] = clamp16(hold_[0] * env_);
        out[i * 2 + 1] = clamp16(hold_[1] * env_);
        if (step_ != 1.0) {
            stats_.slowed_frames++;
        }
        // Advance. With the step back at 1, a leftover fraction is walked to the
        // next whole frame (step 1.002) so the output returns to the input samples
        // unchanged instead of interpolating between them for good.
        const bool realign = step_ == 1.0 && frac_ != 0.0;
        frac_ += realign ? 1.002 : step_;
        const size_t whole = static_cast<size_t>(frac_);
        frac_ -= static_cast<double>(whole);
        if (realign && whole >= 2) {
            frac_ = 0.0;  // crossed a frame boundary: back on the input samples
        }
        drop_front(whole);
    }
}

size_t Stream::queued_frames() {
    std::lock_guard lock{mutex_};
    return count_;
}

size_t Stream::reported_samples() {
    std::lock_guard lock{mutex_};
    const size_t extra =
        static_cast<size_t>(rate_) * (config_.target_ms - std::min(config_.target_ms, kRuntimeCushionMs)) / 1000;
    return (count_ > extra ? count_ - extra : 0) * 2;
}

Stats Stream::take_stats() {
    std::lock_guard lock{mutex_};
    const Stats s = stats_;
    stats_ = {};
    return s;
}

}  // namespace audio_out
}  // namespace ogre
