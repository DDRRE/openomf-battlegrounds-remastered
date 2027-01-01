// World behaviour on objects made in the test, without game data (an empty data folder).
#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "de/objects_model.h"
#include "de/contents.h"
#include "game/forces.h"
#include "game/particles.h"
#include "game/replay.h"
#include "game/session.h"
#include "game/runtime.h"

namespace {

int failures = 0;
void check(bool ok, const char *what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) ++failures;
}

void set_float(game::World &w, const game::GameObject *holder, const std::string &name, float f) {
	uint32_t bits;
	memcpy(&bits, &f, 4);
	w.values[holder][name].bits = bits;
}

// World::held_value: the value a light's reference reads (the super fireball's ExplosionActor
// reading the fireball's LightColorModulate after it is detached).
void test_primary_colour(game::World &w) {
	static vm::ScriptClass cls = [] {
		vm::ScriptClass script;
		script.code.classes.push_back({"COMF2Fighter", 0});
		script.code.classes.push_back({"CFaction", 0});
		script.code.intrinsics.push_back({0, "GetColor(int,class CColorRGBA)"});
		script.code.intrinsics.push_back({1, "GetColor(int,class CColorRGBA)"});
		return script;
	}();
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cls = &cls;
	method.cm = &compiled;
	vm::Instance instance{};
	auto &mem = w.memory();
	vm::Executor exec(mem, w, instance, 4096);
	exec.start(method);
	const uint32_t args = mem.alloc(12);
	const uint32_t out = mem.alloc(16);
	game::Pilot pilot;
	pilot.colours[0] = {0.2f, 0.4f, 0.6f};
	auto *fighter = w.create_child(nullptr, "Fighter", "Actor");
	fighter->fighter = true;
	fighter->pilot = &pilot;
	auto *faction = w.create_child(nullptr, "Faction", "Actor");
	auto colour = [&](uint32_t intrinsic, game::GameObject *object) {
		mem.set<uint32_t>(args, object->handle);
		mem.set<int32_t>(args + 4, 2);
		mem.set<uint32_t>(args + 8, out);
		mem.set<float>(out + 12, 0.5f);
		w.intrinsic(exec, intrinsic, args);
		return std::array{mem.get<float>(out), mem.get<float>(out + 4), mem.get<float>(out + 8), mem.get<float>(out + 12)};
	};
	check(colour(0, fighter) == std::array{0.2f, 0.4f, 0.6f, 1.f}, "fighter GetColor writes opaque primary regardless of requested slot");
	check(colour(1, faction) == std::array{1.f, 1.f, 1.f, 1.f}, "faction GetColor uses opaque white without a colour");
	w.destroy(fighter);
	w.destroy(faction);
}

void test_instance_colour(game::World &w) {
	static const int file_tag = 0;
	const auto *file = reinterpret_cast<const de::ObjectsFile *>(&file_tag);
	auto *left = w.create_child(nullptr, "Left", "Actor");
	auto *right = w.create_child(nullptr, "Right", "Actor");
	for (auto *holder : {left, right}) {
		auto *value = w.create_child(holder, "TeamColor", "Value\\RGBA");
		value->file = file;
		value->index = 7;
	}
	de::ColorValue beam;
	beam.color = std::make_shared<de::ColorValue>();
	beam.color->object = {file, 7};
	beam.alpha = std::make_shared<de::FloatValue>();
	beam.alpha->value = 0.25f;
	auto *detached = w.create_child(nullptr, "Beam", "Actor");
	detached->detached_from = left;

	static vm::ScriptClass cls = [] {
		vm::ScriptClass script;
		script.code.classes.push_back({"CObject", 0});
		script.code.intrinsics.push_back({0, "SetRGBAValue(string,class CColorRGBA)"});
		return script;
	}();
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cls = &cls;
	method.cm = &compiled;
	vm::Instance instance{};
	auto &mem = w.memory();
	vm::Executor exec(mem, w, instance, 4096);
	exec.start(method);
	const uint32_t args = mem.alloc(12);
	const uint32_t input = mem.alloc(16);
	mem.set<uint32_t>(args, left->handle);
	mem.set<uint32_t>(args + 4, w.string("TeamColor"));
	mem.set<uint32_t>(args + 8, input);
	mem.set<float>(input, 0.25f);
	mem.set<float>(input + 4, 0.5f);
	mem.set<float>(input + 8, 1.f);
	mem.set<float>(input + 12, 0.5f);
	w.intrinsic(exec, 0, args);
	const auto changed = w.bound_colour(detached, beam);
	check(changed && changed->eval(0) == std::array{0.25f, 0.5f, 1.f, 0.125f}, "instance colour keeps the authored alpha modulator through detachment");
	check(!w.bound_colour(right, beam), "instance colour does not leak to a copy of the same data value");
	check(beam.eval(0) == std::array{1.f, 1.f, 1.f, 0.25f}, "instance colour does not mutate the cached source");
	mem.set<uint32_t>(args + 8, 0);
	w.intrinsic(exec, 0, args);
	const auto after_null = w.bound_colour(detached, beam);
	check(changed && after_null && after_null->eval(0) == changed->eval(0),
	      "a null RGBA value does not alter a previous override");

	auto *wrong = w.create_child(left, "ColourCurve", "Value\\FLOAT");
	wrong->file = file;
	wrong->index = 8;
	de::ColorValue wrong_colour;
	wrong_colour.object = {file, 8};
	mem.set<uint32_t>(args + 4, w.string("ColourCurve"));
	mem.set<uint32_t>(args + 8, input);
	w.intrinsic(exec, 0, args);
	check(!w.bound_colour(left, wrong_colour), "SetRGBAValue ignores a child of another value type");
	mem.set<uint32_t>(args + 4, w.string("AbsentColour"));
	w.intrinsic(exec, 0, args);
	auto *later = w.create_child(left, "AbsentColour", "Value\\RGBA");
	later->file = file;
	later->index = 9;
	de::ColorValue later_colour;
	later_colour.object = {file, 9};
	check(!w.bound_colour(left, later_colour), "a missing RGBA child does not leave a stale override");

	w.destroy(left);
	check(!w.bound_colour(detached, beam), "instance colour is discarded with its holder");
	w.destroy(detached);
	w.destroy(right);
}

