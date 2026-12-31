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
	float music[kBlock * 2]{}, audience[kBlock]{};
	float announcer[kBlock]{}, activation[kBlock]{};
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
        const char *room=std::getenv("OPENBG_LATE_ROOM");
        replay_room_tail_=room && std::strcmp(room,"1")==0;
		state_=std::move(state);
		open_program(channels);
		const char *cues=std::getenv("OPENBG_CUE_FX");
		if (program_ && cues && std::strcmp(cues,"1")==0) {
			if (const auto *cue=openbg_cue_v1(api_)) {
				const uint32_t roles=cue->configure_cues(effect_,uint32_t(channels));
				if (roles && !(roles & ~(OPENBG_CUE_ANNOUNCER | OPENBG_CUE_ACTIVATION))) {
					cue_api_=cue;
					cue_routes_=roles;
					fprintf(stderr,"[audio] independent cue routes %u\n",roles);
				}
			}
		}
		const char *contact_enable=std::getenv("OPENBG_HIT_HDR");
		listening_=openbg_listening_v1(api_);
		voice_api_=openbg_voice_v1(api_);
		if (cue_api_) tuner_=openbg_tuner_v1(api_);
		const uint32_t live=tuner_ ? tuner_->live_mask(effect_) : 0;
		if (!live) tuner_=nullptr;
		const uint32_t mode=listening_ ? listening_->options(effect_) : 0;
		const bool competitive=mode & OPENBG_LISTENING_COMPETITIVE;
		// A live profile can turn on the module's contact response after an
		// offline profile started the game. Feed the same witnessed events.
		impact_=listening_ && ((mode & OPENBG_LISTENING_IMPACT) || (live & OPENBG_TUNER_BIT(11)));
		reflex_=(live & OPENBG_TUNER_BIT(7)) || (!competitive && ((mode & OPENBG_LISTENING_HDR) ||
			(contact_enable && std::strcmp(contact_enable,"1")==0)));
		if (reflex_ || impact_) contact_=openbg_contact_v1(api_);
		if (!bass && wide && (mode & OPENBG_LISTENING_BASS)) redirect_=wide->redirect71!=nullptr;
		if (std::getenv("OPENBG_AUDIO_LOG") && listening_)
			fprintf(stderr,"[audio] listening routes %u, speaker bass %s\n",mode,redirect_?"redirected":"full range");
		const char *comfort_enable=std::getenv("OPENBG_HIT_COMFORT");
		if (contact_ && comfort_enable && std::strcmp(comfort_enable,"1")==0) comfort_=openbg_comfort_v1(api_);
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
	if (state_->debug && program_)
		fprintf(stderr,"[audio] program music %llu audience %llu errors %llu scaled %llu\n",
				(unsigned long long)music_blocks_, (unsigned long long)audience_blocks_,
				(unsigned long long)program_errors_, (unsigned long long)program_scaled_);
	if (state_->debug && cue_api_)
		fprintf(stderr,"[audio] cue blocks %llu fallback %llu\n",
		        (unsigned long long)cue_blocks_,(unsigned long long)cue_failures_);
	api_->destroy(effect_);
}

Extension::Cue Extension::cue(de::ObjectRef ref,const de::Sound &s,bool loop) noexcept {
	if (!cue_api_ || !ref || loop || s.channels!=1 || s.rate<=0 || s.samples.empty() ||
	    s.samples.size()>UINT32_MAX/sizeof(int16_t) || ref.file->master().name!="Session") return {};
	try {
		auto [it,fresh]=state_->checksums.try_emplace(&s);
		if (fresh) it->second=uint32_t(crc32(0,reinterpret_cast<const Bytef *>(s.samples.data()),uInt(s.samples.size()*sizeof(int16_t))));
		const OpenBGCueSourceV1 source{ref.file->master().name.c_str(),ref.info().name.c_str(),s.samples.data(),
		    ref.index,uint32_t(s.rate),uint32_t(s.samples.size()),1,it->second,0};
		const int16_t *pcm=nullptr;
		const uint32_t role=cue_api_->prepare_cue(effect_,&source,&pcm);
		if (pcm && (role==OPENBG_CUE_ANNOUNCER || role==OPENBG_CUE_ACTIVATION) && (cue_routes_&role)) {
			if (state_->debug) fprintf(stderr,"[audio] cue %s #%u role %u\n",source.sound_name,source.index,role);
			return {role,pcm};
		}
	} catch (...) {}
	return {};
}

