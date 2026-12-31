// Single focused window, two ordinary remote players, optional local host.
#include "couch_process.h"
#include "pad_driver.h"
#include "couch_rooms.h"
#include "couch_rules.h"
#include "couch_consent.h"
#include "gl_window.h"
#include "game_cursor.h"
#include "window_icon.h"
#include "gl_util.h"
#include "overlay.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace couch {
namespace fs=std::filesystem;
fs::path from_utf8(const std::string &s) { return fs::path(std::u8string(s.begin(),s.end())); }
std::string utf8(const fs::path &p) {
	auto a=p.u8string(); return std::string(a.begin(),a.end());
}
std::string get(const char *name,const char *fallback="") {
	const char *s=SDL_getenv(name);
	return s && *s ? s : fallback;
}
struct Options {
	fs::path data,home,bin;
	std::string host,room="Couch",mode="Last Man Standing",arena="The Desert",port="2002";
	std::array<std::string,2> pilots{"Elizabeth,Katana","Lucas,Jaguar"};
	bool lan=false,browse=false,quick=false,verify=false,keyboard=false,fullscreen=false;
	int duration=14;
	std::string name(int i) const { return room+" P"+std::to_string(i+1); }
	Options(int argc,char **argv) {
		char *s=SDL_GetBasePath();
		if (!s) throw std::runtime_error("cannot find the game executables");
		bin=from_utf8(s); SDL_free(s);
		if (argc<2) throw std::runtime_error("openbg-couch DATA [--join address:port | --browse | --lan] [--name TEAM] [--port N] [--quick]");
		data=fs::absolute(from_utf8(argv[1]));
		if (!fs::exists(data/"Fighter.DEObjects") || !fs::exists(data.parent_path()/"Engine"/"Core.ModuleDLL"))
			throw std::runtime_error("expected the Data directory alongside Engine/Core.ModuleDLL");
		std::string profile=get("OPENBG_PROFILE_DIR");
		home=(profile.empty() ? bin.parent_path()/"Profile" : fs::absolute(from_utf8(profile)))/"Couch";
		for (int i=2;i<argc;++i) {
			std::string key=argv[i];
			auto value=[&]()->std::string {
				if (++i>=argc || !*argv[i]) throw std::runtime_error("value required after "+key);
				return argv[i];
			};
			if (key=="--lan") lan=true;
			else if (key=="--browse") browse=true;
			else if (key=="--join") host=value();
			else if (key=="--mode") mode=value();
			else if (key=="--arena") arena=value();
			else if (key=="--name") room=value();
			else if (key=="--port") port=value();
			else if (key=="--quick") quick=true;
			else if (key=="--fullscreen") fullscreen=true;
			else if (key=="--left") pilots[0]=value(),quick=true;
			else if (key=="--right") pilots[1]=value(),quick=true;
			else if (key=="--verify" || key=="--verify-mixed") {
				if (!get("OPENBG_COUCH_TEST").empty()) {
					verify=true; keyboard=key=="--verify-mixed"; duration=std::clamp(std::stoi(value()),11,180);
				} else throw std::runtime_error("offline verification not enabled");
			} else throw std::runtime_error("unknown argument "+key);
		}
		if (verify) {
			if (lan || browse || (!host.empty() && host.rfind("127.0.0.1:",0)!=0)) throw std::runtime_error("test sessions are loopback only");
			quick=get("OPENBG_COUCH_PICK").empty();
			fullscreen=false;
		}
		if (port.size()>5 || port.find_first_not_of("0123456789")!=port.npos || std::stoi(port)<1 || std::stoi(port)>65535)
			throw std::runtime_error("expected UDP port 1..65535");
		if (int(lan)+int(browse)+int(!host.empty())>1) throw std::runtime_error("choose --browse, --join or --lan");
		if (!host.empty()) {
			auto colon=host.find(':');
			if (colon!=host.npos) {
				auto suffix=host.substr(colon+1);
				if (!colon || suffix.empty() || suffix.size()>5 || suffix.find_first_not_of("0123456789")!=suffix.npos ||
				    std::stoi(suffix)<1 || std::stoi(suffix)>65535) throw std::runtime_error("expected host and UDP port 1..65535");
			}
		}
		if (room.empty() || room.size()>17 || room.find_first_not_of(" -_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=room.npos ||
		    room.find_first_not_of(' ')==room.npos) throw std::runtime_error("use 1 to 17 letters, numbers, spaces or dashes for --name");
		if (!host.empty() && (host.size()>255 || host.find_first_of(" ;/\\\r\n")!=host.npos))
			throw std::runtime_error("expected host[:port]");
		fs::create_directories(home);
	}
};

struct Seat {
	Mapping link;
	Child process;
	Input outgoing;
	uint32_t mouse=0;
	std::array<Uint8,SDL_NUM_SCANCODES> keys{};
	bool ready=false,armed=false,started=false,visible=false,finished=false;
	uint32_t generation=0,release_at=0,unowned_since=0;
	bool free_confirm=false,retry_armed=false;
	std::string local_team;
	Retry rejoin;
	uint32_t retry_owner=0;
	void request_retry() {
		retry_owner=generation;
		retry_armed=false;
		rejoin.cancel();
		link.get()->quit.store(1);
	}
	void release(pad::Seats &pads,int index,uint32_t now) {
		ready=false;
		if (free_confirm && now-release_at<3000) {
			pads.vacate(index);
			free_confirm=false;
		} else {
			free_confirm=true;
			release_at=now;
		}
	}
	GLuint texture=0;
	void start(const Options &o,int which) {
		link.create(which,o.verify);
		glGenTextures(1,&texture);
		glBindTexture(GL_TEXTURE_2D,texture);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
	}
	void launch(const Options &o,int i,const std::string &endpoint) {
		const auto path=o.home/(i==0 ? "Left" : "Right");
		fs::create_directories(path);
		std::vector<std::string> args{utf8(o.data),"--no-mods","--join",endpoint};
		std::string selection=o.quick?o.pilots[i]:"";
		if (!local_team.empty()) {
			if (!selection.empty()) selection+=",";
			selection+=local_team;
		}
		if (!selection.empty()) args.insert(args.end(),{"--choose",selection});
		Child::Env env{
			{"OPENBG_PROFILE_DIR",utf8(path)},{"OPENBG_DESKTOP","wasd"},
			{"OPENBG_SET","Network\\LAN Only=1;Network\\Player Name="+o.name(i)+";Preferences\\Renderer\\Full Screen=0"},
			{"OPENBG_RELIT",get("OPENBG_RELIT")},{"OPENBG_GAMEPAD","1"},
			{"OPENBG_GLANCE",get(i==0?"OPENBG_GLANCE_LEFT":"OPENBG_GLANCE_RIGHT",get("OPENBG_GLANCE").c_str())},
			{"OPENBG_ARENA_LIGHTS",get("OPENBG_ARENA_LIGHTS")},{"OPENBG_CONTACT",get("OPENBG_CONTACT")},{"OPENBG_CITY_LIGHTS",get("OPENBG_CITY_LIGHTS")},
			{"OPENBG_NATIVE_FX",get("OPENBG_NATIVE_FX")},{"OPENBG_RELIT_DECK",get("OPENBG_RELIT_DECK")},
			{"OPENBG_MOTION_BLUR",get("OPENBG_MOTION_BLUR")},
			{"OPENBG_RELIT_DETAIL",get("OPENBG_RELIT_DETAIL")},{"OPENBG_OPTICAL_BLOOM",get("OPENBG_OPTICAL_BLOOM")},
			{"OPENBG_RELIT_GRADE",get("OPENBG_RELIT_GRADE")},{"OPENBG_DOF",get("OPENBG_DOF")},{"OPENBG_FOV",get("OPENBG_FOV")},{"OPENBG_NO_MUSIC",get("OPENBG_NO_MUSIC")},
			{"OPENBG_PAD_DEFAULT",get("OPENBG_PAD_DEFAULT")},
			{"OPENBG_PAD_BINDINGS",get(i==0?"OPENBG_PAD_LEFT":"OPENBG_PAD_RIGHT")},
			{"OPENBG_PAD_PROFILE",get(i==0?"OPENBG_PROFILE_LEFT":"OPENBG_PROFILE_RIGHT")}
		};
		if (i==0) {
			env["OPENBG_AUDIO_PLUGIN"]=get("OPENBG_AUDIO_PLUGIN");
			env["OPENBG_AUDIO_CONFIG"]=get("OPENBG_AUDIO_CONFIG");
			env["OPENBG_AUDIO_WET"]=get("OPENBG_AUDIO_WET");
			env["OPENBG_CUE_FX"]=get("OPENBG_CUE_FX");
			env["OPENBG_AUDIO_CHANNELS"]=get("OPENBG_AUDIO_CHANNELS");
			env["OPENBG_AUDIO_MARGIN_DB"]=get("OPENBG_AUDIO_MARGIN_DB");
			env["OPENBG_ICEBERG_PAD_TRIM_DB"]=get("OPENBG_ICEBERG_PAD_TRIM_DB");
			env["OPENBG_AMBIENT_GUARD"]=get("OPENBG_AMBIENT_GUARD");
		}
		if (o.verify) {
			env["OPENBG_AUDIO_LOG"]="1"; env["OPENBG_NO_MUSIC"]="1";
			env["SDL_AUDIODRIVER"]="dummy"; env["OPENBG_SEED"]="1701";
			if (!get("OPENBG_COUCH_GLANCE_TEST").empty()) {
				env["OPENBG_GLANCE_TRACE"]="1";
				env["OPENBG_GLANCE_LOG"]=utf8(path/"camera.log");
			}
			env["OPENBG_NET_LIFETIME"]="1"; env["OPENBG_DEBUG_UI"]="1"; env["OPENBG_RELIT_LOG"]="1";
			env["OPENBG_RELIT_GL_DEBUG"]="1"; env["OPENBG_NET_TRACE"]=utf8(path/"fight.trace");
		}
		process.launch(o.bin,"openbg",args,env,path/"last-run.log",&link);
		started=true; finished=false;
	}
	void clear() {
		keys.fill(0); mouse=0; outgoing={};
	}
	// Called only after the previous receiver has exited.
	void reset_receiver(int i,bool diagnostic) {
		auto *old=link.get();
		old->~Shared();
		new(old) Shared{};
		old->seat=i; old->diagnostic=diagnostic;
		clear();
		visible=finished=started=retry_armed=free_confirm=ready=false;
		unowned_since=0;
		rejoin.cancel();
	}
	void send(pad::SeatPacket p) {
		auto &s=*link.get();
		if (p.generation!=generation || !p.focused || !p.keyboard) clear();
		generation=p.generation;
		if (outgoing.pad.resync) p.resync=1;
		outgoing.pad=p;
		outgoing.keys=keys;
		outgoing.mouse=mouse;
		if (started && !finished) {
			s.pulse.fetch_add(1,std::memory_order_release);
			if (s.receiving.load(std::memory_order_acquire) && !s.send(outgoing)) clear();
		}
		outgoing={};
	}
	void update() {
		if (!started || finished) return;
		auto &s=*link.get();
		if (!process.alive()) { s.status.store(Finished); finished=true; return; }
		if (stage()!=AwaitingFighter) unowned_since=0;
		else if (!unowned_since) unowned_since=SDL_GetTicks();
		uint32_t value=s.display.load(std::memory_order_acquire);
		if (s.consumed.load(std::memory_order_relaxed)==value) return;
		glBindTexture(GL_TEXTURE_2D,texture);
		glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,s.rgba.data());
		s.consumed.store(value,std::memory_order_release);
		visible=true;
	}
	Stage stage() const { return Stage(link.get()->status.load(std::memory_order_acquire)); }
	void event(SDL_Event e,const SDL_Rect &box) {
		if (e.type==SDL_KEYDOWN || e.type==SDL_KEYUP) {
			if (unsigned(e.key.keysym.scancode)>=keys.size()) return;
			keys[e.key.keysym.scancode]=e.type==SDL_KEYDOWN;
		}
		if (e.type==SDL_MOUSEMOTION || e.type==SDL_MOUSEBUTTONDOWN || e.type==SDL_MOUSEBUTTONUP) {
			bool move=e.type==SDL_MOUSEMOTION;
			auto &x=move ? e.motion.x : e.button.x;
			auto &y=move ? e.motion.y : e.button.y;
			bool inside=x>=box.x && x<box.x+box.w && y>=box.y && y<box.y+box.h;
			if (move) {
				if (!inside && !mouse) return;
				e.motion.xrel=e.motion.xrel*width/box.w;
				e.motion.yrel=e.motion.yrel*height/box.h;
			} else {
				if (e.button.button<1 || e.button.button>5) return;
				const unsigned bit=SDL_BUTTON(e.button.button);
				if (e.type==SDL_MOUSEBUTTONDOWN) {
					if (!inside && stage()!=Playing) return;
					mouse|=bit;
				} else {
					if (!(mouse & bit)) return;
					mouse&=~bit;
				}
			}
			x=std::clamp((x-box.x)*width/box.w,0,width-1);
			y=std::clamp((y-box.y)*height/box.h,0,height-1);
		}
		outgoing.append(e);
	}
};

