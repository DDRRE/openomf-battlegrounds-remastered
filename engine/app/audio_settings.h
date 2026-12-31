// SPDX-License-Identifier: MIT
// The menu edits a private copy of a small, plain C schema. The mixer
// never sees a draft. The host owns every caption, texture and input path.
#pragma once
#include "openbg_badge_v1.h"
#include "openbg_mix_v1.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace audio {
struct LiveMix {
	enum Field { Room, Crowd, Announcer, Rush, Count };
	std::array<std::atomic<int>,Count> values{100,100,100,100};
	int get(Field field) const { return values[field].load(std::memory_order_relaxed); }
	void set(Field field,int percent) { values[field].store(std::clamp(percent,0,maximum(field)),std::memory_order_relaxed); }
	static constexpr int maximum(Field field) { return field==Announcer?150:200; }
	float gain(Field field) const { return get(field)*.01f; }
};

struct SettingsSource {
	const OpenBGAudioV1 *api = nullptr;
	void *effect = nullptr;
	OpenBGProgramInfoV1 status{};
	int channels = 2;
	LiveMix *mix = nullptr;
	unsigned mix_fields = 0;

	const OpenBGAudioSettingsV1 *settings() const {
		return effect ? openbg_settings_v1(api) : nullptr;
	}
	const OpenBGAudioTunerV1 *tuner() const {
		return effect ? openbg_tuner_v1(api) : nullptr;
	}
	const OpenBGAudioMixV1 *mix_pages() const {
		return effect ? openbg_mix_v1(api) : nullptr;
	}
	uint32_t live_mask() const {
		auto *ext=tuner();
		return ext ? ext->live_mask(effect) : 0;
	}
};

class SettingsDraft {
public:
	enum class Result { Saved, Unchanged, Stale, Failed };
	bool read(const SettingsSource &source,int page=-1) {
		page_=page;
		origin_ = {};
		data_ = {};
		auto *api = source.settings();
		if (!api) return false;
		OpenBGSettingsV1 s{};
		s.size = sizeof(s);
		auto *extra=source.mix_pages();
		const int result=page<0 ? api->read_settings(source.effect,&s) :
		    extra ? extra->read_page(source.effect,uint32_t(page),&s) : 0;
		if (result!=1 || !valid(s)) return false;
		origin_ = data_ = s;
		return true;
	}
	Result save(const SettingsSource &source) {
		auto *api = source.settings();
		if (!api || !valid(data_)) return Result::Failed;
		if (!dirty()) return Result::Unchanged;
		auto *extra=source.mix_pages();
		const int result=page_<0 ? api->save_settings(source.effect,&data_) :
		    extra ? extra->save_page(source.effect,uint32_t(page_),&data_) : 0;
		if (result == 1) {
			origin_ = data_;
			return Result::Saved;
		}
		return result == -1 ? Result::Stale : Result::Failed;
	}
	bool dirty() const {
		for (int i = 0; i < count(); ++i)
			if (modified(i)) return true;
		return false;
	}
	void defaults() {
		for (int i = 0; i < count(); ++i) data_.items[i].value = item(i).default_value;
	}
	int count() const { return int(data_.count); }
	const char *title() const { return data_.title; }
	const OpenBGSettingV1 &item(int i) const { return data_.items[i]; }
	bool modified(int i) const { return item(i).value != origin_.items[i].value; }
	bool live(int i,uint32_t mask) const {
		const auto id=item(i).id;
		return id>=1 && id<=32 && (mask & OPENBG_TUNER_BIT(id));
	}
	int page() const {return page_;}
	uint32_t live_mask(const SettingsSource &source) const {
		if(page_<0)return source.live_mask();
		const auto *extra=source.mix_pages();
		return extra ? extra->live_mask(source.effect,uint32_t(page_)) : 0;
	}
	uint32_t preview(const SettingsSource &source) const {
		if(page_>=0) {
			const auto *extra=source.mix_pages();
			return extra && valid(data_) ? extra->preview_page(source.effect,uint32_t(page_),&data_) : 0;
		}
		auto *api=source.tuner();
		return api && valid(data_) ? api->preview(source.effect,&data_) : 0;
	}
	void revert(const SettingsSource &source) const {
		if(!valid(origin_))return;
		if(page_>=0) {
			if(auto *extra=source.mix_pages())extra->preview_page(source.effect,uint32_t(page_),&origin_);
		} else if(auto *api=source.tuner())api->preview(source.effect,&origin_);
	}
	std::string display(int index) const {
		const auto &s = item(index);
		if (s.choices) return s.choice[s.value];
		if (!s.value && off(s)) return s.choice[0];
		return std::to_string(s.value) + (s.unit[0] && s.unit[0] != '%' ? " " : "") + s.unit;
	}
	void adjust(int index, int dir, bool coarse = false) {
		if (index < 0 || index >= count() || !dir) return;
		auto &s = data_.items[index];
		if (s.choices) {
			const int n = int(s.choices);
			s.value = (s.value + (dir < 0 ? -1 : 1) + n) % n;
			return;
		}
		if (off(s) && !s.value) {
			if (dir > 0) s.value = s.min_value;
			return;
		}
		if (off(s) && s.value == s.min_value && dir < 0) { s.value = 0; return; }
		// Long ranges need convenient standard increments. Page/shoulder
		// steps are larger. The end stops remain reachable on any grid.
		const int64_t n = (int64_t(s.max_value) - s.min_value) / s.step;
		int64_t steps = n >= 10000 ? 100 : n >= 1000 ? 10 : 1;
		if (coarse) steps *= 10;
		const int64_t next = s.value + (dir < 0 ? -steps : steps) * s.step;
		s.value = int32_t(std::clamp<int64_t>(next, s.min_value, s.max_value));
	}

	static bool valid(const OpenBGSettingsV1 &s) {
		if (s.size != sizeof s || !s.count || s.count > OPENBG_SETTINGS_MAX || !caption(s.title)) return false;
		for (uint32_t i = 0; i < s.count; ++i) {
			const auto &f = s.items[i];
			if (!f.id || !caption(f.label) || !caption(f.unit, true) || f.choices > OPENBG_CHOICES_MAX ||
			    f.min_value > f.max_value || f.step <= 0 ||
			    (int64_t(f.max_value) - f.min_value) % f.step) return false;
			for (uint32_t j = 0; j < i; ++j)
				if (s.items[j].id == f.id) return false;
			if (f.choices) {
				if (f.min_value || f.max_value != int(f.choices) - 1 || f.step != 1) return false;
				for (uint32_t j = 0; j < f.choices; ++j)
					if (!caption(f.choice[j])) return false;
			} else if (!caption(f.choice[0], true)) return false;
			for (int32_t v : {f.value, f.default_value}) {
				if (!v && off(f)) continue;
				if (v < f.min_value || v > f.max_value || (int64_t(v) - f.min_value) % f.step) return false;
			}
		}
		return true;
	}

private:
	OpenBGSettingsV1 origin_{}, data_{};
	int page_=-1;
	static bool off(const OpenBGSettingV1 &s) { return !s.choices && s.min_value > 0 && s.choice[0][0]; }
	template<size_t N> static bool caption(const char (&text)[N], bool empty = false) {
		for (size_t i = 0; i < N; ++i) {
			if (!text[i]) return i != 0 || empty;
			if (text[i] < 32 || text[i] > 126) return false;
		}
		return false;
	}
};
} // namespace audio
