#include "speed_badge.hpp"

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "font.hpp"
#include "input_map.hpp"
#include "settings.hpp"

namespace ogre {
namespace {

constexpr uint32_t kSpeedBadgeHoldMs = 2000;
constexpr int kCaptureScale = 3;
constexpr int kCapturePad = 9;
constexpr uint8_t kBgRgb[3] = {10, 11, 14};
constexpr uint8_t kBorderRgb[3] = {198, 160, 92};
constexpr uint8_t kTextRgb[3] = {238, 238, 232};

struct BadgeState {
    bool initialized = false;
    SDL_Window* game_window = nullptr;
    int last_speed = -1;
    uint64_t hide_at_ms = 0;
    bool up = false;
    const char* shot_path = nullptr;
    std::vector<int> keys;
    size_t key_next = 0;
    uint32_t keys_at_ms = 1000;
    uint64_t keys_start_ms = 0;
    std::vector<int> pad_buttons;
    size_t pad_next = 0;
    uint32_t pad_at_ms = 1000;
};

BadgeState g_badge;
std::atomic<int> g_visible_speed{0};

std::string speed_text(int multiplier) {
    return std::to_string(multiplier) + "x";
}

uint32_t env_millis(const char* name, uint32_t fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] == '\0') {
        return fallback;
    }
    const long parsed = std::strtol(value, nullptr, 0);
    return parsed > 0 ? static_cast<uint32_t>(parsed) : 0;
}

std::vector<int> parse_key_list(const char* spec) {
    std::vector<int> steps;
    if (spec == nullptr) {
        return steps;
    }
    const std::string text = spec;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t comma = text.find(',', pos);
        std::string name = text.substr(pos, comma == std::string::npos ? std::string::npos
                                                                       : comma - pos);
        const size_t first = name.find_first_not_of(" \t");
        const size_t last = name.find_last_not_of(" \t");
        if (first != std::string::npos) {
            name = name.substr(first, last - first + 1);
        }
        if (!name.empty()) {
            if (name == "up" || name == "+" || name == "=" || name == "plus" ||
                name == "equals") {
                steps.push_back(1);
            }
            else if (name == "down" || name == "-" || name == "minus") {
                steps.push_back(-1);
            }
            else {
                std::fprintf(stderr, "[badge] OGRE_SPEED_KEYS: unknown step '%s'\n", name.c_str());
            }
        }
        if (comma == std::string::npos) {
            break;
        }
        pos = comma + 1;
    }
    return steps;
}

std::vector<int> parse_pad_list(const char* spec) {
    std::vector<int> buttons;
    if (spec == nullptr) {
        return buttons;
    }
    const std::string text = spec;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t comma = text.find(',', pos);
        std::string name = text.substr(pos, comma == std::string::npos ? std::string::npos
                                                                       : comma - pos);
        const size_t first = name.find_first_not_of(" \t");
        const size_t last = name.find_last_not_of(" \t");
        if (first != std::string::npos) {
            name = name.substr(first, last - first + 1);
        }
        if (!name.empty()) {
            std::string lowered = name;
            for (char& c : lowered) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            int code = -1;
            if (lowered == "r3" || lowered == "rightstick" || lowered == "r-stick") {
                code = SDL_CONTROLLER_BUTTON_RIGHTSTICK;
            }
            else {
                code = pad_button_from_name(lowered);
            }
            if (code >= 0) {
                buttons.push_back(code);
            }
            else {
                std::fprintf(stderr, "[badge] OGRE_SPEED_PAD: unknown button '%s'\n",
                             name.c_str());
            }
        }
        if (comma == std::string::npos) {
            break;
        }
        pos = comma + 1;
    }
    return buttons;
}

