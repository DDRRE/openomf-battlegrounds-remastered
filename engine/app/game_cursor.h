#pragma once

#include <SDL.h>

#include <filesystem>
#include <memory>

#include "de/scene.h"

namespace app {

struct GameCursorDeleter {
	void operator()(SDL_Cursor *cursor) const { SDL_FreeCursor(cursor); }
};

using GameCursor = std::unique_ptr<SDL_Cursor, GameCursorDeleter>;

inline GameCursor activate_game_cursor(const std::filesystem::path &data_dir) {
	de::CursorImage image = de::read_game_cursor(data_dir);
	if (image.rgba.empty()) return {};
	SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormatFrom(image.rgba.data(), image.width, image.height,
	                                                        32, image.width * 4, SDL_PIXELFORMAT_RGBA32);
	if (!surface) return {};
	GameCursor cursor(SDL_CreateColorCursor(surface, image.hot_x, image.hot_y));
	SDL_FreeSurface(surface);
	if (cursor) SDL_SetCursor(cursor.get());
	return cursor;
}

}  // namespace app
