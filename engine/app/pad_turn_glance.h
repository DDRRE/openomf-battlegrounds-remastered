// Optional replay experiment. Does not select a camera, target or action.
#pragma once

#include "pad_glance.h"

namespace pad {

// Look up to 18 degrees to one side. A deliberate turn toward that
// direction uses up the offset as the fighter actually turns. No response
// to a turn command alone or to a heading change alone.
class TurnGlance {
public:
	TurnGlance() {
		view_.configure(Glance::Mode::Fixed18, 200);
		reset();
	}

	// Use the same cuts, eligibility checks and ownership gates as Glance.
	void reset() {
		view_.reset();
		spent_[0] = spent_[1] = 0;
		previous_ = 0;
		previous_turn_ = 0;
		fraction_ = 1;
	}

	// Call once per accepted player view. Use the calibrated stick, current
	// fighter yaw in degrees (positive right), and final Right minus Left.
	float update(Look look, int64_t elapsed_ms, float hfov, float facing, int turn) {
		if (!look.ready || !std::isfinite(look.x) || !std::isfinite(look.y) ||
		    !std::isfinite(facing) || !(hfov > 0 && hfov < 180)) {
			reset();
			return 0;
		}
		const float yaw = view_.update(look, elapsed_ms, hfov);
		if (!look.x || !yaw) {
			if (!look.x && !look.y) spent_[0] = spent_[1] = 0;
			previous_ = 0;
			previous_turn_ = 0;
			// Ease the remaining angle on release, never the original
			// request. A fully consumed offset must stay at zero.
			return yaw * fraction_;
		}
		const int side = yaw > 0 ? 1 : -1;
		const float requested = std::abs(yaw);
		float &spent = spent_[side > 0 ? 1 : 0];
		if (previous_ * side > 0 && previous_turn_ == side && turn == side &&
		    elapsed_ms > 0 && elapsed_ms <= 100) {
			const float delta = side * std::remainder(facing - facing_, 360.f);
			// Skip discontinuities. Only charge the part of the look
			// held on both frames, leaving new stick travel available.
			if (delta > 0 && delta < 90.f) {
				const float held = std::min(requested, std::abs(previous_));
				spent = std::max(spent, std::min(held, spent + delta));
			}
		}
		facing_ = facing;
		previous_ = yaw;
		previous_turn_ = turn;
		const float left = std::max(0.f, requested - spent);
		fraction_ = left / requested;
		return side * left;
	}

private:
	Glance view_;
	float spent_[2] = {}, facing_ = 0, previous_ = 0, fraction_ = 1;
	int previous_turn_ = 0;
};

}  // namespace pad