bool write_badge_ppm(const char* path, const std::string& text) {
    const int len = static_cast<int>(text.size());
    if (len <= 0) {
        return false;
    }
    const int text_w = (len * Font::kCellWidth - 1) * kCaptureScale;
    const int text_h = Font::kGlyphHeight * kCaptureScale;
    const int width = text_w + 2 * kCapturePad;
    const int height = text_h + 2 * kCapturePad;
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    auto put = [&](int x, int y, const uint8_t color[3]) {
        if (x < 0 || x >= width || y < 0 || y >= height) {
            return;
        }
        const size_t off = (static_cast<size_t>(y) * width + x) * 3;
        rgb[off] = color[0];
        rgb[off + 1] = color[1];
        rgb[off + 2] = color[2];
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool edge = (x == 0 || y == 0 || x == width - 1 || y == height - 1);
            put(x, y, edge ? kBorderRgb : kBgRgb);
        }
    }
    for (int i = 0; i < len; ++i) {
        const uint8_t* rows = font_glyph_rows(text[i]);
        if (rows == nullptr) {
            continue;
        }
        const int gx = kCapturePad + i * Font::kCellWidth * kCaptureScale;
        for (int row = 0; row < Font::kGlyphHeight; ++row) {
            const uint8_t bits = rows[row];
            for (int col = 0; col < Font::kGlyphWidth; ++col) {
                if ((bits >> (Font::kGlyphWidth - 1 - col)) & 1u) {
                    for (int dy = 0; dy < kCaptureScale; ++dy) {
                        for (int dx = 0; dx < kCaptureScale; ++dx) {
                            put(gx + col * kCaptureScale + dx,
                                kCapturePad + row * kCaptureScale + dy, kTextRgb);
                        }
                    }
                }
            }
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "P6\n" << width << " " << height << "\n255\n";
    out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    return static_cast<bool>(out);
}

void hide() {
    if (g_badge.up) {
        g_badge.up = false;
        g_visible_speed.store(0, std::memory_order_release);
        std::fprintf(stderr, "[badge] hidden\n");
        std::fflush(stderr);
    }
}

void show(int multiplier) {
    const std::string text = speed_text(multiplier);
    g_badge.up = true;
    g_badge.hide_at_ms = SDL_GetTicks64() + kSpeedBadgeHoldMs;
    g_visible_speed.store(multiplier, std::memory_order_release);
    std::fprintf(stderr, "[badge] %s shown for %ums\n", text.c_str(), kSpeedBadgeHoldMs);
    if (g_badge.shot_path != nullptr) {
        if (write_badge_ppm(g_badge.shot_path, text)) {
            std::fprintf(stderr, "[badge] wrote %s\n", g_badge.shot_path);
        }
        else {
            std::fprintf(stderr, "[badge] could not write %s\n", g_badge.shot_path);
        }
    }
    std::fflush(stderr);
}

void deliver_script_key() {
    if (g_badge.key_next >= g_badge.keys.size() || g_badge.game_window == nullptr) {
        return;
    }
    const uint64_t elapsed = SDL_GetTicks64() - g_badge.keys_start_ms;
    if (elapsed < static_cast<uint64_t>(g_badge.keys_at_ms) + g_badge.key_next * 150) {
        return;
    }
    const bool up = g_badge.keys[g_badge.key_next++] > 0;
    SDL_Event synthetic{};
    synthetic.type = SDL_KEYDOWN;
    synthetic.key.state = SDL_PRESSED;
    synthetic.key.repeat = 0;
    synthetic.key.windowID = SDL_GetWindowID(g_badge.game_window);
    synthetic.key.keysym.scancode = up ? SDL_SCANCODE_EQUALS : SDL_SCANCODE_MINUS;
    synthetic.key.keysym.sym = up ? SDLK_EQUALS : SDLK_MINUS;
    SDL_PushEvent(&synthetic);
}

void deliver_script_pad() {
    if (g_badge.pad_next >= g_badge.pad_buttons.size() || g_badge.game_window == nullptr) {
        return;
    }
    const uint64_t elapsed = SDL_GetTicks64() - g_badge.keys_start_ms;
    if (elapsed < static_cast<uint64_t>(g_badge.pad_at_ms) + g_badge.pad_next * 150) {
        return;
    }
    SDL_Event synthetic{};
    synthetic.type = SDL_CONTROLLERBUTTONDOWN;
    synthetic.cbutton.state = SDL_PRESSED;
    synthetic.cbutton.button = static_cast<Uint8>(g_badge.pad_buttons[g_badge.pad_next++]);
    SDL_PushEvent(&synthetic);
}

}

void speed_badge_init(SDL_Window* game_window) {
    g_badge.game_window = game_window;
    g_badge.keys = parse_key_list(std::getenv("OGRE_SPEED_KEYS"));
    g_badge.keys_at_ms = env_millis("OGRE_SPEED_KEYS_AT_MS", 1000);
    g_badge.pad_buttons = parse_pad_list(std::getenv("OGRE_SPEED_PAD"));
    g_badge.pad_at_ms = env_millis("OGRE_SPEED_PAD_AT_MS", 1000);
    g_badge.keys_start_ms = SDL_GetTicks64();
    if (const char* path = std::getenv("OGRE_CAPTURE_BADGE");
        path != nullptr && path[0] != '\0') {
        g_badge.shot_path = path;
    }
    g_badge.initialized = true;
}

void speed_badge_tick() {
    if (!g_badge.initialized) {
        return;
    }
    deliver_script_key();
    deliver_script_pad();

    const int speed = game_speed();
    if (g_badge.last_speed < 0) {
        g_badge.last_speed = speed;
        return;
    }
    if (speed != g_badge.last_speed) {
        g_badge.last_speed = speed;
        show(speed);
    }

    if (g_badge.up && SDL_GetTicks64() >= g_badge.hide_at_ms) {
        hide();
    }
}

void speed_badge_shutdown() {
    g_visible_speed.store(0, std::memory_order_release);
    g_badge.up = false;
    g_badge.initialized = false;
}

int speed_badge_visible_speed() {
    return g_visible_speed.load(std::memory_order_acquire);
}

}
