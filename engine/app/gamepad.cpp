#include "gamepad.h"
#include "pad_profiles.h"

#include "game/runtime.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace pad {
namespace {

using game::Input;
using Field = bool Input::*;
constexpr int lt = SDL_CONTROLLER_BUTTON_MAX, rt = lt + 1;
constexpr int left = SDL_CONTROLLER_BUTTON_DPAD_LEFT, right = SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
              up = SDL_CONTROLLER_BUTTON_DPAD_UP, down = SDL_CONTROLLER_BUTTON_DPAD_DOWN;
constexpr uint32_t dpad = (1u << left) | (1u << right) | (1u << up) | (1u << down);
static_assert(rt < 32);
constexpr struct {
	std::string_view name;
	const char *label;
	int button;
	Field action;
} defaults[] = {
	{"x", "X  /  West", SDL_CONTROLLER_BUTTON_X, &Input::left_punch},
	{"y", "Y  /  North", SDL_CONTROLLER_BUTTON_Y, &Input::right_punch},
	{"a", "A  /  South", SDL_CONTROLLER_BUTTON_A, &Input::left_kick},
	{"b", "B  /  East", SDL_CONTROLLER_BUTTON_B, &Input::right_kick},
	{"lb", "Left bumper", SDL_CONTROLLER_BUTTON_LEFTSHOULDER, &Input::evade},
	{"rb", "Right bumper", SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, &Input::jump},
	{"lt", "Left trigger", lt, &Input::left_punch},
	{"rt", "Right trigger", rt, &Input::right_punch},
	{"ls", "Left stick click", SDL_CONTROLLER_BUTTON_LEFTSTICK, nullptr},
	{"rs", "Right stick click", SDL_CONTROLLER_BUTTON_RIGHTSTICK, nullptr},
};
static_assert(std::size(defaults) == Bindings::count);
constexpr auto combat_mask = [] {
	uint32_t mask = 0;
	for (const auto &d : defaults) mask |= 1u << d.button;
	return mask;
}();
// SDL can also expose a held guide, touchpad, capture key or paddle.
// Only controls the game uses should prevent arming.
constexpr uint32_t used = combat_mask | dpad | (1u << SDL_CONTROLLER_BUTTON_BACK) | (1u << SDL_CONTROLLER_BUTTON_START);
constexpr struct {
	std::string_view name;
	const char *label;
	Field field;
	Field also = nullptr;
} actions[] = {
	{"lp", "Left punch", &Input::left_punch}, {"rp", "Right punch", &Input::right_punch},
	{"lk", "Left kick", &Input::left_kick}, {"rk", "Right kick", &Input::right_kick},
	{"jump", "Jump", &Input::jump}, {"evade", "Evade", &Input::evade},
	{"duck", "Duck", &Input::duck}, {"none", "Unbound", nullptr},
	{"pp", "Both punches", &Input::left_punch, &Input::right_punch},
	{"kk", "Both kicks", &Input::left_kick, &Input::right_kick},
};

consteval int action_index(Field field, Field also = nullptr) {
	for (int i = 0; i < int(std::size(actions)); ++i)
		if (actions[i].field == field && actions[i].also == also) return i;
	throw "Unknown built-in controller action";
}

consteval auto standard_layout() {
	std::array<int, Bindings::count> layout{};
	for (int i = 0; i < Bindings::count; ++i) layout[i] = action_index(defaults[i].action);
	return layout;
}

}  // namespace

bool Frame::trigger(bool right) const { return down(right ? rt : lt); }

std::string Frame::active_buttons() const {
	std::string result;
	for (const auto &d : defaults) {
		if (!down(d.button) && !hit(d.button)) continue;
		if (!result.empty()) result += " + ";
		for (char c : d.name) result += char(c - 'a' + 'A');
	}
	return result.empty() ? "None" : result;
}

void Calibration::adjust(int row, int delta) {
	int lo = 5, hi = 90;
	if (row == StickEnter || row == TriggerEnter) lo = values_[row + 1] + 5;
	if (row == StickRelease || row == TriggerRelease) hi = values_[row - 1] - 5;
	if (row == CursorDead) hi = 60;
	values_[row] = std::clamp(values_[row] + delta, lo, hi);
}

