#pragma once

#include <cstdint>

// Held-button auto-repeat at the original pace, whatever the game speed.
//
// The game does its own auto-repeat for a held D-pad (and every other button):
// `func_8007297C` (asm/1060.s), the per-frame input pass, keeps a u16 timer per
// button at `D_800AEE90`. Each game frame a held button's timer grows by 0x100
// until it reaches delay + rate, read from the settings halfwords
// `D_800E9C08` (delay, 0x0500) and `D_800E9C0A` (rate, 0x0200); then the button
// is reported as pressed again (`D_800E79BC`) and the timer drops by the rate.
// With the stock values the first repeat comes 7 game frames after the press
// and the next ones every 3 frames. The game's logic runs every second
// retrace (the `D_800C4BCC - D_800AEFA4 < 2` gate in `func_80072398`), so on
// the console that is about 0.23 s and then 10 repeats a second. The second
// half of the same routine turns the stick into D-pad steps with the same
// timers.
//
// The runtime's GAME SPEED (`ultramodern::set_speed_multiplier`) makes every
// retrace come n times sooner, so the game frame count, and with it this
// timer, runs n times faster in real time. At x8 a held D-pad steps 80 times a
// second in menus and on the world map, which is what reads as the pad
// "spamming". Rewriting the delay and the rate for the duration of the routine
// so that both frame counts are n times longer (`scale_repeat_timing`) gives
// back the console's real-time pace. The settings block is part
// of the save, so the scaled values are written on entry and the originals put
// back before the routine returns; nothing else ever sees them.
//
// The two calls are inserted into the generated `func_8007297C` by the
// `[[patches.hook]]` entries in config/config.toml: one at the function's
// entry, one at `L_80073054`, the only path to its `jr $ra`.
extern "C" void ogre_input_repeat_begin(uint8_t* rdram);
extern "C" void ogre_input_repeat_end(uint8_t* rdram);

// OGRE_INPUT_TRACE=1 logs, to stderr:
//   * `poll pad=.. key=..`: each change of the D-pad bits a controller poll
//     reports (`get_input`), with the pad and the keyboard apart;
//   * `game vi=.. held=.. fire=..`: each game frame in which a direction is
//     held or fires, after `func_8007297C` has run. `fire` is the game's own
//     new-press-or-repeat word `D_800E79BC`, `stickfire` the stick-as-D-pad
//     version `D_800C480A`, and `pad`/`stick` the raw `OSContPad[0]`.
// The gap between `fire` lines while one direction is held is the repeat the
// player sees.
extern "C" void ogre_input_trace_poll(uint16_t pad_buttons, uint16_t key_buttons);

namespace ogre {

// The delay/rate pair for a speed multiplier. Exposed for testing.
void scale_repeat_timing(uint32_t multiplier, uint16_t delay, uint16_t rate,
                         uint16_t* scaled_delay, uint16_t* scaled_rate);

}  // namespace ogre
