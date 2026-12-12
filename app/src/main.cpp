// Ogre Battle 64: Person of Lordly Caliber - PC port app entry point.
//
// Boot flow:
//   1. SDL + window
//   2. register_game() with the recompiled entrypoint
//   3. register base overlays (section tables from recomp_overlays.inl)
//   4. select_rom() to validate/store the user's ROM
//   5. start_game() + recomp::start() (the runtime spawns the game thread,
//      which boots the recompiled code via `recomp_entrypoint`)
//
// The main thread stays in recomp::start's loop, pumping SDL events via the
// update_gfx callback until ultramodern::quit() is requested.

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <limits.h>
#include <string>
#include <thread>
#include <vector>

#include <SDL.h>

#if defined(_WIN32) && !defined(__MINGW32__)
// For the WinMain forwarder at the bottom of this file. WIN32_LEAN_AND_MEAN
// keeps windows.h small; the runtime's renderer_context.hpp defines it too, and
// an identical redefinition is harmless.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#if defined(_WIN32)
// RESTART GAME's relaunch (`GetModuleFileNameW`, `_wspawnv`, `_wputenv_s`). The
// include is repeated for a MinGW build, which the block above skips.
#include <process.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#if !defined(_WIN32)
// RESTART GAME's relaunch: posix_spawn, and the platform call that resolves this
// executable's own path (`_NSGetExecutablePath`, `/proc/self/exe`).
#include <spawn.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
// The relaunched process inherits the environment, including OGRE_RESTARTED.
extern char** environ;
#endif

#include "recomp.h"
#include "funcs.h"
#include "librecomp/game.hpp"
#include "librecomp/mods.hpp"

#include "game.hpp"
#include "crash_log.hpp"
#include "hd_backgrounds.hpp"
#include "launcher.hpp"
#include "input_map.hpp"
#include "overlay.hpp"
#include "settings.hpp"
#include "speed_badge.hpp"
#include "widescreen.hpp"
#include "sdl_platform.hpp"
#include "renderer.hpp"
#include "rsp.hpp"
#include "overlays.hpp"
#include "bank_overlays.hpp"
#include "save_import.hpp"

namespace ogre {
Platform g_platform;
}

namespace {

// A one-line explanation of a ROM rejection, for both the launcher screen and
// the console.
std::string rom_error_text(recomp::RomValidationError error, const std::string& path) {
    switch (error) {
        case recomp::RomValidationError::IncorrectVersion:
            return "This is a different version of Ogre Battle 64. The port needs the "
                   "USA Rev A dump (" +
                   std::string(ogre::INTERNAL_NAME) + ").";
        case recomp::RomValidationError::IncorrectRom:
            return "That file is not Ogre Battle 64 (" + path + ").";
        case recomp::RomValidationError::NotARom:
            return "That file is not an N64 ROM (" + path + ").";
        case recomp::RomValidationError::NotYet:
            return "That version of the game is not supported yet (" + path + ").";
        case recomp::RomValidationError::FailedToOpen:
            return "Could not open " + path + ".";
        default:
            return "Could not load " + path + ".";
    }
}

// A launch that names its ROM explicitly (the argument, OGRE_ROM, a ROM sitting
// next to the executable, or the copy the runtime stored on a previous run)
// boots straight away; `OGRE_LAUNCHER=1` asks for the start screen anyway.
bool launcher_forced() {
    const char* value = getenv("OGRE_LAUNCHER");
    return value != nullptr && value[0] != '\0' && strcmp(value, "0") != 0;
}

// `OGRE_MOD_TEST=1`: an installed mod normally forces the start screen, because
// the screen owns the mod toggles and a player must be able to turn a mod off
// before it runs. A scripted run needs the opposite, so this starts the game
// with `mods.json` as it stands and no screen. It is a bring-up and test knob,
// not a player-facing setting; `OGRE_LAUNCHER=1` still wins over it.
bool mod_test_run() {
    const char* value = getenv("OGRE_MOD_TEST");
    return value != nullptr && value[0] != '\0' && strcmp(value, "0") != 0;
}

}  // namespace

// Frames the game must have produced before an interactive exit goes through the
// runtime's teardown. The counter is the game's own (`D_800AEFA4`, read by
// overlay_frames_produced) and is 0 for the first several seconds of a boot, so
// anything well past 0 means the frame pump and the renderer are both up.
constexpr int kFirstFrameCount = 60;

