#include "audio_capture.hpp"

#include "bank_overlays.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace ogre::audio_capture {
namespace {

using Clock = std::chrono::steady_clock;

const char* capture_path() {
    static const char* path = [] {
        const char* value = getenv("OGRE_AUDIO_CAPTURE");
        return (value != nullptr && value[0] != '\0') ? value : nullptr;
    }();
    return path;
}

std::mutex g_mutex;
FILE* g_wav = nullptr;
FILE* g_idx = nullptr;
bool g_failed = false;
uint32_t g_rate = 0;
uint64_t g_frames = 0;
Clock::time_point g_start;

void put_u16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

void put_u32(uint8_t* p, uint32_t v) {
    put_u16(p, static_cast<uint16_t>(v));
    put_u16(p + 2, static_cast<uint16_t>(v >> 16));
}

// A 44-byte PCM header for 16-bit stereo at `rate` holding `frames` frames. The
// sizes clamp at 4 GiB, about 9 hours at 32 kHz.
void write_header(FILE* f, uint32_t rate, uint64_t frames) {
    const uint64_t bytes64 = frames * 4u;
    const uint32_t data_bytes = bytes64 > 0xFFFFFFD8u ? 0xFFFFFFD8u : static_cast<uint32_t>(bytes64);
    uint8_t h[44];
    memcpy(h, "RIFF", 4);
    put_u32(h + 4, 36u + data_bytes);
    memcpy(h + 8, "WAVEfmt ", 8);
    put_u32(h + 16, 16);         // fmt chunk size
    put_u16(h + 20, 1);          // PCM
    put_u16(h + 22, 2);          // channels
    put_u32(h + 24, rate);       // sample rate
    put_u32(h + 28, rate * 4u);  // byte rate
    put_u16(h + 32, 4);          // block align
    put_u16(h + 34, 16);         // bits per sample
    memcpy(h + 36, "data", 4);
    put_u32(h + 40, data_bytes);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, sizeof(h), f);
    fseek(f, 0, SEEK_END);
}

// Opens both files on the first buffer. Called with g_mutex held.
bool open_files(uint32_t rate) {
    if (g_wav != nullptr) {
        return true;
    }
    if (g_failed || rate == 0) {
        return false;
    }
    const char* path = capture_path();
    g_wav = fopen(path, "wb");
    const std::string idx_path = std::string(path) + ".idx";
    g_idx = fopen(idx_path.c_str(), "w");
    if (g_wav == nullptr || g_idx == nullptr) {
        fprintf(stderr, "[audio-capture] cannot open %s or %s\n", path, idx_path.c_str());
        if (g_wav != nullptr) {
            fclose(g_wav);
            g_wav = nullptr;
        }
        if (g_idx != nullptr) {
            fclose(g_idx);
            g_idx = nullptr;
        }
        g_failed = true;
        return false;
    }
    g_rate = rate;
    g_start = Clock::now();
    write_header(g_wav, rate, 0);
    fprintf(g_idx, "# ogre audio capture v1: frame_offset frames t_ms scene\nrate %u\n", rate);
    fflush(g_idx);
    fprintf(stderr, "[audio-capture] writing %s at %u Hz\n", path, rate);
    fflush(stderr);
    return true;
}

// The modelled output device: int16 samples queued and the time they were last
// counted down.
size_t g_model_queued = 0;
Clock::time_point g_model_at;
bool g_model_started = false;

// Called with g_mutex held.
void model_drain(uint32_t frequency) {
    const Clock::time_point now = Clock::now();
    if (!g_model_started) {
        g_model_started = true;
        g_model_at = now;
        return;
    }
    const double seconds = std::chrono::duration<double>(now - g_model_at).count();
    const double drained = seconds * static_cast<double>(frequency) * 2.0;
    if (drained < 1.0) {
        return;
    }
    const size_t whole = drained >= static_cast<double>(g_model_queued)
                             ? g_model_queued
                             : static_cast<size_t>(drained);
    g_model_queued -= whole;
    // Advance by the time those samples took, so fractions carry over.
    if (g_model_queued == 0) {
        g_model_at = now;
    } else {
        g_model_at += std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(static_cast<double>(whole) / (frequency * 2.0)));
    }
}

}  // namespace

bool enabled() {
    return capture_path() != nullptr;
}

bool device_model_enabled() {
    static const bool on = [] {
        const char* value = getenv("OGRE_AUDIO_CAPTURE_DEVICE_MODEL");
        return value != nullptr && value[0] != '\0' && strcmp(value, "0") != 0;
    }();
    return on;
}

void write(const int16_t* samples, size_t count, uint32_t frequency) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (samples == nullptr || count < 2) {
        return;
    }
    if (device_model_enabled() && frequency != 0) {
        model_drain(frequency);
        g_model_queued += count;
    }
    if (!enabled() || !open_files(frequency)) {
        return;
    }
    const size_t frames = count / 2;
    static std::vector<int16_t> swapped;
    swapped.resize(frames * 2);
    for (size_t i = 0; i < frames; i++) {
        swapped[i * 2 + 0] = samples[i * 2 + 1];  // left: the upper halfword
        swapped[i * 2 + 1] = samples[i * 2 + 0];  // right
    }
    // The WAV data is little-endian; every host this port builds for is too.
    fwrite(swapped.data(), sizeof(int16_t), frames * 2, g_wav);
    const long long t_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_start).count();
    fprintf(g_idx, "%llu %zu %lld %02X\n", static_cast<unsigned long long>(g_frames), frames, t_ms,
            static_cast<unsigned>(ogre::active_scene_id()));
    g_frames += frames;
    write_header(g_wav, g_rate, g_frames);
    fflush(g_wav);
    fflush(g_idx);
}

void note_frequency(uint32_t frequency) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_idx != nullptr) {
        fprintf(g_idx, "rate %u\n", frequency);
        fflush(g_idx);
        fprintf(stderr, "[audio-capture] AI rate changed to %u Hz; the WAV header keeps %u Hz\n",
                frequency, g_rate);
    }
}

size_t model_frames_remaining(uint32_t frequency) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (frequency == 0) {
        return g_model_queued;
    }
    model_drain(frequency);
    return g_model_queued;
}

}  // namespace ogre::audio_capture
