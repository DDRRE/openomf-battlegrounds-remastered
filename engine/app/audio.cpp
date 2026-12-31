#include "audio.h"
#ifdef OPENBG_AUDIO_EXTENSIONS
#include "openbg_audience.h"
#endif
#include "openbg_audio_v1.h"
#include "openbg_surround_v1.h"
#include <cstring>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

#include "game/music.h"
#include "game/session.h"

namespace audio {
namespace {
int requested_channels() {
	const char *layout=std::getenv("OPENBG_AUDIO_CHANNELS");
	return layout && std::strcmp(layout,"8")==0 ? 8 : 2;
}
bool audio_marks_requested() {
	const char *setting=std::getenv("OPENBG_AUDIO_MARKS");
	return setting && std::strcmp(setting,"1")==0;
}
// Optional shared margin for conversion to a different device rate.
// Preserve the stereo path, including fallback, and never boost.
float output_gain(int channels) {
	if (channels!=8) return 1.f;
	const char *value=std::getenv("OPENBG_AUDIO_MARGIN_DB");
	if (!value || !*value) return 1.f;
	char *end=nullptr;
	const float db=std::strtof(value,&end);
	if (*end || !std::isfinite(db) || db<0.f || db>12.f) return 1.f;
	if (std::getenv("OPENBG_AUDIO_LOG")) fprintf(stderr,"[audio] 7.1 output margin %.2f dB\n",db);
	return std::pow(10.f,-db/20.f);
}
// Keep the stereo program intact on FL/FR. Use one smooth knee across all
// spatial channels so a loud contact cannot flatten a peak at the ceiling.
void join71(float *spatial,const float *program,int frames) {
	for(int i=0;i<frames;++i) {
		float *s=spatial+8*i;
		const float *p=program+2*i;
		float demand=0.f;
		for(int c=0;c<8;++c) {
			if(s[c]==0) continue;
			const float base=c<2?p[c]:0.f;
			const float room=.9999f-(s[c]>0 ? base : -base);
			if (room<=0.f) { demand=std::numeric_limits<float>::infinity(); break; }
			demand=std::max(demand,std::abs(s[c])/room);
		}
		constexpr float knee=.90f;
		const float beyond=demand-knee;
		const float scale=demand<=knee ? 1.f : (1.f-(1.f-knee)*(1.f-knee)/(1.f-knee+beyond))/demand;
		for(int c=0;c<8;++c) s[c]=(c<2?p[c]:0.f)+scale*s[c];
	}
}
}  // namespace

#ifdef OPENBG_AUDIO_EXTENSIONS
void Mixer::open_effect() {
	effect_.open(rate_,channels_);
	if (effect_.active()) bypass_=std::make_unique<BypassMix<block_>>(std::min(effect_.music_delay(),unsigned(rate_)*2));
	if (effect_.contact_active()) contacts_=std::make_unique<ContactMix>(rate_);
	const char *refresh=std::getenv("OPENBG_REFRESH_REFLECTIONS");
	refresh_reflections_=effect_.active() && refresh && std::strcmp(refresh,"1")==0;
}
#endif

bool Mixer::open(bool output) {
#ifdef OPENBG_HOST_ONLY
	(void)output;
	return false;
#else
	output_=output;
	marks_=output && audio_marks_requested();
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
	SDL_AudioSpec want{}, have{};
	want.freq = 44100;
	want.format = AUDIO_F32SYS;
	want.channels = Uint8(requested_channels());
	want.samples = 1024;
	want.callback = &Mixer::callback;
	want.userdata = this;
	dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, want.channels==8 ? SDL_AUDIO_ALLOW_CHANNELS_CHANGE : 0);
	if(want.channels==8 && (!dev_ || have.channels!=8)) {
		if(dev_) SDL_CloseAudioDevice(dev_);
		want.channels=2;
		dev_=SDL_OpenAudioDevice(nullptr,0,&want,&have,0);
		fprintf(stderr,"[audio] requested 7.1 unavailable, retrying stereo\n");
	}
	if (!dev_) return false;
	rate_ = have.freq;
	channels_=have.channels;
	output_gain_=output_gain(channels_);
	if(channels_==8) program_=std::make_unique<float[]>(block_*2);
	if(std::getenv("OPENBG_AUDIO_LOG")) fprintf(stderr,"[audio] device requested %d obtained %d rate %d\n",requested_channels(),channels_,rate_);
#ifdef OPENBG_AUDIO_EXTENSIONS
	if (output_) open_effect();
#endif
	if (const char *rec = getenv("OPENBG_RECORD_AUDIO")) record_ = fopen(rec, "wb");
	if (!getenv("OPENBG_NO_MUSIC")) {
		music_ = std::make_unique<MusicPlayer>(rate_);
		if (!music_->ok()) music_.reset();
	}
	SDL_PauseAudioDevice(dev_, 0);
	return true;
#endif
}

void Mixer::open_offline(int rate) {
	rate_ = rate;
	offline_ = true;
	marks_=audio_marks_requested();
	channels_=requested_channels();
	output_gain_=output_gain(channels_);
	if(channels_==8) program_=std::make_unique<float[]>(block_*2);
	if(std::getenv("OPENBG_AUDIO_LOG")) fprintf(stderr,"[audio] offline requested %d obtained %d rate %d\n",requested_channels(),channels_,rate_);
#ifdef OPENBG_AUDIO_EXTENSIONS
	open_effect();
#endif
	if (const char *rec = getenv("OPENBG_RECORD_AUDIO")) record_ = fopen(rec, "wb");
	if (!getenv("OPENBG_NO_MUSIC")) {
		music_ = std::make_unique<MusicPlayer>(rate_);
		if (!music_->ok()) music_.reset();
	}
}

void Mixer::pump(int frames) {
	std::vector<float> buf(size_t(frames) * channels_);
	mix(buf.data(), frames);
}

Mixer::~Mixer() {
#ifndef OPENBG_HOST_ONLY
	if (dev_) SDL_CloseAudioDevice(dev_);  // before the music player goes
#endif
	if (record_) fclose(record_);
#ifdef OPENBG_AUDIO_EXTENSIONS
	if (refresh_reflections_ && std::getenv("OPENBG_AUDIO_LOG"))
		fprintf(stderr,"[audio-space] refreshes %llu max_prepare_us %llu\n",
			static_cast<unsigned long long>(reflection_refreshes_),static_cast<unsigned long long>(reflection_refresh_max_us_));
	if (contacts_ && std::getenv("OPENBG_AUDIO_LOG")) {
		fprintf(stderr,"[audio-contact] landed %llu received %llu bed_frames %llu comfort_frames %llu\n",
			static_cast<unsigned long long>(contacts_->landed),
			static_cast<unsigned long long>(contacts_->received),
			static_cast<unsigned long long>(contacts_->applied),
			static_cast<unsigned long long>(contacts_->shaped));
	}
#endif
}

