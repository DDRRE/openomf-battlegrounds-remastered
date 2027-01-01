// Virtual controllers only. No video, audio or physical controller opens.
// Pass a Data directory to check additional authored move sequences.
#include "gamepad.h"
#include "pad_menu.h"
#include "pad_seats.h"
#include "pad_trial.h"
#include "pad_turn_glance.h"
#include "game/runtime.h"

#include <cstdio>
#include <filesystem>
#include <limits>
#include <stdexcept>

#if SDL_VERSION_ATLEAST(2, 0, 14)
namespace {

using namespace game::ui;
int failures = 0;

void check(bool ok, const char *name) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", name);
	if (!ok) ++failures;
}

bool only_virtual(int index) { return SDL_JoystickIsVirtual(index) == SDL_TRUE; }

struct Device {
	SDL_Joystick *stick = nullptr;
	SDL_JoystickID id = -1;

	Device() {
		int i = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
		if (i < 0 || !only_virtual(i) || !(stick = SDL_JoystickOpen(i))) throw std::runtime_error(SDL_GetError());
		id = SDL_JoystickInstanceID(stick);
		axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
		axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
	}

	void detach() {
		if (!stick) return;
		SDL_JoystickClose(stick);
		stick = nullptr;
		for (int i = 0; i < SDL_NumJoysticks(); ++i)
			if (only_virtual(i) && SDL_JoystickGetDeviceInstanceID(i) == id) {
				check(SDL_JoystickDetachVirtual(i) == 0, "detach virtual device");
				break;
			}
	}
	~Device() { detach(); }

	void button(int b, bool held) {
		if (SDL_JoystickSetVirtualButton(stick, b, held) != 0) throw std::runtime_error(SDL_GetError());
	}
	void axis(int a, int value) {
		if (SDL_JoystickSetVirtualAxis(stick, a, Sint16(value)) != 0) throw std::runtime_error(SDL_GetError());
	}
};

constexpr int a = SDL_CONTROLLER_BUTTON_A, b = SDL_CONTROLLER_BUTTON_B, x = SDL_CONTROLLER_BUTTON_X, y = SDL_CONTROLLER_BUTTON_Y;
constexpr int up = SDL_CONTROLLER_BUTTON_DPAD_UP, down = SDL_CONTROLLER_BUTTON_DPAD_DOWN;
constexpr int lx = SDL_CONTROLLER_AXIS_LEFTX, ly = SDL_CONTROLLER_AXIS_LEFTY;
constexpr int lt = SDL_CONTROLLER_AXIS_TRIGGERLEFT, rt = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;

void pump(pad::Gamepad &pad) {
	SDL_Event event;
	while (SDL_PollEvent(&event)) pad.event(event);
}

void focus(pad::Gamepad &pad, bool gain) {
	SDL_Event e{};
	e.type = SDL_WINDOWEVENT;
	e.window.event = gain ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST;
	pad.event(e);
}

void combat(pad::Gamepad &pad, Device &dev) {
	auto frame = [&] { pump(pad); return pad.sample(); };
	auto tick = [&](game::Input keys = {}) { pad.merge(frame(), keys); return keys; };
	check(!frame().ready && frame().ready, "hotplug requires a neutral sample");
	constexpr int axes[][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, 0}};
	bool directions = true;
	for (auto &pair : axes) {
		dev.axis(lx, pair[0] * 25000);
		dev.axis(ly, pair[1] * 25000);
		auto sample = frame();
		directions &= sample.x == pair[0] && sample.y == pair[1];
	}
	check(directions, "all eight stick directions and neutral");
	dev.axis(lx, -30000);
	bool left = tick().left;
	dev.axis(lx, 30000);
	auto opposite = tick();
	check(left && opposite.right && !opposite.left, "opposite transition does not keep stale direction");
	dev.axis(lx, 0);
	dev.axis(lt, -12000);
	check(!tick().left_punch, "partial trigger does not fire");
	dev.axis(lt, -32768);
	dev.button(x, true);
	pump(pad);
	dev.button(x, false);
	check(tick().left_punch && !tick().left_punch, "between-frame tap delivered exactly once");
	for (int key : {x, y}) {
		dev.button(key, true);
		pump(pad);
		dev.button(key, false);
		pump(pad);
	}
	auto sequence = tick();
	check(!sequence.left_punch && sequence.right_punch, "separate quick taps never synthesize a throw");
	dev.button(x, true);
	dev.button(y, true);
	pump(pad);
	dev.button(x, false);
	dev.button(y, false);
	sequence = tick();
	check(sequence.left_punch && sequence.right_punch, "overlapping quick taps retain the actual chord");
	dev.button(y, true);
	tick();
	dev.button(x, true);
	pump(pad);
	dev.button(y, false);
	auto swap = tick();
	check(swap.left_punch && !swap.right_punch, "switching punches releases the prior held limb");
	dev.button(y, true);
	pump(pad);
	dev.button(x, false);
	swap = tick();
	check(swap.right_punch && !swap.left_punch, "reverse switch releases the prior limb too");
	dev.button(y, false);
	tick();
	auto tap = [&](int button) {
		dev.button(button, true);
		pump(pad);
		dev.button(button, false);
		pump(pad);
	};
	tap(x);
	tap(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
	check(tick().left_punch, "unbound click does not swallow a quick attack");
	tap(up);
	tap(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
	auto turn = tick();
	check(turn.right && !turn.up, "sequential taps cannot create a false diagonal");
	tap(SDL_CONTROLLER_BUTTON_START);
	dev.button(SDL_CONTROLLER_BUTTON_BACK, true);
	check(!frame().exit_fight, "Start released before Back cannot quit a fight");
	tap(SDL_CONTROLLER_BUTTON_START);
	dev.button(SDL_CONTROLLER_BUTTON_BACK, false);
	check(frame().exit_fight && !frame().exit_fight, "Back plus Start requires actual overlap and fires once");
	dev.button(a, true);
	dev.button(b, true);
	dev.button(y, true);
	check(frame().hit(a), "kick edge");
	auto f = frame();
	game::Input input;
	pad.merge(f, input);
	check(!f.hit(a) && input.left_kick && input.right_kick && input.right_punch, "chord continues without another edge");
	dev.button(a, false);
	dev.button(b, false);
	dev.button(y, false);
	dev.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true);
	dev.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, true);
	input = tick();
	check(input.duck_evade() && input.jump, "shoulder actions");
	dev.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false);
	dev.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, false);
	dev.axis(lx, 9000);
	check(!tick().right, "ignore stick drift");
	dev.axis(lx, 30000);
	dev.axis(ly, -20000);
	input = tick();
	check(input.right && input.up, "eight-way diagonal");
	dev.axis(ly, 0);
	dev.axis(lx, 12500);
	check(tick().right, "stick release hysteresis");
	dev.axis(lx, 9000);
	check(!tick().right, "release to neutral");
	dev.axis(lx, 32000);
	dev.button(up, true);
	dev.axis(lt, 32767);
	dev.axis(rt, 32767);
	input = tick();
	check(input.up && !input.right && input.left_punch && input.right_punch, "D-pad priority and two-trigger grab");
	dev.axis(lt, -10000);
	dev.axis(rt, -32768);
	input = tick();
	check(input.left_punch && !input.right_punch, "trigger hysteresis");
	dev.axis(lt, -32768);
	dev.button(down, true);
	input = tick();
	check(!input.up && !input.down && !input.right && !input.left_punch, "opposite D-pad inputs cancel");
	dev.button(up, false);
	dev.button(down, false);
	game::Input keys;
	keys.left = keys.up = keys.down = keys.jump = true;
	input = tick(keys);
	check(input.left && !input.right && input.up && input.down && input.jump, "keyboard state preserved");
	dev.axis(lx, 0);
	check(pad.configure("x=jump,rt=none,ls=duck") && !pad.configure("x=lk,rt=bogus"), "invalid remap rejected atomically");
	dev.button(x, true);
	dev.axis(rt, 32767);
	dev.button(SDL_CONTROLLER_BUTTON_LEFTSTICK, true);
	input = tick();
	check(input.jump && input.duck && !input.left_punch && !input.right_punch && !input.left_kick, "remap and unbind");
	dev.axis(rt, -32768);
	dev.button(SDL_CONTROLLER_BUTTON_LEFTSTICK, false);
	pad.configure("");
	focus(pad, false);
	check(!frame().ready, "focus loss flushes controls");
	focus(pad, true);
	check(!frame().ready, "held through focus gain stays suppressed");
	dev.button(x, false);
	tick();
	dev.button(x, true);
	check(tick().left_punch, "neutral then new press after focus gain");
	SDL_Event e{};
	e.type = SDL_CONTROLLERDEVICEREMAPPED;
	e.cdevice.which = dev.id;
	pad.event(e);
	check(!frame().ready, "SDL remap suppresses held input");
	dev.button(x, false);
	tick();
}

void continuous_preview(pad::Gamepad &pad, Device &dev) {
	auto sample = [&](int x, int y) {
		dev.axis(lx, x);
		dev.axis(ly, y);
		pump(pad);
		auto f = pad.sample();
		return std::pair{f, pad::StickPreview::read(f, pad.bindings.calibration)};
	};
	auto [rest, tiny] = sample(3000, 1500);
	check(tiny.turn == 0 && tiny.advance == 0 && !rest.x && !rest.y, "continuous preview removes small drift");
	auto [idle, small] = sample(13107, 0);
	check(small.turn > 0.11f && small.turn < 0.12f && !idle.x, "preview resolves motion before the digital step");
	auto [right, large] = sample(24576, 0);
	auto [left, reverse] = sample(-24576, 0);
	check(right.x == 1 && left.x == -1 && large.turn > small.turn && large.turn == -reverse.turn,
	      "signed preview preserves the original opposite digital commands");
	auto [upper, forward] = sample(32767, -32768);
	auto [lower, back] = sample(-32768, 32767);
	check(upper.x == 1 && upper.y == -1 && lower.x == -1 && lower.y == 1 &&
	      forward.turn > 0 && forward.advance > 0 && back.turn < 0 && back.advance < 0 &&
	      std::abs(std::hypot(forward.turn, forward.advance) - 1) < 0.00001f, "diagonal preview clamps length and preserves both signs");
	dev.button(up, true);
	auto [direction, held] = sample(0, 24576);
	check(direction.y == -1 && direction.dpad && held.advance < 0, "D-pad wins while the preview still reports the physical stick");
	dev.button(up, false);
	auto [stop, centre] = sample(0, 0);
	check(!stop.x && !stop.y && !centre.turn && !centre.advance, "neutral clears the preview and digital command");
}

void right_stick_moves(pad::Gamepad &pad, Device &dev) {
	constexpr int rx = SDL_CONTROLLER_AXIS_RIGHTX, ry = SDL_CONTROLLER_AXIS_RIGHTY;
	struct Bot { uint32_t handle = 19; bool spawned = true, user_controlled = true, autoplayed = false; } me, rival;
	struct Fighter { Bot *actor; } a{&me}, b{&rival};
	rival.user_controlled = false;
	std::array<Fighter *, 2> fighters{&b, &a}; // second seat, no slot assumptions
	pad::StickMoves moves;
	pad.configure("pairs");
	auto sample = [&](int h, int v, game::Input desktop = {}, bool active = true, uint32_t ms = 20) {
		dev.axis(rx, h);
		dev.axis(ry, v);
		pump(pad);
		auto f = pad.sample();
		game::Input input = desktop;
		pad.merge(f, input);
		moves.apply(active, fighters, f, pad, ms, desktop, input);
		return input;
	};
	auto quiet = [](const game::Input &i) { return !i.jump && !i.duck_evade(); };
	check(quiet(sample(-32000, 0)), "held RS on entry does nothing");
	sample(0, 0);
	check(quiet(sample(16000, 0)) && quiet(sample(19660, 0)), "small push does nothing");
	auto r = sample(19661, 0);
	check(r.right && r.evade && !r.left && !r.up && !r.down && !r.jump && !r.duck, "right evade crosses entry");
	check(sample(14000, 0).evade && quiet(sample(11000, 0)) && quiet(sample(15000, 0)), "hysteresis prevents chatter");
	for (int sign : {-1, 1}) {
		sample(0, 0);
		check(quiet(sample(28000, sign*28000)) && quiet(sample(-28000, sign*28000)),
		      "initial diagonals do not choose an action");
	}
	dev.axis(lx, 26000);
	dev.axis(ly, -27000);
	dev.axis(lt, 32767);
	auto l = sample(-32000, 0);
	check(l.left && l.evade && !l.right && !l.up && !l.down && l.left_punch && l.right_punch,
	      "left evade overrides opposite LS diagonal without dropping paired punches");
	auto rev = sample(32000, 0);
	check(rev.evade && rev.right && !rev.left, "direct horizontal reversal");
	check(sample(27000, -27000).right && quiet(sample(0, -32000)) && quiet(sample(0, -32000)),
	      "roll across a diagonal cannot jump");
	auto rest = sample(0, 0);
	check(quiet(rest) && rest.right && rest.up, "release restores LS immediately");
	dev.axis(lt, -32768);
	dev.axis(rt, 32767);
	auto down = sample(0, 32767);
	check(down.duck && !down.evade && !down.up && !down.down && !down.left && !down.right &&
	      down.left_kick && down.right_kick, "down crouches while LS turns and RT kicks");
	check(sample(0, 32767).duck && quiet(sample(0, -32768)), "crouch holds without a reverse jump");
	for (int side : {-1, 1}) {
		sample(0, 0);
		dev.axis(lx, side * 27000);
		dev.axis(ly, 0);
		check(sample(0, 32000).duck, "crouch while holding a turn");
		auto released = sample(0, 0);
		auto resumed = sample(0, 0);
		check(quiet(released) && !released.left && !released.right && released.left_kick && released.right_kick &&
		      resumed.left == (side < 0) && resumed.right == (side > 0), "release crouch before restoring LS turning");
		sample(side * -30000, 0);
		released = sample(0, 0);
		resumed = sample(0, 0);
		check(!released.left && !released.right && resumed.left == (side < 0) &&
		      resumed.right == (side > 0), "short evade cannot flip on release");
	}
	dev.axis(ly, -27000);
	sample(0, 0);
	dev.axis(rt, -32768);
	int jumps = 0;
	for (int i=0; i<150; ++i) {
		auto j = sample(0, -32768);
		jumps += j.jump;
		check(j.right && j.up && !j.duck_evade() && j.jump == (i<5), "jump preserves movement and expires");
	}
	check(jumps == 5 && quiet(sample(0, 0)) && sample(0, -32000).jump && quiet(sample(0, 0)),
	      "one upward push, no repeated jump and no tail after release");
	dev.axis(lx, 0);
	dev.axis(ly, 0);
	dev.button(up, true);
	auto manual = sample(-32000, 0);
	dev.button(up, false);
	check(manual.up && !manual.left && quiet(manual) && quiet(sample(-32000, 0)),
	      "D-pad takes priority without a deferred evade");
	sample(0, 0);
	game::Input keys;
	keys.right = keys.left = true;
	auto desktop = sample(0, 30000, keys);
	check(desktop.right && desktop.left && quiet(desktop) && quiet(sample(0, 30000)), "keyboard direction ownership");
	sample(0, 0);
	dev.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, true);
	auto jump = sample(28000, 0);
	dev.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, false);
	check(jump.jump && !jump.evade && !jump.right && quiet(sample(28000, 0)), "physical jump takes precedence");
	sample(0, 0);
	check(sample(0, 31000).duck && quiet(sample(0, 31000, {}, false)) && quiet(sample(0, 31000)),
	      "mode or menu transition releases and requires centre");
	sample(0, 0);
	me.handle++;
	check(quiet(sample(-32000, 0)), "new fighter must not inherit a move");
	for (bool *block : {&me.autoplayed, &rival.user_controlled}) {
		sample(0, 0);
		*block = true;
		check(quiet(sample(30000, 0)), "no autoplay or ambiguous actor actions");
		*block = false;
		check(quiet(sample(30000, 0)), "rearm after ownership change");
	}
	sample(0, 0);
	me.spawned = false;
	check(quiet(sample(0, -32000)), "no actions while unspawned");
	me.spawned = true;
	sample(0, 0);
	check(sample(-32768, 0).left, "evade before focus loss");
	focus(pad, false);
	check(quiet(sample(-32768, 0)), "lost focus clears sides");
	focus(pad, true);
	check(quiet(sample(0, -32768)) && quiet(sample(-32768, 0)), "held RS after focus does nothing");
	sample(0, 0); sample(0, 0);
	pad.bindings.calibration.adjust(pad::Calibration::CursorDead, 50);
	check(quiet(sample(21000, 0)) && sample(24000, 0).evade && quiet(sample(19000, 0)),
	      "calibrated right-stick dead zone raises engagement and release");
	sample(0, 0);
	pad.configure("");
}

