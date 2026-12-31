// On-demand elapsed GPU time for the local comparison harness. Read old
// timestamps only when the driver reports them available. No glFinish.
#pragma once
#include <array>
#include <cstdio>
#include <cstdlib>
#include "gl_util.h"

namespace relit {
class GpuTimestamps {
	struct Slot {
		std::array<GLuint,6> id{};
		int frame=-1;
	};
	std::array<Slot,16> slots_{};
	unsigned index_=0;
	bool active_=false;
	bool enabled_=std::getenv("OPENBG_GPU_TIMES")!=nullptr;
	PFNGLGENQUERIESPROC gen_=nullptr;
	PFNGLDELETEQUERIESPROC del_=nullptr;
	PFNGLQUERYCOUNTERPROC stamp_=nullptr;
	PFNGLGETQUERYOBJECTUI64VPROC read_=nullptr;
	PFNGLGETQUERYOBJECTIVPROC ready_=nullptr;

	bool init() {
		gen_=reinterpret_cast<PFNGLGENQUERIESPROC>(SDL_GL_GetProcAddress("glGenQueries"));
		del_=reinterpret_cast<PFNGLDELETEQUERIESPROC>(SDL_GL_GetProcAddress("glDeleteQueries"));
		stamp_=reinterpret_cast<PFNGLQUERYCOUNTERPROC>(SDL_GL_GetProcAddress("glQueryCounter"));
		read_=reinterpret_cast<PFNGLGETQUERYOBJECTUI64VPROC>(SDL_GL_GetProcAddress("glGetQueryObjectui64v"));
		ready_=reinterpret_cast<PFNGLGETQUERYOBJECTIVPROC>(SDL_GL_GetProcAddress("glGetQueryObjectiv"));
		return gen_ && del_ && stamp_ && read_ && ready_;
	}
public:
	void begin(int frame) {
		active_=false;
		if (!enabled_) return;
		if (!gen_ && !init()) { enabled_=false; return; }
		index_=(index_+1)%slots_.size();
		Slot &s=slots_[index_];
		if (!s.id[0]) gen_(GLsizei(s.id.size()),s.id.data());
		if (s.frame>=0) {
			GLint ready=0;
			ready_(s.id.back(),GL_QUERY_RESULT_AVAILABLE,&ready);
			if (!ready) return;
			GLuint64 prev=0;
			std::array<double,5> us{};
			for (size_t j=0;j<s.id.size();++j) {
				GLuint64 t=0;
				read_(s.id[j],GL_QUERY_RESULT,&t);
				if (j) us[j-1]=t>=prev ? double(t-prev)/1000.0 : -1;
				prev=t;
			}
			fprintf(stderr,"[gpu-us] %d %.3f %.3f %.3f %.3f %.3f\n",s.frame,us[0],us[1],us[2],us[3],us[4]);
		}
		s.frame=frame;
		active_=true;
		mark(0);
	}
	void mark(unsigned n) {
		if (active_) stamp_(slots_[index_].id[n],GL_TIMESTAMP);
	}
	void shutdown() {
		if (del_) for(auto &s:slots_) if(s.id[0]) del_(GLsizei(s.id.size()),s.id.data());
		*this={};
	}
};
} // namespace relit