void test_held_value(game::World &w) {
	// A stand-in for the data file: held_value only compares file and index.
	static const int file_tag = 0;
	const auto *file = reinterpret_cast<const de::ObjectsFile *>(&file_tag);
	const de::ObjectRef ref{file, 7};

	game::GameObject *holder = w.create_child(nullptr, "Fireball", "Actor");
	game::GameObject *value = w.create_child(holder, "LightColorModulate", "Value\\Float");
	value->file = file, value->index = 7;
	game::GameObject *light = w.create_child(holder, "ExplosionActor", "Actor");
	set_float(w, holder, "LightColorModulate", 0.25f);

	auto v = w.held_value(light, ref);
	check(v && *v == 0.25f, "held_value: a child reads the value its parent holds");

	// SetParent(null), as the scripts detach it: the parent is the former owner.
	auto &ch = holder->children;
	ch.erase(std::remove(ch.begin(), ch.end(), light), ch.end());
	light->detached_from = holder;
	light->parent = nullptr;
	v = w.held_value(light, ref);
	check(v && *v == 0.25f, "held_value: once detached it still reads its former owner's value");

	set_float(w, holder, "LightColorModulate", 0.0f);
	v = w.held_value(light, ref);
	check(v && *v == 0.0f, "held_value: the former owner's fade reaches it");

	// A copy of the detached actor (NewCopy) has no former owner of its own.
	set_float(w, holder, "LightColorModulate", 0.5f);
	game::GameObject *copy = w.copy_tree(*light);
	check(copy && copy->detached_from == nullptr, "copy_tree: a copy does not inherit detached_from");
	check(copy && !w.held_value(copy, ref), "held_value: a copy does not reach the original's former owner");

	// The former owner destroyed: its value objects are gone, the reference reads 0.
	w.destroy(holder);
	v = w.held_value(light, ref);
	check(v && *v == 0.0f, "held_value: a destroyed former owner gives 0");

	// Nothing holds a value: the data's (nullopt).
	game::GameObject *loose = w.create_child(nullptr, "Loose", "Actor");
	check(!w.held_value(loose, ref), "held_value: no holder gives the data's value");

	// The walk stops: a detached_from cycle ends after 64 steps.
	game::GameObject *x = w.create_child(nullptr, "X", "Actor");
	game::GameObject *y = w.create_child(nullptr, "Y", "Actor");
	x->detached_from = y, y->detached_from = x;
	check(!w.held_value(x, ref), "held_value: a cycle of former owners ends");
}

