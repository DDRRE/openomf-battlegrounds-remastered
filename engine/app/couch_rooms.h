// Keep the shared selection attached to one advertised game. A typed
// address uses only unicast, even when another machine is on this LAN.
#pragma once
#include "game/netgame.h"
#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace couch {
using DataHash=std::array<uint8_t,16>;
// Only the private status file of the child we launched can indicate a
// completed match. A successful process exit alone also covers timeouts.
inline bool match_complete(bool clean,std::string_view line) {
	constexpr std::string_view prefix="{\"schema\":1,\"unix_ms\":";
	if (!clean || !line.starts_with(prefix)) return false;
	line.remove_prefix(prefix.size());
	const auto n=line.find_first_not_of("0123456789");
	if (n==0 || n==line.npos) return false;
	line.remove_prefix(n);
	return line.starts_with(",\"live\":false,\"ready\":false,\"available\":false,\"phase\":\"stopped\",") &&
	       line.ends_with(",\"reason\":\"match_complete\"}");
}
struct Listing {
	net::Address address;
	game::NetServerInfo info;
	uint32_t heard=0;
	bool same_room(const Listing &other) const {
		return address==other.address && info.instance==other.info.instance &&
		       info.server_name==other.info.server_name && info.session_name==other.info.session_name;
	}
	std::string problem(const DataHash &data,int seats=2) const {
		if (info.protocol!=game::kNetProtocol || info.version!=game::net_engine_version()) return "Different game version";
		if (data!=info.data_hash) return "Different game data";
		if (info.password) return "Password required. Choose an open match";
		if (info.max_players<=0) return "Waiting for the host to open";
		const int free=info.max_players-info.players;
		if (free<seats) return free<1 ? "Match full" : "Only one place left. Two required";
		return {};
	}
	std::string retry_problem(const Listing &fresh,const DataHash &data,int vacancies=1) const {
		if (!info.instance || !same_room(fresh)) return "Host changed. Choose the room again";
		return fresh.problem(data,vacancies);
	}
	std::string description() const {
		auto clean=[](std::string s) {
			if (s.size()>34) s.resize(34);
			for (char &c:s) if (c<' ' || c>'~') c=' ';
			return s;
		};
		return clean(info.server_name)+"   /   "+clean(info.session_name)+"   /   "+address.text()+"   /   "+
		       std::to_string(info.players)+" of "+std::to_string(info.max_players)+(info.playing?"   /   Playing":"   /   Lobby");
	}
};

// Keep entries in discovery order. Arrival, expiry and sorting cannot
// redirect an existing selection or preserve consent across replacement.
struct Listings {
	std::vector<Listing> entries;
	std::optional<Listing> selected;
	bool changed=false;
	void add(const Listing &row) {
		auto it=std::find_if(entries.begin(),entries.end(),[&](const Listing &e){return e.address==row.address;});
		if (it==entries.end()) {
			if (entries.size()>=64) return;
			// A broadcast and the loopback query often reach the same host.
			for (const auto &e:entries) if (row.info.instance && row.info.instance==e.info.instance &&
				e.address.port==row.address.port && row.info.server_name==e.info.server_name) return;
			entries.push_back(row);
		} else *it=row;
		if (!selected || selected->address==row.address) {
			if (!selected || !row.same_room(*selected) || selected->info.playing!=row.info.playing) changed=true;
			selected=row;
		}
	}
	void expire(uint32_t now) {
		std::erase_if(entries,[&](const Listing &e){return now-e.heard>3500;});
		if (selected && now-selected->heard>3500) { selected.reset(); changed=true; }
	}
	void move(int step) {
		if (entries.empty()) return;
		auto it=std::find_if(entries.begin(),entries.end(),[&](const auto &e){return selected && selected->same_room(e);});
		int n=int(entries.size());
		int at=it==entries.end() ? (step>0?0:n-1) : (int(it-entries.begin())+n+step)%n;
		if (!selected || !selected->same_room(entries[at])) changed=true;
		selected=entries[at];
	}
};

