// Pure controller + camera + overlay tests. An SDL window is not required.
#include "fight_look.h"
#include "frame_pacing.h"
#include "practice_orbit.h"
#include "game/practice_travel.h"
#include "game/ui.h"
#include "projected_markers.h"
#include <cstdio>
#include <optional>
#include <stdexcept>
namespace {
void check(bool ok,const char *reason) { if (!ok) throw std::runtime_error(reason); }
bool close(float a,float b) { return std::abs(a-b)<.0001f; }
void local_input_samples() {
	using game::Input;
	using Samples = game::LocalInputSamples;
	Samples samples;
	Input a, b, neutral, forward;
	a.left_kick = a.up = true;
	b.right_kick = true;
	forward.up = true;
	auto poll = [&] {
		std::vector<Samples::State> result;
		samples.drain([&](auto state) { result.push_back(state); });
		return result;
	};
	samples.submit(forward,true,8,1);
	samples.submit(neutral,true,8,1);
	samples.submit(a,true,8,1);
	samples.submit(b,true,8,1);
	check(poll() == std::vector{Samples::encode(forward),Samples::encode(neutral),Samples::encode(a),Samples::encode(b)},
	      "short directions, releases and attacks must keep their order without inventing a chord");
	check(poll().empty(),"an old presentation sample was replayed");
	samples.submit(a,true,8,1);
	samples.submit(neutral,true,80,1);
	check(poll()==std::vector{Samples::encode(neutral)},"a stall revived a short attack");
	samples.submit(a,true,8,1);
	samples.submit(neutral,true,8,2);
	check(poll().empty(),"a replacement controller inherited an attack");
	samples.submit(a,true,8,2);
	samples.submit(neutral,false,8,2);
	check(poll().empty(),"a paused view kept an attack");
}

void menu_widgets() {
	using namespace game::ui;
	game::World world(std::filesystem::temp_directory_path(),[](const std::string &){return false;});
	AppManager app(world);
	Gui gui(app);
	int difficulty=0;
	auto *combo=gui.root().add<Combo>(std::vector<std::string>{"Rookie","Amateur","Veteran"},&difficulty);
	check(gui.controller_targets()==std::vector<Ctl *>{combo},"combo children are separate pad targets");
	combo->open();
	check(gui.controller_popup_key(SDLK_DOWN) && gui.controller_popup_key(SDLK_DOWN),"pad cannot navigate the dropdown");
	check(difficulty==0 && gui.popup_open(),"preview committed the difficulty");
	check(gui.controller_popup_key(SDLK_RETURN) && difficulty==2 && !gui.popup_open(),"A did not commit the highlighted difficulty");
	combo->open();
	gui.controller_popup_key(SDLK_UP);
	gui.controller_popup_key(SDLK_ESCAPE);
	check(difficulty==2 && !gui.popup_open(),"B committed a popup draft");
	bool cancelled=false;
	gui.confirm("Confirm","Test",[&](bool yes){ cancelled=!yes; });
	auto dialog=gui.controller_targets();
	check(!dialog.empty() && std::find(dialog.begin(),dialog.end(),combo)==dialog.end(),"modal navigation can reach the page behind it");
	gui.key(SDLK_ESCAPE);
	check(cancelled && !gui.modal(),"B could not cancel a confirmation dialog");
	auto mode=app.render_global;
	mode.borderless=1;
	app.change_window=[](const auto &){return false;};
	check(!app.apply_video(mode) && !app.render_global.borderless,"failed display change was committed");
	auto stock=AppManager::RenderOptions::from_registry(app);
	check(stock.shadows==3 && stock.texture==0 && stock.lights && stock.bump,"fresh profile is below stock High");
	game::UltraVideo options;
	options.pipeline=game::VideoPipeline::Ultra;
	options[game::UltraSetting::Motion]=.35f;
	int changes=0;
	app.apply_ultra_video=[&](const auto &) { ++changes; };
	app.save_ultra_video(options);
	app.load_ultra_video({});
	check(changes==2 && app.ultra_video.pipeline==game::VideoPipeline::Ultra &&
	      close(app.ultra_video[game::UltraSetting::Motion],.35f),"Ultra options did not round trip");
	app.change_window=[](const auto &){return true;};
	check(app.apply_video(mode) && app.render_global.borderless && app.registry_bool("Preferences\\Renderer\\Full Screen"),"live borderless was not saved");
}
void frame_pacing() {
	for (const unsigned refresh : {60u,120u,144u,240u}) {
		double pending=0.;
		uint32_t simulated=0;
		for (unsigned i=0;i<refresh;++i) {
			pending+=1000./refresh;
			const auto step=app::take_frame_ms(pending,1,100);
			check(step>0,"a refresh interval was skipped");
			simulated+=step;
		}
		check(std::abs(simulated+pending-1000.)<1.e-8,"fractional time was lost");
	}
	double pending=8.5;
	check(app::take_frame_ms(pending,20,100)==0 && pending==8.5,"offscreen cadence changed");
	pending+=12.25;
	check(app::take_frame_ms(pending,20,100)==20 && pending==.75,"offscreen remainder was lost");
	pending=125.5;
	check(app::take_frame_ms(pending,1,100)==100 && pending==0.,"local catch-up was unbounded");
	pending=255.5;
	check(app::take_frame_ms(pending,1,250)==250 && pending==0.,"network catch-up was unbounded");
}
void practice_chain() {
	game::World w(std::filesystem::temp_directory_path(),[](const std::string &){return false;});
	game::GameObject practice, rules;
	practice.name="Practice";
	rules.name="Last Man Standing";
	auto master=std::make_shared<game::SessionState>(), game=std::make_shared<game::SessionState>();
	auto allowed=[&]{return game::is_solo_practice(w);};
	check(!allowed(),"no session");
	master->begun=master->single_player=true;
	master->master_description=&practice;
	game->begun=true;
	game->master_description=&rules;
	w.sessions={master,game};
	w.session=game;
	check(!allowed(),"ordinary Last Man Standing");
	game->owner=master.get();
	check(allowed(),"Practice child");
	game->begun=false;
	check(!allowed(),"unstarted match");
	game->begun=true;
	for (auto *page : {game.get(),master.get()}) {
		page->ended=true; check(!allowed(),"ended"); page->ended=false;
		page->replaying=true; check(!allowed(),"replay"); page->replaying=false;
	}
	master->single_player=false; check(!allowed(),"multiplayer"); master->single_player=true;
	master->owner=game.get(); check(!allowed(),"cycle"); master->owner=nullptr;
	master->master_description=nullptr; check(!allowed(),"missing owner description");
	w.sessions.clear(); w.session.reset();
}

using Vec=std::array<float,3>;
struct Fragments {
	inline static uint32_t visible=22;
	void clear() {}
	void step() {}
	unsigned get(uint32_t id) const { return id==visible ? 400u : 0u; }
};
struct Wall {
	bool active=false;
	std::optional<Vec> segment_point(const Vec &a,const Vec &b) const {
		if (!active) return {};
		return Vec{.5f*(a[0]+b[0]),.5f*(a[1]+b[1]),.5f*(a[2]+b[2])};
	}
};
void flick_curve() {
	// One sample out, then immediate spring-back. Nearly identical
	// deflections must never straddle a switch between a tap and a flick.
	auto pulse=[](float x) {
		pad::FlickLook flick;
		float h=0, v=0, peak=0;
		for (int i=0;i<20;++i) {
			flick.update({true,i ? 0.f : x},20,h,v);
			peak=std::max(peak,h);
		}
		check(!h && !v,"partial flick failed to recenter");
		return peak;
	};
	float previous=0;
	for (int i=0;i<=1000;++i) {
		float peak=pulse(i/1000.f);
		check(peak+.0001f>=previous && peak-previous<.025f,"flick strength discontinuity");
		previous=peak;
	}
	check(std::abs(pulse(.6000518f)-pulse(.5999956f))<.002f,"adjacent virtual axis inputs diverged");
	for (float sign : {-1.f,1.f}) {
		// Sample a single full deflection and compare at the same elapsed
		// times. A brief flick must not disappear at faster presentation rates.
		for (int step : {1,8,16,20,33,50}) {
			pad::FlickLook flick;
			float yaw=0, tilt=0;
			int t=0;
			for (int end : {100,105,160,240,300,382,383,600}) {
				while (t<end) {
					int dt=std::min(step,end-t);
					float last=yaw;
					flick.update({true,t==0 ? sign : 0},dt,yaw,tilt);
					check(sign*yaw>=0 && std::abs(yaw)<=18.0001f && tilt==0 &&
					      std::abs(yaw-last)<=dt*.175f+.0001f,"flick direction, bounds or rate");
					t+=dt;
				}
				float u=std::clamp((float(t)-18.f/.175f)/280.f,0.f,1.f);
				float expected=std::min(18.f,float(t)*.175f)*(1-u*u*(3-2*u));
				check(close(sign*yaw,expected),"flick return changed with sample rate");
				if (t>=383) check(yaw==0,"flick did not return exactly");
			}
		}
	}
	pad::FlickLook flick;
	float yaw=0, tilt=0;
	auto drive=[&](float x,float y=0.f,int ms=20) {
		flick.update({true,x,y},ms,yaw,tilt);
		return yaw;
	};
	check(drive(1,0,0)==0 && close(drive(1,0,500),8.75f),"flick stall bound");
	for (int i=0;i<20;++i) drive(1);
	check(close(yaw,18),"held RS overshot or drifted back");
	for (int i=0;i<7;++i) drive(0);
	check(close(yaw,9),"halfway home");
	for (int i=0;i<7;++i) drive(0);
	check(yaw==0,"held peek stuck");
	drive(1); drive(.16f); drive(0);
	check(close(yaw,10.5f),"sampled inward pass swallowed a short flick");
	check(close(drive(-1),7) && close(drive(-1),3.5f),"direct reversal held stale direction");
	for (int i=0;i<10;++i) drive(-.25f);
	check(close(yaw,-4.5f),"deliberate partial tilt cannot settle");
	for (int i=0;i<20;++i) drive(0);
	for (int i=0;i<12;++i) drive(.8f,.6f);
	check(close(yaw,14.4f) && close(tilt,-.6f*18.f*.074f/.175f),"flick diagonal signs");
	flick.update({},20,yaw,tilt);
	check(!yaw && !tilt && drive(0)==0,"missing frame retained flick");
	drive(1); drive(std::numeric_limits<float>::quiet_NaN());
	check(!yaw && !tilt,"invalid input retained flick");
	yaw=-120; tilt=14;
	for (int i=0;i<60;++i) {
		float last=yaw;
		drive(0);
		check(yaw>=last && yaw<=0 && yaw-last<=3.5001f,"wide pin release snapped or overshot");
	}
	check(!yaw && !tilt,"wide pin never recentered");
}
void orbit() {
	struct Actor {
		uint32_t handle;
		Vec t;
		bool spawned=true,visible=true;
		const Actor &world() const { return *this; }
	};
	struct Fighter { Actor *actor; };
	Actor left{22,{18,2,70}},right{23,{-15,2,70}};
	Fighter first{&left},second{&right};
	std::array<Fighter*,2> roster{&first,&second};
	app::OrbitController<Fragments> view;
	Wall arena;
	auto mode=pad::Trial::Mode::Look;
	uint32_t owner=1, camera=9, player=10;
	Vec eye,f,up;
	float projection[16];
	glu::perspective(projection,60,1.5f,10,10000);
	auto run=[&](float x=0.f,float y=0.f,bool toggle=false,int dt=20) {
		pad::Trial::Output s;
		s.mode=mode;
		s.pin_toggle=toggle;
		s.cancel_pin=x!=0 || y!=0;
		view.sample(true,s,{true,x,y},dt,owner);
		eye={0,18,-55}; f={0,0,1}; up={0,1,0};
		view.apply(eye.data(),f,up,projection,camera,player,Vec{},roster,
		           [](const Actor *){return true;},arena,0);
		float dot=f[0]*up[0]+f[1]*up[1]+f[2]*up[2];
		check(close(dot,0),"camera basis lost orthogonality");
		return view.yaw();
	};
	check(run(1)==0 && run(0,1)==0 && run(-1)==0,"vertical recenter");
	run();
	check(close(run(1),3.5f) && f[0]<0 && eye[0]>0,"pan about torso");
	check(close(run(),3.5f),"free look springs back");
	run(0,1); check(f[1]<0 && eye[1]>18,"down input");
	check(close(run(1,0,false,350),12.25f),"stall cap");
	++owner; check(run(1)==0,"new controller inherited pan"); run();
	check(run(0,0,true)<0 && view.pin()==22,"follow visible rival only");
	const float held=view.yaw();
	Fragments::visible=23;
	for (int i=0;i<7;++i) check(close(run(),held) && view.pin()==22,"watched hidden coordinates");
	check(close(run(),held) && !view.pin(),"transferred on loss");
	run(0,0,true); check(view.pin()==23,"fresh click failed");
	run(0,0,true); check(!view.pin(),"did not release");
	run(0,0,true); run(1); check(!view.pin(),"manual turn did not cancel");
	run(0,0,true); right.spawned=false; run(); check(!view.pin(),"watching removed fighter");
	run(0,0,true); check(!view.pin() && !view.yaw(),"no visible rival fallback");
	arena.active=true; run(1);
	check(close(std::hypot(eye[0],eye[2]),24.5f),"wall clearance");
	++camera; check(!run(1),"camera switch retained pan");
	run(); run(1); ++player; check(!run(1),"player switch retained pan");
	view.sample(false,{}, {},20,owner);
	check(!view.active() && !view.pin() && !view.yaw(),"inactive menu");

	mode=pad::Trial::Mode::Flick;
	arena.active=false;
	check(run(1)==0 && run(0,1)==0 && run(1)==0,"carried RS on flick entry");
	run();
	check(close(run(-1),-3.5f) && f[0]>0 && eye[0]<0,"left flick orbits in wrong direction");
	for (int i=0;i<4;++i) run();
	check(close(view.yaw(),-17.5f),"short flick not visible");
	for (int i=0;i<15;++i) run();
	check(view.yaw()==0 && eye==Vec{0,18,-55} && f==Vec{0,0,1} && up==Vec{0,1,0},"authored view not restored");
	run(0,1);
	check(f[1]<0 && eye[1]>18,"downward flick");
	arena.active=true; run();
	check(close(std::hypot(std::hypot(eye[0],eye[2]),eye[1]-18),24.5f),"flick wall clearance");
	arena.active=false;
	for (auto *id : {&owner,&camera,&player}) {
		++*id;
		check(!run(1) && !run(0,1) && !run(-1),"flick survived owner or camera change");
		run(); check(close(run(1),3.5f),"fresh flick after neutral");
	}
	view.sample(false,{}, {},20,owner);
	check(!view.active() && !view.yaw() && !run(-1),"menu retained flick");
	run();
	Fragments::visible=22;
	run(0,0,true); check(view.pin()==22 && view.yaw()<0,"flick follow failed");
	run(1); check(!view.pin(),"flick failed to release follow");
	for (int i=0;i<25;++i) run();
	check(view.yaw()==0,"flick follow release did not settle");
	Fragments::visible=0;
	run(1); run(0,0,true);
	check(!view.pin() && !view.yaw() && !run(),"failed acquisition revived old flick");
	mode=pad::Trial::Mode::Look;
	run();
	for (int i=0;i<17;++i) run(1);
	check(close(run(),59.5f),"explicit free look lost full travel or persistence");
}
void lens() {
	app::FighterLook view;
	using Mode=app::FighterLook::Mode;
	check(view.startup_mode(nullptr)==Mode::Swivel && view.startup_mode("")==Mode::Swivel &&
	      view.startup_mode("off")==Mode::Off && view.startup_mode("bad")==Mode::Off,
	      "regular fights default to camera swivel and honour explicit modes");
	check(view.startup_mode(nullptr,Mode::Flick)==Mode::Flick && view.startup_mode("evade",Mode::Flick)==Mode::Evade,
	      "explicit Movement Lab camera and remapped RS modes");
	using Axis=std::array<float,3>;
	uint32_t pad=3,eye=7,actor=4;
	auto turn=[&](float x,float y,int dt=20,bool active=true) {
		view.sample({active,x,y},dt,pad);
		Axis f{0.f,0.f,1.f},up{0.f,1.f,0.f};
		view.apply(f,up,1.f,eye,actor);
		check(up==Axis{0.f,1.f,0.f} && close(f[1],0) && close(f[2],std::cos(view.angle()*.0174532925f)),"pitch changed");
		check(close(f[0],-std::sin(view.angle()*.0174532925f)),"wrong horizontal direction");
		return view.angle();
	};
	check(turn(1,0)==0,"enabled by default");
	view.mode=Mode::Fixed18;
	check(turn(1,0)==0 && turn(0,1)==0 && turn(-1,0)==0,"uncentred start");
	check(turn(0,0)==0 && close(turn(1,0),18),"glance");
	check(close(turn(0,0,100),9) && turn(0,0,100)==0,"return time");
	for (auto *id : {&pad,&eye,&actor}) {
		check(close(turn(-1,0),-18),"negative input");
		++*id;
		check(turn(1,0)==0 && turn(1,0)==0 && turn(0,0)==0,"cut handoff");
	}
	view.mode=Mode::Capped;
	check(turn(0,0)==0 && close(turn(1,0),35),"FOV limit");
	check(turn(1,0,20,false)==0 && turn(1,0)==0,"unready reset");
	SDL_Event e{};
	e.type=SDL_KEYDOWN;
	e.key.keysym.sym=SDLK_F8;
	e.key.keysym.mod=KMOD_CTRL;
	check(view.key(e) && view.mode==Mode::Flick,"Ctrl+F8 enters flick from capped");
	e.key.repeat=1;
	check(view.key(e) && view.mode==Mode::Flick,"Ctrl+F8 repeat changed mode");
	e.type=SDL_KEYUP;
	check(view.key(e),"Ctrl+F8 release leaked");
	check(!turn(1,0) && !turn(0,1) && !turn(-1,0) && !turn(0,0),"flick accepts carried input");
	for (float sign : {-1.f,1.f}) {
		pad::FlickLook orbit;
		float yaw=0, tilt=0;
		for (int i=0;i<20;++i) {
			const float x=i ? 0.f : sign;
			orbit.update({true,x},20,yaw,tilt);
			check(close(turn(x,0),yaw),"normal and Practice horizontal flicks differ");
		}
		check(!view.angle() && turn(0,1)==0,"flick retained a tilt or residual");
	}
	for (auto *id : {&pad,&eye,&actor}) {
		check(close(turn(1,0),3.5f),"new flick after neutral");
		++*id;
		check(!turn(0,-1) && !turn(1,0) && !turn(0,0) && !turn(0,0),"flick survived a camera cut");
	}
	check(close(turn(-1,0),-3.5f) && !turn(0,0,20,false) && !turn(-1,0) && !turn(0,0),
	      "menu or focus transition carried a flick");
	e.type=SDL_KEYDOWN;
	e.key.repeat=0;
	check(view.key(e) && view.mode==Mode::Swivel,"Ctrl+F8 enters swivel from flick");
	e.type=SDL_KEYUP;
	check(view.key(e),"swivel consumes shortcut release");
	e.type=SDL_KEYDOWN;
	check(view.key(e) && view.mode==Mode::Off && !turn(1,0),"Ctrl+F8 exits swivel");
	e.type=SDL_KEYUP;
	check(view.key(e),"exit key release leaked");
	view.mode=pad::Glance::parse("evade");
	check(view.mode==Mode::Evade && !pad::Glance::moves_camera(view.mode) &&
	      !turn(0,0) && !turn(1,0) && !turn(-1,0) && !turn(0,-1), "evades cannot also move the camera");
	e.type=SDL_KEYDOWN;
	check(!view.key(e) && view.mode==Mode::Evade, "camera shortcut changed the action scheme");
	view.mode=Mode::Flick;
	check(!turn(1,0) && !turn(0,0) && close(turn(-1,0),-3.5f),"flick after leaving RS controls");

	view.mode=Mode::Swivel;
	struct Arena {
		bool wall = false;
		std::optional<Axis> segment_point(Axis from, Axis to) const {
			if (!wall) return {};
			return Axis{from[0],from[1],(from[2]+to[2])/2};
		}
	} arena;
	auto swivel=[&](pad::Look input) {
		view.sample(input,20,pad);
		Axis position{0.f,18.f,-55.f}, f{0.f,0.f,1.f}, up{0.f,1.f,0.f};
		view.apply_view(position.data(),f,up,1.f,eye,actor,{0.f,0.f,0.f},arena);
		return std::pair{position, f};
	};
	const Axis stock_eye{0.f,18.f,-55.f};
	check(swivel({true,1,0,true}).first==stock_eye,"swivel took the previous owner's held input");
	check(swivel({true}).first==stock_eye,"centred swivel moved the camera");
	auto rear=swivel({true,0,0,true});
	check(close(rear.first[2],55) && close(rear.second[2],-1),"rear view did not move in front of the fighter");
	arena.wall=true;
	check(close(swivel({true,0,0,true}).first[2],24.5f),"rear view passed through an arena wall");
	arena.wall=false;
	check(swivel({true}).first==stock_eye,"rear view latched on release");
	auto diagonal=swivel({true,1,-1});
	check(diagonal.first[0]>0 && diagonal.second[0]<0 && diagonal.second[1]>0 &&
	      close(view.angle(),9.6f) && view.tilt()>0,"swivel axes did not move the rig");
	for (int i=0;i<20;++i) swivel({true});
	check(!view.moved() && swivel({true}).first==stock_eye,"swivel did not settle");
	++pad;
	check(swivel({true,0,0,true}).first==stock_eye,"rear view survived an owner change");
}
void markers() {
	using Primitive=game::World::Primitive;
	render::ProjectedMarkers labels;
	std::array<float,16> base{};
	base[0]=base[5]=base[10]=base[15]=1;
	auto other=base;
	other[12]=.3f; other[13]=-.1f;
	labels.set_view(other);
	labels.add(.5f,.75f,{0,.5f,0});
	game::GameObject frame,texture,mesh,other_mesh;
	frame.name="TargetMiniStats";
	texture.name="HealthBar";
	Primitive plate;
	plate.kind=Primitive::Quad; plate.mesh=&mesh; plate.texture=&frame; plate.follows_view=true;
	plate.box[0]=.56f; plate.box[2]=.44f; plate.box[1]=.77f; plate.box[3]=.72f;
	const std::vector<const Primitive *> visible{&plate};
	Primitive element;
	element.mesh=&mesh;
	element.texture=&texture;
	element.kind=Primitive::StatusBar;
	element.follows_view=true;
	element.box[0]=.45f; element.box[1]=.735f;
	element.box[2]=.55f; element.box[3]=.745f;
	auto live=element;
	check(labels.place(live,.75f,visible) && close(live.box[0],.65f) && close(live.box[1],.685f) &&
	      close(live.box[2],.75f) && close(live.box[3],.695f),"projected bar placement");
	auto frame_copy=plate;
	check(labels.place(frame_copy,.75f,visible) && close(frame_copy.box[0],.76f) &&
	      close(frame_copy.box[1],.72f),"plate and bar moved separately");
	auto fixed=element;
	fixed.mesh=&other_mesh;
	check(labels.place(fixed,.75f,visible) && fixed.box[0]==element.box[0],"unrelated status on another mesh");
	fixed=element;
	check(labels.place(fixed,.75f,{}) && fixed.box[0]==element.box[0],"unframed bar moved");
	fixed=plate; fixed.texture=&texture;
	check(labels.place(fixed,.75f,visible) && fixed.box[0]==plate.box[0],"unrelated graphic moved");
	for (const char *message:{"READY","FIGHT","KO","Wins","!"}) {
		Primitive text;
		text.follows_view=true; text.x=.5f; text.y=.75f; text.text=message; text.mesh=&mesh;
		check(labels.place(text,.75f,visible) && text.x==.5f && text.y==.75f,"centred prompt moved");
	}
	fixed=element;
	fixed.box[1]=.02f; fixed.box[3]=.05f;
	check(labels.place(fixed,.75f,visible) && fixed.box[0]==element.box[0],"unrelated HUD sharing the same x moved");
	fixed=element; fixed.follows_view=false;
	check(labels.place(fixed,.75f,visible) && fixed.box[0]==element.box[0],"static HUD moved");
	// A previous HUD query centred the plate. Even with zero stick
	// offset the present image now places the target left of centre.
	auto current=base;
	current[12]=-.24f;
	current[13]=.18f;
	labels.set_view(current);
	auto shifted=element;
	check(labels.place(shifted,.75f,visible) && close(shifted.box[0],.29f) &&
	      close(shifted.box[1],.825f),"meter lags camera during an ordinary turn");
	other[15]=-1;
	labels.set_view(other);
	check(!labels.place(element,.75f,visible),"behind-player label");
	auto behind=plate;
	check(!labels.place(behind,.75f,visible),"behind-player frame");
	Primitive prompt;
	prompt.follows_view=true; prompt.x=.5f; prompt.y=.75f; prompt.text="READY";
	check(labels.place(prompt,.75f,visible),"hiding an offscreen meter hid the announcement");
	labels.clear();
	check(labels.place(element,.75f,visible) && close(element.box[0],.45f),"stale anchor");
}
}
int main(int,char**) {
	try { lens(); markers(); practice_chain(); flick_curve(); orbit(); frame_pacing(); menu_widgets(); local_input_samples(); std::puts("View controls passed"); return 0; }
	catch (const std::exception &e) { std::fprintf(stderr,"view controls: %s\n",e.what()); return 1; }
}