SDL_Rect viewport(int i,int w,int h) {
	int vw=std::max(4,std::min((w-4)/2,(h-h/8)*4/3));
	vw-=vw%4;
	return {(w-vw*2-4)/2+i*(vw+4),(h-3*vw/4)/2,vw,vw*3/4};
}
struct Room {
	const Options &o;
	RulesEditor rules;
	Child server;
	std::array<Seat,2> seats;
	fs::path status;
	bool hosting=false,launched=false,stopped=false;
	bool returning=false,again=false;
	std::string warning;
	std::optional<Browser> browser;
	std::string endpoint;
	void reset_ready() { for (auto &s:seats) s.ready=false; if (browser) browser->cancel(); }
	void change_room(int direction) {
		if (o.browse && browser && direction) { reset_ready(); browser->move(direction); }
	}
	uint32_t began=0;
	Room(const Options &options,const DataHash &data):o(options),rules(options.mode,options.arena),endpoint("127.0.0.1:"+o.port) {
		if (o.browse || !o.host.empty()) browser.emplace(o.host,uint16_t(std::stoi(o.port)),data);
		for(int i:{0,1}) seats[i].start(o,i);
	}
	void accept() {
		began=SDL_GetTicks();
		warning.clear(); stopped=again=false;
		if (browser) {
			if (!browser->result()) throw std::runtime_error("match selection not confirmed");
			endpoint=browser->result()->text();
			fprintf(stderr,"[couch] confirmed two places at %s\n",endpoint.c_str());
			launch(); return;
		}
		auto dir=o.home/"Host";
		fs::create_directories(dir);
		status=dir/("status-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".json");
		std::vector<std::string> args={"--data",utf8(o.data),
		    "--bind",o.lan?"0.0.0.0":"127.0.0.1","--port",o.port,"--max-players",o.lan?"8":"2",
		    "--status-file",utf8(status),"--exit-empty","2","--drain-seconds","1","--log-format","json"};
		rules.active.append(args);
		Child::Env env{{"OPENBG_PROFILE_DIR",utf8(dir)},{"OPENBG_NO_MUSIC","1"}};
		if(o.verify) { env["OPENBG_NET_LIFETIME"]="1"; env["OPENBG_SEED"]="1701"; env["OPENBG_NET_TRACE"]=utf8(dir/"fight.trace"); }
		server.launch(o.bin,"openbg-host",args,env,dir/"last-run.log");
		hosting=true;
	}
	void launch() {
		for (int i:{0,1}) {
			// Only a private, two-slot home host requires opposing sides.
			// On LAN both players can intentionally join the same team.
			if (!browser && !o.lan) seats[i].local_team=rules.active.local_team(i);
			seats[i].launch(o,i,endpoint);
		}
		launched=true;
	}
	void update() {
		if (hosting && !server.alive()) {
			hosting=false;
			stopped=true;
			std::ifstream f(status);
			std::string line;
			if (launched && !o.lan && !browser && std::getline(f,line) && f.peek()==EOF &&
			    match_complete(server.exited_ok(),line)) {
				// Keep pumping until both old clients release their mappings.
				returning=true; began=SDL_GetTicks();
				warning="Match complete. Returning to the room";
				for (auto &s:seats) s.link.get()->quit.store(1);
			} else {
				warning=launched ? "Host stopped. Leave together to close this match" :
				        "Could not host on UDP "+o.port+". Check the port or try again";
				fprintf(stderr,"[couch] %s. See Couch/Host/last-run.log.\n",warning.c_str());
			}
		}
		if (hosting && !launched) {
			if (SDL_GetTicks()-began>90000) throw std::runtime_error("host did not become ready in time");
			std::ifstream f(status);
			std::string line;
			if (std::getline(f,line) && line.find("\"ready\":true")!=line.npos && line.find("\"available\":true")!=line.npos) launch();
		}
		for(auto &s:seats) s.update();
	}
	bool return_to_room() {
		if (!returning) return false;
		if (!seats[0].finished || !seats[1].finished) {
			if (SDL_GetTicks()-began<10000) return false;
			warning="Player still closing. Leave together to exit";
			returning=false;
			return false;
		}
		returning=false;
		if (!seats[0].process.exited_ok() || !seats[1].process.exited_ok()) {
			warning="Player stopped unexpectedly. Leave together to exit";
			return false;
		}
		for (int i:{0,1}) seats[i].reset_receiver(i,o.verify);
		warning.clear();
		launched=stopped=false;
		again=true;
		return true;
	}
	~Room() {
		for(auto &s:seats) {
			if (s.link.get()) s.link.get()->quit.store(1);
			if (s.texture) glDeleteTextures(1,&s.texture);
		}
		for(auto &s:seats) s.process.stop();
		for (int i=0;i<125 && server.alive();++i) SDL_Delay(20);
		server.stop();
	}
};
} // namespace couch

