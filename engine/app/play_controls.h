#pragma once
#include "gamepad.h"
#include "game/runtime.h"
#include <bitset>
#include <cstdint>
#include <string>

namespace render { class OverlayRenderer; }
namespace play {
// Desktop events and controller ownership are presentation state. The only
// output consumed by a fighter is the existing eleven-boolean Input.
class Controls {
public:
	explicit Controls(bool visible = true);
	bool modern() const { return wasd_; }
	bool diagnostic() const { return debug_; }
	bool controls_locked() const { return !focused_ || neutral_ || waiting_ || claim_; }
	// Run once per SDL event after the pad has seen it. The menu opener
	// runs only on a fresh, unmodified key press or a hit on its bounds.
	template<class Open>
	bool route(const SDL_Event &e, pad::Gamepad &pad, bool combat, bool hint_hit, bool panel, Open open) {
		const bool key=e.type==SDL_KEYDOWN;
		const bool left=e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_LEFT;
		bool done=event(e,pad,combat,panel);
		if (done) return true;
		// A second click on the opener must not dismiss a panel opened by the first.
		if (panel && left && hint_hit && e.button.clicks>1) {
			click_=true;
			return true;
		}
		bool key_hint=key && !e.key.repeat && plain(e.key) &&
		              (e.key.keysym.sym==SDLK_F2 || e.key.keysym.sym==SDLK_y || e.key.keysym.scancode==SDL_SCANCODE_Y);
		if (!pad.waiting() && !combat && !claim_ && !panel && (key_hint || (left && hint_hit)) && open()) {
			if (key_hint) consume(e.key);
			else click_=true;
			drop_activity();
			return true;
		}
		return false;
	}
	void after_events(pad::Gamepad &pad);
	void tick(unsigned ms,bool combat);
	void apply(game::Input &input) const;
	void draw(render::OverlayRenderer &ui, const pad::Gamepad &pad,const game::Input &in,int width,int height,bool menu,bool can_claim_keyboard=true,bool shared=false);
	void end_frame();
private:
	bool event(const SDL_Event &e,pad::Gamepad &pad,bool combat,bool panel);
	static bool plain(const SDL_KeyboardEvent &k) { return (k.keysym.mod & (KMOD_ALT|KMOD_CTRL|KMOD_GUI))==0; }
	void consume(const SDL_KeyboardEvent &k);
	void drop_activity();
	void owner(const pad::Gamepad &pad);
	bool focused_=true,wasd_=false,debug_=false,enabled_=true,neutral_=false,claim_=false;
	bool waiting_=false,click_=false,ignore_text_=false,combat_=false;
	uint32_t epoch_=0;
	unsigned banner_=0;
	std::string status_;
	std::bitset<SDL_NUM_SCANCODES> consumed_;
	unsigned down_=0,held_=0,taps_=0,combination_=0,ready_ms_=0;
};
}  // namespace play