void glance_math() {
	using Glance = pad::Glance;
	using Mode = Glance::Mode;
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	const pad::Look right{true, 1}, left{true, -1}, center{true, 0};
	Glance g;
	check(g.update(right, 20, 86.6f) == 0 && Glance::parse(nullptr) == Mode::Off && Glance::parse("off") == Mode::Off &&
	      Glance::parse("unexpected") == Mode::Off, "glance is opt-in and unknown values are off");
	check(Glance::parse("25") == Mode::Fixed25 && Glance::parse("cap") == Mode::Capped &&
	      Glance::parse("55") == Mode::Wide55 && Glance::parse("hold") == Mode::Persistent, "glance mode parser");
	check(Glance::parse("18") == Mode::Fixed18 && Glance::parse("18x") == Mode::Off, "narrow glance requires exact mode 18");
	check(Glance::parse("flick") == Mode::Flick && Glance::parse("flickx") == Mode::Off,
	      "regular flick requires exact launcher choice");
	g.configure(Mode::Flick, 200);
	check(!g.update(right, -1, 70.5f) && near(g.update(right, INT64_MAX, 70.5f), 8.75f),
	      "flick discards negative time and caps hitches");
	check(!g.update(right, 20, 180) && !g.update(left, 20, 70.5f) && !g.update(center, 20, 70.5f) &&
	      near(g.update(left, 20, 70.5f), -3.5f), "invalid projection cancels the flick and requires neutral");
	g.configure(Mode::Fixed18, 200);
	check(g.update(right, 20, 70.5f) == 18 && g.update(left, 20, 86.6f) == -18 &&
	      g.update(center, 100, 86.6f) == -9 && g.update(center, 100, 86.6f) == 0,
	      "narrow glance stays at 18 degrees in both views and halves in 100 ms");
	g.configure(Mode::Fixed25);
	check(g.update(right, 20, 70.5f) == 25 && g.update(left, 20, 70.5f) == -25 &&
	      g.update(center, 20, 70.5f) == 0, "fixed glance signs and immediate return");
	g.configure(Mode::Capped, 200);
	check(near(g.update(left, 20, 70.5f), -25.25f) && near(g.update(right, 20, 86.6f), 33.3f) &&
	      near(g.update(right, 20, 102.1f), 41.05f), "capped glance at three horizontal fields of view");
	check(g.update(center, 10, 70.5f) <= 25.25f && g.update(left, 20, 15.f) == 0, "cap survives viewport shrink and narrow lenses");
	bool bounded = true;
	for (int i = 1; i < 180; ++i) {
		float limit = std::max(0.f, i * 0.5f - 10.f);
		bounded &= std::abs(g.update({true, 2}, 20, float(i))) <= limit;
		bounded &= std::abs(g.update({true, -2}, 20, float(i))) <= limit;
	}
	check(bounded, "cap bounded over all integer fields from 1 through 179 degrees");
	float nan = std::numeric_limits<float>::quiet_NaN();
	check(g.update(right, 20, nan) == 0 && g.update(right, 20, -1) == 0 && g.update(right, 20, 180) == 0 &&
	      g.update({true, nan}, 20, 86.6f) == 0 && g.update(right, 20, 86.6f) == 0, "invalid view or stick cannot leak stale yaw");
	g.configure(Mode::Wide55, 200);
	bool timed = true;
	for (int hz : {30, 60, 120}) {
		timed &= g.update(right, 20, 86.6f) == 55;
		timed &= g.update(center, -1, 86.6f) == 55 && g.update(center, 0, 86.6f) == 55;
		for (int frame = 1; frame <= hz / 5; ++frame) {
			int dt = 1000 * frame / hz - 1000 * (frame - 1) / hz;
			float value = g.update(center, dt, 86.6f);
			if (frame == hz / 10) timed &= near(value, 27.5f);
			if (frame == hz / 5) timed &= value == 0;
		}
	}
	check(timed, "200 ms spring agrees at 30, 60, 120 Hz and ignores negative or zero elapsed time");
	g.update(left, 20, 86.6f);
	check(g.update(center, INT64_MAX, 86.6f) == 0, "large hitch finishes the return without wraparound");
	g.configure(Mode::Persistent);
	check(near(g.update(right, 800, 86.6f), 12) && near(g.update(center, 500, 86.6f), 12) &&
	      near(g.update(left, -500, 86.6f), 12), "persistent look retains offset and bounds hitch movement");
	g.reset();
	check(g.update(right, 20, 86.6f) == 0 && g.update(center, 20, 86.6f) == 0 && near(g.update(right, 20, 86.6f), 2.4f),
	      "manual recenter waits for neutral before accepting a new pan");
	check(g.update({}, 20, 86.6f) == 0 && g.update(left, 20, 86.6f) == 0, "inactive view immediately clears held yaw");
	check(g.update({true, 0, 1}, 20, 86.6f) == 0 && g.update(right, 20, 86.6f) == 0 &&
	      g.update({true, 0, -1}, 20, 86.6f) == 0 && g.update(left, 20, 86.6f) == 0 &&
	      g.update(center, 20, 86.6f) == 0 && near(g.update(right, 20, 86.6f), 2.4f),
	      "vertical holds cannot rearm yaw after a view cut, legacy two-field Look still works");
	check(g.update({true, 0, nan}, 20, 86.6f) == 0 && g.update(left, 20, 86.6f) == 0,
	      "invalid vertical sample clears the view and requires a new center");
}

void turn_glance() {
	auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	for (int s : {-1, 1}) {
		pad::TurnGlance view;
		auto tick = [&](float x, float heading, int turn, int ms = 20, float y = 0.f) {
			return view.update({true, x * s, y}, ms, 70.5f, heading * s, turn * s) * s;
		};
		check(tick(1, 0, 1) == 0 && tick(0, 0, 0, 20, 1) == 0 &&
		      tick(1, 0, 1) == 0 && tick(0, 0, 0) == 0, "new view waits for radial neutral");
		check(tick(1, 170, 1) == 18 && tick(1, 170, 1) == 18 && tick(1, 175, 1) == 13 &&
		      tick(1, -179, 1) == 7, "turn uses real heading, including the signed wrap");
		check(tick(1, -175, 0) == 7 && tick(1, -168, 0) == 7 && tick(1, -160, 1) == 7,
		      "a scripted turn, released command or new press does not use the look");
		check(tick(1, -155, -1) == 7 && tick(1, -160, -1) == 7 &&
		      tick(1, -161, 1) == 7 && tick(1, -164, 1) == 7, "opposite steering and wrong-way motion preserve offset");
		check(tick(1, -140, 1) == 0 && tick(1, -136, 1) == 0 &&
		      tick(1, -150, -1) == 0, "crossing the heading does not reverse the view or refill it");
		tick(0, -150, 0, 20, 1);
		check(tick(1, -150, 0) == 0 && tick(-1, -160, -1) == -18 && tick(1, -150, 1) == 0,
		      "rolling through vertical or the other side cannot rearm the spent side");
		tick(0, 0, 0);
		check(near(tick(.6f, 0, 1), 10.8f) && near(tick(.6f, 10, 1), .8f) &&
		      tick(1, 10, 1) == 8 && tick(.2f, 10, 0) == 0 && tick(1, 10, 0) == 8,
		      "partial consumption retains extra travel and never steers backward");
		check(near(tick(0, 10, 0, 100), 4) && tick(0, 10, 0, 100) == 0,
		      "200 ms return starts at remaining angle");
		check(tick(1, 0, 1) == 18 && tick(1, 5, 1, 0) == 18 && tick(1, 10, 1, -1) == 18 &&
		      tick(1, 25, 1, 300) == 18 && tick(1, 135, 1) == 18 && tick(1, 138, 1) == 15,
		      "stale samples, long interruptions and discontinuities cannot spend the look");
		view.reset();
		check(tick(1, 0, 0) == 0 && tick(0, 0, 0) == 0 && tick(1, 0, 1) == 18 &&
		      tick(1, std::numeric_limits<float>::quiet_NaN(), 1) == 0 && tick(1, 0, 1) == 0,
		      "camera cut and invalid heading require recentering");
	}
}

void glance_transition(pad::Gamepad &pad, Device &dev) {
	using Mode = pad::Glance::Mode;
	pad::Glance g;
	g.configure(Mode::Fixed25, 200);
	auto sample = [&](int x, int y) {
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, x);
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, y);
		pump(pad);
		return pad::look(pad.sample());
	};
	auto yaw = [&](int x, int y) { return g.update(sample(x, y), 20, 86.6f); };
	auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	const auto saved = pad.bindings.calibration;
	for (int dead : {5, 24, 60}) {
		pad.bindings.calibration.adjust(pad::Calibration::CursorDead, dead - pad.bindings.calibration.percent(pad::Calibration::CursorDead));
		const int edge = dead * 32768 / 100;
		const int middle = (100 + dead) * 32768 / 200;
		const auto small = sample(edge + 1, 0);
		const auto half = sample(middle, 0);
		check(small.ready && small.x > 0 && small.x < 0.00002f && near(half.x, 0.3f) &&
		      near(sample(-middle, 0).x, -half.x) && near(sample(32767, -32768).x, std::sqrt(0.5f)),
		      "right stick starts smoothly and preserves the calibrated curve and diagonal");
		g.reset();
		check(yaw(0, -32768) == 0 && yaw(middle, -middle) == 0 && yaw(0, 32767) == 0 &&
		      yaw(-32768, 0) == 0 && yaw(edge, 0) == 0 && near(yaw(middle, 0), 7.5f),
		      "recenter requires the full stick inside the calibrated circle");
		pad::Glance normal;
		normal.configure(Mode::Flick, 200);
		normal.reset();
		auto flick = [&](int x, int y) { return normal.update(sample(x, y), 20, 70.5f); };
		check(!flick(0, -32768) && !flick(32767, 0) && !flick(edge, 0) && near(flick(middle, 0), 3.5f) &&
		      near(flick(middle, 0), 5.4f), "normal flick uses the calibrated stick with full radial rearm");
		for (int i = 0; i < 14; ++i) flick(0, 0);
		check(!flick(0, 0) && near(flick(-32768, 0), -3.5f) && near(flick(0, 0), -7),
		      "new flick after spring return and one-sample release");
		pad::TurnGlance turn;
		check(turn.update(sample(edge, 0), 20, 70.5f, 0, 0) == 0 &&
		      near(turn.update(sample(middle, 0), 20, 70.5f, 0, 1), 5.4f) &&
		      near(turn.update(sample(middle, 0), 20, 70.5f, 2, 1), 3.4f),
		      "turn experiment follows the accepted, calibrated right stick");
	}
	pad.bindings.calibration = saved;
	sample(0, 0);
	focus(pad, false);
	check(yaw(32767, 0) == 0, "focus loss immediately discards the previous glance");
	focus(pad, true);
	check(yaw(0, -32768) == 0 && yaw(32767, 0) == 0 && yaw(0, 0) == 0 && yaw(0, 0) == 0 &&
	      yaw(32767, 0) > 24.99f, "focus recovery requires release before a new glance");
	sample(0, 0);
	g.configure(Mode::Fixed18, 200);
	for (int sign : {-1, 1}) {
		bool smooth = true;
		float prior = 0;
		for (int k = 0; k <= 100; ++k) {
			float value = sign * yaw(sign * (32767 * k / 100), 0);
			smooth &= value >= prior && value - prior < 0.43f;
			prior = value;
		}
		const float full = prior;
		for (int k = 99; k >= 0; --k) {
			float value = sign * yaw(sign * (32767 * k / 100), 0);
			smooth &= value <= prior && prior - value < 0.43f;
			prior = value;
		}
		check(smooth && full > 17.99f && prior == 0, "slow sweep out and back respects the calibrated curve on both sides");
		const float peak = sign * yaw(sign * 32767, 0);
		bool spring = true;
		for (int k = 1; k <= 10; ++k) {
			const float t = k * .1f;
			spring &= near(sign * yaw(0, 0), peak * (1 - t * t * (3 - 2 * t)));
		}
		check(spring && yaw(0, 0) == 0, "quick release eases for 200 ms and settles without overshoot");
		yaw(sign * 32767, 0);
		check(sign * yaw(0, 0) > 17 && sign * yaw(-sign * 32767, 0) < -17.99f,
		      "opposite deliberate glance overrides an unfinished spring immediately");
		g.reset();
		yaw(0, 0);
	}
}

// The same lower-right stick deflection is a possible pan and a possible
// right kick. Keep forward held to detect any interference with movement.
void camera_commands(pad::Gamepad &pad, Device &dev) {
	using Lab = pad::Comparison;
	auto step = [&](Lab &lab, bool tilt, bool press) {
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, tilt ? 24000 : 0);
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, tilt ? 24000 : 0);
		dev.button(b, press && lab.layout == Lab::Standard);
		dev.axis(rt, press && (lab.layout == Lab::Split || lab.layout == Lab::RightTrigger) ? 32767 : -32768);
		dev.axis(lt, press && lab.layout == Lab::LeftTrigger ? 32767 : -32768);
		pump(pad);
		auto frame = pad.sample();
		lab.update(frame, pad.bindings, 20);
		return frame;
	};
	dev.button(up, true);
	for (auto layout : {Lab::Standard, Lab::Split, Lab::Stick}) {
		Lab lab;
		lab.layout = layout;
		step(lab, false, false);
		step(lab, true, false);
		bool early = lab.input.right_kick;
		auto f = step(lab, true, true);
		bool concurrent = lab.input.up && lab.input.right_kick && f.rx > 0 && f.ry > 0;
		if (layout == Lab::Stick)
			check(early && concurrent && lab.role == Lab::Strike, "stick-only consumes a candidate camera pan as an immediate right kick");
		else check(!early && concurrent && lab.role == Lab::Look, layout == Lab::Standard ?
		           "Standard B kicks during a held pan and forward" : "Split RT kicks during a held pan and forward");
		step(lab, false, false);
	}
	// Sample all 20 integer offsets of a 20 ms frame. These are synthetic
	// timing offsets, not probabilities of successful human execution.
	for (auto layout : {Lab::RightTrigger, Lab::LeftTrigger}) {
		bool correct = true;
		for (int lead : {0, 5, 10, 15, 20, 40}) {
			int trigger_first = 0, stick_first = 0, confirmations = 0;
			for (int offset = 0; offset < 20; ++offset) {
				for (bool trigger_leads : {true, false}) {
					Lab lab;
					lab.layout = layout;
					step(lab, false, false);
					bool pointing = false, held = false, confirmed = false;
					for (int t = offset; t <= lead + 40; t += 20) {
						auto f = step(lab, !trigger_leads || t >= lead, trigger_leads || t >= lead);
						// Separate direction-first model for this lower-right
						// trial. The same samples could be a stray squeeze.
						bool corner = f.raw[SDL_CONTROLLER_AXIS_RIGHTX] > 20000 && f.raw[SDL_CONTROLLER_AXIS_RIGHTY] > 20000;
						bool trigger = f.trigger(layout == Lab::RightTrigger);
						if (pointing && corner && trigger && !held) confirmed = true;
						pointing = corner;
						held = trigger;
						correct &= lab.input.up && !lab.input.left_kick && !lab.input.left_punch && !lab.input.right_punch;
					}
					if (trigger_leads) correct &= !confirmed;
					else if (confirmed) ++confirmations;
					if (lab.input.right_kick) {
						if (trigger_leads) ++trigger_first;
						else ++stick_first;
					}
					step(lab, false, false);
				}
			}
			printf("right-kick %s lead %d ms, trigger-first %d/20, stick-first %d/20\n", layout == Lab::RightTrigger ? "RT" : "LT", lead, trigger_first, stick_first);
			printf("confirm-model %s lead %d ms, intentional or stray %d/20\n", layout == Lab::RightTrigger ? "RT" : "LT", lead, confirmations);
			correct &= trigger_first == std::min(lead, 20) && stick_first == 0 && confirmations == std::min(lead, 20);
		}
		check(correct, layout == Lab::RightTrigger ? "RT order sweep, forward retained" : "LT order sweep, forward retained");
	}
	for (auto layout : {Lab::Standard, Lab::Split, Lab::Stick}) {
		Lab lab;
		lab.layout = layout;
		const bool bare = layout == Lab::Stick, split = layout == Lab::Split;
		bool correct = true;
		// Alternate a held kick, an immediate replacement and fresh
		// presses while turning. End with both kicks and a release.
		constexpr int kicks[] = {0, 2, 2, 2, 1, 1, 0, 1, 0, 2, 0, 3, 0};
		for (int i = 0; i < int(std::size(kicks)); ++i) {
			int side = i < 6 ? 1 : -1;
			dev.button(SDL_CONTROLLER_BUTTON_DPAD_LEFT, side > 0);
			dev.button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, side < 0);
			dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, side * 24000);
			dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, 24000);
			dev.button(a, !split && !bare && (kicks[i] & 1));
			dev.button(b, !split && !bare && (kicks[i] & 2));
			dev.axis(lt, split && (kicks[i] & 1) ? 32767 : -32768);
			dev.axis(rt, split && (kicks[i] & 2) ? 32767 : -32768);
			pump(pad);
			auto f = pad.sample();
			lab.update(f, pad.bindings, 20);
			auto &in = lab.input;
			correct &= in.up && !in.down && in.left == (side > 0) && in.right == (side < 0);
			if (bare) {
				correct &= lab.role != Lab::Look && !(in.left_kick && in.right_kick);
			} else {
				correct &= lab.role == Lab::Look && f.rx * side > 0 && f.ry > 0;
				correct &= (int(in.left_kick) + 2 * int(in.right_kick)) == kicks[i] &&
				           !in.jump && !in.duck_evade() && !in.left_punch && !in.right_punch;
			}
		}
		check(correct, bare ? "bare stick has no independent pan or two-kick chord" :
		      split ? "Split retains mirrored turn, pan, held kicks, fresh kicks and chord" :
		              "Standard retains mirrored turn, pan, held kicks, fresh kicks and chord");
		dev.button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, false);
		step(lab, false, false);
	}
	dev.button(up, false);
	pump(pad);
	pad.sample();
}