#include "couch_proof.h"

namespace couch {
struct Screen {
	SDL_Window *win=nullptr;
	SDL_GLContext ctx=nullptr;
	game_icon::WindowIcon window_icon;
	app::GameCursor cursor;
	render::OverlayRenderer ui;
	int w=1920,h=1080;
	DataHash data{};
	bool verify=false,fullscreen=false;
	GLuint target=0;
	// Verification takes a small, fixed set of readbacks. PNG compression
	// on the input thread can exceed the receiver's 400 ms safety timeout.
	struct Capture { std::string file; std::vector<uint8_t> pixels; };
	std::vector<Capture> shots;
	const float text[4]={0.96f,0.97f,1.f,1.f};
	const float quiet[4]={0.62f,0.72f,0.77f,1.f};
	const float panel[4]={0.045f,0.075f,0.095f,1.f};
	const float side[2][4]={{0.21f,0.91f,0.86f,1.f},{1.f,0.66f,0.29f,1.f}};
	explicit Screen(const Options &o):verify(o.verify),fullscreen(o.fullscreen) {
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,4);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS,SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
		int sw=1600,sh=900;
		if (verify) {
			if (get("OPENBG_COUCH_ASPECT")=="21") w=2560;
			if (get("OPENBG_COUCH_ASPECT")=="32") w=3840;
		}
		SDL_Rect desk{};
		if (!verify && SDL_GetDisplayUsableBounds(0,&desk)==0) {
			sw=std::min(sw,std::max(800,desk.w-72));
			sh=std::min(sw*9/16,std::max(450,desk.h-92));
		}
		win=glu::create_gl_window("One Must Fall   /   Battlegrounds   /   Two players",
			SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,verify?w:sw,verify?h:sh,
			SDL_WINDOW_OPENGL|SDL_WINDOW_ALLOW_HIGHDPI|SDL_WINDOW_RESIZABLE|
			(verify?SDL_WINDOW_HIDDEN:SDL_WINDOW_SHOWN)|(fullscreen?SDL_WINDOW_FULLSCREEN_DESKTOP:0),&ctx);
		if (!glu::load_gl()) throw std::runtime_error("OpenGL 4.1 required");
		SDL_SetWindowMinimumSize(win,800,450);
		SDL_GL_SetSwapInterval(0);
		if (!verify) window_icon.set(win,o.data);
		if (verify) target=glu::offscreen(w,h);
		SDL_setenv("OPENBG_ADDONS","",1);
		if (o.browse || !o.host.empty()) {
			de::World assets(o.data,nullptr);
			data=game::net_data_hash(assets);
			ui.load(assets);
		} else {
			de::World fonts(o.data,[](const std::string&){return false;});
			ui.load(fonts);
		}
		SDL_StartTextInput();
		if (!verify) cursor = app::activate_game_cursor(o.data);
	}
	~Screen() {
		SDL_StopTextInput();
		cursor.reset();
		if(ctx) SDL_GL_DeleteContext(ctx);
		if(win) SDL_DestroyWindow(win);
		// The room and its child processes have now been shut down.
		for (const auto &c:shots) {
			try { glu::write_png(c.file.c_str(),w,h,c.pixels); }
			catch (const std::exception &e) { fprintf(stderr,"[couch] capture: %s\n",e.what()); }
		}
	}
	void toggle() {
		if (verify) return;
		if (!SDL_SetWindowFullscreen(win,fullscreen?0:SDL_WINDOW_FULLSCREEN_DESKTOP)) fullscreen=!fullscreen;
	}
	void label(float x,float y,const std::string &s,float size,const float *color,float max=0.45f) {
		float span=ui.text_width(s,size,w,h);
		ui.label(s,x,y,span>max ? size*max/span : size,color,w,h);
	}
	void rect(float x0,float y0,float x1,float y1,const float *color) { ui.rect(x0,y0,x1,y1,color,w,h); }
	void draw(Room &room,pad::Seats &pads,const std::string &alert="") {
		if(!verify) SDL_GL_GetDrawableSize(win,&w,&h);
		if(w<40 || h<40) return;
		glBindFramebuffer(GL_FRAMEBUFFER,target);
		glViewport(0,0,w,h);
		glClearColor(0.014f,0.027f,0.045f,1);
		glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
		const auto &o=room.o;
		const bool started=room.launched || room.hosting;
		const auto area=viewport(0,w,h);
		bool wide=area.y>h/12;
		if(!started) {
			const bool kb=pads.keyboard(0), ps=pads.player(0).top_button()=="Triangle";
			if (room.rules.opened()) {
				auto &r=room.rules;
				label(.5f,.092f,"PLAYER 1    /    MATCH RULES",.039f,text,.83f);
				if (r.loading()) {
					label(.5f,.46f,"Reading match options",.035f,quiet,.72f);
					label(.5f,.79f,kb?"Esc   Cancel":ps?"Circle   Cancel":"B   Cancel",.025f,text,.9f);
					return;
				}
				const float spacing=std::min(.074f,.49f/r.count());
				const float first=.219f, gap=.053f;
				label(.5f,first-.7f*spacing,"Match",.026f,text);
				if (r.count()>3) label(.5f,first+2.5f*spacing+gap*.5f,"Rules",.026f,text);
				for(int i=0;i<r.count();++i) {
					const float y=first+i*spacing+(i>=3 ? gap : 0.f);
					const bool active=r.selected()==i;
					rect(.12f,y-.45f*spacing,.88f,y+.45f*spacing,panel);
					if (active) rect(.12f,y-.45f*spacing,.126f,y+.45f*spacing,side[0]);
					label(.307f,y,r.field(i),spacing*.318f,active?side[0]:quiet,.32f);
					label(.663f,y,r.display(i),spacing*.34f,active?side[0]:text,.366f);
				}
				label(.5f,.788f,"Up / Down   Select     Left / Right   Change",.025f,quiet,.90f);
				label(.5f,.833f,kb ? "Page Up / Down   Jump to section" :
				      ps ? "L1 / R1   Jump to section" : "LB / RB   Jump to section",.022f,quiet,.90f);
				label(.5f,.875f,kb?"Enter   Apply     Esc   Cancel":ps?"Cross   Apply     Circle   Cancel":"A   Apply     B   Cancel",.028f,text,.86f);
				label(.5f,.934f,r.draft().arena=="Laser Ball" ? "Laser Ball trial    /    Goal scoring is under test" :
				      "Both players confirm again after a change",.021f,quiet,.91f);
				return;
			}
			label(.5f,.087f,"ONE MUST FALL    /    BATTLEGROUNDS",.024f,quiet,.86f);
			label(.50f,.17f,room.again ? "Play again?" : room.browser ? "Join together" : o.lan ? "Host on LAN" : "Play together",.058f,text,.82f);
			label(.5f,.264f,room.browser ? room.browser->line() : room.rules.active.summary(),.032f,text,.9f);
			label(.5f,.323f,room.browser ? "Rules shown after joining" : room.rules.active.details(),.0215f,quiet,.87f);
		}
		for(int i:{0,1}) {
			auto &view=room.seats[i];
			auto &pad=pads.player(i);
			auto *accent=side[i];
			auto box=viewport(i,w,h);
			float x=i ? .75f : .25f;
			std::string who=pads.keyboard(i) ? "Keyboard + mouse" : pad.connected() ? "Pad "+std::to_string(pad.number()) : (started && pad.waiting() ? "Waiting for controller" : "Open seat");
			if (started && !pad.waiting() && view.unowned_since && SDL_GetTicks()-view.unowned_since>=1000 && view.stage()==AwaitingFighter)
				who="Joined   /   Awaiting fighter or next round";
			if (!started) {
				rect(x-.211f,.382f,x+.211f,.764f,panel);
				rect(x-.211f,.382f,x+.211f,.389f,accent);
				const bool assign=!room.browser && !o.lan && room.rules.active.teams();
				label(x,.458f,o.name(i)+(assign?"    /    "+room.rules.active.local_team(i):""),.044f,accent,.39f);
				label(x,.54f,who,.032f,text,.39f);
				std::string line;
				if (room.browser && (pad.connected() || pads.keyboard(i)) && !room.browser->problem().empty()) line="Waiting for two places";
				else if (view.free_confirm) line=pads.keyboard(i)?"Backspace again to release":"B again to release";
				else if (view.ready) line="Ready";
				else if (pads.keyboard(i)) line="Enter to confirm";
				else if (!pad.connected()) line=pads.keyboard(0)||pads.keyboard(1) ? "Start on another pad" : "Start on pad   /   Enter on keyboard";
				else if (!pad.ready()) line=pad.blocker();
				else line=pad.top_button()=="Triangle"?"Cross to confirm":"A to confirm";
				label(x,.649f,line,.033f,view.ready ? accent : text,.388f);
				if (!view.free_confirm && (pads.keyboard(i) || pad.connected())) label(x,.722f,pads.keyboard(i)?"Backspace to release":"B to release",.019f,quiet);
			} else {
				float left=box.x/float(w),right=(box.x+box.w)/float(w),top=box.y/float(h),bottom=(box.y+box.h)/float(h);
				rect(left,top,right,bottom,panel);
				if (view.visible && !view.finished) ui.texture_rect(view.texture,left,top,right,bottom,w,h);
				else {
					label(x,.445f,o.name(i),.041f,accent);
					label(x,.518f,view.finished?"Player closed":room.launched?"Loading fighter data":"Starting match host",.029f,text);
				}
				x=(left+right)*.5f;
				rect(left,top-.005f,right,top,accent);
				if (wide) {
					label(x,top*.57f,o.name(i)+"      /      "+who,.029f,accent,.42f);
					label(x,bottom+.39f*top,i==0 ? "Shared sound   /   Player 1" : (room.browser ? "Joined   /   "+room.endpoint : (o.lan?"LAN host":"Local host")+std::string("   /   ")+room.rules.active.arena),.021f,quiet,.43f);
				}
				if (!wide) {
					std::string ear=i==0 ? "   /   Sound" : "";
					label(x,top*.48f,o.name(i)+"    /    "+who+ear,.026f,accent,right-left-.015f);
				}
				if (!room.stopped && (view.stage()==Left || view.finished)) {
					rect(x-.204f,.661f,x+.204f,.78f,panel);
					auto action=pad.top_button()=="Triangle"?"Cross":"A";
					auto shortcut=pad.connected() ? std::string(action)+" or F":"F";
					label(x,.70f,view.rejoin.message.empty()?"Left match":view.rejoin.message,.023f,accent,.378f);
					label(x,.745f,view.rejoin.pending()?"B or Esc to cancel":shortcut+std::to_string(i+1)+" to retry",.021f,text,.368f);
				}
			}
		}
		if (!started) {
			const char *hint=pads.keyboard(0)||pads.keyboard(1) ? "Confirm once each. Hold Esc and Back together to leave" :
			                  "Confirm once each. Both hold Back / Select to leave";
			label(.5f,.836f,!alert.empty() ? alert : !room.warning.empty() ? room.warning : room.browser ? room.browser->hint() :
			      room.again ? hint : "Press Start or Enter first. Confirm once each to begin.",.025f,text,.91f);
			if (room.browser)
				label(.5f,.899f,o.browse ? "P1   Left / Right for a different match     F10   Full screen" : "F10   Full screen",.022f,quiet,.92f);
			else {
				const bool pad=pads.player(0).connected();
				const auto key=pads.keyboard(0)?"R":pad?(pads.player(0).top_button()=="Triangle"?"Square":"X"):"X or R";
				label(.5f,.903f,"P1   "+std::string(key)+"   Match rules          F10   Full screen",.024f,side[0],.92f);
			}
		} else {
			const bool keyboard=pads.keyboard(0) || pads.keyboard(1);
			const auto leave=keyboard ? "Hold Back on pad and Esc on keyboard to leave together" :
			                             "Both players hold Back / Select to leave";
			// Keep both players and both HUDs visible while the clock runs.
			const auto strip=wide?.966f:1.f-area.y*.5f/h;
			if (!alert.empty()) label(.5f,strip,alert,.028f,text,.93f);
			else label(.5f,strip,"F10   Full screen     /     "+std::string(leave),.019f,quiet,.9f);
		}
		if (started && room.stopped && alert.empty()) {
			rect(.105f,.448f,.895f,.552f,panel);
			label(.5f,.5f,room.warning,.031f,text,.755f);
		}
		if (!verify) SDL_GL_SwapWindow(win);
	}
	void capture(const Options &o,const std::string &name) {
		if(!verify) return;
		std::vector<uint8_t> px(size_t(w)*h*4);
		glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,px.data());
		shots.push_back({utf8(o.home/(name+".png")),std::move(px)});
	}
};
} // namespace couch

