// Optional, local Practice input only. No device reads, camera queries,
// actor selection, persistence or simulation writes.
#pragma once

#include "gamepad.h"
#include "game/runtime.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace pad {

class Trial {
public:
	enum class Mode { Original, Look, Strafe, Free, Flick };
	struct Output {
		Mode mode = Mode::Original;
		bool pin_toggle = false, pin_while_looking = false, cancel_pin = false, changed = false;
		bool waiting = false, active = false, l3_bound = false, r3_bound = false;
		bool block_stick = false;
		// Local propulsion fractions for WalkStandard. Positive X is left.
		float forward = 0, left = 0;
		const char *label = "Original";
		const char *hint = "";
	};

	static Mode parse(const char *value) {
		std::string_view s = value ? value : "";
		if (s == "flick") return Mode::Flick;
		if (s == "look") return Mode::Look;
		if (s == "strafe") return Mode::Strafe;
		if (s == "free") return Mode::Free;
		return Mode::Original;
	}

	void configure(Mode mode) { mode_ = mode; include_flick_ = mode == Mode::Flick; reset(); }
	Mode mode() const { return mode_; }
	void reset() {
		initialized_ = pending_ = blocked_ = engaged_ = false;
		clicks_ = 0;
		basis_ = 0;
	}

	// Take a copy of desktop before Menu::tick. Immediately after it, pass
	// trial_frame(), the active bindings and merged world.input. Eligibility
	// is owned by the host application. Use the last displayed yaw offset.
	Output update(const Frame &f, const Bindings &bindings, const game::Input &desktop,
	              game::Input &merged, bool eligible, uint32_t owner_epoch,
	              uint32_t /*frame_ms*/, float view_offset_deg) {
		constexpr int l3 = SDL_CONTROLLER_BUTTON_LEFTSTICK, r3 = SDL_CONTROLLER_BUTTON_RIGHTSTICK;
		Output out;
		out.mode = mode_;
		out.label = label(mode_);
		out.l3_bound = bindings.bound(l3);
		out.r3_bound = bindings.bound(r3);
		if (!eligible || !f.ready) {
			reset();
			out.cancel_pin = true;
			return out;
		}

		const float x = f.raw[SDL_CONTROLLER_AXIS_LEFTX] / 32768.f;
		const float z = -f.raw[SDL_CONTROLLER_AXIS_LEFTY] / 32768.f;
		const float radius = std::hypot(x, z);
		const float release = bindings.calibration.percent(Calibration::StickRelease) / 100.f;
		const bool center = radius < release || radius == 0;
		const bool desktop_dir = desktop.up || desktop.down || desktop.left || desktop.right;
		const bool steering = desktop_dir || f.dpad || f.x || f.y;
		const bool looking = f.rx != 0 || f.ry != 0;
		if (!initialized_ || owner_epoch != epoch_) {
			reset();
			initialized_ = true;
			epoch_ = owner_epoch;
			blocked_ = !center && (mode_ == Mode::Strafe || mode_ == Mode::Free);
			clicks_ = f.held | f.pressed;
			out.cancel_pin = true;
		}
		const bool cycle = !out.l3_bound && f.hit(l3) && !(clicks_ & (1u << l3));
		const bool pin = !out.r3_bound && f.hit(r3) && !(clicks_ & (1u << r3));
		clicks_ = f.held;
		if (cycle) pending_ = !pending_;
		if (pending_ && !steering && center && !looking) {
			mode_ = next(mode_);
			out.mode = mode_;
			out.label = label(mode_);
			out.changed = out.cancel_pin = true;
			pending_ = blocked_ = engaged_ = false;
		}
		if (looking || mode_ == Mode::Original) out.cancel_pin = true;
		out.pin_toggle = pin && !cycle && !pending_ && !out.cancel_pin;
		out.pin_while_looking = pin && looking && mode_ != Mode::Original && !cycle;

		if (center) blocked_ = engaged_ = false;
		if (mode_ == Mode::Strafe || mode_ == Mode::Free) {
			if (f.dpad || desktop_dir) {
				blocked_ = !center;
				engaged_ = false;
			}
			if (!blocked_ && !f.dpad && !desktop_dir && !center && (f.x || f.y)) {
				if (!engaged_) {
					basis_ = mode_ == Mode::Free ? view_offset_deg : 0;
					if (!std::isfinite(basis_)) blocked_ = true;
					else engaged_ = true;
				}
				if (engaged_) {
					const float a = basis_ * 0.01745329252f;
					const float scale = (std::min(1.f, radius) - release) / ((1 - release) * radius);
					out.forward = (z * std::cos(a) - x * std::sin(a)) * scale;
					out.left = -(x * std::cos(a) + z * std::sin(a)) * scale;
					out.active = true;
				}
			}
			// A held stick must not resume as a new steering command after a
			// D-pad or desktop takeover. Never erase a button or D-pad input.
			if (blocked_ && !f.dpad && (f.x || f.y)) {
				out.block_stick = true;
				merged.up = desktop.up;
				merged.down = desktop.down;
				merged.left = desktop.left;
				merged.right = desktop.right;
			}
		}
		out.waiting = pending_ || blocked_;
		if (pending_) out.hint = "Release directions and sticks to switch";
		else if (blocked_) out.hint = "Center left stick to resume";
		else if (out.l3_bound) out.hint = "L3 assigned in Controls";
		else if (out.r3_bound && mode_ != Mode::Original) out.hint = "R3 assigned   L3 change mode";
		else if (mode_ == Mode::Original) out.hint = "L3 change mode   LS turns";
		else if (mode_ == Mode::Flick) out.hint = "LS turns   Flick RS to peek";
		else if (mode_ == Mode::Look) out.hint = "LS turns   RS look   R3 pin";
		else if (mode_ == Mode::Free) out.hint = "LS follows view on press   D-pad turns";
		else out.hint = "LS strafes   D-pad turns   RS look";
		return out;
	}

private:
	Mode next(Mode m) const {
		switch (m) {
		case Mode::Original: return include_flick_ ? Mode::Flick : Mode::Look;
		case Mode::Flick: return Mode::Look;
		case Mode::Look: return Mode::Strafe;
		case Mode::Strafe: return Mode::Free;
		default: return Mode::Original;
		}
	}
	static const char *label(Mode m) {
		switch (m) {
		case Mode::Flick: return "Flick look";
		case Mode::Look: return "Free look";
		case Mode::Strafe: return "Strafe";
		case Mode::Free: return "Free movement";
		default: return "Original";
		}
	}
	Mode mode_ = Mode::Original;
	bool include_flick_ = false; // keep the established four-mode cycle on existing launches
	bool initialized_ = false, pending_ = false, blocked_ = false, engaged_ = false;
	uint32_t epoch_ = 0, clicks_ = 0;
	float basis_ = 0;
};

} // namespace pad
