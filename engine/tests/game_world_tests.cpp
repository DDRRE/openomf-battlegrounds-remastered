// World behaviour on objects made in the test, without game data (an empty data folder).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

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

}  // namespace

int main() {
	const auto dir = std::filesystem::temp_directory_path() / "openbg-game-world-tests";
	std::filesystem::create_directories(dir);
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
		test_hit_evade_interrupt();
	}
	printf("%s (%d failures)\n", failures ? "FAIL" : "OK", failures);
	return failures != 0;
}
