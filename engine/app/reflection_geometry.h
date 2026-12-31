#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace render {
struct ReflectionTriangle {
	std::array<float,3> a, b, c;
	std::array<float,3> colour;  // Approximate linear radiance when the hit is off-screen.
	std::array<float,2> uv_a{}, uv_b{}, uv_c{};
	int tile=-1;
	unsigned fighter=0;
};

// A small base-colour atlas for hits that the main camera cannot see.
// Tile edges are clamped within their own cell by the reflection shader.
struct ReflectionAtlas {
	static constexpr int tile_size=32;
	static constexpr int columns=16;
	static constexpr int size=tile_size*columns;
	std::vector<uint8_t> rgba;
};
}
