#include "play_controls.h"
#include "overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace play {
namespace {
constexpr unsigned w=1u, s=2u, a=4u, d=8u, q=16u, e_key=32u, space=64u, shift=128u, c=256u;
constexpr unsigned j=512u, k=1024u, n=2048u, m=4096u, lmb=8192u, rmb=16384u, mb4=32768u, mb5=65536u;
constexpr unsigned attack=q|e_key|j|k|n|m|lmb|rmb|mb4|mb5|space|shift|c;
unsigned keyboard(SDL_Scancode code) {
	switch (code) {
	case SDL_SCANCODE_W: return w;
	case SDL_SCANCODE_A: return a;
	case SDL_SCANCODE_S: return s;
	case SDL_SCANCODE_D: return d;
	case SDL_SCANCODE_Q: return q;
	case SDL_SCANCODE_E: return e_key;
	case SDL_SCANCODE_SPACE: return space;
	case SDL_SCANCODE_LSHIFT: return shift;
	case SDL_SCANCODE_C: return c;
	case SDL_SCANCODE_J: return j;
	case SDL_SCANCODE_K: return k;
	case SDL_SCANCODE_N: return n;
	case SDL_SCANCODE_M: return m;
	default: return 0;
	}
}
unsigned mouse(int button) {
	switch (button) {
	case SDL_BUTTON_LEFT: return lmb;
	case SDL_BUTTON_RIGHT: return rmb;
	case SDL_BUTTON_X1: return mb4;
	case SDL_BUTTON_X2: return mb5;
	default: return 0;
	}
}
std::string axes(int v) {
	return std::to_string(int(std::round(v * 100.f / 32768.f)))+"%";
}
}  // namespace

