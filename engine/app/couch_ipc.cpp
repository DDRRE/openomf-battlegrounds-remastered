#include "couch_ipc.h"
#include "gl_util.h"
#include <charconv>
#include <filesystem>
#include <stdexcept>
#include <new>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace couch {
using std::memory_order_acquire;
using std::memory_order_release;
using std::memory_order_relaxed;
Mapping::~Mapping() {
#ifdef _WIN32
	if (shared_) UnmapViewOfFile(shared_);
	if (native_ != -1) CloseHandle(reinterpret_cast<HANDLE>(native_));
#else
	if (shared_) munmap(shared_, sizeof(Shared));
	if (native_ != -1) close(int(native_));
#endif
}
void Mapping::create(int which,bool diagnostic) {
#ifdef _WIN32
	SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
	HANDLE h=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,DWORD(sizeof(Shared)),nullptr);
	if (!h) throw std::runtime_error("cannot allocate local seat");
	native_=reinterpret_cast<intptr_t>(h);
	void *mem=MapViewOfFile(h,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared));
	if (!mem) throw std::runtime_error("cannot access local seat");
#else
	char path[]="/tmp/openbg-seat-XXXXXX";
	int fd=mkstemp(path);
	if (fd<0) throw std::runtime_error("cannot allocate local seat");
	unlink(path);
	native_=fd;
	if (fcntl(fd,F_SETFD,FD_CLOEXEC)<0 || ftruncate(fd,sizeof(Shared))) throw std::runtime_error("cannot size local seat");
	void *mem=mmap(nullptr,sizeof(Shared),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
	if (mem==MAP_FAILED) throw std::runtime_error("cannot access local seat");
#endif
	shared_=new(mem) Shared{};
	shared_->seat=unsigned(which);
	shared_->diagnostic=diagnostic;
}
void Mapping::open(const std::string &id) {
	intptr_t number = 0;
	auto r=std::from_chars(id.data(),id.data()+id.size(),number);
	if (r.ec!=std::errc{} || r.ptr!=id.data()+id.size() || number<3) throw std::runtime_error("invalid local seat");
#ifdef _WIN32
	HANDLE h=reinterpret_cast<HANDLE>(number);
	void *mem=MapViewOfFile(h,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared));
	if (!mem) throw std::runtime_error("seat was not inherited");
#else
	struct stat st{};
	if (number>INT32_MAX || fstat(int(number),&st) || st.st_size!=sizeof(Shared))
		throw std::runtime_error("seat was not inherited");
	void *mem=mmap(nullptr,sizeof(Shared),PROT_READ|PROT_WRITE,MAP_SHARED,int(number),0);
	if (mem==MAP_FAILED) throw std::runtime_error("cannot access inherited seat");
#endif
	native_=number;
	shared_=static_cast<Shared *>(mem);
	if (shared_->protocol!=tag || shared_->size!=sizeof(Shared) || shared_->seat>=2)
		throw std::runtime_error("different seat protocol");
}