// A method's instance locals are freed at the next tick (World::destroy_closed_instances), once,
// and their blocks come back zeroed; instances the engine keeps (members, natives') are not freed.
void test_paint_model(const std::filesystem::path &dir) {
	de::World data(dir);
	const auto file = de::new_guid();
	de::NewObject har{"Test Fighter", "Description\\Creature\\Fighter", de::new_guid()};
	de::NewObject model{"Model resource", "FighterModel", de::new_guid()};
	de::NewObject wrong{"Other resource", "Image", de::new_guid()};
	auto paint = [&](const char *name, const de::NewObject &ref, bool add_model) {
		de::ContentsWriter contents;
		auto chunk = contents.begin_chunk(1);
		contents.end_chunk(chunk);
		chunk = contents.begin_chunk(1);
		contents.guid(har.guid);
		auto resource = [&](const de::Guid &id) {
			contents.boolean(true);
			contents.u8(0x20);
			contents.guid(file);
			contents.guid(id);
		};
		resource(ref.guid);
		if (add_model) resource(model.guid);
		contents.end_chunk(chunk);
		return de::NewObject{name, "Description\\FighterModelDescription", de::new_guid(), contents.take()};
	};
	const auto good = paint("Good paint", model, false);
	const auto bad = paint("Wrong first resource", wrong, true);
	data.set_file("TestPaint", de::write_objects_file("TestPaint", file, {har, model, wrong, good, bad}));
	const auto fighter = data.by_guid(har.guid);
	const auto expected = data.by_guid(model.guid);
	const auto named = game::find_paint_model(data, fighter, "Good paint");
	const auto chosen = game::paint_model(data, data.by_guid(good.guid));
	check(expected && named.file == expected.file && named.index == expected.index,
	      "a named paint resolves to the actual FighterModel");
	check(expected && chosen.file == expected.file && chosen.index == expected.index,
	      "a selected paint resolves to the same resource as a named paint");
	check(!game::find_paint_model(data, fighter, "Unknown paint"), "unknown paint leaves the default selection");
	check(!game::find_paint_model(data, fighter, "Wrong first resource"),
	      "a paint whose first resource is not a FighterModel leaves the default selection");
}
void test_instance_reuse(game::World &w) {
	vm::Instance inst;
	vm::Executor ex(w.memory(), w, inst, 4096);
	auto &mem = w.memory();

	// An op 42 copy, destroyed as its frame ends: not reused within the tick, reused after it.
	uint32_t a = w.new_local_instance(ex, 0, 0);
	mem.set<uint32_t>(a, 0xdeadbeef);
	w.destroy_instance(ex, a);
	uint32_t b = w.new_local_instance(ex, 0, 0);
	check(b != a, "instances: a destroyed local is not reused within the tick");
	w.destroy_closed_instances();
	uint32_t c = w.new_local_instance(ex, 0, 0);
	check(c == a, "instances: after the tick its block is reused");
	check(mem.get<uint32_t>(c) == 0, "instances: a reused block comes back zeroed");

	// A SetupStack instance (new_instance), closed when its frame ends: freed too, arrays included.
	uint32_t d = w.new_instance(ex, 0, 3);
	w.close_instance(ex, d);
	w.destroy_closed_instances();
	check(w.new_instance(ex, 0, 3) == d, "instances: a closed SetupStack block (3 instances) is reused");

	// Closed and destroyed in one tick: freed once, so two new locals get two blocks.
	w.destroy_instance(ex, b);
	w.close_instance(ex, b);
	w.destroy_closed_instances();
	uint32_t e = w.new_local_instance(ex, 0, 0), f = w.new_local_instance(ex, 0, 0);
	check(e == b && f != b, "instances: a block closed twice is freed once");

	// An instance the engine made for itself (a member, a native's): never freed.
	uint32_t m = w.make_instance("CText", 1);
	w.close_instance(ex, m);
	w.destroy_closed_instances();
	check(w.new_local_instance(ex, 0, 0) != m, "instances: a member instance is not freed");
}

// scene_objects() and affectors() are reused until the scene can have changed (touch_scene):
// entering the scene, a new child and a destroyed one show at once.
void test_scene_lists(game::World &w) {
	auto has = [](const std::vector<game::GameObject *> &v, const game::GameObject *o) { return std::find(v.begin(), v.end(), o) != v.end(); };
	game::GameObject *root = w.create_child(nullptr, "Arena", "Actor");
	root->is_actor = true;
	check(!has(w.scene_objects(), root), "scene lists: an object not in the scene is not listed");
	w.enter_scene(root);
	check(has(w.scene_objects(), root), "scene lists: entering the scene shows at once");
	auto before = w.scene_objects();
	check(w.scene_objects() == before, "scene lists: asked again with nothing changed, the same list");

	game::GameObject *hit = w.create_child(root, "HitSphere", "Affector\\Sphere");
	hit->shape = game::GameObject::Shape::Sphere;
	hit->groups = 0x1;  // an affector in no group is never walked
	w.touch_scene();  // a shape set by hand, as the data's readers do before an object joins
	check(has(w.scene_objects(), hit), "scene lists: a new child shows at once");
	check(has(w.affectors(), hit), "scene lists: a new affector is listed");
	int walked = 0;
	w.walk_affectors(~0u, [&](game::GameObject *t, bool) { walked += t == hit; return true; });
	check(walked == 1, "scene lists: walk_affectors meets the new affector");

	w.destroy(hit);
	check(!has(w.scene_objects(), hit), "scene lists: a destroyed child is gone at once");
	check(!has(w.affectors(), hit), "scene lists: a destroyed affector is gone at once");
	walked = 0;
	w.walk_affectors(~0u, [&](game::GameObject *t, bool) { walked += t == hit; return true; });
	check(walked == 0, "scene lists: walk_affectors no longer meets it");
}

