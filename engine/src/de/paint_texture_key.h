#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace de {

inline void append_paint_ref(std::string &key, uint64_t serial, uint32_t index) {
	key += std::to_string(serial) + ":" + std::to_string(index) + ";";
}

inline void append_paint_key(std::string &key, const std::array<std::array<float, 3>, 3> &paint) {
	for (const auto &row : paint)
		key.append(reinterpret_cast<const char *>(row.data()), row.size() * sizeof(float));
}

inline std::string paint_texture_key(uint64_t serial, uint32_t index,
                                     const std::array<std::array<float, 3>, 3> &paint,
                                     const std::string &scaled, const std::string &statics) {
	std::string key;
	append_paint_ref(key, serial, index);
	append_paint_key(key, paint);
	return key + scaled + "|" + statics;
}

}  // namespace de