#ifndef OPENBG_HOST_ONLY
void Mixer::callback(void *self, Uint8 *stream, int len) {
	auto *m=static_cast<Mixer *>(self);
	const int stride=int(sizeof(float))*m->channels_;
	if(len<=0) return;
	if(len%stride) { std::fill_n(stream,len,Uint8(0)); return; }
	m->mix(reinterpret_cast<float *>(stream),len/stride);
	// The second TV seat advances normal voice selection and timing. Drop
	// only this device's output to avoid duplicate impacts and music.
	if (!m->output_) std::fill_n(stream,len,Uint8{0});
}
#endif

void Mixer::mix_voice(Voice &v, float *out, int frames,float *spatial) {
	if (!v.playing || !v.sound) return;
	const auto &s = *v.sound;
	const size_t n = s.samples.size() / size_t(std::max(1, s.channels));
	const uint64_t end = uint64_t(n) << kFracBits;
	if (!out || v.silent || (v.replay_discard && !v.replay_fade)) {
		v.pos += v.step * uint64_t(frames);
		if (v.loop && end) v.pos %= end;
	} else {
#ifdef OPENBG_AUDIO_EXTENSIONS
		const float direct = v.landed_impact || v.other_impact ? std::hypot(v.left,v.right) : 0.f;
		const float emphasis = direct>0.f ? std::max(direct,v.contact_floor)/direct : 1.f;
		const bool grouped=v.audience || v.cue.role;
		const float dry_left=grouped ? v.dry_left : v.left, dry_right=grouped ? v.dry_right : v.right;
		const bool dry_positional=spatial && (grouped ? v.dry_positional71 : v.positional71) && s.channels==1 && !v.on_camera;
		float *dry_program=bypass_ ? bypass_->stereo(channels_) : nullptr;
#endif
		int i=0;
		for (; i < frames && v.pos < end; ++i) {
			size_t k = size_t(v.pos >> kFracBits);
			float frac = float(v.pos & ((uint64_t(1) << kFracBits) - 1)) / 4294967296.0f;
			auto at = [&](size_t f, int ch, [[maybe_unused]] bool conditioned) {
				if (f >= n) {
					if (!v.loop) return 0.0f;
					f %= n;
				}
#ifdef OPENBG_AUDIO_EXTENSIONS
				if (conditioned && v.cue.samples) return float(v.cue.samples[f])/32768.f;
#endif
				return float(s.samples[f * size_t(s.channels) + size_t(ch)]) / 32768.0f;
			};
			// The same 4-point Hermite as the music's conversion (dmusic Synth.c, FINDINGS 154).
			auto hermite = [&](int ch,bool conditioned=true) {
				float y0 = k ? at(k-1,ch,conditioned) : 0.0f, y1 = at(k,ch,conditioned),
				      y2 = at(k+1,ch,conditioned), y3 = at(k+2,ch,conditioned);
				float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
				return ((c3 * frac + c2) * frac + c1) * frac + y1;
			};
			float l = hermite(0);
			float r = s.channels > 1 ? hermite(1) : l;
			float fade=1.f;
            if (v.replay_discard) {
                fade=float(v.replay_fade)/std::max(1,rate_/200);
                if (v.replay_fade) --v.replay_fade;
                l*=fade; r*=fade;
            }
#ifdef OPENBG_AUDIO_EXTENSIONS
			if (dry_program) {
				const float dry_l=v.cue.samples ? hermite(0,false)*fade : l;
				const float dry_r=v.cue.samples ? dry_l : r;
				if (dry_positional) {
					for (int c=0;c<8;++c) bypass_->output[8*i+c]+=dry_l*v.gain71[c];
				} else {
					dry_program[2*i]+=dry_l*dry_left;
					dry_program[2*i+1]+=dry_r*dry_right;
				}
			}
			if (v.response) {
				const float sample=effect_.filter(v.response,v.response_state,l);
				if (std::isfinite(sample)) l=r=sample;
			}
			if (v.send || v.blend_frames) effect_.mono[i]=l;
			if (v.contact && (std::abs(l)+std::abs(r))*(v.left+v.right)>1e-7f) {
				contacts_->heard(v.contact,v.contact_strength,i);
				v.contact=0;
			}
			if (v.landed_impact || v.other_impact) {
				auto &mono = v.landed_impact ? contacts_->impact_mono : contacts_->other_mono;
				auto &pan = v.landed_impact ? contacts_->impact : contacts_->other;
				// Excite the return from the onset, not a sample's long recorded room tone.
				// The direct voice and its reflections continue at their original length.
				const float send = effect_.other_active() ?
				    emphasis*std::clamp((.230f-float(v.pos>>kFracBits)/float(s.rate))/.150f,0.f,1.f) : 1.f;
				mono[i]+=send*l*direct;
				if(spatial && v.positional71) {
					for(int c=0;c<8;++c) pan[8*i+c]+=send*l*v.gain71[c];
				} else {
					pan[channels_*i]+=send*l*v.left;
					pan[channels_*i+1]+=send*r*v.right;
				}
			}
			if (v.comfort_sensitivity>0.f) {
				// Smooth power from the played resampled action. Keep the first
				// 25 ms of every layer outside of the comfort shelf.
				v.impact_low+=(l-v.impact_low)*contacts_->hp;
				v.impact_mid+=(l-v.impact_low-v.impact_mid)*contacts_->lp;
				const uint32_t age=v.impact_age++;
				const float present=std::clamp((float(age)-contacts_->protect)*contacts_->fade,0.f,1.f);
				float energy=0.f;
				if (spatial && v.positional71 && s.channels==1 && !v.on_camera) {
					for (int c=0;c<8;++c) {
						const float g=v.gain71[c];
						contacts_->action[8*i+c]+=l*g*present;
						energy+=g*g;
					}
				} else {
					contacts_->action[channels_*i]+=l*v.left*present;
					contacts_->action[channels_*i+1]+=r*v.right*present;
					energy=v.left*v.left+v.right*v.right;
				}
				contacts_->power[i]+=energy*v.impact_mid*v.impact_mid*v.comfort_sensitivity;
			}
			if (v.contact_bed) {
				if (spatial && v.positional71 && s.channels==1 && !v.on_camera) {
					for (int c=0;c<8;++c) contacts_->bed[8*i+c]+=l*v.gain71[c];
				} else {
					contacts_->bed[channels_*i]+=l*v.left;
					contacts_->bed[channels_*i+1]+=r*v.right;
				}
			}
			if (v.cue.role) {
				effect_.add_cue(v.cue.role,i,l*v.group_gain);
			} else if (v.audience) {
				effect_.audience[i] += l * v.group_gain;
			} else
#endif
			if(spatial && v.positional71 && s.channels==1 && !v.on_camera) {
				for(int c=0;c<8;++c) spatial[8*i+c]+=l*v.gain71[c];
			} else {
				out[i * 2] += l * v.left;
				out[i * 2 + 1] += r * v.right;
			}
			v.pos += v.step;
			if (v.loop && v.pos >= end) v.pos -= end;
		}
#ifdef OPENBG_AUDIO_EXTENSIONS
		if (v.blend_frames && i>0) {
			const unsigned length=std::max(1,rate_/50);
			const unsigned remaining=v.blend_frames;
			const auto fade=[&](int offset) {
				return float(remaining>unsigned(offset) ? remaining-unsigned(offset) : 0)/float(length);
			};
			if (v.prior_send) {
				std::copy_n(effect_.mono,i,effect_.reflection_scratch);
				for (int f=0;f<i;++f) effect_.mono[f]*=fade(f);
				effect_.voice(v.prior_plan,i,v.left,v.right);
				std::copy_n(effect_.reflection_scratch,i,effect_.mono);
			}
			if (v.send) {
				for (int f=0;f<i;++f) effect_.mono[f]*=1.f-fade(f);
				effect_.voice(v.plan,i,v.left,v.right);
			}
			v.blend_frames=remaining>unsigned(i) ? remaining-unsigned(i) : 0;
		} else if (v.send) effect_.voice(v.plan,i,v.left,v.right);
#endif
	}
	if (!v.loop && v.pos >= end) v.playing = false;
}