namespace couch {
int run(const Options &o) {
	Screen screen(o);
	Room room(o,screen.data);
	pad::Seats controllers(true,o.verify?&Proof::virtual_only:nullptr);
	controllers.set_lobby(true);
	Proof proof;
	if (o.verify) { proof.start(o.keyboard); proof.retry_test=room.browser.has_value() && !get("OPENBG_COUCH_RETRY_TEST").empty(); proof.rules_test=std::clamp(std::atoi(get("OPENBG_COUCH_RULES_TEST").c_str()),0,4); proof.glance_test=!get("OPENBG_COUCH_GLANCE_TEST").empty(); proof.closing=!get("OPENBG_COUCH_EXIT_TEST").empty(); proof.focus_test=proof.closing && !get("OPENBG_COUCH_FOCUS_TEST").empty(); }
	bool running=true,lobby=true,enter_claim=false;
	LeaveButton leave[2];
	bool esc=false;
	uint32_t tick=SDL_GetTicks(), first=tick, painted=0;
	bool retry[2]={};
	Consent consent;
	int previous[2]={-1,-1};
	std::ofstream samples;
	if (o.verify) {
		samples.open(o.home/"seat-samples.csv");
		samples<<"step,active,seat,stage,pad,waiting,keyboard,player,command,frames,ticks,dropped,sequence,generation\n";
	}
	while(running) {
		const auto now=SDL_GetTicks();
		if (now-tick<10) { SDL_Delay(1); continue; }
		if (o.verify && now-tick>=150) fprintf(stderr,"[couch] pump gap %u ms at active %d\n",now-tick,proof.active);
		tick=now;
		if (o.verify) {
			bool live=room.seats[0].stage()==Playing && room.seats[1].stage()==Playing;
			if (proof.rules_test && (proof.edit_step || (room.rules.opened() && !room.rules.loading()))) {
				++proof.edit_step;
				if (proof.edit_step==20 && (room.rules.opened() || !room.seats[1].ready || room.seats[0].ready))
					throw std::runtime_error("Cancel changed the partner's decision");
				if (proof.edit_step==60 && (room.rules.opened() || room.seats[0].ready || room.seats[1].ready || !lobby ||
				    room.rules.active.choices.empty()))
					throw std::runtime_error("Changed rules retained a ready player");
			}
			proof.drive(room.seats,live);
			if (now-first>100000+o.duration*1000u) throw std::runtime_error("two players did not reach the arena");
		}
		if (lobby && room.browser) {
			auto &b=*room.browser;
			b.update(now);
			if (b.changed() || !b.problem().empty()) room.reset_ready();
		}
		int direction=0;
		RulesInput edit;
		int kb_confirm=-1,kb_release=-1;
		bool esc_pressed=false, key_action=false, interrupted=false;
		SDL_Event ev;
		while (SDL_PollEvent(&ev)) {
			controllers.event(ev);
			if (ev.type==SDL_QUIT) { running=false; break; }
			if (ev.type==SDL_WINDOWEVENT && !controllers.focused()) {
				// A loss and regain may share this event pump. A held exit
				// key or an outstanding vote must not survive either one.
				interrupted=true;
				room.rules.close(); edit={}; kb_confirm=kb_release=-1;
				esc=false; esc_pressed=false; enter_claim=false;
				for (auto &seat:room.seats) { seat.clear(); if(lobby) seat.ready=false; }
			}
			if (interrupted || !controllers.focused()) continue;
			bool down=ev.type==SDL_KEYDOWN, up=ev.type==SDL_KEYUP, fresh=down&&!ev.key.repeat;
			if (down || up) {
				auto sc=ev.key.keysym.scancode;
				if (sc==SDL_SCANCODE_F10) { if(fresh) screen.toggle(); continue; }
				if (lobby && !room.browser && controllers.keyboard(0)) {
					if (room.rules.opened()) {
						if (fresh) {
							if (sc==SDL_SCANCODE_UP) edit.row=-1;
							if (sc==SDL_SCANCODE_DOWN) edit.row=1;
							if (sc==SDL_SCANCODE_LEFT) edit.step=-1;
							if (sc==SDL_SCANCODE_RIGHT) edit.step=1;
							if (sc==SDL_SCANCODE_PAGEUP) edit.section=-1;
							if (sc==SDL_SCANCODE_PAGEDOWN) edit.section=1;
							if (sc==SDL_SCANCODE_RETURN || sc==SDL_SCANCODE_KP_ENTER) edit.save=true;
							if (sc==SDL_SCANCODE_ESCAPE || sc==SDL_SCANCODE_BACKSPACE) edit.cancel=true;
						}
						continue;
					}
					if (fresh && sc==SDL_SCANCODE_R) edit.open=true;
				}
				if (lobby && room.rules.opened()) {
					if (fresh && sc==SDL_SCANCODE_ESCAPE) edit.cancel=true;
					continue;
				}
				if (lobby && fresh && controllers.keyboard(0) && o.browse) {
					if (sc==SDL_SCANCODE_LEFT) direction=-1;
					if (sc==SDL_SCANCODE_RIGHT) direction=1;
				}
				if (sc==SDL_SCANCODE_ESCAPE) {
					if (fresh && !lobby && (retry[0] || retry[1])) {
						for (int i:{0,1}) if (retry[i]) {
							retry[i]=false; room.seats[i].rejoin.cancel("Retry cancelled");
						}
						continue;
					}
					if (lobby && (!room.again || (!controllers.keyboard(0) && !controllers.keyboard(1)))) { if(fresh) running=false; continue; }
					if (fresh) { esc=true; esc_pressed=true; }
					if (up) esc=false;
					continue;
				}
				if ((sc==SDL_SCANCODE_F1 || sc==SDL_SCANCODE_F2) && !lobby) {
					int i=sc==SDL_SCANCODE_F1 ? 0 : 1;
					auto &s=room.seats[i];
					if (!room.stopped && !consent.open() && (s.finished || s.stage()==Left || retry[i])) {
						if(fresh && !retry[i]) { retry[i]=true; s.request_retry(); }
						continue;
					}
				}
				if (sc==SDL_SCANCODE_RETURN || sc==SDL_SCANCODE_KP_ENTER) {
					if (enter_claim) { if (up) enter_claim=false; continue; }
					if (fresh && !controllers.keyboard(0) && !controllers.keyboard(1)) {
						int vacant=-1;
						for (int i:{0,1}) if (controllers.player(i).waiting()) { vacant=i; break; }
						if (vacant<0 && lobby)
							for (int i:{0,1}) if (!controllers.player(i).connected()) { vacant=i; break; }
						if (vacant>=0 && controllers.use_keyboard(vacant)) { enter_claim=true; continue; }
					}
					if (lobby && fresh)
						for (int i:{0,1}) if (controllers.keyboard(i)) kb_confirm=i;
				}
				if (lobby && fresh && sc==SDL_SCANCODE_BACKSPACE)
					for (int i:{0,1}) if (controllers.keyboard(i)) kb_release=i;
			}
			key_action|=fresh || ev.type==SDL_MOUSEBUTTONDOWN;
			if (!lobby) for (int i:{0,1}) if (controllers.keyboard(i)) {
				int w,h; SDL_GetWindowSize(screen.win,&w,&h);
				room.seats[i].event(ev,viewport(i,w,h));
			}
		}
		if (!running) break;
		controllers.poll();
		const bool voting=consent.open();
		const std::array input={controllers.player(0).sample(),controllers.player(1).sample()};
		if (!lobby || (room.again && !room.rules.opened())) {
			Consent::Inputs requests{};
			for(int i:{0,1}) {
				auto &p=controllers.player(i);
				auto &s=room.seats[i];
				const auto &frame=input[i];
				const bool kb=controllers.keyboard(i);
				leave[i].update(now,p.owner_epoch(),!interrupted && controllers.focused() && (kb || frame.ready),
				                kb ? esc_pressed : frame.hit(SDL_CONTROLLER_BUTTON_BACK),
				                kb ? esc : frame.down(SDL_CONTROLLER_BUTTON_BACK),voting,int(s.stage()),
				                kb ? key_action : (frame.pressed & ~(1u<<SDL_CONTROLLER_BUTTON_BACK))!=0);
				requests[i]={p.owner_epoch(),kb || p.connected(),leave[i].held || leave[i].completed,leave[i].tap};
				const bool left=s.finished || s.stage()==Left;
				if (retry[i] && (interrupted || !controllers.focused() || p.owner_epoch()!=s.retry_owner ||
				                 (left && frame.can_edit && frame.hit(SDL_CONTROLLER_BUTTON_B)))) {
					retry[i]=false; s.rejoin.cancel("Retry cancelled");
					s.retry_armed=false;
					continue;
				}
				if (!left || !frame.ready || p.owner_epoch()!=s.generation) s.retry_armed=false;
				else if (!frame.down(SDL_CONTROLLER_BUTTON_A)) s.retry_armed=true;
				if (left && !room.stopped && !voting && s.retry_armed && !retry[i] && frame.hit(SDL_CONTROLLER_BUTTON_A)) {
					retry[i]=true; s.request_retry();
				}
			}
			if (consent.update(now,!interrupted && controllers.focused(),requests)) {
				if (o.verify) {
					if (!proof.closing || proof.active<1350) throw std::runtime_error("exit without both holds");
					fprintf(stderr,"[couch] both players agreed to leave\n");
				}
				break;
			}
			if (o.verify && interrupted && proof.active) {
				if (consent.open() || leave[0].held || leave[1].held) throw std::runtime_error("vote survived focus loss");
				fprintf(stderr,"[couch] focus reset at %d, was voting %d, focused %d\n",proof.active,int(voting),int(controllers.focused()));
			}
			if (o.verify && voting!=consent.open()) fprintf(stderr,"[couch] exit vote %d at %d\n",int(consent.open()),proof.active);
		}
		if (lobby) {
			bool panel=room.rules.opened();
			const bool leaving=voting || consent.open() || leave[0].held || leave[1].held;
			for(int i:{0,1}) {
				auto &p=controllers.player(i);
				auto &seat=room.seats[i];
				if (seat.generation!=p.owner_epoch()) { seat.ready=false; seat.free_confirm=false; }
				if (!controllers.focused() || now-seat.release_at>=3000) seat.free_confirm=false;
				if (!p.connected() && !controllers.keyboard(i)) seat.ready=false;
				const auto &frame=input[i];
				if (room.again && leaving) { seat.ready=false; continue; }
				if (i==0 && !room.browser) {
					const bool changed=seat.generation!=p.owner_epoch();
					if (panel && (changed || interrupted || !controllers.focused() || (!controllers.keyboard(i) && !frame.ready)))
						edit.cancel=true;
					if (!interrupted && frame.ready && !controllers.keyboard(i)) {
						if (frame.hit(SDL_CONTROLLER_BUTTON_X)) edit.open=true;
						if (frame.hit(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) edit.step=-1;
						if (frame.hit(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) edit.step=1;
						if (frame.hit(SDL_CONTROLLER_BUTTON_DPAD_UP)) edit.row=-1;
						if (frame.hit(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) edit.row=1;
						edit.section=int(frame.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) -
						             int(frame.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
						edit.save=frame.hit(SDL_CONTROLLER_BUTTON_A);
						edit.cancel|=frame.hit(SDL_CONTROLLER_BUTTON_B);
					}
					if (!panel && edit.open && !edit.cancel && !changed && !interrupted && controllers.focused()) {
						room.rules.open(o.data);
						for(auto &s:room.seats) s.free_confirm=false;
						room.warning.clear();
						panel=true;
						edit={};
					}
				}
				if (panel || interrupted) continue;
				if (kb_confirm==i) { seat.ready=true; seat.free_confirm=false; }
				if (kb_release==i) seat.release(controllers,i,now);
				if (i==0 && o.browse && frame.ready) {
					if (frame.hit(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) direction=-1;
					if (frame.hit(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) direction=1;
				}
				if (frame.ready && frame.hit(SDL_CONTROLLER_BUTTON_A)) { seat.ready=true; seat.free_confirm=false; }
				// A miscentered stick or trigger must not strand this seat.
				// Only the deliberate two-press release gets the editor gate.
				if ((frame.ready || frame.can_edit) && frame.hit(SDL_CONTROLLER_BUTTON_B)) seat.release(controllers,i,now);
			}
			if (panel) {
				if (room.rules.update(edit)) room.reset_ready();
				if (!room.rules.error.empty()) room.warning=room.rules.error;
			}
			room.change_room(direction);
			if (room.browser && !room.browser->problem().empty()) room.reset_ready();
			if (!panel && room.seats[0].ready && room.seats[1].ready) {
				if (room.browser && !room.browser->result()) room.browser->confirm(now);
				else {
					controllers.set_lobby(false);
					lobby=false;
					room.accept();
				}
			} else if (room.browser) room.browser->cancel();
		}
		room.update();
		if (room.return_to_room()) {
			// A held attack or a stale retry cannot confirm a new match.
			lobby=true;
			controllers.set_lobby(true);
			enter_claim=esc=false;
			consent={};
			for (int i:{0,1}) {
				controllers.player(i).sample(false);
				leave[i]={}; retry[i]=false;
			}
		}
		if (room.stopped && !room.launched && !lobby) {
			if (o.verify) throw std::runtime_error(room.warning);
			lobby=true;
			controllers.set_lobby(true);
			room.reset_ready();
		}
		for (int i:{0,1}) {
			auto &s=room.seats[i];
			if (retry[i] && (room.stopped || consent.open() || interrupted || !controllers.focused())) {
				retry[i]=false; s.rejoin.cancel("Retry cancelled");
			}
			bool approved=false;
			if (retry[i] && s.finished) {
				if (!room.browser) approved=true; // the original private child host is still alive
				else {
					if (!s.rejoin.pending()) s.rejoin.begin(*room.browser,now,s.generation);
					const auto &other=room.seats[1-i];
					// Two failed seats require two openings. Do not race the
					// first reconnect for a single remaining place.
					const int needed=(other.finished || other.stage()==Left || retry[1-i]) ? 2 : 1;
					approved=s.rejoin.poll(*room.browser,now,needed);
					if (!s.rejoin.pending()) {
						retry[i]=false;
						fprintf(stderr,"[couch] retry P%d %s\n",i+1,approved?"same host confirmed":s.rejoin.message.c_str());
					}
				}
			}
			if (approved) {
				retry[i]=false;
				leave[i]={}; s.reset_receiver(i,o.verify); s.launch(o,i,room.endpoint);
			}
			auto p=controllers.take(i);
			// Route only the local exit key. Do not interrupt movement, a
			// custom button layout, or the other seat's held commands.
			if (!lobby) {
				const bool tap=!voting && !consent.open() && leave[i].tap && leave[i].menu && !p.resync && !retry[i] && int(s.stage())==leave[i].start_page;
				if (p.keyboard) {
					if (tap) {
						SDL_Event ev{};
						ev.key.keysym.scancode=SDL_SCANCODE_ESCAPE;
						ev.key.keysym.sym=SDLK_ESCAPE;
						ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; s.event(ev,{});
						ev.type=SDL_KEYUP; ev.key.state=SDL_RELEASED; s.event(ev,{});
					}
				} else {
					constexpr auto back=SDL_CONTROLLER_BUTTON_BACK;
					p.buttons&=~(1u<<back);
					unsigned n=0;
					for (unsigned k=0;k<p.count;++k) {
						auto edge=p.changes[k];
						if (edge.axis || edge.control!=back) p.changes[n++]=edge;
					}
					p.count=n;
					if (tap && n+2<=p.changes.size()) {
						p.changes[p.count++]={0,back,1};
						p.changes[p.count++]={0,back,0};
					}
				}
			}
			s.link.get()->can_type.store(!controllers.keyboard(1-i));
			s.send(p);
			if (o.verify) {
				auto &channel=*s.link.get();
				if(int(s.stage())!=previous[i]) {
					fprintf(stderr,"[couch] step %d P%d stage %d, pad %d, kb %d\n",proof.step,i+1,int(s.stage()),p.number,p.keyboard);
					previous[i]=int(s.stage());
				}
				samples<<proof.step<<','<<proof.active<<','<<i+1<<','<<int(s.stage())<<','<<p.number<<','<<p.waiting
				       <<','<<p.keyboard<<','<<channel.player.load()<<','<<channel.command.load()<<','<<channel.frames.load()
				       <<','<<channel.logic.load()<<','<<channel.overflows.load()<<','<<p.sequence<<','<<p.generation<<'\n';
			}
		}
		bool shot=o.verify && (proof.step==114 || proof.edit_step==10 || proof.edit_step==20 || proof.edit_step==49 || proof.edit_step==60 || (proof.active==0 && proof.step==1100) || proof.active==323 ||
		                       (proof.retry_test && proof.active==1800) || proof.active==483 || proof.active==541 || proof.active==860 || (proof.closing && proof.active==1200));
		if (shot || now-painted>=16) {
			painted=now;
			std::string alert;
			if (consent.open()) {
				int other=consent.waiting(0) ? 1 : 0;
				alert="P"+std::to_string(2-other)+" wants to leave    /    P"+std::to_string(other+1);
				alert+=controllers.keyboard(other) ? " hold Esc" : controllers.player(other).waiting()
				    ? " press Start on a free pad" : " hold Back / Select";
				alert+=controllers.keyboard(0)||controllers.keyboard(1) ?
					"    /    Tap Esc or Back to stay" : "    /    Tap Back to stay";
				alert+="    /    "+std::to_string(consent.seconds(now))+"s";
			}
			screen.draw(room,controllers,alert);
			if (shot) screen.capture(o,proof.active ? "arena-"+std::to_string(proof.active) : "room-"+std::to_string(proof.step));
		}
		if (o.verify && proof.active>=o.duration*100) {
			if (proof.closing) throw std::runtime_error("controller exit test failed");
			screen.capture(o,"final");
			for(int i:{0,1}) {
				auto &s=*room.seats[i].link.get();
				fprintf(stderr,"[couch] P%d frames %u, ticks %u, overflows %u\n",i+1,s.frames.load(),s.logic.load(),s.overflows.load());
				if (s.frames.load()<100 || s.status.load()!=Playing) throw std::runtime_error("player did not stay in the fight");
			}
			break;
		}
		if (o.verify && proof.step>(proof.rules_test?3000:480) && lobby) {
			screen.capture(o,"unavailable");
			throw std::runtime_error(room.browser ? room.browser->hint()+" / "+room.browser->line() : "both seats did not confirm");
		}
		if (o.verify && (room.seats[0].finished || (room.seats[1].finished && !proof.retry_test))) throw std::runtime_error("local player exited");
	}
	return 0;
}
} // namespace couch

int main(int argc,char **argv) {
	int rc=1;
	try {
		couch::Options options(argc,argv);
		pad::select_driver();
		// A hidden test has no focused window. Its inventory accepts only
		// synthetic devices. Normal play requires window focus.
		if (options.verify) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
		if (SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS)!=0) throw std::runtime_error(SDL_GetError());
		rc=couch::run(options);
	} catch (const std::exception &e) {
		fprintf(stderr,"[couch] %s\n",e.what());
	}
	SDL_Quit();
	return rc;
}
