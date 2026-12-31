#pragma once

#include <algorithm>
#include <cstdint>

namespace app {

// Live windows consume complete milliseconds on each presentation opportunity.
// The fractional remainder keeps the simulation clock accurate at any refresh rate.
inline uint32_t take_frame_ms(double &pending, uint32_t minimum, uint32_t cap) {
	if (pending < minimum) return 0;
	const auto elapsed = uint32_t(std::min(pending, double(cap)));
	pending = pending > cap ? 0. : pending - elapsed;
	return elapsed;
}

}  // namespace app
