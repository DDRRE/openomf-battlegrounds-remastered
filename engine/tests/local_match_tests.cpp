// Regression checks shared by the dedicated build and both local players.
#include "couch_rooms.h"
#include "couch_rules.h"
#include "couch_consent.h"
#include "game_view.h"
#include "game/ui.h"
#include <cstdio>
#include <chrono>
#include <thread>
#include <filesystem>
#include <map>
#include <string>

namespace {
int failures=0;
void check(bool ok,const char *what) {
	printf("%s %s\n",ok?"ok":"FAIL",what);
	if (!ok) ++failures;
}

void results() {
	const std::string header=R"({"schema":1,"unix_ms":1701,"live":false,"ready":false,"available":false,"phase":)";
	const std::string complete=header+R"("stopped","tick":913,"reason":"match_complete"})";
	check(couch::match_complete(true,complete),"A completed private match can return to the room");
	check(!couch::match_complete(false,complete),"An abnormal child exit overrides a result file");
	check(!couch::match_complete(true,header+R"("stopped","tick":913})"),"A timed stop does not authorize another match");
	check(!couch::match_complete(true,header+R"("failed","reason":"match_complete"})"),"A host failure cannot offer a rematch");
	check(!couch::match_complete(true,complete.substr(0,complete.size()-1)) &&
	      !couch::match_complete(true," "+complete),"Reject partial or foreign result records");
}

void closing() {
	couch::LeaveButton b;
	b.update(0,2,true,true,true);
	check(!b.held,"A new pad must press again");
	b.update(10,2,true,true,false);
	check(b.tap && !b.held,"A complete quick tap survives the same event poll");
	b.update(50,2,true,true,true);
	b.update(1150,2,true,false,false);
	check(!b.tap && b.completed && !b.held,"A full hold cannot dismiss the client menu");
	b.update(1200,2,true,true,true);
	b.update(1300,2,false,false,true);
	b.update(1310,2,true,false,false);
	check(!b.tap && !b.held,"No tap through loss of focus");
	b.update(2000,2,true,true,true,true);
	b.update(2060,2,true,false,false);
	check(b.tap && !b.menu,"A veto released after a timeout never reaches the menu");
	b.update(2100,2,true,true,true,false,2);
	b.update(2140,2,true,false,false,false,3);
	check(!b.menu,"New page does not receive the previous press");
	b.update(2200,2,true,true,true);
	b.update(2240,2,true,false,true,false,0,true);
	b.update(2270,2,true,false,false);
	check(!b.menu,"Start or a face button invalidates a menu tap");
	b.update(3000,2,true,true,true);
	b.update(4099,2,true,false,false);
	check(b.tap && b.menu,"1099 milliseconds is a tap");
	b.update(4200,2,true,true,true);
	b.update(5301,2,true,false,false);
	check(!b.tap && b.completed,"1101 milliseconds consumes the release");
	couch::Consent boundary;
	couch::Consent::Inputs hold={{{2,true,false,false},{7,true,false,false}}};
	boundary.update(5900,true,hold); boundary.update(5999,true,hold);
	b.update(6000,2,true,true,true);
	hold[0].held=b.held;
	boundary.update(6000,true,hold);
	boundary.update(7099,true,hold);
	b.update(7100,2,true,false,false);
	hold[0].held=b.held || b.completed;
	boundary.update(7100,true,hold);
	check(boundary.waiting(0),"Release crossing the threshold completes a vote without another sample");
	hold[0].held=false; hold[1].held=true; boundary.update(7200,true,hold);
	hold[0].cancel=true;
	check(!boundary.update(8300,true,hold) && !boundary.open(),"A veto wins a tie with the final hold");
	couch::Consent c;
	couch::Consent::Inputs in={{{4,true,true,false},{7,true,true,false}}};
	auto sample=[&](unsigned t){return c.update(t,true,in);};
	sample(0);
	check(!sample(2000) && !c.open(),"Held buttons on a new owner do not request exit");
	in[0].held=in[1].held=false; sample(2001);
	in[0].held=true; sample(2100);
	check(!sample(3199) && !c.open(),"A short hold cannot start a vote");
	check(!sample(3200) && c.waiting(0),"One seat requests an exit without closing the other");
	check(c.seconds(3200)==8 && c.seconds(10200)==1 && c.seconds(11200)==0,"Vote countdown rounds up");
	in[1].cancel=true;
	check(!sample(3250) && !c.open(),"The other seat can stay");
	in[1].cancel=false;
	check(!sample(5020) && !c.open(),"A held request cannot re-arm itself");
	in[0].held=false; sample(5100);
	in[1].held=true; sample(5200);
	check(!sample(6330) && c.waiting(1),"Either seat can ask first");
	++in[1].generation;
	check(!sample(6360) && !c.open(),"Controller replacement cancels consent");
	in[0].held=in[1].held=false; sample(7000);
	in[0].held=in[1].held=true; sample(7100);
	check(sample(8200),"Two independent holds close together");
	check(!c.update(8220,false,in) && !c.open(),"Focus loss cancels consent");
	in[0].held=in[1].held=false; sample(8300);
	in[1].held=true; sample(8310);
	check(!sample(9410) && c.open() && !sample(17410) && !c.open(),"One request expires after eight seconds");
}
void selections() {
	couch::Listings list;
	couch::Listing a{{1,2345},{},10}, b{{2,2345},{},110};
	a.info.version=game::net_engine_version();
	a.info.protocol=game::kNetProtocol;
	a.info.instance=10;
	a.info.players=1;
	a.info.max_players=3;
	b.info=a.info;
	b.info.instance=12;
	check(a.problem({}).empty(),"Two places can be requested");
	list.add(a); list.add(b);
	list.move(1);
	list.changed=false;
	list.expire(3580);
	check(list.entries.size()==1 && list.selected && list.selected->same_room(b) && !list.changed,"Expiry of a different row preserves the endpoint");
	b.info.players=2;
	b.heard=3590;
	list.add(b);
	check(list.selected && !list.selected->problem({}).empty(),"A newly occupied place prevents joining");
	const auto original=b;
	check(b.retry_problem(b,{}).empty(),"One place is enough for the second seat");
	check(!b.retry_problem(b,{},2).empty(),"Two retries cannot target the last place");
	auto refusal=[&](auto change) {
		auto row=original; change(row);
		check(!original.retry_problem(row,{}).empty(),"A different, incompatible or occupied room refused");
	};
	refusal([](auto &r){++r.info.instance;});
	refusal([](auto &r){++r.address.port;});
	refusal([](auto &r){++r.address.ip;});
	refusal([](auto &r){r.info.session_name="Other mode";});
	refusal([](auto &r){r.info.server_name="Other server";});
	refusal([](auto &r){++r.info.protocol;});
	refusal([](auto &r){r.info.password=true;});
	refusal([](auto &r){r.info.players=r.info.max_players;});
	refusal([](auto &r){++r.info.data_hash[0];});
	refusal([](auto &r){r.info.version="Other engine";});
	b.info.playing=true;
	list.changed=false; list.add(b);
	check(list.changed,"A lobby entering play must be confirmed again");
	check(original.retry_problem(b,{}).empty(),"Admitted player may rejoin the same active session");
	list.changed=false;
	b.info.instance++;
	list.add(b);
	check(list.changed,"A new instance at the same address requires fresh consent");
	list.expire(7600);
	check(!list.selected && list.entries.empty(),"A vanished host is no longer selected");
	a.info.password=true;
	check(!a.problem({}).empty(),"A locked match requires a different route");
	a.info.password=false;
	a.info.data_hash[5]=11;
	check(!a.problem({}).empty(),"Different game data cannot start two clients");
}
void handoff_pause(const char *path) {
	game::World w(std::filesystem::path{path});
	game::ui::AppManager app(w);
	check(!app.autopaused(), "The input handoff starts inactive");
	app.waiting_for_local_input = true;
	check(app.autopaused(), "A local handoff pauses without requiring a menu");
	app.waiting_for_local_input = false;
	check(!app.autopaused(), "A completed handoff releases its pause");
}

void late_spawns(const char *path) {
	game::World w(std::filesystem::path{path});
	{
		couch::RulesEditor room{"Last Man Standing","The Desert"};
		auto data=couch::Choices::read(w);
		const auto &speeds = data.rules.at(room.active.mode).at("Session Speed");
		const auto initial = std::find_if(speeds.begin(), speeds.end(), [](const auto &s) { return s.initial; });
		check(initial != speeds.end() && !data.presets.empty() &&
		      data.presets.front().value("Session Speed") == initial->name,
		      "Quick duel and the default host use the installed speed");
		check(room.active.details().find("Turbo") == std::string::npos,
		      "Unloaded rules cannot promise a particular speed");
		check(data.presets.size()==5 && data.arenas.size()>=12,"Host modes and arenas");
		room.populate(std::move(data));
		room.open({});
		check(room.count()==7 && room.preset()=="Quick duel","Current quick match");
		check(!room.update({.save=true,.section=1}) && room.opened() && room.selected()==3 && room.field(3)=="Limit",
		      "Next section moves to the first rule without applying");
		check(!room.update({.step=1,.section=-1}) && room.selected()==0 && room.preset()=="Quick duel",
		      "Previous section returns to first match choice without modifying it");
		room.update({.step=1});
		check(room.preset()=="Teams" && room.draft().mode=="Last Team Standing","Next preset");
		check(!room.update({.save=true,.cancel=true}) && room.active.mode=="Last Man Standing","Cancel wins");
		room.open({});
		check(!room.update({.save=true}),"No-op preserves readiness");
		room.open({});
		room.update({.step=1}); room.update({.step=1});
		check(room.preset()=="Points" && room.update({.save=true}),"New settings clear readiness");
		std::vector<std::string> args;
		room.active.append(args);
		check(args.size()==12 && std::count(args.begin(),args.end(),"1,000 Score Limit")==1,"One argument per rule");
		room.open({});
		for(int i=0;i<7;++i) {
			const auto before=room.draft();
			room.update({.step=1});
			check(room.draft()!=before,"Each field has alternatives");
			room.update({.step=-1});
			check(room.draft()==before,"Field navigation reversible");
			room.update({.row=1});
		}
		check(room.selected()==0 && !room.update({.cancel=true}),"Wrapped selection and cancelled");
		room.open({});
		room.update({.row=1});
		for (int j=0;j<4;++j) room.update({.step=1});
		check(room.draft()==room.active && !room.update({.save=true}),"Full mode loop keeps 1,000 and readiness");
	}
	app::setup_fighter(w,"Pyros",true);
	std::map<std::string,const game::InputSequence*> handles;
	for (auto &[key,sequence]:w.standard_inputs) handles.emplace(key,&sequence);
	check(!handles.empty(),"Loaded the standard input bank");
	for (const char *name:{"Katana","Jaguar","Pyros"}) {
		app::setup_fighter(w,name,false);
		size_t stale=0;
		for (auto &[key,ref]:handles) {
			auto found=w.standard_inputs.find(key);
			if (found==w.standard_inputs.end() || &found->second!=ref) ++stale;
		}
		printf("After %s joined, %zu of %zu cached move references changed\n",name,stale,handles.size());
		check(stale==0,"Earlier fighters retain their original input sequences");
	}
}
}
// Explicit test mode for a known fixture on an isolated LAN. Uses the
// same discovery, selection and final unicast check as the window.
int find_game(const char *path,const char *host,const char *port,const char *expected,int remaining) {
	using namespace std::chrono;
	de::World files(std::filesystem::path(path),nullptr);
	couch::Browser browser(std::string(host)=="--broadcast" ? "" : host,
	                       uint16_t(std::stoi(port)),game::net_data_hash(files));
	const auto start=steady_clock::now();
	std::string last;
	while (steady_clock::now()-start<seconds(6)) {
		auto ms=uint32_t(duration_cast<milliseconds>(steady_clock::now()-start).count());
		browser.update(ms);
		last=browser.line();
		if (browser.result()) {
			printf("Confirmed %s\n",last.c_str());
			return remaining>=2 && browser.result()->text()==expected ? 0 : 1;
		}
		const auto problem=browser.problem();
		if (problem.empty() && !browser.pending()) browser.confirm(ms);
		else if (remaining<2 && last.find(expected)!=std::string::npos &&
		         problem==(remaining?"Only one place left. Two required":"Match full")) {
			printf("Blocked %s / %s\n",last.c_str(),problem.c_str());
			return 0;
		}
		std::this_thread::sleep_for(milliseconds(10));
	}
	fprintf(stderr,"Did not confirm %s / %s\n",last.c_str(),browser.hint().c_str());
	return 1;
}
int main(int argc,char **argv) {
	if (argc==7 && std::string(argv[1])=="--find") return find_game(argv[2],argv[3],argv[4],argv[5],std::stoi(argv[6]));
	selections();
	results();
	closing();
	if (argc>1) {
		handoff_pause(argv[1]);
		late_spawns(argv[1]);
	}
	return failures?1:0;
}