void Mixer::advance(int frames) {
	for (auto &v : voices_) mix_voice(v, nullptr, frames);
	for (auto &e : elements_) {
		if (e.buffer) mix_voice(e.voice, nullptr, frames);
	}
	voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [](const Voice &v) { return !v.playing; }), voices_.end());
}

void Mixer::mix(float *out, int frames) {
	bool bounded=channels_==8;
#ifdef OPENBG_AUDIO_EXTENSIONS
	static_assert(block_==Extension::kBlock);
	bounded=bounded || effect_.active();
#endif
	if (bounded && frames>block_) {
		while (frames>0) {
			const int block=std::min(frames,block_);
			mix(out,block);
			out+=channels_*block;
			frames-=block;
		}
		return;
	}
	float *program=channels_==8 ? program_.get() : out;
	float *spatial=channels_==8 ? out : nullptr;
	std::fill_n(out,frames*channels_,0.f);
	if(spatial) std::fill_n(program,frames*2,0.f);
#ifdef OPENBG_AUDIO_EXTENSIONS
	effect_.begin_tuning();
	effect_.begin_cues(frames);
	float *score = effect_.start_program(frames, music_ != nullptr);
	const bool reset_score = music_ && music_->mix(score ? score : program, frames);
	if (bypass_) {
		bypass_->begin(frames,channels_);
		if (music_) bypass_->music(score ? score : program,frames,channels_,score!=nullptr,reset_score);
	}
#else
	if (music_) music_->mix(program, frames);
#endif
	std::unique_lock<std::mutex> g(lock_);
#ifdef OPENBG_AUDIO_EXTENSIONS
	if (contacts_) contacts_->start(frames,channels_);
	if (effect_.comfort_active()) contacts_->start_comfort(frames,channels_);
	if (effect_.impact_active()) contacts_->start_impact(frames,channels_);
#endif
	for (auto &v : voices_) mix_voice(v, replay_reverse_ ? nullptr : program, frames, spatial);
	for (auto &e : elements_) {
		if (e.buffer) mix_voice(e.voice, replay_reverse_ ? nullptr : program, frames, spatial);
	}
	voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [](const Voice &v) { return !v.playing; }), voices_.end());
#ifdef OPENBG_AUDIO_EXTENSIONS
	if (effect_.impact_active()) effect_.impact_return(frames,channels_,contacts_->impact_mono.data(),contacts_->impact.data(),out);
	if (effect_.other_active()) effect_.other_return(frames,channels_,contacts_->other_mono.data(),contacts_->other.data(),out);
	effect_.render(out,frames);
#endif
	if(spatial) join71(spatial,program,frames);
#ifdef OPENBG_AUDIO_EXTENSIONS
	// Only callback-owned buffers remain. Do not hold up voice updates during program processing.
	if (score || effect_.audience || effect_.cues_enabled()) {
		const bool reset_cues=reset_cues_;
		reset_cues_=false;
		g.unlock();
		effect_.finish_cues(out,frames,reset_cues);
		effect_.finish_program(out, frames, score, reset_score);
	}
#endif
#ifdef OPENBG_AUDIO_EXTENSIONS
	if (contacts_) {
		effect_.contact_curve(frames,contacts_->trigger.data(),contacts_->gain.data());
		contacts_->apply(out,frames,channels_);
		if (effect_.comfort_active()) {
			effect_.shape_action(frames,channels_,contacts_->power.data(),contacts_->action.data());
			contacts_->apply_comfort(out,frames,channels_);
		}
	}
	if (bypass_) {
		if (spatial) join71(bypass_->output.data(),bypass_->program.data(),frames);
		bypass_->select(out,frames,channels_);
	}
#endif
	for (int i = 0; i < frames * channels_; ++i) out[i] = std::clamp(out[i], -1.0f, 1.0f);
	if (output_gain_!=1.f) for (int i=0; i<frames*channels_; ++i) out[i]*=output_gain_;
	if (record_) fwrite(out, sizeof(float), size_t(frames) * channels_, record_);
	if (marks_) mixed_samples_.fetch_add(uint64_t(frames),std::memory_order_relaxed);
}

void Mixer::note_voice(const game::World &world,const char *kind,de::ObjectRef ref,const Voice &v,const char *emitter) {
	if (!marks_ || !ref) return;
	std::ostringstream row;
	row << kind << " frame=" << world.frame() << " mix_sample=" << mixed_samples_.load(std::memory_order_relaxed)
	    << " package=" << std::quoted(ref.file->master().name) << " index=" << ref.index
	    << " cue=" << std::quoted(ref.info().name) << " loop=" << v.loop << " positional=" << !v.on_camera
	    << " xyz=" << v.at[0] << ',' << v.at[1] << ',' << v.at[2] << " gains=" << v.left << ',' << v.right;
	if (emitter) row << " emitter=" << std::quoted(emitter);
#ifdef OPENBG_AUDIO_EXTENSIONS
	row << " audience=" << v.audience << " cue_route=" << v.cue.role << " reflection=" << v.send
	    << " own_hit=" << v.landed_impact << " other_hit=" << v.other_impact;
#endif
	if (mark_events_.size()==64) mark_events_.pop_front();
	mark_events_.push_back(row.str());
}

