// The computer fighters' item rule (game/needs.h), on fighters made in the test, without game data.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "de/contents.h"
#include "de/objects_model.h"
#include "game/needs.h"

namespace {

int failures = 0;
void check(bool ok, const char *what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) ++failures;
}

game::GameObject fighter_at(float x, int32_t team = -1) {
	game::GameObject f;
	f.local.t = {x, 0, 0};
	f.team = team;
	return f;
}

void test_powerup_desire() {
	// In-memory Need data and a tiny executor with the right-hand interface.
	de::ContentsWriter need;
	for (int j = 0; j < 2; ++j) {
		const auto next = need.begin_chunk(1);
		need.end_chunk(next);
	}
	const auto weights = need.begin_chunk(1);
	for (float amount : {1.f, 0.f, 0.f, 0.f, 0.f}) need.f32(amount);
	need.end_chunk(weights);
	de::ContentsWriter class_contents, refs;
	const auto contents = class_contents.begin_chunk(2);
	class_contents.string("CarryableFixture");
	class_contents.end_chunk(contents);
	const auto obj_refs = refs.begin_chunk(1);
	refs.end_chunk(obj_refs);
	const auto class_refs = refs.begin_chunk(2);
	refs.boolean(true);
	refs.u8(0x32); // Local object 0.
	refs.boolean(false);
	refs.end_chunk(class_refs);
	vm::VMClass code;
	code.behaviors.resize(1);
	vm::CompiledMethod entry{};
	entry.name = "Entry()";
	entry.signature = "BCarryableRight:Entry()";
	entry.code = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}; // Prologue, zero local and return bytes.
	code.behaviors.front().methods.emplace_back(entry);

	deo::File group;
	const char signature[] = "Diversions Entertainment Objects File2";
	group.signature.assign(signature, signature + sizeof(signature));
	auto text = [](std::string s) {
		s.push_back('\0');
		return deo::Bytes(s.begin(), s.end());
	};
	group.objects.resize(3);
	auto &interface = group.objects[0];
	interface.info.name = text("BCarryableRight");
	interface.info.class_path = text("Behavior");
	auto &script = group.objects[1];
	script.info.name = text("CarryableFixture");
	script.info.class_path = text("Class");
	script.contents = class_contents.take();
	script.references = refs.take();
	script.ex.push_back({text("VMC2"), 0, code.write()});
	auto &fixture_need = group.objects[2];
	fixture_need.info.name = text("Need");
	fixture_need.info.class_path = text("UniqueActorProperty\\Need\\OMF");
	fixture_need.contents = need.take();
	de::ObjectsFile file(group.write());

	const auto path = std::filesystem::temp_directory_path();
	game::World world(path, [](const std::string &) { return false; });
	auto *fighter = world.create_child(nullptr, "Fighter", "Actor\\Creature");
	auto *item = world.create_child(nullptr, "Item", "Actor");
	auto *other = world.create_child(nullptr, "Other", "Actor");
	auto *held = world.create_child(fighter, "Held", "Actor");
	game::Pilot pilot;
	pilot.ai[0x5a8].base = 1.f;
	pilot.ai[0x5c8].base = 1.f;
	fighter->fighter = true;
	fighter->pilot = &pilot;
	item->local.t = {20.f, 0.f, 0.f};
	world.attach_brain(item, {&file, 1}, "Entry");

	vm::ScriptClass probe;
	probe.code.classes.push_back({"CCreature", 0});
	probe.code.intrinsics.push_back({0, "float PowerupDesire(class CActor)"});
	vm::CompiledMethod compiled{};
	vm::ScriptMethod method;
	method.cm = &compiled;
	method.cls = &probe;
	vm::Instance instance{};
	auto &mem = world.memory();
	vm::Executor exec(mem, world, instance, 4096);
	exec.start(method);
	const auto args = mem.alloc(8);
	auto desire = [&](game::GameObject *actor) {
		mem.set<uint32_t>(args, fighter->handle);
		mem.set<uint32_t>(args + 4, actor->handle);
		world.intrinsic(exec, 0, args);
		return mem.get<float>(args);
	};
	auto add_need = [&](game::GameObject *actor) {
		auto *component = world.create_child(actor, "Need", "UniqueActorProperty\\Need\\OMF");
		component->file = &file;
		component->index = 2;
		actor->components.push_back(component);
	};

	check(world.has_interface_named(item, "BCarryableRight"), "PowerupDesire fixture has the right-hand interface");
	check(desire(item) == 0, "PowerupDesire is zero without a Need on the candidate");
	add_need(item);
	add_need(held);
	check(std::fabs(desire(item) - 4.f) < 1e-5f,
	      "PowerupDesire with a Need uses 50 / (20 + 5) squared");
	check(desire(held) == 0, "PowerupDesire rejects the fighter's own held item");
	fighter->carry[0] = other;
	check(std::fabs(desire(item) - 4.f) < 1e-5f, "PowerupDesire accepts an item for the free hand");
	fighter->carry[1] = other;
	check(desire(item) == 0, "PowerupDesire rejects a candidate for the occupied hand");
}

}  // namespace

int main() {
	test_powerup_desire();
	using game::enemy_within;
	using game::kCloseFight;
	game::GameObject me = fighter_at(0, 1);

	game::GameObject enemy = fighter_at(30, 2);
	check(enemy_within(me, {&me, &enemy}, kCloseFight), "an enemy 30 away is in melee: no item runs");
	check(!enemy_within(me, {&me}, kCloseFight), "only itself: items as the original");

	game::GameObject far = fighter_at(kCloseFight + 1, 2);
	check(!enemy_within(me, {&me, &far}, kCloseFight), "an enemy just beyond the range: items as the original");
	game::GameObject edge = fighter_at(kCloseFight, 2);
	check(!enemy_within(me, {&me, &edge}, kCloseFight), "an enemy exactly at the range is not closer than it");

	game::GameObject mate = fighter_at(10, 1);
	check(!enemy_within(me, {&me, &mate}, kCloseFight), "a teammate close by: items as the original");
	game::GameObject loner = fighter_at(0);  // no team: everyone else is an enemy
	game::GameObject other = fighter_at(10);
	check(enemy_within(loner, {&loner, &other}, kCloseFight), "no teams: another fighter close by is an enemy");

	game::GameObject dead = fighter_at(10, 2);
	dead.destroyed_seq = 1;
	check(!enemy_within(me, {&me, &dead}, kCloseFight), "a destroyed enemy close by: items as the original");
	game::GameObject gone = fighter_at(10, 2);
	gone.removed = true;
	check(!enemy_within(me, {&me, &gone}, kCloseFight), "an enemy out of the scene: items as the original");

	check(enemy_within(me, {&me, &mate, &dead, &far, &enemy}, kCloseFight), "one close enemy among others is enough");

	printf("%s (%d failures)\n", failures ? "FAIL" : "OK", failures);
	return failures != 0;
}
