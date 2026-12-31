// SPDX-License-Identifier: MIT
// No audio hardware, installation, settings file or actual module required.
#include "audio_settings.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
int checks;
#define CHECK(test) do { ++checks; if (!(test)) { std::fprintf(stderr, "audio settings %d failed: %s\n", __LINE__, #test); std::exit(1); } } while (0)

struct Fixture {
	OpenBGSettingsV1 file{};
	OpenBGAudioBadgeV1 table{};
	uint8_t pixels[16]{};
	int writes = 0;
	bool writable = true;
	Fixture() {
		auto &menu = table.prefix;
		auto &program = menu.prefix;
		auto &surround = program.prefix;
		auto &base = surround.prefix.base;
		base.size = sizeof(table);
		base.abi = OPENBG_AUDIO_ABI_V1;
		surround.tag = OPENBG_SURROUND_TAG;
		surround.version = OPENBG_SURROUND_ABI_V1;
		surround.prepare71 = [](void *, const OpenBGAudioEvent *, OpenBGAudioPlan *) { return 0; };
		surround.render71 = [](void *, float *, uint32_t) {};
		surround.voice71 = [](void *, const OpenBGAudioPlan *, const float *, uint32_t, float, float) {};
		program.tag = OPENBG_PROGRAM_TAG;
		program.version = OPENBG_PROGRAM_ABI_V1;
		program.configure = [](void *, uint32_t, const char *, OpenBGProgramInfoV1 *) { return 0; };
		program.process = [](void *, const float *, const float *, uint32_t, uint32_t, float *) { return 0; };
		menu.tag = OPENBG_SETTINGS_TAG;
		menu.version = OPENBG_SETTINGS_ABI_V1;
		menu.read_settings = [](void *ctx, OpenBGSettingsV1 *out) {
			const auto &s = static_cast<Fixture *>(ctx)->file;
			if (out->size != sizeof(s)) return 0;
			*out = s;
			return 1;
		};
		menu.save_settings = [](void *ctx, const OpenBGSettingsV1 *in) {
			auto &f = *static_cast<Fixture *>(ctx);
			if (!f.writable) return 0;
			if (in->revision != f.file.revision) return -1;
			f.file = *in;
			++f.file.revision;
			++f.writes;
			return 1;
		};
		table.tag = OPENBG_BADGE_TAG;
		table.version = OPENBG_BADGE_ABI_V1;
		table.width = table.height = 2;
		table.byte_count = sizeof(pixels);
		table.rgba = pixels;
		file.size = sizeof(file);
		file.count = 3;
		std::strcpy(file.title,"Test audio");
		file.items[0] = {1,2,1,0,0,1,1,"Response","",{"Soft","Bright"}};
		file.items[1] = {2,0,-10,0,-100,100,5,"Level","%",{}};
		file.items[2] = {3,0,2000,0,2000,20000,1,"Limit","Hz",{"Off"}};
	}
	audio::SettingsSource source() { return {&table.prefix.prefix.prefix.prefix.base, this}; }
};
} // namespace

int main() {
	static_assert(sizeof(void *) != 8 || sizeof(OpenBGAudioSettingsV1) == 160);
	static_assert(sizeof(void *) != 8 || sizeof(OpenBGAudioBadgeV1) == 192);
	static_assert(sizeof(OpenBGSettingV1) == 264 && sizeof(OpenBGSettingsV1) == 3224);
	using Draft = audio::SettingsDraft;
	using Result = Draft::Result;
	Fixture f;
	auto &api = f.table.prefix.prefix.prefix.prefix.base;
	Draft a,b;
	CHECK(!a.read({}));
	CHECK(!openbg_badge_v1(nullptr));
	for (uint32_t i = 0; i <= sizeof f.table; ++i) {
		api.size = i;
		CHECK(!!openbg_settings_v1(&api) == (i >= sizeof f.table.prefix));
		CHECK(!!openbg_badge_v1(&api) == (i == sizeof f.table));
	}
	f.table.reserved = 1;
	CHECK(!openbg_badge_v1(&api) && a.read(f.source()));
	f.table.reserved = 0;
	f.table.height = 513;
	CHECK(!openbg_badge_v1(&api));
	f.table.height = 2;
	f.table.byte_count = 15;
	CHECK(!openbg_badge_v1(&api));
	f.table.byte_count = 16;
	f.table.rgba = nullptr;
	CHECK(!openbg_badge_v1(&api));
	f.table.prefix.tag = 0;
	CHECK(!a.read(f.source()) && !a.count());
	f.table.prefix.tag = OPENBG_SETTINGS_TAG;
	const auto good = f.file;
	auto invalid = [&] { CHECK(!a.read(f.source()) && !a.dirty()); f.file = good; };
	f.file.count = 13; invalid();
	f.file.count = 0; invalid();
	f.file.size--; invalid();
	std::memset(f.file.title, 'z', sizeof f.file.title); invalid();
	f.file.items[0].choice[0][0] = 1; invalid();
	f.file.items[1].id = 1; invalid();
	f.file.items[1].step = 0; invalid();
	f.file.items[1].step = 3; invalid();
	f.file.items[1].value = INT32_MAX; invalid();
	f.file.items[1].default_value = INT32_MIN; invalid();
	f.file.items[2].value = 10; invalid();
	f.file.items[0].choices = 9; invalid();
	CHECK(a.read(f.source()) && b.read(f.source()));
	CHECK(a.display(0)=="Bright" && a.display(1)=="-10%" && a.display(2)=="2000 Hz");
	CHECK(a.save(f.source())==Result::Unchanged && !f.writes);
	a.adjust(0,1);
	CHECK(a.dirty() && a.display(0)=="Soft");
	a.adjust(0,-1);
	CHECK(!a.dirty());
	a.adjust(2,-1);
	CHECK(a.display(2)=="Off");
	a.adjust(2,1);
	a.adjust(2,1,true);
	CHECK(a.display(2)=="3000 Hz");
	a.adjust(1,-1,true);
	CHECK(a.display(1)=="-60%");
	f.writable=false;
	CHECK(a.save(f.source())==Result::Failed && !f.writes);
	f.writable=true;
	CHECK(a.save(f.source())==Result::Saved && !a.dirty() && f.writes==1);
	b.defaults();
	CHECK(b.save(f.source())==Result::Stale && f.writes==1);
	CHECK(b.read(f.source()) && b.display(1)=="-60%");
	b.defaults();
	CHECK(b.save(f.source())==Result::Saved && f.writes==2);
	CHECK(a.read(f.source()) && a.display(2)=="Off" && a.display(1)=="0%");
	std::printf("%d audio settings checks passed\n", checks);
}
