// A dry run in the Gamepad panel. No World, camera handle or mutable
// game object is accessible from these experimental controls.
#pragma once

#include "gamepad.h"
#include "pad_stick_moves.h"
#include "game/runtime.h"

#include <algorithm>
#include <cmath>

namespace pad {

// Continuous left-stick experiment for Test inputs only. Show travel
// beyond the release radius even before a digital step would engage.
// Forward is positive here. Neither output enters Frame or game::Input.
struct StickPreview {
	float turn = 0, advance = 0;

	static StickPreview read(const Frame &f, const Calibration &cal) {
		const float x = f.raw[SDL_CONTROLLER_AXIS_LEFTX] / 32768.f;
		const float y = -f.raw[SDL_CONTROLLER_AXIS_LEFTY] / 32768.f;
		const float radius = std::hypot(x, y);
		const float dead = cal.percent(Calibration::StickRelease) / 100.f;
		if (radius <= dead) return {};
		const float scale = (std::min(radius, 1.f) - dead) / ((1.f - dead) * radius);
		return {x * scale, y * scale};
	}
};

class Comparison {
public:
	enum Layout { Draft, Standard, Split, Stick, RightTrigger, LeftTrigger, Count };
	enum Role { Look, Strike, Return };
	Layout layout = Draft;
	Role role = Look;
	unsigned wait_ms = 0;
	int activations = 0;
	game::Input input;
	StickMoves::Move move = StickMoves::Move::None;

	const char *name() const {
		static constexpr const char *names[] = {"Draft", "Standard", "Split", "Stick only", "RT + stick", "LT + stick"};
		return names[layout];
	}

	void update(const Frame &f, const Bindings &draft, uint32_t dt, bool evade_stick = false) {
		const bool switched = f.hit(SDL_CONTROLLER_BUTTON_BACK);
		if (switched) {
			auto next = Layout((int(layout) + 1) % Count);
			*this = Comparison{};
			layout = next;
		}
		input = {};
		if (layout <= Split) {
			if (layout == Draft) {
				draft.map(f, input);
				if (evade_stick) move = moves_.update(f, draft.calibration, 0, dt, {}, input);
			} else if (layout == Standard) Bindings{}.map(f, input);
			else Bindings::split().map(f, input);
			return;
		}

		input.left = f.x < 0;
		input.right = f.x > 0;
		input.up = f.y < 0;
		input.down = f.y > 0;
		input.jump = f.down(SDL_CONTROLLER_BUTTON_A) || f.hit(SDL_CONTROLLER_BUTTON_A);
		input.evade = f.down(SDL_CONTROLLER_BUTTON_B) || f.hit(SDL_CONTROLLER_BUTTON_B);
		bool attack = layout == Stick || f.trigger(layout == RightTrigger);
		const float x = f.raw[SDL_CONTROLLER_AXIS_RIGHTX] / 32768.f;
		const float y = f.raw[SDL_CONTROLLER_AXIS_RIGHTY] / 32768.f;
		float r = std::hypot(x, y);
		bool centered = r <= draft.calibration.percent(Calibration::CursorDead) / 100.f;
		Role desired = attack ? Strike : Look;

		// A change of role while panning or attacking must never turn the
		// remaining deflection into an attack or a jump in the camera.
		if (switched || (role != Return && desired != role)) {
			limb_ = nullptr;
			wait_ms = 0;
			role = centered ? desired : Return;
			quiet_ = 0;
			if (!centered) return;
		}
		if (role == Return) {
			wait_ms = std::min(9999u, wait_ms + std::min(dt, 9999u));
			quiet_ = centered ? quiet_ + 1 : 0;
			if (quiet_ >= 2) role = desired;
			return;
		}
		if (role == Look) return;

		// Top corners punch. Bottom corners kick. Leave ambiguity close
		// to a cardinal axis unresolved until both signs are clear.
		if (!limb_ && r >= 0.70f && std::abs(x) >= 0.20f && std::abs(y) >= 0.20f) {
			if (y < 0) limb_ = x < 0 ? &game::Input::left_punch : &game::Input::right_punch;
			else limb_ = x < 0 ? &game::Input::left_kick : &game::Input::right_kick;
			++activations;
		}
		if (limb_) {
			bool was_left = limb_ == &game::Input::left_punch || limb_ == &game::Input::left_kick;
			bool was_punch = limb_ == &game::Input::left_punch || limb_ == &game::Input::right_punch;
			bool opposite = (was_left ? x : -x) > 0.20f || (was_punch ? y : -y) > 0.20f;
			if (centered || r < 0.38f || opposite) {
				limb_ = nullptr;
				quiet_ = centered ? 1 : 0;
				wait_ms = 0;
				role = Return;
			} else input.*limb_ = true;
		}
	}

private:
	StickMoves moves_;
	bool game::Input::*limb_ = nullptr;
	int quiet_ = 0;
};

}  // namespace pad