void pairs(pad::Gamepad &pad, Device &dev) {
	using game::Input;
	auto tick = [&](Input in = {}) {
		pump(pad);
		pad.merge(pad.sample(), in);
		return int(in.left_punch) | int(in.right_punch) << 1 | int(in.left_kick) << 2 | int(in.right_kick) << 3;
	};
	check(pad.configure("pairs") && pad.bindings.layout() == "x=lp,y=rp,a=lk,b=rk,lb=evade,rb=jump,lt=pp,rt=kk,ls=none,rs=none",
	      "Pairs keeps all single limbs and shoulders");
	tick();
	bool singles = true;
	for (int key : {x, y, a, b}) {
		dev.button(key, true);
		singles &= tick() == (key == x ? 1 : key == y ? 2 : key == a ? 4 : 8);
		dev.button(key, false);
		singles &= tick() == 0;
	}
	check(singles, "individual limb buttons remain independent");
	dev.axis(lt, -11000);
	check(tick() == 0, "partial trigger below entry does not attack");
	dev.axis(lt, 32767);
	check(tick() == 3 && tick() == 3, "LT holds both punches on the same samples");
	dev.axis(lt, -11000);
	check(tick() == 3, "trigger hysteresis keeps both punches together");
	dev.axis(rt, 32767);
	check(tick() == 15, "overlapping LT and RT hold all four limbs");
	dev.axis(lt, -32768);
	check(tick() == 12, "RT keeps both kicks on LT release");
	dev.button(a, true);
	tick();
	dev.axis(rt, -32768);
	check(tick() == 4, "releasing a pair preserves an independently held limb");
	dev.button(a, false);
	tick();
	dev.axis(lt, 32767);
	pump(pad);
	dev.axis(lt, -32768);
	check(tick() == 3 && tick() == 0, "between-sample LT produces exactly one two-punch command");
	for (int axis : {lt, rt}) {
		dev.axis(axis, 32767); pump(pad);
		dev.axis(axis, -32768); pump(pad);
	}
	check(tick() == 12 && tick() == 0, "separate quick trigger taps do not fabricate four limbs");
	dev.axis(rt, 32767);
	check(tick() == 12, "paired kick before focus loss");
	focus(pad, false);
	check(tick() == 0, "focus loss cancels both kicks");
	focus(pad, true);
	check(tick() == 0 && tick() == 0, "held pair cannot rearm on focus gain");
	dev.axis(rt, -32768); tick();
	dev.axis(rt, 32767);
	check(tick() == 12, "fresh trigger works after neutral");
	dev.axis(rt, -32768); tick();
	check(pad.configure("pairs,lt=rp,rt=none,rs=kk") && pad.bindings.bound(SDL_CONTROLLER_BUTTON_RIGHTSTICK) &&
	      !pad.configure("pairs,rt=pp,lt=bad"), "remaps override pairs and invalid edits are atomic");
	dev.axis(lt, 32767);
	dev.axis(rt, 32767);
	check(tick() == 2, "remapped triggers do not inherit the other limb");
	dev.axis(lt, -32768);
	dev.axis(rt, -32768);
	dev.button(SDL_CONTROLLER_BUTTON_RIGHTSTICK, true);
	check(tick() == 12, "a remapped stick click can request a pair");
	dev.button(SDL_CONTROLLER_BUTTON_RIGHTSTICK, false);
	tick();
	pad.configure("");
}

void moves(pad::Gamepad &pad, Device &dev, const char *data) {
	game::World w(data, [](const std::string &stem) { return stem == "Fighter" || stem == "Jaguar"; });
	auto bank = [&](const char *stem) {
		if (auto *file = w.data().file(stem))
			for (auto &o : file->objects())
				if (o.class_path == "JoystickInputSequenceGroup") return game::read_input_bank(*file, o);
		throw std::runtime_error(std::string("Missing input bank in ") + stem);
	};
	const auto common = bank("Fighter"), jaguar = bank("Jaguar");
	// All supported input banks contain the light punches. The fast
	// follow-ups were added later and have a separate direction check.
	const bool fast = common.contains("LeftSideAttackFast");
	check(fast == common.contains("RightSideAttackFast"), "paired fast side sequences");
	auto step = [&](int xdir, int ydir, bool lp = false, bool rp = false, bool kicks = false, int trigger = -1) {
		dev.axis(lx, 30000 * xdir);
		dev.axis(ly, 30000 * ydir);
		dev.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, lp);
		dev.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, rp);
		dev.axis(lt, kicks || trigger == lt ? 32767 : -32768);
		dev.axis(rt, kicks || trigger == rt ? 32767 : -32768);
		pump(pad);
		w.input = {};
		pad.merge(pad.sample(), w.input);
		w.tick(16);
	};
	auto rest = [&] { for (int i = 0; i < 36; ++i) step(0, 0); };
	check(pad.configure("split"), "Split preset");
	rest();
	step(0, 0, true);
	check(w.verify(common.at("LeftPunch")) && !w.verify(common.at("LeftSideLightPunch")), "left limb alone is not a leftward attack (light)");
	if (fast && common.contains("RightSideAttackFast")) check(w.verify(common.at("LeftPunch")) && !w.verify(common.at("LeftSideAttackFast")), "left limb alone is not a leftward attack (fast)");
	rest();
	step(-1, 0);
	step(-1, 0, true);
	check(w.verify(common.at("LeftSideLightPunch")) && !w.verify(common.at("RightSideLightPunch")), "authored left side attack (light)");
	if (fast && common.contains("RightSideAttackFast")) check(w.verify(common.at("LeftSideAttackFast")) && !w.verify(common.at("RightSideAttackFast")), "authored left side attack (fast)");
	rest();
	step(1, 0);
	step(1, 0, false, true);
	check(w.verify(common.at("RightSideLightPunch")) && !w.verify(common.at("LeftSideLightPunch")), "authored right side attack (light)");
	if (fast && common.contains("RightSideAttackFast")) check(w.verify(common.at("RightSideAttackFast")) && !w.verify(common.at("LeftSideAttackFast")), "authored right side attack (fast)");
	rest();
	step(0, 1);
	step(0, -1, true);
	check(w.verify(common.at("BackToForward")), "authored back to forward");
	rest();
	step(0, -1);
	step(0, 0);
	step(0, -1, false, true);
	check(w.verify(jaguar.at("GroundLeapRight")) && !w.verify(jaguar.at("GroundLeapLeft")), "Jaguar double forward plus right punch");
	rest();
	step(0, -1, true);
	step(0, -1, false, true);
	check(!w.verify(common.at("PunchThrow")), "sequential punches are not a throw");
	rest();
	step(0, -1, true, true);
	check(w.verify(common.at("PunchThrow")), "simultaneous bumpers satisfy the throw input");
	rest();
	step(-1, 0);
	step(0, 0);
	step(-1, 0, false, false, true);
	check(w.verify(common.at("LeftDoubleTap")) && w.input.left_kick && w.input.right_kick, "double left with both triggers for kicks");
	step(0, 0);
	pad.configure("pairs");
	rest();
	step(0, -1, false, false, false, lt);
	check(w.verify(common.at("PunchThrow")) && w.input.left_punch && w.input.right_punch &&
	      !w.input.left_kick && !w.input.right_kick, "forward + LT satisfies the authored throw input");
	rest();
	step(-1, 0);
	step(0, 0);
	step(-1, 0, false, false, false, rt);
	check(w.verify(common.at("LeftDoubleTap")) && w.input.left_kick && w.input.right_kick &&
	      !w.input.left_punch && !w.input.right_punch, "manual double left plus RT preserves the two-kick command");
	step(0, 0);
	pad.configure("");
}

struct Page : UIManager {
	Page() : UIManager("MainMenu", "MainMenu") { activated = true; }
	std::string selected;
	int clicks = 0;
	void click(AppManager &, Control &c) override { selected = c.text; ++clicks; }
	void add(const char *text, float y) {
		Control c;
		c.text = text;
		c.left = 0.2f, c.right = 0.8f;
		c.top = y, c.bottom = y + 0.1f;
		controls.push_back(c);
	}
};

void glance_menu(pad::Gamepad &pad, Device &dev) {
	game::World world(std::filesystem::temp_directory_path(), [](const std::string &) { return false; });
	AppManager app(world);
	app.transition_state = 0;
	pad::Menu menu;
	pad::Glance g;
	g.configure(pad::Glance::Mode::Persistent);
	auto tick = [&](int x, int y) {
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, x);
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, y);
		pump(pad);
		world.input = {};
		menu.tick(pad, app, 20);
		return g.update(menu.look(), 20, 86.6f);
	};
	tick(0, 0);
	check(tick(32000, 0) > 0 && menu.look().ready, "gameplay accepts a pan");
	auto page = std::make_shared<Page>();
	page->name = "InGameMenu";
	page->add("Resume", 0.2f);
	app.current = page;
	check(tick(32000, 0) == 0 && !menu.look().ready && tick(0, 32000) == 0 && !menu.look().ready && app.mouse_x() > 0,
	      "pause clears persistent look while the stick still moves the pointer");
	app.transition_state = 1;
	dev.button(x, true);
	tick(0, 32000);
	app.current.reset();
	app.transition_state = 0;
	check(tick(0, 32000) == 0 && tick(-32000, 0) == 0 && !world.input.left_punch,
	      "rolling along the rim across Resume cannot pan or leak an attack");
	dev.button(x, false);
	tick(0, 0);
	tick(0, 0);
	dev.button(x, true);
	check(tick(-32000, 0) < 0 && world.input.left_punch, "new punch and pan work together after release");
	dev.button(x, false);
	app.notify("Notice", "Test");
	check(tick(-32000, 0) == 0 && !menu.look().ready && !world.input.left_punch, "a notification cuts the glance");
	app.notifications.clear();
	tick(0, 0);
	tick(0, 0);
	g.configure(pad::Glance::Mode::Fixed18, 200);
	app.current = page;
	tick(0, -32768);
	app.current.reset();
	check(tick(0, -32768) == 0 && tick(30000, -9000) == 0 && tick(0, 0) == 0 && tick(-32768, 0) == -18,
	      "18 degree glance ignores a carried menu pointer even without a transition frame");
}

