// SPDX-License-Identifier: MIT
#include "_Internal.h"

#include <math.h>
#include <stdio.h>

int main(void) {
	DmPerformance *performance = NULL;
	if (DmPerformance_create(&performance,44100) != DmResult_SUCCESS) return 1;
	performance->tempo=146.1;
	const size_t blocks[]={512,882,37,2048,1};
	float buffer[4096];
	size_t rendered=0;
	for (int i=0;i<1800;++i) {
		size_t frames=blocks[(size_t)i%5];
		if (DmPerformance_renderPcm(performance,buffer,frames*2,DmRender_FLOAT | DmRender_STEREO) != DmResult_SUCCESS)
			return 2;
		rendered+=frames;
	}
	const double expected=rendered*Dm_getTicksPerSample(performance->time_signature,146.1,44100);
	const double error=fabs(expected-performance->time-performance->time_fraction);
	DmPerformance_release(performance);
	if (error>1e-6) {
		fprintf(stderr,"music clock drifted by %.6f ticks\n",error);
		return 3;
	}
	DmMessage changes[2]={{.tempo={.type=DmMessage_TEMPO,.time=0,.tempo=120.}},
	                      {.tempo={.type=DmMessage_TEMPO,.time=3072,.tempo=60.}}};
	DmSegment segment={.length=6144};
	segment.messages.data=changes;
	segment.messages.length=2;
	const double duration=DmSegment_getLength(&segment);
	if (fabs(duration-6.)>1e-9) {
		fprintf(stderr,"expected six seconds, got %.9f\n",duration);
		return 4;
	}
	return 0;
}