void Extension::begin_cues(int frames) noexcept {
	if (!cue_api_) return;
	std::fill_n(state_->announcer,frames,0.f);
	std::fill_n(state_->activation,frames,0.f);
}

void Extension::add_cue(uint32_t role,int frame,float sample) noexcept {
	(role==OPENBG_CUE_ANNOUNCER ? state_->announcer : state_->activation)[frame]+=sample;
}

void Extension::apply_mix_level(float *mono,int frames,LiveMix::Field field) noexcept {
	const float target=live_mix_.gain(field);
	float &level=group_levels_[field];
	if (target==1.f && level==1.f) return;
	for (int i=0;i<frames;++i) {
		level+=std::clamp(target-level,-1.f/512.f,1.f/512.f);
		mono[i]*=level;
	}
}

void Extension::finish_cues(float *mix,int frames,bool reset) noexcept {
	if (!cue_api_) return;
	const int channels=surround_ ? 8 : 2;
	apply_mix_level(state_->announcer,frames,LiveMix::Announcer);
	apply_mix_level(state_->activation,frames,LiveMix::Rush);
	const float *announcer=state_->announcer,*activation=state_->activation;
	std::fill_n(wet_,frames*channels,0.f);
	bool ok=cue_api_->process_cues(effect_,announcer,activation,uint32_t(frames),reset ? OPENBG_CUE_RESET : 0,wet_)==1;
	for (int j=0;ok && j<frames*channels;++j)
		ok=std::isfinite(wet_[j]) && (channels!=8 || j%8!=OPENBG_LFE || wet_[j]==0.f);
	if (!ok) ++cue_failures_;
	if (std::any_of(announcer,announcer+frames,[](float x){return x!=0.f;}) ||
	    std::any_of(activation,activation+frames,[](float x){return x!=0.f;})) ++cue_blocks_;
	for (int i=0;i<frames;++i) {
		float *p=wet_+i*channels,*s=mix+i*channels;
		if (!ok) {
			std::fill_n(p,channels,0.f);
			const float a=announcer[i]+activation[i];
			if (channels==8) p[2]=a;
			else p[0]=p[1]=a*.7071067811865475f;
		}
		float scale=1.f;
		for (int c=0;c<channels;++c) {
			if (!p[c]) continue;
			const float room=std::max(0.f,.9999f-(p[c]>0 ? s[c] : -s[c]));
			if (std::abs(p[c])>room) scale=std::min(scale,room/std::abs(p[c]));
		}
		for (int c=0;c<channels;++c) if (p[c]!=0.f) s[c]+=scale*p[c];
	}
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

void Extension::voice(const OpenBGAudioPlan &plan,int count,float l,float r) noexcept {
	if (effect_ && count>0 && !replay_drain_) (surround_ ? surround_->voice71 : api_->voice)(effect_,&plan,mono,uint32_t(count),l,r);
}

void Extension::drain_replay_return(int rate) noexcept {
    // Early paths are under 80 ms. The optional room tail can decay for about 1.1 s.
    replay_drain_=replay_room_tail_ ? rate*13/10 : rate/10;
}
void Extension::render(float *stereo,int frames) noexcept {
	if (!effect_) return;
	const int channels=surround_ ? 8 : 2;
	std::fill_n(wet_,frames*channels,0.0f);
	(surround_ ? surround_->render71 : api_->render)(effect_,wet_,uint32_t(frames));
	const float target=amount_*live_mix_.gain(LiveMix::Room);
	for (int i=0;i<frames;++i) {
		// Short gain ramp prevents a click when toggling. Never alter the direct signal.
		level_+=std::clamp(target-level_,-1.0f/512.0f,1.0f/512.0f);
		// Linked output soft knee on the *return only*. Leave headroom
		// for each channel's existing direct sample, including full scale.
		float add[8]={}, scale=1;
		for (int c=0;c<channels;++c) {
			int j=channels*i+c;
			float x=i<replay_drain_ ? 0.f : wet_[j];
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
	replay_drain_=std::max(0,replay_drain_-frames);
	if(redirect_) surround_->redirect71(effect_,stereo,uint32_t(frames));
	++blocks_;
}

void Extension::open_program(int channels) noexcept {
	const auto *ext = openbg_program_v1(api_);
	if (!ext) return;
	try {
#ifdef _WIN32
		const auto *settings = _wgetenv(L"OPENBG_AUDIO_CONFIG");
		const auto *library = _wgetenv(L"OPENBG_AUDIO_PLUGIN");
#else
		const auto *settings = std::getenv("OPENBG_AUDIO_CONFIG");
		const auto *library = std::getenv("OPENBG_AUDIO_PLUGIN");
#endif
		if (!library) return;
		std::filesystem::path config(library);
		if (settings && *settings) config = settings;
		else config.replace_extension(".ini");
		if (!config.is_absolute()) {
			fprintf(stderr,"[audio] relative program settings path, keeping original program\n");
			return;
		}
		const auto name = config.u8string();
		OpenBGProgramInfoV1 info{};
		info.size = sizeof(info);
		const bool ok = ext->configure(effect_, uint32_t(channels), reinterpret_cast<const char *>(name.c_str()), &info) == 1;
		info.requested[sizeof info.requested - 1] = info.effective[sizeof info.effective - 1] = info.reason[sizeof info.reason - 1] = 0;
		if (!ok || info.size != sizeof(info) || info.reserved || (info.routes & ~(OPENBG_PROGRAM_MUSIC | OPENBG_PROGRAM_AUDIENCE)) ||
			(channels != 8 && (info.routes & OPENBG_PROGRAM_MUSIC))) {
			fprintf(stderr,"[audio] original program retained (%s)\n", info.reason[0] ? info.reason : "invalid route");
			return;
		}
		status_ = info;
		program_ = ext;
		routes_ = info.routes;
		if (audience_enabled()) audience = state_->audience;
		fprintf(stderr,"[audio] program requested %s, effective %s, music delay %u frames%s%s\n",
				info.requested, info.effective, info.music_delay_frames, info.reason[0] ? ", " : "", info.reason);
	} catch (...) {
		fprintf(stderr,"[audio] settings unavailable, original program retained\n");
	}
}

float *Extension::start_program(int frames, bool has_music) noexcept {
	if (audience) std::fill_n(audience,frames,0.f);
	if (!(routes_ & OPENBG_PROGRAM_MUSIC) || !has_music) return nullptr;
	std::fill_n(state_->music,frames*2,0.f);
	return state_->music;
}

void Extension::finish_program(float *mix, int frames, const float *music, bool reset) noexcept {
	if (!program_ || (!music && !audience)) return;
	if (audience) apply_mix_level(audience,frames,LiveMix::Crowd);
	const int channels = surround_ ? 8 : 2;
	const uint32_t flags = reset && music ? OPENBG_PROGRAM_RESET_MUSIC : 0u;
	// The previous positional return was already consumed. Reuse its scratch.
	std::fill_n(wet_,frames*channels,0.f);
	bool ok = program_->process(effect_,music,audience,uint32_t(frames),flags,wet_) == 1;
	for (int j=0; ok && j<frames*channels; ++j)
		ok = std::isfinite(wet_[j]) && (channels!=8 || j%8!=OPENBG_LFE || wet_[j]==0.f);
	if (music) ++music_blocks_;
	if (audience && std::any_of(audience,audience+frames,[](float x){return x!=0.f;})) ++audience_blocks_;
	if (!ok) ++program_errors_;
	for (int i=0; i<frames; ++i) {
		float *p = wet_ + i*channels;
		float *s = mix + i*channels;
		if (!ok) {
			std::fill_n(p,channels,0.f);
			const float a = audience ? audience[i]*0.7071067811865475f : 0.f;
			p[0] = (music ? music[2*i] : 0.f) + a;
			p[1] = (music ? music[2*i+1] : 0.f) + a;
		}
		// Preserve all action and UI levels. Apply one linked scale to the
		// additional program only if needed to fit a channel's remaining room.
		float scale = 1.f;
		for (int c=0; c<channels; ++c) {
			if (p[c]==0.f) continue;
			const float room = std::max(0.f,.9999f-(p[c]>0 ? s[c] : -s[c]));
			if (std::abs(p[c])>room) scale = std::min(scale,room/std::abs(p[c]));
		}
		if (scale<1.f) ++program_scaled_;
		for (int c=0; c<channels; ++c) if (p[c]!=0.f) s[c] += scale*p[c];
	}
}
}  // namespace audio
