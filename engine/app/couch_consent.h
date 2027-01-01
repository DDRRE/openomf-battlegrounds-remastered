// Both seated players deliberately request exit. A button held through
// focus, a keyboard claim or a change of owner cannot supply the vote.
#pragma once
#include <array>
#include <cstdint>

namespace couch {
// A short press is a normal menu action on release, or a local veto
// while a vote is open. A vote consumes its own release, even after
// cancellation. No action may survive losing focus or changing owner.
struct LeaveButton {
	static constexpr uint32_t hold_ms=1100;
	uint32_t generation=0, started=0;
	bool held=false, tap=false, completed=false, menu=false;
	int start_page=0;
	void update(uint32_t now, uint32_t owner, bool ready, bool pressed, bool down,
	            bool voting=false, int page=0, bool other_press=false) {
		tap=false; completed=false;
		if (generation!=owner || !ready) {
			generation=owner;
			held=false;
			return;
		}
		if (pressed && !held) { held=true; started=now; menu=true; start_page=page; }
		if (voting || other_press || page!=start_page) menu=false;
		if (held && !down) {
			completed=now-started>=hold_ms;
			tap=!completed;
			held=false;
		}
	}
};

class Consent {
public:
	struct Actions {
		uint32_t generation=0;
		bool occupied=false, held=false, cancel=false;
	};
	using Inputs=std::array<Actions,2>;
	bool waiting(int i) const { return votes_[i]; }
	bool open() const { return votes_[0] || votes_[1]; }
	uint32_t seconds(uint32_t now) const {
		if (!open() || now-since_>=8000) return 0;
		return (8000-(now-since_)+999)/1000;
	}
	bool update(uint32_t now,bool focused,const Inputs &in) {
		bool changed=false;
		for(int i:{0,1}) {
			changed|=generation_[i]!=in[i].generation;
			generation_[i]=in[i].generation;
		}
		if (!focused || changed || (open() &&
		    (now-since_>=8000 || in[0].cancel || in[1].cancel))) {
			clear();
			return false;
		}
		for (int i:{0,1}) {
			if (!in[i].held) { armed_[i]=true; timing_[i]=false; }
			if (!in[i].occupied || !armed_[i] || !in[i].held) continue;
			if (!timing_[i]) { started_[i]=now; timing_[i]=true; }
			if (!votes_[i] && now-started_[i]>=LeaveButton::hold_ms) {
				if (!open()) since_=now;
				votes_[i]=true;
			}
		}
		return votes_[0] && votes_[1];
	}
private:
	void clear() {
		votes_={}; armed_={}; timing_={};
	}
	std::array<uint32_t,2> started_{},generation_{};
	std::array<bool,2> votes_{},armed_{},timing_{};
	uint32_t since_=0;
};
} // namespace couch
