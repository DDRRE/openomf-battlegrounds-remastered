#include "host_control.h"
#include "match_catalog.h"

#include <algorithm>
#include <charconv>
#include <csignal>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>

#include "game/descriptions.h"
#include "game/netgame.h"
#include "game/runtime.h"
#include "game/session.h"
#include "net/secure.h"
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

namespace hosting {
volatile std::sig_atomic_t stop_requested = 0;
namespace {
namespace fs = std::filesystem;
using std::string;
using std::to_string;

long long unix_ms() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
string quoted_json(const string &s) {
	string r="\"";
	for (unsigned char c : s) {
		if (c=='"' || c=='\\') r.push_back('\\');
		if (c<32 || c>=127) {
			char escape[7];
			std::snprintf(escape,sizeof(escape),"\\u%04x",unsigned(c));
			r+=escape;
		} else r.push_back(char(c));
	}
	return r+'"';
}
const char *flag(bool x) { return x ? "true" : "false"; }

string file_line(const string &path,const char *what,size_t limit) {
	std::ifstream f(path,std::ios::binary);
	string s(limit+3,'\0');
	f.read(s.data(),std::streamsize(s.size()));
	if (f.bad() || !f.eof()) throw std::invalid_argument(string("cannot read a single line from --")+what);
	s.resize(size_t(f.gcount()));
	if (!s.empty() && s.back()=='\n') s.pop_back();
	if (!s.empty() && s.back()=='\r') s.pop_back();
	if (s.empty() || s.size()>limit || s.find_first_of("\r\n\0",0,3)!=s.npos)
		throw std::invalid_argument(string("invalid line in --")+what);
	return s;
}

bool replace_status(const string &path,const string &value,[[maybe_unused]] bool during_play) {
#ifdef _WIN32
	const auto pid=GetCurrentProcessId();
#else
	const auto pid=getpid();
#endif
	const auto temp=path+".next."+to_string(pid);
	// Exclusive creation and a same-directory rename. Readers see a complete heartbeat.
#ifdef _WIN32
	int fd=_wopen(fs::path(temp).c_str(),_O_CREAT|_O_EXCL|_O_BINARY|_O_WRONLY,_S_IREAD|_S_IWRITE);
	FILE *f=fd<0 ? nullptr : _fdopen(fd,"wb");
	if (!f && fd>=0) _close(fd);
#else
	FILE *f=std::fopen(temp.c_str(),"wbx");
#endif
	if (!f) throw std::runtime_error("cannot create temporary file next to --status-file");
	const bool ok=std::fwrite(value.data(),1,value.size(),f)==value.size();
	const bool closed=std::fclose(f)==0;
	std::error_code error;
	if (ok && closed) {
#ifdef _WIN32
		// A status reader may not grant FILE_SHARE_DELETE. Do not stall or
		// terminate an active match while a dashboard holds the old file.
		const auto from=fs::path(temp), to=fs::path(path);
		const int attempts=during_play ? 1 : 60;
		for (int i=0;i<attempts;++i) {
			if (MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING)) {
				error.clear();
				break;
			}
			const auto code=GetLastError();
			error={int(code),std::system_category()};
			if (code!=ERROR_SHARING_VIOLATION && code!=ERROR_ACCESS_DENIED && code!=ERROR_LOCK_VIOLATION) break;
			if (during_play) {
				std::error_code cleanup;
				if (fs::remove(from,cleanup)) return false;
				break;
			}
			if (i+1<attempts) Sleep(10);
		}
#else
		fs::rename(temp,path,error);
#endif
	}
	if (!ok || !closed || error) {
		std::error_code cleanup;
		fs::remove(temp,cleanup);
		throw std::runtime_error("cannot atomically replace --status-file"+(error ? ": "+error.message() : string()));
	}
	return true;
}

using match_catalog::members;
using match_catalog::rules_for;
string array_json(const std::set<string> &values) {
	string s="[";
	for (auto &v:values) {
		if (s.size()>1) s+=",";
		s+=quoted_json(v);
	}
	return s+"]";
}
string rule_list(const de::World &data,const std::set<string> &modes,bool json) {
	string out;
	for (const auto &mode:modes) {
		if (json) out+=(out.empty()?"":",")+quoted_json(mode)+":{";
		bool first=true;
		for (auto &[key,choices]:rules_for(data,mode)) {
			auto found=std::find_if(choices.begin(),choices.end(),[](auto &c){return c.initial;});
			auto &initial=(found==choices.end()?choices.front():*found).name;
			if (json) out+=(first?"":",")+quoted_json(key)+":{\"default\":"+quoted_json(initial)+",\"choices\":[";
			first=false;
			for (size_t i=0;i<choices.size();++i) {
				const auto &name=choices[i].name;
				if (json) out+=(i?",":"")+quoted_json(name);
				else out+="rule\t"+mode+"\t"+key+"\t"+name+(initial==name?"\t(default)":"")+"\n";
			}
			if (json) out+="]}";
		}
		if (json) out+="}";
	}
	return json ? "{"+out+"}" : out;
}
}  // namespace

