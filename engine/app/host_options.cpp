#include "host_control.h"
#include "game/netgame.h"

#include <algorithm>
#include <charconv>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string_view>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace hosting {
namespace {
const char help[] = R"txt(OpenBG match host
  openbg-host --data /game/Data --host "Last Man Standing" --arena "The Desert"
  openbg-host --data /game/Data --list
  openbg-host --probe ready --status-file /run/openbg/status.json

Session
  --data DIR            Original Data directory, also accepted as the first argument
  --host NAME           Start a match. Defaults to Last Man Standing
  --arena NAME          Arena description as shown by --list. Default "The Desert"
  --limit N             Wins in Standing or points in Demolition. See --list
  --rule NAME           Exact rule name, including commas. Repeat per setting
  --choose CSV          Session choices, or pilot and robot for a player
  --max-players N       Client capacity from 1 to 16. Default 16
  --name TEXT           Server browser name or joining player name
  --bind IPv4           Default 127.0.0.1. Use 0.0.0.0 for all interfaces
  --port N              Exact UDP port. Default 2002. A busy port fails startup
  --password-file PATH  Read the game password from a single line
  --identity-file PATH  Read a persistent host seed in the engine's hex format
  --addon FILE          Add a DEObjects file. Repeat in the same order on each peer
  --validate            Inspect data and requested settings without opening a socket
  --list                Print modes, arenas, rule names and their defaults

Lifecycle
  --status-file PATH    Atomically replace this local JSON heartbeat every second
  --log-format FORMAT   text or json. JSON events on stdout, engine output on stderr
  --probe KIND          live, ready or available. No game data or network required
  --stale-after N       Probe freshness in seconds, default 10
  --drain-seconds N     Stop new joins on SIGTERM or Ctrl+C and allow up to N seconds
                        for existing peers to leave. Default 0
  --exit-empty N        Exit N seconds after the last remote leaves. 0 disables
  --frames N            Exit after a fixed number of updates, for local testing
  --version             Engine version and network protocol
  --help                This message

Compatibility
  --dedicated           No local player. This is the default
  --listen              Include a local slot. Supply its pilot and robot in --choose
  --lan                 Shorthand for --bind 0.0.0.0. No lobby registration
  --join HOST:PORT      Headless peer for integration checks. Supply --choose
  --team N              Pick team 1 or 2 on an unattended client or --listen
  --launch NAME         Offline test. Requires --frames
  --headless [N]        Already headless. Optional frame limit
  --no-mods             Already the default. Only explicit --addon files are used

Environment options use OPENBG_HOST_ and uppercase option names with underscores.
For example OPENBG_HOST_DATA, OPENBG_HOST_PORT and OPENBG_HOST_LOG_FORMAT.
Command-line values win. Secret contents should never be put on the command line.
)txt";

int number(std::string_view value,int min,int max,const std::string &key) {
	int n=0;
	auto r=std::from_chars(value.data(),value.data()+value.size(),n);
	if (r.ec!=std::errc{} || r.ptr!=value.data()+value.size() || n<min || n>max)
		throw std::invalid_argument("expected "+std::to_string(min)+".."+std::to_string(max)+" for --"+key);
	return n;
}
void ipv4(std::string_view s) {
	for (int i=0;i<4;++i) {
		auto dot=s.find('.');
		auto part=s.substr(0,dot);
		if ((part.size()>1 && part.front()=='0') || ((i==3)!=(dot==s.npos)))
			throw std::invalid_argument("expected a dotted IPv4 address for --bind");
		number(part,0,255,"bind");
		if (dot!=s.npos) s.remove_prefix(dot+1);
	}
}
void choices(const std::string &s,std::vector<std::string> &out) {
	if (!s.empty() && s.back()==',') throw std::invalid_argument("empty entry in --choose");
	for (size_t start=0; start<s.size();) {
		size_t comma=s.find(',',start);
		auto v=s.substr(start,comma-start);
		auto b=v.find_first_not_of(" \t");
		if (b==std::string::npos) throw std::invalid_argument("empty entry in --choose");
		out.push_back(v.substr(b,v.find_last_not_of(" \t")-b+1));
		if (comma==std::string::npos) break;
		start=comma+1;
	}
}
}  // namespace

