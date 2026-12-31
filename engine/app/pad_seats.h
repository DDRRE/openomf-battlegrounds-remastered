// Optional local multiplayer input. Only Seats opens SDL controllers.
// No window, socket, thread, event pump or background input policy here.
#pragma once

#include "gamepad.h"
#include <type_traits>

namespace pad {

// Same-build local handoff. No handles, hardware IDs, game actions or
// pointers. Edges preserve taps between snapshots and their actual order.
struct SeatPacket {
	struct Change {
		uint8_t axis, control;
		int16_t value;
	};
	uint64_t sequence = 0;
	uint32_t version = 1, seat = 0, generation = 0, number = 0;
	uint32_t focused = 0, keyboard = 0, waiting = 0, resync = 0;
	uint32_t face = 0, buttons = 0, count = 0;
	std::array<int16_t, SDL_CONTROLLER_AXIS_MAX> axes{};
	std::array<Change, 128> changes{};
};
static_assert(std::is_trivially_copyable_v<SeatPacket>);

class Seats {
public:
	explicit Seats(bool enable, bool (*filter)(int) = nullptr) : source_(enable, filter, true) {
		for (auto &p : players_) p.bindings = source_.bindings;
	}

	Gamepad &player(int seat) { return players_.at(seat); }
	const Gamepad &player(int seat) const { return players_.at(seat); }
	int available() const { return source_.available(); }
	int unsupported() const { return source_.unsupported(); }
	bool keyboard(int seat) const { return player(seat).keyboard_; }
	bool focused() const { return source_.focused_; }

	// Voluntary changes require the parent to explicitly enter its local
	// lobby. They do not disconnect a controller, rejoin a server, or put
	// the client in the unexpected-disconnect prompt.
	void cancel_preference() { preferred_ = -1; }
	void set_lobby(bool active) {
		lobby_ = active;
		if (!active) cancel_preference();
	}
	bool vacate(int seat) {
		if (!lobby_ || !focused() || seat < 0 || seat >= 2) return false;
		if (!player(seat).connected() && !keyboard(seat)) return false;
		cancel_preference();
		assign(seat, nullptr);
		// Discard stale Start levels on every available pad. Each must
		// show a release before a new Start can claim this vacancy.
		source_.clear_edges();
		return true;
	}

	// An explicit choice can return a keyboard seat to a pad. Never evict
	// a seated pad. Without a preference, a dropped seat has priority.
	bool prefer(int seat) {
		if (!focused() || seat < 0 || seat >= 2 || player(seat).connected()) return false;
		preferred_ = seat;
		return true;
	}

	// Call only for a fresh Enter or explicit lobby selection. The caller
	// keeps keyboard and mouse together and consumes that Enter until up.
	bool use_keyboard(int seat) {
		if (!focused() || seat < 0 || seat >= 2 || keyboard(0) || keyboard(1) || player(seat).connected()) return false;
		assign(seat, nullptr);
		player(seat).keyboard_ = true;
		return true;
	}

	bool pair_with_keyboard(int seat) {
		if (available() != 1 || player(0).connected() || player(1).connected() ||
		    player(0).waiting() || player(1).waiting() || !use_keyboard(seat)) return false;
		assign(1 - seat, &source_.pads_.front());
		return true;
	}

