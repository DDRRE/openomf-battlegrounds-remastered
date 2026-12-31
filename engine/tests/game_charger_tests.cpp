// Exercise the script's child lookup before the first force arrives.
// Usage: game-charger-tests <Data dir>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "game/forces.h"
#include "game/runtime.h"

int main(int argc, char **argv) {
	if (argc != 2) return 2;
	game::World w{std::filesystem::path(argv[1])};
	w.instantiate_file("PracticeArena");
	const auto *file = w.data().file("PracticeArena");
	game::GameObject *pad = nullptr;
	if (file) {
		for (uint32_t i = 0; i < file->objects().size(); ++i) {
			if (file->objects()[i].name == "EnergyChargerPosition01") {
				pad = w.object_for(file, i);
				break;
			}
		}
	}
	if (!pad) {
		fprintf(stderr, "Missing Practice charger\n");
		return 1;
	}

	vm::ScriptClass cls;
	cls.code.classes.push_back({"CObject", 0});
	cls.code.intrinsics.push_back({0, "class CObject FindChildByName(string)"});
	vm::CompiledMethod entry{};
	vm::ScriptMethod method{};
	method.cls = &cls;
	method.cm = &entry;
	vm::Instance instance{};
	vm::Executor ex(w.memory(), w, instance, 4096);
	ex.start(method);
	auto &mem = w.memory();
	constexpr char name[] = "EnergyChargerMaterial";
	const uint32_t text = mem.alloc(sizeof name);
	memcpy(mem.ptr(text, sizeof name), name, sizeof name);
	const uint32_t args = mem.alloc(8);
	auto find = [&](game::GameObject *owner) {
		mem.set<uint32_t>(args, owner->handle);
		mem.set<uint32_t>(args + 4, text);
		w.intrinsic(ex, 0, args);
		return w.object(mem.get<uint32_t>(args));
	};

	auto *a = w.copy_tree(*pad);
	auto *b = w.copy_tree(*pad);
	auto *first = find(a);
	auto *second = find(b);
	if (!first || !second || first == second || first != find(a)) {
		fprintf(stderr, "Each pad needs its own stable material\n");
		return 1;
	}
	for (auto *owner : {a, b}) {
		const auto *actual = find(owner);
		bool matched = false;
		for (auto *m : w.forces->materials_of(*owner))
			if (m == actual && m->name == name) matched = true;
		if (!matched) {
			fprintf(stderr, "Child lookup did not return the force receiver\n");
			return 1;
		}
	}
	auto *child = w.create_child(a, name, "Actor");
	if (find(a) != child || find(b) != second) {
		fprintf(stderr, "An ordinary child must take precedence on its own pad\n");
		return 1;
	}
	puts("Practice charger material lookup ok");
	return 0;
}