bool Calibration::parse(std::string_view text, Calibration &result) {
	Calibration next;
	for (int i = 0; i < Count; ++i) {
		if (text.empty()) return false;
		auto &value = next.values_[i];
		auto end = text.data() + text.size();
		auto parsed = std::from_chars(text.data(), end, value);
		if (parsed.ec != std::errc{} || value < 5 || value > 90) return false;
		if (i == Count - 1) {
			if (parsed.ptr != end) return false;
		} else {
			if (parsed.ptr == end || *parsed.ptr != ' ') return false;
			text.remove_prefix(parsed.ptr + 1 - text.data());
		}
	}
	if (next.percent(StickRelease) + 5 > next.percent(StickEnter) ||
	    next.percent(TriggerRelease) + 5 > next.percent(TriggerEnter) || next.percent(CursorDead) > 60) return false;
	result = next;
	return true;
}

Bindings::Bindings() : actions_(standard_layout()) {}

Bindings Bindings::split() {
	// Four independent fingers for the limbs, leaving the thumbs on
	// movement and jump/evade. These are still single, ordinary actions.
	Bindings b;
	b.actions_[2] = action_index(&Input::jump);
	b.actions_[3] = action_index(&Input::evade);
	b.actions_[4] = action_index(&Input::left_punch);
	b.actions_[5] = action_index(&Input::right_punch);
	b.actions_[6] = action_index(&Input::left_kick);
	b.actions_[7] = action_index(&Input::right_kick);
	return b;
}

Bindings Bindings::pairs() {
	Bindings b;
	b.actions_[6] = action_index(&Input::left_punch, &Input::right_punch);
	b.actions_[7] = action_index(&Input::left_kick, &Input::right_kick);
	return b;
}

// A paired button is never a substitute for an individual side strike.
std::string Bindings::buttons_for(Field action, Field also) const {
	std::string result;
	for (int row = 0; row < count; ++row) {
		const auto &a = actions[actions_[row]];
		if (a.also != also || (a.field != action && !(action == &Input::evade && a.field == &Input::duck))) continue;
		if (!result.empty()) result += "/";
		for (char c : defaults[row].name) result += char(c - 'a' + 'A');
	}
	return result.empty() ? "unbound" : result;
}

const char *Bindings::button_name(int row) const { return defaults[row].label; }
const char *Bindings::action_name(int row) const { return actions[actions_[row]].label; }

bool Bindings::bound(int button) const {
	for (int i = 0; i < count; ++i)
		if (defaults[i].button == button) return actions[actions_[i]].field != nullptr;
	return false;
}

void Bindings::cycle(int row, int step) {
	constexpr int n = int(std::size(actions));
	actions_[row] = (actions_[row] + n + step) % n;
}

std::string Bindings::layout() const {
	std::string result;
	for (int i = 0; i < count; ++i) {
		if (i) result += ',';
		result += defaults[i].name;
		result += '=';
		result += actions[actions_[i]].name;
	}
	return result;
}

bool Bindings::configure(std::string_view bindings) {
	Bindings next;
	auto preset = bindings.substr(0, bindings.find(','));
	if (preset == "split" || preset == "pairs") {
		next = preset == "split" ? Bindings::split() : Bindings::pairs();
		bindings.remove_prefix(preset.size());
		if (bindings == ",") return false;
		if (!bindings.empty()) bindings.remove_prefix(1);
	}
	while (!bindings.empty()) {
		auto comma = bindings.find(',');
		auto item = bindings.substr(0, comma);
		auto eq = item.find('=');
		if (eq == item.npos) return false;
		const auto *key = std::find_if(std::begin(defaults), std::end(defaults), [&](auto &d) { return d.name == item.substr(0, eq); });
		const auto *action = std::find_if(std::begin(actions), std::end(actions), [&](auto &a) { return a.name == item.substr(eq + 1); });
		if (key == std::end(defaults) || action == std::end(actions)) return false;
		next.actions_[key - defaults] = int(action - actions);
		if (comma == bindings.npos) break;
		bindings.remove_prefix(comma + 1);
		if (bindings.empty()) return false;
	}
	*this = next;
	return true;
}

bool Gamepad::configure(std::string_view layout) {
	if (!bindings.configure(layout)) return false;
	sampling_ = bindings;
	device_calibration_ = false;
	profile_notice_.clear();
	return true;
}

void Gamepad::apply(const Bindings &draft, bool device_calibration) {
	bindings = draft;
	device_calibration_ = device_calibration && connected();
	if (device_calibration && !connected()) bindings.calibration = {};
	profile_notice_.clear();
	reset();
}