	void event(const SDL_Event &e) {
		if (!source_.initialized_) return;
		if (e.type == SDL_WINDOWEVENT) {
			if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST || e.window.event == SDL_WINDOWEVENT_MINIMIZED) focus(false);
			if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) focus(true);
			return;
		}
		if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED ||
		    e.type == SDL_JOYDEVICEADDED || e.type == SDL_JOYDEVICEREMOVED || e.type == SDL_CONTROLLERDEVICEREMAPPED) {
			refresh();
			if (e.type == SDL_CONTROLLERDEVICEREMAPPED) {
				int i = owner(e.cdevice.which);
				if (i >= 0) invalidate(i);
				for (auto &pad : source_.pads_) if (pad.id == e.cdevice.which) pad.start_up = false;
			}
			return;
		}
		if (!focused()) return;
		if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
			auto &b = e.cbutton;
			if (b.button >= SDL_CONTROLLER_BUTTON_MAX) return;
			bool down = e.type == SDL_CONTROLLERBUTTONDOWN;
			int i = owner(b.which);
			if (b.button == SDL_CONTROLLER_BUTTON_START)
				for (auto &pad : source_.pads_) if (pad.id == b.which) start(pad, down);
			if (i < 0) return; // a claim is never a gameplay event
			player(i).button(b.button, down);
			record(i, {0, b.button, int16_t(down)});
		} else if (e.type == SDL_CONTROLLERAXISMOTION) {
			auto &a = e.caxis;
			int i = owner(a.which);
			if (i < 0 || a.axis >= SDL_CONTROLLER_AXIS_MAX) return;
			player(i).axis(a.axis, a.value);
			record(i, {1, a.axis, a.value});
		}
	}

	void focus(bool active) {
		if (active == focused()) return;
		source_.focused_ = active;
		source_.clear_edges();
		cancel_preference();
		for (int i : {0, 1}) {
			player(i).focused_ = active;
			invalidate(i);
		}
	}

	void poll() {
		if (!source_.initialized_) return;
		bool scan = SDL_GetTicks() - source_.last_scan_ >= 1000;
		for (auto &d : source_.pads_) if (!SDL_GameControllerGetAttached(d.handle)) scan = true;
		if (scan) refresh();
		if (!focused()) return;
		for (auto &d : source_.pads_) start(d, SDL_GameControllerGetButton(d.handle, SDL_CONTROLLER_BUTTON_START));
	}

	// Call once per delivery interval for each seat, even on disconnect.
	SeatPacket take(int seat) {
		auto &p = player(seat);
		auto &q = pending_[seat];
		SeatPacket packet = q;
		q = {};
		packet.sequence = ++sequence_[seat];
		packet.seat = seat;
		packet.generation = p.owner_epoch();
		packet.focused = focused();
		packet.waiting = p.waiting();
		packet.keyboard = keyboard(seat);
		packet.number = p.number();
		if (p.connected() && focused()) {
			auto f = p.raw();
			packet.buttons = f.held & ((1u << SDL_CONTROLLER_BUTTON_MAX) - 1u);
			for (int j = 0; j < SDL_CONTROLLER_AXIS_MAX; ++j) packet.axes[j] = int16_t(f.raw[j]);
			auto face = p.top_button();
			packet.face = face == "Triangle" ? 1 : face == "Top button" ? 2 : 0;
		}
		return packet;
	}

private:
	using Device = Gamepad::Device;
	Gamepad source_;
	std::array<Gamepad, 2> players_{{Gamepad(false), Gamepad(false)}};
	SeatPacket pending_[2];
	uint64_t sequence_[2]{};
	int preferred_ = -1;
	bool lobby_ = false;

	int owner(SDL_JoystickID id) const {
		if (id >= 0) for (int i : {0, 1}) if (player(i).instance_ == id) return i;
		return -1;
	}

	void invalidate(int i) {
		player(i).reset();
		pending_[i] = {};
		pending_[i].resync = 1;
	}

	void assign(int i, const Device *d) {
		player(i).choose(d);
		invalidate(i);
		if (preferred_ == i) preferred_ = -1;
	}

	void refresh() {
		// Only the inventory owns handles. Check membership by instance
		// without dereferencing an old handle after the scan.
		source_.scan();
		for (int i : {0, 1}) {
			auto &p = player(i);
			bool found = false;
			for (const auto &d : source_.pads_) if (p.instance_ == d.id) found = true;
			if (p.connected() && !found) {
				assign(i, nullptr);
				p.waiting_ = true;
			}
		}
	}

	void start(Device &d, bool down) {
		bool fresh = d.start_up && down;
		d.start_up = !down;
		if (!fresh || owner(d.id) >= 0) return;
		if (preferred_ >= 0) { assign(preferred_, &d); return; }
		for (int i : {0, 1}) if (player(i).waiting()) { assign(i, &d); return; }
		for (int i : {0, 1}) if (!player(i).connected() && !keyboard(i)) { assign(i, &d); return; }
	}

	void record(int i, SeatPacket::Change change) {
		auto &q = pending_[i];
		if (!sequence_[i] || q.resync) return;
		if (q.count == q.changes.size()) {
			// Never replay a partial chord after a long stall.
			q = {};
			q.resync = 1;
			return;
		}
		q.changes[q.count++] = change;
	}
};