void test_remove_event_relays(game::World &w) {
	vm::ScriptClass cls;
	cls.code.classes.push_back({"CObject", 0});
	cls.code.classes.push_back({"CActor", 0});
	cls.code.classes.push_back({"CSession", 0});
	cls.code.intrinsics.push_back({0, "RemoveEventRelays(class CClassExecutorInstance,Method(class CEvent))"});
	cls.code.intrinsics.push_back({1, "RemoveEventRelays(class CClassExecutorInstance)"});
	cls.code.intrinsics.push_back({2, "RemoveEventRelays(class CClassExecutorInstance)"});
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cls = &cls;
	method.cm = &compiled;
	game::Brain caller, carrier, other;
	auto &mem = w.memory();
	caller.inst.handle = mem.alloc(4);
	carrier.inst.handle = mem.alloc(4);
	other.inst.handle = mem.alloc(4);
	vm::Executor exec(mem, w, caller.inst, 4096);
	exec.start(method);
	const uint32_t args = mem.alloc(12);
	auto *target = w.create_child(nullptr, "Ball carrier", "Actor");
	auto *separate = w.create_child(nullptr, "Other recipient", "Actor");
	w.relays[target] = {{&carrier, 9}, {&caller, 9}, {&carrier, 10}, {&other, 9}};
	w.relays[separate] = {{&carrier, 9}};
	auto remove = [&](uint32_t overload, uint32_t executor) {
		mem.set<uint32_t>(args, target->handle);
		mem.set<uint32_t>(args + 4, executor);
		mem.set<uint32_t>(args + 8, 9);
		w.intrinsic(exec, overload, args);
	};
	remove(0, 0);
	check(w.relays[target].size() == 4, "event relay removal skips a null executor");
	remove(0, carrier.inst.handle);
	check(w.relays[target] == decltype(w.relays)::mapped_type{{&caller, 9}, {&other, 9}},
	      "object relay removal matches the passed executor regardless of method");
	check(w.relays[separate].size() == 1, "event relay removal is local to the target");
	// The synthetic VM executor has no registered World brain. Its relays
	// use the same null caller key in AddEventRelay and the legacy removers.
	w.relays[target].emplace_back(nullptr, 8);
	remove(1, other.inst.handle);
	check(w.relays[target].size() == 2, "actor relay removal keeps the legacy caller key");
	w.relays[target].emplace_back(nullptr, 10);
	remove(2, other.inst.handle);
	check(w.relays[target].size() == 2, "session relay removal keeps the legacy caller key");
	remove(0, caller.inst.handle);
	remove(0, other.inst.handle);
	check(!w.relays.contains(target), "the object overload releases the empty relay list");
	w.destroy(separate);
	w.destroy(target);
}

void test_session_actor_in_focus(game::World &w) {
	vm::ScriptClass cls;
	cls.code.classes.push_back({"CSession", 0});
	cls.code.intrinsics.push_back({0, "class CActor ActorInFocus()"});
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cls = &cls;
	method.cm = &compiled;
	vm::Instance inst;
	auto &mem = w.memory();
	vm::Executor exec(mem, w, inst, 4096);
	exec.start(method);
	const uint32_t args = mem.alloc(4);
	auto focus = [&](const game::GameObject *session) {
		mem.set<uint32_t>(args, session ? session->handle : 0);
		w.intrinsic(exec, 0, args);
		return w.object(mem.get<uint32_t>(args));
	};
	auto session = std::make_shared<game::SessionState>();
	session->obj = w.create_child(nullptr, "Match", "Session\\Standard");
	w.sessions.push_back(session);
	for (const char *name : {"Previous player", "Current player"}) {
		auto slot = std::make_unique<game::SessionSlot>();
		slot->creature = w.create_child(session->obj, name, "Actor");
		session->slots.push_back(std::move(slot));
	}
	auto *earlier = session->slots[0]->creature;
	auto *later = session->slots[1]->creature;
	check(focus(session->obj) == nullptr, "actor in focus is empty when no creature is user controlled");
	later->user_controlled = true;
	check(focus(session->obj) == later, "actor in focus skips nonlocal creatures");
	earlier->user_controlled = true;
	check(focus(session->obj) == earlier, "actor in focus follows session slot order");
	check(focus(nullptr) == nullptr, "a null receiver has no focus");
	w.sessions.pop_back();
	w.destroy(session->obj);
}