Gamepad::Gamepad(bool enable, bool (*filter)(int)) : Gamepad(enable, filter, false) {}

Gamepad::Gamepad(bool enable, bool (*filter)(int), bool inventory) : filter_(filter), inventory_(inventory) {
	if (!enable) return;
	const char *enabled = std::getenv("OPENBG_GAMEPAD");
	if (enabled && std::string_view(enabled) == "0") return;
	const bool layout_override = load_launch_bindings();
	if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
		fprintf(stderr, "[pad] SDL controller support unavailable: %s\n", SDL_GetError());
		return;
	}
	initialized_ = true;
	scan();
	if (!inventory_) load_launch_profile(layout_override);
}

bool Gamepad::load_launch_bindings() {
	const char *config = std::getenv("OPENBG_PAD_BINDINGS");
	// A launcher preference may only replace the unconfigured default.
	// Explicit remaps (including partial ones) still start from Standard.
	const char *preferred = std::getenv("OPENBG_PAD_DEFAULT");
	const bool pairs = preferred && std::string_view(preferred) == "pairs";
	if (!configure(config && *config ? config : pairs ? "pairs" : "")) {
		fprintf(stderr, "[pad] invalid OPENBG_PAD_BINDINGS, using defaults\n");
		configure("");
	}
	return config && *config;
}

void Gamepad::load_launch_profile(bool layout_override) {
	if (const char *slot = std::getenv("OPENBG_PAD_PROFILE"); slot && *slot) {
		Profiles profiles;
		profiles.refresh();
		auto selected = profiles.startup(slot);
		if (!selected) {
			profile_notice_ = "Profile unavailable. Using session controls.";
		} else {
			// A launch remap takes precedence over saved button assignments.
			auto draft = layout_override ? bindings : selected->bindings;
			draft.calibration = selected->bindings.calibration;
			apply(draft, true);
			profile_notice_ = connected() ? "Calibration loaded for this pad" : "No active pad. Calibration skipped.";
		}
		fprintf(stderr, "[pad] %s\n", profile_notice_.c_str());
	}
}

std::string Gamepad::name() const {
	const char *name = device_ ? SDL_GameControllerName(device_) : nullptr;
	return name && *name ? name : connected() ? "Controller" : "";
}

Frame Gamepad::raw() const {
	Frame f;
	if (!focused_) return f;
	if (stream_) f = *stream_;
	else {
		if (!device_ || !SDL_GameControllerGetAttached(device_)) return f;
		for (int i = 0; i < SDL_CONTROLLER_BUTTON_MAX; ++i)
			if (SDL_GameControllerGetButton(device_, SDL_GameControllerButton(i))) f.held |= 1u << i;
		for (int i = 0; i < SDL_CONTROLLER_AXIS_MAX; ++i)
			f.raw[i] = SDL_GameControllerGetAxis(device_, SDL_GameControllerAxis(i));
	}
	for (int b : {lt, rt}) {
		auto opt = held_ & (1u << b) ? Calibration::TriggerRelease : Calibration::TriggerEnter;
		if (f.raw[b == lt ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT] >=
		    (sampling_.calibration.percent(opt) * 32768 + 50) / 100) f.held |= 1u << b;
	}
	return f;
}

std::string Gamepad::blocker() const {
	if (!focused_) return "Window inactive";
	if (waiting_) return "Press Start or Enter";
	if (!connected()) return available() ? "Start selects a pad" : "No mapped pad";
	if (armed_) return {};
	auto f = raw();
	if (f.trigger(false) && f.trigger(true)) return "Release LT and RT";
	if (f.trigger(false)) return "Release LT";
	if (f.trigger(true)) return "Release RT";
	if (f.held & used) {
		for (int i = 0; i < SDL_CONTROLLER_BUTTON_MAX; ++i) if (f.down(i) && (used & (1u << i))) {
			auto *label = SDL_GameControllerGetStringForButton(SDL_GameControllerButton(i));
			return std::string("Release ") + (label ? label : "button");
		}
	}
	auto radius = [&](int x, int y) { return std::hypot(f.raw[x], f.raw[y]) * (100.f / 32768); };
	if (radius(SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY) >=
	    sampling_.calibration.percent(stick_active_ ? Calibration::StickRelease : Calibration::StickEnter)) return "Centre left stick";
	if (radius(SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY) > sampling_.calibration.percent(Calibration::CursorDead))
		return "Centre right stick";
	return "Checking neutral";
}