Control::~Control() {
	if (started_ && !finished_) failed("host left before a clean shutdown");
	if (events_) std::fclose(events_);
}

std::optional<int> Control::configure(game::World &world) {
	auto &o=options;
	if (!world.data().file("COREMeshes") || !world.data().file("Fighter"))
		throw std::runtime_error("incomplete game data. Supply Data and the adjacent Engine/Core.ModuleDLL as a resource");
	if (o.host || o.list) {
		const auto modes=members(world,"MatchServer",true);
		const auto arenas=members(world,"EnvironmentMultiplayer",false);
		if (o.list) {
			const string rules=rule_list(world.data(),modes,o.json);
			if (o.json) printf("{\"modes\":%s,\"arenas\":%s,\"rules\":%s}\n",array_json(modes).c_str(),array_json(arenas).c_str(),rules.c_str());
			else {
				for (const auto &x:modes) printf("match\t%s\n",x.c_str());
				for (const auto &x:arenas) printf("arena\t%s\n",x.c_str());
				printf("%s",rules.c_str());
			}
			return 0;
		}
		if (!modes.count(o.match)) throw std::invalid_argument("unknown multiplayer --host name, see --list");
		for (auto &v:o.choose) {
			if (!arenas.count(v)) continue;
			if (!o.arena.empty() && o.arena!=v) throw std::invalid_argument("select one arena for a dedicated match");
			o.arena=v;
		}
		const auto rules=rules_for(world.data(),o.match);
		if (o.limit) {
			if (rules.count("LMS Score Limit")) o.rules.push_back(o.limit==1?"One Win":to_string(o.limit)+" Wins");
			else if (rules.count("Demolition Score Limit")) {
				auto points=to_string(o.limit);
				for (int i=int(points.size())-3;i>0;i-=3) points.insert(size_t(i),1,',');
				o.rules.push_back(points+" Score Limit");
			} else throw std::invalid_argument("no --limit rule for the selected match");
		}
		std::map<string,string> selected;
		auto select=[&](const string &v,bool strict) {
			for (const auto &[key,entries]:rules) {
				if (!std::any_of(entries.begin(),entries.end(),[&](auto &e){return e.name==v;})) continue;
				auto [it,first]=selected.emplace(key,v);
				if (!first && it->second!=v) throw std::invalid_argument("two different choices for "+key);
				return;
			}
			if (strict) throw std::invalid_argument("unknown rule for "+o.match+" ("+v+"), see --list");
		};
		for (auto &v:o.choose) if (!arenas.count(v)) select(v,o.dedicated);
		for (auto &v:o.rules) { select(v,true); o.choose.push_back(v); }
		modifiers_="{";
		for (const auto &[key,entries]:rules) {
			auto initial=std::find_if(entries.begin(),entries.end(),[](const auto &e){return e.initial;});
			const auto &choice=selected.count(key) ? selected.at(key) : (initial==entries.end()?entries.front():*initial).name;
			if (modifiers_.size()>1) modifiers_+=",";
			modifiers_+=quoted_json(key)+":"+quoted_json(choice);
		}
		modifiers_+="}";
		if (o.arena.empty()) o.arena="The Desert";
		if (!arenas.count(o.arena)) throw std::invalid_argument("unknown multiplayer --arena name, see --list");
		if (std::find(o.choose.begin(),o.choose.end(),o.arena)==o.choose.end()) o.choose.push_back(o.arena);
		world.registry["Network\\Max Clients"]=to_string(o.players);
	} else if (!o.match.empty() && !world.data().find("Description\\SessionMaster",o.match))
		throw std::invalid_argument("unknown offline --launch name");
	if (!o.name.empty()) world.registry[o.host ? "Network\\Server Name" : "Network\\Player Name"]=o.name;
	if (!o.password_file.empty()) world.registry["Network\\Server Password"]=file_line(o.password_file,"password-file",255);
	if (!o.identity_file.empty()) {
		auto seed=file_line(o.identity_file,"identity-file",64);
		if (!net::Identity::from_hex(seed)) throw std::invalid_argument("invalid --identity-file format");
		world.registry["Network\\Host Key"]=seed;
	}
	if (o.validate) {
		if (o.json) publish("validated",0,true);
		else printf("Validation OK. %zu data groups, protocol %d, %s / %s. No socket opened.\n",world.data().files().size(),
		            int(game::kNetProtocol),o.match.c_str(),o.arena.c_str());
		return 0;
	}
	return {};
}