void practice_trial(pad::Gamepad &pad, Device &dev) {
	using Trial = pad::Trial;
	using Mode = Trial::Mode;
	constexpr int l3 = SDL_CONTROLLER_BUTTON_LEFTSTICK, r3 = SDL_CONTROLLER_BUTTON_RIGHTSTICK;
	constexpr int rx = SDL_CONTROLLER_AXIS_RIGHTX, ry = SDL_CONTROLLER_AXIS_RIGHTY;
	constexpr int lb = SDL_CONTROLLER_BUTTON_LEFTSHOULDER, rb = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
	auto near = [](float v, float expected) { return std::abs(v - expected) < 0.0002f; };
	game::World world(std::filesystem::temp_directory_path(), [](const std::string &) { return false; });
	AppManager app(world);
	app.transition_state = 0;
	pad::Menu menu;
	Trial trial;
	bool eligible = true;
	uint32_t owner = pad.owner_epoch();
	auto tick = [&](float offset = 0, game::Input desktop = {}) {
		pump(pad);
		world.input = desktop;
		menu.tick(pad, app, 20);
		return trial.update(menu.trial_frame(), pad.bindings, desktop, world.input, eligible, owner, 20, offset);
	};
	auto tap = [&](int key) {
		dev.button(key, true);
		auto out = tick();
		dev.button(key, false);
		tick();
		return out;
	};
	auto steer = [&](int x, int y, float angle = 0) {
		dev.axis(lx, x);
		dev.axis(ly, y);
		return tick(angle);
	};
	check(Trial::parse(nullptr) == Mode::Original && Trial::parse("FREE") == Mode::Original &&
	      Trial::parse("flick") == Mode::Flick && Trial::parse("original") == Mode::Original && Trial::parse("look") == Mode::Look &&
	      Trial::parse("strafe") == Mode::Strafe && Trial::parse("free") == Mode::Free,
	      "Practice accepts the optional flick trial and rejects unknown settings");
	pad.configure("");
	dev.axis(rx, 0);
	dev.axis(ry, 0);
	steer(0, 0);
	tick();
	check(menu.trial_frame().ready && trial.mode() == Mode::Original && !tap(r3).pin_toggle &&
	      !steer(32000, 0).active && world.input.right, "Original keeps the accepted body command and no pin");
	dev.button(l3, true);
	auto queued = tick();
	check(queued.waiting && !queued.changed && tick().waiting && world.input.right,
	      "L3 queues exactly one change during a held turn");
	dev.axis(rx, 32000);
	check(steer(0, 0).waiting, "mode waits for both sticks to return");
	dev.axis(rx, 0);
	auto look = tick();
	check(look.changed && look.mode == Mode::Look && look.cancel_pin && !tick().changed,
	      "neutral completes one switch while L3 remains down");
	dev.button(l3, false);
	tick();
	dev.button(r3, true);
	check(tick().pin_toggle && !tick().pin_toggle, "unbound R3 toggles once per fresh click");
	dev.axis(ry, 29000);
	check(tick().cancel_pin && !tick().pin_toggle, "a manual look breaks the pin even on vertical stick motion");
	dev.axis(ry, 0);
	dev.button(r3, false);
	tick();
	dev.axis(rx, -22000);
	check(!tap(r3).pin_toggle && tick().cancel_pin, "manual RS wins over a simultaneous pin click");
	dev.axis(rx, 0);
	check(!steer(-32768, 0, 90).active && world.input.left && tap(l3).waiting && !tap(l3).waiting &&
	      !steer(0, 0).changed, "a second L3 cancels a pending mode without changing Look steering");
	check(tap(l3).mode == Mode::Strafe, "L3 selects body-relative strafe");
	dev.axis(rt, 32767);
	auto right = steer(32767, 0, -90);
	check(right.active && near(right.left, -1) && near(right.forward, 0) && world.input.right && world.input.right_punch,
	      "Standard strafe right preserves Right plus RP and uses negative local left");
	dev.axis(rt, -32768);
	dev.axis(lt, 32767);
	auto left = steer(-32768, 0, 90);
	check(left.active && near(left.left, 1) && near(left.forward, 0) && world.input.left && world.input.left_punch &&
	      !world.input.right && !world.input.right_punch, "reversed strafe preserves Left plus LP without stale input");
	dev.axis(lt, -32768);
	auto diagonal = steer(-32768, 32767);
	check(diagonal.active && near(diagonal.left, .7071f) && near(diagonal.forward, -.7071f) &&
	      world.input.left && world.input.down, "diagonal magnitude clamps to one with digital direction unchanged");
	steer(0, 0);
	check(!steer(14000, 0).active && !world.input.right && near(steer(16384, 0).left, -.18f / .68f) &&
	      steer(14000, 0).active && !steer(10000, 0).active && !world.input.right,
	      "continuous travel follows the same entry and release thresholds as combat");
	steer(0, 0);
	pad.configure("split");
	dev.button(rb, true);
	check(steer(29000, 0).active && world.input.right && world.input.right_punch && !world.input.jump,
	      "Split retains the right side punch on the bumper");
	dev.button(rb, false);
	dev.button(lb, true);
	check(steer(-29000, 0).active && world.input.left && world.input.left_punch && !world.input.evade,
	      "Split retains the opposite side punch on the other bumper");
	dev.button(up, true);
	auto dpad = tick();
	check(!dpad.active && !dpad.block_stick && world.input.up && !world.input.left && world.input.left_punch,
	      "D-pad takes the original command channel without adding propulsion");
	dev.button(up, false);
	check(tick().block_stick && !world.input.left && !world.input.up && world.input.left_punch &&
	      steer(32000, 0).block_stick && !world.input.right, "a held or reversed stick cannot reclaim from D-pad until neutral");
	dev.button(lb, false);
	steer(0, 0);
	steer(32000, 0);
	game::Input desktop;
	desktop.right = desktop.jump = true;
	auto same = tick(0, desktop);
	check(!same.active && same.block_stick && world.input.right && world.input.jump && tick().block_stick &&
	      !world.input.right, "same-direction keyboard takeover prevents a ghost stick press on release");
	desktop.left = desktop.up = true;
	check(tick(0, desktop).block_stick && world.input.left && world.input.right && world.input.up && world.input.jump,
	      "all simultaneous desktop directions and actions survive suppression");
	steer(0, 0);
	check(tap(l3).mode == Mode::Free, "L3 selects travel relative to the first displayed view");
	auto ahead = steer(0, -32768, 90);
	auto held = tick(-90);
	check(ahead.active && near(ahead.left, -1) && near(ahead.forward, 0) && near(held.left, -1) &&
	      near(held.forward, 0) && world.input.up && !world.input.right, "pan alone never redirects held travel or the move sector");
	check(tap(r3).pin_toggle && near(tick(180).left, -1), "changing pin cannot rotate a held movement");
	auto around = steer(32767, 0, -45);
	check(near(around.left, 0) && near(around.forward, -1) && world.input.right && !world.input.down,
	      "rolling the stick preserves the original view basis but changes the real command");
	steer(0, 0);
	check(near(steer(0, -32768, -90).left, 1) && world.input.up, "neutral permits a new left-facing camera basis");
	steer(0, 0);
	check(near(steer(0, -32768, 180).forward, -1) && world.input.up, "looking back keeps the original forward move command");
	steer(0, 0);
	auto bad = steer(0, -32768, std::numeric_limits<float>::quiet_NaN());
	check(!bad.active && bad.block_stick && !world.input.up && !tick().active, "invalid initial basis fails closed until release");
	steer(0, 0);
	pad.configure("ls=lk,rs=rp");
	dev.button(l3, true);
	dev.button(r3, true);
	auto remap = tick();
	check(remap.l3_bound && remap.r3_bound && !remap.changed && !remap.pin_toggle &&
	      world.input.left_kick && world.input.right_punch, "both click remaps preserve the actual combat chord");
	dev.button(l3, false);
	dev.button(r3, false);
	tick();
	pad.configure("");
	steer(0, -32768);
	++owner;
	dev.button(r3, true);
	auto replacement = tick();
	check(replacement.cancel_pin && !replacement.pin_toggle && replacement.block_stick && !world.input.up &&
	      !tick().active, "a new owner inherits neither camera pin nor held stick");
	dev.button(r3, false);
	steer(0, 0);
	eligible = false;
	auto outside = steer(32767, 0);
	check(!outside.active && outside.cancel_pin && world.input.right && !tap(l3).changed,
	      "outside Practice all ordinary fighter inputs pass unchanged");
	eligible = true;
	check(tick().block_stick && !world.input.right, "entering Practice never acts on a carried stick");
	steer(0, 0);
	auto page = std::make_shared<Page>();
	page->name = "InGameMenu";
	page->add("Resume", .2f);
	app.current = page;
	dev.button(r3, true);
	auto paused = steer(-30000, 0);
	check(!menu.trial_frame().ready && !paused.active && !paused.pin_toggle && paused.cancel_pin,
	      "a real pause menu supplies no Practice frame");
	app.current.reset();
	check(!tick().pin_toggle && !tick().active && !world.input.left, "Resume consumes both a held pin click and a navigation stick");
	dev.button(r3, false);
	steer(0, 0);
	check(steer(32767, 0).active, "fresh post-menu travel works");
	focus(pad, false);
	check(tick().cancel_pin && !menu.trial_frame().ready && !world.input.right, "focus loss clears the last accepted movement");
	focus(pad, true);
	check(!tick().active && !world.input.right, "held travel cannot rearm on focus gain");
	steer(0, 0);
	tick();
	check(tap(l3).mode == Mode::Original && !steer(32767, 0).active && world.input.right, "cycle returns to the original turn");
	steer(0, 0);
	trial.configure(Mode::Flick);
	pad.configure("pairs");
	tick();
	dev.axis(rx, 32767); dev.axis(lt, 32767);
	auto flick = steer(0, -32768);
	check(flick.mode == Mode::Flick && !flick.active && world.input.up && !world.input.right &&
	      world.input.left_punch && world.input.right_punch && !world.input.left_kick && menu.look().x > .99f,
	      "flick keeps ordinary steering and paired punches in the same sample");
	dev.axis(lt, -32768);
	dev.axis(rt, 32767);
	dev.axis(rx, -32768);
	check(!tick().active && world.input.up && world.input.left_kick && world.input.right_kick &&
	      !world.input.left_punch && !world.input.right_punch && menu.look().x < -.99f,
	      "flick reversal preserves a new paired kick and releases both punches");
	dev.axis(rt, -32768);
	steer(0, 0);
	check(tap(l3).waiting && trial.mode() == Mode::Flick, "flick waits for recenter before switching");
	dev.axis(rx, 0);
	check(tick().mode == Mode::Look && tap(l3).mode == Mode::Strafe && tap(l3).mode == Mode::Free &&
	      tap(l3).mode == Mode::Original && tap(l3).mode == Mode::Flick, "flick launch preserves all four prior choices");
	pad.configure("pairs,ls=pp,rs=kk");
	dev.button(l3, true);
	dev.button(r3, true);
	auto assigned = tick();
	check(!assigned.changed && !assigned.pin_toggle && assigned.l3_bound && assigned.r3_bound &&
	      world.input.left_punch && world.input.right_punch && world.input.left_kick && world.input.right_kick,
	      "assigned stick clicks stay paired attacks in Flick");
	dev.button(r3, false); dev.button(l3, false);
	tick();
	pad.configure("");
}

void setup_navigation(pad::Gamepad &pad, Device &dev) {
	auto dir = std::filesystem::temp_directory_path() / "openbg-gamepad-tests";
	std::filesystem::create_directories(dir);
	game::World world(dir, [](const std::string &) { return false; });
	AppManager app(world);
	app.transition_state = 0;
	auto page = std::make_shared<Page>();
	app.current = page;
	page->name = "SessionSettings";
	page->folder = "ChooserListNextBack";
	page->add("Next", .88f);
	page->controls.front().keys = {SDLK_RETURN};
	page->gui = std::make_unique<Gui>(app);
	auto &g = *page->gui;
	auto *rules = g.root().add<List>();
	rules->scale(0,0,.4f,.4f);
	rules->set_rows({{{"Block"}},{{"Speed"}}});
	auto *empty = g.root().add<List>();
	empty->scale(0,.4f,.4f,.45f);
	auto *arenas = g.root().add<List>();
	arenas->scale(0,.45f,.4f,.7f);
	arenas->controller_checks_only = true;
	int enabled = 1, skill = 0, applied = 0;
	std::vector<List::Row> rows = {{{"Locked"}},{{"City"}}};
	rows[1].check = &enabled;
	arenas->set_rows(rows);
	auto *combo = g.root().add<Combo>(std::vector<std::string>{"Rookie","Veteran"},&skill);
	combo->scale(0,.72f,.4f,.8f);
	auto *panel = g.root().add<Ctl>();
	panel->scale(.5f,.2f,1,.4f);
	Canvas *current = nullptr;
	rules->on_select = [&](int) {
		while (!panel->children.empty()) panel->children.back()->destroy();
		auto *icon = panel->add<Canvas>();
		icon->scale(0,0,.4f,1);
		icon->controller_action = true;
		icon->on_up = [&](float,float,bool over) { if (over) ++applied; };
		current = panel->add<Canvas>();
		current->scale(.5f,0,1,1);
		current->controller_action = current->controller_selected = true;
	};
	g.layout();
	g.set_focus(rules);
	pad::Menu menu;
	auto tick = [&] { pump(pad); menu.tick(pad,app,20); };
	auto press = [&](int key) {
		dev.button(key,true); tick();
		dev.button(key,false); tick();
	};
	constexpr int right = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
	constexpr int bumper = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
	tick(); tick();
	press(down);
	float top, bottom;
	check(rules->selected == 0 && rules->controller_row(top,bottom) &&
	      top <= app.mouse_y()*g.H && app.mouse_y()*g.H < bottom, "pad points at row one instead of empty space");
	press(right);
	check(current && g.focused() == current, "Right enters the currently applied rule value");
	press(right); press(b);
	check(g.focused() == rules && !applied && !page->clicks, "B cancels icon browsing only");
	press(down); press(a); press(right); press(a);
	check(applied == 1 && g.focused() == rules && !page->clicks, "rebuilt icons apply once without taking Next");
	press(bumper);
	check(g.focused() == arenas && arenas->selected == 1, "section jump skips empty lists and locked arenas");
	press(a); press(bumper);
	check(!enabled && g.focused() == combo, "checkbox is independent of Next");
	press(a); press(down); press(b);
	check(!g.popup_open() && !skill && g.focused() == combo, "cancel restores the unopened draft's owner");
	press(a); press(down); press(a);
	check(!g.popup_open() && skill == 1 && g.focused() == combo, "confirm returns to the combo");
	press(bumper);
	check(page->controls.front().hovered, "Next is reachable after the last row");
	bool yes = false;
	g.confirm("Test","Continue?",[&](bool ok) { yes = ok; });
	dev.button(a,true); dev.button(b,true); tick();
	dev.button(b,false); tick(); tick();
	dev.button(a,false); tick();
	check(!g.modal() && !yes && !page->clicks, "cancel wins and held confirm cannot activate the footer");
	press(a);
	check(page->clicks == 1, "fresh confirm activates the footer once");
	page->folder = page->name = "MainMenu";
	page->controls.clear();
	page->add("Single Player", .15f);
	page->add("Join Game", .35f);
	page->gui.reset();
	press(down);
	app.notify("Warning","Test");
	press(a); tick(); tick();
	check(page->clicks == 1 && page->controls.back().hovered, "notice restores the lit menu actor");
	press(a);
	check(page->selected == "Join Game" && page->clicks == 2, "fresh accept after notice matches highlight");
}

