// Local Practice camera. Only the displayed view is moved. The chase
// camera, script projection, listener, target and fighter stay authored.
#pragma once
#include "gl_util.h"
#include "pad_flick.h"
#include "pad_trial.h"
#include "view_orbit.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>

namespace app {

// Count fragments that actually passed the depth test on the existing robot
// draws. A meter can be drawn through a wall and is not evidence of sight.
// Never block a frame to obtain a result. Discard stale owner/view samples.
class RivalSamples {
	struct Query { GLuint gl=0; uint32_t actor=0, gen=0, frame=0; };
	struct Count { uint32_t frame=0; GLuint samples=0; };
	std::array<Query,48> slots_{};
	std::map<uint32_t,Count> last_;
	uint32_t gen_=1, frame_=0;
	bool init_=false, valid_=false, open_=false;
	PFNGLGENQUERIESPROC gen_queries_=nullptr;
	PFNGLDELETEQUERIESPROC del_=nullptr;
	PFNGLBEGINQUERYPROC begin_=nullptr;
	PFNGLENDQUERYPROC end_=nullptr;
	PFNGLGETQUERYOBJECTUIVPROC read_=nullptr;

public:
	void clear() { ++gen_; last_.clear(); }
	void step() {
		++frame_;
		if (!init_) {
			init_=true;
			gen_queries_=reinterpret_cast<PFNGLGENQUERIESPROC>(SDL_GL_GetProcAddress("glGenQueries"));
			del_=reinterpret_cast<PFNGLDELETEQUERIESPROC>(SDL_GL_GetProcAddress("glDeleteQueries"));
			begin_=reinterpret_cast<PFNGLBEGINQUERYPROC>(SDL_GL_GetProcAddress("glBeginQuery"));
			end_=reinterpret_cast<PFNGLENDQUERYPROC>(SDL_GL_GetProcAddress("glEndQuery"));
			read_=reinterpret_cast<PFNGLGETQUERYOBJECTUIVPROC>(SDL_GL_GetProcAddress("glGetQueryObjectuiv"));
			valid_=gen_queries_ && del_ && begin_ && end_ && read_;
		}
		for (auto &q:slots_) if (q.actor) {
			GLuint ready=0;
			read_(q.gl,GL_QUERY_RESULT_AVAILABLE,&ready);
			if (!ready) continue;
			if (q.gen==gen_ && frame_-q.frame<=2) {
				auto &result=last_[q.actor];
				if (q.frame>=result.frame) {
					read_(q.gl,GL_QUERY_RESULT,&result.samples);
					result.frame=q.frame;
				}
			}
			q.actor=0;
		}
	}
	void begin(uint32_t actor) {
		if (!valid_ || !actor) return;
		for (auto &q:slots_) if (!q.actor) {
			if (!q.gl) gen_queries_(1,&q.gl);
			q.actor=actor; q.gen=gen_; q.frame=frame_;
			begin_(GL_SAMPLES_PASSED,q.gl);
			open_=true;
			break;
		}
	}
	void end() { if (open_) { end_(GL_SAMPLES_PASSED); open_=false; } }
	unsigned get(uint32_t actor) const {
		auto i=last_.find(actor);
		return i!=last_.end() && frame_-i->second.frame<=2 ? i->second.samples : 0;
	}
	void shutdown() {
		end();
		for (auto &q:slots_) if (q.gl) { del_(1,&q.gl); q={}; }
		clear();
		init_=valid_=false;
	}
};

template<class Samples>
class OrbitController {
	using Vec=view_orbit::Vec;
	static constexpr float rad=view_orbit::rad;

	Samples visibility_;
	pad::Look input_;
	pad::FlickLook flick_;
	bool flick_mode_=false;
	uint32_t camera_=0, player_=0, epoch_=0, pin_=0, ms_=0;
	int message_ms_=0, hidden_ms_=0;
	float yaw_=0, tilt_=0;
	bool pending_=false, active_=false, toggle_=false, center_=true;
	const char *message_="";
	void note(const char *text) { message_ms_=1100; message_=text; }
	void release(const char *reason) { pin_=0; hidden_ms_=0; note(reason); }

public:
	void reset() {
		if (active_ || player_) visibility_.clear();
		flick_.reset();
		active_=pending_=toggle_=false;
		center_=true; pin_=camera_=player_=0;
		message_ms_=hidden_ms_=0;
		yaw_=tilt_=0;
	}
	void sample(bool eligible, const pad::Trial::Output &out, pad::Look look, uint32_t ms, uint32_t owner) {
		if (!eligible || !look.ready) { reset(); return; }
		const bool flick=out.mode==pad::Trial::Mode::Flick;
		if (out.changed || epoch_!=owner || flick!=flick_mode_) reset();
		flick_mode_=flick;
		epoch_=owner;
		input_=look;
		ms_=std::min(ms,50u);
		message_ms_=std::max(0,message_ms_-int(ms_));
		if (out.cancel_pin && pin_) release(flick_mode_ ? "Flick look" : "Free look");
		if (out.pin_while_looking) note("Center RS before clicking to follow");
		toggle_=out.pin_toggle && !out.cancel_pin;
		pending_=true;
	}
	bool active() const { return active_; }
	float yaw() const { return yaw_; }
	uint32_t pin() const { return pin_; }
	const char *notice() const { return message_ms_ ? message_ : ""; }
	void begin(uint32_t actor) { if (active_ && actor!=player_) visibility_.begin(actor); }
	void end() { visibility_.end(); }
	void shutdown() { reset(); visibility_.shutdown(); }


