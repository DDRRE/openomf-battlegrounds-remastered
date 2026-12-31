// Sound output: an SDL audio device mixing the sounds the scripts play (World::sound_requests)
// as AudioPlayer's DirectSound speakers do: each sound is a speaker sphere whose volume and
// head-relative position follow the listener every frame (DE_CDirectXSpeakerElement::Update),
// with the noise's own volume and (randomised) frequency. The speakers of the affectors in the scene
// (the arenas' ambience, the crowd's cheers) play through speaker elements that trade their state
// with the speaker every frame (DE_CSpeaker::Process), so their IsPlaying and PlayProgress come
// from the playing voice.
#pragma once

#ifndef OPENBG_HOST_ONLY
#include <SDL.h>
#endif

#include <array>
#include <atomic>
#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "de/sound.h"
#include "music_player.h"
#ifdef OPENBG_AUDIO_EXTENSIONS
#include "audio_bypass.h"
#include "audio_extension.h"
#include "contact_mix.h"
#endif
#include "game/runtime.h"

namespace audio {

class Mixer {
public:
	bool open(bool output=true);  // false when there is no audio device
	// No device: headless runs pull the mix themselves (pump), recording it with
	// OPENBG_RECORD_AUDIO.
	void open_offline(int rate);
	void pump(int frames);
	bool marks_enabled() const { return marks_; }
	unsigned mark(const game::World &world);
#ifdef OPENBG_AUDIO_EXTENSIONS
	SettingsSource audio_settings() { return effect_.settings(channels_); }
#endif
	bool toggle_effect() {
#ifdef OPENBG_AUDIO_EXTENSIONS
		if (bypass_) {
			bypass_->toggle();
			std::fprintf(stderr,"[audio] FlakAudio A/B %s\n",bypass_->enabled() ? "on" : "bypassed");
			return true;
		}
#endif
		return false;
	}
#ifdef OPENBG_AUDIO_EXTENSIONS
	bool effect_enabled() const { return bypass_ && bypass_->enabled(); }
#endif
	~Mixer();
	std::string debug_counts();  // OPENBG_DEBUG_MEMORY
	// Take the frame's sound requests and start them, heard from `listener` (position and axes);
	// then update_speakers.
	void play_requests(game::World &world, const de::Transform &listener, uint32_t local_actor=0);
	// The speakers' audio update. Without a device or pump, their voices advance by
	// the frame's time at 44100 Hz, as a pumped run's do.
	void update_speakers(game::World &world, const de::Transform &listener);
	// Follow the music speaker (MusicPlayer::update).
	void update_music(game::World &world) {
		if (music_) music_->update(world);
	}

private:
	static constexpr int kFracBits = 32;
	struct Voice {
		const de::Sound *sound;
		uint64_t pos = 0, step = uint64_t(1) << kFracBits;  // source frames, 32.32 fixed point
		uint32_t hz = 0;                                     // IDirectSoundBuffer::SetFrequency
		bool playing = true, loop = false, silent = false;
        bool replay_discard=false;
        unsigned replay_fade=0;
		float left = 1, right = 1;
		float loop_gain = 1.f;  // output only, after the speaker and distance laws
		// The speaker: its sphere (centre, hotspot, falloff), volume (+0x50) and update rate
		// (+0xb0, +0xac).
		std::array<float, 3> at{0, 0, 0};
		std::array<float,8> gain71{};
		bool positional71=false;
		bool on_camera = false;  // parented to the camera at (0, 0, -10000)
		float hotspot = 0, falloff = 0, volume = 1;
		float rate = 1, due = 99999.0f;
#ifdef OPENBG_AUDIO_EXTENSIONS
		OpenBGAudioPlan plan{};
		bool send = false;
		de::ObjectRef reflection_source{};
		OpenBGAudioPlan prior_plan{};
		uint64_t reflection_id=0;
		uint32_t blend_frames=0;
		bool prior_send=false;
		uint64_t contact = 0;
		float contact_strength = 0.f;
		float comfort_sensitivity=0.f, impact_low=0.f, impact_mid=0.f;
		uint32_t impact_age=0;
		bool contact_bed = false;
		bool landed_impact = false, other_impact = false;
		float contact_floor = 0.f;
		uint32_t response = 0;
		float response_state[4]{};
		Extension::Cue cue{};
		bool audience = false;
		float group_gain = 0.f;
		float dry_left = 0.f, dry_right = 0.f;
		bool dry_positional71 = false;
#endif
	};
	// DE_CDirectXSpeakerElement: a speaker property of an affector in the scene.
	struct Element {
		game::GameObject *speaker = nullptr;
		game::GameObject *affector = nullptr;  // +0xc: null once it left the scene
		std::string name;
		game::GameObject *noise_object = nullptr;  // its noise element (+0x78)
		const de::Sound *noise = nullptr;
		float hotspot = 0, falloff = 0;  // +0x5c, +0x60: its sphere affector's when made
		float volume = -1;               // +0x50
		float rate = 1, due = 99999.0f;  // +0xb0, +0xac
		bool loop = false;               // flag 0x800
		bool finish = false;             // flag 0x400: plays on after its affector goes
		bool doomed = false;             // flag 0x1000: the player drops it
		bool head_relative = false;      // +0xa8
		float last_volume = 0;           // +0x54
		bool by_volume = false;          // flag 0x4000000: started and stopped by its volume
		bool active = false;             // flag 0x2000000
		bool stopping = false;           // flag 0x4000
		int stop_ms = 0;                 // +0x98
		bool buffer = false;             // +0x8c: `voice` is its DirectSound buffer
		Voice voice{nullptr};
		std::array<float, 3> at{0, 0, 0};  // +0x14
		bool heard = false;                // OPENBG_DEBUG_SOUND
		std::string playing_noise;         // only populated for audio marks
	};
	// DE_CDirectXSpeakerElement::Update: the voice's gains, heard from `listener`, `ms` after the
	// last update.
	void update(Voice &v, const de::Transform &listener, float ms);
	// The gains for a buffer volume (mB) at `at` (dsound's software 3D, or centred).
	void set_gains(Voice &v, float buffer_mb, const std::array<float, 3> &at, const de::Transform &listener,
	               const std::array<float, 3> *relative = nullptr) const;
	// DE_CSpeaker::Process (Core 2.123 0x20222500) and the element's Update for one speaker.
	void process(game::World &world, Element &e, const de::Transform &listener, float ms);
	void element_play(game::World &world, Element &e, const de::Transform &listener);
	void element_update(Element &e, const de::Transform &listener, float ms);
	void activate(Element &e, bool on);
	void begin_stop(Element &e);
	float element_progress(const Element &e) const;
	bool element_playing(const Element &e) const;
#ifndef OPENBG_HOST_ONLY
	static void callback(void *self, Uint8 *stream, int len);
#endif
	// Mix (or with no output only advance) one voice.
	void mix_voice(Voice &v, float *out, int frames, float *spatial=nullptr);
	void advance(int frames);
public:
	void mix(float *out, int frames);

private:
	const de::Sound *sound(const de::World &data, const de::ObjectRef &r);
	void note_voice(const game::World &, const char *kind, de::ObjectRef, const Voice &, const char *emitter=nullptr);
	bool marks_ = false;
	unsigned last_mark_ = 0;
	std::atomic<uint64_t> mixed_samples_{0};
	de::Transform mark_listener_{};
	std::deque<std::string> mark_events_;

#ifdef OPENBG_HOST_ONLY
	static constexpr unsigned dev_ = 0;
#else
	SDL_AudioDeviceID dev_ = 0;
	bool output_=true;
#endif
	float output_gain_=1.f;
	bool offline_ = false;
	int rate_ = 44100, channels_ = 2;
	static constexpr int block_ = 2048;
	std::unique_ptr<float[]> program_;  // stereo program scratch, only for 7.1
	std::mutex lock_;
	std::vector<Voice> voices_;
	std::vector<Element> elements_;  // in the order their affectors joined the scene
	std::set<std::pair<game::GameObject *, game::GameObject *>> watched_;  // (affector, speaker) in the scene
	std::set<const de::Sound *> loopable_;  // noise elements made loopable (+0x30)
	double carry_ = 0;  // update_speakers' own advance
    uint64_t replay_cut_=0;
    bool replay_reverse_=false;
	std::map<std::pair<const de::ObjectsFile *, uint32_t>, std::unique_ptr<de::Sound>> cache_;
	std::unique_ptr<MusicPlayer> music_;
#ifdef OPENBG_AUDIO_EXTENSIONS
	Extension effect_;
	std::unique_ptr<BypassMix<block_>> bypass_;
	void open_effect();
	bool reset_cues_ = false;
	void route_sound(Voice &, de::ObjectRef, const char *name, bool loop, bool positional);
	std::unique_ptr<ContactMix> contacts_;
	bool refresh_reflections_=false;
	uint64_t next_reflection_id_=0,last_reflection_id_=0,reflection_refreshes_=0;
	uint64_t reflection_refresh_max_us_=0;
	void refresh_reflection(game::World &,const de::Transform &);
#endif
	float sfx_volume_ = 1.0f;  // DE_CSpeaker::GlobalSFXVolume (the registry default)
	bool software_3d = true;  // dsound's software 3D pan, or none (no hardware 3D buffers)
	FILE *record_ = nullptr;  // OPENBG_RECORD_AUDIO: raw f32 interleaved output in the effective layout
};

}  // namespace audio
