// Private OpenGL interface for the native optics. All GPU resources are borrowed
// for a single draw in the caller's current context. Input attachments are read
// only. Scratch, blur and meter targets may be overwritten. The caller owns
// the framebuffer lifetime, history reset on view changes and subsequent UI pass.
#pragma once

#include <array>
#include "gl_api.h"

namespace relit::optics {

struct Target {
	GLuint framebuffer = 0;
	GLuint colour = 0;
	int width = 0, height = 0;

	void bind() const;
};

struct History {
	bool valid = false;
	int slot = 0;
};

struct ProjectileWakes {
	int count = 0;
	std::array<std::array<float,4>,16> pairs{};
};

struct Frame {
	int width, height;
	GLuint destination;
	std::array<GLuint,10> programs;
	GLuint surface, emission, authored, focus, source, source_program, fighter_paint, surface_tags;
	std::array<float,2> projection_depth, focal;
	const float *to_world, *eye;
	float strength, veil, seconds, fighter_strength;
	float pyramid, plant, haze, trim, seams;
	ProjectileWakes wakes;
	std::array<Target,2> scratch{};
	std::array<Target,7> blur{};
	std::array<std::array<Target,2>,2> meter{};
};

// The first scratch target holds the composed 3D picture. Draw the lens passes
// and write colour and depth to the destination before the game draws its HUD.
void draw(const Frame &frame, History &history);

}  // namespace relit::optics