unsigned Mixer::mark(const game::World &world) {
	if (!marks_) return 0;
	try {
#ifdef _WIN32
		const auto *configured=_wgetenv(L"OPENBG_PROFILE_DIR");
#else
		const auto *configured=std::getenv("OPENBG_PROFILE_DIR");
#endif
		if (!configured || !*configured) return 0;
		const std::filesystem::path folder(configured);
		if (!folder.is_absolute() || !std::filesystem::is_directory(folder)) return 0;
		std::ofstream file(folder/"audio-marks.log",std::ios::app);
		if (!file) return 0;
		const unsigned mark_id=last_mark_+1;
		std::ostringstream text;
		const auto &ear=mark_listener_;
		const auto *scene=world.session ? world.session->obj : nullptr;
		const auto wall=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		text << "\nmark=" << mark_id << " unix_ms=" << wall << " world_frame=" << world.frame() << " game_ms=" << world.system_ms()
		     << " scene_ms=" << (scene ? world.scene_ms_of(scene) : 0) << " mix_sample=" << mixed_samples_.load(std::memory_order_relaxed)
		     << " rate=" << rate_ << " channels=" << channels_ << " ear=" << ear.t[0] << ',' << ear.t[1] << ',' << ear.t[2];
		if (const auto *session=world.session.get();session && session->master_description)
			text << " session=" << std::quoted(session->master_description->name);
		text << "\n" << "music " << (music_ ? music_->trace_transport() : "off") << "\n";
#ifdef OPENBG_AUDIO_EXTENSIONS
		if (effect_.active()) {
			const auto &levels=effect_.live_mix();
			text << "mix effect=" << (effect_enabled() ? "on" : "bypassed") << " room=" << levels.get(LiveMix::Room) << " crowd=" << levels.get(LiveMix::Crowd)
			     << " announcer=" << levels.get(LiveMix::Announcer) << " rush=" << levels.get(LiveMix::Rush) << '\n';
		}
#endif
		{
			std::lock_guard<std::mutex> guard(lock_);
			unsigned printed=0;
			for (const auto &e : elements_) {
				if (!e.buffer || !e.voice.playing || !e.voice.loop) continue;
				if (++printed>64) { text << "more loops active\n"; break; }
				const auto &v=e.voice;
				text << "loop emitter=" << std::quoted(e.name) << " cue=" << std::quoted(e.playing_noise)
				     << " source_sample=" << (v.pos>>kFracBits) << " xyz=" << e.at[0] << ',' << e.at[1] << ',' << e.at[2]
				     << " gains=" << v.left << ',' << v.right << " stopping=" << e.stopping << "\n";
			}
		}
		for (const auto &event : mark_events_) text << event << "\n";
		file << text.str() << std::flush;
		if (!file) return 0;
		last_mark_=mark_id;
		fprintf(stderr,"[audio-mark] %u world %u recorded in Profile/audio-marks.log\n",mark_id,world.frame());
		return mark_id;
	} catch (...) { return 0; }
}

#ifdef OPENBG_AUDIO_EXTENSIONS
void Mixer::route_sound(Voice &voice,de::ObjectRef ref,const char *name,bool loop,bool positional) {
	voice.cue=effect_.cue(ref,*voice.sound,loop);
	if (voice.cue.role) return;
	if (voice.sound->channels==1 && positional)
		voice.response=effect_.select_voice(ref.file->master().name.c_str(),name,loop);
	if (effect_.audience_enabled())
		voice.audience=audience_sound(ref.file->master().name,ref.index,name,voice.sound->channels);
}
#endif

const de::Sound *Mixer::sound(const de::World &data, const de::ObjectRef &r) {
	auto key = std::make_pair(r.file, r.index);
	auto it = cache_.find(key);
	if (it != cache_.end()) return it->second.get();
	std::unique_ptr<de::Sound> s;
	try {
		s = std::make_unique<de::Sound>(de::read_sound(data, r));
	} catch (const std::exception &e) {
		fprintf(stderr, "sound %s: %s\n", r.info().name.c_str(), e.what());
	}
	return (cache_[key] = std::move(s)).get();
}

// The speaker element's volume for a sphere speaker (DE_CSpeakerElement::GetNoiseVolume, the
// sphere's DE_CSphereAffector::IsTouching intensity): 1 within the hotspot, falling linearly to 0
// at the falloff, times the global SFX volume and the speaker's, at most 1.
static float noise_volume(float dist, float hotspot, float falloff, float global, float speaker) {
	float intensity = 0;
	if (dist <= falloff) intensity = dist < hotspot || falloff - hotspot <= 1e-5f ? 1.0f : 1.0f - (dist - hotspot) / (falloff - hotspot);
	return std::min(1.0f, global * speaker * intensity);
}

void Mixer::update(Voice &v, const de::Transform &listener, float ms) {
	if (v.on_camera) {
		auto o = listener.rotate({0, 0, -10000});
		v.at = {listener.t[0] + o[0], listener.t[1] + o[1], listener.t[2] + o[2]};
	}
	std::array<float, 3> d{v.at[0] - listener.t[0], v.at[1] - listener.t[1], v.at[2] - listener.t[2]};
	float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	// Far speakers update less often: the falloff over the distance, times the rate
	// (min(1, length / 7000 ms + 0.1)), accumulates per millisecond until it passes 200.
	v.due += v.falloff == 0 ? 10000.0f : v.falloff / (dist + 1) * v.rate * ms;
	if (v.due <= 200) return;
	v.due = 0;
	float vol = noise_volume(dist, v.hotspot, v.falloff, sfx_volume_, v.volume);
	// IDirectSoundBuffer::SetVolume(10000 log10(1 - (1 - volume x speaker volume)^2)) in 1/100 dB;
	// at 0 the call is out of range and the old volume stays.
	float shaped = 1 - vol * v.volume;
	shaped = 1 - shaped * shaped;
	if (shaped <= 0) return;
	set_gains(v, 10000.0f * std::log10(shaped), v.at, listener);
}

