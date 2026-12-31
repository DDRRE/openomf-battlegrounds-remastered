#pragma once

#include <SDL.h>

namespace app {

inline bool borderless(SDL_Window *window) {
	return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
}

inline bool set_borderless(SDL_Window *window, bool enabled) {
	return borderless(window) == enabled || SDL_SetWindowFullscreen(window, enabled ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) == 0;
}

inline bool fullscreen_shortcut(const SDL_KeyboardEvent &key) {
	const auto mod = key.keysym.mod;
	return !(mod & (KMOD_CTRL | KMOD_GUI)) &&
	       ((key.keysym.sym == SDLK_F10 && !(mod & KMOD_ALT)) ||
	        ((key.keysym.sym == SDLK_RETURN || key.keysym.sym == SDLK_KP_ENTER) && (mod & KMOD_ALT)));
}

}  // namespace app