void menus(pad::Gamepad &pad, Device &dev) {
	auto dir = std::filesystem::temp_directory_path() / "openbg-gamepad-tests";
	std::filesystem::create_directories(dir);
	game::World world(dir, [](const std::string &) { return false; });
	AppManager app(world);
	pad::Menu menu;
	app.transition_state = 0;
	auto page = std::make_shared<Page>();
	app.current = page;
	page->add("Single Player", 0.2f);
	page->add("Options", 0.4f);
	page->add("Quit", 0.6f);
	auto tick = [&] {
		pump(pad);
		world.input = {};
		menu.tick(pad, app, 20);
	};
	auto press = [&](int button) {
		dev.button(button, true);
		tick();
		dev.button(button, false);
		tick();
	};
	tick();
	check(menu.visible(app) && app.mouse_x() < 0 && !page->clicks, "main menu hint without moving the pointer");
	press(y);
	press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
	std::vector<DrawItem> items;
	menu.paint(items, 1280, 720);
	check(items.size() > 20 && items[5].text == "Right punch", "preview binding in the gamepad panel");
	press(b);
	tick();
	check(std::string(pad.bindings.action_name(0)) == "Left punch" && !page->clicks, "cancel edits without changing controls");
	press(y);
	press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
	press(a);
	tick();
	check(std::string(pad.bindings.action_name(0)) == "Right punch" && !page->clicks, "apply session mapping without activating underlying menu");
	press(y);
	press(x);
	press(a);
	tick();
	check(std::string(pad.bindings.action_name(0)) == "Left punch", "restore defaults");
	auto shows = [&](const std::string &label, bool lit = false) {
		items.clear();
		menu.paint(items, 1280, 720);
		for (const auto &item : items)
			if (item.text == label && (!lit || item.rgba[0] < 0.5f)) return true;
		return false;
	};
	constexpr int start = SDL_CONTROLLER_BUTTON_START, select = SDL_CONTROLLER_BUTTON_BACK, right = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
	press(y);
	press(y);
	press(start);
	dev.button(a, true);
	dev.button(b, true);
	dev.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true);
	dev.axis(rt, 32767);
	dev.axis(lx, -25000);
	dev.axis(ly, -24000);
	tick();
	check(shows("TEST INPUTS") && shows("Forward left") && shows("Jump", true) && shows("Duck / evade", true) &&
	      shows("Left punch", true) && shows("Right kick", true) && !shows("Left kick", true), "live preview uses Split draft and both axes");
	check(!world.input.left_punch && !world.input.right_kick && !world.input.duck_evade() && !world.input.jump &&
	      !world.input.left && !world.input.up && !page->clicks, "live preview does not send gameplay or menu actions");
	dev.button(a, false);
	dev.button(b, false);
	dev.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false);
	dev.axis(rt, -32768);
	dev.axis(lx, 0);
	dev.axis(ly, 0);
	tick();
	check(shows("Neutral") && !shows("Jump", true) && shows("Buttons    None"), "preview shows neutral and releases");
	press(select);
	dev.button(a, true);
	tick();
	check(shows("Standard") && shows("Left kick", true), "compare Standard without changing Split draft");
	press(select);
	check(shows("Split") && shows("Jump", true), "compare Split");
	dev.button(a, false);
	tick();
	auto stick = [&](int x, int y) {
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, x * 24000);
		dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, y * 24000);
		tick();
	};
	press(select);
	stick(-1, -1);
	check(shows("Stick only") && shows("Left punch", true), "unmodified upper left selects a punch");
	stick(0, 0);
	stick(1, 1);
	check(!shows("Right kick", true) && !shows("Left punch", true), "one neutral sample and an opposite rebound do not attack again");
	stick(0, 0);
	tick();
	stick(1, 1);
	check(shows("Right kick", true), "deliberate lower right after rearming selects a kick");
	stick(0, 0);
	tick();
	for (int trigger : {rt, lt}) {
		press(select);
		stick(1, -1);
		check(shows(trigger == rt ? "RT + stick" : "LT + stick") && !shows("Right punch", true), "pan alone cannot strike");
		dev.axis(trigger, 32767);
		tick();
		tick();
		check(shows("Centre stick      Wait  20 ms      Attacks  0") && !shows("Right punch", true), "trigger over an existing pan waits for neutral");
		stick(0, 0);
		tick();
		stick(1, -1);
		check(shows("Right punch", true) && shows("Strike      Wait  60 ms      Attacks  1"), "deliberate right punch after a measured handoff");
		dev.axis(trigger, -32768);
		tick();
		check(!shows("Right punch", true) && shows("Centre stick      Wait  0 ms      Attacks  1"), "release gate while extended prevents camera jump");
		stick(-1, 1);
		stick(0, 0);
		tick();
		check(shows("Look      Wait  60 ms      Attacks  1"), "camera role restores after two neutral samples");
		dev.axis(trigger, 32767);
		tick();
		stick(-1, 1);
		check(shows("Left kick", true) && !world.input.left_kick && !page->clicks, "trigger first gives a left kick in preview only");
		stick(0, 0);
		tick();
		dev.axis(trigger, -32768);
		tick();
	}
	press(select);
	check(shows("Draft") && !page->clicks, "comparison wraps back to draft without applying a preset");
	dev.button(right, true);
	tick();
	press(start);
	for (int i = 0; i < 30; ++i) tick();
	dev.button(right, false);
	tick();
	check(shows("GAMEPAD") && items.size() > 5 && items[5].text == "Left punch", "held direction cannot edit on returning from test");
	press(select);
	press(right);
	check(shows("CALIBRATION") && shows("50%"), "calibration editor changes movement threshold");
	press(down);
	press(down);
	press(right);
	press(start);
	dev.axis(lx, 16000);
	dev.axis(lt, -2600);
	tick();
	check(shows("Neutral") && !shows("Left kick", true), "live test respects draft movement and trigger thresholds");
	dev.axis(lx, 20000);
	dev.axis(lt, 12000);
	tick();
	check(shows("Right") && shows("Left kick", true), "above calibrated thresholds");
	dev.axis(lx, 14000);
	dev.axis(lt, -10000);
	tick();
	check(shows("Right") && shows("Left kick", true), "holds until separate release thresholds");
	dev.axis(lx, 0);
	dev.axis(lt, -32768);
	tick();
	press(start);
	press(a);
	press(b);
	tick();
	check(pad.bindings.calibration.percent(0) == 48 && pad.bindings.calibration.percent(2) == 45 &&
	      pad.bindings.buttons_for(&game::Input::left_kick) == "A", "cancel restores bindings and calibration together");
	// Persistent right-stick drift blocks combat. The editor still needs
	// to open so that the player can raise the cursor threshold.
	focus(pad, false);
	focus(pad, true);
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 8200);
	tick();
	tick();
	press(a);
	check(!page->clicks && shows("Centre right stick"), "drift gate identifies the right stick and suppresses menu activation");
	press(y);
	press(select);
	press(up);
	press(right);
	check(shows("26%"), "calibration reachable while drift blocks normal input");
	press(a);
	press(a);
	tick();
	check(pad.bindings.calibration.percent(pad::Calibration::CursorDead) == 26 &&
	      !shows("Centre right stick"), "apply calibration permits recovery");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	tick();
	pad.configure("");
	pad::Calibration limits;
	limits.adjust(pad::Calibration::StickRelease, 90);
	limits.adjust(pad::Calibration::TriggerEnter, -90);
	check(limits.percent(pad::Calibration::StickRelease) == 43 && limits.percent(pad::Calibration::TriggerEnter) == 30,
	      "calibration maintains press/release separation");
	press(y);
	press(y);
	press(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
	items.clear();
	menu.paint(items, 1280, 720);
	bool shows_split = false;
	for (const auto &item : items) shows_split |= item.text == "Double-tap a direction + LT + RT";
	check(shows_split, "guide reflects Split kick bindings");
	press(b);
	press(a);
	tick();
	check(pad.bindings.buttons_for(&game::Input::left_kick) == "LT", "Split applied from menu");
	press(y);
	press(SDL_CONTROLLER_BUTTON_LEFTSTICK);
	check(shows("Both punches") && shows("Both kicks"), "Pairs draft labels both triggers");
	press(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
	check(shows("Forward + LT") && shows("Double-tap a direction + RT") && shows("Left + X") && shows("Right + Y"),
	      "guide keeps individual strikes separate from pair shortcuts");
	press(b);
	press(SDL_CONTROLLER_BUTTON_START);
	dev.axis(lt, 32767);
	tick();
	check(shows("Left punch", true) && shows("Right punch", true) && !shows("Left kick", true) &&
	      !world.input.left_punch && !world.input.right_punch, "test mode previews both punches without fighting");
	dev.axis(lt, -32768);
	tick();
	press(SDL_CONTROLLER_BUTTON_START);
	press(b);
	tick();
	check(pad.bindings.layout() == pad::Bindings::split().layout(), "cancel Pairs retains Split");
	press(y);
	press(SDL_CONTROLLER_BUTTON_LEFTSTICK);
	press(a);
	tick();
	check(pad.bindings.layout() == pad::Bindings::pairs().layout() && !page->clicks, "apply Pairs in Controls without click-through");
	auto camera = pad::Glance::Mode::Off;
	menu.connect_glance(camera);
	press(y);
	press(up);
	press(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
	check(shows("Swivel / Rear view", true) && camera == pad::Glance::Mode::Off, "right-stick draft is visible before apply");
	press(b);
	tick();
	check(camera == pad::Glance::Mode::Off, "cancel preserves the active view");
	press(y);
	press(up);
	press(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
	press(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
	press(a);
	tick();
	check(camera == pad::Glance::Mode::Flick && pad.bindings.layout() == pad::Bindings::pairs().layout() &&
	      !page->clicks, "Flick applies without replacing paired buttons or clicking through");
	press(y);
	press(up);
	press(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
	check(shows("Evade / Jump", true) && camera == pad::Glance::Mode::Flick, "evade choice next to flick");
	press(start);
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, -32768);
	tick();
	check(shows("RS   Evade left", true) && shows("Duck / evade", true) && !world.input.left &&
	      !world.input.duck_evade(), "preview left sidestep safely");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 32767);
	tick();
	check(shows("RS   Evade right", true), "preview right sidestep");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	tick();
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, 32767);
	tick();
	check(shows("RS   Crouch", true) && shows("Duck / evade", true), "preview crouch");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, 0);
	tick();
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, -32768);
	tick();
	check(shows("RS   Jump", true) && shows("Jump", true) && !world.input.jump, "preview jump");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTY, 0);
	tick();
	press(start);
	press(b);
	tick();
	check(camera == pad::Glance::Mode::Flick, "cancel leaves camera alone");
	press(y);
	press(up);
	press(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
	press(a);
	tick();
	check(camera == pad::Glance::Mode::Evade && !page->clicks && pad.bindings.layout() == pad::Bindings::pairs().layout(),
	      "apply right-stick actions without changing custom buttons");
	press(y);
	press(up);
	press(right);
	check(shows("Flick look", true), "evade back to flick");
	press(right);
	press(right);
	press(a);
	tick();
	check(camera == pad::Glance::Mode::Off && !page->clicks, "cycle from flick through swivel to original");
	pad.configure("");
	press(a);
	check(page->selected == "Single Player" && page->clicks == 1, "default main action");
	press(down);
	check(menu.visible(app) && page->controls[1].hovered, "direction snaps to menu actor");
	items.clear();
	menu.paint(items, 1280, 720);
	check(items.size() >= 8 && items[items.size() - 8].x0 < app.mouse_x(), "cursor in menu viewport");
	dev.button(a, true);
	for (int i = 0; i < 30; i++) tick();
	check(page->selected == "Options" && page->clicks == 2 && !world.input.left_kick, "held A makes just one menu click");
	app.next = page;
	tick();
	app.next.reset();
	app.current.reset();
	tick();
	check(!world.input.left_kick && !menu.visible(app), "no attack leaked from menu to combat");
	dev.button(a, false);
	tick();
	dev.button(a, true);
	tick();
	check(world.input.left_kick, "combat after release");
	dev.button(a, false);
	tick();
	pad::Glance view;
	view.configure(pad::Glance::Mode::Capped, 200);
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 30000);
	tick();
	check(view.update(menu.look(), 20, 86.6f) > 0, "combat exposes one calibrated positive glance sample");
	dev.button(up, true);
	dev.button(SDL_CONTROLLER_BUTTON_DPAD_LEFT, true);
	dev.button(a, true);
	dev.button(b, true);
	tick();
	auto random_before = game::crt_rand_state();
	auto records_before = world.input_history.size();
	{
		pad::Glance other;
		for (auto mode : {"off", "18", "25", "cap", "55", "hold", "flick", "evade"}) {
			other.configure(pad::Glance::parse(mode), 120);
			other.update(menu.look(), 20, 86.6f);
		}
	}
	check(world.input.up && world.input.left && world.input.left_kick && world.input.right_kick &&
	      !world.input.jump && !world.input.duck_evade() && !world.input.left_punch && !world.input.right_punch &&
	      game::crt_rand_state() == random_before && world.input_history.size() == records_before,
	      "all view modes leave turn, advance, both kicks, input history and RNG alone");
	dev.button(up, false);
	dev.button(SDL_CONTROLLER_BUTTON_DPAD_LEFT, false);
	dev.button(a, false);
	dev.button(b, false);
	tick();
	app.current = page;
	tick();
	check(!menu.look().ready && view.update(menu.look(), 20, 86.6f) == 0, "menu suppresses look and resets view");
	app.current.reset();
	tick();
	check(view.update(menu.look(), 20, 86.6f) == 0, "held right stick on menu return stays suppressed");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	tick();
	view.update(menu.look(), 20, 86.6f);
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, -30000);
	tick();
	check(view.update(menu.look(), 20, 86.6f) < 0, "new leftward glance after neutral");
	focus(pad, false);
	tick();
	check(!menu.look().ready && view.update(menu.look(), 20, 86.6f) == 0, "focus loss cancels the glance immediately");
	focus(pad, true);
	tick();
	check(!menu.look().ready, "focus regain while deflected remains inhibited");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	tick();
	tick();
	app.current = page;
	page->name = "InGameMenu";
	page->controls[0].text = "Main Menu";
	page->controls[1].text = "Resume";
	press(a);
	check(page->selected == "Resume", "pause defaults to safe resume");
	page->name = "QuitMenu";
	page->controls[0].text = "Yes";
	page->controls[1].text = "No";
	press(b);
	check(page->selected == "No", "back cancels quit");
	page->gui = std::make_unique<Gui>(app);
	auto *list = page->gui->root().add<List>();
	list->set_rows({{{"first"}}, {{"second"}}, {{"third"}}});
	page->gui->layout();
	page->gui->set_focus(list);
	list->select(0);
	dev.button(down, true);
	tick();
	for (int i = 0; i < 14; i++) tick();
	check(list->selected == 1, "list moves once before repeat delay");
	for (int i = 0; i < 4; i++) tick();
	check(list->selected == 2, "held direction repeats after delay");
	dev.button(down, false);
	tick();
	app.notify("Notice", "Test");
	press(a);
	check(app.notifications.empty() && page->clicks == 4, "notification consumes accept without clicking through");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 32767);
	for (int i = 0; i < 100; i++) tick();
	check(menu.visible(app) && app.mouse_x() >= 0.99f && app.mouse_x() < 1, "right stick pointer clamps to viewport");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	SDL_Event mouse{};
	mouse.type = SDL_MOUSEMOTION;
	check(menu.event(mouse) && menu.visible(app), "stationary mouse leaves stick pointer visible");
	mouse.motion.xrel = 1;
	menu.event(mouse);
	check(!menu.visible(app), "real mouse movement takes over immediately");
}

void pointer_handoff(pad::Gamepad &pad, Device &dev) {
	game::World world(std::filesystem::temp_directory_path(), [](const std::string &) { return false; });
	AppManager app(world);
	app.transition_state = 0;
	app.view_w = 800;
	app.view_h = 600;
	auto page = std::make_shared<Page>();
	page->add("Single Player", 0.2f);
	page->add("Options", 0.4f);
	page->add("Quit", 0.6f);
	app.current = page;
	pad::Menu menu;
	auto tick = [&] {
		pump(pad);
		menu.tick(pad, app, 20);
	};
	auto tap = [&](int button) {
		dev.button(button, true);
		tick();
		dev.button(button, false);
		tick();
	};
	auto motion = [&](int x, int y, int dx = 0, int dy = 0) {
		SDL_Event e{};
		e.type = SDL_MOUSEMOTION;
		e.motion.x = x, e.motion.y = y;
		e.motion.xrel = dx, e.motion.yrel = dy;
		if (menu.event(e)) return false;
		app.mouse_move(x / 800.f, y / 600.f);
		return true;
	};
	auto mouse = [&](bool pressed, int x, int y) {
		SDL_Event e{};
		e.type = pressed ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = x, e.button.y = y;
		if (menu.event(e)) return false;
		if (menu.position_click()) app.mouse_move(x / 800.f, y / 600.f);
		app.mouse_button(pressed);
		return true;
	};
	auto window = [&](int type) {
		SDL_Event e{};
		e.type = SDL_WINDOWEVENT;
		e.window.event = Uint8(type);
		pad.event(e);
		menu.event(e);
	};
	tick();
	tick();
	check(motion(400, 390) && page->controls[2].hovered, "initial mouse position works without pad navigation");
	tap(up);
	window(SDL_WINDOWEVENT_SIZE_CHANGED);
	bool stayed = true;
	for (int i = 0; i < 50; ++i) {
		stayed &= !motion(400, 390);
		tick();
	}
	tap(a);
	check(stayed && menu.editing() && !page->clicks, "zero motion over Quit after resize preserves Controls and A");
	tap(b);
	tick();
	tap(down);
	check(!motion(400, 390) && page->controls[1].hovered && !page->controls[2].hovered,
	      "injecting absolute coordinates cannot steal the highlighted row");
	tap(a);
	check(page->clicks == 1 && page->selected == "Options", "controller confirms its own row");
	check(mouse(true, 400, 390) && mouse(false, 400, 390) && page->clicks == 2 && page->selected == "Quit",
	      "deliberate click without intervening motion uses the physical pointer");
	tap(up);
	check(motion(400, 270, 0, -1) && page->controls[1].hovered, "vertical mouse movement takes over from Controls");
	mouse(true, 400, 270);
	mouse(false, 400, 270);
	check(page->clicks == 3 && page->selected == "Options", "mouse can click after taking over");
	tap(up);
	mouse(true, 400, 390);
	mouse(false, -20, 390);
	check(page->clicks == 3 && app.mouse_x() < 0, "press on Quit and release outside cancels even with no motion events");
	tap(up);
	window(SDL_WINDOWEVENT_FOCUS_LOST);
	window(SDL_WINDOWEVENT_FOCUS_GAINED);
	tick();
	tick();
	tap(up);
	motion(400, 390);
	tap(a);
	check(menu.editing() && page->clicks == 3, "fresh controller navigation after focus regain survives a stationary pointer");
	check(!mouse(true, 400, 390) && !menu.editing(), "panel takes the closing click");
	mouse(false, 400, 390);
	check(page->clicks == 3, "closing click cannot select Quit");
	SDL_Event key{};
	key.type = SDL_KEYDOWN;
	key.key.keysym.sym = SDLK_RETURN;
	check(!menu.event(key), "keyboard route is independent of pointer ownership");
	tick();
	page->gui = std::make_unique<Gui>(app);
	auto *slider = page->gui->root().add<Slider>();
	slider->value = 0.5f;
	slider->scale(0.125f, 0.4f, 0.875f, 0.5f);
	page->gui->layout();
	tap(down);
	check(page->gui->hovered() == slider, "pad cursor finds the slider handle");
	dev.button(a, true);
	tick();
	check(!motion(400, 390), "synthetic motion preserves the pad drag");
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 32767);
	tick();
	dev.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	tick();
	check(slider->value > 0.51f, "right stick still drags the handle after stationary mouse input");
	float held = slider->value;
	check(motion(700, 270, 1) && slider->value == held, "real motion ends the pad drag before changing hover");
	dev.button(a, false);
	tick();
	slider->value = 0.5f;
	tap(up);
	mouse(true, 400, 270);
	check(motion(550, 270) && slider->value > 0.7f, "an active mouse drag accepts absolute movement");
	float dragged = slider->value;
	tap(a);
	check(slider->value == dragged && page->clicks == 3, "pad confirm stays blocked during a mouse drag");
	mouse(false, 550, 270);
	motion(300, 270, -1);
	check(slider->value == dragged, "mouse release ends slider capture");
	tick();
	tick();
}