void Mixer::set_gains(Voice &v, float buffer_mb, const std::array<float, 3> &at, const de::Transform &listener,
                      const std::array<float, 3> *relative) const {
	if (buffer_mb < -10000) return;  // DSERR_INVALIDPARAM: the buffer keeps its volume
	auto gain = [](float mb) { return std::pow(10.0f, std::max(mb, -10000.0f) / 2000.0f); };
	v.positional71=false;
#ifdef OPENBG_AUDIO_EXTENSIONS
	const auto group=[&] {
		if (!v.audience && !v.cue.role) return;
		v.dry_left=v.left;
		v.dry_right=v.right;
		v.dry_positional71=v.positional71;
		v.positional71=false;
		// Same distance and speaker shaping, no angle dependence or panning quantization.
		v.group_gain = software_3d ? gain(buffer_mb-500) : gain(buffer_mb)*1.4142135623730951f;
		v.left = v.right = v.group_gain * 0.7071067811865475f;
	};
#endif
	if (!software_3d) {
		// No hardware 3D buffers at start-up: the buffers have no 3D control, so every sound is
		// centred at its buffer volume.
		v.left = v.right = gain(buffer_mb) * v.loop_gain;
#ifdef OPENBG_AUDIO_EXTENSIONS
		group();
#endif
		return;
	}
	// The head-relative position DirectSound3D is given: the offset in the listener's frame,
	// x negated (DirectSound is left-handed: +x right, +z ahead); a head-relative buffer's is
	// given as it stands.
	auto local = listener.inverse_rotate({at[0] - listener.t[0], at[1] - listener.t[1], at[2] - listener.t[2]});
	std::array<float, 3> ds = relative ? *relative : std::array<float, 3>{-local[0], local[1], local[2]};
	// dsound.dll's WDM software 3D (no virtualisation, FINDINGS 149): a fixed -500 mB (the distance
	// gain is 1 with min = max = 9999999), then the tangent law between speakers at -90 / +90
	// degrees on x (right) and z (ahead), with a blend toward the far side within 2.5 units;
	// each channel gets 1000 log10 of its power share, truncated.
	const float X = ds[0], Z = ds[2], rh = std::sqrt(X * X + Z * Z);
	float pr = 0.5f;
	if (std::fabs(X) >= 1e-5f || std::fabs(Z) >= 1e-5f) {
		pr = std::fabs(Z) < 1e-5f ? (X > 0 ? 1.0f : 0.0f) : std::fabs(Z) / (std::fabs(Z) + rh - X);
		if (std::fabs(X) < 2.5f && std::fabs(Z) < 2.5f && rh < 2.5f) {
			float w = rh / 5 + 0.5f;
			pr = w * pr + (1 - w) * (1 - pr);
		}
	}
	auto level = [](float p) { return p <= 0 ? -10000.0f : std::trunc(1000.0f * std::log10(p)); };
	v.left = gain(buffer_mb - 500 + level(1 - pr)) * v.loop_gain;
	v.right = gain(buffer_mb - 500 + level(pr)) * v.loop_gain;
	if(channels_==8 && !v.on_camera && v.sound && v.sound->channels==1) {
		openbg_pan71(ds[0],ds[2],std::hypot(v.left,v.right),v.gain71.data());
		v.positional71=true;
	}
#ifdef OPENBG_AUDIO_EXTENSIONS
	group();
#endif
}

// IDirectSoundBuffer::SetFrequency takes whole hertz (the original's __ftol truncates).
static uint32_t hz_for(const de::Sound &s, float frequency) { return uint32_t(std::max(0.0f, float(s.rate) * frequency)); }
static uint64_t step_for(const de::Sound &s, float frequency, int device_rate) {
	return (uint64_t(hz_for(s, frequency)) << 32) / uint64_t(device_rate);
}

// The affector's IsTouching intensity at `p`: DE_CSphereAffector (Core 0x7008a1b0) and
// DE_CConeAffector (0x70080940); no shipped speaker sits on a box or mesh affector.
static float touching(const game::GameObject &a, const std::array<float, 3> &p) {
	const de::Transform t = a.world();
	std::array<float, 3> d{p[0] - t.t[0], p[1] - t.t[1], p[2] - t.t[2]};
	const float dist2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], dist = std::sqrt(dist2);
	if (a.shape == game::GameObject::Shape::Sphere) {
		if (dist2 > a.falloff * a.falloff) return 0;
		if (dist2 < a.hotspot * a.hotspot || a.falloff <= a.hotspot) return 1;
		return 1 - (dist - a.hotspot) / (a.falloff - a.hotspot);
	}
	if (a.shape != game::GameObject::Shape::Cone) return 1;
	// Along its z axis: 1 to the far attenuation's begin, falling to 0 at its end; across, 1
	// within the umbra, falling to 0 at the penumbra (by the angles' cosines).
	const float begin = a.far_begin, end = a.far_end;
	if (dist > end) return 0;
	float out = dist < begin ? 1 : end == begin ? 1 : 1 - (dist - begin) / (end - begin);
	auto l = t.inverse_rotate(d);
	if (!(l[2] < end && l[2] > 0)) return 0;
	const float zn = l[2] / dist;
	const float cp = std::cos(a.penumbra * 0.017453292f), cu = std::cos(a.umbra * 0.017453292f);
	if (!(cp < zn)) return 0;
	if (zn < cu) out *= cp == cu ? 0.0f : (zn - cp) / (cu - cp);
	if (begin < l[2]) out *= end == begin ? 0.0f : (l[2] - end) / (begin - end);
	return out;
}

void Mixer::activate(Element &e, bool on) {
	e.active = on;
	if (!on) {
		e.buffer = false;  // stopped and released
		return;
	}
	// DE_CDirectXSpeakerElement::Activate: the buffer starts at -10000 mB.
	if (e.buffer) {
		e.voice.playing = true;
		e.voice.left = e.voice.right = 0;
#ifdef OPENBG_AUDIO_EXTENSIONS
		e.voice.group_gain = 0.f;
		e.voice.dry_left = e.voice.dry_right = 0.f;
		e.voice.dry_positional71 = false;
#endif
	}
}

bool Mixer::element_playing(const Element &e) const {
	// DE_CDirectXSpeakerElement::IsAudible: a looping noise element counts as playing while the
	// element has its affector.
	if (!e.noise) return false;
	if (loopable_.count(e.noise)) return e.affector != nullptr;
	return e.buffer && e.voice.playing;
}

float Mixer::element_progress(const Element &e) const {
	// The buffer's write cursor over the file's bytes - 44. dsound's software mixer
	// (CGrace::GetBytePosition, CMixSource::GetBytePosition1; FINDINGS 316) puts it (hz x 10) >> 10
	// samples and one more past the sample at the device's write cursor (our mixed position),
	// wrapping round the buffer; a buffer that played to its end stopped with its cursors at 0.
	if (!e.buffer || !e.voice.playing || !e.noise || e.noise->file_bytes <= 44) return 0;
	const uint64_t n = e.noise->samples.size() / size_t(std::max(1, e.noise->channels));
	if (!n) return 0;
	const uint64_t w = ((e.voice.pos >> kFracBits) + ((uint64_t(e.voice.hz) * 10) >> 10) + 1) % n;
	return float(w * uint64_t(e.noise->block_align)) / float(e.noise->file_bytes - 44);
}

