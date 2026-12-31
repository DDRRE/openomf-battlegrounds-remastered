// Camera input shared between the normal chase view and the optional
// Practice orbit. No polling or access to the simulation.
#pragma once
#include "gamepad.h"
#include <algorithm>
#include <cmath>

namespace pad {

struct Look {
	bool ready = false;
	float x = 0;  // calibrated right stick, positive right
	float y = 0;  // positive down, also required for neutral gating
	bool rear = false;
};

inline Look look(const Frame &frame, const Bindings *bindings = nullptr) {
	constexpr int click = SDL_CONTROLLER_BUTTON_RIGHTSTICK;
	return frame.ready ? Look{true, frame.rx, frame.ry,
	    bindings && !bindings->bound(click) && (frame.down(click) || frame.hit(click))} : Look{};
}

// Normalized time, zero at release and one at the end of the spring.
inline float glance_return_scale(float u) { return 1 - u * u * (3 - 2 * u); }

class FlickLook {
	// Use the same slew limits as the free orbit. A one-sample full
	// flick takes ~103 ms to reach the edge, even if RS is already up.
	static constexpr float yaw_rate = .175f, pitch_rate = .074f; // degrees/ms
	static constexpr float yaw_max = 18.f, pitch_max = yaw_max * pitch_rate / yaw_rate;
	Look peak_{};
	float remaining_ = 0, elapsed_ = 0, duration_ = 0;
	float start_yaw_ = 0, start_pitch_ = 0;

	static float approach(float current, float target, float step) {
		return current + std::clamp(target - current, -step, step);
	}

public:
	void reset() { *this = {}; }

	// The caller owns neutral gating and view resets. Retain the current
	// angles on manual release of a pin, which can be well beyond 18°.
	void update(Look stick, uint32_t ms, float &yaw, float &pitch) {
		if (!stick.ready || !std::isfinite(stick.x) || !std::isfinite(stick.y)) {
			reset();
			yaw = pitch = 0;
			return;
		}
		if (!ms) return;
		float dt = float(std::min(ms, 50u));
		const float radius = std::hypot(stick.x, stick.y);
		if (radius > 1) { stick.x /= radius; stick.y /= radius; }
		auto steer = [&](Look desired, float step) {
			yaw = approach(yaw, desired.x * yaw_max, step * yaw_rate);
			pitch = approach(pitch, -desired.y * pitch_max, step * pitch_rate);
			elapsed_ = 0;
		};

		// Finish a quick outward stroke, even if the stick has sprung
		// back before the next sample. Its size follows the calibrated
		// stick continuously. A reversal cancels the previous stroke.
		if (radius > 0) {
			const float previous = std::hypot(peak_.x, peak_.y);
			const float dot = stick.x * peak_.x + stick.y * peak_.y;
			if (dot < .5f * std::min(1.f, radius) * previous) remaining_ = 0;
			if (!remaining_ || radius >= previous) {
				peak_ = stick;
				const float dx = stick.x - yaw / yaw_max;
				const float dy = stick.y + pitch / pitch_max;
				// Don't store a second impulse on the way back in. A
				// momentary rebound can never sustain a large reverse turn.
				const float span = std::max(std::abs(dx), std::abs(dy));
				remaining_ = stick.x * dx + stick.y * dy > 0 ?
				             std::min({1.f, radius, span}) * yaw_max / yaw_rate : 0.f;
			}
		}
		if (remaining_ > 0) {
			const float step = std::min(dt, remaining_);
			steer(peak_, step);
			remaining_ -= step;
			dt -= step;
		}
		if (dt <= 0) return;
		if (radius > 0) {
			steer(stick, dt);
			return;
		}
		if (!elapsed_) {
			start_yaw_ = yaw;
			start_pitch_ = pitch;
			// The cubic's peak slope is 1.5. A wide pin release must
			// also respect the normal orbit rates.
			duration_ = std::max({280.f, 1.5f * std::abs(yaw) / yaw_rate, 1.5f * std::abs(pitch) / pitch_rate});
		}
		elapsed_ = std::min(duration_, elapsed_ + dt);
		const float scale = glance_return_scale(elapsed_ / duration_);
		yaw = start_yaw_ * scale;
		pitch = start_pitch_ * scale;
	}
};

} // namespace pad