// One per isolated local client. The receiver never opens SDL devices.
// It owns the same menu, remaps, hysteresis and neutral gate as normal play.
class SeatClient {
public:
	explicit SeatClient(unsigned seat) : seat_(seat) {}
	// Only call in a child with its own launch environment. The first
	// accepted packet identifies the owner eligible for saved calibration.
	void enable_startup_config() {
		if (!last_) startup_config_ = true;
	}
	Gamepad &player() { return player_; }
	bool keyboard() const { return player_.focused_ && player_.keyboard_; }
	void lost() {
		player_.choose(nullptr);
		player_.focused_ = false;
		player_.waiting_ = true;
		snapshot_ = {};
		lost_ = true;
	}

	bool receive(const SeatPacket &p, bool history = false) {
		if (seat_ >= 2 || p.seat != seat_ || p.sequence <= last_) return false;
		if (p.version != 1 || p.count > p.changes.size() || (p.keyboard && p.number) ||
		    (p.waiting && (p.keyboard || p.number)) || p.number > INT32_MAX) {
			lost();
			return false;
		}
		const bool changed = lost_ || generation_ != p.generation || unsigned(player_.number_) != p.number;
		const bool reset = changed || p.resync || p.sequence != last_ + 1 || player_.focused_ != bool(p.focused);
		last_ = p.sequence;
		generation_ = p.generation;
		lost_ = false;
		if (changed) player_.choose(nullptr);
		else if (reset) player_.reset();
		player_.focused_ = p.focused;
		player_.waiting_ = p.waiting;
		player_.keyboard_ = p.keyboard;
		player_.number_ = int(p.number);
		player_.stream_face_ = uint8_t(p.face);
		player_.stream_ = p.number ? &snapshot_ : nullptr;
		snapshot_ = {};
		if (startup_config_) {
			startup_config_ = false;
			const bool layout_override = player_.load_launch_bindings();
			player_.load_launch_profile(layout_override);
		}
		if (!p.focused || !p.number) return true;
		snapshot_.held = p.buttons & ((1u << SDL_CONTROLLER_BUTTON_MAX) - 1u);
		for (int j = 0; j < SDL_CONTROLLER_AXIS_MAX; ++j) snapshot_.raw[j] = p.axes[j];
		if (reset) return true;
		for (uint32_t j = 0; j < p.count; ++j) {
			auto change = p.changes[j];
			if (change.axis && change.control < SDL_CONTROLLER_AXIS_MAX) player_.axis(change.control, change.value);
			else if (!change.axis && change.control < SDL_CONTROLLER_BUTTON_MAX) player_.button(change.control, change.value != 0);
			else { lost(); return false; }
		}
		// Older events still update held buttons, trigger thresholds and
		// releases. Only recent taps may fire in this frame.
		if (history) {
			player_.pressed_ = player_.chord_ = player_.direction_ = 0;
			player_.exit_fight_ = false;
		}
		return true;
	}

private:
	const unsigned seat_;
	Gamepad player_{false};
	Frame snapshot_;
	uint64_t last_ = 0;
	uint32_t generation_ = 0;
	bool lost_ = true, startup_config_ = false;
};

} // namespace pad