// Exercise the registrations, including the VM argument layout and the
// distinction between an instant method and the last state entered.
void test_creature_queries(game::World &w) {
	game::Brain brain;
	brain.cls.code.classes = {{"CObject::CVector", 0}, {"CCreature", 0}};
	brain.cls.code.intrinsics = {{0, "float GetYRotation()"}, {1, "bool IsCurrentStateName(string)"}};
	brain.exec = std::make_unique<vm::Executor>(w.memory(), w, brain.inst, 4096);
	vm::CompiledMethod now{}, saved{};
	now.name = "Instant()";
	now.flags[0] = true;
	saved.name = "CounterBlockState()";
	saved.flags[3] = true;
	vm::ScriptMethod active{}, state{};
	active.cm = &now;
	state.cm = &saved;
	active.cls = state.cls = &brain.cls;
	brain.exec->start(active);
	auto *fighter = w.create_child(nullptr, "Test", "Actor");
	fighter->brain = &brain;
	auto &mem = w.memory();
	const auto args = mem.alloc(8);
	const auto vec = mem.alloc(12);
	const auto yaw = [&](float x, float z) {
		game::write_vec(mem, vec, {x, 5, z});
		mem.set<uint32_t>(args, vec);
		w.intrinsic(*brain.exec, 0, args);
		return mem.get<float>(args);
	};
	check(yaw(1, 0) == 1.5707969665527344f, "vector yaw uses the original offset");
	check(std::fabs(yaw(-1, 0) - 4.7123899f) < 1e-6f, "vector yaw stays unwrapped");
	check(std::fabs(yaw(1, -1) - 0.7853988f) < 1e-6f, "vector yaw uses the XZ plane");
	const auto matches = [&](const char *query) {
		const auto len = uint32_t(strlen(query) + 1);
		const auto text = mem.alloc(len);
		memcpy(mem.ptr(text, len), query, len);
		mem.set<uint32_t>(args, fighter->handle);
		mem.set<uint32_t>(args + 4, text);
		w.intrinsic(*brain.exec, 1, args);
		return mem.get<uint32_t>(args) != 0;
	};
	check(!matches("") && !matches("Instant"), "an instant alone is not a state");
	brain.exec->start(state);
	brain.exec->start(active);
	check(matches("CounterBlock") && matches(saved.name.c_str()), "state name accepts a prefix or the full name");
	check(matches("") && !matches("Instant") && !matches("counterBlock"), "state lookup uses saved state and case");
	saved.name = "\x80";
	check(!matches("\x80"), "query bytes are sign extended");
	fighter->brain = nullptr;
	check(!matches(""), "no state on an object without a brain");
}

void test_hit_evade_interrupt() {
	game::GameObject fighter;
	fighter.fighter = true;
	vm::CompiledMethod fall{}, evade{};
	fall.name = "Fall(byte)";
	fall.signature = "BFighter:StandardGetHit.FlyingFall(byte)";
	evade.name = "HitEvade(byte)";
	evade.signature = "BFighter:AirHitEvade(byte)";
	check(game::can_state_interrupt(fighter, fall, evade), "fall can be interrupted by the 2.151 hit evade");
	evade.name = "HitEvade(byte,bool)";
	evade.signature = "BFighter:AirHitEvade(byte,bool)";
	check(game::can_state_interrupt(fighter, fall, evade), "fall can be interrupted by the 2.172 hit evade");
	evade.name = "HitEvade(byte,float)";
	evade.signature = "BFighter:AirHitEvade(byte,float)";
	check(!game::can_state_interrupt(fighter, fall, evade), "fall cannot be interrupted by an unrelated overload");
}