void claims(pad::Gamepad &pad, Device &first, Device &second) {
	constexpr int start = SDL_CONTROLLER_BUTTON_START, back = SDL_CONTROLLER_BUTTON_BACK;
	auto dir = std::filesystem::temp_directory_path() / "openbg-gamepad-tests";
	game::World world(dir, [](const std::string &) { return false; });
	AppManager app(world);
	pad::Menu menu;
	app.transition_state = 0;
	auto page = std::make_shared<Page>();
	app.current = page;
	page->add("Single Player", 0.2f);
	auto tick = [&] {
		pump(pad);
		pad.poll();
		world.input = {};
		menu.tick(pad, app, 20);
	};
	auto press = [&](Device &device, int button) {
		device.button(button, true);
		tick();
		device.button(button, false);
		tick();
	};
	auto shows = [&](const std::string &label) {
		std::vector<DrawItem> items;
		if (menu.visible(app)) menu.paint(items, 800, 600);
		for (auto &item : items) if (item.text.find(label) != std::string::npos) return true;
		return false;
	};
	tick();
	tick();
	check(pad.available() == 2 && pad.number() == 1 && !pad.name().empty() && shows("2 mapped"), "late identical pad listed alongside active owner");
	check(shows("Controls") && shows("Up then A") && menu.open_settings(pad, app) && shows("GAMEPAD") && !menu.open_settings(pad, app),
	      "click or shortcut opens one visible settings panel");
	SDL_Event key{};
	key.type = SDL_KEYDOWN;
	key.key.repeat = 1;
	key.key.keysym.sym = SDLK_y;
	bool consumed = true;
	for (int i = 0; i < 50; ++i) {
		consumed &= menu.event(key);
		tick();
	}
	check(consumed && shows("GAMEPAD") && !page->clicks, "one second of repeated keyboard Y keeps editor visible");
	press(first, b);
	tick();
	press(first, up);
	check(shows("A   Open") && !menu.editing(), "Up from Single Player focuses Controls");
	press(first, down);
	check(!shows("A   Open") && page->controls.front().hovered && !page->clicks, "Down returns to Single Player without selecting it");
	press(first, up);
	first.button(a, true);
	for (int i = 0; i < 50; ++i) tick();
	first.button(a, false);
	tick();
	check(shows("GAMEPAD") && !page->clicks, "held confirm opens Controls once and never applies it");
	press(first, b);
	tick();
	page->name = "InGameMenu";
	page->controls.front().text = "Resume";
	press(first, up);
	press(first, a);
	check(shows("GAMEPAD") && !page->clicks, "Up then confirm from Resume opens Controls without resuming");
	press(first, b);
	tick();
	page->name = "MainMenu";
	page->controls.front().text = "Single Player";
	press(second, y);
	check(pad.number() == 2 && shows("Pad 2") && shows("GAMEPAD") && !page->clicks, "pad two top button opens settings for its sender");
	press(first, start);
	press(first, y);
	check(pad.number() == 2 && menu.editing(), "other pad cannot take over an active edit");
	press(second, b);
	tick();
	press(first, start);
	tick();
	check(pad.ready() && pad.number() == 1 && !page->clicks && !menu.editing(), "fresh Start selects first pad without confirming a menu");
	app.current.reset();
	tick();
	second.button(y, true);
	second.axis(lt, 32767);
	tick();
	check(pad.number() == 1 && !world.input.right_punch && !world.input.left_punch && !menu.editing(), "non-owner top button and trigger in combat cannot attack or take over");
	second.button(y, false);
	second.axis(lt, -32768);
	tick();
	app.current = page;
	tick();
	check(!menu.editing(), "no deferred setup after returning from combat");
	first.axis(lt, 32767);
	focus(pad, false);
	focus(pad, true);
	tick();
	tick();
	check(!pad.ready() && pad.raw().trigger(false) && pad.raw().raw[lt] == 32767 && shows("Release LT"),
	      "stuck LT is visible even while disarmed");
	press(first, up);
	press(first, a);
	press(first, start);
	first.button(a, true);
	first.button(y, true);
	first.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true);
	first.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, true);
	first.axis(lx, -26000);
	tick();
	auto snapshot = pad.raw();
	game::Input live;
	pad.merge(snapshot, live);
	check(shows("TEST INPUTS") && shows("Combat blocked    Release LT") && shows("Y + A + LB + RB + LT") &&
	      snapshot.down(a) && snapshot.down(y) && snapshot.raw[lx] == -26000 && !live.left_punch && !live.left_kick && !page->clicks,
	      "diagnostic view exposes buttons and sticks while blocked without combat or clicks");
	first.button(a, false);
	first.button(y, false);
	first.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false);
	first.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, false);
	first.axis(lx, 0);
	first.axis(lt, -32768);
	tick();
	press(first, start);
	press(first, b);
	tick();
	check(pad.ready() && !menu.editing(), "release returns to normal without stale attacks");
	first.button(SDL_CONTROLLER_BUTTON_GUIDE, true);
	focus(pad, false);
	focus(pad, true);
	tick();
	check(pad.ready(), "unused guide button does not block combat");
	first.button(SDL_CONTROLLER_BUTTON_GUIDE, false);
	tick();
	// Simultaneous Start and Back must never exit during a handoff.
	pad.configure("split");
	first.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true);
	first.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, true);
	first.axis(lx, 26000);
	first.axis(SDL_CONTROLLER_AXIS_RIGHTX, 26000);
	second.button(back, true);
	second.button(start, true);
	tick();
	check(!pad.ready() && pad.number() == 2 && !page->clicks, "Start with Back held selects without exiting");
	second.button(start, false);
	second.button(back, false);
	first.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false);
	first.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, false);
	first.axis(lx, 0);
	first.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	tick();
	press(first, start);
	tick();
	check(pad.number() == 1 && pad.ready() && !page->clicks, "both Start handoff directions are usable");
}

// The outside Gamepad keeps the SDL subsystem alive, so both identical
// controllers can be present before this client initializes.
void multiple_at_launch() {
	constexpr int start = SDL_CONTROLLER_BUTTON_START;
	Device first, second;
	pad::Gamepad pad(true, only_virtual);
	pump(pad);
	pad.sample();
	check(!pad.connected() && !pad.waiting() && pad.available() == 2, "two pads at launch require a selection and keep keyboard available");
	second.button(start, true);
	pump(pad);
	auto epoch = pad.owner_epoch();
	first.button(start, true);
	pump(pad);
	check(pad.number() == 2 && pad.owner_epoch() == epoch && !pad.sample().ready, "first simultaneous Start wins exactly once");
	for (int i = 0; i < 10; ++i) pad.sample();
	check(pad.number() == 2 && !pad.ready(), "held Start cannot repeat or reclaim");
	first.button(start, false);
	second.button(start, false);
	pump(pad);
	pad.sample();
	check(pad.sample().ready, "both Starts released before commands");
	Device third;
	pump(pad);
	pad.sample();
	first.detach();
	pump(pad);
	check(pad.number() == 2 && pad.available() == 2 && pad.owner_epoch() == epoch && pad.sample().ready,
	      "disconnecting another pad preserves player and connection numbers");
	second.detach();
	pump(pad);
	pad.poll();
	epoch = pad.owner_epoch();
	pad.use_keyboard();
	third.button(start, true);
	pump(pad);
	pad.poll();
	check(!pad.connected() && !pad.waiting() && pad.owner_epoch() == epoch + 1, "keyboard before simultaneous Start consumes the decision");
	third.button(start, false);
	pump(pad);
	pad.poll();
	third.button(start, true);
	pump(pad);
	pad.poll();
	check(pad.number() == 3, "fresh Start claims after keyboard choice");
	third.detach();
	pump(pad);
	pad.poll();
	Device fourth;
	pump(pad);
	pad.poll();
	epoch = pad.owner_epoch();
	fourth.button(start, true);
	pump(pad);
	pad.use_keyboard();
	check(pad.number() == 4 && pad.owner_epoch() == epoch + 1, "Start before simultaneous keyboard consumes the decision");
	fourth.detach();
	pump(pad);
	int unmapped = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_FLIGHT_STICK, 2, 3, 0);
	if (unmapped < 0 || !only_virtual(unmapped)) throw std::runtime_error(SDL_GetError());
	pump(pad);
	check(pad.unsupported() == 1 && !pad.available() && !pad.connected(), "a joystick without a usable mapping is visible but cannot claim");
	if (SDL_JoystickDetachVirtual(unmapped)) throw std::runtime_error(SDL_GetError());
	pump(pad);
	check(!pad.unsupported(), "unmapped count clears after unplug");
}

void two_players() {
	constexpr int start = SDL_CONTROLLER_BUTTON_START;
	constexpr int rx = SDL_CONTROLLER_AXIS_RIGHTX;
	for (int reverse : {0, 1}) {
		Device one, two;
		pad::Seats seats(true, only_virtual);
		pad::SeatClient client0(0), client1(1);
		auto pump_seats = [&] {
			SDL_Event e;
			while (SDL_PollEvent(&e)) seats.event(e);
			seats.poll();
		};
		auto &p0 = client0.player();
		auto &p1 = client1.player();
		p1.configure("split");
		auto update = [&] {
			pump_seats();
			if (!client0.receive(seats.take(0)) || !client1.receive(seats.take(1))) throw std::runtime_error("seat handoff");
		};
		auto tick = [&] {
			update();
			game::Input u, v;
			p0.merge(p0.sample(), u);
			p1.merge(p1.sample(), v);
			return std::pair{u, v};
		};
		auto &dev0 = reverse ? two : one;
		auto &dev1 = reverse ? one : two;
		tick();
		check(seats.available() == 2 && !seats.player(0).connected() && !seats.player(1).connected(), "two seats await independent Start presses");
		dev0.button(start, true);
		pump_seats();
		dev1.button(start, true);
		update();
		check(p0.number() == 1 + reverse && p1.number() == 2 - reverse && !p0.sample().ready && !p1.sample().ready,
		      reverse ? "pad 2 then pad 1 claim in order without gameplay" : "pad 1 then pad 2 claim in order without gameplay");
		dev0.button(start, false);
		dev1.button(start, false);
		tick();
		check(p0.ready() && p1.ready() && !seats.use_keyboard(0) && !seats.prefer(1), "occupied seats reject a takeover");
		dev0.button(a, true);
		dev1.button(a, true);
		dev0.axis(lx, -27000);
		dev1.axis(ly, -27000);
		dev0.axis(rx, 26000);
		dev1.axis(rx, -26000);
		auto [i0, i1] = tick();
		check(i0.left_kick && !i0.jump && i0.left && !i0.up && i1.jump && !i1.left_kick && !i1.left && i1.up &&
		      p0.raw().raw[rx] > 0 && p1.raw().raw[rx] < 0, "same face button maps differently with independent directions and camera signals");
		dev0.button(a, false);
		dev1.button(a, false);
		dev0.axis(lx, 0);
		dev1.axis(ly, 0);
		dev0.axis(rx, 0);
		dev1.axis(rx, 0);
		tick();
		// Per-seat state, including one-shot jump and owner generation,
		// must stay local to each receiver even with identical hardware.
		pad::StickMoves rs0, rs1;
		auto stick_tick = [&] {
			update();
			auto f0 = p0.sample(), f1 = p1.sample();
			game::Input u, v;
			p0.merge(f0, u);
			p1.merge(f1, v);
			rs0.update(f0, p0.bindings.calibration, p0.owner_epoch(), 20, {}, u);
			rs1.update(f1, p1.bindings.calibration, p1.owner_epoch(), 20, {}, v);
			return std::pair{u, v};
		};
		stick_tick();
		dev0.axis(rx, -32768);
		dev1.axis(SDL_CONTROLLER_AXIS_RIGHTY, 32767);
		auto [evading, crouching] = stick_tick();
		check(evading.evade && evading.left && !evading.duck && crouching.duck &&
		      !crouching.left && !crouching.evade, "two seats evade and crouch independently");
		dev0.axis(rx, 0);
		dev1.axis(SDL_CONTROLLER_AXIS_RIGHTY, 0);
		stick_tick();
		// A short punch, then another, never a throw. The second player
		// overlaps two short trigger presses entirely between snapshots.
		dev0.button(x, true);
		dev1.axis(lt, 32767);
		pump_seats();
		dev0.button(x, false);
		dev1.axis(rt, 32767);
		pump_seats();
		dev0.button(y, true);
		pump_seats();
		dev0.button(y, false);
		dev1.axis(lt, -32768);
		dev1.axis(rt, -32768);
		pump_seats();
		auto left = seats.take(0), right = seats.take(1);
		check(left.count >= 4 && right.count >= 4 && !client0.receive(right) && !client1.receive(left) &&
		      client0.receive(left) && client1.receive(right) && !client1.receive(right), "ordered per-seat batches reject duplicates and wrong destinations");
		game::Input left_keys, right_keys;
		p0.merge(p0.sample(), left_keys);
		p1.merge(p1.sample(), right_keys);
		check(left_keys.right_punch && !left_keys.left_punch && !left_keys.left_kick && !left_keys.right_kick &&
		      right_keys.left_kick && right_keys.right_kick && !right_keys.right_punch, "sequential punches and a true two-trigger chord survive their separate streams");
		auto [empty0, empty1] = tick();
		check(!empty0.right_punch && !empty1.left_kick && !empty1.right_kick, "between-frame actions fire once");
		Device extra;
		tick();
		extra.button(start, true);
		extra.button(y, true);
		tick();
		check(p0.number() == 1 + reverse && p1.number() == 2 - reverse && !p0.raw().down(y) && !p1.raw().down(y), "spare cannot commandeer a full pair");
		dev1.button(x, true);
		dev0.button(x, true);
		tick();
		auto epoch = p1.owner_epoch();
		dev0.axis(rx, 32767);
		dev1.axis(rx, -32768);
		stick_tick();
		dev0.detach();
		auto [gone, still] = stick_tick();
		check(!gone.evade && !gone.right && still.evade && still.left, "unplug clears one evade without dropping its rival");
		dev1.axis(rx, 0);
		check(!gone.left_punch && p0.waiting() && still.left_punch && p1.owner_epoch() == epoch,
		      "dropped seat clears alone while the other keeps fighting");
		check(!seats.player(0).connected() && seats.player(1).connected(), "held Start on spare is ignored");
		extra.button(start, false);
		extra.button(y, false);
		tick();
		extra.axis(rt, 32767);
		extra.button(start, true);
		auto [replace, playing] = tick();
		check(p0.number() == 3 && !p0.waiting() && !replace.right_punch && p0.blocker() == "Release RT" && playing.left_punch,
		      "reclaim with a held trigger cannot attack or change the other seat");
		extra.button(start, false);
		extra.axis(rt, -32768);
		extra.axis(SDL_CONTROLLER_AXIS_RIGHTY, -32768);
		check(!stick_tick().first.jump && !p0.ready(), "held up during replacement cannot jump");
		extra.axis(SDL_CONTROLLER_AXIS_RIGHTY, 0);
		stick_tick();
		stick_tick();
		extra.axis(SDL_CONTROLLER_AXIS_RIGHTY, -32768);
		check(stick_tick().first.jump, "fresh jump after claimant centres");
		extra.axis(SDL_CONTROLLER_AXIS_RIGHTY, 0);
		extra.button(a, true);
		tick();
		seats.focus(false);
		auto [paused0, paused1] = tick();
		check(!paused0.left_kick && !paused1.left_punch && !p0.raw().held && !p1.raw().held, "focus loss clears both streams");
		seats.focus(true);
		auto [return0, return1] = tick();
		check(!return0.left_kick && !return1.left_punch && !p0.ready() && !p1.ready(), "both seats need neutral after focus returns");
		extra.button(a, false);
		dev1.button(x, false);
		tick();
		extra.button(a, true);
		dev1.button(x, true);
		pump_seats();
		seats.take(0); // lost packet
		check(client1.receive(seats.take(1)), "other client receives its own interval");
		auto [gap, intact] = tick();
		check(!gap.left_kick && intact.left_punch && !p0.ready(), "gap suppresses a held control on only the affected seat");
		client1.lost();
		check(p1.waiting() && !p1.connected() && !p1.sample().ready, "channel timeout releases stale input immediately");
		auto [zero, reconnect] = tick();
		check(!reconnect.left_punch && !p1.ready(), "channel recovery cannot replay the prior hold");
		extra.button(a, false);
		dev1.button(x, false);
		tick();
		for (int i = 0; i < 140; ++i) {
			extra.button(a, i % 2 == 0);
			pump_seats();
		}
		auto overflow = seats.take(0);
		check(overflow.resync && !overflow.count && client0.receive(overflow) && !p0.sample().ready, "overflow discards the entire partial input batch");
	}
	for (int k : {0, 1}) {
		Device primary;
		pad::Seats seats(true, only_virtual);
		auto flush = [&] {
			SDL_Event e;
			while (SDL_PollEvent(&e)) seats.event(e);
			seats.poll();
		};
		flush();
		check(seats.pair_with_keyboard(k) && seats.keyboard(k) && seats.player(1 - k).connected() &&
		      !seats.use_keyboard(1 - k) && !seats.pair_with_keyboard(k), k ? "pad plus keyboard, one keyboard only" : "keyboard plus pad, one keyboard only");
		seats.player(1 - k).sample();
		primary.button(x, true);
		flush();
		game::Input keys;
		seats.player(1 - k).merge(seats.player(1 - k).sample(), keys);
		check(keys.left_punch && !seats.player(k).raw().held && seats.take(k).keyboard,
		      "direct pad sample never crosses into the designated keyboard seat");
		Device secondary;
		flush();
		secondary.button(start, true);
		flush();
		check(seats.keyboard(k) && !seats.player(k).connected(), "late pad cannot silently replace keyboard");
		secondary.button(start, false);
		flush();
		seats.prefer(k);
		secondary.button(start, true);
		flush();
		check(!seats.keyboard(k) && seats.player(k).number() == 2 && seats.player(1 - k).number() == 1,
		      "explicit preferred seat permits a fresh Start to replace keyboard");
		secondary.detach();
		flush();
		check(seats.use_keyboard(k) && !seats.player(k).waiting() && seats.player(1 - k).connected(), "keyboard reclaims dropped seat without disturbing partner");
	}
}