void Mixer::element_play(game::World &world, Element &e, const de::Transform &listener) {
	if (!e.noise) return;
	if (e.loop) loopable_.insert(e.noise);  // DE_CDirectXNoiseElement::AssureLoopable
	const bool loopable = loopable_.count(e.noise) != 0;
	// A wave's Play releases the old buffer and duplicates a fresh one (CreateNewAudiopath), at
	// the noise's rate times DE_CSpeaker::Frequency (+0xb4).
	auto &sp = world.music->speaker(e.speaker);
	static const bool muted = getenv("OPENBG_NO_SOUND") != nullptr;
	e.active = false;
	e.buffer = true;
	e.voice = Voice{e.noise};
	if (marks_) e.playing_noise=e.noise_object ? e.noise_object->name : "";
#ifdef OPENBG_AUDIO_EXTENSIONS
	if (e.noise_object && e.noise_object->file)
		route_sound(e.voice,{e.noise_object->file,e.noise_object->index},e.noise_object->name.c_str(),loopable,true);
	if (contacts_ && e.loop && e.noise_object)
		e.voice.contact_bed=contact_ambience(e.name,e.noise_object->name);
#endif
	e.voice.playing = false;
	e.voice.loop = loopable;
#ifndef OPENBG_HOST_ONLY
	// Iceberg's three idle pads share an in-phase, one-second mechanical loop.
	// Correct only its playback level. Keep Start/Stop, progress, the nearby
	// missile warnings and all other arena sounds at their authored settings.
	if (e.loop && loopable && e.name == "TriggerNoiseSpeaker" && e.noise_object &&
		e.noise_object->file && e.noise_object->file->master().name == "Iceberg" &&
		e.noise_object->name == "MissileTriggerLoop") {
		if (const char *s = std::getenv("OPENBG_ICEBERG_PAD_TRIM_DB")) {
			char *end = nullptr;
			const float db = std::strtof(s, &end);
			if (end != s && !*end && std::isfinite(db) && db > 0.f && db <= 24.f)
				e.voice.loop_gain = std::pow(10.f, -db / 20.f);
		}
	}
	// A whole-arena bed can dominate a mix even with the LFE channel empty.
	// Two constant emitter gains, after authored volume. Keep cues and position
	// updates unchanged. Never infer ambience from duration or a sample alone.
	if (e.loop && loopable && e.hotspot == 10000.f && e.falloff == 10000.f &&
		e.noise_object && e.noise_object->file && e.noise_object->file->master().name == "SpaceStation" &&
		e.noise->channels == 1) {
		const char *guard = std::getenv("OPENBG_AMBIENT_GUARD");
		if (guard && std::strcmp(guard, "1") == 0) {
			const auto &n = *e.noise_object;
			if (e.name == "AmbientRing" && n.index == 750 && n.name == "AmbientRingNoise" &&
				e.noise->rate == 11025 && e.noise->samples.size() == 13130)
				e.voice.loop_gain = 0.0316227766f;  // -30 dB, sustained 20 Hz ring
			else if (e.name == "AmbientStructure" && n.index == 752 && n.name == "AmbientStructureNoise" &&
					 e.noise->rate == 22050 && e.noise->samples.size() == 41428)
				e.voice.loop_gain = 0.398107171f;  // -8 dB, sustained 99 Hz structure
		}
	}
#endif
	e.voice.silent = muted;
	e.voice.left = e.voice.right = 0;
	e.voice.step = step_for(*e.noise, sp.active ? sp.play_frequency : 1.0f, rate_);
	e.voice.hz = hz_for(*e.noise, sp.active ? sp.play_frequency : 1.0f);
	if (loopable) e.by_volume = true;
	if (sp.mode == 1) e.head_relative = true;  // SetMode(DS3DMODE_HEADRELATIVE), +0xa8
	if (!e.by_volume) {
		// Not started at or beyond the element's falloff (the player then drops it), nor with
		// no SpeakerVolume.
		std::array<float, 3> d{e.at[0] - listener.t[0], e.at[1] - listener.t[1], e.at[2] - listener.t[2]};
		if (std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) >= e.falloff) {
			e.buffer = false;
			e.doomed = true;
			return;
		}
		if (sfx_volume_ * e.volume != 0 && !e.active) activate(e, true);
	}
	e.stopping = false;
}

void Mixer::element_update(Element &e, const de::Transform &listener, float ms) {
	std::array<float, 3> d{listener.t[0] - e.at[0], listener.t[1] - e.at[1], listener.t[2] - e.at[2]};
	const float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	// DE_CSpeakerElement::GetNoiseVolume: with its affector, the affector's intensity at the
	// listener times the global SFX volume and the element's volume, at most 1; without, its own
	// sphere (+0x5c, +0x60) round where it was, else the last volume.
	float v = e.last_volume, near = 1;
	if (e.affector) {
		v = std::min(1.0f, sfx_volume_ * e.volume * touching(*e.affector, listener.t));
	} else if (e.falloff != 0) {
		if (dist > e.falloff) v = 0;
		else if (dist < e.hotspot) v = sfx_volume_ * e.volume, near = dist / e.hotspot;
		else v = (e.falloff - dist) / (e.falloff - e.hotspot) * sfx_volume_ * e.volume;
	}
	e.last_volume = v;
	if (!e.stopping) {
		e.due += e.falloff == 0 ? 10000.0f : e.falloff / (dist + 1) * e.rate * ms;
		if (e.due <= 200) return;
		e.due = 0;
	}
	float shaped = 1 - v * e.volume;
	shaped = 1 - shaped * shaped;
	if (e.by_volume) {
		// Looping noises start once their volume passes 0.09 and stop below 0.03.
		if (!e.active && shaped > 0.09f && e.affector) {
			e.buffer = true;
			e.voice.pos = 0;
			activate(e, true);
		} else if (e.active && shaped < 0.03f) {
			activate(e, false);
		}
	}
	if (!e.active || !e.buffer) return;
	// A head-relative buffer is given the offset turned by the listener's axes (Rotate, not
	// InverseRotate), its z made positive at full volume.
	std::array<float, 3> rel{}, *relative = nullptr;
	if (e.head_relative) {
		rel = listener.rotate({e.at[0] - listener.t[0], e.at[1] - listener.t[1], e.at[2] - listener.t[2]});
		if (v == 1.0f) {
			rel[0] *= near * near;
			rel[2] = std::fabs(rel[2]) + (1 - near) * 200;
		}
		rel[0] = -rel[0];
		relative = &rel;
	}
	if (!e.stopping) {
		if (shaped > 0) set_gains(e.voice, 10000.0f * std::log10(shaped), e.at, listener, relative);
		return;
	}
	// BeginStopTransition: a wave fades out over 1500 ms of audio updates, then stops.
	if (e.stop_ms < 0) {
		activate(e, false);
		return;
	}
	float f = float(e.stop_ms) / 1500.0f * shaped;
	if (f > 0) set_gains(e.voice, 10000.0f * std::log10(f), e.at, listener, relative);
	e.stop_ms -= int(ms);
}

void Mixer::begin_stop(Element &e) {
	if (!e.stopping) e.stopping = true, e.stop_ms = 1500;
}

void Mixer::process(game::World &world, Element &e, const de::Transform &listener, float ms) {
	auto &sp = world.music->speaker(e.speaker);
	if (e.noise_object != sp.to_play) {
		e.noise_object = sp.to_play;
		e.noise = sp.to_play && sp.to_play->file ? sound(world.data(), {sp.to_play->file, sp.to_play->index}) : nullptr;
		if (!e.noise) begin_stop(e);
		else if (!e.loop) e.rate = std::min(1.0f, float(e.noise->length_ms) / 7000.0f + 0.1f);
	}
	const de::Sound *active = sp.active && sp.active->file ? sound(world.data(), {sp.active->file, sp.active->index}) : nullptr;
	e.volume = active ? std::min(1.0f, sp.volume * active->volume) : 1.0f;
	if (sp.loop) e.loop = true;
	if (sp.finish && !sp.loop) e.finish = true;
	if (!sp.active) {
		begin_stop(e);
		return;
	}
	if (sp.track) {
		sp.playing = element_playing(e);
		sp.progress = element_progress(e);
		if (sp.stop_pending) {
			begin_stop(e);
			sp.stop_pending = false;
		}
	}
	if (sp.play_pending) {
		sp.play_pending = false;
		element_play(world, e, listener);
		sp.playing = true;
		if (!e.doomed) element_update(e, listener, ms);  // Play's own Update
		if (marks_ && e.buffer && e.noise_object && e.noise_object->file)
			note_voice(world,"speaker",{e.noise_object->file,e.noise_object->index},e.voice,e.name.c_str());
	}
}

