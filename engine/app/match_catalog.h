// Match choices read from the installed descriptions. Shared by the
// display-free host and the local match editor. No session is created.
#pragma once
#include "game/descriptions.h"
#include "game/runtime.h"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace match_catalog {
using std::string;
inline std::set<string> members(game::World &world,const char *cast_name,bool match) {
	const auto &data=world.data();
	auto cast=data.find("Description\\Cast",cast_name);
	if (!cast) throw std::runtime_error(string("missing game cast ")+cast_name);
	std::set<string> result;
	for (const auto &[stem,f] : data.files()) {
		for (uint32_t i=0;i<f->objects().size();++i) {
			const auto &type=f->objects()[i].class_path;
			if (match ? type!="Description\\SessionMaster" : !type.starts_with("Description")) continue;
			de::ObjectRef d{f.get(),i};
			auto info=game::read_description(data,d);
			auto in_cast=[&](const auto &c) { return c.file==cast.file && c.index==cast.index; };
			if (std::any_of(info.casts.begin(),info.casts.end(),in_cast) &&
			    (info.visible_when_locked || !game::description_locked(world,d))) result.insert(d.info().name);
		}
	}
	return result;
}
struct Choice {
	string name;
	float order;
	bool initial;
};
using Rules=std::map<string,std::vector<Choice>>;
// Enumerate the same listed cast members as the session settings page.
// This also detects misspelled choices before opening a socket.
inline Rules rules_for(const de::World &data,const string &mode) {
	auto md=data.find("Description\\SessionMaster",mode);
	if (!md) return {};
	auto casts=game::required_casts(data,md);
	auto root=data.find("Description\\Cast","OptionalSessionModifier");
	if (root) for (auto &[stem,file]:data.files()) {
		for (uint32_t i=0;i<file->objects().size();++i) {
			if (file->objects()[i].class_path!="Description\\Cast") continue;
			auto inf=game::read_description(data,{file.get(),i});
			for (auto &ref:inf.casts)
				if (ref.file==root.file && ref.index==root.index) { casts.push_back({file.get(),i}); break; }
		}
	}
	Rules rules;
	for (auto &[stem,file]:data.files()) {
		for (uint32_t i=0;i<file->objects().size();++i) {
			const auto &obj=file->objects()[i];
			if (obj.class_path!="Description\\SessionModifier") continue;
			auto inf=game::read_description(data,{file.get(),i});
			if (!inf.listed) continue;
			for (auto &cast:casts) {
				const auto &id=cast.info().guid;
				if (std::any_of(inf.casts.begin(),inf.casts.end(),[&](const auto &c) {
					return std::equal(id.bytes,id.bytes+16,c.info().guid.bytes);
				})) rules[cast.info().name].push_back({obj.name,inf.sort,inf.flag_d8});
			}
		}
	}
	for (auto &[name,options]:rules) std::stable_sort(options.begin(),options.end(),[](const Choice &a,const Choice &b){return a.order<b.order;});
	return rules;
}
} // namespace match_catalog
