// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string_view>

namespace audio {
// Session's Crowd Response choices, their admitted alternates, the adrenaline
// activation and its sustained speaker. The attack, beam and announcer stay
// outside this group. Require both the stock identity and the mono layout.
inline bool audience_sound(std::string_view package, uint32_t index, std::string_view name, int channels) {
	if (channels != 1 || package != "Session") return false;
	switch (index) {
	case 474: return name == "MediumCheering";
	case 475: return name == "MediumClapping2";
	case 476: return name == "HeavyCheering";
	case 477: return name == "MediumClapping4";
	case 478: return name == "MediumClapping5WithCheering";
	case 479: return name == "LightCheering";
	case 480: return name == "LightClapping2";
	case 481: return name == "LightClapping3";
	case 482: return name == "LightNegative1";
	case 483: return name == "MediumNegative1";
	case 484: return name == "HeavyNegative1";
	case 485: return name == "LightNegative3";
	case 486: return name == "LightNegative4";
	case 488: return name == "MaximumCheering";
	case 489: return name == "AdrinalineActivateNoise";
	case 504: return name == "MaximumCheer05_22050_16bit";
	case 505: return name == "MaximumCheer04_22050_16bit";
	case 506: return name == "MaximumCheer03_22050_16bit";
	case 507: return name == "NHeavyBoo_03_22050";
	case 508: return name == "NHeavyBoo_02_22050";
	case 509: return name == "LightNegative_06_11025";
	case 510: return name == "LightNegative_03_11025";
	case 511: return name == "LightNegative_04_11025";
	case 512: return name == "LightNegative_05_11025";
	case 531: return name == "AdrinalineActiveLoop";
	default: return false;
	}
}
}  // namespace audio
