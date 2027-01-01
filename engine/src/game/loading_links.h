// A newly sequenced client can own an arena before all of its managers
// exist on the host. Resolve early requests on creation, without changing
// the session protocol, client clocks, or the order of simulation work.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace game {
class LoadingLinks {
public:
	static constexpr uint32_t grace_ms=3000;
	void begin(uint32_t now) {
		if (!active(now)) pending_.clear();
		start_=now;
		open_=true;
	}
	void reset() { pending_.clear(); open_=false; }
	bool pending(uint32_t now) {
		if (!active(now)) reset();
		return !pending_.empty();
	}
	bool defer(const std::string &id,uint32_t now) {
		if (!active(now)) return false;
		// The ordinary once-per-second request is still available for a
		// large load. Never remember an unbounded collection of names.
		if (!id.empty() && id.size()<=512 && pending_.size()<256 &&
		    std::find(pending_.begin(),pending_.end(),id)==pending_.end()) pending_.push_back(id);
		return true;
	}
	template<class Lookup>
	void resolve(uint32_t now,Lookup lookup) {
		if (!pending(now)) return;
		std::erase_if(pending_,lookup);
	}
private:
	uint32_t start_=0;
	bool open_=false;
	std::vector<std::string> pending_;
	bool active(uint32_t now) const { return open_ && now-start_<grace_ms; }
};
} // namespace game
