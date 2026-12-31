// Optional view yaw only, in degrees. No device polling, game state,
// projection, camera selection or environment reads in this helper.
#pragma once

#include "pad_flick.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace pad {

class Glance {
public:
	enum class Mode { Off, Fixed25, Capped, Wide55, Persistent, Fixed18, Flick, Evade, Swivel };
	static bool moves_camera(Mode mode) { return mode != Mode::Off && mode != Mode::Evade; }

	// Accept the direct result of getenv("OPENBG_GLANCE"). Fail closed.
	static Mode parse(const char *value) {
		std::string_view s = value ? value : "";
		if (s == "evade") return Mode::Evade;
		if (s == "flick") return Mode::Flick;
		if (s == "swivel") return Mode::Swivel;
		if (s == "18") return Mode::Fixed18;
		if (s == "25") return Mode::Fixed25;
		if (s == "cap") return Mode::Capped;
		if (s == "55") return Mode::Wide55;
		if (s == "hold") return Mode::Persistent;
		return Mode::Off;
	}

	void configure(Mode mode, uint32_t return_ms = 0) {
		if (mode == mode_ && return_ms == return_ms_) return;
		mode_ = mode;
		return_ms_ = return_ms;
		flick_.reset();
		yaw_ = 0;
		elapsed_ = 0;
		wait_for_center_ = false;
	}

	// Call on a camera cut, spectator view or manual recenter. Stick
	// deflection from the old view must not swing the next camera.
	void reset() {
		flick_.reset();
		yaw_ = 0;
		elapsed_ = 0;
		wait_for_center_ = true;
	}

	// One call per accepted controller sample. Apply the result relative
	// to the current unmodified camera, never to the preceding view.
	float update(Look input, int64_t elapsed_ms, float horizontal_fov_degrees) {
		if (!moves_camera(mode_)) return 0;
		if (!input.ready || !std::isfinite(input.x) || !std::isfinite(input.y) ||
		    !(horizontal_fov_degrees > 0 && horizontal_fov_degrees < 180)) {
			reset();
			return 0;
		}
		const float x = std::clamp(input.x, -1.f, 1.f);
		const auto frame_ms = uint32_t(std::clamp<int64_t>(elapsed_ms, 0, UINT32_MAX));
		if (wait_for_center_) {
			// Gamepad::sample zeroes both axes inside the calibrated
			// circle. Crossing the vertical axis does not rearm a pan.
			wait_for_center_ = x != 0 || input.y != 0;
			return 0;
		}
		if (mode_ == Mode::Flick) {
			// Keep the authored eye and elevation in regular play. Both
			// axes still participate in the neutral check after a cut.
			float unused_pitch = 0;
			flick_.update({true, x}, frame_ms, yaw_, unused_pitch);
			return yaw_;
		}
		if (mode_ == Mode::Persistent) {
			// Bounded free look, with a stall cap. Retain yaw on release.
			yaw_ = std::clamp(yaw_ + x * 0.12f * std::min(100u, frame_ms), -145.f, 145.f);
			return yaw_;
		}

		float limit = mode_ == Mode::Fixed18 ? 18.f : 25.f;
		if (mode_ == Mode::Capped) limit = std::max(0.f, 0.5f * horizontal_fov_degrees - 10.f);
		if (mode_ == Mode::Wide55) limit = 55.f;
		if (x != 0) {
			yaw_ = limit * x;
			elapsed_ = 0;
			return yaw_;
		}
		// Cubic ease from the last requested angle, independent of frame
		// count. Re-clamp on a narrower viewport even during the return.
		elapsed_ += std::min(frame_ms, return_ms_ - elapsed_);
		if (elapsed_ == return_ms_) {
			yaw_ = 0;
			return 0;
		}
		float u = float(elapsed_) / float(return_ms_);
		return std::clamp(yaw_ * glance_return_scale(u), -limit, limit);
	}

private:
	FlickLook flick_;
	Mode mode_ = Mode::Off;
	uint32_t return_ms_ = 0, elapsed_ = 0;
	float yaw_ = 0;
	bool wait_for_center_ = false;
};

}  // namespace pad
