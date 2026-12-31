#pragma once
#include <SDL.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace play {
// Feed the application's own event queue only in a hidden screenshot run.
// No synthetic keyboard or pointer events are sent to the desktop.
class Capture {
	struct Step { int frame; SDL_Event event; };
	std::vector<Step> events_;
	int last_=-1;
public:
	explicit Capture(bool screenshot) {
		const char *source=screenshot ? SDL_getenv("OPENBG_DESKTOP_CAPTURE") : nullptr;
		if (!source || !*source) return;
		std::string input(source);
		for (size_t p=0;p<input.size();) {
			size_t q=input.find(',',p);
			std::string item=input.substr(p,q-p);
			char action[32]={};
			int first=-1,last=-1;
			if (sscanf(item.c_str(),"%31[a-z0-9_]@%d-%d",action,&first,&last)<2 || first<0)
				throw std::runtime_error("invalid desktop sample");
			if (last<first) last=first;
			std::string key=action;
			if (key=="hint" || key=="left" || key=="right" || key=="side1" || key=="side2") {
				for (bool press : {true,false}) {
					SDL_Event ev{};
					ev.type=press ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
					ev.button.button=key=="right" ? SDL_BUTTON_RIGHT : key=="side1" ? SDL_BUTTON_X1 : key=="side2" ? SDL_BUTTON_X2 : SDL_BUTTON_LEFT;
					ev.button.clicks=1;
					ev.button.x=key=="hint" ? 280 : 640;
					ev.button.y=key=="hint" ? 33 : 360;
					events_.push_back({press ? first : last+1,ev});
				}
			} else {
				const bool ctrl=key.starts_with("ctrl_");
				if (ctrl) key.erase(0,5);
				SDL_Scancode sc=key=="enter" ? SDL_SCANCODE_RETURN : key=="shift" ? SDL_SCANCODE_LSHIFT : SDL_GetScancodeFromName(key.c_str());
				if (sc==SDL_SCANCODE_UNKNOWN) throw std::runtime_error("invalid desktop key");
				for (int f=first;f<=last+1 && f<100000;++f) {
					if (f!=first && f!=last+1 && (f-first)%9!=0) continue;
					SDL_Event ev{};
					ev.type=f==last+1 ? SDL_KEYUP : SDL_KEYDOWN;
					ev.key.keysym.scancode=sc;
					ev.key.keysym.sym=SDL_GetKeyFromScancode(sc);
					if (ctrl) ev.key.keysym.mod=KMOD_CTRL;
					ev.key.repeat=f!=first && f!=last+1;
					events_.push_back({f,ev});
					if (sc==SDL_SCANCODE_Y && f<=last) {
						SDL_Event text{};
						text.type=SDL_TEXTINPUT;
						text.text.text[0]='y';
						events_.push_back({f,text});
					}
				}
			}
			if (q==input.npos) break;
			p=q+1;
		}
	}
	bool enabled() const { return !events_.empty(); }
	void step(int frame) {
		if (last_==frame) return;
		last_=frame;
		for (auto &item:events_) if (item.frame==frame && SDL_PushEvent(&item.event)<0) throw std::runtime_error("failed to queue local capture");
	}
};
}  // namespace play
