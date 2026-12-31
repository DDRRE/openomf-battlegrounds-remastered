// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_contact_v1.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace audio {
inline bool contact_ambience(std::string_view speaker,std::string_view noise) {
	return (speaker=="Ambient" && (noise=="AmbientNoise" || noise=="WindAmbience" || noise=="AmbientWind")) ||
		(speaker=="SeaWavesSpeaker" && noise=="SeaWaves") || (speaker=="RainAmbient" && noise=="RainNoise") ||
		(speaker=="AmbientWind" && noise=="WindAmbience");
}

struct ContactMix {
	// Contributions are collected in the order already used by the mixer.
	static constexpr int kBlock=2048;
	std::array<float,kBlock> trigger{}, gain{};
	std::array<float,kBlock*8> bed{}, action{}, impact{};
	std::array<float,kBlock> impact_mono{},other_mono{};
	std::array<float,kBlock*8> other{};
	void start_impact(int frames,int channels) {
		std::fill_n(impact_mono.data(),frames,0.f);
		std::fill_n(impact.data(),frames*channels,0.f);
		std::fill_n(other_mono.data(),frames,0.f);
		std::fill_n(other.data(),frames*channels,0.f);
	}
	std::array<float,kBlock> power{};
	uint64_t shaped=0;
	const float hp,lp,protect,fade;
	explicit ContactMix(int rate)
		: hp(1.f-std::exp(-12566.37f/rate)), lp(1.f-std::exp(-31415.93f/rate)),
		  protect(.025f*rate), fade(1.f/(.02f*rate)) {}
	void start_comfort(int frames,int channels) {
		std::fill_n(power.data(),frames,0.f);
		std::fill_n(action.data(),frames*channels,0.f);
	}
	void apply_comfort(float *mix,int frames,int channels) {
		for (int i=0;i<frames;++i) {
			float factor=1.f;
			auto *dst=mix+i*channels;
			const auto *delta=action.data()+i*channels;
			for (int c=0;c<channels;++c) {
				if (!std::isfinite(delta[c])) {factor=0.f;break;}
				const float limit=std::max(std::abs(dst[c]),.999999f);
				if (delta[c]>0.f) factor=std::min(factor,(limit-dst[c])/delta[c]);
				if (delta[c]<0.f) factor=std::min(factor,(limit+dst[c])/-delta[c]);
			}
			if (!(factor>0.f)) continue;
			bool changed=false;
			for (int c=0;c<channels;++c) {
				const float previous=dst[c];
				dst[c]+=factor*delta[c];
				changed|=previous!=dst[c];
			}
			shaped+=changed;
		}
	}
	uint64_t audible=0, landed=0, received=0, applied=0;
	std::array<uint64_t,256> started{};
	unsigned next=0;
	void start(int frames,int channels) {
		std::fill_n(trigger.data(),frames,0.0f);
		std::fill_n(gain.data(),frames,1.0f);
		std::fill_n(bed.data(),channels*frames,0.0f);
	}
	void heard(uint64_t contact,float strength,int frame) {
		if (std::find(started.begin(),started.end(),contact)!=started.end()) return;
		started[next++ % started.size()]=contact;
		trigger[frame]=std::max(trigger[frame],strength);
		++audible;
		if (strength==1.f) ++landed;
		else ++received;
	}
	void apply(float *mix,int frames,int channels) {
		for (int i=0;i<frames;++i) {
			if (!std::isfinite(gain[i]) || gain[i]<0.f || gain[i]>=1.f) continue;
			auto *dst=mix+i*channels;
			const auto *amb=bed.data()+i*channels;
			float amount=1.f-gain[i];
			for (int c=0;c<channels;++c) {
				const float peak=std::max(std::abs(dst[c]),0.999999f);
				if (amb[c]>0.f) amount=std::min(amount,(peak+dst[c])/amb[c]);
				if (amb[c]<0.f) amount=std::min(amount,(peak-dst[c])/-amb[c]);
			}
			if (amount<=0.f) continue;
			bool changed=false;
			for (int c=0;c<channels;++c) {
				const float prior=dst[c];
				dst[c]-=amount*amb[c];
				changed|=prior!=dst[c];
			}
			applied+=changed;
		}
	}
};
} // namespace audio
