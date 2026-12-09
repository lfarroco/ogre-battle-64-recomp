#pragma once

#include <SDL.h>

namespace ogre {

void speed_badge_init(SDL_Window* game_window);
void speed_badge_tick();
void speed_badge_shutdown();
int speed_badge_visible_speed();

}