namespace {

// The process's own arguments, kept for RESTART GAME. `update_gfx` runs from the
// runtime's frame callback and cannot see main's argc/argv.
int g_process_argc = 0;
char** g_process_argv = nullptr;

// Set when the overlay's RESTART GAME row has ended the run. `main` relaunches
// the process after the runtime's teardown instead of exiting.
bool g_restart_requested = false;

// Starts a fresh copy of the same executable, so the ROM boots again from the
// beginning, and leaves this process. The runtime's game thread boots the image
// once: `recomp::start` returns when `ultramodern::quit` is called, and the
// game's own threads are not joined after that (main's tail `_Exit`s for that
// reason), so a second `recomp::start` in the same process is not supported.
//
// The new copy is spawned rather than reached with `execv`. `execv` replaces the
// image in a process whose runtime threads are still alive, and it hangs there:
// the C library takes locks during exec that those threads can hold. A spawn
// leaves the threads to this process, which then leaves with `_Exit` (no atexit,
// no stdio flush, no static destructors), the same way the exit path does.
//
// `OGRE_RESTARTED=1` tells the new process to skip the start screen even when an
// installed mod would otherwise force it, so a restart lands back in the game.
// Never returns: on failure the process ends with an error rather than resuming
// a run that has already been torn down.
[[noreturn]] void relaunch_process() {
    // Restore stdout/stderr and join the capture threads. `crash_log::install`
    // replaces both with a pipe read by a thread in this process; a child that
    // inherited that pipe would write to it with no reader left, and every line
    // would be lost. `flush` dup2s the original descriptors back, so the new
    // process inherits the terminal or the redirected log file.
    ogre::crash_log::flush();
#if defined(_WIN32)
    wchar_t exe_path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (length == 0 || length == MAX_PATH) {
        fprintf(stderr, "[restart] could not resolve the executable path\n");
        fflush(nullptr);
        _Exit(EXIT_FAILURE);
    }
    _wputenv_s(L"OGRE_RESTARTED", L"1");
    std::vector<std::wstring> wide_args;
    wide_args.reserve(static_cast<size_t>(g_process_argc));
    for (int i = 0; i < g_process_argc; i++) {
        const char* arg = g_process_argv[i];
        const int needed = MultiByteToWideChar(CP_UTF8, 0, arg, -1, nullptr, 0);
        std::wstring wide(needed > 0 ? static_cast<size_t>(needed) : 0, L'\0');
        if (needed > 0) {
            MultiByteToWideChar(CP_UTF8, 0, arg, -1, wide.data(), needed);
        }
        wide_args.push_back(std::move(wide));
    }
    std::vector<const wchar_t*> argv;
    argv.reserve(wide_args.size() + 2);
    argv.push_back(exe_path);
    for (size_t i = 1; i < wide_args.size(); i++) {
        argv.push_back(wide_args[i].c_str());
    }
    argv.push_back(nullptr);
    if (_wspawnv(_P_NOWAIT, exe_path, argv.data()) == -1) {
        fprintf(stderr, "[restart] could not relaunch %ls\n", exe_path);
        fflush(nullptr);
        _Exit(EXIT_FAILURE);
    }
    _Exit(EXIT_SUCCESS);
#else
    std::string exe_path;
#if defined(__APPLE__)
    char apple_path[PATH_MAX];
    uint32_t apple_size = sizeof(apple_path);
    if (_NSGetExecutablePath(apple_path, &apple_size) == 0) {
        char resolved[PATH_MAX];
        exe_path = realpath(apple_path, resolved) != nullptr ? resolved : apple_path;
    }
#else
    char buffer[PATH_MAX];
    const ssize_t got = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (got > 0) {
        buffer[got] = '\0';
        exe_path = buffer;
    }
#endif
    if (exe_path.empty()) {
        fprintf(stderr, "[restart] could not resolve the executable path\n");
        fflush(nullptr);
        _Exit(EXIT_FAILURE);
    }
    setenv("OGRE_RESTARTED", "1", 1);
    pid_t child = 0;
    const int spawn_error =
        posix_spawn(&child, exe_path.c_str(), nullptr, nullptr, g_process_argv, environ);
    if (spawn_error != 0) {
        fprintf(stderr, "[restart] could not relaunch %s: %s\n", exe_path.c_str(),
                std::strerror(spawn_error));
        fflush(nullptr);
        _Exit(EXIT_FAILURE);
    }
    _Exit(EXIT_SUCCESS);
#endif
}

int64_t hang_dump_threshold_ms() {
    const char* value = getenv("OGRE_HANG_DUMP_MS");
    if (value == nullptr || value[0] == '\0') {
        return 5000;
    }
    if (strcmp(value, "0") == 0 || strcmp(value, "off") == 0 || strcmp(value, "false") == 0 ||
        strcmp(value, "no") == 0) {
        return 0;
    }
    char* end = nullptr;
    const long long parsed = strtoll(value, &end, 10);
    return (end != value && parsed > 0) ? static_cast<int64_t>(parsed) : 0;
}

void poll_hang_dump() {
    static const int64_t threshold_ms = hang_dump_threshold_ms();
    if (threshold_ms <= 0) {
        return;
    }
    static uint32_t last_count = 0;
    static int64_t last_advance_ms = 0;
    static bool dumped = false;
    static std::atomic<bool> in_flight{false};

    const uint32_t cur = ogre::display_list_count();
    if (cur == 0) {
        return;
    }
    const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now().time_since_epoch())
                               .count();
    if (cur != last_count) {
        last_count = cur;
        last_advance_ms = now_ms;
        dumped = false;
        return;
    }
    const int64_t elapsed_ms = now_ms - last_advance_ms;
    if (!dumped && elapsed_ms >= threshold_ms) {
        dumped = true;
        if (!in_flight.exchange(true, std::memory_order_acq_rel)) {
            std::thread([elapsed_ms, cur]() {
                fprintf(stderr,
                        "[hang-dump] no display list for %lldms (dl=%u), dumping queue snapshot\n",
                        static_cast<long long>(elapsed_ms), cur);
                fflush(stderr);
                if (uint8_t* rdram = ultramodern::get_rdram_base()) {
                    ultramodern::debug_dump_queue_snapshot(rdram);
                }
                fflush(stdout);
                fflush(stderr);
                in_flight.store(false, std::memory_order_release);
            }).detach();
        }
    }
}

}  // namespace