std::string Gamepad::top_button() const {
	if (stream_) return stream_face_ == 1 ? "Triangle" : stream_face_ == 2 ? "Top button" : "Pad Y";
#if SDL_VERSION_ATLEAST(2, 0, 12)
	if (device_) switch (SDL_GameControllerGetType(device_)) {
		case SDL_CONTROLLER_TYPE_PS3:
		case SDL_CONTROLLER_TYPE_PS4:
#if SDL_VERSION_ATLEAST(2, 0, 14)
		case SDL_CONTROLLER_TYPE_PS5:
#endif
			return "Triangle";
		case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return "Top button";
		default: break;
	}
#endif
	return "Pad Y";
}

void Gamepad::clear_edges() {
	pending_north_ = -1;
	for (auto &pad : pads_) pad.start_up = pad.north_up = false;
}

void Gamepad::choose(const Device *owner) {
	if (device_calibration_) {
		bindings.calibration = {};
		device_calibration_ = false;
		profile_notice_ = "Controller changed. Calibration reset.";
	}
	stream_ = nullptr;
	device_ = owner ? owner->handle : nullptr;
	instance_ = owner ? owner->id : -1;
	number_ = owner ? owner->number : 0;
	++owner_epoch_;
	waiting_ = keyboard_ = editing_ = false;
	clear_edges();
	reset();
}

void Gamepad::use_keyboard() {
	if (!initialized_ || !waiting_ || !focused_) return;
	choose(nullptr);
	keyboard_ = claimed_ = true;
	fprintf(stderr, "[pad] keyboard selected after disconnect\n");
}

void Gamepad::scan() {
	last_scan_ = SDL_GetTicks();
	for (auto it = pads_.begin(); it != pads_.end();) {
		if (SDL_GameControllerGetAttached(it->handle)) {
			++it;
			continue;
		}
		bool owner = it->id == instance_;
		fprintf(stderr, "[pad] pad %d disconnected%s\n", it->number, owner ? ", waiting for Start or Enter" : "");
		if (owner) {
			choose(nullptr);
			waiting_ = true;
		}
		SDL_GameControllerClose(it->handle);
		it = pads_.erase(it);
	}
	// Indices are mutable. Match open handles by SDL instance only while
	// attached, and report a session ordinal to the player.
	int unsupported = 0;
	for (int i = 0, n = SDL_NumJoysticks(); i < n; ++i) {
		if (filter_ && !filter_(i)) continue;
		if (!SDL_IsGameController(i)) { ++unsupported; continue; }
		auto id = SDL_JoystickGetDeviceInstanceID(i);
		if (std::any_of(pads_.begin(), pads_.end(), [id](const auto &p) { return p.id == id; })) continue;
		auto *handle = id < 0 ? nullptr : SDL_GameControllerOpen(i);
		if (!handle) { ++unsupported; continue; }
		pads_.push_back({handle, id, next_number_++});
		const char *label = SDL_GameControllerName(handle);
		fprintf(stderr, "[pad] pad %d detected: %s (%d mapped)\n", pads_.back().number, label ? label : "controller", available());
	}
	if (unsupported_ != unsupported) {
		unsupported_ = unsupported;
		fprintf(stderr, "[pad] unmapped or unavailable joysticks: %d\n", unsupported_);
	}
	if (!inventory_ && !connected() && !waiting_ && !keyboard_ && pads_.size() == 1) {
		choose(&pads_.front());
		fprintf(stderr, "[pad] pad %d selected automatically, release controls\n", number_);
	}
}

void Gamepad::claim_button(Device &pad, int button, bool down) {
	if (button != SDL_CONTROLLER_BUTTON_START && button != SDL_CONTROLLER_BUTTON_Y) return;
	bool &up = button == SDL_CONTROLLER_BUTTON_START ? pad.start_up : pad.north_up;
	bool edge = up && down;
	up = !down;
	if (!edge || pad.id == instance_ || claimed_ || editing_) return;
	if (button == SDL_CONTROLLER_BUTTON_START) {
		choose(&pad);
		claimed_ = true;
		fprintf(stderr, "[pad] pad %d claimed with Start, release controls\n", number_);
	} else if (!waiting_ && pending_north_ < 0) {
		// Only a ready non-modal Main or Pause menu may accept this.
		pending_north_ = pad.id;
	}
}