void Input::append(const SDL_Event &e) {
	if (count>=events.size() || pad.resync) { count=0; pad.resync=1; return; }
	Event item{};
	item.type=e.type;
	switch(e.type) {
	case SDL_KEYDOWN: case SDL_KEYUP:
		item.x=e.key.keysym.scancode; item.y=e.key.keysym.sym;
		item.a=e.key.keysym.mod; item.b=e.key.repeat; break;
	case SDL_TEXTINPUT: SDL_strlcpy(item.text,e.text.text,sizeof(item.text)); break;
	case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
		item.x=e.button.x; item.y=e.button.y;
		item.a=e.button.button; item.b=e.button.clicks; break;
	case SDL_MOUSEMOTION:
		item.x=e.motion.x; item.y=e.motion.y; item.a=e.motion.xrel; item.b=e.motion.yrel;
		if (count && events[count-1].type==e.type) {
			auto &last=events[count-1];
			last.x=item.x; last.y=item.y; last.a+=item.a; last.b+=item.b;
			return;
		}
		break;
	case SDL_MOUSEWHEEL: item.x=e.wheel.x; item.y=e.wheel.y; break;
	default: return;
	}
	events[count++]=item;
}
bool Shared::send(const Input &in) {
	auto pos=writes.load(memory_order_relaxed);
	if (uint32_t(pos-reads.load(memory_order_acquire))>=queue.size()) {
		overflows.fetch_add(1,memory_order_release);
		return false;
	}
	queue[pos%queue.size()]=in;
	writes.store(pos+1,memory_order_release);
	return true;
}
bool Shared::receive(Input &out, uint32_t &seen_overflows, bool &history) {
	auto read=reads.load(memory_order_relaxed);
	auto count=writes.load(memory_order_acquire);
	if (count==read) return false;
	// A full queue can still be intact. Check actual drops before letting
	// a slow gamepad reader retain held controls. Menus and keyboard
	// events keep their existing ten-packet limit.
	const auto drops=overflows.load(memory_order_acquire);
	const bool backlog=uint32_t(count-read)>10;
	const auto &first=queue[read%queue.size()].pad;
	history=backlog && drops==seen_overflows && status.load(memory_order_relaxed)==Playing
	        && first.number && !first.keyboard;
	const bool reset=drops!=seen_overflows || (backlog && !history);
	seen_overflows=drops;
	if (reset) read=count-1;
	out=queue[read%queue.size()];
	if (reset) out.pad.resync=1;
	reads.store(read+1,memory_order_release);
	return true;
}
Client::Client(const std::string &id) {
	if (id.empty()) return;
	map_.open(id);
	remote_=std::make_unique<pad::SeatClient>(seat());
	remote_->enable_startup_config();
	if (diagnostic()) {
		if (auto *p=SDL_getenv("OPENBG_PROFILE_DIR"); p && *p)
			applied_.open(std::filesystem::path(std::u8string(p,p+std::strlen(p)))/"applied.csv");
		if (!applied_) throw std::runtime_error("cannot log local input test");
	}
	last_=SDL_GetTicks();
	received_.reserve(48);
}
void Client::focus(bool active) {
	keys_.fill(0); mouse_=0; mods_=KMOD_NONE;
	focused_=active;
	SDL_Event ev{};
	ev.type=SDL_WINDOWEVENT;
	ev.window.event=active ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST;
	received_.push_back(ev);
}
void Client::read() {
	auto &s=*map_.get();
	s.receiving.store(1,memory_order_release);
	uint32_t now=SDL_GetTicks();
	uint32_t pulse=s.pulse.load(memory_order_acquire);
	if (pulse!=pulse_) { pulse_=pulse; last_=now; }
	if (s.quit.load(memory_order_acquire) || now-last_>=10000) {
		SDL_Event ev{}; ev.type=SDL_QUIT; received_.push_back(ev); return;
	}
	if (now-last_>=400) {
		if (!stalled_) {
			remote_->lost(); stalled_=true;
			focus(false);
		}
		return;
	}
	Input in;
	bool history=false;
	while (s.receive(in,seen_overflows_,history)) {
		auto &p=in.pad;
		if (in.count>in.events.size() || !remote_->receive(p,history)) {
			remote_->lost(); focus(false); stalled_=true; continue;
		}
		bool reset=stalled_ || p.sequence!=sequence_+1 || p.generation!=generation_ || p.resync || bool(p.focused)!=focused_;
		sequence_=p.sequence; generation_=p.generation; stalled_=false;
		if (reset) {
			received_.clear();
			focus(p.focused);
			continue;
		}
		if (!remote_->keyboard()) continue;
		for (uint32_t i=0;i<in.count;++i) {
			const auto &t=in.events[i]; SDL_Event e{}; e.type=t.type;
			switch(t.type) {
			case SDL_KEYDOWN: case SDL_KEYUP:
				if (unsigned(t.x)>=keys_.size()) continue;
				e.key.keysym.scancode=SDL_Scancode(t.x); e.key.keysym.sym=t.y;
				e.key.keysym.mod=t.a; e.key.repeat=!!t.b; e.key.state=t.type==SDL_KEYDOWN;
				keys_[t.x]=e.key.state; mods_=SDL_Keymod(t.a); break;
			case SDL_TEXTINPUT:
				std::memcpy(e.text.text,t.text,sizeof(e.text.text)); e.text.text[sizeof(e.text.text)-1]=0; break;
			case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
				if (t.a<1 || t.a>5) continue;
				e.button.button=t.a; e.button.clicks=t.b; e.button.x=t.x; e.button.y=t.y;
				e.button.state=t.type==SDL_MOUSEBUTTONDOWN;
				if (e.button.state) mouse_|=SDL_BUTTON(t.a); else mouse_&=~SDL_BUTTON(t.a);
				break;
			case SDL_MOUSEMOTION: e.motion.x=t.x; e.motion.y=t.y; e.motion.xrel=t.a; e.motion.yrel=t.b; break;
			case SDL_MOUSEWHEEL: e.wheel.x=t.x; e.wheel.y=t.y; break;
			default: continue;
			}
			received_.push_back(e);
		}
		// Reconcile missed releases only. Never synthesize a press from
		// a held snapshot on a fresh connection or focus change.
		for (int sc=0;sc<SDL_NUM_SCANCODES;++sc) if (keys_[sc] && !in.keys[sc]) {
			SDL_Event e{}; e.type=SDL_KEYUP; e.key.keysym.scancode=SDL_Scancode(sc);
			e.key.keysym.sym=SDL_GetKeyFromScancode(SDL_Scancode(sc)); keys_[sc]=0; received_.push_back(e);
		}
		for (int b=1;b<=5;++b) if ((mouse_ & SDL_BUTTON(b)) && !(in.mouse & SDL_BUTTON(b))) {
			SDL_Event e{}; e.type=SDL_MOUSEBUTTONUP; e.button.button=b; mouse_&=~SDL_BUTTON(b);
			received_.push_back(e);
		}
	}
}
bool Client::poll(SDL_Event &ev) {
	if (!pumping_) {
		while (SDL_PollEvent(&ev)) if (ev.type==SDL_QUIT) return true;
		received_.clear(); next_=0; read(); pumping_=true;
	}
	if (next_<received_.size()) { ev=received_[next_++]; return true; }
	pumping_=false;
	return false;
}
void Client::present(int frame,Stage stage,unsigned command,int player_id) {
	auto &s=*map_.get();
	if (diagnostic()) {
		// A private output stream keeps the observation coherent even
		// when network and render logs are being written concurrently.
		applied_<<sequence_<<','<<generation_<<','<<frame<<','<<player_id<<','
		        <<player().ready()<<','<<player().waiting()<<','<<remote_->keyboard()<<','
		        <<(focused_ && !stalled_)<<','<<unsigned(stage)<<','<<command<<'\n';
	}
	s.logic.store(frame,memory_order_relaxed);
	s.player.store(player_id,memory_order_relaxed);
	s.command.store(command,memory_order_relaxed);
	s.status.store(stage,memory_order_release);
	const auto written=s.display.load(memory_order_relaxed);
	if (s.consumed.load(memory_order_acquire)!=written) return;
	glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,s.rgba.data());
	s.frames.fetch_add(1,memory_order_relaxed);
	s.display.store(written+1,memory_order_release);
}
}  // namespace couch