	template<class Roster, class Shown, class Arena>
	void apply(float *eye, Vec &f, Vec &up, const float *proj, uint32_t camera,
	           uint32_t actor, Vec pivot, const Roster &roster, Shown shown,
	           const Arena &arena, int frame) {
		if (!pending_ || !camera || !actor) { reset(); return; }
		pending_=false;
		if (camera_!=camera || player_!=actor) {
			camera_=camera; player_=actor;
			flick_.reset();
			visibility_.clear();
			yaw_=tilt_=0;
			hidden_ms_=0; pin_=0; center_=true;
		}
		active_=true;
		visibility_.step();
		if (input_.x==0 && input_.y==0) center_=false;
		if (center_) toggle_=false;
		const float dt=float(ms_)*.001f;
		if (!center_ && flick_mode_) {
			if (!pin_) flick_.update(input_,ms_,yaw_,tilt_);
		} else if (!center_) {
			yaw_=std::remainder(yaw_ + input_.x*dt*175.f,360.f);
			// Positive SDL Y looks down. Raise the eye as the lens tilts.
			tilt_=std::clamp(tilt_-input_.y*dt*74.f,-25.f,14.f);
		}
		pivot[1]+=18.f;
		const Vec origin{eye[0],eye[1],eye[2]};
		const auto authored_f=f, authored_up=up;
		bool clipped=false;
		auto place=[&] {
			f=authored_f; up=authored_up;
			for (int k=0;k<3;++k) eye[k]=origin[k];
			clipped=view_orbit::place(eye,f,up,pivot,yaw_,tilt_,arena);
		};
		place();

		// Acquire only a recently visible, on-screen fighter. Do not
		// confuse the fighter's back with the chase camera's back.
		float view[16], vp[16];
		glu::look_view(view,eye,f.data(),up.data());
		glu::mul(vp,proj,view);
		uint32_t best=0;
		unsigned count=0;
		float score=std::numeric_limits<float>::max(), bearing=0;
		const bool unlocking=toggle_ && pin_!=0;
		if (unlocking) release("View released");
		bool found=false;
		for (auto *fi:roster) {
			const auto *a=fi ? fi->actor : nullptr;
			if (!a || !a->spawned || !a->visible || a->handle==player_ || !shown(a)) continue;
			if (pin_ && a->handle!=pin_) continue;
			found=true;
			unsigned samples=visibility_.get(a->handle);
			auto target=a->world().t; target[1]+=16.f;
			auto coord=[&](int k) {
				return vp[k]*target[0]+vp[k+4]*target[1]+vp[k+8]*target[2]+vp[k+12];
			};
			float z=coord(3);
			if (!(z>10.f)) continue;
			float x=coord(0)/z,y=coord(1)/z;
			if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x)>1.f || std::abs(y)>1.f) continue;
			const float rank=x*x+y*y*.55f;
			if (rank>=score || samples<24) continue;
			float dx=target[0]-eye[0], dz=target[2]-eye[2];
			score=rank; best=a->handle; count=samples;
			bearing=std::atan2(f[0]*dz-f[2]*dx,f[0]*dx+f[2]*dz)/rad;
		}
		if (toggle_) flick_.reset();
		if (toggle_ && !unlocking) {
			if (best) { pin_=best; note("Watching rival"); }
			else { yaw_=tilt_=0; place(); note("No visible rival   View reset"); }
		}
		if (pin_) {
			if (!found) release("Rival gone");
			else if (best!=pin_) {
				hidden_ms_+=int(ms_);
				if (hidden_ms_>=160) release("View lost");
			} else {
				hidden_ms_=0;
				// Aim the picture, never the fighter. Preserve room to see
				// a close flank attack without orbiting around a hidden rival.
				float step=bearing*(1.f-std::exp(-5.f*dt));
				yaw_=std::remainder(yaw_+std::clamp(step,-128.f*dt,128.f*dt),360.f);
				tilt_*=std::exp(-5.f*dt);
				place();
			}
		}

		static const bool trace=std::getenv("OPENBG_TRAVEL_TRACE");
		if (trace)
			std::fprintf(stderr,"[orbit] %d %u %u %.4f %.4f %u %u %u %.5f %d %d %d\n",frame,
			             actor,camera,yaw_,tilt_,pin_,best,count,bearing,int(toggle_),int(clipped),hidden_ms_);
	}
};
using PracticeOrbit = OrbitController<RivalSamples>;
} // namespace app