void Gamepad::poll() {
	if (!initialized_) return;
	// Recover from a missing hotplug event, including an unmapped joystick
	// acquiring a mapping. Avoid enumerating the system on every frame.
	if (SDL_GetTicks() - last_scan_ >= 1000 ||
	    (device_ && !SDL_GameControllerGetAttached(device_))) scan();
	if (focused_) {
		for (auto &pad : pads_) {
			claim_button(pad, SDL_CONTROLLER_BUTTON_START, SDL_GameControllerGetButton(pad.handle, SDL_CONTROLLER_BUTTON_START));
			claim_button(pad, SDL_CONTROLLER_BUTTON_Y, SDL_GameControllerGetButton(pad.handle, SDL_CONTROLLER_BUTTON_Y));
		}
	}
	claimed_ = false;
}

void Gamepad::reset() {
	held_ = pressed_ = chord_ = direction_ = 0;
	exit_fight_ = false;
	axes_.fill(0);
	stick_active_ = armed_ = editor_armed_ = false;
	sampling_ = bindings;
}

void Gamepad::stop() {
	if (!initialized_) return;
	choose(nullptr);
	for (auto &pad : pads_) SDL_GameControllerClose(pad.handle);
	pads_.clear();
	unsupported_ = 0;
	SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
	initialized_ = false;
}

void Gamepad::button(int id, bool down) {
	const uint32_t bit = 1u << id;
	if (!down) held_ &= ~bit;
	else if (!(held_ & bit)) {
		pressed_ |= bit;
		held_ |= bit;
		// Preserve the latest actual chord. OR-ing all rising edges can
		// turn two non-overlapping quick taps into a two-punch throw.
		if ((bit & combat_mask) && sampling_.bound(id)) chord_ = held_ & combat_mask;
		if (bit & dpad) direction_ = held_ & dpad;
		if (id == SDL_CONTROLLER_BUTTON_START && (held_ & (1u << SDL_CONTROLLER_BUTTON_BACK))) exit_fight_ = true;
	}
}

void Gamepad::axis(int id, int value) {
	axes_[id] = value;
	if (id == SDL_CONTROLLER_AXIS_TRIGGERLEFT || id == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
		int b = id == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? lt : rt;
		auto threshold = held_ & (1u << b) ? Calibration::TriggerRelease : Calibration::TriggerEnter;
		button(b, value >= (sampling_.calibration.percent(threshold) * 32768 + 50) / 100);
	}
}

void Gamepad::event(const SDL_Event &e) {
	if (!initialized_) return;
	if (e.type == SDL_WINDOWEVENT) {
		switch (e.window.event) {
			case SDL_WINDOWEVENT_FOCUS_LOST:
			case SDL_WINDOWEVENT_MINIMIZED: focused_ = false; reset(); clear_edges(); break;
			case SDL_WINDOWEVENT_FOCUS_GAINED: focused_ = true; reset(); clear_edges(); break;
		}
	} else if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED ||
	           e.type == SDL_JOYDEVICEADDED || e.type == SDL_JOYDEVICEREMOVED) {
		scan();
	} else if (e.type == SDL_CONTROLLERDEVICEREMAPPED) {
		if (e.cdevice.which == instance_) reset();
		clear_edges();
		scan();
	} else if (focused_ && (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP)) {
		for (auto &pad : pads_) if (pad.id == e.cbutton.which) {
			bool down = e.type == SDL_CONTROLLERBUTTONDOWN;
			if (pad.id == instance_ && e.cbutton.button < SDL_CONTROLLER_BUTTON_MAX) button(e.cbutton.button, down);
			claim_button(pad, e.cbutton.button, down);
			break;
		}
	} else if (device_ && focused_ && e.type == SDL_CONTROLLERAXISMOTION &&
	           e.caxis.which == instance_ && e.caxis.axis < SDL_CONTROLLER_AXIS_MAX) {
		axis(e.caxis.axis, e.caxis.value);
	}
}

