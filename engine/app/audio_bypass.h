#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace audio {

// Mix the unprocessed path on the same voice and music clocks as the plug-in.
// Only the target is shared with the player thread. All buffers are allocated
// before the callback can run.
template<int Block>
class BypassMix {
	std::vector<float> music_delay_;
	size_t delay_pos_ = 0;
	std::atomic<bool> enabled_{true};
	float level_ = 1.f;
public:
	explicit BypassMix(unsigned delay_frames) : music_delay_(size_t(delay_frames)*2) {}
	std::array<float,Block*8> output{};
	std::array<float,Block*2> program{};
	bool enabled() const { return enabled_.load(std::memory_order_relaxed); }
	void toggle() { enabled_.store(!enabled(),std::memory_order_relaxed); }
	float *stereo(int channels) { return channels==8 ? program.data() : output.data(); }
	void begin(int frames,int channels) {
		std::fill_n(output.data(),frames*channels,0.f);
		if (channels==8) std::fill_n(program.data(),frames*2,0.f);
	}
	void music(const float *samples,int frames,int channels,bool processed,bool reset) {
		float *dest=stereo(channels);
		if (!processed || music_delay_.empty()) {
			std::copy_n(samples,frames*2,dest);
			return;
		}
		if (reset) {
			std::fill(music_delay_.begin(),music_delay_.end(),0.f);
			delay_pos_=0;
		}
		for (int i=0;i<frames*2;++i) {
			dest[i]=music_delay_[delay_pos_];
			music_delay_[delay_pos_]=samples[i];
			if (++delay_pos_==music_delay_.size()) delay_pos_=0;
		}
	}
	void select(float *out,int frames,int channels) {
		const float target=enabled() ? 1.f : 0.f;
		if (level_==1.f && target==1.f) return;
		for (int frame=0;frame<frames;++frame) {
			level_+=std::clamp(target-level_,-1.f/512.f,1.f/512.f);
			for (int c=0;c<channels;++c) {
				const int i=frame*channels+c;
				const float dry=std::clamp(output[i],-1.f,1.f);
				if (level_==0.f) out[i]=dry;
				else if (level_!=1.f) out[i]=std::lerp(dry,std::clamp(out[i],-1.f,1.f),level_);
			}
		}
	}
};
}