extern volatile std::sig_atomic_t stop_requested;
std::optional<int> Control::parse(int argc,char **argv) {
	try {
		std::map<std::string,std::string> fields;
		for (std::string k : {"data","host","arena","name","choose","limit","team","max-players","bind","port","password-file","identity-file",
		                      "status-file","log-format","stale-after","drain-seconds","exit-empty","frames"}) {
			std::string env = "OPENBG_HOST_";
			for (char c : k) env.push_back(c=='-' ? '_' : char(c-'a'+'A'));
			const char *value=getenv(env.c_str());
			fields.emplace(k,value ? value : "");
		}
		std::string offline;
		bool explicit_host=false, explicit_port=false, given_choose=false;
		for (int i=1; i<argc; ++i) {
			std::string key=argv[i];
			if (key=="--help" || key=="-h") { puts(help); return 0; }
			if (key=="--version") {
				printf("OpenBG host %s, protocol %d\n",game::net_engine_version(),int(game::kNetProtocol));
				return 0;
			}
			if (i==1 && !key.starts_with("-")) { fields["data"]=key; continue; }
			if (key=="--validate") { options.validate=true; continue; }
			if (key=="--list") { options.list=true; continue; }
			if (key=="--lan") { fields["bind"]="0.0.0.0"; continue; }
			if (key=="--dedicated" || key=="dedicatedserver") { options.dedicated=true; continue; }
			if (key=="--listen") { options.dedicated=false; continue; }
			if (key=="--no-mods") continue;
			if (key=="--headless") {
				if (i+1<argc && argv[i+1][0]!='-') fields["frames"]=argv[++i];
				continue;
			}
			if (!key.starts_with("--")) throw std::invalid_argument("unexpected positional argument");
			key.erase(0,2);
			size_t eq=key.find('=');
			auto val=eq!=key.npos ? key.substr(eq+1) : (i+1<argc ? std::string(argv[++i]) : std::string{});
			key=key.substr(0,eq);
			if (val.empty() || val.starts_with("--")) throw std::invalid_argument("missing value for --"+key);
			if (key=="addon") options.addons.emplace_back(val);
			else if (key=="rule") options.rules.push_back(val);
			else if (key=="join") options.join=val;
			else if (key=="probe") options.probe=val;
			else if (key=="launch") offline=val;
			else if (key=="choose" && given_choose) fields[key]+=","+val;
			else if (fields.count(key)) {
				fields[key]=val;
				if (key=="choose") given_choose=true;
				if (key=="host") explicit_host=true;
				if (key=="port") explicit_port=true;
			} else throw std::invalid_argument("unknown option --"+key);
		}
		auto get_number=[&](const std::string &k,int low,int high,int fallback) {
			return fields[k].empty() ? fallback : number(fields[k],low,high,k);
		};
		auto &o=options;
		o.status_file=fields["status-file"];
		o.stale_seconds=get_number("stale-after",2,3600,10);
		if (!o.probe.empty()) {
			if (o.status_file.empty()) throw std::invalid_argument("--probe requires --status-file");
			if (o.probe!="live" && o.probe!="ready" && o.probe!="available") throw std::invalid_argument("unknown health probe");
			return probe();
		}
		o.data=fields["data"];
		if (o.data.empty()) throw std::invalid_argument("missing --data DIR");
		// A trailing slash otherwise makes the loader look under Data/Engine.
		auto data_path=std::filesystem::path(o.data).lexically_normal();
		if (!data_path.has_filename() && data_path!=data_path.root_path()) data_path=data_path.parent_path();
		o.data=data_path.string();
		if (int(explicit_host)+int(!offline.empty())+int(!o.join.empty())>1)
			throw std::invalid_argument("use exactly one of --host, --join or --launch");
		o.host=offline.empty() && o.join.empty();
		o.dedicated=o.dedicated && o.host;
		o.match=o.host ? (fields["host"].empty() ? "Last Man Standing" : fields["host"]) : offline;
		o.frames=get_number("frames",1,std::numeric_limits<int>::max(),o.frames);
		if (!offline.empty() && fields["frames"].empty()) throw std::invalid_argument("--launch requires a frame limit");
		o.name=fields["name"];
		if (o.name.size()>64 || o.name.find_first_of("\r\n")!=o.name.npos) throw std::invalid_argument("invalid --name");
		o.port=get_number("port",1,65535,2002);
		if (!o.join.empty() && o.join.find(':')==std::string::npos && (explicit_port || !fields["port"].empty()))
			o.join+=":"+std::to_string(o.port);
		o.players=get_number("max-players",1,16,16);
		o.limit=get_number("limit",1,1000000,0);
		o.team=get_number("team",1,2,0);
		if (o.team && (o.dedicated || (!o.host && o.join.empty())))
			throw std::invalid_argument("--team requires --listen or --join");
		if (!o.host && (o.limit || !o.rules.empty())) throw std::invalid_argument("--limit and --rule require a host");
		o.drain_seconds=get_number("drain-seconds",0,3600,0);
		o.empty_seconds=get_number("exit-empty",0,86400,0);
		if (!fields["bind"].empty()) o.bind=fields["bind"];
		ipv4(o.bind);
		o.password_file=fields["password-file"];
		o.identity_file=fields["identity-file"];
		auto overlaps=[&](const std::string &src) {
			if (src.empty()) return false;
			std::error_code ec;
			if (std::filesystem::equivalent(o.status_file,src,ec)) return true;
			return std::filesystem::absolute(src).lexically_normal()==std::filesystem::absolute(o.status_file).lexically_normal();
		};
		if (!o.status_file.empty() && (overlaps(o.identity_file) || overlaps(o.password_file)))
			throw std::invalid_argument("the heartbeat needs a separate output path");
		o.arena=fields["arena"];
		choices(fields["choose"],o.choose);
		if (o.host && !o.dedicated && o.choose.empty()) throw std::invalid_argument("--listen requires --choose pilot,robot");
		auto &format=fields["log-format"];
		if (format!="" && format!="json" && format!="text") throw std::invalid_argument("use --log-format text or json");
		o.json=format=="json";
		if (o.json && !o.list) {
#ifdef _WIN32
			events_=_fdopen(_dup(_fileno(stdout)),"wb");
			if (!events_ || _dup2(_fileno(stderr),_fileno(stdout))<0)
#else
			events_=fdopen(dup(fileno(stdout)),"w");
			if (!events_ || dup2(fileno(stderr),fileno(stdout))<0)
#endif
				throw std::runtime_error("cannot open event log");
		}
		std::signal(SIGINT,[](int){stop_requested=1;});
		std::signal(SIGTERM,[](int){stop_requested=1;});
		started_=!o.list && !o.validate;
		if (started_) publish("starting",0,true);
		if (!std::filesystem::is_directory(o.data)) throw std::invalid_argument("data directory does not exist");
		return {};
	} catch (const std::exception &e) {
		failed(e.what());
		fprintf(stderr,"Try openbg-host --help for usage.\n");
		return 2;
	}
}
}  // namespace hosting
