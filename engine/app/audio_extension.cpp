#include "audio_extension.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <vector>
#include <zlib.h>

#include "de/mesh.h"
#include "game/runtime.h"
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace audio {
namespace {
struct Shape {
	de::ObjectRef object;
	de::Transform pose;
	bool operator==(const Shape &s) const {
		return object.file==s.object.file && object.index==s.object.index && pose.r==s.pose.r && pose.t==s.pose.t;
	}
};
using Point = std::array<float,3>;
Point point(const float *p) { return {p[0],p[1],p[2]}; }
}  // namespace

// This cache belongs entirely to the game thread. Its views expire at
// the end of a single preparation call. Mixer threads never see a World.
struct Extension::State {
#ifdef _WIN32
	HMODULE library = nullptr;
	~State() { if (library) FreeLibrary(library); }
#else
	void *library = nullptr;
	~State() { if (library) dlclose(library); }
#endif
	std::map<const de::Sound *,uint32_t> checksums;
	std::vector<Shape> shapes;
	std::map<std::pair<uint64_t,uint32_t>,std::vector<Point>> local;
	std::vector<float> vertices;
	uint64_t revision=0, planned=0, submitted=0, refreshes=0;
	bool debug = std::getenv("OPENBG_AUDIO_LOG") != nullptr;
	game::World *world=nullptr;

	uint32_t collision_mesh(const float **xyz, uint64_t *v) {
		std::vector<Shape> next;
		size_t count = 0;
		for (auto *o : world->affectors()) {
			if (!game::in_scene(*o) || !(o->groups & 0x200000) || o->shape!=game::GameObject::Shape::Mesh || !o->mesh) continue;
			next.push_back({o->mesh,o->world()});
		}
		if (next!=shapes) {
			std::vector<float> updated;
			for (const auto &shape : next) {
				const auto &ref = shape.object;
				auto key = std::make_pair(ref.file->serial(),ref.index);
				auto it = local.find(key);
				if (it==local.end()) {
					auto mesh = de::read_mesh(*ref.file,ref.info());
					if (mesh.faces.size()>65536) return 0;
					std::vector<Point> points;
					points.reserve(mesh.faces.size()*3);
					for (auto &f : mesh.faces) for (auto j : f.v) points.push_back(mesh.vertices.at(j));
					it = local.emplace(key,std::move(points)).first;
				}
				count += it->second.size()/3;
				if (count>65536) return 0;
				for (auto &p : it->second) {
					for (float x : shape.pose.apply(p)) {
						if (!std::isfinite(x)) return 0;
						updated.push_back(x);
					}
				}
			}
			shapes.swap(next);
			vertices.swap(updated);
			++revision;
			++refreshes;
		}
		*xyz=vertices.data();
		*v=revision;
		return uint32_t(vertices.size()/9);
	}
	static uint32_t triangles(void *context,const float **xyz,uint64_t *v) noexcept {
		if (!context || !xyz || !v) return 0;
		*xyz=nullptr; *v=0;
		auto *s=static_cast<State *>(context);
		if (!s->world) return 0;
		try { return s->collision_mesh(xyz,v); }
		catch (...) { return 0; }
	}
	static int32_t segment(void *context,const float *a,const float *b,float *hit) noexcept {
		if (!context || !a || !b) return -1;
		auto *world=static_cast<State *>(context)->world;
		if (!world) return -1;
		for (int i=0;i<3;++i) if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return -1;
		try {
			if (!hit) return world->segment_blocked(point(a),point(b)) ? 1 : 0;
			if (!world->segment_hit) return -1;
			auto q=world->segment_hit(point(a),point(b));
			if (!q) return 0;
			std::copy(q->begin(),q->end(),hit);
			return 1;
		} catch (...) { return -1; }
	}
};

Extension::Extension() = default;
void Extension::open(int rate,int channels) noexcept {
	const char *path = std::getenv("OPENBG_AUDIO_PLUGIN");
	if (!path || !*path || state_) return;
	try {
		auto state = std::make_unique<State>();
#ifdef _WIN32
		std::filesystem::path file(_wgetenv(L"OPENBG_AUDIO_PLUGIN"));
#else
		std::filesystem::path file(path);
#endif
		if (!file.is_absolute() || !std::filesystem::is_regular_file(file)) throw std::runtime_error("expected an absolute library path");
#ifdef _WIN32
		state->library=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (!state->library) throw std::runtime_error("could not load extension");
		auto symbol = GetProcAddress(state->library,OPENBG_AUDIO_ENTRY_V1);
		OpenBGAudioQueryV1 query = nullptr;
		static_assert(sizeof(query)==sizeof(symbol));
		std::memcpy(&query,&symbol,sizeof(query));
#else
		state->library=dlopen(file.c_str(),RTLD_NOW|RTLD_LOCAL);
		if (!state->library) throw std::runtime_error("could not load extension");
		auto query=reinterpret_cast<OpenBGAudioQueryV1>(dlsym(state->library,OPENBG_AUDIO_ENTRY_V1));
#endif
		auto *api=query ? query(OPENBG_AUDIO_ABI_V1) : nullptr;
		if (!api || api->size<sizeof(OpenBGAudioV1) || api->abi!=OPENBG_AUDIO_ABI_V1 ||
		    !api->create || !api->destroy || !api->prepare || !api->voice || !api->render)
			throw std::runtime_error("incompatible audio extension ABI");
		const auto* wide=channels==8 ? openbg_surround_v1(api) : nullptr;
		if(channels==8 && !wide) throw std::runtime_error("7.1 return unavailable, using native 7.1 direct sound");
		void *effect=api->create(uint32_t(rate),kBlock);
		if (!effect) throw std::runtime_error("extension declined the mixer format");
		api_=api;
		surround_=wide;
		const char *bass=std::getenv("OPENBG_AUDIO_BASS");
		redirect_=wide && wide->redirect71 && bass && std::strcmp(bass,"redirect")==0;
		if(wide) fprintf(stderr,"[audio] return 7.1, positional bass %s\n",redirect_?"redirected":"full range");
		effect_=effect;
		state_=std::move(state);
		if (const char *v=std::getenv("OPENBG_AUDIO_WET")) {
			char *tail=nullptr;
			const float value=std::strtof(v,&tail);
			if (tail!=v && !*tail && std::isfinite(value)) level_=amount_=std::clamp(value,0.0f,1.0f);
		}
		fprintf(stderr,"[audio] %s ABI 1, %d Hz, %.0f%% send\n",api->name ? api->name : "Extension", rate,100.0*amount_);
	} catch (const std::exception &e) {
		fprintf(stderr,"[audio] %s. Using original mix.\n",e.what());
	} catch (...) { fprintf(stderr,"[audio] extension initialization failed. Using original mix.\n"); }
}
Extension::~Extension() {
	// Mixer closes its device before members are destroyed.
	if (!effect_) return;
	if (state_->debug) {
		fprintf(stderr,"[audio] submitted %llu planned %llu revisions %llu blocks %llu nonzero %llu peak %.8f invalid %llu\n",
		        (unsigned long long)state_->submitted,(unsigned long long)state_->planned,
		        (unsigned long long)state_->refreshes,(unsigned long long)blocks_,
		        (unsigned long long)nonzero_,double(peak_),(unsigned long long)bad_);
	}
	api_->destroy(effect_);
}

bool Extension::prepare(game::World &world,const de::Transform &ear,de::ObjectRef ref,const char *request,const de::Sound &s,
                        const Point &source,uint64_t step,float l,float r,OpenBGAudioPlan &plan) noexcept {
	if (!effect_ || !ref || s.channels!=1 || s.samples.empty() || s.samples.size()>UINT32_MAX/2 || (!l && !r)) return false;
	try {
		auto [it,fresh]=state_->checksums.try_emplace(&s);
		if (fresh) it->second=uint32_t(crc32(0,reinterpret_cast<const Bytef *>(s.samples.data()),uInt(s.samples.size()*2)));
		OpenBGAudioEvent e{};
		e.size=sizeof(e); e.tick=world.frame(); e.index=ref.index; e.crc32_s16=it->second;
		e.source_rate=uint32_t(s.rate); e.sample_count=uint32_t(s.samples.size()); e.step=step;
		e.package_name=ref.file->master().name.c_str(); e.sound_name=ref.info().name.c_str(); e.request_name=request;
		std::copy(source.begin(),source.end(),e.source);
		std::copy(ear.t.begin(),ear.t.end(),e.listener);
		std::copy(ear.r.begin(),ear.r.end(),e.axes);
		e.left=l; e.right=r;
		e.context=state_.get(); e.triangles=&State::triangles; e.segment=&State::segment;
		++state_->submitted;
		state_->world=&world;
		bool ok=(surround_ ? surround_->prepare71 : api_->prepare)(effect_,&e,&plan)==1;
		state_->world=nullptr;
		if (ok) ++state_->planned;
		return ok;
	} catch (...) {
		state_->world=nullptr;
		return false;
	}
}

void Extension::toggle() {
	if (!effect_) return;
	bool next=!enabled_.load(std::memory_order_relaxed);
	enabled_.store(next,std::memory_order_relaxed);
	fprintf(stderr,"[audio] positional effects %s\n",next ? "on" : "bypassed");
}

void Extension::voice(const OpenBGAudioPlan &plan,int count,float l,float r) noexcept {
	if (effect_ && count>0) (surround_ ? surround_->voice71 : api_->voice)(effect_,&plan,mono,uint32_t(count),l,r);
}

void Extension::render(float *stereo,int frames) noexcept {
	if (!effect_) return;
	const int channels=surround_ ? 8 : 2;
	std::fill_n(wet_,frames*channels,0.0f);
	(surround_ ? surround_->render71 : api_->render)(effect_,wet_,uint32_t(frames));
	const float target=enabled_.load(std::memory_order_relaxed) ? amount_ : 0.0f;
	for (int i=0;i<frames;++i) {
		// Short gain ramp prevents a click when toggling. Never alter the direct signal.
		level_+=std::clamp(target-level_,-1.0f/512.0f,1.0f/512.0f);
		// Linked output soft knee on the *return only*. Leave headroom
		// for each channel's existing direct sample, including full scale.
		float add[8]={}, scale=1;
		for (int c=0;c<channels;++c) {
			int j=channels*i+c;
			float x=wet_[j];
			if (!std::isfinite(x)) { ++bad_; continue; }
			if (x!=0) { ++nonzero_; peak_=std::max(peak_,std::abs(x)); }
			add[c]=level_*std::clamp(x,-1.0f,1.0f);
			if (!add[c]) continue;
			const float room=std::max(0.0f,0.9999f-(add[c]>0 ? stereo[j] : -stereo[j]));
			float a=std::abs(add[c]), knee=0.70f*room;
			if (a>knee) {
				float tail=room-knee, extra=a-knee;
				scale=std::min(scale,(knee+tail*(extra/(tail+extra)))/a);
			}
		}
		for (int c=0;c<channels;++c) if (add[c]!=0) stereo[channels*i+c]+=scale*add[c];
	}
	if(redirect_) surround_->redirect71(effect_,stereo,uint32_t(frames));
	++blocks_;
}
}  // namespace audio
