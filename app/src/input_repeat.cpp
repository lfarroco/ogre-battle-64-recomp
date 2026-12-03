// See input_repeat.hpp for the game's repeat routine and why it is scaled.

#include "input_repeat.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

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
// The routine's own copy of OSContPad[0] (button, stick_x, stick_y), taken by
// `func_8008A600`; the live buffer at 0x800C4BF0 can change under it.
constexpr uint32_t kPadSnapshot = 0x800AEE78u;
constexpr uint32_t kHeld = 0x800E79B0u;         // held buttons, pad 0
constexpr uint32_t kFired = 0x800E79BCu;        // new press or repeat this frame, pad 0
constexpr uint32_t kStickFired = 0x800C480Au;   // the same with the stick as the D-pad
constexpr uint32_t kMergedFired = 0x800E8700u;  // whichever of the two menus read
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

// The per-button timers, per pad (stride 0x20, 16 buttons, 4 pads): the
// buttons' at 0x800AEE90 and the stick-as-D-pad ones at 0x800AEF10.
constexpr uint32_t kButtonTimers = 0x800AEE90u;
constexpr uint32_t kStickTimers = 0x800AEF10u;
constexpr uint32_t kTimerCount = 4 * 16;

// Only the game thread runs `func_8007297C`, and it does not recurse.
bool g_scaled = false;
uint16_t g_saved_rate = 0;
// The threshold (delay + rate) the timers were last counted against, so a
// speed change mid-hold can carry them over (see `rescale_timers`).
uint32_t g_last_total = 0;
uint32_t g_logged_multiplier = 1;

// A held button's timer is somewhere below the threshold it was counting
// towards. When the speed changes, the threshold changes by up to 64x; a timer
// left as it was would either fire on every frame until it had counted down
// (x8 -> x1: 25 repeats in a row) or wait several times too long (x1 -> x8).
// Keep each one at the same fraction of the way to its next repeat.
void rescale_timers(uint8_t* rdram, uint32_t from_total, uint32_t to_total) {
    if (from_total == 0 || to_total == 0 || from_total == to_total) {
        return;
    }
    for (uint32_t base : {kButtonTimers, kStickTimers}) {
        for (uint32_t i = 0; i < kTimerCount; i++) {
            const uint32_t guest = base + i * 2;
            const uint32_t timer = read_u16(rdram, guest);
            if (timer == 0) {
                continue;
            }
            uint64_t scaled = static_cast<uint64_t>(timer) * to_total / from_total;
            if (scaled >= to_total) {
                scaled = to_total - 1;
            }
            write_u16(rdram, guest, static_cast<uint16_t>(scaled));
        }
    }
}

}  // namespace

namespace ogre {

void scale_repeat_timing(uint32_t multiplier, uint16_t delay, uint16_t rate,
                         uint16_t* scaled_delay, uint16_t* scaled_rate) {
    if (multiplier <= 1 || static_cast<uint32_t>(delay) + rate == 0) {
        *scaled_delay = delay;
        *scaled_rate = rate;
        return;
    }
    if (multiplier > 64) {
        multiplier = 64;  // the runtime's own limit; keeps the products small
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

extern "C" void ogre_input_repeat_begin(uint8_t* rdram, uint64_t* threshold_reg) {
    // Runs at 0x800729C4, after the routine has read both halfwords into
    // `$s2 = delay + rate` and returned from `func_8008A600`, its only call.
    // From here to `L_80073054` it makes no call, so nothing else can run
    // while the rate halfword holds a scaled value. The threshold lives only in
    // `$s2`, so the delay field itself is never rewritten.
    const uint32_t multiplier = ultramodern::get_speed_multiplier();
    if (multiplier != g_logged_multiplier) {
        g_logged_multiplier = multiplier;
        std::fprintf(stderr, "[input] button repeat paced for game speed x%u\n", multiplier);
        std::fflush(stderr);
    }
    const uint16_t delay = read_u16(rdram, kRepeatDelay);
    g_saved_rate = read_u16(rdram, kRepeatRate);
    uint16_t scaled_delay = delay;
    uint16_t scaled_rate = g_saved_rate;
    ogre::scale_repeat_timing(multiplier, delay, g_saved_rate, &scaled_delay, &scaled_rate);
    const uint32_t total = static_cast<uint32_t>(scaled_delay) + scaled_rate;
    rescale_timers(rdram, g_last_total, total);
    g_last_total = total;
    if (multiplier <= 1) {
        g_scaled = false;
        return;
    }
    // `addu $s2, $v0, $v1`: a sign-extended 32-bit sum.
    *threshold_reg = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(total)));
    write_u16(rdram, kRepeatRate, scaled_rate);
    g_scaled = true;
}

extern "C" void ogre_input_repeat_end(uint8_t* rdram) {
    // Restore first, before the trace does any I/O.
    if (g_scaled) {
        write_u16(rdram, kRepeatRate, g_saved_rate);
        g_scaled = false;
    }
    if (trace_on()) {
        // One line per game frame in which a D-pad direction is held or fires,
        // so a held press shows its first repeat and its period directly.
        const uint16_t held = read_u16(rdram, kHeld);
        const uint16_t fired = read_u16(rdram, kFired);
        const uint16_t stick_fired = read_u16(rdram, kStickFired);
        const uint16_t merged = read_u16(rdram, kMergedFired);
        static uint16_t last_held = 0;
        if (((held | fired | stick_fired | merged | last_held) & kDpad) != 0) {
            std::fprintf(stderr,
                         "[input-trace] t=%.1f game vi=%u held=%04X fire=%04X stickfire=%04X "
                         "menufire=%04X pad=%04X stick=%d,%d\n",
                         trace_ms(), read_u32(rdram, kViCount), held, fired & kDpad,
                         stick_fired & kDpad, merged & kDpad, read_u16(rdram, kPadSnapshot),
                         static_cast<int8_t>(read_u8(rdram, kPadSnapshot + 2)),
                         static_cast<int8_t>(read_u8(rdram, kPadSnapshot + 3)));
            std::fflush(stderr);
        }
        last_held = held;
    }
}

extern "C" void ogre_input_trace_poll(uint16_t pad_buttons, uint16_t key_buttons,
                                      uint16_t other_buttons) {
    if (!trace_on()) {
        return;
    }
    // One line per change of the D-pad bits a poll reports, split by source, so
    // a pad whose D-pad flickers shows up as a release/press pair between two
    // game frames.
    static uint16_t last_pad = 0;
    static uint16_t last_key = 0;
    static uint16_t last_other = 0;
    pad_buttons &= kDpad;
    key_buttons &= kDpad;
    other_buttons &= kDpad;
    if (pad_buttons != last_pad || key_buttons != last_key || other_buttons != last_other) {
        std::fprintf(stderr, "[input-trace] t=%.1f poll pad=%04X key=%04X other=%04X\n",
                     trace_ms(), pad_buttons, key_buttons, other_buttons);
        std::fflush(stderr);
        last_pad = pad_buttons;
        last_key = key_buttons;
        last_other = other_buttons;
    }
}
