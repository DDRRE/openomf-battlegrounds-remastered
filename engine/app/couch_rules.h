// Gamepad and keyboard navigation of local match settings. A proposal
// stays private to the lobby until P1 confirms it. No client is running yet.
#pragma once
#include "match_catalog.h"
#include <future>
#include <optional>

namespace couch {
struct Match {
	std::string mode,arena;
	std::map<std::string,std::string> choices;
	bool operator==(const Match &) const = default;
	static bool standing(const std::string &mode) {
		return mode=="Last Man Standing" || mode=="Last Team Standing";
	}
	std::string limit() const { return standing(mode)?"LMS Score Limit":"Demolition Score Limit"; }
	std::string value(const std::string &group) const {
		auto i=choices.find(group);
		if (i!=choices.end()) return i->second;
		if (group==limit()) return standing(mode)?"2 Wins":"5,000 Score Limit";
		if (group=="Block Penetration") return "Block Penetration Light";
		if (group=="Session Speed") return "Default speed";
		return "Normal";
	}
	bool teams() const { return mode=="Last Team Standing" || mode=="Team Demolition"; }
	std::string local_team(int i) const { return teams() ? (i==0 ? "Phoenix" : "Iron Fist") : ""; }
	std::string summary() const {
		return mode+"    /    "+arena+"    /    "+value(limit());
	}
	std::string details() const {
		if (choices.empty()) return "Speed, block penetration and crowd follow game defaults";
		return value("Session Speed")+"    /    "+value("Block Penetration")+"    /    "+value("Crowd Response")+" crowd";
	}
	void append(std::vector<std::string> &args) const {
		args.insert(args.end(),{"--host",mode,"--arena",arena});
		if (choices.empty() && standing(mode)) args.insert(args.end(),{"--limit","2"});
		for (const auto &[_,name]:choices) args.insert(args.end(),{"--rule",name});
	}
};

struct Choices {
	using Names=std::vector<std::string>;
	using Rules=match_catalog::Rules;
	Names modes,arenas,preset_names;
	std::map<std::string,Rules> rules;
	std::vector<Match> presets;
	static Choices read(game::World &world) {
		Choices c;
		auto modes=match_catalog::members(world,"MatchServer",true);
		auto arenas=match_catalog::members(world,"EnvironmentMultiplayer",false);
		if (modes.empty() || arenas.empty()) throw std::runtime_error("No multiplayer settings");
		c.modes.assign(modes.begin(),modes.end());
		c.arenas.assign(arenas.begin(),arenas.end());
		for (const auto &m:modes) c.rules[m]=match_catalog::rules_for(world.data(),m);
		// A launch without explicit modifiers uses the installed game's speed.
		// 2.123 and 2.151 default to Normal, while 2.172 defaults to Turbo.
		const auto duel = c.normalise({"Last Man Standing","The Desert",{}});
		c.preset("Quick duel","Last Man Standing","The Desert","2 Wins",duel.value("Session Speed"));
		c.preset("Teams","Last Team Standing","The Desert","2 Wins","Normal Speed");
		c.preset("Points","Demolition","Neo Vegas","1,000 Score Limit","Normal Speed");
		c.preset("Team points","Team Demolition","The Blade Pit","1,000 Score Limit","Normal Speed");
		c.preset("Laser Ball trial","Team Demolition","Laser Ball","1,000 Score Limit","Normal Speed");
		return c;
	}
	Match normalise(const Match &m) const {
		Match r{rules.count(m.mode)?m.mode:modes.front(),m.arena,{}};
		if (std::find(arenas.begin(),arenas.end(),r.arena)==arenas.end()) r.arena=arenas.front();
		for (auto &[group,opts]:rules.at(r.mode)) {
			if (opts.empty()) continue;
			const auto v=m.choices.find(group);
			const auto initial=std::find_if(opts.begin(),opts.end(),[](const auto &o){return o.initial;});
			auto selected=std::find_if(opts.begin(),opts.end(),[&](const auto &o) {
				return v!=m.choices.end() ? v->second==o.name : group=="LMS Score Limit" && o.name=="2 Wins";
			});
			r.choices[group]=(selected!=opts.end()? *selected:initial!=opts.end()? *initial:opts.front()).name;
		}
		return r;
	}
	void preset(std::string title,std::string mode,std::string arena,std::string limit,std::string speed) {
		Match m{mode,arena,{}};
		m.choices={{m.limit(),limit},{"Session Speed",speed},{"Block Penetration","Block Penetration Light"},{"Crowd Response","Normal"}};
		if (normalise(m)!=m) return;
		preset_names.push_back(title);
		presets.push_back(m);
	}
};

struct RulesInput {
	bool open=false,save=false,cancel=false;
	int row=0,step=0,section=0;
};
class RulesEditor {
public:
	Match active;
	explicit RulesEditor(const std::string &mode,const std::string &arena):active{mode,arena,{}} {}
	bool opened() const { return open_; }
	bool loading() const { return !catalog_; }
	int selected() const { return selection_; }
	const Match &draft() const { return draft_; }
	std::string error;
	void populate(Choices c) { catalog_=std::move(c); }
	void open(const std::filesystem::path &path) {
		error.clear(); selection_=0; open_=true; limits_.clear();
		if (!catalog_ && !pending_.valid()) {
			// Reading descriptions may take seconds. Keep pumping both pads.
			pending_=std::async(std::launch::async,[path] {
				game::World world(path);
				return Choices::read(world);
			});
		}
		if (catalog_) { draft_=catalog_->normalise(active); rebuild(); }
	}
	void close() { open_=false; }
	std::string preset() const {
		if (catalog_) for (size_t i=0;i<catalog_->presets.size();++i)
			if (draft_==catalog_->presets[i]) return catalog_->preset_names[i];
		return "Custom";
	}
	std::string field(int at) const {
		auto label=group(at);
		if(label=="LMS Score Limit" || label=="Demolition Score Limit") return "Limit";
		return label;
	}
	std::string display(int at) const {
		auto name=value(at);
		if (name.starts_with("Block Penetration ")) name.erase(0,18);
		if (name.ends_with(" Speed")) name.resize(name.size()-6);
		if (name.ends_with(" Score Limit")) name.replace(name.size()-12,12," points");
		return name;
	}
	std::string group(int at) const {
		switch (at) {
		case 0: return "Preset";
		case 1: return "Match type";
		case 2: return "Arena";
		default: return groups_.at(size_t(at-3));
		}
	}
	std::string value(int at) const {
		if (at==0) return preset();
		if (at==1) return draft_.mode;
		if (at==2) return draft_.arena;
		return draft_.choices.at(group(at));
	}
	int count() const { return int(groups_.size())+3; }
	// Return true only on a committed change. Cancel and an unchanged
	// acceptance keep both players' original readiness.
	bool update(const RulesInput &input) {
		if (!open_) return false;
		if (input.cancel) { close(); return false; }
		if (!catalog_) {
			if (!pending_.valid() || pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return false;
			try {
				catalog_=pending_.get(); draft_=catalog_->normalise(active);
				rebuild();
			} catch (const std::exception &) {
				close(); error="Could not read match rules. Check the installed data";
			}
			return false;
		}
		if (input.section) {
			selection_ = input.section > 0 && count() > 3 ? 3 : 0;
			return false;
		}
		if (input.row) selection_=cycle(selection_,count(),input.row);
		if (input.step) adjust(input.step);
		if (!input.save || input.step || input.row) return false;
		close();
		const bool changed=catalog_->normalise(active)!=draft_ || active.mode!=draft_.mode || active.arena!=draft_.arena;
		if (changed) active=draft_;
		return changed;
	}
private:
	bool open_=false;
	int selection_=0;
	Match draft_;
	std::map<std::string,std::string> limits_;
	std::vector<std::string> groups_;
	std::optional<Choices> catalog_;
	std::future<Choices> pending_;
	static int cycle(int i,int n,int step) { return (i+n+step)%n; }
	void rebuild() {
		groups_.clear();
		for (auto &v:{draft_.limit(),std::string("Session Speed"),std::string("Block Penetration"),std::string("Crowd Response")})
			if (draft_.choices.count(v)) groups_.push_back(v);
		for (auto &[k,_]:draft_.choices)
			if (std::find(groups_.begin(),groups_.end(),k)==groups_.end()) groups_.push_back(k);
	}
	void adjust(int step) {
		auto &c=*catalog_;
		auto next=[&](const auto &v,const auto &curr) {
			auto i=std::find(v.begin(),v.end(),curr);
			return i!=v.end()?cycle(int(i-v.begin()),int(v.size()),step):step>0?0:int(v.size())-1;
		};
		if (selection_==0) {
			if (!c.presets.empty()) { draft_=c.presets[next(c.presets,draft_)]; limits_.clear(); }
		} else if (selection_==1) {
			// Toggling a rule must be reversible, even between wins
			// and points. Only the active limit is passed to the host.
			limits_[draft_.limit()]=draft_.value(draft_.limit());
			draft_.mode=c.modes[next(c.modes,draft_.mode)];
			if (limits_.count(draft_.limit())) draft_.choices[draft_.limit()]=limits_.at(draft_.limit());
			draft_=c.normalise(draft_);
		} else if (selection_==2) {
			draft_.arena=c.arenas[next(c.arenas,draft_.arena)];
		} else {
			const auto key=group(selection_);
			const auto &options=c.rules.at(draft_.mode).at(key);
			auto &name=draft_.choices.at(key);
			auto found=std::find_if(options.begin(),options.end(),[&](auto &x){return x.name==name;});
			name=options[cycle(int(found-options.begin()),int(options.size()),step)].name;
		}
		rebuild();
	}
};
} // namespace couch
