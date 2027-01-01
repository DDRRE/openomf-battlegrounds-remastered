// Only active in the explicitly enabled, hidden loopback verification.
#pragma once
#include <SDL.h>
#include <array>
#include <stdexcept>
namespace couch {
struct Proof {
	std::array<SDL_Joystick *,2> pads{};
	bool mixed=false,lost=false,restored=false;
	int step=0,active=0,stable=0,first_menu[2]={};
	bool retry_test=false,closing=false,focus_test=false,glance_test=false;
	int rules_test=0, edit_step=0;
	bool key_state[SDL_NUM_SCANCODES]={};
	static bool virtual_only(int index) {
#if SDL_VERSION_ATLEAST(2,0,14)
		return SDL_JoystickIsVirtual(index)==SDL_TRUE;
#else
		return false;
#endif
	}
	void remove(int i) {
#if SDL_VERSION_ATLEAST(2,0,14)
		if (!pads[i]) return;
		auto id=SDL_JoystickInstanceID(pads[i]);
		SDL_JoystickClose(pads[i]); pads[i]=nullptr;
		for(int j=0;j<SDL_NumJoysticks();++j)
			if (virtual_only(j) && SDL_JoystickGetDeviceInstanceID(j)==id) { SDL_JoystickDetachVirtual(j); break; }
#endif
	}
	void add(int i) {
#if SDL_VERSION_ATLEAST(2,0,14)
		int index=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,SDL_CONTROLLER_AXIS_MAX,SDL_CONTROLLER_BUTTON_MAX,0);
		if (index<0 || !virtual_only(index) || !(pads[i]=SDL_JoystickOpen(index))) throw std::runtime_error("test pad failed");
		for(int k:{SDL_CONTROLLER_AXIS_TRIGGERLEFT,SDL_CONTROLLER_AXIS_TRIGGERRIGHT})
			SDL_JoystickSetVirtualAxis(pads[i],k,-32768);
#else
		(void)i; throw std::runtime_error("no SDL virtual controllers");
#endif
	}
	void start(bool keyboard) { mixed=keyboard; if (!mixed) add(0); add(1); SDL_JoystickUpdate(); }
	~Proof() { remove(0); remove(1); }
	void key(int sc,bool down) {
		if(key_state[sc]==down) return;
		key_state[sc]=down;
		SDL_Event e{};
		e.type=down?SDL_KEYDOWN:SDL_KEYUP;
		e.key.keysym.scancode=SDL_Scancode(sc);
		e.key.keysym.sym=SDL_GetKeyFromScancode(SDL_Scancode(sc));
		e.key.state=down;
		SDL_PushEvent(&e);
	}
	// One parent tick is about 10 ms. The disconnect is deliberately
	// independent of all network operations and happens during play.
	template<class Pair>
	void drive(Pair &players,bool live) {
#if SDL_VERSION_ATLEAST(2,0,14)
		++step;
		// A host with an existing player can have a live first scene
		// before the new match loads. Wait for both clients to settle.
		stable=live ? stable+1 : 0;
		if (stable>=160 || active) ++active;
		int drop=mixed ? 1 : 0;
		if (retry_test && active==270) players[1].link.get()->quit.store(1);
		if (focus_test && (active==980 || active==1206)) {
			SDL_Event event{};
			event.type=SDL_WINDOWEVENT;
			for (auto action:{SDL_WINDOWEVENT_FOCUS_LOST,SDL_WINDOWEVENT_FOCUS_GAINED}) {
				event.window.event=Uint8(action);
				SDL_PushEvent(&event);
			}
		}
		if (!retry_test && active==440) { remove(drop); lost=true; }
		if (!retry_test && active==518) { add(drop); restored=true; }
		for (int i:{0,1}) {
			if (players[i].stage()==Picking && !active) ++first_menu[i];
			bool confirm=(!active && ((step>=145 && step<153) || (first_menu[i]>40 && first_menu[i]%90<8)));
			const bool edit=rules_test && !active && !first_menu[i];
			const auto panel_button=[&](int status) { return edit && !i && edit_step==status; };
			const bool open=edit && !i && (step==125 || edit_step==25);
			const bool change=panel_button(6) || panel_button(31) || (rules_test>=2 && panel_button(36)) ||
			                  (rules_test>=3 && panel_button(41)) || (rules_test>=4 && panel_button(46));
			if (edit) confirm=(i && step==110) || panel_button(54) || edit_step==68;
			bool claim=step>=50+30*i && step<60+30*i;
			bool press=active>175 && active<938 && (active+38*i)%87<15;
			if (mixed && i==0) {
				key(SDL_SCANCODE_RETURN,claim || confirm);
				key(SDL_SCANCODE_R,open);
				key(SDL_SCANCODE_RIGHT,change);
				if (rules_test && !active) key(SDL_SCANCODE_ESCAPE,panel_button(15));
				key(SDL_SCANCODE_W,active>100 && active<(closing ? 1300 : 998));
				key(SDL_SCANCODE_J,press || (closing && active>=1180 && active<1200));
				if (closing) {
					if (!rules_test || active) key(SDL_SCANCODE_ESCAPE,(focus_test && active>=880 && active<1030) ||
					    (!focus_test && active>=1240 && active<1250) || active>=1350);
				}
				continue;
			}
			if (!pads[i]) continue;
			if (glance_test) {
				// Pan in opposite directions, including an unplug and a
				// replacement held off centre. End at neutral for retry.
				bool pan=(active>=275 && active<590) || (active>=670 && active<880) || (active>=1140 && active<1220);
				SDL_JoystickSetVirtualAxis(pads[i],SDL_CONTROLLER_AXIS_RIGHTX,pan ? (i ? -32768 : 32767) : 0);
			}
			for (int b=0;b<SDL_CONTROLLER_BUTTON_MAX;++b) {
				bool held=false;
				if (b==SDL_CONTROLLER_BUTTON_START) held=claim || (i==drop && active>=565 && active<578);
				if (b==SDL_CONTROLLER_BUTTON_A) held=confirm;
				if (b==SDL_CONTROLLER_BUTTON_DPAD_RIGHT && change) held=true;
				if (b==SDL_CONTROLLER_BUTTON_DPAD_UP) held=(active>100 && active<(i==drop?440:995)) || (active>615 && active<995);
				if (b==SDL_CONTROLLER_BUTTON_X && i==0) held=press || open;
				if (b==SDL_CONTROLLER_BUTTON_B) held=(i==1 && press) || panel_button(15);
				if (b==SDL_CONTROLLER_BUTTON_Y && i==drop && active>=527 && active<546) held=true;
				if (closing) {
					if (b==SDL_CONTROLLER_BUTTON_BACK)
						held=(i==drop && active>=1050 && active<1210) || active>=1350 ||
						     (!focus_test && i!=drop && active>=1240 && active<1250);
					if (i==drop) {
						if (b==SDL_CONTROLLER_BUTTON_DPAD_UP && active>=1051 && active<1280) held=true;
						if (b==SDL_CONTROLLER_BUTTON_X && active>=1182 && active<1204) held=true;
					}
					if (i!=drop) {
						if (b==SDL_CONTROLLER_BUTTON_DPAD_UP && active>=995 && active<1300) held=true;
						if (b==SDL_CONTROLLER_BUTTON_X && active>=1180 && active<1200) held=true;
						if (b==SDL_CONTROLLER_BUTTON_B && active>=1210 && active<1230) held=true;
					}
				}
				if (retry_test && active) {
					// Keep P1 playing throughout. P2 must press A again after
					// leaving, then use fresh inputs once the new client loads.
					held=(b==SDL_CONTROLLER_BUTTON_DPAD_UP && ((i==0 && (active<1300 || active>1550)) || active<250 || active>1750)) ||
					     (b==SDL_CONTROLLER_BUTTON_X && (active%80)<10 && ((i==0 && (active<1300 || active>1550)) || active<250 || active>1750)) ||
					     (i==1 && b==SDL_CONTROLLER_BUTTON_A && active>=540 && active<550);
				}
				SDL_JoystickSetVirtualButton(pads[i],b,Uint8(held));
			}
		}
		SDL_JoystickUpdate();
#endif
	}
};
} // namespace couch