// Approval requires an additional reply on a fresh socket after both
// confirmations. The server still makes each final admission decision.
class Browser {
public:
	Browser(const std::string &target,uint16_t port,const DataHash &data):port_(port),data_(data) {
		if (!target.empty()) {
			std::string error;
			if (!net::resolve(target,port,direct_.emplace(),&error) || !direct_->ip || direct_->ip==0xffffffffu)
				throw std::runtime_error("Cannot resolve LAN match "+target);
		}
		if (!scan_.ok()) throw std::runtime_error("Cannot open the game discovery socket");
	}
	bool changed() { bool v=list_.changed; list_.changed=false; return v; }
	bool pending() const { return bool(confirm_); }
	void cancel() { confirm_.reset(); result_.reset(); }
	void move(int step) { if (!direct_) { cancel(); list_.move(step); message_.clear(); } }
	std::string line() const {
		if (list_.selected) return list_.selected->description();
		return direct_ ? "Waiting for "+direct_->text() : "Looking for LAN matches on UDP "+std::to_string(port_);
	}
	std::string problem() const {
		if (!list_.selected) return "No reply yet. Check the host and port";
		return list_.selected->problem(data_);
	}
	std::string hint() const {
		if (pending()) return "Checking both places with the host";
		auto fail=problem();
		if (!fail.empty()) return fail;
		if (!message_.empty()) return message_;
		return direct_ ? "Two places available. Confirm with both players" :
		       "P1   Left / Right to choose a match     Both players confirm";
	}
	void confirm(uint32_t now) {
		if (pending() || !problem().empty()) return;
		message_.clear();
		target_=*list_.selected;
		confirm_=std::make_unique<net::Discovery>();
		began_=sent_=now;
		confirm_->query(target_.address);
	}
	std::optional<net::Address> result() const { return result_; }
	const Listing &approved() const { return target_; }
	const DataHash &data() const { return data_; }
	void update(uint32_t now) {
		if (result_) return;
		if (pending()) {
			net::Discovery::Reply r;
			for (int k=0;k<32 && confirm_->receive(r);++k) {
				Listing e{r.from,{},now};
				if (!(e.address==target_.address) || !game::decode_server_info(r.info,e.info) || e.info.port!=e.address.port) continue;
				list_.add(e);
				cancel();
				if (target_.same_room(e) && target_.info.playing==e.info.playing && e.problem(data_).empty()) result_=e.address;
				else { message_="Match changed. Confirm again"; list_.changed=true; }
				return;
			}
			if (now-began_>=2300) {
				cancel(); list_.selected.reset(); list_.changed=true;
				message_="The host did not reply. Confirm again";
			} else if (now-sent_>=300) { sent_=now; confirm_->query(target_.address); }
			return;
		}
		if (!queried_ || now-scan_time_>=500) {
			queried_=true; scan_time_=now;
			if (direct_) scan_.query(*direct_);
			else scan_.query_broadcast(port_);
		}
		net::Discovery::Reply r;
		for (int k=0;k<64 && scan_.receive(r);++k) {
			if (direct_ && !(r.from==*direct_)) continue;
			Listing e{r.from,{},now};
			if (!game::decode_server_info(r.info,e.info) || !e.info.port || e.info.port!=r.from.port) continue;
			list_.add(e);
		}
		list_.expire(now);
	}
private:
	uint16_t port_;
	DataHash data_;
	net::Discovery scan_;
	std::unique_ptr<net::Discovery> confirm_;
	std::optional<net::Address> direct_,result_;
	Listings list_;
	Listing target_;
	uint32_t scan_time_=0,sent_=0,began_=0;
	bool queried_=false;
	std::string message_;
};
// One outstanding request per missing seat. Its fresh unicast socket is
// destroyed on cancellation, so a late result cannot approve the next try.
struct Retry {
	std::unique_ptr<net::Discovery> channel;
	uint32_t began=0,sent=0,owner=0;
	std::string message;
	bool pending() const { return bool(channel); }
	void cancel(std::string why={}) { channel.reset(); message=std::move(why); }
	void begin(const Browser &browser,uint32_t now,uint32_t epoch) {
		owner=epoch; began=sent=now;
		channel=std::make_unique<net::Discovery>();
		if (!channel->ok()) { cancel("Could not check the host"); return; }
		message="Checking the original match";
		channel->query(browser.approved().address);
	}
	bool poll(const Browser &browser,uint32_t now,int vacancies=1) {
		if (!pending()) return false;
		const auto &original=browser.approved();
		if (now-began>=2300) { cancel("No reply from the original host"); return false; }
		net::Discovery::Reply r;
		for (int n=0;n<16 && channel->receive(r);++n) {
			Listing next{r.from,{},now};
			if (!(next.address==original.address) || !game::decode_server_info(r.info,next.info) ||
			    next.info.port!=next.address.port) continue;
			cancel(original.retry_problem(next,browser.data(),vacancies));
			return message.empty();
		}
		if (now-sent>=300) { sent=now; channel->query(original.address); }
		return false;
	}
};
} // namespace couch
