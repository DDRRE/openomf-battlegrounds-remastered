// Optional comparison for a local, unrecorded Practice. The controller
// adapter derives travel from a single accepted sample. The six actions
// and the D-pad continue to go through the normal input history.
#pragma once
#include "game/practice_travel.h"
#include "pad_trial.h"
#include <cstdio>
#include <cstdlib>

namespace app {
class PracticeControl {
	using Mode = pad::Trial::Mode;
	pad::Trial controls_;
	bool armed_ = false, trace_ = false;
	uint32_t actor_ = 0;
public:
	pad::Trial::Output state;
	bool active = false;
	float view_offset = 0.f;

	void start(bool local_launch) {
		const char *s=std::getenv("OPENBG_PRACTICE_CONTROLS");
		armed_=local_launch && s && *s && std::string_view(s)!="0";
		if (armed_) controls_.configure(pad::Trial::parse(s));
		trace_=armed_ && std::getenv("OPENBG_TRAVEL_TRACE");
	}
	bool armed() const { return armed_; }
	template<class Fighters>
	void sample(game::World &world, const Fighters &roster, const pad::Frame &frame,
	            const pad::Gamepad &pad, const game::Input &desktop, bool interactive, uint32_t ms) {
		world.practice_travel={};
		if (!armed_) return;
		uint32_t next=0;
		if (interactive && game::is_solo_practice(world)) {
			for (auto *fi : roster) {
				auto *o=fi ? fi->actor : nullptr;
				if (o && o->spawned && o->user_controlled && !o->autoplayed) {
					if (next) { next=0; break; }
					next=o->handle;
				}
			}
		}
		if (actor_!=next) { controls_.reset(); view_offset=0; }
		actor_=next;
		active=actor_ && frame.ready;
		state=controls_.update(frame,pad.bindings,desktop,world.input,active,pad.owner_epoch(),ms,view_offset);
		if (active && state.active)
			world.practice_travel={actor_,state.forward,state.left};
	}
	void finish(game::World &world, int fr) const {
		if (trace_) {
			auto *o=actor_ ? world.object(actor_) : nullptr;
			const auto &r=world.practice_travel;
			const auto &i=world.input;
			const auto *s=world.session.get();
			const auto pos=o ? o->world() : de::Transform{};
			const auto forward=pos.rotate({0,0,1});
			const unsigned command=i.up+2*i.down+4*i.left+8*i.right+16*i.left_punch+32*i.right_punch+
			    64*i.left_kick+128*i.right_kick+256*i.evade+512*i.jump+1024*i.duck;
			fprintf(stderr,"[travel] %d %d %u %d %d %d %d %.6f %.6f %u %d %u %.4f %.4f %.4f %.5f %.5f %.2f %s %d %d %d\n",
			        fr,int(state.mode),actor_,int(active),int(state.changed),int(state.pin_toggle),int(state.waiting),
			        r.forward,r.left,r.applied,r.last_action,command,pos.t[0],pos.t[1],pos.t[2],forward[0],forward[2],
			        view_offset,s && s->master_description?s->master_description->name.c_str():"-",
			        int(s && s->single_player),int(s && s->record),int(s && s->replaying));
		}
		world.practice_travel={};
	}
	template<class UI, class Camera>
	void draw(UI &ui,const Camera &camera,int w,int h) const {
		if (!active || w<=0 || h<=0) return;
		const float bg[4]={.016f,.026f,.046f,.88f}, pale[4]={.86f,.94f,.98f,1};
		const float mint[4]={.27f,1.f,.82f,1}, amber[4]={1,.77f,.28f,1};
		const float half=std::min(.48f,.389f*h/w);
		ui.rect(.5f-half,.015f,.5f+half,.095f,bg,w,h);
		ui.rect(.5f-half,.015f,.5f-half+.003f,.095f,camera.pin()?amber:mint,w,h);
		std::string title=state.label;
		if (state.l3_bound) title+="    L3 assigned";
		else title+="    L3 change";
		if (state.mode!=Mode::Original) {
			title+=state.r3_bound?"    R3 assigned":camera.pin()?"    R3 release view":"    R3 follow";
		}
		std::string hint=state.hint;
		if (!state.waiting) {
			if (*camera.notice()) hint=camera.notice();
			else if (state.mode==Mode::Original) hint="LS turns    Camera follows fighter";
			else if (state.mode==Mode::Flick) hint="LS turns    Flick RS    Release to return";
			else if (state.mode==Mode::Look) hint="LS turns    RS look    D-pad turns";
			else if (state.mode==Mode::Strafe) hint="LS strafe    RS look    D-pad turns";
			else hint="LS starts in view direction    D-pad turns";
		}
		ui.label(title,.5f,.039f,.022f,camera.pin()?amber:mint,w,h);
		ui.label(hint,.5f,.074f,.0195f,pale,w,h);
	}
	bool custom_view() const { return active && state.mode!=Mode::Original; }
};
} // namespace app
