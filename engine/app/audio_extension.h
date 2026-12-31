// Optional positional SFX send. No extension dependencies in the host or editor.
#pragma once

#include "openbg_audio_v1.h"
#include "audio_settings.h"
#include "openbg_cue_v1.h"
#include "de/sound.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace game { class World; }

namespace audio {
class Extension {
public:
	static constexpr int kBlock = 2048;
	Extension();
	~Extension();
	Extension(const Extension &) = delete;
	Extension &operator=(const Extension &) = delete;
	void open(int rate,int channels=2) noexcept;
	bool prepare(game::World &, const de::Transform &, de::ObjectRef, const char *request, const de::Sound &,
	             const std::array<float,3> &source, uint64_t step, float l, float r, OpenBGAudioPlan &) noexcept;
	bool active() const { return effect_ != nullptr; }
	bool contact_active() const { return contact_ != nullptr; }
	bool comfort_active() const { return comfort_ != nullptr; }
	bool impact_active() const { return impact_; }
	bool other_active() const { return voice_api_ && impact_; }
	uint32_t select_voice(const char *package,const char *name,bool loop) const noexcept {
		return voice_api_ ? voice_api_->select_voice(effect_,package,name,loop) : 0;
	}
	float filter(uint32_t id,float *state,float input) const noexcept {
		return voice_api_->sample(effect_,id,state,input);
	}
	void other_return(int frames,int channels,const float *mono,const float *pos,float *mix) noexcept {
		voice_api_->other_return(effect_,uint32_t(frames),uint32_t(channels),mono,pos,mix);
	}
	void impact_return(int frames,int channels,const float *mono,const float *positional,float *mix) noexcept {
		listening_->landed_return(effect_,uint32_t(frames),uint32_t(channels),mono,positional,mix);
	}
	float impact_sensitivity(const char *actor) const { return comfort_->impact_sensitivity(actor); }
	void shape_action(int frames,int channels,const float *power,float *action) noexcept {
		comfort_->shape_action(effect_,uint32_t(frames),uint32_t(channels),power,action);
	}
	void contact_curve(int frames, const float *triggers, float *gains) noexcept {
		if (reflex_) contact_->ambience_gain(effect_, uint32_t(frames), triggers, gains);
	}
	unsigned music_delay() const { return (routes_ & OPENBG_PROGRAM_MUSIC) ? status_.music_delay_frames : 0; }
	SettingsSource settings(int channels) {
		unsigned fields=active() ? (1u<<LiveMix::Room) : 0u;
		if (audience_enabled()) fields|=1u<<LiveMix::Crowd;
		if (cue_routes_&OPENBG_CUE_ANNOUNCER) fields|=1u<<LiveMix::Announcer;
		if (cue_routes_&OPENBG_CUE_ACTIVATION) fields|=1u<<LiveMix::Rush;
		return {program_ ? api_ : nullptr, effect_, status_, channels, &live_mix_, fields};
	}
	const LiveMix &live_mix() const { return live_mix_; }
	bool audience_enabled() const { return (routes_ & OPENBG_PROGRAM_AUDIENCE) != 0; }
	struct Cue { uint32_t role = 0; const int16_t *samples = nullptr; };
	Cue cue(de::ObjectRef ref, const de::Sound &s, bool loop) noexcept;
	bool cues_enabled() const { return cue_routes_ != 0; }
	void begin_cues(int frames) noexcept;
	void begin_tuning() noexcept { if (tuner_) tuner_->begin_block(effect_); }
	void add_cue(uint32_t role, int frame, float sample) noexcept;
	void finish_cues(float *mix, int frames, bool reset) noexcept;
	float *start_program(int frames, bool has_music) noexcept;
	void finish_program(float *mix, int frames, const float *music, bool reset) noexcept;
	float *audience = nullptr;  // non-owning, valid only when the route was negotiated
	// Only the audio thread accesses these after open.
	float mono[kBlock], reflection_scratch[kBlock];
	void voice(const OpenBGAudioPlan &, int count, float left, float right) noexcept;
	void render(float *stereo, int frames) noexcept;
    // Mixer mutex held. Existing modules keep their ABI and drain on their own sample clock.
    void drain_replay_return(int rate) noexcept;
private:
	struct State;
	std::unique_ptr<State> state_;
	const OpenBGAudioV1 *api_ = nullptr;
	void *effect_ = nullptr;
	const OpenBGAudioSurroundV1 *surround_ = nullptr;
	bool redirect_ = false;
	const OpenBGAudioProgramV1 *program_ = nullptr;
	const OpenBGAudioContactV1 *contact_ = nullptr;
	const OpenBGAudioComfortV1 *comfort_ = nullptr;
	const OpenBGAudioVoiceV1 *voice_api_ = nullptr;
	const OpenBGAudioCueV1 *cue_api_ = nullptr;
	const OpenBGAudioTunerV1 *tuner_ = nullptr;
	const OpenBGAudioListeningV1 *listening_ = nullptr;
	bool impact_ = false, reflex_ = false;
	OpenBGProgramInfoV1 status_{};
	uint32_t routes_ = 0;
	uint32_t cue_routes_ = 0;
	uint64_t cue_blocks_ = 0, cue_failures_ = 0;
	uint64_t music_blocks_ = 0, audience_blocks_ = 0, program_errors_ = 0, program_scaled_ = 0;
	void open_program(int channels) noexcept;
	void apply_mix_level(float *mono,int frames,LiveMix::Field field) noexcept;
	LiveMix live_mix_;
	std::array<float,LiveMix::Count> group_levels_{1.f,1.f,1.f,1.f};
	float wet_[kBlock*8];
	float amount_ = 1, level_ = 1;
	int replay_drain_=0;
	bool replay_room_tail_=false;
	uint64_t blocks_ = 0, bad_ = 0, nonzero_ = 0;
	float peak_ = 0;
};
}  // namespace audio
