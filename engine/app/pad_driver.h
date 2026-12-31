// Select the SDL2 joystick driver before any SDL device discovery.
// Keep device ownership, hotplug, action bindings and neutral gates in SDL.
#pragma once
#include <SDL.h>
#include <cstdio>
#include <string_view>

namespace pad {
inline void select_driver() {
#ifdef _WIN32
	const char *choice = SDL_getenv("OPENBG_PAD_DRIVER");
	const std::string_view driver = choice ? choice : "";
	if (driver == "sdl") {
		fprintf(stderr, "[pad] using original SDL driver preferences\n");
		return;
	}
	if (!driver.empty() && driver != "xinput")
		fprintf(stderr, "[pad] unknown OPENBG_PAD_DRIVER, expected xinput or sdl\n");

	// Some Windows setups deliver only the XInput-correlated triggers to
	// SDL's RawInput driver. Use SDL's XInput path directly. No registry
	// edits or extra polling. Preserve explicit SDL environment preferences
	// unless this process specifically requested the XInput preset.
	const auto priority = driver == "xinput" ? SDL_HINT_OVERRIDE : SDL_HINT_DEFAULT;
	SDL_SetHintWithPriority("SDL_JOYSTICK_RAWINPUT", "0", priority);
	SDL_SetHintWithPriority("SDL_JOYSTICK_WGI", "0", priority);
	SDL_SetHintWithPriority("SDL_XINPUT_ENABLED", "1", priority);
	fprintf(stderr, "[pad] Windows preferences XInput=%d RawInput=%d WGI=%d\n",
	        int(SDL_GetHintBoolean("SDL_XINPUT_ENABLED", SDL_TRUE)),
	        int(SDL_GetHintBoolean("SDL_JOYSTICK_RAWINPUT", SDL_TRUE)),
	        int(SDL_GetHintBoolean("SDL_JOYSTICK_WGI", SDL_TRUE)));
#endif
}
} // namespace pad