Controls::Controls(bool visible) : enabled_(visible) {
	const char *preset=SDL_getenv("OPENBG_DESKTOP");
	wasd_=preset && std::string_view(preset)=="wasd";
	debug_=enabled_ && SDL_getenv("OPENBG_INPUT_MONITOR");
	if (enabled_) fprintf(stderr,"[input] %s, F3 input display, F4 changes desktop layout\n",wasd_ ? "WASD + mouse" : "Original bindings");
}
void Controls::drop_activity() {
	held_=taps_=combination_=0;
	neutral_=down_!=0;
}
void Controls::consume(const SDL_KeyboardEvent &k) {
	if (unsigned(k.keysym.scancode)<consumed_.size()) consumed_.set(unsigned(k.keysym.scancode));
	ignore_text_=true;
}
void Controls::owner(const pad::Gamepad &pad) {
	if (epoch_==pad.owner_epoch() && waiting_==pad.waiting()) return;
	bool changed=epoch_!=0 || waiting_;
	epoch_=pad.owner_epoch();
	waiting_=pad.waiting();
	if (changed) {
		claim_=true;
		drop_activity();
	}
	if (!waiting_) {
		status_=pad.connected() ? "Pad "+std::to_string(pad.number())+"   "+pad.name().substr(0,36)
		                        : (wasd_ ? "Keyboard and mouse   /   WASD" : "Keyboard   /   Original");
		banner_=changed ? 1800 : 0;
	}
}
bool Controls::event(const SDL_Event &ev,pad::Gamepad &pad,bool combat,bool panel) {
	if (!enabled_) return false;
	owner(pad);
	if (ev.type==SDL_WINDOWEVENT) {
		if (ev.window.event==SDL_WINDOWEVENT_FOCUS_LOST || ev.window.event==SDL_WINDOWEVENT_MINIMIZED ||
		    ev.window.event==SDL_WINDOWEVENT_FOCUS_GAINED) {
			focused_=ev.window.event==SDL_WINDOWEVENT_FOCUS_GAINED;
			down_=0;
			drop_activity();
			consumed_.reset();
			click_=ignore_text_=false;
		}
		return false;
	}
	const bool kd=ev.type==SDL_KEYDOWN, ku=ev.type==SDL_KEYUP;
	const bool md=ev.type==SDL_MOUSEBUTTONDOWN, mu=ev.type==SDL_MOUSEBUTTONUP;
	if (ev.type==SDL_TEXTINPUT) return waiting_ || claim_ || ignore_text_ || panel;
	if (!kd && !ku && !md && !mu) return (waiting_ || claim_) && (ev.type==SDL_MOUSEMOTION || ev.type==SDL_MOUSEWHEEL);
	auto sc=(kd||ku) ? ev.key.keysym.scancode : SDL_SCANCODE_UNKNOWN;
	const unsigned bit=(kd||ku) ? keyboard(sc) : mouse(ev.button.button);
	const bool fresh=(kd && !ev.key.repeat) || md;
	const bool was_down=(down_ & bit)!=0;
	if (kd || md) down_|=bit;
	else { down_&=~bit; held_&=~bit; }
	if ((kd||ku) && unsigned(sc)<consumed_.size() && consumed_.test(unsigned(sc))) {
		if (ku) consumed_.reset(unsigned(sc));
		else ignore_text_=true;
		return true;
	}
	if (mu && ev.button.button==SDL_BUTTON_LEFT && click_) {click_=false; return true;}
	if (!focused_) return true;
	if (waiting_ || claim_) {
		if (kd && !ev.key.repeat) {
			consume(ev.key);
			if (waiting_ && (sc==SDL_SCANCODE_RETURN || sc==SDL_SCANCODE_KP_ENTER)) {
				pad.use_keyboard();
				owner(pad);
			}
		}
		if (md && ev.button.button==SDL_BUTTON_LEFT) click_=true;
		return true;
	}
	if (kd && !ev.key.repeat && plain(ev.key) && (sc==SDL_SCANCODE_F3 || sc==SDL_SCANCODE_F4)) {
		consume(ev.key);
		if (sc==SDL_SCANCODE_F3) debug_=!debug_;
		else {
			wasd_=!wasd_;
			drop_activity();
			status_=wasd_ ? "WASD + mouse    /    F3 for controls" : "Original bindings    /    F3 for controls";
			banner_=2200;
			fprintf(stderr,"[input] %s\n",wasd_ ? "WASD + mouse" : "Original bindings");
		}
		return true;
	}
	if (!wasd_ || !bit || !combat || panel) return false;
	if (fresh && !was_down && !neutral_) {
		held_|=bit;
		taps_|=bit;
		if (bit & attack) combination_=held_ & attack;
	}
	// Consume the original keyboard and mouse impulse routes in combat only.
	return true;
}
void Controls::after_events(pad::Gamepad &pad) {
	pad.poll();
	owner(pad);
}
void Controls::tick(unsigned ms,bool combat) {
	ignore_text_=false;
	if (!combat || !focused_ || waiting_ || claim_) drop_activity();
	if (!down_) neutral_=false;
	combat_=combat;
	banner_=ms>=banner_ ? 0 : banner_-ms;
	ready_ms_+=std::min(ms,100u);
}
void Controls::apply(game::Input &out) const {
	if (!enabled_ || controls_locked()) { out={}; return; }
	if (!wasd_) return;
	out={};
	if (!combat_) return;
	const unsigned keys=held_ | (combination_ & taps_) | (taps_ & ~attack);
	out.up=keys&w; out.down=keys&s; out.left=keys&a; out.right=keys&d;
	out.left_punch=keys&(lmb|j); out.right_punch=keys&(rmb|k);
	out.left_kick=keys&(q|mb4|n); out.right_kick=keys&(e_key|mb5|m);
	out.jump=keys&space; out.evade=keys&shift; out.duck=keys&c;
}
void Controls::end_frame() {
	claim_=false;
	taps_=combination_=0;
}

