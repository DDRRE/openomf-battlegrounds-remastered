// Copyright 2026 OpenBG contributors
// SPDX-License-Identifier: MIT
#pragma once

// The note interpolator uses rate-dependent anti-alias filters. The output
// converter is causal: it adds 32 source frames of delay without asking the
// synth to generate samples past the current musical event.
enum {
	DmStudio_PHASES = 128,
	DmStudio_NOTE_TAPS = 24,
	DmStudio_OCTAVE_STEPS = 8,
	DmStudio_BANKS = 33,
	DmStudio_OUT_TAPS = 64,
	DmStudio_CHUNK = 1024
};

typedef struct DmStudio {
	float note[DmStudio_BANKS][DmStudio_PHASES+1][DmStudio_NOTE_TAPS];
	float output[DmStudio_PHASES+1][DmStudio_OUT_TAPS];
	double cutoff[DmStudio_BANKS];
	float bus[(DmStudio_OUT_TAPS+DmStudio_CHUNK)*2];
	uint32_t phase;
	unsigned history;
} DmStudio;

static double studio_i0(double x) {
	double sum = 1, term = 1;
	for (int k = 1; k <= 24; ++k) {
		const double q = x / (2 * k);
		term *= q * q;
		sum += term;
	}
	return sum;
}

static void studio_kernel(float* row, int taps, double fraction, double cutoff, double beta) {
	const double pi = 3.14159265358979323846;
	const double radius = taps * .5;
	const double normalization = studio_i0(beta);
	double sum = 0;
	for (int k = 0; k < taps; ++k) {
		const double x = k - (radius - 1.) - fraction;
		const double w = x / radius;
		const double window = fabs(w) >= 1 ? 0 : studio_i0(beta * sqrt(1. - w*w)) / normalization;
		const double value = window * (fabs(x) < 1e-12 ? cutoff : sin(pi * cutoff * x) / (pi * x));
		row[k] = (float)value;
		sum += value;
	}
	for (int k = 0; k < taps; ++k) row[k] = (float)(row[k] / sum);
}

static DmStudio* studio_create(uint32_t rate, uint32_t synth_rate) {
	DmStudio* studio = Dm_alloc(sizeof(*studio));
	if (!studio) return NULL;
	memset(studio, 0, sizeof(*studio));
	studio->history = DmStudio_OUT_TAPS - 1;
	for (int bank = 0; bank < DmStudio_BANKS; ++bank) {
		const double cutoff = exp2(-(double)bank / DmStudio_OCTAVE_STEPS);
		studio->cutoff[bank] = cutoff;
		for (int p = 0; p <= DmStudio_PHASES; ++p)
			studio_kernel(studio->note[bank][p], DmStudio_NOTE_TAPS,
			              (double)p / DmStudio_PHASES, cutoff, 6.8);
	}
	const double output_cutoff = .965 * fmin(1., (double)rate / synth_rate);
	for (int p = 0; p <= DmStudio_PHASES; ++p)
		studio_kernel(studio->output[p], DmStudio_OUT_TAPS,
		              (double)p / DmStudio_PHASES, output_cutoff, 9.);
	return studio;
}