static void update_gfx(void*) {
    poll_hang_dump();
    // OGRE_SCENE=<name|hex>: boot straight into a screen (see bank_overlays.cpp).
    // Polled here because this callback runs once per frame.
    ogre::poll_scene();
    // The WIDESCREEN toggle is a function of the active scene (its ON state
    // turns RT64's Expand aspect ratio on for scene 0x03 only), and the scene
    // can change on any frame, so it is applied here beside poll_scene. The
    // return value is the *toggle* changing, which is the only thing that
    // changes the window's shape: a scene transition must not resize the window,
    // and while the toggle is on the 4:3 scenes are pillarboxed instead.
    if (ogre::widescreen_update()) {
        ogre::widescreen_fit_window(ogre::g_platform.window);
    }
    bool quit = false;
    ogre::pump_sdl_events(ogre::g_platform, &quit);
    // The Esc overlay owns a window of its own; drawing it here keeps it on the
    // main thread, where SDL's Cocoa backend requires window calls to happen.
    ogre::overlay_render();
    // The game-speed badge ("2x", "4x", ...) is a second window over the game
    // window's corner, on the same main thread, shown for a couple of seconds
    // after the multiplier changes.
    ogre::speed_badge_tick();
    // The overlay's MAIN tab carries EXIT GAME. It records the request instead
    // of ending the run itself, so this one exit path prints the dumps below and
    // calls ultramodern::quit for both the close button and the panel. The
    // predicate also holds the request until the boot has produced a frame,
    // because an exit inside the runtime's own startup hangs or crashes its
    // teardown; see ogre::overlay_quit_requested.
    if (ogre::overlay_quit_requested()) {
        fprintf(stderr, "[overlay] EXIT GAME\n");
        fflush(stderr);
        quit = true;
    }
    // RESTART GAME ends the run through the same teardown and then relaunches the
    // process. `main` performs the relaunch after `recomp::start` has returned and
    // the windows are shut down, so the new image starts from a clean display and
    // audio state.
    if (ogre::overlay_restart_requested()) {
        fprintf(stderr, "[overlay] RESTART GAME\n");
        fflush(stderr);
        g_restart_requested = true;
        quit = true;
    }
    if (quit) {
        // Closing the window is how an *interactive* run ends, so the dumps a
        // bounded run prints on its exit path have to print here too --
        // otherwise a session played by hand (`OGRE_COVER=1` for a coverage
        // census, `OGRE_PROFILE=1` for the hot list) produces nothing at all.
        // All are no-ops unless their env var is set. OGRE_DMA_TRACE=1 in
        // particular is how a hand-played hunt names a streamed module the port
        // has no record for (session 82/85), so it must survive a window close
        // the same way the bounded-run exit path lets it.
        ultramodern::debug_profile_dump();
        ultramodern::debug_cover_dump();
        ogre::dump_dma_trace();
        // OGRE_DUMP_RDRAM=<path>: the whole 8 MiB image, the same dump the
        // bounded-run exit path writes. Without this a hand-played session had
        // no way to produce one at all -- only `OGRE_EXIT_AFTER_MS` (which kills
        // the window mid-play) and the crash handler did (session 85: the credits
        // freeze wanted exactly this image and there was none).
        if (const char* dump_path = getenv("OGRE_DUMP_RDRAM")) {
            if (uint8_t* rdram = ultramodern::get_rdram_base()) {
                if (FILE* f = fopen(dump_path, "wb")) {
                    const size_t written = fwrite(rdram, 1, 0x800000, f);
                    fclose(f);
                    fprintf(stderr, "[SDL] dumped %zu bytes of rdram to %s\n", written, dump_path);
                } else {
                    fprintf(stderr, "[SDL] could not open %s for rdram dump\n", dump_path);
                }
            }
        }
        // Ending the run before the game has produced frames must not go through
        // the runtime's teardown. `ultramodern::quit` while the game thread is
        // inside `ultramodern::preinit`, or while RT64 is still building its
        // renderer, leaves `recomp::start` blocked in `game_thread.join` or
        // throws out of the shutdown (both seen on macOS). Leave the process
        // instead, exactly as the `OGRE_EXIT_AFTER_MS` path does
        // (`sdl_platform.cpp`) for the same reason: the OS reclaims the image,
        // and the dumps above hold what a diagnostic wants.
        if (ogre::overlay_frames_produced() < kFirstFrameCount) {
            fprintf(stderr, "[SDL] exiting before the game produced frames; "
                            "skipping the runtime teardown\n");
            fflush(nullptr);
            ogre::crash_log::flush();
            // A restart asked for before the first frame has no teardown to run:
            // replace the process now, which is the same fresh start the normal
            // path gives it.
            if (g_restart_requested) {
                relaunch_process();
            }
            _Exit(EXIT_SUCCESS);
        }
        ultramodern::quit();
    }
}

