// Strict archive and editor fixture counts. The two later patches share the
// get-hit marker with 2.123, so use their stock Fighter archive to tell them apart.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "de/md5.h"

namespace stock {

struct Inventory {
	const char *build;
	std::size_t objects, meshes, obsolete, classes;
	std::size_t images, sounds, scripts, arenas, help;
};

inline Inventory inventory(const std::filesystem::path &dir) {
	constexpr std::array<uint8_t, 16> fighter_2151 = {0xad, 0xa8, 0x1f, 0x91, 0x6f, 0x2d, 0xab, 0xb5,
	                                                0x4f, 0x91, 0xe8, 0xac, 0xd4, 0xcb, 0x42, 0x22};
	constexpr std::array<uint8_t, 16> fighter_2172 = {0xe5, 0xb2, 0x80, 0xfe, 0x10, 0x9d, 0xa4, 0x6b,
	                                                0xc2, 0xef, 0x37, 0x65, 0x3f, 0xc7, 0x28, 0xd6};
	std::ifstream f(dir / "Fighter.DEObjects", std::ios::binary);
	const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f), {}};
	const auto fighter = de::md5(bytes);
	if (fighter == fighter_2151) return {"2151", 28555, 1001, 36, 258, 2266, 258, 856, 52, 167};
	if (fighter == fighter_2172) return {"2172", 28611, 1001, 36, 258, 2266, 258, 856, 52, 167};
	return {"2123", 28337, 966, 36, 255, 2251, 255, 288 + 255 + 286, 26 + 25, 166};
}

}  // namespace stock
