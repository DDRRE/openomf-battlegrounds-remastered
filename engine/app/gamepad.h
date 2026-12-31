// SDL2 controller input for interactive clients only. No dependency on the renderer.
#pragma once

#include <SDL.h>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace game { struct Input; }

namespace pad {

// A sample belongs to one accepted application frame. Presses include taps that
// ended while the event pump was waiting for that frame.
struct Frame {
	bool ready = false;
	bool can_edit = false, dpad = false;
	bool exit_fight = false;
	std::array<int, SDL_CONTROLLER_AXIS_MAX> raw{};
	int x = 0, y = 0;             // directions, positive right/down
	float rx = 0, ry = 0;         // right stick after its dead zone
	uint32_t held = 0, pressed = 0, combat = 0;

	bool down(int button) const { return held & (1u << button); }
	bool hit(int button) const { return pressed & (1u << button); }
	bool trigger(bool right) const;
	std::string active_buttons() const;
};

// Percent of normalized SDL travel. Entry must exceed release to avoid
// repeatedly pressing and releasing an action near its threshold.
class Calibration {
public:
	enum Option { StickEnter, StickRelease, TriggerEnter, TriggerRelease, CursorDead, Count };
	int percent(int row) const { return values_[row]; }
	void adjust(int row, int delta);
	static bool parse(std::string_view values, Calibration &result);

private:
	std::array<int, Count> values_{48, 32, 45, 25, 24};
};

class Bindings {
public:
	static constexpr int count = 10;
	Bindings();
	static Bindings split();
	static Bindings pairs();
	bool configure(std::string_view layout);
	std::string layout() const;
	const char *button_name(int row) const;
	const char *action_name(int row) const;
	bool bound(int button) const;
	std::string buttons_for(bool game::Input::*action, bool game::Input::*also = nullptr) const;
	void cycle(int row, int step);
	void map(const Frame &frame, game::Input &keys) const;
	Calibration calibration;

private:
	friend class Gamepad;
	std::array<int, count> actions_{};
};

class Gamepad {
public:
	// A filter lets automated tests open only their virtual devices.
	explicit Gamepad(bool enable, bool (*filter)(int) = nullptr);
	Gamepad(const Gamepad &) = delete;
	Gamepad &operator=(const Gamepad &) = delete;
	~Gamepad() { stop(); }
	void stop();
	void event(const SDL_Event &e);
	void poll(); // also call while a disconnected match is suspended
	Frame sample(bool accept = true, const Bindings *preview = nullptr, bool allow_setup = false);
	void merge(const Frame &frame, game::Input &keys) const;
	bool configure(std::string_view bindings);  // overrides from defaults, all or nothing
	void apply(const Bindings &draft, bool device_calibration);
	bool device_calibration() const { return device_calibration_; }
	const std::string &profile_notice() const { return profile_notice_; }
	bool connected() const { return device_ || stream_; }
	bool waiting() const { return waiting_; }
	void use_keyboard();
	int available() const { return initialized_ ? int(pads_.size()) : int(connected()); }
	int unsupported() const { return unsupported_; }
	int number() const { return number_; } // session connection, zero for no owner
	uint32_t owner_epoch() const { return owner_epoch_; }
	bool ready() const { return armed_; }
	// Diagnostic snapshot, never armed and never consumes press events.
	Frame raw() const;
	std::string blocker() const;
	std::string name() const;
	std::string top_button() const;
	bool releasing() const { return connected() && !armed_; }
	void lock_editor(bool editing) { editing_ = editing; }
	Bindings bindings;

private:
	friend class Seats;
	friend class SeatClient;
	Gamepad(bool enable, bool (*filter)(int), bool inventory);
	bool load_launch_bindings();
	void load_launch_profile(bool layout_override);
	struct Device {
		SDL_GameController *handle;
		SDL_JoystickID id;
		int number;
		bool start_up = false, north_up = false;
	};
	void scan();
	void choose(const Device *owner);
	void claim_button(Device &pad, int button, bool down);
	void clear_edges();
	void reset();
	void button(int id, bool down);
	void axis(int id, int value);

	bool (*filter_)(int);
	bool inventory_ = false;
	bool device_calibration_ = false;
	std::string profile_notice_;
	const Frame *stream_ = nullptr; // optional read-only local client snapshot
	uint8_t stream_face_ = 0;
	bool initialized_ = false, focused_ = true, armed_ = false, editor_armed_ = false;
	std::vector<Device> pads_;
	int unsupported_ = 0, next_number_ = 1, number_ = 0;
	uint32_t last_scan_ = 0, owner_epoch_ = 0;
	bool waiting_ = false, keyboard_ = false, editing_ = false, claimed_ = false;
	SDL_JoystickID pending_north_ = -1;
	SDL_GameController *device_ = nullptr;
	SDL_JoystickID instance_ = -1;
	uint32_t held_ = 0, pressed_ = 0, chord_ = 0, direction_ = 0;
	bool exit_fight_ = false;
	std::array<int, SDL_CONTROLLER_AXIS_MAX> axes_{};
	bool stick_active_ = false;
	Bindings sampling_;
};

}  // namespace pad
