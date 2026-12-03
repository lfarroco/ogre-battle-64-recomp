// See input_repeat.hpp for the game's repeat routine and why it is scaled.

#include "input_repeat.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

// OGRE_INPUT_TRACE (see input_repeat.hpp).
constexpr uint32_t kViCount = 0x800C4BCCu;      // retraces since boot
constexpr uint32_t kPad0 = 0x800C4BF0u;         // OSContPad[0]: button, stick_x, stick_y
constexpr uint32_t kHeld = 0x800E79B0u;         // held buttons, pad 0
constexpr uint32_t kFired = 0x800E79BCu;        // new press or repeat this frame, pad 0
constexpr uint32_t kStickFired = 0x800C480Au;   // the same with the stick as the D-pad
constexpr uint16_t kDpad = 0x0F00u;

uint8_t read_u8(const uint8_t* rdram, uint32_t guest) {
    return rdram[(guest - 0x80000000u) ^ 3u];
}

uint32_t read_u32(const uint8_t* rdram, uint32_t guest) {
    uint32_t value = 0;
    std::memcpy(&value, rdram + (guest - 0x80000000u), sizeof(value));
    return value;
}

double trace_ms() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

bool trace_on() {
    static const bool on = [] {
        const char* value = std::getenv("OGRE_INPUT_TRACE");
        return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
    }();
    return on;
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
    if (trace_on()) {
        // One line per game frame in which a D-pad direction is held or fires,
        // so a held press shows its first repeat and its period directly.
        const uint16_t held = read_u16(rdram, kHeld);
        const uint16_t fired = read_u16(rdram, kFired);
        const uint16_t stick_fired = read_u16(rdram, kStickFired);
        static uint16_t last_held = 0;
        if (((held | fired | stick_fired | last_held) & kDpad) != 0) {
            std::fprintf(stderr,
                         "[input-trace] t=%.1f game vi=%u held=%04X fire=%04X stickfire=%04X "
                         "pad=%04X stick=%d,%d\n",
                         trace_ms(), read_u32(rdram, kViCount), held, fired & kDpad,
                         stick_fired & kDpad, read_u16(rdram, kPad0),
                         static_cast<int8_t>(read_u8(rdram, kPad0 + 2)),
                         static_cast<int8_t>(read_u8(rdram, kPad0 + 3)));
            std::fflush(stderr);
        }
        last_held = held;
    }
    if (!g_scaled) {
        return;
    }
    write_u16(rdram, kRepeatDelay, g_saved_delay);
    write_u16(rdram, kRepeatRate, g_saved_rate);
    g_scaled = false;
}

extern "C" void ogre_input_trace_poll(uint16_t pad_buttons, uint16_t key_buttons) {
    if (!trace_on()) {
        return;
    }
    // One line per change of the D-pad bits a poll reports, split by source, so
    // a pad whose D-pad flickers shows up as a release/press pair between two
    // game frames.
    static uint16_t last_pad = 0;
    static uint16_t last_key = 0;
    pad_buttons &= kDpad;
    key_buttons &= kDpad;
    if (pad_buttons != last_pad || key_buttons != last_key) {
        std::fprintf(stderr, "[input-trace] t=%.1f poll pad=%04X key=%04X\n", trace_ms(),
                     pad_buttons, key_buttons);
        std::fflush(stderr);
        last_pad = pad_buttons;
        last_key = key_buttons;
    }
}
