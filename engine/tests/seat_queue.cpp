// The real focused-window queue and remote receiver. No SDL input devices,
// game content, display, sound card or network are needed.
#include "couch_ipc.h"
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace {
using namespace couch;
constexpr unsigned x=SDL_CONTROLLER_BUTTON_X, up=SDL_CONTROLLER_BUTTON_DPAD_UP;
constexpr unsigned start=SDL_CONTROLLER_BUTTON_START;
void check(bool ok, const char *text) { if (!ok) throw std::runtime_error(text); }

struct Link {
	std::unique_ptr<Shared> shared = std::make_unique<Shared>();
	pad::SeatClient controller{0};
	uint32_t dropped = 0, history_count = 0, samples = 0;
	Input in;
	Link() {
		shared->status.store(Playing);
		in.pad.number=1;
		in.pad.focused=in.pad.generation=1;
		send();
		drain();
		send();
		check(drain().ready,"neutral startup");
	}
	void send(bool accepted=true) {
		++in.pad.sequence;
		check(shared->send(in)==accepted,"unexpected queue capacity");
		in.pad.count=0;
	}
	void button(unsigned id,bool value) {
		in.pad.changes[in.pad.count++]={0,uint8_t(id),int16_t(value)};
		if (value) in.pad.buttons|=1u<<id; else in.pad.buttons&=~(1u<<id);
	}
	pad::Frame drain() {
		Input value;
		bool old=false;
		samples=history_count=0;
		while (shared->receive(value,dropped,old)) {
			++samples;
			history_count+=old;
			check(controller.receive(value.pad,old),"refused valid packet");
		}
		return controller.player().sample();
	}
};
void run() {
	for (int depth=1;depth<=32;++depth) {
		Link q;
		// One held direction and two taps, no real queue overflow.
		q.button(up,true);
		q.button(x,true); q.button(x,false);
		q.button(start,true); q.button(start,false);
		for (int i=0;i<depth;++i) q.send();
		auto f=q.drain();
		check(f.ready && f.down(up) && f.y==-1,"lost held direction");
		check(f.hit(x)==(depth<=10) && f.hit(start)==(depth<=10),"stale tap");
		check(q.history_count==unsigned(std::max(0,depth-10)) && q.samples==unsigned(depth),"bad history length");
		// A recent tap must still be delivered once after an old release.
		q.button(up,false);
		for (int i=1;i<depth;++i) q.send();
		q.button(x,true); q.button(x,false); q.send();
		f=q.drain();
		check(f.ready && !f.down(up) && f.hit(x) && !f.down(x),"missed recent punch or release");
		q.send();
		check(!q.drain().hit(x),"duplicate tap");
	}
	for (auto stage : {Connecting,Joined,Picking,Playing,Left,Finished}) {
		Link q;
		q.shared->status.store(stage);
		q.button(up,true);
		for (int i=0;i<11;++i) q.send();
		auto f=q.drain();
		check(f.ready==(stage==Playing),"backlog escaped a menu");
	}
	{
		Link q;
		q.in.pad.keyboard=1; q.in.pad.number=0; ++q.in.pad.generation;
		for (int i=0;i<11;++i) q.send();
		q.drain();
		check(q.samples==1 && !q.history_count && q.controller.keyboard(),"keyboard backlog");
	}
	for (int failure=0;failure<5;++failure) {
		Link q;
		q.button(up,true);
		for (int i=0;i<16;++i) q.send();
		if (failure==0) ++q.in.pad.sequence;
		if (failure==1) ++q.in.pad.generation;
		if (failure==2) q.in.pad.resync=1;
		if (failure==3) q.in.pad.focused=0;
		q.send();
		q.in.pad.focused=1; q.in.pad.resync=0;
		for (int i=17;i<32;++i) q.send();
		if (failure==4) q.send(false);
		auto f=q.drain();
		check(!f.ready && !f.combat && !f.y,"invalidated controls remained armed");
		q.button(up,false); q.send(); q.drain();
		q.button(x,true); q.send();
		f=q.drain();
		check(f.ready && f.hit(x),"fresh input after neutral");
	}
}
} // namespace
int main(int, char **) {
	try {
		run();
		std::puts("32 depths, menu, keyboard, gap, owner, reset, focus and overflow checks passed");
		return 0;
	} catch (const std::exception &e) {
		std::fprintf(stderr,"seat queue: %s\n",e.what());
		return 1;
	}
}