#if defined(_WIN32) && !defined(__MINGW32__)
// A click in a console with Quick Edit on starts a text selection, and the next
// write to that console blocks until the selection ends. The boot log is written
// on the thread that also pumps the game window, so that click freezes the
// window and Windows closes the process as an application hang. Clearing the
// mode requires ENABLE_EXTENDED_FLAGS in the same call; without that flag the
// clear is ignored.
static void disable_console_quick_edit() {
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (input == nullptr || input == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD mode = 0;
    if (!GetConsoleMode(input, &mode)) {
        return;
    }
    mode |= ENABLE_EXTENDED_FLAGS;
    mode &= ~static_cast<DWORD>(ENABLE_QUICK_EDIT_MODE);
    SetConsoleMode(input, mode);
}

static bool std_handle_is_redirected(DWORD std_handle) {
    const HANDLE h = GetStdHandle(std_handle);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) {
        return false;
    }
    const DWORD type = GetFileType(h);
    return type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE;
}
#endif

#if defined(_WIN32)
// Windows 11 stops honouring a process's timer-resolution request while its
// window is minimised or fully covered. SDL asks for 1 ms at init
// (SDL_HINT_TIMER_RESOLUTION), and the runtime waits for each VI with
// Sleep(ms) (`ultramodern::sleep_until`, timer.cpp). At the default 15.6 ms
// tick the VI wait overshoots, the VI thread skips retraces, the game builds
// fewer audio buffers, and the output queue runs dry: the pops heard when the
// game window loses the screen. Session 231 measured a minimised window at 45
// audio buffers/s and production 0.78, against 58/s and 1.00 visible.
// PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION in the control mask with the
// state bit clear opts the process out, so the 1 ms request always holds.
// OGRE_TIMER_THROTTLE=1 keeps the Windows default, for an A/B.
#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif
static void keep_timer_resolution_when_hidden() {
    const char* keep_default = getenv("OGRE_TIMER_THROTTLE");
    if (keep_default != nullptr && keep_default[0] != '\0' && strcmp(keep_default, "0") != 0) {
        fprintf(stderr, "[timer] OGRE_TIMER_THROTTLE: Windows may lower the timer resolution while the window is hidden\n");
        return;
    }
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    state.StateMask = 0;
    if (SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state))) {
        fprintf(stderr, "[timer] the 1 ms timer resolution holds while the window is minimised or covered\n");
    } else {
        // Windows 10 has no such throttling and rejects the flag; nothing is lost.
        fprintf(stderr, "[timer] timer-resolution throttling opt-out not available (error %lu)\n", GetLastError());
    }
}

static bool std_handle_is_missing(DWORD std_handle) {
    const HANDLE h = GetStdHandle(std_handle);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) {
        return true;
    }
    return GetFileType(h) == FILE_TYPE_UNKNOWN && GetLastError() == ERROR_INVALID_HANDLE;
}

static void reopen_stream_nul(FILE* stream) {
#if defined(__MINGW32__)
    FILE* nul = std::freopen("NUL", "w", stream);
    (void)nul;
#else
    FILE* nul = nullptr;
    freopen_s(&nul, "NUL", "w", stream);
#endif
}
#endif

