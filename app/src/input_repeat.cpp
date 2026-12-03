// See input_repeat.hpp for the game's repeat routine and why it is scaled.

#include "input_repeat.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <ultramodern/ultramodern.hpp>

namespace {

// The two halfwords `func_8007297C` reads its repeat timing from. They are the
// first two fields of the boot-resident settings block at 0x800E9C08, which
// the save writes (descriptor entry 3 in docs/notes-save-items.md), so a scaled
// value must never still be in RAM when anything other than that routine runs.
constexpr uint32_t kRepeatDelay = 0x800E9C08u;
constexpr uint32_t kRepeatRate = 0x800E9C0Au;

// The routine adds this to a held button's timer once per game frame.
constexpr uint32_t kTimerStep = 0x100u;
// The timers are u16 and grow by `kTimerStep` until they reach delay + rate, so
// the scaled threshold has to stay one step below the u16 limit or a timer
// would wrap before it ever fires.
constexpr uint32_t kThresholdMax = 0xFFFFu - kTimerStep;

uint16_t read_u16(const uint8_t* rdram, uint32_t guest) {
    uint16_t value = 0;
    std::memcpy(&value, rdram + ((guest - 0x80000000u) ^ 2u), sizeof(value));
    return value;
}

void write_u16(uint8_t* rdram, uint32_t guest, uint16_t value) {
    std::memcpy(rdram + ((guest - 0x80000000u) ^ 2u), &value, sizeof(value));
}

// Only the game thread runs `func_8007297C`, and it does not recurse, so one
// saved pair is enough.
bool g_scaled = false;
uint16_t g_saved_delay = 0;
uint16_t g_saved_rate = 0;
uint32_t g_logged_multiplier = 1;

}  // namespace

namespace ogre {

void scale_repeat_timing(uint32_t multiplier, uint16_t delay, uint16_t rate,
                         uint16_t* scaled_delay, uint16_t* scaled_rate) {
    if (multiplier <= 1) {
        *scaled_delay = delay;
        *scaled_rate = rate;
        return;
    }
    // The routine checks the timer before it adds to it, so a frame that fires
    // does not count: the first repeat comes (delay + rate) / step frames after
    // the press, and later ones every rate / step + 1 frames. Both counts are
    // multiplied by n here, rather than the two fields themselves; scaling the
    // fields alone would leave the gap between repeats at 2 + 1/n frames
    // instead of 3.
    uint64_t total = (static_cast<uint64_t>(delay) + rate) * multiplier;
    uint64_t r = (static_cast<uint64_t>(rate) + kTimerStep) * multiplier - kTimerStep;
    // Past what the u16 timer can count to, keep the proportion and cap the
    // threshold. Only speeds above x36 reach this with the stock 0x500/0x200,
    // and the menus offer x8 at most.
    if (total > kThresholdMax) {
        r = r * kThresholdMax / total;
        total = kThresholdMax;
    }
    if (r > total) {
        r = total;
    }
    const uint64_t d = total - r;
    *scaled_delay = static_cast<uint16_t>(d);
    *scaled_rate = static_cast<uint16_t>(r);
}

}  // namespace ogre

extern "C" void ogre_input_repeat_begin(uint8_t* rdram) {
    const uint32_t multiplier = ultramodern::get_speed_multiplier();
    if (multiplier != g_logged_multiplier) {
        g_logged_multiplier = multiplier;
        std::fprintf(stderr, "[input] button repeat paced for game speed x%u\n", multiplier);
        std::fflush(stderr);
    }
    if (multiplier <= 1) {
        g_scaled = false;
        return;
    }
    g_saved_delay = read_u16(rdram, kRepeatDelay);
    g_saved_rate = read_u16(rdram, kRepeatRate);
    uint16_t delay = 0;
    uint16_t rate = 0;
    ogre::scale_repeat_timing(multiplier, g_saved_delay, g_saved_rate, &delay, &rate);
    write_u16(rdram, kRepeatDelay, delay);
    write_u16(rdram, kRepeatRate, rate);
    g_scaled = true;
}

extern "C" void ogre_input_repeat_end(uint8_t* rdram) {
    if (!g_scaled) {
        return;
    }
    write_u16(rdram, kRepeatDelay, g_saved_delay);
    write_u16(rdram, kRepeatRate, g_saved_rate);
    g_scaled = false;
}