void Control::publish(const string &phase,int tick,bool force,const string &message) {
	auto now=Clock::now();
	const bool transition=phase!=phase_ || force;
	if (!transition && now-last_heartbeat<std::chrono::milliseconds(status_pending_ ? 120 : 1000)) return;
	phase_=phase;
	last_heartbeat=now;
	auto &o=options;
	const bool live=phase=="starting" || phase=="ready" || phase=="draining" || phase=="running";
	const bool ready=phase=="ready";
	const bool available=ready && users_+(o.dedicated ? 0 : 1)<o.players;
	string line="{\"schema\":1,\"unix_ms\":"+to_string(unix_ms())+
	            ",\"live\":"+flag(live)+",\"ready\":"+flag(ready)+",\"available\":"+flag(available)+
	            ",\"phase\":"+quoted_json(phase)+",\"tick\":"+to_string(tick)+
	            ",\"remote_players\":"+to_string(users_)+",\"capacity\":"+to_string(o.players)+
	            ",\"port\":"+to_string(o.port)+",\"dedicated\":"+flag(o.dedicated)+
	            ",\"mode\":"+quoted_json(o.match)+",\"arena\":"+quoted_json(o.arena)+
	            ",\"protocol\":"+to_string(game::kNetProtocol);
	if (!modifiers_.empty()) line+=",\"rules\":"+modifiers_;
	if (phase=="stopped" && completed_) line+=",\"reason\":\"match_complete\"";
	if (!message.empty()) line+=",\"message\":"+quoted_json(message);
	line+="}\n";
	if (transition && events_) {
		std::fwrite(line.data(),1,line.size(),events_);
		std::fflush(events_);
	} else if (transition && !o.json) {
		std::fprintf(stderr,"[host] %s tick %d, %d remote players\n",phase.c_str(),tick,users_);
	}
	if (started_ && !o.status_file.empty()) {
		const bool written=replace_status(o.status_file,line,live && phase!="starting");
		if (!written && !status_pending_) std::fprintf(stderr,"[host] status file busy, retrying while the match continues\n");
		if (written && status_pending_) std::fprintf(stderr,"[host] status publication resumed\n");
		status_pending_=!written;
	}
}