void lobby_changes() {
	constexpr int start = SDL_CONTROLLER_BUTTON_START;
	for (int keyboard : {0, 1}) {
		const int other = 1 - keyboard;
		Device original;
		pad::Seats seats(true, only_virtual);
		auto flush = [&] {
			SDL_Event e;
			while (SDL_PollEvent(&e)) seats.event(e);
			seats.poll();
		};
		flush();
		check(seats.pair_with_keyboard(keyboard) && !seats.vacate(keyboard) && !seats.vacate(other),
		      "voluntary lobby changes are disabled by default");
		seats.set_lobby(true);
		check(!seats.vacate(-1) && !seats.vacate(2), "invalid lobby seats are ignored");
		Device spare;
		flush();
		const auto before = seats.player(keyboard).owner_epoch();
		seats.prefer(keyboard);
		spare.button(b, true);
		flush();
		seats.cancel_preference(); // parent handles the lobby's Cancel
		seats.cancel_preference();
		spare.button(b, false);
		original.detach();
		flush();
		spare.button(start, true);
		flush();
		check(seats.keyboard(keyboard) && seats.player(keyboard).owner_epoch() == before &&
		      seats.player(other).number() == 2 && !seats.player(other).waiting(),
		      "cancelled switch cannot redirect a later spare Start away from the dropped seat");
		spare.button(start, false);
		flush();
		seats.player(other).sample();
		Device third;
		flush();
		seats.prefer(keyboard);
		seats.set_lobby(false);
		third.button(start, true);
		flush();
		check(seats.keyboard(keyboard) && !seats.vacate(other), "leaving lobby cancels preference and locks live assignments");
		seats.set_lobby(true);
		seats.focus(false);
		check(!seats.vacate(other) && !seats.vacate(keyboard), "inactive parent cannot release a seat");
		seats.focus(true);
		flush();
		check(seats.vacate(keyboard) && !seats.vacate(keyboard) && !seats.keyboard(keyboard), "keyboard can leave the lobby once");
		for (int i = 0; i < 10; ++i) flush();
		check(!seats.player(keyboard).connected() && !seats.player(keyboard).waiting(), "held spare Start does not fill voluntary vacancy");
		third.button(start, false);
		flush();
		third.button(start, true);
		flush();
		check(seats.player(keyboard).number() == 3 && !seats.player(keyboard).sample().ready, "spare rearmed by release and fresh Start");
		third.button(start, false);
		flush();
		seats.player(keyboard).sample();
		seats.player(other).sample();
		auto partner_epoch = seats.player(keyboard).owner_epoch();
		auto &p = seats.player(other);
		pad::SeatClient client(other);
		client.receive(seats.take(other));
		client.player().sample();
		third.button(x, true);
		spare.button(start, true);
		spare.axis(rt, 32767);
		flush();
		client.receive(seats.take(other));
		check(client.player().sample().trigger(true), "receiver sees held input before voluntary change");
		auto epoch = p.owner_epoch();
		check(seats.vacate(other) && p.owner_epoch() == epoch + 1 && !p.waiting() && !p.connected(), "pad vacates without simulating an unplug");
		flush();
		auto empty = seats.take(other);
		check(empty.resync && !empty.buttons && !empty.count && !empty.number && client.receive(empty) &&
		      !client.player().connected() && !client.player().sample().trigger(true), "vacancy flushes all pending inputs through the existing packet");
		auto &partner = seats.player(keyboard);
		check(partner.owner_epoch() == partner_epoch && partner.sample().down(x), "vacating a pad preserves the partner's held action");
		flush();
		check(!p.connected(), "former owner cannot reclaim with held Start");
		spare.button(start, false);
		flush();
		spare.button(start, true);
		flush();
		auto fresh = p.sample();
		check(p.number() == 2 && !fresh.ready && !fresh.hit(start) && !fresh.exit_fight, "former owner can return only on a fresh consumed Start");
		spare.button(start, false);
		flush();
		check(!p.sample().ready && p.blocker() == "Release RT", "new owner still requires neutral after lobby claim");
		spare.axis(rt, -32768);
		flush();
		p.sample();
		check(p.sample().ready && seats.vacate(other) && seats.use_keyboard(other), "keyboard can explicitly claim a freed pad slot");
	}
}

// Compare real SDL event delivery against an identical sequence that
// deliberately discards changes before Gamepad sees them. Open only
// the test joystick. SDL controller triggers and joystick axes differ.
void polling_vs_events() {
	Device dev;
	pad::Gamepad pad(true, only_virtual);
	pump(pad);
	SDL_GameController *direct = nullptr;
	for (int i = 0; i < SDL_NumJoysticks(); ++i)
		if (only_virtual(i) && SDL_JoystickGetDeviceInstanceID(i) == dev.id) direct = SDL_GameControllerOpen(i);
	if (!direct) throw std::runtime_error(SDL_GetError());
	int downs = 0, ups = 0, trigger_changes = 0;
	auto update = [&](bool deliver) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if ((e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) && e.cbutton.which == dev.id) {
				if (e.type == SDL_CONTROLLERBUTTONDOWN) ++downs;
				else ++ups;
			}
			if (e.type == SDL_CONTROLLERAXISMOTION && e.caxis.which == dev.id && (e.caxis.axis == lt || e.caxis.axis == rt))
				++trigger_changes;
			if (deliver) pad.event(e);
		}
	};
	pad.sample();
	for (bool deliver : {true, false}) {
		downs = ups = trigger_changes = 0;
		bool digital = true;
		for (int key : {a,b,x,y,int(SDL_CONTROLLER_BUTTON_LEFTSHOULDER),int(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER),
		                int(SDL_CONTROLLER_BUTTON_START),int(SDL_CONTROLLER_BUTTON_BACK),up,down,
		                int(SDL_CONTROLLER_BUTTON_DPAD_LEFT),int(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)}) {
			for (bool pressed : {true, false}) {
				dev.button(key, pressed);
				update(deliver);
				auto direct_value = bool(SDL_GameControllerGetButton(direct, SDL_GameControllerButton(key)));
				auto f = pad.sample();
				digital &= direct_value == pressed && pad.raw().down(key) == pressed && f.ready && f.down(key) == pressed &&
				           f.hit(key) == pressed && !pad.sample().hit(key);
			}
		}
		check(digital && downs == 12 && ups == 12, deliver ? "SDL events and direct levels agree for twelve digital controls" :
		      "polling alone recovers all twelve held button edges and releases");
		bool axes = true;
		for (int trigger : {lt, rt}) {
			bool held = false;
			for (int v : {-32768, -16384, -8000, 0, 24000, 32767, -8000, -16384, -24000, -32768}) {
				dev.axis(trigger, v);
				update(deliver);
				int value = SDL_GameControllerGetAxis(direct, SDL_GameControllerAxis(trigger));
				held = value >= (held ? 8192 : 14746);
				auto raw = pad.raw();
				auto f = pad.sample();
				game::Input keys;
				pad.merge(f, keys);
				axes &= raw.raw[trigger] == value && f.raw[trigger] == value && f.trigger(trigger == rt) == held &&
				        keys.left_punch == (trigger == lt && held) && keys.right_punch == (trigger == rt && held);
			}
		}
		printf("SDL %s digital %d/%d trigger events %d\n", deliver ? "event+poll" : "poll-only", downs, ups, trigger_changes);
		check(axes && trigger_changes >= 12, deliver ? "LT and RT levels match SDL with independent press and release" :
		      "both triggers preserve hysteresis with event delivery withheld");
		dev.button(x, true);
		update(deliver);
		dev.button(x, false);
		update(deliver);
		check(pad.sample().hit(x) == deliver, deliver ? "events preserve a complete between-sample tap" :
		      "polling alone cannot infer a tap between samples");
	}
	focus(pad, false);
	focus(pad, true);
	dev.axis(lt, 0);
	update(true);
	pad.sample();
	pad.sample();
	int mid = SDL_GameControllerGetAxis(direct, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
	printf("SDL virtual LT joystick 0 maps to %d, reason %s\n", mid, pad.blocker().c_str());
	check(mid > 14746 && !pad.ready() && pad.blocker() == "Release LT", "centred virtual joystick trigger can block initial neutral at half travel");
	dev.button(y, true);
	update(true);
	auto blocked = pad.sample();
	check(blocked.can_edit && blocked.hit(y) && !blocked.ready && pad.raw().down(y),
	      "digital editor stays available while the left trigger blocks combat");
	dev.button(y, false);
	dev.axis(lt, -32768);
	update(false);
	pad.sample();
	check(pad.sample().ready && !pad.raw().trigger(false), "polling clears a missing trigger release event");
	SDL_GameControllerClose(direct);
}

void environment(const char *key, const char *value) {
#ifdef _WIN32
	if (_putenv_s(key, value) != 0) throw std::runtime_error("test environment");
#else
	if (setenv(key, value, 1) != 0) throw std::runtime_error("test environment");
#endif
}

void seat_startup_checks(const pad::Bindings &saved) {
	const auto standard = pad::Bindings{}.layout();
	const auto trigger = pad::Calibration::TriggerEnter;
	environment("OPENBG_PAD_BINDINGS", "x=jump");
	environment("OPENBG_PAD_PROFILE", "1");
	pad::SeatPacket packet;
	packet.sequence = packet.focused = packet.generation = packet.number = 1;
	pad::SeatClient plain(0);
	check(plain.receive(packet) && plain.player().bindings.layout() == standard &&
	      plain.player().profile_notice().empty(), "ordinary seat ignores the process launch settings");

	pad::SeatClient client(1);
	client.enable_startup_config();
	auto &p = client.player();
	check(!client.receive(packet) && p.bindings.layout() == standard && !p.device_calibration(),
	      "wrong seat cannot consume pending startup settings");
	packet.seat = 1;
	packet.version = 2;
	check(!client.receive(packet) && p.profile_notice().empty(), "invalid packet cannot select a startup slot");
	packet.version = 1;
	packet.buttons = 1u << x;
	packet.axes[rt] = 17000; // Between the default 45% and the saved 61%.
	check(client.receive(packet) && p.device_calibration() && !p.raw().trigger(true) &&
	      p.bindings.calibration.percent(trigger) == 61 && !p.sample().ready && !p.ready(),
	      "launch calibration applies before the first sample and held X cannot arm");
	const auto overridden = p.bindings.layout();
	environment("OPENBG_PAD_BINDINGS", "split");
	auto send = [&] { ++packet.sequence; return client.receive(packet); };
	packet.buttons = 0;
	check(send() && !p.sample().ready && p.ready(), "saved threshold allows neutral without an accidental trigger");
	packet.buttons = 1u << x;
	game::Input keys{};
	check(send(), "accept fresh press after startup");
	p.merge(p.sample(), keys);
	check(keys.jump && !keys.left_punch && p.bindings.layout() == overridden,
	      "child launch mapping overrides saved layout and is not read on every frame");
	client.enable_startup_config();
	++packet.generation; // Same session number must still respect a new ownership generation.
	check(send() && !p.device_calibration() && p.bindings.layout() == overridden &&
	      p.bindings.calibration.percent(trigger) == 45 && p.raw().trigger(true) && !p.sample().ready,
	      "later opt-in cannot rearm startup or pass calibration to a replacement");
	client.lost();
	packet.number = 3;
	check(send() && !p.device_calibration() && p.bindings.layout() == overridden,
	      "transport recovery never reloads launch calibration");

	environment("OPENBG_PAD_BINDINGS", "");
	for (int kind = 0; kind < 3; ++kind) {
		pad::SeatClient guest(0);
		guest.enable_startup_config();
		auto &g = guest.player();
		pad::SeatPacket first;
		first.sequence = first.focused = 1;
		first.keyboard = kind == 0;
		first.waiting = kind == 1;
		check(guest.receive(first) && guest.keyboard() == bool(first.keyboard) && g.bindings.layout() == saved.layout() &&
		      !g.device_calibration() && g.profile_notice().find("skipped") != std::string::npos,
		      "keyboard, waiting or empty seat loads layout only");
		first.keyboard = first.waiting = 0;
		first.number = first.generation = 1;
		++first.sequence;
		check(guest.receive(first) && !g.device_calibration() && g.bindings.calibration.percent(trigger) == 45 &&
		      g.bindings.layout() == saved.layout(), "a later pad cannot inherit a skipped calibration");
	}
	pad::SeatClient selected(1);
	selected.enable_startup_config();
	packet.focused = 0;
	check(selected.receive(packet) && selected.player().device_calibration() &&
	      selected.player().bindings.layout() == saved.layout() && !selected.player().sample().ready,
	      "known pad can load its slot while unfocused without arming");
	environment("OPENBG_PAD_PROFILE", "3");
	pad::SeatClient corrupt(1);
	corrupt.enable_startup_config();
	check(corrupt.receive(packet) && corrupt.player().bindings.layout() == standard &&
	      !corrupt.player().device_calibration() && corrupt.player().profile_notice().find("unavailable") != std::string::npos,
	      "damaged startup slot leaves remote controls at defaults");
	environment("OPENBG_PAD_PROFILE", "");
	environment("OPENBG_PAD_BINDINGS", "split");
	pad::SeatClient mapping(1);
	mapping.enable_startup_config();
	check(mapping.receive(packet) && mapping.player().bindings.layout() == saved.layout() &&
	      !mapping.player().device_calibration(), "standalone launch mapping works without a profile");
	environment("OPENBG_PAD_BINDINGS", "");
}