void test_destroy_particle_instance(game::World &w) {
	static vm::ScriptClass cls = [] {
		vm::ScriptClass script;
		script.code.classes.push_back({"CParticleGenerator", 0});
		script.code.intrinsics.push_back({0, "class CInstance AssureInstance(class CActor,float)"});
		script.code.intrinsics.push_back({0, "DestroyInstance(class CActor)"});
		return script;
	}();
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cls = &cls;
	method.cm = &compiled;
	vm::Instance instance{};
	auto &mem = w.memory();
	vm::Executor exec(mem, w, instance, 4096);
	exec.start(method);
	const uint32_t args = mem.alloc(12);
	static const int file_tag = 0;
	const auto *file = reinterpret_cast<const de::ObjectsFile *>(&file_tag);
	auto *generator = w.create_child(nullptr, "Generator", "ParticleGenerator");
	auto *other_generator = w.create_child(nullptr, "Other generator", "ParticleGenerator");
	generator->file = other_generator->file = file;
	generator->index = 4;
	other_generator->index = 5;
	auto *left = w.create_child(nullptr, "Left", "Actor");
	auto *right = w.create_child(nullptr, "Right", "Actor");
	auto call = [&](uint32_t method_index, game::GameObject *source, game::GameObject *actor) {
		mem.set<uint32_t>(args, source->handle);
		mem.set<uint32_t>(args + 4, actor->handle);
		mem.set<float>(args + 8, 0.f);
		w.intrinsic(exec, method_index, args);
		return mem.get<uint32_t>(args);
	};
	const uint32_t handle = call(0, generator, left);
	const uint32_t other_actor = call(0, generator, right);
	const uint32_t other_source = call(0, other_generator, left);
	const de::ObjectRef source{file, generator->index};
	const de::ObjectRef sibling{file, other_generator->index};
	for (auto [ref, actor] : {std::pair{source, left}, std::pair{source, right}, std::pair{sibling, left}}) {
		w.particles->set_generator_spawning(ref, actor, false);
		w.particles->set_generator_size_multiplier(ref, actor, 2.f);
	}
	const auto overrides = w.particles->generator_overrides(source, left);
	check(overrides.first == false && overrides.second == 2.f, "the particle system recorded both overrides");
	call(1, generator, left);
	call(1, generator, left);
	const auto cleared = w.particles->generator_overrides(source, left);
	check(!cleared.first && !cleared.second, "destroy clears only the particle system's matching pair");
	check(w.particles->generator_overrides(source, right) == overrides, "another actor keeps the generator's overrides");
	check(w.particles->generator_overrides(sibling, left) == overrides, "another generator keeps the actor's overrides");
	const uint32_t recreated = call(0, generator, left);
	check(handle && recreated && handle != recreated, "destroying a particle instance invalidates its handle and allows re-creation");
	check(other_actor && call(0, generator, right) == other_actor, "destroying a particle instance keeps the generator's other actors");
	check(other_source && call(0, other_generator, left) == other_source, "destroying a particle instance keeps the actor's other generators");
	w.destroy(right);
	w.destroy(left);
	w.destroy(other_generator);
	w.destroy(generator);
}

void test_landing_probe(game::World &w) {
	// One upward-facing triangle in a synthetic mesh, shared by two surfaces.
	de::ContentsWriter contents, geometry;
	auto chunk = contents.begin_chunk(1);
	contents.string("Landing");
	contents.end_chunk(chunk);
	chunk = contents.begin_chunk(6);
	contents.end_chunk(chunk);
	chunk = geometry.begin_chunk(1);
	geometry.u16(3);
	for (float xyz : {-20.f, 0.f, -20.f, 0.f, 0.f, 20.f, 20.f, 0.f, -20.f}) geometry.f32(xyz);
	geometry.u16(1);
	for (uint16_t i = 0; i < 3; ++i) {
		geometry.u16(i);
		geometry.u16(0xffff);
	}
	geometry.u32(0);
	geometry.end_chunk(chunk);
	deo::File fixture;
	const char signature[] = "Diversions Entertainment Objects File2";
	fixture.signature.assign(signature, signature + sizeof(signature));
	auto &mesh = fixture.objects.emplace_back();
	mesh.contents = contents.take();
	mesh.ex.push_back({{'O', 'b', 'j', 'E', 'x', 't', 'C', 'o', 'n', 0}, 0, geometry.take()});
	const struct {
		float value;
		bool allowed;
		const char *description;
	} materials[] = {
	    {0.f, false, "landing probe: the nearest surface's zero-value material blocks landing"},
	    {-1.f, false, "landing probe: a negative material fails"},
	    {0.01f, true, "landing probe: a positive material passes"},
	};
	for (auto &test : materials) {
		de::ContentsWriter material;
		chunk = material.begin_chunk(1);
		material.end_chunk(chunk);
		chunk = material.begin_chunk(3);
		material.string("");
		material.i32(0);
		material.f32(test.value);
		material.end_chunk(chunk);
		fixture.objects.emplace_back().contents = material.take();
	}
	de::ObjectsFile data(fixture.write());

	vm::ScriptClass cls;
	cls.code.classes.push_back({"COMF2Fighter", 0});
	cls.code.intrinsics.push_back({0, "bool IsNavigable(class CVector)"});
	cls.code.intrinsics.push_back({0, "bool IsNavigable(class CVector,class CVector)"});
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cm = &compiled;
	method.cls = &cls;
	vm::Instance inst;
	vm::Executor exec(w.memory(), w, inst, 4096);
	exec.start(method);
	auto &mem = w.memory();
	const uint32_t point = mem.alloc(12), end = mem.alloc(12), args = mem.alloc(12);
	auto probe = [&](float y, uint32_t overload = 0) {
		game::write_vec(mem, point, {0, y, 0});
		game::write_vec(mem, end, {0, y - 20, 0});
		mem.set<uint32_t>(args, 0);
		mem.set<uint32_t>(args + 4, point);
		mem.set<uint32_t>(args + 8, end);
		w.intrinsic(exec, overload, args);
		return mem.get<uint32_t>(args) != 0;
	};
	auto floor = [&](const char *name, float y) {
		auto *surface = w.create_child(nullptr, name, "Actor\\Affector\\Mesh");
		surface->shape = game::GameObject::Shape::Mesh;
		surface->groups = 0x200000;
		surface->mesh = {&data, 0};
		surface->local.t[1] = y;
		w.enter_scene(surface);
		return surface;
	};
	check(!probe(0), "landing probe: no surface fails");
	check(probe(0, 1), "landing probe: the two-vector overload still accepts a miss");
	auto *floor_surface = floor("Floor", 0);
	check(probe(10) && !probe(10.25f), "landing probe: vertical reach includes the lower endpoint");
	auto slope = [&](float normal_y) {
		const float z = std::sqrt(1.f - normal_y * normal_y);
		floor_surface->local.r = {1, 0, 0, 0, normal_y, z, 0, -z, normal_y};
	};
	slope(0.75f);
	check(probe(0), "landing probe: the slope boundary passes");
	slope(0.74f);
	check(!probe(0), "landing probe: a steeper surface fails");
	slope(1.f);
	for (uint32_t i = 0; i < std::size(materials); ++i) {
		auto *near_surface = floor("Near floor", 2);
		auto *material = w.create_child(near_surface, "Landing material", "UniqueActorProperty\\Material");
		material->file = &data;
		material->index = i + 1;
		check(probe(0) == materials[i].allowed, materials[i].description);
		w.destroy(near_surface);
	}
	w.destroy(floor_surface);
}

