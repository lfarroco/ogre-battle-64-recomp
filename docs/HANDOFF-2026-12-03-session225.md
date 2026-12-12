# Session 225 handoff — the window stays above a borderless fullscreen program

> **Summary.** Session 225 handoff — **the window stays above a borderless fullscreen program.** On Windows the game window was opening under Magic Arena, which is borderless fullscreen on the primary monitor, so it looked like the window closed. `app/src/sdl_platform.cpp` keeps `WS_EX_TOPMOST` while another visible window covers that monitor and clears the style when the monitor is clear. Click-through overlays, no-activate overlays, cloaked windows and the desktop shell are skipped.

## Goal

A launch on this machine showed the game window and then the window was gone.
Find why, and make a normal launch stay visible. A desktop with nothing
covering the monitor should behave as it does today.

## Result

The process was still running. The window was on the primary monitor, under
Magic Arena (`UnityWndClass`, rect 0,0 2560x1440, `GWL_EXSTYLE` 0). Arena takes
the screen back after `SetForegroundWindow` returns success. Leaving
`WS_EX_TOPMOST` set is what keeps the game's pixels in front of Arena.

`place_game_window` sets that style only while `monitor_is_covered` finds
another visible window whose rect covers the game monitor's `rcMonitor`, with
8px of slack. The startup call also attaches to the foreground thread and calls
`SetForegroundWindow` once. `pump_sdl_events` repeats the cover check every
500ms with `SWP_NOACTIVATE`. A minimized game window is left alone.

These windows cover the primary monitor on this machine and are skipped:

- Discord overlay, class `Chrome_WidgetWin_1`, `ex=0x2800A8` (`WS_EX_TRANSPARENT`).
- NVIDIA GeForce Overlay, class `CEF-OSC-WIDGET`, `ex=0x08080080` (`WS_EX_NOACTIVATE`).
- TextInputHost, class `Windows.UI.Core.CoreWindow`, `DWMWA_CLOAKED` 2.
- Progman, the desktop shell.

Arena is the one window that matches. A window short of the monitor edges, such
as a maximized window that leaves the taskbar, does not match.

## Evidence

- Window enumeration of `\\.\DISPLAY1` (0,0 2560x1440) and `\\.\DISPLAY2`
  (-1440,-852 1440x2560), both 96 DPI. The five covering top-level windows are
  the four skipped ones above and Arena.
- `build-dist/ogrebattle64.exe` rebuilt with clang-cl after the change. A
  launch with the ROM at `assets/ogre64.z64` stayed running (pid 92916).
- The window was moved to (792,340) with `SWP_NOZORDER`. Two seconds later
  `GWL_EXSTYLE` was `0x118`, which includes `WS_EX_TOPMOST` (0x8). The move did
  not set that bit. `CopyFromScreen` of the window rect showed the title
  "Ogre Battle 64: Recomp" and the intro map. A later sample on the portrait
  monitor, which Arena does not cover, read `0x110`.
- An earlier in-process sequence that set `HWND_TOPMOST` and then
  `HWND_NOTOPMOST` returned success and still left Arena's picture in the
  window rect. That sequence is gone.

## Files

- `app/src/sdl_platform.cpp` — `place_game_window`, `maintain_game_window`.
- `PLAN.md`, `docs/DECISIONS.md`, this handoff.

No probes. The native source list owns `sdl_platform.cpp`; the browser target
does not compile it.