void profile_checks() {
	namespace fs = std::filesystem;
	using Store = pad::Profiles;
	using Cal = pad::Calibration;
	Store store;
	store.refresh();
	check(!store.enabled() && !store.save(0, Store::Both, "PLAYER", {}), "session default cannot write a file");
	auto dir = fs::temp_directory_path() / ("openbg-profile-test-" + std::to_string(SDL_GetPerformanceCounter()));
	if (!fs::create_directory(dir)) throw std::runtime_error("test directory");
#ifdef _WIN32
	if (_wputenv_s(L"OPENBG_PROFILE_DIR", dir.c_str())) throw std::runtime_error("profile test environment");
#else
	environment("OPENBG_PROFILE_DIR", dir.c_str());
#endif
	const auto slots = dir / "Gamepads";
	auto path = [&](int n) { return slots / ("slot-" + std::to_string(n) + ".txt"); };
	auto read = [](const fs::path &file) {
		std::ifstream in(file, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), {});
	};
	std::ofstream(dir / "registry.txt", std::ios::binary) << "career sentinel";
	store.refresh();
	check(store.enabled() && !fs::exists(slots), "browsing a new profile directory leaves it untouched");
	pad::Bindings worn = pad::Bindings::split();
	worn.calibration.adjust(Cal::StickEnter, 14);
	worn.calibration.adjust(Cal::TriggerEnter, 16);
	worn.calibration.adjust(Cal::CursorDead, 6);
	check(!store.save(0, Store::Both, "../BAD", worn) && !store.save(4, Store::Both, "BAD", worn) &&
	      !store.save(0, Store::Layout, "ONLY", worn), "reject invalid names, slots and incomplete first writes");
	check(store.save(0, Store::Both, "BLUE", worn), "save Split with controller-specific thresholds");
	Store restored;
	restored.refresh();
	auto saved = restored.startup("1");
	check(saved && saved->name == "BLUE" && saved->bindings.layout() == worn.layout() &&
	      saved->bindings.calibration.percent(Cal::TriggerEnter) == 61 && !restored.startup("-1") &&
	      !restored.startup("01") && !restored.startup("5"), "fresh store reads the exact slot and validates launch selection");
	pad::Bindings draft;
	check(restored.load(0, Store::Layout, draft) && draft.layout() == worn.layout() && draft.calibration.percent(2) == 45,
	      "loading a layout alone preserves current calibration");
	draft = {};
	check(restored.load(0, Store::Tuning, draft) && draft.layout() != worn.layout() && draft.calibration.percent(2) == 61,
	      "loading calibration alone preserves the current layout");
	pad::Bindings custom;
	custom.configure("x=jump,y=none,lb=duck,rs=rp");
	check(store.save(0, Store::Layout, "BLUE", custom) && store.slot(0).bindings.calibration.percent(2) == 61,
	      "saving a different layout cannot replace saved calibration");
	auto previous = read(path(1));
	check(!restored.save(0, Store::Both, "STALE", worn) && read(path(1)) == previous, "a concurrent update invalidates an old confirmation");
	auto lock = slots / "slot-1.txt.saving";
	fs::create_directory(lock);
	check(!store.save(0, Store::Both, "BUSY", worn) && read(path(1)) == previous, "an unavailable write location preserves the prior slot");
	fs::remove(lock);
	check(store.save(0, Store::Tuning, "BLUE", {}) && store.slot(0).bindings.layout() == custom.layout() &&
	      store.slot(0).bindings.calibration.percent(2) == 45, "calibration-only save preserves custom button assignments");
	check(store.save(0, Store::Both, "BLUE", worn), "explicit full overwrite");
	for (auto bad : {std::string("OpenBG-Pad 2\nNEWER\n"), std::string(512, 'A'), previous + "extra",
	                 "OpenBG-Pad 1\nSLOT\n" + worn.layout() + "\n48 46 45 25 24\n",
	                 "OpenBG-Pad 1\nSLOT\n" + worn.layout() + "\n48 32 45 25 90\n",
	                 std::string("OpenBG-Pad 1\nSLOT\nx=jump\n48 32 45 25 24\n")}) {
		std::ofstream(path(3), std::ios::binary) << bad;
		store.refresh();
		auto candidate = custom;
		check(store.slot(2).invalid && !store.load(2, Store::Both, candidate) && candidate.layout() == custom.layout() &&
		      !store.save(2, Store::Both, "REPLACE", worn) && read(path(3)) == bad,
		      "damaged, incomplete or newer slot neither applies nor overwrites");
	}
	seat_startup_checks(worn);
	const auto pairs = pad::Bindings::pairs();
	check(store.save(3, Store::Both, "PAIRS", pairs), "save Pairs to a separate slot");
	store.refresh();
	check(store.slot(3).bindings.layout() == pairs.layout() && store.slot(0).bindings.layout() == worn.layout(),
	      "paired and legacy slots round trip independently");
	environment("OPENBG_PAD_DEFAULT", "pairs");
	{
		pad::Gamepad plain(true, only_virtual);
		check(plain.bindings.layout() == pairs.layout(), "launcher preference applies to unconfigured controllers");
		environment("OPENBG_PAD_BINDINGS", "x=jump");
		pad::Gamepad mapped(true, only_virtual);
		check(mapped.bindings.buttons_for(&game::Input::left_punch) == "LT" &&
		      mapped.bindings.buttons_for(&game::Input::right_punch) == "Y/RT",
		      "partial custom remap preserves the previous trigger defaults");
		environment("OPENBG_PAD_BINDINGS", "");
		environment("OPENBG_PAD_PROFILE", "1");
		pad::Gamepad chosen(true, only_virtual);
		check(chosen.bindings.layout() == worn.layout(), "old startup slot wins over Pairs preference");
	}
	environment("OPENBG_PAD_DEFAULT", "");
	environment("OPENBG_PAD_PROFILE", "1");
	{
		pad::Gamepad early(true, only_virtual);
		Device guest;
		pump(early);
		check(early.connected() && early.bindings.layout() == worn.layout() && early.bindings.calibration.percent(2) == 45 &&
		      !early.device_calibration() && early.profile_notice().find("skipped") != std::string::npos,
		      "no pad at launch applies only layout and protects a late guest");
	}
	{
		Device first;
		environment("OPENBG_PAD_BINDINGS", "x=jump");
		pad::Gamepad selected(true, only_virtual);
		pump(selected);
		check(selected.device_calibration() && selected.bindings.calibration.percent(2) == 61 &&
		      selected.bindings.buttons_for(&game::Input::jump).find("X") != std::string::npos, "explicit launch mapping wins while attached calibration loads");
		environment("OPENBG_PAD_BINDINGS", "");
		environment("OPENBG_PAD_PROFILE", "");
	}
	{
		Device device;
		pad::Gamepad player(true, only_virtual);
		game::World world(dir, [](const std::string &) { return false; });
		AppManager app(world);
		auto page = std::make_shared<Page>();
		app.current = page;
		page->add("Single Player", 0.2f);
		app.transition_state = 0;
		pad::Menu menu;
		auto tick = [&] {
			pump(player);
			menu.tick(player, app, 20);
		};
		auto press = [&](int button) {
			device.button(button, true);
			tick();
			device.button(button, false);
			tick();
		};
		auto shows = [&](std::string text) {
			std::vector<DrawItem> items;
			menu.paint(items, 800, 600);
			for (const auto &item : items) if (item.text.find(text) != std::string::npos) return true;
			return false;
		};
		constexpr int lb = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
		tick();
		tick();
		check(!player.device_calibration() && player.bindings.layout() != worn.layout(), "existing files alone never enable a profile");
		press(y);
		press(y);
		press(lb);
		auto labeled = [&](const std::string &active) {
			std::vector<DrawItem> items;
			menu.paint(items, 800, 600);
			int count = 0;
			for (const auto &item : items) {
				if (item.text.find_first_of("<>") != std::string::npos) return false;
				if (item.text != "Both" && item.text != "Layout only" && item.text != "Calibration only") continue;
				if ((item.text == active) != (item.rgba[0] < 0.5f)) return false;
				++count;
			}
			return count == 3;
		};
		check(labeled("Both"), "profile selector names all choices without directional glyphs");
		press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
		check(labeled("Layout only"), "layout-only label independently highlights");
		press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
		check(labeled("Calibration only"), "calibration-only label independently highlights");
		press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
		check(labeled("Both"), "profile labels wrap back to Both");
		press(down);
		press(x);
		press(y);
		press(a);
		check(shows("Choose a name first.") && !fs::exists(path(2)), "empty name stays in review and cannot write");
		press(up);
		press(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
		press(up);
		press(up);
		press(a);
		check(shows("Save AB?") && !fs::exists(path(2)), "pad-only naming requires review before writing");
		press(a);
		check(shows("Saved.") && fs::exists(path(2)), "explicit save writes the reviewed name");
		press(b);
		press(b);
		tick();
		store.refresh();
		check(store.slot(1).name == "AB" && store.slot(1).bindings.layout() == worn.layout() &&
		      player.bindings.layout() != worn.layout(), "cancel after save leaves the file and current player intact");
		press(y);
		press(lb);
		press(up);
		press(a);
		check(shows("BLUE") && !player.device_calibration(), "loading Both updates only the draft");
		press(a);
		tick();
		check(player.device_calibration() && player.bindings.calibration.percent(2) == 61 && player.bindings.layout() == worn.layout(),
		      "apply activates the saved layout and current-device thresholds");
		press(y);
		press(lb);
		press(a);
		press(lb);
		press(x);
		press(a);
		auto file = read(path(1));
		check(shows("Replace BLUE"), "occupied slot requires an overwrite confirmation");
		Device replacement;
		replacement.axis(rt, 32767);
		tick();
		device.detach();
		tick();
		check(!menu.editing() && player.waiting() && !player.device_calibration() && player.bindings.layout() == worn.layout() &&
		      player.bindings.calibration.percent(2) == 45, "disconnect cancels stale editor and thresholds, retaining the applied layout");
		replacement.button(SDL_CONTROLLER_BUTTON_START, true);
		tick();
		replacement.button(SDL_CONTROLLER_BUTTON_START, false);
		tick();
		check(!player.ready() && player.blocker() == "Release RT" && !page->clicks && read(path(1)) == file,
		      "identical replacement cannot use held trigger or confirm an old save");
		replacement.axis(rt, -32768);
		tick();
		tick();
		check(player.ready() && shows("Controller changed.") && !menu.editing(), "replacement shows calibration reset and requires neutral");
	}
	check(read(dir / "registry.txt") == "career sentinel", "controller storage leaves career settings untouched");
	{
		pad::SeatClient client(0);
		pad::SeatPacket packet;
		packet.number = packet.focused = 1;
		auto send = [&] { ++packet.sequence; return client.receive(packet); };
		send();
		auto &p = client.player();
		p.apply(worn, true);
		packet.focused = 0;
		send();
		packet.focused = 1;
		send();
		++packet.sequence;
		send();
		check(p.device_calibration() && p.bindings.calibration.percent(2) == 61, "focus and a missing packet retain calibration on the same seat owner");
		packet.number = 2;
		++packet.generation;
		send();
		check(!p.device_calibration() && p.bindings.calibration.percent(2) == 45 && p.bindings.layout() == worn.layout(),
		      "remote owner changes reset only the hardware calibration");
	}
	for (int n = 1; n <= Store::count; ++n) fs::remove(path(n));
	fs::remove(slots);
	fs::remove(dir / "registry.txt");
	fs::remove(dir);
	environment("OPENBG_PROFILE_DIR", "");
}

void run(const char *data) {
	environment("OPENBG_GAMEPAD", "1");
	environment("OPENBG_PAD_DEFAULT", "");
	environment("OPENBG_PAD_BINDINGS", "");
	environment("OPENBG_PAD_PROFILE", "");
	environment("OPENBG_PROFILE_DIR", "");
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
	if (SDL_Init(SDL_INIT_EVENTS) != 0) throw std::runtime_error(SDL_GetError());
	pad::Gamepad disabled(false, only_virtual);
	check(!SDL_WasInit(SDL_INIT_GAMECONTROLLER), "disabled path avoids controller initialization");
	pad::Gamepad pad(true, only_virtual);
	check(!pad.connected(), "no controller");
	Device first;
	glance_math();
	turn_glance();
	combat(pad, first);
	pairs(pad, first);
	right_stick_moves(pad, first);
	continuous_preview(pad, first);
	glance_transition(pad, first);
	glance_menu(pad, first);
	practice_trial(pad, first);
	camera_commands(pad, first);
	if (data) moves(pad, first, data);
	setup_navigation(pad, first);
	menus(pad, first);
	pointer_handoff(pad, first);
	Device second;
	claims(pad, first, second);
	pad.configure("split");
	pad.bindings.calibration.adjust(pad::Calibration::CursorDead, 4);
	second.button(y, true);
	pump(pad);
	check(!pad.sample().down(y), "second pad cannot steer player one");
	first.button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true);
	first.button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, true);
	first.axis(lx, 26000);
	first.axis(SDL_CONTROLLER_AXIS_RIGHTX, 26000);
	pump(pad);
	game::Input before;
	auto held_turn = pad.sample();
	pad.merge(held_turn, before);
	check(before.left_punch && before.right_punch && before.right && pad::look(held_turn).x > 0, "active chord, turn and pan before disconnect");
	first.detach();
	pump(pad);
	auto lost = pad.sample();
	game::Input cleared;
	pad.merge(lost, cleared);
	check(pad.waiting() && !pad.connected() && pad.available() == 1 && !lost.ready, "unplug waits for a claim instead of silently switching");
	check(!cleared.left_punch && !cleared.right_punch && !cleared.right && !pad::look(lost).ready, "unplug clears chord, turn and pan");
	second.button(y, false);
	pump(pad);
	pad.sample();
	second.button(y, true);
	pump(pad);
	check(!pad.sample(true, nullptr, true).can_edit && pad.waiting(), "Y cannot bypass the disconnect decision");
	second.button(y, false);
	second.button(SDL_CONTROLLER_BUTTON_START, true);
	pump(pad);
	auto claimed = pad.sample();
	check(pad.number() == 2 && !pad.waiting() && !claimed.ready && !claimed.hit(SDL_CONTROLLER_BUTTON_START), "replacement Start consumed");
	second.button(SDL_CONTROLLER_BUTTON_START, false);
	pump(pad);
	pad.sample();
	second.button(y, true);
	pump(pad);
	check(pad.sample().hit(y), "replacement controller takes over");
	check(pad.bindings.buttons_for(&game::Input::left_kick) == "LT" &&
	      pad.bindings.calibration.percent(pad::Calibration::CursorDead) == 28,
	      "session layout and calibration follow the player to a replacement device");
	second.axis(rt, 32767);
	second.axis(SDL_CONTROLLER_AXIS_RIGHTX, 28500);
	pump(pad);
	auto held = pad.sample();
	check(held.trigger(true) && pad::look(held).x > 0, "trigger and pan active before disconnect");
	second.detach();
	pump(pad);
	auto unplugged = pad.sample();
	check(!pad.connected() && !unplugged.ready && !pad::look(unplugged).ready && !unplugged.trigger(true),
	      "unplug releases pan, modifier and controls");
	Device third;
	third.button(SDL_CONTROLLER_BUTTON_START, true);
	third.axis(rt, 32767);
	third.axis(SDL_CONTROLLER_AXIS_RIGHTX, 28500);
	pump(pad);
	pad.sample();
	game::Input inactive;
	auto blocked = pad.sample();
	pad.merge(blocked, inactive);
	check(pad.waiting() && !inactive.right_kick && !pad::look(blocked).ready, "held Start on reconnect cannot claim, steer or kick");
	third.button(SDL_CONTROLLER_BUTTON_START, false);
	pump(pad);
	pad.poll();
	third.button(SDL_CONTROLLER_BUTTON_START, true);
	pump(pad);
	pad.poll();
	check(!pad.waiting() && pad.number() == 3 && pad.releasing(), "claim accepted while match is suspended");
	third.button(SDL_CONTROLLER_BUTTON_START, false);
	pump(pad);
	auto after = pad.sample();
	check(!after.ready && !after.exit_fight && !pad::look(after).ready && pad.blocker() == "Release RT",
	      "fresh claim consumes Start and blocks held trigger and camera");
	third.axis(rt, -32768);
	third.axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
	pump(pad);
	pad.sample();
	check(pad.sample().ready, "reconnect after all pads removed");
	third.detach();
	pump(pad);
	auto epoch = pad.owner_epoch();
	check(pad.waiting() && !pad.available(), "zero remaining devices still requires an explicit choice");
	pad.use_keyboard();
	pad.use_keyboard();
	check(!pad.waiting() && !pad.connected() && pad.owner_epoch() == epoch + 1, "keyboard choice resolves once");
	Device fourth;
	pump(pad);
	pad.sample();
	check(pad.available() == 1 && !pad.connected(), "new pad does not take over a keyboard choice");
	focus(pad, false);
	fourth.button(SDL_CONTROLLER_BUTTON_START, true);
	pump(pad);
	focus(pad, true);
	pad.sample();
	check(!pad.connected(), "held Start across focus change is ignored");
	fourth.button(SDL_CONTROLLER_BUTTON_START, false);
	pump(pad);
	pad.sample();
	fourth.button(SDL_CONTROLLER_BUTTON_START, true);
	pump(pad);
	pad.use_keyboard();
	check(pad.number() == 4 && !pad.sample().ready, "fresh Start after keyboard claims the late controller");
	fourth.detach();
	pump(pad);
	multiple_at_launch();
	two_players();
	lobby_changes();
	polling_vs_events();
	profile_checks();
}

}  // namespace

int main(int argc, char **argv) {
	try {
		run(argc > 1 ? argv[1] : nullptr);
	} catch (const std::exception &e) {
		fprintf(stderr, "gamepad test error: %s\n", e.what());
		++failures;
	}
	SDL_Quit();
	printf("%d failures\n", failures);
	return failures != 0;
}
#else
int main(int, char **) {
	printf("SDL 2.0.14 or newer needed for virtual controller tests\n");
	return 77;
}
#endif