void test_joystick_orientation(game::World &w) {
	const char *names[] = {"Up", "UpRight", "Right", "DownRight", "Down", "DownLeft", "Left", "UpLeft"};
	vm::ScriptClass cls;
	cls.code.classes.push_back({"CJoystickInputManager", 0});
	for (const char *name : names)
		cls.code.intrinsics.push_back({0, std::string("bool IsOrientation") + name + "()"});
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cm = &compiled;
	method.cls = &cls;
	vm::Instance inst;
	vm::Executor exec(w.memory(), w, inst, 4096);
	exec.start(method);
	const uint32_t args = w.memory().alloc(4);
	auto matches = [&](const game::GameObject &pad, int expected) {
		for (uint32_t i = 0; i < std::size(names); ++i) {
			w.memory().set<uint32_t>(args, pad.handle);
			w.intrinsic(exec, i, args);
			if (w.memory().get<uint32_t>(args) != uint32_t(int(i) == expected)) return false;
		}
		return true;
	};
	auto *observer_pad = w.create_child(nullptr, "Observer input", "CreatureController\\JoystickInputManager");
	observer_pad->input_device = 0;
	w.input_history.push_back({0, 1, 0});
	bool all = true;
	for (int i = 0; i < 9; ++i) {
		observer_pad->pad_record = uint16_t(1u << i);
		all &= matches(*observer_pad, i);
	}
	check(all, "joystick direction tests match exactly one recorded direction, or none when neutral");
	observer_pad->input_device = -1;
	observer_pad->pad_orientation = 4;
	check(matches(*observer_pad, 4), "an unbound joystick reads its default direction");
	auto *fighter = w.create_child(nullptr, "Player", "Actor");
	fighter->fighter = fighter->user_controlled = true;
	auto *player_pad = w.create_child(fighter, "Player input", "CreatureController\\JoystickInputManager");
	player_pad->input_device = 0;
	check(matches(*player_pad, 0), "a player's joystick reads the fighter input history");
	w.input_history.clear();
	w.destroy(fighter);
	w.destroy(observer_pad);
}

void test_local_input_clock(const std::filesystem::path &dir) {
	game::World w(dir);
	auto session = std::make_shared<game::SessionState>();
	session->obj = w.create_child(nullptr, "Input clock test", "Session\\Standard");
	w.sessions.push_back(session);
	w.session = session;
	w.scene_genesis(nullptr);
	auto *fighter = w.create_child(session->obj, "Player", "Actor");
	fighter->fighter = fighter->user_controlled = true;
	auto *pad = w.create_child(fighter, "Player input", "CreatureController\\JoystickInputManager");
	pad->input_device = 0;
	w.enter_scene(session->obj);
	w.scene_genesis(session->obj);
	w.scene_clock(session->obj).scale = 1.55;

	w.input.left_kick = true;
	w.buffer_local_input(true, 16, 1);
	w.pass_scene(nullptr, 16);
	w.pass_scene(session->obj, 16);
	const auto press = w.input_ticks();
	game::InputSequence kick{{4, 4, 0x100, 0, 0, 15, 0}};
	check(press == 1 && w.verify(kick), "buffered solo input is sampled on the root clock");
	for (unsigned i = 0; i < 15; ++i) {
		w.buffer_local_input(true, 16, 1);
		w.pass_scene(nullptr, 16);
		w.pass_scene(session->obj, 16);
	}
	check(w.input_ticks() - press == 15 && w.verify(kick),
	      "Turbo fighter ticks do not expire the retail input window early");
	w.buffer_local_input(true, 16, 1);
	w.pass_scene(nullptr, 16);
	w.pass_scene(session->obj, 16);
	check(!w.verify(kick), "the kick expires on the next unscaled input tick");
	const auto before = w.input_ticks();
	w.buffer_local_input(false, 32, 1);
	w.pass_scene(nullptr, 32);
	w.pass_scene(session->obj, 32);
	check(w.input_ticks() - before == 3, "unbuffered manager keeps the existing session clock");
}