int main(int argc, char** argv) {
    // Kept for RESTART GAME, which replaces this image with the same executable
    // and the same arguments once the run has been torn down.
    g_process_argc = argc;
    g_process_argv = argv;
#if defined(_WIN32) && !defined(__MINGW32__)
    // OGRE_CONSOLE=1: allocate a console and put the [boot] log in it. The
    // distributed build is a GUI-subsystem image, and AttachConsole below only
    // finds a console that the parent already has, so a double-click has none.
    // This is the Windows equivalent of running from a terminal, and the quickest
    // way to see where a boot stops (Zelda64Recomp's Windows build has the same
    // `--show-console` switch). It never runs unless the variable is set.
    //
    // Both branches keep a standard handle that the parent already redirected to
    // a file or a pipe (`ogrebattle64.exe ... > run.log 2>&1`, `| tee`). Reopening
    // such a stream on CONOUT$ sent the whole log to the terminal and left the
    // redirect target empty. Only a stream with no handle, or one on a character
    // device (a console), is moved to the console.
    const bool stdout_redirected = std_handle_is_redirected(STD_OUTPUT_HANDLE);
    const bool stderr_redirected = std_handle_is_redirected(STD_ERROR_HANDLE);
    if (getenv("OGRE_CONSOLE") != nullptr && GetConsoleWindow() == nullptr && AllocConsole()) {
        FILE* console = nullptr;
        freopen_s(&console, "CONIN$", "r", stdin);
        if (!stdout_redirected) {
            freopen_s(&console, "CONOUT$", "w", stdout);
        }
        if (!stderr_redirected) {
            freopen_s(&console, "CONOUT$", "w", stderr);
        }
        SetConsoleOutputCP(CP_UTF8);
        disable_console_quick_edit();
    }
    // A developer who runs the .exe from a terminal expects the [boot] log there,
    // and AttachConsole gives it to them without ever creating a window: it
    // attaches only when the parent already has a console (a double-click from
    // Explorer has none, so it fails and is ignored). This runs before
    // crash_log::install so the capture forwards to the console like any other
    // terminal.
    else if (!(stdout_redirected && stderr_redirected) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* console = nullptr;
        if (!stdout_redirected) {
            freopen_s(&console, "CONOUT$", "w", stdout);
        }
        if (!stderr_redirected) {
            freopen_s(&console, "CONOUT$", "w", stderr);
        }
        disable_console_quick_edit();
    }
#endif
#if defined(_WIN32)
    if (std_handle_is_missing(STD_OUTPUT_HANDLE)) {
        reopen_stream_nul(stdout);
    }
    if (std_handle_is_missing(STD_ERROR_HANDLE)) {
        reopen_stream_nul(stderr);
    }
#endif

    // --- crash reporting -----------------------------------------------------
    // Capture stdout/stderr and arm the fatal handlers before anything else, so
    // a crash anywhere in the boot still leaves `error.log` beside the
    // executable. The path is re-pointed at the resolved config directory once
    // that is known (below); the two differ only when the executable's own
    // directory is read-only.
    ogre::crash_log::install(ogre::executable_directory());

    // Read the user's OGRE_CAPTURE_PRESENT once, before the runtime creates its
    // present thread. The console's `snap` command toggles the presented-frame
    // capture through ogre_present_capture_path() and not through the
    // environment: the UCRT's putenv copies the string it is given, so the old
    // install-and-mangle entry stayed enabled on Windows and RT64 read a buffer
    // destination as a texture on the first present (session 107). See the block
    // comment in sdl_platform.cpp.
    ogre::console::init_capture_env();
#if defined(_WIN32)
    keep_timer_resolution_when_hidden();
#endif

    // OGRE_SMOKE=1: prove that the packaged binary loads and reaches main, then
    // exit 0. `tools/smoke-dist.sh` runs this on the machine that built the
    // package, so a loader failure (a missing DLL beside the .exe) or a broken
    // entry point fails the release instead of reaching a player as "nothing
    // happens" (session 94). SDL is attempted and reported, but a hosted runner
    // with no display or GPU must not fail the package for that, so the result
    // does not change the exit code.
    if (getenv("OGRE_SMOKE") != nullptr) {
        fprintf(stderr, "[smoke] main reached\n");
        // The capture must be off unless the player set the variable; a stale
        // entry is what crashed the v0.4.0 Windows build on the first present.
        // smoke-dist.sh asserts this line.
        const char* capture_path = ogre::console::ogre_present_capture_path();
        fprintf(stderr, "[smoke] capture path: %s\n",
                capture_path != nullptr ? capture_path : "(unset)");
        if (ogre::init_sdl()) {
            fprintf(stderr, "[smoke] sdl ok\n");
            ogre::shutdown_sdl(ogre::g_platform);
        } else {
            fprintf(stderr, "[smoke] sdl unavailable (not a failure)\n");
        }
        fflush(nullptr);
        ogre::crash_log::flush();
        return EXIT_SUCCESS;
    }

    // OGRE_CRASH_TEST=<segv|bus|abrt|fpe|ill>: raise that signal now, so a
    // packaged build's error.log can be checked without provoking a real crash.
    if (const char* crash = getenv("OGRE_CRASH_TEST")) {
        int sig = 0;
        if (strcmp(crash, "segv") == 0) sig = SIGSEGV;
        else if (strcmp(crash, "abrt") == 0) sig = SIGABRT;
        else if (strcmp(crash, "fpe") == 0) sig = SIGFPE;
        else if (strcmp(crash, "ill") == 0) sig = SIGILL;
#ifdef SIGBUS
        else if (strcmp(crash, "bus") == 0) sig = SIGBUS;
#endif
        if (sig != 0) {
            fprintf(stderr, "[boot] OGRE_CRASH_TEST=%s: raising signal %d\n", crash, sig);
            // Let the capture threads drain the line above into the ring before
            // the report is written; otherwise the smoke test's check of the
            // report races them.
            std::fflush(nullptr);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            std::raise(sig);
        }
    }

    // --- SDL + window --------------------------------------------------------
    fprintf(stderr, "[boot] init_sdl...\n");
    if (!ogre::init_sdl()) {
        // No window exists yet, so without this a failed boot is indistinguishable
        // from "the program does nothing" (no console, no file).
        ogre::report_boot_failure(std::string("SDL could not start: ") + SDL_GetError());
        return EXIT_FAILURE;
    }
    // OGRE_TAP_MS / OGRE_EXIT_AFTER_MS make a run self-driving and bounded (see
    // sdl_platform.hpp); both are off unless set.
    ogre::configure_automation(ogre::g_platform);

    // OGRE_PROFILE=1: sample every game thread's current recompiled function so
    // a "busy but not rendering" stall can be attributed to real work.
    if (getenv("OGRE_PROFILE") != nullptr) {
        ultramodern::debug_profile_start();
    }

    // OGRE_COVER=1: census which recompiled functions a run enters (the entry
    // counters only, no sampling thread). tools/recompcov.py joins the dump with
    // the port's registered entries, so "how much of the game did this run
    // execute?" is a number.
    if (getenv("OGRE_COVER") != nullptr) {
        ultramodern::debug_cover_start();
    }

    fprintf(stderr, "[boot] window ok\n");

    // --- runtime config path ------------------------------------------------
    // The config dir is where the runtime keeps the ROM it stored, the battery
    // save and mods. A distributable build keeps all of it in the executable's
    // own folder, so `saves/<game id>.bin` lands right beside the app;
    // OGRE_PREF_DIR still overrides (the test harnesses use it), and a
    // read-only install location falls back to the platform preference dir.
    const std::filesystem::path pref_dir = ogre::resolve_pref_dir();
    // error.log follows the save: the executable's own directory, unless it is
    // read-only and the config directory fell back to the platform preference
    // directory.
    ogre::crash_log::set_directory(pref_dir);
    recomp::register_config_path(pref_dir);
    // Player-editable controller bindings live beside the save file
    // (`controls.cfg`). A missing file leaves the built-in map.
    ogre::load_input_map(pref_dir);
    // The player's game speed (`settings.cfg`) is applied to the runtime here,
    // before the game starts; `OGRE_SPEED` overrides it for a developer run.
    ogre::load_settings(pref_dir);
    // The HD-background pack (`mods/backgrounds/`) is read here, before the
    // game boots, and is a no-op when no pack is installed. The generated
    // njpeg readback calls `ogre_hd_background()` for every pass it copies.
    ogre::hd_backgrounds_init(pref_dir);
    fprintf(stderr, "[boot] config path ok: %s\n", pref_dir.string().c_str());

    // --- game registration ----------------------------------------------------
    recomp::GameEntry entry;
    entry.rom_hash = ogre::ROM_HASH;
    entry.internal_name = std::string(ogre::INTERNAL_NAME);
    entry.display_name = std::string(ogre::DISPLAY_NAME);
    entry.game_id = std::u8string(ogre::GAME_ID);
    // The id mods target. `recomp::register_game` registers it with the runtime's
    // mod system, and `wait_for_game_started` loads the enabled mods only when
    // this is non-empty (librecomp/src/recomp.cpp). It stayed empty until the mod
    // system was wired up, so every mod in `mods/` was opened, parsed and thrown
    // away.
    entry.mod_game_id = std::string(ogre::MOD_GAME_ID);
    entry.entrypoint_address = ogre::ENTRYPOINT_ADDRESS;
    entry.entrypoint = recomp_entrypoint;
    // Register streamed overlays A/B/C after init_overlays() clears the map,
    // then arm the streamed-overlay bank swap (records the game DMA's into
    // overlay C's RAM from a different bank — see bank_overlays.cpp).
    entry.on_init_callback = [](uint8_t* rdram, recomp_context* ctx) {
        ogre::register_streamed_overlays();
        ogre::register_bank_overlays();
    };
    // OB64's save is a battery-backed cartridge save, and the chip is **SRAM**
    // (32 KiB). Evidence, session 66:
    //   * mupen64plus's game database gives SaveType=SRAM for this exact ROM
    //     (CRC 0ADAECA7 B17F9795, entry EBB4B4D2808DF427AAA3085A41B8A954),
    //     with Mempak=Yes for the unrelated Controller Pak copy/backup feature.
    //   * The game's own code: func_8008A040 builds the OSPiHandle with
    //     baseAddress 0xA8000000 (the SRAM window) and func_8008A0F0 (its DMA
    //     wrapper) uses it. The boot accessors func_80074CF0.. read the whole
    //     0x8000 bytes in 256-byte DMAs at device offsets 0..0x7F00, and the
    //     commit func_80074C58 writes the whole image back in 256-byte DMAs with
    //     direction 1. Save slots are 0x1850 (6224) bytes at offset 0x10.
    //   * No EEPROM/FlashRAM command protocol is present (osFlashInit /
    //     osEepromProbe are never called; there is no FlashRAM command DMA).
    // The DMA path is the game's own non-bridged func_8008BC40 -> D_800AA408
    // queue; librecomp/src/pi.cpp's inline PI handler resolves the device from
    // the OSPiHandle stored in the OSIoMesg (see init_pi_manager).
    entry.save_type = recomp::SaveType::Sram;
    entry.is_enabled = true;
    entry.has_compressed_code = false;

    recomp::register_game(entry);
    fprintf(stderr, "[boot] game registered\n");

    // --- mods -----------------------------------------------------------------
    // Create `<config>/mods` and `<config>/mod_config`, then open every mod in
    // `mods/` and apply `mods.json`. `recomp::start` repeats both calls before it
    // boots (librecomp/src/recomp.cpp), which is safe: `scan_mod_folder` starts
    // with `close_mods()`, and the second pass re-reads `mods.json`. Scanning
    // here is what lets the start screen list the installed mods and write a
    // toggle before the game starts.
    recomp::mods::initialize_mods();
    recomp::mods::scan_mods();
    const std::vector<recomp::mods::ModDetails> installed_mods =
        recomp::mods::get_all_mod_details(entry.mod_game_id);
    fprintf(stderr, "[boot] %zu mod(s) installed in %s\n", installed_mods.size(),
            recomp::mods::get_mods_directory().string().c_str());

    // --- base overlays (entry + main sections) --------------------------------
    ogre::register_base_overlays();
    fprintf(stderr, "[boot] overlays registered\n");

    // --- ROM selection --------------------------------------------------------
    // Order: an explicit argument, OGRE_ROM, a ROM sitting next to the
    // executable, the copy the runtime stored on a previous run, the repo's
    // assets/ (development), then the start screen.
    std::filesystem::path rom_path;
    if (argc > 1) {
        rom_path = argv[1];
    }
    else if (const char* env_rom = getenv("OGRE_ROM"); env_rom != nullptr && env_rom[0] != '\0') {
        rom_path = env_rom;
    }
    else if (!launcher_forced()) {
        rom_path = ogre::find_exe_rom(ogre::executable_directory());
    }

    std::u8string game_id = entry.game_id;
    bool explicit_rom = !rom_path.empty();

    if (!explicit_rom) {
        const std::filesystem::path stored = pref_dir / entry.stored_filename();
        std::error_code exists_ec;
        if (std::filesystem::is_regular_file(stored, exists_ec)) {
            // The runtime stored (and hash-checked) this ROM on an earlier run,
            // so booting it directly is what makes the second launch skip the
            // start screen. If it no longer validates, select_rom deletes it.
            rom_path = stored;
        }
        else if (std::filesystem::exists("assets/ogre64.z64")) {
            rom_path = "assets/ogre64.z64";
        }
    }

    // Validates and stores a candidate ROM; empty string means success. The
    // start screen calls this for every click/drop, so a wrong file is a
    // message on the screen rather than a process exit.
    auto accept_rom = [&game_id](const std::filesystem::path& candidate) -> std::string {
        auto chosen = recomp::select_rom(candidate, game_id);
        if (chosen == recomp::RomValidationError::Good) {
            std::fprintf(stderr, "[boot] rom ok: %s\n", candidate.string().c_str());
            return {};
        }
        return rom_error_text(chosen, candidate.string());
    };

    std::string launcher_error;
    if (!rom_path.empty()) {
        fprintf(stderr, "[boot] selecting rom %s\n", rom_path.string().c_str());
        const auto result = recomp::select_rom(rom_path, game_id);
        if (result != recomp::RomValidationError::Good) {
            const std::string message = rom_error_text(result, rom_path.string());
            if (explicit_rom) {
                fprintf(stderr, "%s\n", message.c_str());
                return EXIT_FAILURE;
            }
            // The remembered ROM is unusable now: show the start screen with
            // the reason instead of guessing.
            fprintf(stderr, "[boot] stored rom unusable (%s); showing the launcher\n",
                    message.c_str());
            launcher_error = message;
            rom_path.clear();
        }
        else {
            fprintf(stderr, "[boot] rom ok\n");
        }
    }

    // RESTART GAME relaunches the process with this set, so a restart lands back
    // in the game even when an installed mod would otherwise force the start
    // screen. The screen exists to let the player turn a mod off before it runs,
    // and a restart keeps the mod set the run already had.
    const bool restarted_run = [] {
        const char* value = std::getenv("OGRE_RESTARTED");
        return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
    }();

    if (rom_path.empty() ||
        (!installed_mods.empty() && !mod_test_run() && !restarted_run) ||
        (launcher_forced() && !restarted_run)) {
        // The start screen is the whole interface: it returns the path of a ROM
        // it has already validated, or empty if the user closed the window.
        //
        // It also owns the mod toggles, and for that reason it is shown even when
        // a ROM is ready. A vanilla install (no mods in `mods/`) still boots
        // straight away, so the "put the ROM next to the app and launch" flow is
        // unchanged; an install with mods gets one screen where the player can
        // turn them off. `OGRE_LAUNCHER=1` forces the screen, and a command-line
        // ROM still boots directly when nothing is installed.
        ogre::LauncherContext context;
        context.pref_dir = pref_dir;
        context.initial_error = launcher_error;
        context.ready_rom = rom_path;
        context.mod_game_id = std::string(ogre::MOD_GAME_ID);
        context.accept_rom = accept_rom;
        rom_path = ogre::run_launcher(context);
        if (rom_path.empty()) {
            fprintf(stderr, "[boot] no ROM selected; exiting\n");
            return EXIT_SUCCESS;
        }
    }

    // --- window for the game ---------------------------------------------------
    // The start screen owned a window of its own; the game gets a fresh one so
    // the window flags (Metal/Vulkan) and the renderer attach to a clean
    // surface.
    fprintf(stderr, "[boot] create_window...\n");
    auto window_handle = ogre::create_window(ogre::g_platform, "Ogre Battle 64: Recomp");
    if (ogre::g_platform.window == nullptr) {
        ogre::report_boot_failure(std::string("The game window could not be created: ") +
                                  SDL_GetError());
        return EXIT_FAILURE;
    }
    fprintf(stderr, "[boot] window ok\n");

    // --- in-game overlay --------------------------------------------------------
    // The Esc panel is a borderless window placed over the game window, so it is
    // set up once the window exists and before any frame is presented.
    ogre::overlay_init(ogre::g_platform, pref_dir, std::string(ogre::MOD_GAME_ID));
    // The speed badge is positioned over the game window, so it is initialized
    // beside the overlay. It creates no window of its own until the speed
    // changes.
    ogre::speed_badge_init(ogre::g_platform.window);

    // --- OGRE_SAVE: start from a save file as the battery ----------------------
    // The runtime loads `<config>/saves/<game id>.bin` on the game's first SRAM
    // access, which happens after recomp::start, so install it here. Accepts the
    // port's own 32 KiB image, an emulator wrapper of it, a DexDrive .N64
    // Controller Pak dump or a bare pak; see save_import.cpp.
    ogre::apply_ogre_save(pref_dir, game_id, rom_path);

    // --- runtime configuration --------------------------------------------------
    recomp::Configuration cfg;
    cfg.project_version = recomp::Version(0, 1, 0);
    cfg.window_handle = window_handle;
    cfg.rsp_callbacks = ogre::make_rsp_callbacks();
    cfg.renderer_callbacks = {.create_render_context = ogre::create_renderer};
    cfg.audio_callbacks = ogre::make_audio_callbacks();
    cfg.input_callbacks = ogre::make_input_callbacks();
    cfg.gfx_callbacks = {.create_gfx = nullptr, .create_window = nullptr, .update_gfx = update_gfx};
    cfg.events_callbacks = ogre::make_events_callbacks();
    cfg.error_handling_callbacks = ogre::make_error_handling_callbacks();
    cfg.threads_callbacks = ogre::make_threads_callbacks();

    ultramodern::MessageQueueControl mqc;
    // VI retraces are NOT requeued: requeuing a dropped retrace keeps the
    // external-message backlog alive, which floods the VI-manager's queue so
    // it never blocks on recv — starving every lower-priority thread parked in
    // the running queue (the cooperative scheduler only preempts to a strictly
    // higher priority). On real hardware retraces are paced by the VI
    // interrupt; dropping a retrace when the queue is momentarily full just
    // makes the game wait for the next one.
    mqc.requeue_vi = false;
    mqc.requeue_ai = false;
    ultramodern::set_message_queue_control(mqc);

    // --- boot -------------------------------------------------------------------
    // Start the runtime first: it spawns the VI/audio/gfx/threads and the game
    // thread (which waits for the game status). Then start the game from a
    // separate thread so the VI thread has already entered its dummy-mode phase
    // (start_game before recomp::start skips set_dummy_vi and the VI thread
    // crashes on a null mode).
    fprintf(stderr, "[boot] recomp::start...\n");

    std::thread game_starter{[game_id] {
        ultramodern::sleep_milliseconds(500);
        fprintf(stderr, "[boot] start_game...\n");
        recomp::start_game(game_id, "");
    }};

    recomp::start(cfg);  // blocks until ultramodern::quit()

    game_starter.join();
    ogre::overlay_shutdown();
    ogre::speed_badge_shutdown();
    ogre::shutdown_sdl(ogre::g_platform);
    // RESTART GAME: the run has been torn down and both windows are gone, so
    // replacing the image now gives the new boot a clean display and audio
    // state. This does not return.
    if (g_restart_requested) {
        relaunch_process();
    }
    // The runtime does not join the game's own threads, so they are still
    // running recompiled code here. Running the C++ static destructors (what
    // `return` does next) with them live is a race, and it is what made closing
    // the window freeze the process (the runtime no longer unmaps RDRAM on
    // quit; see recomp::start). Leave now instead. crash_log::flush() drains
    // the captured log first, because _Exit skips the atexit handler.
    ogre::crash_log::flush();
    _Exit(EXIT_SUCCESS);
}

#if defined(_WIN32) && !defined(__MINGW32__)
// The distributed Windows build is a GUI-subsystem binary (WIN32_EXECUTABLE in
// app/CMakeLists.txt) so it allocates no console window. That subsystem's CRT
// entry point is WinMainCRTStartup, which calls WinMain; the app keeps its own
// `main`, so forward. MinGW is not compiled here: its CRT already forwards
// WinMain to main, and a second definition would be a duplicate symbol.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return main(__argc, __argv);
}
#endif