std::string Mixer::debug_counts() {
	std::lock_guard<std::mutex> g(lock_);
	size_t orphans = 0, playing = 0;
	for (auto &e : elements_) orphans += !e.affector, playing += element_playing(e);
	char buf[160];
	snprintf(buf, sizeof buf, "voices %zu, speaker elements %zu (playing %zu, without affector %zu), watched %zu", voices_.size(), elements_.size(), playing, orphans,
	         watched_.size());
	return buf;
}

void Mixer::update_speakers(game::World &world, const de::Transform &listener) {
	sfx_volume_ = world.sfx_volume;
	software_3d = world.registry_string("Preferences\\Audio\\3D Mode") != "0";
	const float ms = float(world.frame_ms());
	// DE_CStandardAudioPlayer watches the scene: an affector entering it gets an element per
	// speaker property (AddActor 0x100061d0), one leaving takes its affector from them
	// (RemoveActor 0x100062c0). The music player's speaker plays through the music player.
	game::GameObject *music = world.music->music_speaker();
	std::vector<std::pair<game::GameObject *, game::GameObject *>> present;
	for (game::GameObject *o : world.scene_objects()) {
		if (o == music || !o->is("UniqueActorProperty\\Speaker") || !o->parent) continue;
		if (o->parent->shape == game::GameObject::Shape::None || !game::scene_audible(world, o)) continue;
		present.emplace_back(o->parent, o);
		// Load the waves before the mixing thread waits on the lock.
		auto &sp = world.music->speaker(o);
		for (game::GameObject *n : {sp.active, sp.to_play}) {
			if (n && n->file) sound(world.data(), {n->file, n->index});
		}
	}
	std::lock_guard<std::mutex> g(lock_);
	// PlayAudio (0x10006350): dropped elements go once they are not fading or no longer heard.
	std::erase_if(elements_, [&](const Element &e) { return e.doomed && (!e.stopping || !element_playing(e)); });
	for (auto it = watched_.begin(); it != watched_.end();) {
		if (std::find(present.begin(), present.end(), *it) != present.end()) {
			++it;
			continue;
		}
		for (auto &e : elements_) {
			if (e.affector == it->first && e.speaker == it->second) e.affector = nullptr;
		}
		it = watched_.erase(it);
	}
	for (auto &[a, s] : present) {
		if (!watched_.insert({a, s}).second) continue;
		Element e;
		e.speaker = s;
		e.affector = a;
		e.name = a->name;
		if (a->shape == game::GameObject::Shape::Sphere) e.hotspot = a->hotspot, e.falloff = a->falloff;
		e.at = a->world().t;
		elements_.push_back(e);
		process(world, elements_.back(), listener, ms);  // NewSpeakerElement runs Process
	}
	for (auto &e : elements_) {
		if (e.affector) e.at = e.affector->world().t;  // DE_CStandardSpeakerElement::Update
		if (!e.speaker->destroyed_seq) process(world, e, listener, ms);
		element_update(e, listener, ms);
	}
	// An element without its affector fades out, or plays on to its end with the finish flag.
	for (auto &e : elements_) {
		if (e.affector) continue;
		if (!element_playing(e)) {
			e.doomed = true;
		} else if (!e.stopping && !e.finish) {
			begin_stop(e);
			e.doomed = true;
		}
	}
	if (!dev_ && !offline_) {
		carry_ += double(rate_) * world.frame_ms() / 1000.0;
		int n = int(carry_);
		carry_ -= n;
		advance(n);
	}
	static const bool debug = getenv("OPENBG_DEBUG_SOUND") != nullptr;
	if (!debug) return;
	// Each voice's start and end, and its gains every 50 frames.
	for (auto &e : elements_) {
		auto &sp = world.music->speaker(e.speaker);
		const bool heard = e.buffer && e.voice.playing;
		auto db = [](float gain) { return gain > 0 ? 20 * std::log10(gain) : -999.0f; };
		if (heard != e.heard || (heard && world.frame() % 50 == 0)) {
			fprintf(stderr, "[speaker %u] %s %s %s: volume %.2f, frequency %.3f, progress %.3f, gains %.1f / %.1f dB%s%s\n", world.frame(),
			        e.name.c_str(), heard == e.heard ? "plays" : heard ? "starts" : "ends", e.noise_object ? e.noise_object->name.c_str() : "-",
			        e.volume, sp.play_frequency, sp.progress, db(e.voice.left), db(e.voice.right), e.stopping ? " (stopping)" : "",
			        e.voice.loop ? " (loop)" : "");
		}
		e.heard = heard;
	}
}

