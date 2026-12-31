// Optional positional SFX send. No extension dependencies in the host or editor.
#pragma once

#include "openbg_audio_v1.h"
#include "openbg_surround_v1.h"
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
	void toggle();
	// Only the audio thread accesses these after open.
	float mono[kBlock];
	void voice(const OpenBGAudioPlan &, int count, float left, float right) noexcept;
	void render(float *stereo, int frames) noexcept;
private:
	struct State;
	std::unique_ptr<State> state_;
	const OpenBGAudioV1 *api_ = nullptr;
	void *effect_ = nullptr;
	std::atomic<bool> enabled_{true};
	const OpenBGAudioSurroundV1 *surround_ = nullptr;
	bool redirect_ = false;
	float wet_[kBlock*8];
	float amount_ = 1, level_ = 1;
	uint64_t blocks_ = 0, bad_ = 0, nonzero_ = 0;
	float peak_ = 0;
};
}  // namespace audio