void test_air_attack_guide(game::World &w) {
	auto *attacker = w.create_child(nullptr, "Air guide attacker", "Actor");
	auto *victim = w.create_child(nullptr, "Air guide target", "Actor");
	victim->fighter = true;
	victim->local.t = {0, 12, 16};
	victim->momentum = {0, 1.6f, 0};
	victim->on_floor = false;
	attacker->last_hit = victim;
	attacker->on_floor = false;
	attacker->guide_mode = 1;
	attacker->guide_frames = 2;
	attacker->guide_power = 0.1f;
	attacker->momentum = {0, 0.4f, 0};
	w.guide(*attacker);
	check(std::abs(attacker->local.t[1] - 0.78624f) < 1e-5f &&
	      std::abs(attacker->momentum[1] - 0.431408f) < 1e-5f,
	      "air guidance moves and lifts the attacker towards the victim");
	check(attacker->guide_frames == 1 && attacker->gravity == 0.2f && attacker->gravity_recover == 0.1f,
	      "guiding towards a higher airborne fighter uses the stock gravity recovery");
	attacker->gravity = 1;
	victim->on_floor = true;
	w.guide(*attacker);
	check(attacker->gravity == 1, "a grounded victim does not trigger the gravity change");
	w.destroy(attacker);
	w.destroy(victim);
}

void test_attack_owner_copy(const std::filesystem::path &dir) {
	game::World w(dir);
	vm::ScriptClass cls;
	cls.code.classes.push_back({"CObject::CAttackInfo", 0});
	cls.code.intrinsics.push_back({0, "SetOwner(class CActor)"});
	cls.code.intrinsics.push_back({0, "class CActor Owner()"});
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cls = &cls;
	method.cm = &compiled;
	vm::Instance inst;
	auto &mem = w.memory();
	vm::Executor exec(mem, w, inst, 4096);
	exec.start(method);
	const uint32_t args = mem.alloc(8);
	const uint32_t attack = w.make_instance("CObject::CAttackInfo", 1);
	auto *attacker = w.create_child(nullptr, "Attack owner", "Actor");
	mem.set<uint32_t>(args, attack);
	mem.set<uint32_t>(args + 4, attacker->handle);
	w.intrinsic(exec, 0, args);
	const uint32_t copy = w.new_local_instance(exec, 0, attack);
	mem.set<uint32_t>(args, copy);
	w.intrinsic(exec, 1, args);
	check(mem.get<uint32_t>(args) == attacker->handle, "a by-value attack keeps its owner in the victim's state");
	w.destroy(attacker);
	mem.set<uint32_t>(args, copy);
	w.intrinsic(exec, 1, args);
	check(mem.get<uint32_t>(args) == 0, "a copied attack cannot resolve a destroyed owner");
}

}  // namespace

int main() {
	const auto dir = std::filesystem::temp_directory_path() / "openbg-game-world-tests";
	std::filesystem::create_directories(dir);
	{
		game::World w(dir);
		test_paint_model(dir);
	}
	{
		game::World w(dir);
		test_held_value(w);
		test_instance_reuse(w);
		test_scene_lists(w);
		test_remove_event_relays(w);
		test_session_actor_in_focus(w);
	}
	{
		game::World w(dir);
		test_primary_colour(w);
		test_instance_colour(w);
	}
	{
		game::World w(dir);
		test_hit_evade_interrupt();
		test_creature_queries(w);
	}
	{
		game::World w(dir);
		test_destroy_particle_instance(w);
	}
	{
		game::World w(dir);
		test_landing_probe(w);
	}
	{
		game::World w(dir);
		test_joystick_orientation(w);
	}
	{
		game::World w(dir);
		test_local_input_clock(dir);
	}
	{
		game::World w(dir);
		test_air_attack_guide(w);
	}
	{
		game::World w(dir);
		test_attack_owner_copy(dir);
	}
	printf("%s (%d failures)\n", failures ? "FAIL" : "OK", failures);
	return failures != 0;
}
