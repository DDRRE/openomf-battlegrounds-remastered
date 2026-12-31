#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace game::hit_effect_packet {

using Point = std::array<float, 3>;

struct Effect {
	float damage, guide;
	uint32_t effect, reaction, type;
	Point point, direction, direction2;
	uint8_t flags;
};

inline bool finite(const Point &point) {
	return std::all_of(point.begin(), point.end(), [](float value) { return std::isfinite(value); });
}

inline constexpr Point point_low{-25, -5, -25};
inline constexpr Point point_high{25, 50, 25};
inline constexpr uint32_t version = 1;

inline std::optional<std::vector<uint8_t>> encode(const Effect &effect, const Point &origin) {
	if (!std::isfinite(effect.damage) || !std::isfinite(effect.guide) || !finite(origin) ||
	    !finite(effect.point) || !finite(effect.direction) || !finite(effect.direction2)) return std::nullopt;

	std::vector<uint8_t> bytes;
	bytes.reserve(31);
	auto little = [&](uint32_t value, unsigned count) {
		for (unsigned i = 0; i < count; ++i) bytes.push_back(uint8_t(value >> (8 * i)));
	};
	auto squeezed = [&](uint32_t value) {
		if (value < 0xfe) {
			little(value, 1);
		} else if (value < 0xffff) {
			little(0xfe, 1);
			little(value, 2);
		} else {
			little(0xff, 1);
			little(value, 4);
		}
	};
	auto ranged = [&](double value, double low, double high) {
		little(uint8_t((std::clamp(value, low, high) - low) * 255 / (high - low)), 1);
	};

	squeezed(version);
	// The two-argument native uses 0..50 on both sides of the version-1 packet.
	ranged(effect.damage, 0, 50);
	for (uint32_t field : {effect.effect, effect.reaction, effect.type}) squeezed(field);
	for (size_t axis = 0; axis < 3; ++axis)
		ranged(double(effect.point[axis]) - origin[axis], point_low[axis], point_high[axis]);
	for (const auto &direction : {effect.direction, effect.direction2})
		for (float component : direction) ranged(component, -20, 20);
	little(effect.flags, 1);
	little(std::bit_cast<uint32_t>(effect.guide), 4);
	return bytes;
}

inline std::optional<Effect> decode(std::span<const uint8_t> bytes, const Point &origin) {
	if (bytes.size() < 19 || bytes.size() > 31 || !finite(origin)) return std::nullopt;

	size_t position = 0;
	bool short_read = false;
	auto little = [&](unsigned count) {
		uint32_t value = 0;
		if (count > bytes.size() - position) {
			short_read = true;
			return value;
		}
		for (unsigned i = 0; i < count; ++i) value |= uint32_t(bytes[position++]) << (8 * i);
		return value;
	};
	auto squeezed = [&] {
		const auto marker = little(1);
		if (marker == 0xfe) return little(2);
		if (marker == 0xff) return little(4);
		return marker;
	};
	auto ranged = [&](double low, double high) {
		return float(low + little(1) * (high - low) / 255);
	};

	if (squeezed() != version) return std::nullopt;
	Effect effect{};
	effect.damage = float(little(1) * 50.0 / 255);
	effect.effect = squeezed();
	effect.reaction = squeezed();
	effect.type = squeezed();
	for (size_t axis = 0; axis < 3; ++axis)
		effect.point[axis] = ranged(point_low[axis], point_high[axis]) + origin[axis];
	for (auto *direction : {&effect.direction, &effect.direction2})
		for (float &component : *direction) component = ranged(-20, 20);
	effect.flags = uint8_t(little(1));
	effect.guide = std::bit_cast<float>(little(4));
	if (short_read || position != bytes.size() || !std::isfinite(effect.guide) || !finite(effect.point))
		return std::nullopt;
	return effect;
}

}  // namespace game::hit_effect_packet
