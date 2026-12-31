// SPDX-License-Identifier: MIT
#pragma once
#include <SDL.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <string>

namespace audio {
struct ABBinding {
	static constexpr const char *registry_key="Preferences\\Audio\\FlakAudio AB Shortcut";
	struct Choice { const char *label; SDL_Keycode key; unsigned modifiers; };
	static constexpr std::array choices{
		Choice{"Ctrl+F9",SDLK_F9,KMOD_CTRL}, Choice{"Shift+F9",SDLK_F9,KMOD_SHIFT},
		Choice{"Ctrl+F1",SDLK_F1,KMOD_CTRL}, Choice{"Shift+F1",SDLK_F1,KMOD_SHIFT},
		Choice{"Off",SDLK_UNKNOWN,0},
	};
	size_t index=0;
	const char *label() const { return choices[index].label; }
	void cycle() { index=(index+1)%choices.size(); }
	void load(const std::string &label) {
		for (size_t i=0;i<choices.size();++i) if (label==choices[i].label) { index=i; return; }
		index=0;
	}
	bool matches(const SDL_KeyboardEvent &key) const {
		const Choice &c=choices[index];
		if (c.key==SDLK_UNKNOWN || key.keysym.sym!=c.key) return false;
		unsigned modifiers=0;
		for (unsigned group : {KMOD_CTRL,KMOD_SHIFT,KMOD_ALT,KMOD_GUI})
			if (key.keysym.mod & group) modifiers|=group;
		return modifiers==c.modifiers;
	}
	void load_profile(const std::filesystem::path &file) {
		std::ifstream input(file);
		const std::string prefix=std::string(registry_key)+"=";
		for (std::string line; std::getline(input,line);) {
			if (!line.empty() && line.back()=='\r') line.pop_back();
			if (line.starts_with(prefix)) load(line.substr(prefix.size()));
		}
	}
};
}