int Control::probe() const {
	// Read only this binary's versioned, fixed-order heartbeat. Never search
	// arbitrary text for "ready", which could match a name or a previous row.
	auto reject=[](const char *reason){std::fprintf(stderr,"probe failed: %s\n",reason);return 1;};
	std::ifstream f(options.status_file,std::ios::binary);
	char line[8192];
	if (!f.getline(line,sizeof(line)) || f.peek()!=EOF) return reject("missing or unreadable heartbeat");
	std::string_view s=line;
	auto take=[&](std::string_view token) {
		if (!s.starts_with(token)) return false;
		s.remove_prefix(token.size());
		return true;
	};
	if (!s.ends_with("}") || !take("{\"schema\":1,\"unix_ms\":")) return reject("invalid heartbeat");
	long long ts=0;
	auto r=std::from_chars(s.data(),s.data()+s.size(),ts);
	if (r.ec!=std::errc{} || ts<=0) return reject("invalid time");
	s.remove_prefix(size_t(r.ptr-s.data()));
	auto status=[&](const char *prefix, bool &v) {
		if (!take(prefix)) return false;
		v=take("true");
		return v || take("false");
	};
	bool live=false,ready=false,available=false;
	if (!status(",\"live\":",live) || !status(",\"ready\":",ready) || !status(",\"available\":",available) ||
	    !take(",\"phase\":\"")) return reject("invalid heartbeat fields");
	const auto age=unix_ms()-ts;
	if (age<0 || age>options.stale_seconds*1000LL) return reject("stale heartbeat");
	if (!live || (options.probe!="live" && !ready) || (options.probe=="available" && !available)) return reject("state");
	return 0;
}

// Only trust the last live host tick. The scripts also award a win when
// a peer leaves, so both competitors must still own their slots. Reading
// current script states neither calls a script nor changes the result.
static bool scored_match(game::World &world) {
	auto *s=world.session.get();
	if (!s || s->owner || !s->begun || s->net_status!=1000) return false;
	int players=0;
	for (const auto &c:s->clients)
		if (c->active && c->slot && c->slot->client==c.get()) ++players;
	if (players<2) return false;
	bool ending=false,limit=false;
	for (auto *b:world.brain_list(s->obj)) {
		const auto *m=b->exec ? b->exec->current_state() : nullptr;
		if (!m) continue;
		const std::string_view state=m->cm->signature;
		ending|=state.ends_with(":EndingSession()");
		limit|=state=="BScoreLimit:LimitHit()";
	}
	return ending && limit;
}

bool Control::step(game::NetGame &net,game::World &world,int tick) {
	using State=game::NetGame::State;
	const auto now=Clock::now();
	const int previous=users_;
	users_=int(net.connected_players());
	if (users_>0) saw_player_=true;
	if (users_==0 && previous>0) empty_since=now;
	if (stop_requested && !draining_) {
		draining_=true;
		net.drain();
		deadline=now+std::chrono::seconds(options.drain_seconds);
	}
	if (!draining_ && options.host && net.state()!=State::Hosting) {
		if (scored_end_ && world.sessions.empty() && net.state()==State::Closed) {
			completed_=true;
			return false;
		}
		throw std::runtime_error("match stopped hosting");
	}
	const bool ready=options.host && net.state()==State::Hosting && world.session && world.session->begun;
	const bool scored=ready && users_+int(!options.dedicated)>=2 && scored_match(world);
	if (scored!=scored_end_ && getenv("OPENBG_HOST_TRACE"))
		std::fprintf(stderr,"[host] scored match %d at tick %d, %d peers\n",scored,tick,users_);
	scored_end_=scored;
	publish(draining_ ? "draining" : ready ? "ready" : options.host ? "starting" : "running",tick,previous!=users_);
	if (draining_) return users_>0 && now<deadline;
	return !(options.empty_seconds>0 && saw_player_ && users_==0 && now-empty_since>=std::chrono::seconds(options.empty_seconds));
}
void Control::stop(int tick) {
	publish("stopped",tick,true);
	finished_=true;
}
void Control::failed(const string &message) noexcept {
	finished_=true;
	std::fprintf(stderr,"openbg-host: %s\n",message.c_str());
	try { publish("failed",0,true,message); }
	catch (...) { std::fprintf(stderr,"openbg-host: cannot publish failure status\n"); }
}
}  // namespace hosting