void Controls::draw(render::OverlayRenderer &ui,const pad::Gamepad &pad,const game::Input &in,int width,int height,bool menu,bool can_claim_keyboard,bool shared) {
	if (!enabled_ || width<=0 || height<=0) return;
	const float base[4]={.014f,.043f,.067f,.96f}, white[4]={.93f,.96f,1.f,1.f}, cyan[4]={.23f,.95f,.90f,1.f};
	const float dim[4]={.64f,.75f,.83f,1.f}, gold[4]={1.f,.77f,.32f,1.f};
	auto label=[&](float y,const std::string &text,float size,const float *color) {
		const float wide=ui.text_width(text,size,width,height);
		ui.label(text,.5f,y,wide>.75f ? size*.75f/wide : size,color,width,height);
	};
	auto panel=[&](float top,float bottom) {
		ui.rect(.1f,top,.9f,bottom,base,width,height);
		ui.rect(.1f,top,.9f,top+.004f,cyan,width,height);
	};
	if (pad.waiting()) {
		panel(.369f,.63f);
		label(.429f,"CONTROLLER DISCONNECTED",.038f,gold);
		label(.503f,shared ? "Press Start on a free gamepad" : "Press Start on any gamepad",.036f,white);
		label(.562f,can_claim_keyboard ? "or Enter for keyboard and mouse" : "The other player has the keyboard",.031f,cyan);
		return;
	}
	if (debug_) {
		auto raw=pad.raw();
		panel(.205f,.793f);
		label(.257f,"LIVE INPUT    /    F3 TO CLOSE",.029f,cyan);
		auto name=pad.connected() ? "Pad "+std::to_string(pad.number())+"   "+pad.name().substr(0,35) : "Keyboard and mouse";
		label(.319f,name+"    /    "+std::to_string(pad.available())+" mapped",.026f,white);
		std::string block=pad.blocker();
		label(.369f,block.empty() ? "Controller ready" : block,.025f,block.empty()?cyan:gold);
		auto &v=raw.raw;
		label(.424f,"LT "+axes(v[4])+"    RT "+axes(v[5])+"    Left "+axes(v[0])+" "+axes(v[1])+"    Right "+axes(v[2])+" "+axes(v[3]),.025f,white);
		std::string keys;
		for (int i=0;i<SDL_CONTROLLER_BUTTON_MAX;++i) if (raw.down(i)) {
			auto *s=SDL_GameControllerGetStringForButton(SDL_GameControllerButton(i));
			if (s) { if (!keys.empty()) keys+="  "; keys+=s; }
		}
		label(.477f,"Buttons    /    "+(keys.empty() ? std::string("None") : keys),.027f,cyan);
		std::string moves;
		auto add=[&](bool b,const char *s){ if (b) moves+="  "+std::string(s); };
		add(in.up,"Up");add(in.down,"Down");add(in.left,"Left");add(in.right,"Right");
		add(in.left_punch,"LP");add(in.right_punch,"RP");add(in.left_kick,"LK");add(in.right_kick,"RK");
		add(in.evade,"Evade");add(in.jump,"Jump");add(in.duck,"Duck");
		label(.535f,menu ? "Menu open    /    combat input off" : "In game    / "+(moves.empty()?std::string(" Neutral"):moves),.026f,white);
		ui.rect(.18f,.58f,.82f,.582f,dim,width,height);
		label(.625f,wasd_ ? "WASD + mouse     /     F4 for original bindings" : "Original bindings     /     F4 for WASD + mouse",.026f,cyan);
		label(.681f,wasd_ ? "W/S  move     A/D  turn     Mouse or J/K  punch" : "Main player uses the game's Control options.",.025f,white);
		label(.735f,wasd_ ? "Q/E or N/M  kick    Space  jump    Shift  evade    C  duck" : "Duel uses arrows, A/S punches and Z/X kicks.",.024f,dim);
		return;
	}
	if (pad.ready()) ready_ms_=0;
	const bool blocked=pad.releasing() && (shared || (ready_ms_>450 && !menu));
	if (banner_ || blocked) {
		const float center=menu ? .21f : .108f;
		panel(center-.036f,center+.036f);
		label(center,blocked ? "Pad "+std::to_string(pad.number())+"    /    "+pad.blocker()+"    /    F3 input" : status_,.026f,blocked ? gold : white);
	}
}
}  // namespace play
