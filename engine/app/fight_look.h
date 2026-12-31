// Presentation only. Read an accepted controller sample once and rotate a
// copy of the authored pursuit rig. Never write to
// the game camera, facing, target, listener, or controls.
#pragma once
#include "pad_glance.h"
#include "overlay.h"
#include "view_orbit.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace app {
class FighterLook {
public:
	using Mode = pad::Glance::Mode;
	Mode mode = Mode::Off;

	static Mode startup_mode(const char *choice, Mode fallback = Mode::Swivel) {
		return choice && *choice ? pad::Glance::parse(choice) : fallback;
	}

	void start(Mode fallback = Mode::Swivel) {
		mode = startup_mode(std::getenv("OPENBG_GLANCE"),fallback);
		trace = std::getenv("OPENBG_GLANCE_TRACE") != nullptr;
	}

	bool key(const SDL_Event &ev) {
		if ((ev.type != SDL_KEYDOWN && ev.type != SDL_KEYUP) || ev.key.keysym.sym != SDLK_F8) return false;
		if (ev.type == SDL_KEYUP && consumed_) {
			consumed_ = false;
			return true;
		}
		// Camera-only cycling must never arm or discard combat actions.
		if (mode == Mode::Evade || !(ev.key.keysym.mod & KMOD_CTRL)) return false;
		if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
			consumed_ = true;
			mode = mode == Mode::Off ? Mode::Fixed18 : mode == Mode::Fixed18 ? Mode::Fixed25 :
			       mode == Mode::Fixed25 ? Mode::Capped : mode == Mode::Capped ? Mode::Flick :
			       mode == Mode::Swivel ? Mode::Off : Mode::Swivel;
			banner_ms_ = 1700;
		}
		return true;
	}

	void sample(pad::Look input, uint32_t ms, uint32_t epoch) {
		banner_ms_ -= std::min(banner_ms_,ms);
		if (applied_ != mode) {
			applied_ = mode;
			state_.configure(mode,200);
			reset();
		}
		if (epoch != epoch_) {
			epoch_ = epoch;
			reset();
		}
		if (!input.ready || !pad::Glance::moves_camera(mode)) {
			reset();
			return;
		}
		input_ = input;
		elapsed_ = ms;
		pending_ = true;
	}

	void reset() {
		state_.reset();
		pending_ = false;
		camera_ = actor_ = 0;
		angle_ = swivel_yaw_ = pitch_ = 0;
		swivel_ready_ = false;
	}

	// Rotates yaw-only modes about the eye. Swivel and rear view move the
	// camera around the fighter using the same arena clearance as Practice.
	template<class Arena>
	void apply_view(float *eye, view_orbit::Vec &forward, view_orbit::Vec &up, float projection_x,
	                uint32_t camera, uint32_t actor, view_orbit::Vec pivot, const Arena &arena) {
		update(projection_x, camera, actor);
		if (mode == Mode::Swivel) {
			pivot[1] += 18.f;
			view_orbit::place(eye, forward, up, pivot, angle_, pitch_, arena);
		} else if (angle_ != 0) {
			view_orbit::rotate(forward, angle_);
			view_orbit::rotate(up, angle_);
		}
	}

	void apply(view_orbit::Vec &forward, view_orbit::Vec &up, float projection_x,
	           uint32_t camera, uint32_t actor) {
		update(projection_x, camera, actor);
		if (angle_ == 0) return;
		view_orbit::rotate(forward, angle_);
		view_orbit::rotate(up, angle_);
	}

	bool moved() const { return angle_ != 0 || pitch_ != 0; }
	float tilt() const { return pitch_; }

	float angle() const { return angle_; }
	bool trace = false;

	// The notch marks the centre of the unmodified camera. The HUD and
	// all original screen-space prompts keep their own positions.
	void draw(render::OverlayRenderer &ui, int w, int h) const {
		if (mode == Mode::Evade || w <= 0 || h <= 0 || (!banner_ms_ && (mode == Mode::Swivel || std::abs(angle_) < 1.5f))) return;
		const float ink[4]={.018f,.031f,.045f,.78f}, accent[4]={.22f,.95f,.88f,1.f};
		const float gray[4]={.78f,.88f,.93f,.76f}, white[4]={.98f,.98f,.98f,1.f};
		float k = std::clamp(1.6f*h/w,.42f,1.4f), mid=.5f, x=.078f*k;
		ui.rect(mid-x,.031f,mid+x,.083f,ink,w,h);
		if (banner_ms_ && std::abs(angle_)<1.5f) {
			const char *name=mode==Mode::Capped ? "RS   Auto" : mode==Mode::Fixed25 ? "RS   25 deg" :
			                 mode==Mode::Fixed18 ? "RS   18 deg" : mode==Mode::Flick ? "RS   Flick" :
			                 mode==Mode::Swivel ? "RS   Swivel" : "RS   Off";
			ui.label(name,mid,.056f,.022f,white,w,h);
			return;
		}
		auto label = std::string(angle_ > 0 ? "LOOK   R  " : "LOOK   L  ") + std::to_string(int(std::abs(angle_)+.5f));
		ui.label(label,mid,.051f,.021f,white,w,h);
		const float mark=mid-std::clamp(angle_/55.f,-1.f,1.f)*x*.79f;
		ui.rect(mid-x*.82f,.070f,mid+x*.82f,.072f,gray,w,h);
		ui.rect(mid-.001f*k,.066f,mid+.001f*k,.077f,gray,w,h);
		ui.rect(mark-.003f*k,.065f,mark+.003f*k,.078f,accent,w,h);
	}
private:
	pad::Glance state_;
	pad::Look input_;
	Mode applied_ = Mode::Off;
	uint32_t elapsed_ = 0, epoch_ = 0, camera_ = 0, actor_ = 0, banner_ms_ = 0;
	float angle_ = 0, swivel_yaw_ = 0, pitch_ = 0;
	bool swivel_ready_ = false;

	void update(float projection_x, uint32_t camera, uint32_t actor) {
		if (!pending_ || !std::isfinite(projection_x) || projection_x <= 0) {
			reset();
			return;
		}
		pending_ = false;
		if (camera != camera_ || actor != actor_) {
			state_.reset();
			swivel_yaw_ = pitch_ = 0;
			swivel_ready_ = false;
			camera_ = camera;
			actor_ = actor;
		}
		if (mode != Mode::Swivel) {
			const float hfov = 2.f * std::atan(1.f / projection_x) / view_orbit::rad;
			angle_ = state_.update(input_, elapsed_, hfov);
			return;
		}
		if (!swivel_ready_) {
			swivel_ready_ = input_.x == 0 && input_.y == 0 && !input_.rear;
			angle_ = 0;
			return;
		}
		const float step = .48f * float(std::min(60u, elapsed_));
		auto approach = [](float value, float target, float amount) {
			return value + std::clamp(target - value, -amount, amount);
		};
		swivel_yaw_ = approach(swivel_yaw_, 135.f * input_.x, step);
		pitch_ = approach(pitch_, input_.rear ? 0.f : -24.f * input_.y, step * .35f);
		angle_ = input_.rear ? 180.f : swivel_yaw_;
	}
	bool pending_ = false, consumed_ = false;
};
} // namespace app