Frame Gamepad::sample(bool accept, const Bindings *preview, bool allow_setup) {
	poll();
	SDL_JoystickID north = pending_north_;
	pending_north_ = -1;
	if (north >= 0 && focused_ && accept && allow_setup && !preview && !editing_ && !waiting_) {
		for (auto &pad : pads_) if (pad.id == north) {
			choose(&pad);
			fprintf(stderr, "[pad] pad %d selected for setup\n", number_);
			Frame f;
			f.can_edit = true;
			f.pressed = 1u << SDL_CONTROLLER_BUTTON_Y;
			return f;
		}
	}
	if (!connected() || (device_ && !SDL_GameControllerGetAttached(device_))) return {};
	if (!focused_ || !accept) {
		reset();
		return {};
	}
	// Remember the values used by the event pump between accepted frames.
	// A live test never changes the player's saved session bindings.
	sampling_ = preview ? *preview : bindings;
	// Reconcile with the snapshot so even a dropped release cannot stick.
	for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b)
		button(b, stream_ ? stream_->down(b) : SDL_GameControllerGetButton(device_, SDL_GameControllerButton(b)));
	for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; ++a)
		axis(a, stream_ ? stream_->raw[a] : SDL_GameControllerGetAxis(device_, SDL_GameControllerAxis(a)));

	const float lx = axes_[SDL_CONTROLLER_AXIS_LEFTX] / 32768.f, ly = axes_[SDL_CONTROLLER_AXIS_LEFTY] / 32768.f;
	const float rx = axes_[SDL_CONTROLLER_AXIS_RIGHTX] / 32768.f, ry = axes_[SDL_CONTROLLER_AXIS_RIGHTY] / 32768.f;
	const float radius = std::hypot(rx, ry);
	const auto &cal = sampling_.calibration;
	const float pointer_dead = cal.percent(Calibration::CursorDead) / 100.f;
	const float threshold = cal.percent(stick_active_ ? Calibration::StickRelease : Calibration::StickEnter) / 100.f;
	stick_active_ = lx * lx + ly * ly >= threshold * threshold;
	Frame f;
	// A worn stick may never return fully to centre. After the digital
	// controls rest, allow access to calibration without arming combat.
	f.ready = armed_;
	f.can_edit = editor_armed_;
	if (armed_ || editor_armed_) {
		f.raw = axes_;
		f.held = held_;
		f.pressed = pressed_;
		// A release in this frame wins over any earlier frame's held
		// button, even when SDL reports the replacement press first.
		f.combat = (held_ | (chord_ & pressed_)) & combat_mask;
		f.exit_fight = armed_ && exit_fight_;
		// One whole direction source at a time. Opposite D-pad directions
		// neutralize, and a released tap never cancels a newly held direction.
		uint32_t bits = (held_ & dpad) ? held_ : (direction_ & pressed_);
		if (bits & dpad) {
			f.dpad = true;
			f.x = int(bool(bits & (1u << right))) - int(bool(bits & (1u << left)));
			f.y = int(bool(bits & (1u << down))) - int(bool(bits & (1u << up)));
		} else if (stick_active_) {
			// Eight equal sectors, boundaries at tan(22.5 degrees).
			if (std::abs(lx) >= std::abs(ly) * 0.414214f) f.x = lx > 0 ? 1 : -1;
			if (std::abs(ly) >= std::abs(lx) * 0.414214f) f.y = ly > 0 ? 1 : -1;
		}
		if (radius > pointer_dead) {
			float t = (std::min(1.f, radius) - pointer_dead) / (1.f - pointer_dead);
			float speed = (0.20f * t + 0.80f * t * t) / radius;
			f.rx = rx * speed;
			f.ry = ry * speed;
		}
	}
	if (!armed_) {
		// Held controls cannot click through a transition, reconnect or alt-tab.
		armed_ = !(held_ & used) && !stick_active_ && radius <= pointer_dead;
		if (!(held_ & used & ((1u << SDL_CONTROLLER_BUTTON_MAX) - 1u))) editor_armed_ = true;
	}
	pressed_ = chord_ = direction_ = 0;
	exit_fight_ = false;
	return f;
}

void Gamepad::merge(const Frame &f, Input &keys) const {
	if (f.ready) bindings.map(f, keys);
}

void Bindings::map(const Frame &f, Input &keys) const {
	// Preserve the keyboard's exact state (including simultaneous opposites).
	if (!keys.left && !keys.right) keys.left = f.x < 0, keys.right = f.x > 0;
	if (!keys.up && !keys.down) keys.up = f.y < 0, keys.down = f.y > 0;
	for (int i = 0; i < Bindings::count; ++i) {
		int b = defaults[i].button;
		if (!(f.combat & (1u << b))) continue;
		// Expand once in this sample. No invented intermediate button edges.
		const auto &action = actions[actions_[i]];
		if (action.field) keys.*action.field = true;
		if (action.also) keys.*action.also = true;
	}
}

}  // namespace pad
