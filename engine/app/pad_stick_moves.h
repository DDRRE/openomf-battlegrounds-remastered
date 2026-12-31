// Optional right-stick actions. Takes one accepted sample after the usual
// button merge. No SDL polling, animation hooks, or delayed move execution.
#pragma once
#include "gamepad.h"
#include "game/runtime.h"
#include <algorithm>
#include <cmath>

namespace pad {

class StickMoves {
public:
	enum class Move { None, Left, Right, Crouch, Jump };

	void reset() { *this = {}; }

	// Each normal player has one controlled fighter, even when it is
	// the second client. Do not use a spectator camera or a fixed slot.
	template<class Fighters>
	void apply(bool enabled, const Fighters &roster, const Frame &f, const Gamepad &pad, uint32_t ms,
	           const game::Input &desktop, game::Input &merged) {
		uint32_t actor = 0;
		if (enabled && f.ready) {
			for (auto *fighter : roster) {
				const auto *a = fighter ? fighter->actor : nullptr;
				if (a && a->spawned && a->user_controlled && !a->autoplayed) {
					if (actor) { reset(); return; }
					actor = a->handle;
				}
			}
		}
		if (!actor || actor != actor_) reset();
		if (!actor) return;
		update(f, pad.bindings.calibration, pad.owner_epoch(), ms, desktop, merged);
		actor_ = actor;
	}

	// Separate instances for live input and the Controls preview. A stick
	// carried from a different owner, menu or role cannot start an action.
	Move update(const Frame &f, const Calibration &cal, uint32_t owner, uint32_t ms,
	            const game::Input &desktop, game::Input &merged) {
		if (!f.ready) {
			reset();
			return Move::None;
		}
		if (owner != owner_) {
			reset();
			owner_ = owner;
		}
		const float x = f.raw[SDL_CONTROLLER_AXIS_RIGHTX] / 32768.f;
		const float y = f.raw[SDL_CONTROLLER_AXIS_RIGHTY] / 32768.f;
		const float radius = std::hypot(x, y);
		const float dead = cal.percent(Calibration::CursorDead) / 100.f;
		const bool manual = f.dpad || desktop.left || desktop.right || desktop.up || desktop.down;
		// EvadeDuck tests the side before it tests release. Let the old
		// duck button come up for one sample before restoring LS turning,
		// or releasing crouch can trigger a sidestep. An active evade below
		// still supplies its own direction, including a direct reversal.
		if (!manual && !merged.jump && !merged.duck_evade() && held_ != Move::None && held_ != Move::Jump)
			merged.left = merged.right = false;
		if (radius <= (armed_ ? std::max(.36f, dead) : dead)) {
			armed_ = true;
			held_ = Move::None;
			jump_ms_ = 0;
			return Move::None;
		}
		if (!armed_) return Move::None;

		// Leave an undecided wedge at each diagonal. While a direction is
		// held, ignore small changes of angle and strength. A roll onto
		// the other axis cannot unexpectedly jump or evade.
		const float ax = std::abs(x), ay = std::abs(y);
		const bool strong = radius >= std::max(.60f, dead + .08f);
		const bool horizontal = ax > 1.2f * ay;
		const bool vertical = ay > 1.2f * ax;
		const bool side = held_ == Move::Left || held_ == Move::Right;
		const auto toward = x < 0 ? Move::Left : Move::Right;
		if (held_ == Move::None) {
			if (!strong || (!horizontal && !vertical)) return Move::None;
			held_ = horizontal ? toward : y < 0 ? Move::Jump : Move::Crouch;
		} else if (side && strong && horizontal) {
			held_ = toward;  // direct left/right switch
		} else if (side ? vertical || toward != held_ : horizontal || (y < 0) != (held_ == Move::Jump)) {
			return block();
		}

		// Physical buttons win. A direction on the D-pad or keyboard
		// must never be replaced by a late sidestep when it is released.
		if (merged.jump || merged.duck_evade()) return block();
		if (held_ == Move::Jump) {
			// Keep the player's direction. One push can span the transition
			// from walking to standing, but must not bounce on landing.
			if (jump_ms_ >= 100) return Move::None;
			jump_ms_ += std::min(ms, 100u);
			merged.jump = true;
		} else {
			if (manual) return block();
			// Duck and evade share a bit. With no direction the fighter
			// crouches. Exactly one lateral direction selects a sidestep.
			merged.up = merged.down = false;
			merged.left = held_ == Move::Left;
			merged.right = held_ == Move::Right;
			merged.duck = held_ == Move::Crouch;
			merged.evade = !merged.duck;
		}
		return held_;
	}

private:
	Move block() {
		armed_ = false;
		held_ = Move::None;
		return Move::None;
	}
	Move held_ = Move::None;
	bool armed_ = false;
	uint32_t owner_ = 0, actor_ = 0, jump_ms_ = 0;
};

} // namespace pad
