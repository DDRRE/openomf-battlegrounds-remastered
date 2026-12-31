// A process-local virtual pad for reproducible hidden screenshot tests.
// SDL button names or lt,rt,lookleft,lookright,lookup,lookhalf followed by @first[-last], frames start at zero.
// No synthetic system input and no controller access during normal captures.
#pragma once
#include <SDL.h>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

namespace pad {
class Capture {
	struct Press { int button, begin, end; };
	std::vector<Press> input_;
	SDL_Joystick *device_ = nullptr;
	int index_ = -1, first_ = 0, last_ = 2147483647;
public:
	explicit Capture(bool screenshot, const char *key="OPENBG_PAD_CAPTURE") {
		const char *spec = screenshot ? SDL_getenv(key) : nullptr;
		// SDL_getenv may reuse its buffer on the next call on Windows.
		std::string list = spec ? spec : "";
		if (screenshot) {
			auto span=std::string(key)+"_SPAN";
			if (const char *v=SDL_getenv(span.c_str())) {
				if (sscanf(v,"%d-%d",&first_,&last_)!=2 || first_<0 || last_<first_) throw std::runtime_error("invalid virtual pad span");
			}
		}
		if (list.empty()) return;
#if SDL_VERSION_ATLEAST(2,0,14)
		SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
		for (size_t at=0;at<list.size();) {
			size_t end=list.find(',',at);
			std::string item=list.substr(at,end-at);
			char key[32]={};
			int a=-1,b=-1;
			if (sscanf(item.c_str(),"%31[a-z_]@%d-%d",key,&a,&b)<2 || a<0)
				throw std::runtime_error("invalid capture action");
			int id=int(SDL_GameControllerGetButtonFromString(key));
			if (std::string(key)=="lt") id=SDL_CONTROLLER_BUTTON_MAX;
			if (std::string(key)=="rt") id=SDL_CONTROLLER_BUTTON_MAX+1;
			if (std::string(key)=="lookleft") id=SDL_CONTROLLER_BUTTON_MAX+2;
			if (std::string(key)=="lookright") id=SDL_CONTROLLER_BUTTON_MAX+3;
			if (std::string(key)=="lookup") id=SDL_CONTROLLER_BUTTON_MAX+4;
			if (std::string(key)=="lookhalf") id=SDL_CONTROLLER_BUTTON_MAX+5;
			if (std::string(key)=="lsleft") id=SDL_CONTROLLER_BUTTON_MAX+6;
			if (std::string(key)=="lsright") id=SDL_CONTROLLER_BUTTON_MAX+7;
			if (std::string(key)=="lsup") id=SDL_CONTROLLER_BUTTON_MAX+8;
			if (std::string(key)=="lsdown") id=SDL_CONTROLLER_BUTTON_MAX+9;
			if (std::string(key)=="lshalf") id=SDL_CONTROLLER_BUTTON_MAX+10;
			if (std::string(key)=="lookdown") id=SDL_CONTROLLER_BUTTON_MAX+11;
			if (id<0) throw std::runtime_error("invalid capture button");
			input_.push_back({id,a,b<0 ? a : b});
			if (end==std::string::npos) break;
			at=end+1;
		}
#else
		throw std::runtime_error("virtual pad capture requires SDL 2.0.14");
#endif
	}
	bool enabled() const { return !input_.empty(); }
	static bool only_virtual(int index) {
#if SDL_VERSION_ATLEAST(2,0,14)
		return SDL_JoystickIsVirtual(index)==SDL_TRUE;
#else
		(void)index;
		return false;
#endif
	}
	void attach(int frame=0) {
#if SDL_VERSION_ATLEAST(2,0,14)
		if (!enabled() || device_ || frame<first_ || frame>last_) return;
		index_=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,SDL_CONTROLLER_AXIS_MAX,SDL_CONTROLLER_BUTTON_MAX,0);
		if (index_<0 || !only_virtual(index_) || !(device_=SDL_JoystickOpen(index_)))
			throw std::runtime_error("failed to attach virtual controller");
#endif
	}
	void step(int frame) {
#if SDL_VERSION_ATLEAST(2,0,14)
		if (device_ && frame>last_) detach();
		if (!device_ && enabled()) attach(frame);
		if (!device_) return;
		std::array<bool,SDL_CONTROLLER_BUTTON_MAX+12> held{};
		for (const auto &p : input_) if (p.begin<=frame && frame<=p.end) held[p.button]=true;
		for (int i=0; i<SDL_CONTROLLER_BUTTON_MAX; ++i) SDL_JoystickSetVirtualButton(device_,i,held[i]);
		SDL_JoystickSetVirtualAxis(device_,SDL_CONTROLLER_AXIS_TRIGGERLEFT,held[SDL_CONTROLLER_BUTTON_MAX] ? 32767 : -32768);
		SDL_JoystickSetVirtualAxis(device_,SDL_CONTROLLER_AXIS_TRIGGERRIGHT,held[SDL_CONTROLLER_BUTTON_MAX+1] ? 32767 : -32768);
		SDL_JoystickSetVirtualAxis(device_,SDL_CONTROLLER_AXIS_RIGHTX,held[SDL_CONTROLLER_BUTTON_MAX+2] ? -32768 :
		                        held[SDL_CONTROLLER_BUTTON_MAX+3] ? 32767 : held[SDL_CONTROLLER_BUTTON_MAX+5] ? 16384 : 0);
		SDL_JoystickSetVirtualAxis(device_,SDL_CONTROLLER_AXIS_RIGHTY,held[SDL_CONTROLLER_BUTTON_MAX+4] ? -32768 :
		                        held[SDL_CONTROLLER_BUTTON_MAX+11] ? 32767 : 0);
		SDL_JoystickSetVirtualAxis(device_,SDL_CONTROLLER_AXIS_LEFTX,held[SDL_CONTROLLER_BUTTON_MAX+6] ? -32768 :
		                        held[SDL_CONTROLLER_BUTTON_MAX+7] ? 32767 : held[SDL_CONTROLLER_BUTTON_MAX+10] ? 16384 : 0);
		SDL_JoystickSetVirtualAxis(device_,SDL_CONTROLLER_AXIS_LEFTY,held[SDL_CONTROLLER_BUTTON_MAX+8] ? -32768 :
		                        held[SDL_CONTROLLER_BUTTON_MAX+9] ? 32767 : 0);
		SDL_JoystickUpdate();
#else
		(void)frame;
#endif
	}
	void detach() {
#if SDL_VERSION_ATLEAST(2,0,14)
		if (!device_) return;
		SDL_JoystickID instance=SDL_JoystickInstanceID(device_);
		SDL_JoystickClose(device_);
		device_=nullptr;
		for (int i=0; i<SDL_NumJoysticks(); ++i) {
			if (only_virtual(i) && SDL_JoystickGetDeviceInstanceID(i)==instance) {
				SDL_JoystickDetachVirtual(i);
				break;
			}
		}
#endif
	}
	~Capture() { detach(); }
};
}  // namespace pad