void Mixer::play_requests(game::World &world, const de::Transform &listener, [[maybe_unused]] uint32_t local_actor) {
    if (marks_) mark_listener_=listener;
    if (replay_cut_!=world.replay_sound.cut || replay_reverse_!=world.replay_sound.reversing) {
        std::lock_guard<std::mutex> guard(lock_);
        replay_reverse_=world.replay_sound.reversing;
#ifdef OPENBG_AUDIO_EXTENSIONS
        reset_cues_=true;
#endif
        if (replay_cut_!=world.replay_sound.cut) {
            replay_cut_=world.replay_sound.cut;
            const auto discard=[this](Voice &voice) {
                if (voice.replay_discard) return;
                voice.replay_discard=true;
                voice.replay_fade=unsigned(std::max(1,rate_/200));
#ifdef OPENBG_AUDIO_EXTENSIONS
                voice.send=false;
                voice.blend_frames=0;
#endif
            };
            for (auto &voice:voices_) discard(voice);
            for (auto &element:elements_) if (element.buffer && !element.voice.loop) discard(element.voice);
#ifdef OPENBG_AUDIO_EXTENSIONS
            effect_.drain_replay_return(rate_);
#endif
        }
    }
	update_speakers(world, listener);
	#ifdef OPENBG_AUDIO_EXTENSIONS
	world.sound_contacts.track=local_actor && effect_.contact_active();
#endif
	auto requests = std::move(world.sound_requests);
	world.sound_requests.clear();
	// Noises are chosen even when nothing is heard: the choice draws on the shared rand() stream.
	static const bool muted = getenv("OPENBG_NO_SOUND") != nullptr;
	const bool audible = (dev_ || offline_) && !muted;
	if (audible) {
		std::lock_guard<std::mutex> g(lock_);
		for (auto &v : voices_) update(v, listener, float(world.frame_ms()));
	}
	#ifdef OPENBG_AUDIO_EXTENSIONS
	if (audible && refresh_reflections_ && world.frame()%5==0) refresh_reflection(world,listener);
#endif
	std::vector<Voice> started;
	for (auto &r : requests) {
		if (!r.noise || !r.noise->file) continue;
		de::ObjectRef ref{r.noise->file, r.noise->index};
		const de::Sound *s = sound(world.data(), ref);
		if (!s) continue;
		// DE_CNoise::GetNoiseToPlay: an alternate, with the alternate chance (percent).
		if (!s->alternates.empty() && game::random01(world) * 100.0f < s->alternate_chance) {
			auto &alt = s->alternates[size_t(game::random01(world) * float(s->alternates.size())) % s->alternates.size()];
			if (const de::Sound *a = sound(world.data(), alt)) { s = a; ref = alt; }
		}
		Voice v{s};
		v.volume = r.volume * s->volume;
		if (r.positional) {
			v.at = r.pos;
			v.hotspot = r.hotspot;
			v.falloff = r.falloff;
		} else {
			// DE_CScene::PlayNoiseAmbient (Core 0x20076b10): a 1e7 sphere at (0, 0, -10000) under
			// the renderer's camera, so it follows the listener and stays centred.
			v.on_camera = true;
			v.hotspot = v.falloff = 1e7f;
		}
		// DE_CDirectXSpeakerElement::Play: a speaker at or beyond its falloff is not started,
		// nor one of no volume.
		std::array<float, 3> d{v.at[0] - listener.t[0], v.at[1] - listener.t[1], v.at[2] - listener.t[2]};
		if (std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) >= v.falloff || sfx_volume_ * v.volume == 0) continue;
		v.rate = std::min(1.0f, float(s->length_ms) / 7000.0f + 0.1f);
		// DE_CSpeaker::SetActiveNoise (Core 0x202226a0): (1 + CenterRand(variance)) x speaker
		// frequency x noise frequency, at most 1.5; CenterRand(v) = rand() v / 32768 - v / 2.
		float center = float(game::crt_rand()) * s->frequency_variance / 32768.0f - s->frequency_variance * 0.5f;
		float freq = std::min(1.5f, (center + 1.0f) * r.frequency * s->frequency);
		if (!audible || world.replay_sound.reversing ||
            (r.replay_leader_announcement && world.replay_sound.drop_rebuilt_leader(world.system_ms()))) continue;
		v.step = step_for(*s, std::max(0.05f, freq), rate_);
		v.left = v.right = 0;
#ifdef OPENBG_AUDIO_EXTENSIONS
		route_sound(v,ref,ref.info().name.c_str(),false,r.positional);
#endif
		update(v, listener, 0);
#ifdef OPENBG_AUDIO_EXTENSIONS
		if (!v.audience && !v.cue.role && r.positional && software_3d && effect_.active())
			v.send=effect_.prepare(world,listener,ref,r.noise->name.c_str(),*s,v.at,v.step,v.left,v.right,v.plan);
		if (refresh_reflections_ && v.send && s->length_ms>=160) {
			v.reflection_source=ref;
			v.reflection_id=++next_reflection_id_;
		}
#endif
#ifdef OPENBG_AUDIO_EXTENSIONS
		if (contacts_ && local_actor && r.contact.receiver && !v.audience && !v.cue.role) {
			const auto call=world.sound_contacts.confirm(r.contact,world.frame());
			if (call) {
				const auto *confirmed=world.sound_contacts.find(call);
				v.other_impact=effect_.other_active() && confirmed->cause!=local_actor &&
					r.positional && s->channels==1;
				if (confirmed->cause==local_actor || confirmed->receiver==local_actor) {
					v.contact=call;
					v.contact_strength=confirmed->cause==local_actor ? 1.f : .5f;
					v.landed_impact=effect_.impact_active() && confirmed->cause==local_actor &&
						r.positional && s->channels==1;
					// A remote impact can be at the edge of the positional falloff.
					// Retain the dry pan and attenuation, but allow a short listener
					// feedback send for admitted, audible hits landed by this player.
					if (v.landed_impact && effect_.other_active()) {
						v.contact_floor=.32f*std::clamp(sfx_volume_,0.f,1.f)*std::clamp(v.volume,0.f,1.f);
						if (std::getenv("OPENBG_DEBUG_SOUND"))
							std::fprintf(stderr,"[impact %u] %s direct %.6f return floor %.6f\n",world.frame(),
							             ref.info().name.c_str(),std::hypot(v.left,v.right),v.contact_floor);
					}
					if (effect_.comfort_active() && confirmed->cause==local_actor && s->channels==1) {
						const auto *actor=world.object(local_actor);
						const float tuning=effect_.impact_sensitivity(actor ? actor->name.c_str() : nullptr);
						if (std::isfinite(tuning)) v.comfort_sensitivity=std::clamp(tuning,0.f,2.f);
					}
				}
			}
		}
#endif
		note_voice(world,"admitted",ref,v);
		started.push_back(v);
	}
	std::lock_guard<std::mutex> g(lock_);
	voices_.insert(voices_.end(), started.begin(), started.end());
}

#ifdef OPENBG_AUDIO_EXTENSIONS
void Mixer::refresh_reflection(game::World &world,const de::Transform &listener) {
	de::ObjectRef ref{};
	const de::Sound *source=nullptr;
	std::array<float,3> position{};
	float l=0,r=0;
	uint64_t id=0,step=0;
	{
		std::lock_guard<std::mutex> g(lock_);
		const Voice *choice=nullptr;
		for (const auto &v : voices_) {
			if (!v.playing || !v.reflection_id || v.blend_frames || (!v.left && !v.right)) continue;
			if (!choice || (v.reflection_id>last_reflection_id_ && choice->reflection_id<=last_reflection_id_) ||
				((v.reflection_id>last_reflection_id_)==(choice->reflection_id>last_reflection_id_) &&
				 v.reflection_id<choice->reflection_id)) choice=&v;
		}
		if (!choice) return;
		ref=choice->reflection_source;source=choice->sound;
		position=choice->at;id=choice->reflection_id;step=choice->step;l=choice->left;r=choice->right;
	}
	last_reflection_id_=id;
	OpenBGAudioPlan revised{};
	if (!source || !ref) return;
	const auto begin=std::chrono::steady_clock::now();
	const bool send=effect_.prepare(world,listener,ref,ref.info().name.c_str(),*source,position,step,l,r,revised);
	const auto time=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count();
	reflection_refresh_max_us_=std::max(reflection_refresh_max_us_,uint64_t(time));
	std::lock_guard<std::mutex> g(lock_);
	for (auto &v : voices_) {
		if (!v.playing || v.reflection_id!=id) continue;
		if (send==v.send && std::memcmp(&v.plan,&revised,sizeof revised)==0) return;
		v.prior_plan=v.plan;
		v.prior_send=v.send;
		v.plan=revised;
		v.send=send;
		v.blend_frames=std::max(1,rate_/50);
		++reflection_refreshes_;
		return;
	}
}
#endif
}  // namespace audio
