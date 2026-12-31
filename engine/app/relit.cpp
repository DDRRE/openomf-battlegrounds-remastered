#include "relit.h"
#include "game/ultra_video.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "gl_util.h"
#include "relit_gl_pass.h"
#include "relit_motion.h"
#include "relit_shaders.h"
#include "relit_optics.h"
#include "relit_post.h"
#include "relit_scene_rays.h"
#include "relit_timing.h"
#include "render.h"

namespace relit {
bool drawing = false;
bool robot = false;

namespace {
constexpr float default_motion = .60f;
enum class Mode { Classic, Fast, Quality, Rays };
const char *name(Mode m) {
	switch (m) {
	case Mode::Fast: return "fast";
	case Mode::Quality: return "quality";
	case Mode::Rays: return "rays";
	default: return "classic";
	}
}
float option(const char *key, float initial, float low, float high) {
	const char *s = std::getenv(key);
	if (!s) return initial;
	char *end;
	float f = std::strtof(s, &end);
	return end > s && !*end && std::isfinite(f) ? std::clamp(f, low, high) : initial;
}
struct Settings {
	Mode mode = Mode::Classic, last = Mode::Quality;
	bool ids = getenv("OPENBG_CAPTURE_LAYERS") && getenv("OPENBG_CAPTURE_DEPTH");
	bool verbose = getenv("OPENBG_RELIT_LOG") != nullptr;
	bool failed = false, dof_unavailable = false, paint_buffer_unavailable = false;
	bool authored_coat = option("OPENBG_AUTHORED_COAT",0.f,0.f,1.f)>0.f;
	bool use_authored_coat = authored_coat;
	int debug = int(option("OPENBG_RELIT_DEBUG", 0, 0, 10));
	float exposure = option("OPENBG_RELIT_EXPOSURE", 1.08f, 0.4f, 2.4f);
	float fov = option("OPENBG_FOV",stock_fight_fov,60.f,100.f);
	float lighting = option("OPENBG_ARENA_LIGHTS",0.f,0.f,1.f);
	float contact = option("OPENBG_CONTACT",0.f,0.f,1.f);
	float effect = option("OPENBG_RELIT_EFFECTS",1.f,0.f,1.f);
	float city = option("OPENBG_CITY_LIGHTS",0.f,0.f,2.f);
	float dof = option("OPENBG_DOF",0.f,0.f,4.f);
	float paint = option("OPENBG_RELIT_PAINT",1.f,0.f,1.f);
	float source = option("OPENBG_FIGHTER_SOURCE",0.f,0.f,1.f);
	float paint_specular = option("OPENBG_FIGHTER_PAINT_SPECULAR",.82f,0.f,1.f);
	float armor_reflections = option("OPENBG_ARMOR_REFLECTIONS",.85f,0.f,1.f);
	bool geometry_rays = option("OPENBG_REFLECTION_GEOMETRY",1.f,0.f,1.f)>0.f;
	float coat = option("OPENBG_RELIT_COAT",0.f,0.f,1.f);
	float grade = option("OPENBG_RELIT_GRADE",0.f,0.f,1.f);
	float veil = option("OPENBG_OPTICAL_BLOOM",1.f,0.f,1.f);
	float lens = option("OPENBG_NATIVE_FX",1.f,0.f,1.f);
	float motion = option("OPENBG_MOTION_BLUR",default_motion,0.f,1.f);
	float deck = option("OPENBG_RELIT_DECK",0.f,0.f,2.f);
	float pyramid = option("OPENBG_RELIT_PYRAMID",0.f,0.f,1.f);
	bool detail = option("OPENBG_RELIT_DETAIL",grade>0.f ? 1.f : 0.f,0.f,1.f)>0.f;
	float fence = option("OPENBG_PLANT_FENCE",0.f,0.f,1.f);
	float plant = option("OPENBG_PLANT_RING",0.f,0.f,1.f);
	float haze = option("OPENBG_DESERT_HAZE",0.f,0.f,1.f);
	float trim = option("OPENBG_DESERT_TRIM",0.f,0.f,1.f);
	float seams = option("OPENBG_DESERT_SEAMS",0.f,0.f,1.f);
	bool player_view = false, geometry_view = false, practice = false, desert = false, power_plant = false;
	float bloom = option("OPENBG_RELIT_BLOOM", 0.25f, 0, 1);
	float projectile = option("OPENBG_PROJECTILE_LIGHT", 1.f, 0.f, 1.f);
	float fire = option("OPENBG_PYROS_FIRE_COLOUR", 1.f, 0.f, 1.f);
	bool arctic = option("OPENBG_ARCTIC", 1.f, 0.f, 1.f) > 0.f;
	Settings() {
		const char *s = getenv("OPENBG_RELIT");
		if (s && !strcmp(s,"fast")) mode = Mode::Fast;
		if (s && !strcmp(s,"quality")) mode = Mode::Quality;
		if (s && !strcmp(s,"rays")) mode = Mode::Rays;
		if (mode != Mode::Classic) last = mode;
	}
} cfg;

// Restrict the additional entry points to the optional renderer.
#if defined(__APPLE__)
#define APIENTRY
#endif
template <class T> void proc(T &p, const char *s) {
	p = reinterpret_cast<T>(SDL_GL_GetProcAddress(s));
	if (!p) throw std::runtime_error(std::string("missing OpenGL function ") + s);
}
struct Functions {
	void (APIENTRY *equation)(GLenum);
	void (APIENTRY *mask)(GLuint, GLboolean, GLboolean, GLboolean, GLboolean);
	void (APIENTRY *drawBuffers)(GLsizei, const GLenum *);
	void (APIENTRY *clear)(GLenum, GLint, const GLfloat *);
	void (APIENTRY *multisample)(GLenum,GLsizei,GLenum,GLsizei,GLsizei,GLboolean);
	GLenum (APIENTRY *status)(GLenum);
	void (APIENTRY *genSamplers)(GLsizei, GLuint *);
	void (APIENTRY *deleteSamplers)(GLsizei, const GLuint *);
	void (APIENTRY *bindSampler)(GLuint, GLuint);
	void (APIENTRY *sampleF)(GLuint, GLenum, GLfloat);
	void (APIENTRY *sampleI)(GLuint, GLenum, GLint);
	void (APIENTRY *deleteProgram)(GLuint);
	void load() {
		proc(equation,"glBlendEquation");
		proc(mask,"glColorMaski");
		proc(drawBuffers,"glDrawBuffers");
		proc(clear,"glClearBufferfv");
		proc(multisample,"glTexImage2DMultisample");
		proc(status,"glCheckFramebufferStatus");
		proc(genSamplers,"glGenSamplers");
		proc(deleteSamplers,"glDeleteSamplers");
		proc(bindSampler,"glBindSampler");
		proc(sampleF,"glSamplerParameterf");
		proc(sampleI,"glSamplerParameteri");
		proc(deleteProgram,"glDeleteProgram");
	}
} gl;
GpuTimestamps gpu;

struct Buffer {
	int w = 0, h = 0;
	GLuint fbo = 0, colour = 0, surface = 0, emission = 0, focus = 0, paint = 0, far_colour = 0, depth = 0;
	void bind() const {
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0,0,w,h);
	}
	void release() {
		for (GLuint id : {colour, surface, emission, focus, paint, far_colour, depth}) if (id) glDeleteTextures(1,&id);
		if (fbo) glDeleteFramebuffers(1,&fbo);
		*this = {};
	}
	void create(int x, int y, bool with_surface = false, bool with_depth = false, int samples = 1, bool skyline = false, bool paint_mask = false) {
		w = x; h = y;
		glGenFramebuffers(1,&fbo);
		bind();
		auto attach = [=, this](GLuint &id, GLenum point, GLenum internal, GLenum format, GLint filter) {
			GLenum target = samples>1 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
			glGenTextures(1, &id);
			glBindTexture(target,id);
			if (samples>1) {
				gl.multisample(target,samples,internal,w,h,GL_TRUE);
			} else {
				glTexImage2D(target,0,internal,w,h,0,format,GL_FLOAT,nullptr);
				glTexParameteri(target,GL_TEXTURE_MIN_FILTER,filter);
				glTexParameteri(target,GL_TEXTURE_MAG_FILTER,filter);
				glTexParameteri(target,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
				glTexParameteri(target,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
			}
			glFramebufferTexture2D(GL_FRAMEBUFFER,point,target,id,0);
		};
		attach(colour,GL_COLOR_ATTACHMENT0,GL_RGBA16F,GL_RGBA,GL_LINEAR);
		if (with_surface) {
			attach(surface,GL_COLOR_ATTACHMENT1,GL_RGBA16F,GL_RGBA,GL_NEAREST);
			// Keep positive additive radiance separate from the skin beneath
			// it. The 1x fast path continues to use alpha alone.
			if (cfg.mode==Mode::Quality) attach(emission,GL_COLOR_ATTACHMENT2,GL_R11F_G11F_B10F,GL_RGB,GL_NEAREST);
			if (skyline) attach(focus,GL_COLOR_ATTACHMENT3,cfg.ids ? GL_R32F : GL_RG8,cfg.ids ? GL_RED : GL_RG,GL_NEAREST);
			if (paint_mask) attach(paint,GL_COLOR_ATTACHMENT4,GL_RG8,GL_RG,GL_NEAREST);
			const GLenum outputs[] = {GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1,GL_COLOR_ATTACHMENT2,
			                          GLenum(focus ? GL_COLOR_ATTACHMENT3 : GL_NONE),GL_COLOR_ATTACHMENT4};
			gl.drawBuffers(paint ? 5 : focus ? 4 : emission ? 3 : 2,outputs);
		}
		// The first bloom reduction also gathers a premultiplied half-size
		// skyline. Its alpha tracks valid samples, including MSAA edges.
		if (!with_surface && skyline) {
			attach(far_colour,GL_COLOR_ATTACHMENT1,GL_RGBA16F,GL_RGBA,GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,5);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
			const GLenum outputs[] = {GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
			gl.drawBuffers(2,outputs);
		}
		if (with_depth) attach(depth, GL_DEPTH_ATTACHMENT, GL_DEPTH_COMPONENT24,GL_DEPTH_COMPONENT,GL_NEAREST);
		if (gl.status(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("unsupported half-float framebuffer");
	}
};
struct MotionFrame {
	ViewIdentity identity;
	int frame = -1;
	std::array<float,16> vp{};
	std::array<float,3> eye{}, front{};
	std::array<float,2> focal{};
};
struct SceneRays {
	struct Buffer {
		ReflectionTree tree;
		GLuint data=0, texture=0;
		int count=0;
		void upload(PFNGLTEXBUFFERPROC attach,int limit,GLenum usage,int unit) {
			const auto &values=tree.texels();
			count=0;
			if (values.empty() || values.size()>size_t(limit) || values.size()>=size_t(1u<<24)) return;
			if (!data) glGenBuffers(1,&data);
			glBindBuffer(GL_TEXTURE_BUFFER,data);
			glBufferData(GL_TEXTURE_BUFFER,GLsizeiptr(values.size()*sizeof(values[0])),values.data(),usage);
			glActiveTexture(GL_TEXTURE0+unit);
			if (!texture) {
				glGenTextures(1,&texture);
				glBindTexture(GL_TEXTURE_BUFFER,texture);
				attach(GL_TEXTURE_BUFFER,GL_RGBA32F,data);
			}
			glBindBuffer(GL_TEXTURE_BUFFER,0);
			count=tree.nodes();
		}
		void release() { if (data) glDeleteBuffers(1,&data); if (texture) glDeleteTextures(1,&texture); }
	} arena,fighters,emission;
	PFNGLTEXBUFFERPROC attach=nullptr;
	int limit=0;
	bool initialized=false;
	uint64_t revision=0;
	GLuint material_atlas=0;
	std::vector<const render::FighterRenderer *> models;
	std::vector<render::ReflectionTriangle> triangles;
	int last_build=-60;

	void bind(const Program &shade,const render::ArenaRenderer &world,
	          const std::vector<const render::FighterRenderer *> &posed,int frame,bool enabled) {
		if (enabled && !initialized) {
			initialized=true;
			attach=reinterpret_cast<PFNGLTEXBUFFERPROC>(SDL_GL_GetProcAddress("glTexBuffer"));
			if (attach) glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE,&limit);
		}
		if (enabled && limit>0 && world.reflection_revision!=revision) {
			revision=world.reflection_revision;
			triangles.clear();
			render::ReflectionAtlas atlas;
			std::vector<render::ReflectionTriangle> lights;
			world.reflection_geometry(triangles,lights,atlas);
			if (!material_atlas) glGenTextures(1,&material_atlas);
			glActiveTexture(GL_TEXTURE8);
			glBindTexture(GL_TEXTURE_2D,material_atlas);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
			glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,atlas.size,atlas.size,0,GL_RGBA,GL_UNSIGNED_BYTE,atlas.rgba.data());
			arena.tree.update(triangles,true);
			arena.upload(attach,limit,GL_STATIC_DRAW,3);
			emission.tree.update(lights,true);
			emission.upload(attach,limit,GL_STATIC_DRAW,9);
			if (cfg.verbose) fprintf(stderr,"[scene-rays] arena %zu triangles, %d nodes, %zu additive faces\n",
			                         triangles.size(),arena.count,lights.size());
		}
		const bool active=enabled && arena.count>0;
		if (active) {
			triangles.clear();
			for (size_t i=0;i<posed.size();++i) {
				const size_t start=triangles.size();
				posed[i]->reflection_geometry(triangles);
				for (size_t j=start;j<triangles.size();++j) triangles[j].fighter=unsigned(i)+1;
			}
			const bool rebuild=models!=posed || frame<last_build || frame-last_build>=48;
			fighters.tree.update(triangles,rebuild);
			if (rebuild) {
				models=posed;
				last_build=frame;
				if (cfg.verbose) fprintf(stderr,"[scene-rays] frame %d fighters %zu triangles\n",frame,triangles.size());
			}
			fighters.upload(attach,limit,GL_STREAM_DRAW,7);
		}
		shade.texture("arenaRays",3,active ? arena.texture : 0,GL_TEXTURE_BUFFER);
		shade.texture("fighterRays",7,active ? fighters.texture : 0,GL_TEXTURE_BUFFER);
		shade.texture("rayMaterials",8,active ? material_atlas : 0);
		shade.texture("emissionRays",9,active ? emission.texture : 0,GL_TEXTURE_BUFFER);
		shade.set("arenaRayNodes",active && (posed.empty() || fighters.count>0) ? arena.count : 0);
		shade.set("fighterRayNodes",active ? fighters.count : 0);
		shade.set("emissionRayNodes",active ? emission.count : 0);
	}
};

struct Passes {
	SceneRays rays;
	Buffer ms, scene, lit, bloom[7], contacts, scratch[2];
	Buffer meter[2][2];
	optics::History optics_history;
	MotionFrame motion_view;
	float elapsed = 0.f;
	std::array<GLuint,10> lens{};
	GLuint contact_prog = 0;
	GLuint vao = 0, resolve = 0, shade = 0, down = 0, finish = 0;
	GLuint graded_finish = 0, deck_finish = 0, source_lens = 0;
	GLuint motion_prog = 0;
	bool motion_unavailable = false;
	bool have_deck = false, have_plant = false;
	GLuint sampler = 0, cube_sampler = 0;
	std::unordered_map<GLuint,bool> mipmapped;
	unsigned filter_mask = 0;
	bool write = true, focus_write = true;
	int samples = 1;
	GLint destination = 0;
	int frame = 0;
	int projectile_count = 0;
	std::array<unsigned,8> projectile_owners{};
	std::array<std::array<float,4>,8> projectile_lights{};
	int previous_projectile_count = 0;
	std::array<unsigned,8> previous_projectile_owners{};
	std::array<std::array<float,4>,8> previous_projectile_lights{};
	std::vector<const render::FighterRenderer *> models;
	void release() {
		ms.release(); scene.release(); lit.release(); contacts.release();
		for (auto &b : bloom) b.release();
		for (auto &b : scratch) b.release();
		for (auto &pair : meter) for (auto &m : pair) m.release();
		optics_history.valid = false;
		motion_view = {};
	}
	void init() {
		gl.load();
		glGenVertexArrays(1, &vao);
		resolve = glu::program(shader::vertex,shader::samples);
		shade = glu::program(shader::vertex,shader::shade);
		down = glu::program(shader::vertex,shader::down);
		finish = glu::program(shader::vertex,shader::finish);
		gl.genSamplers(1,&cube_sampler);
		gl.sampleI(cube_sampler,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
		gl.sampleI(cube_sampler,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
		for (auto axis:{GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_WRAP_R})
			gl.sampleI(cube_sampler,axis,GL_CLAMP_TO_EDGE);
		gl.sampleF(cube_sampler,GL_TEXTURE_MIN_LOD,1.1f);
		if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic") ||
		    SDL_GL_ExtensionSupported("GL_ARB_texture_filter_anisotropic")) {
			float limit = 1;
			glGetFloatv(0x84ff, &limit);
			gl.genSamplers(1,&sampler);
			gl.sampleI(sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			gl.sampleI(sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			gl.sampleF(sampler,0x84fe,std::min(8.0f,limit));
		}
	}
	bool tried_lens=false, tried_grade=false, tried_deck=false, tried_source=false;
	void prepare_options() {
		if (cfg.lens>0.f && !tried_lens) {
			tried_lens=true;
			try {
				for (size_t i=0;i<lens.size();++i) {
					std::string part(shader::optics);
					part.insert(part.find('\n')+1,"#define LENS "+std::to_string(i)+"\n");
					lens[i]=glu::program(shader::vertex,part.c_str());
				}
				if (cfg.verbose) fprintf(stderr,"[relit] native optics compiled\n");
			} catch(const std::exception &e) {
				cfg.lens=0.f;
				fprintf(stderr,"[relit] Keeping normal finish: %s\n",e.what());
			}
		}
		// Keep the original program for menus, captures and ungraded
		// views. Even a runtime-disabled branch can change GPU rounding.
		if (cfg.grade>0.f && !tried_grade) {
			tried_grade=true;
			std::string graded(shader::finish);
			graded.insert(graded.find('\n')+1,"#define REFERENCE_GRADE\n");
			try { graded_finish=glu::program(shader::vertex,graded.c_str()); }
			catch (const std::exception &e) {
				fprintf(stderr,"[relit] Reference grade unavailable (%s). Keeping the normal finish.\n",e.what());
			}
		}
		// Quality can be selected after startup. The scene tag below
		// gates the deck program even when initially running Fast.
		if (cfg.deck>0.f && !tried_deck) {
			tried_deck=true;
			std::string deck(shader::finish);
			deck.insert(deck.find('\n')+1,"#define CITY_DECK\n#define REFERENCE_GRADE\n");
			try { deck_finish=glu::program(shader::vertex,deck.c_str()); }
			catch (const std::exception &e) {
				fprintf(stderr,"[relit] Deck reflections unavailable (%s). Keeping the selected finish.\n",e.what());
			}
		}
		if ((cfg.source>0.f || cfg.paint_specular>0.f) && cfg.lens>0.f && !tried_source) {
			tried_source=true;
			std::string part(shader::optics);
			part.insert(part.find('\n')+1,"#define LENS 7\n#define FIGHTER_SOURCE\n");
			try { source_lens=glu::program(shader::vertex,part.c_str()); }
			catch (const std::exception &e) {
				fprintf(stderr,"[relit] Fighter source unavailable (%s). Keeping normal finish.\n",e.what());
			}
		}
	}
	void resize(int w,int h,int n,bool skyline,bool paint_mask=false) {
		release();
		samples=n;
		if (n>1) ms.create(w,h,true,true,n,skyline,paint_mask);
		scene.create(w,h,true,n==1,1,skyline,paint_mask);
		lit.create(w,h);
		if (cfg.lens>0.f && lens.back() && n>1) {
			for (auto &b : scratch) b.create(w,h);
			for (auto &pair : meter) for (auto &m : pair) m.create(1,1);
		}
		for (size_t i=0;i<7;++i) {
			w=std::max(1,w/2); h=std::max(1,h/2);
			bloom[i].create(w,h,false,false,1,skyline && i==0);
		}
		if (cfg.verbose) fprintf(stderr,"[relit] %s %dx%d %dx MSAA, half-float, AF %s, %s\n",
		                         name(cfg.mode),scene.w,scene.h,samples,sampler ? "on":"off",glGetString(GL_RENDERER));
	}
} fx;

bool prepare_camera_motion(ViewIdentity identity,const float *projection,const float *view,const float *eye,
                           MotionFrame &last,bool &continuous) {
	if (!identity.owner || !cfg.player_view || cfg.mode!=Mode::Quality || cfg.debug || cfg.ids ||
	    cfg.motion<=0.f || cfg.lens<=0.f || !fx.scratch[1].fbo || !fx.scene.emission ||
	    fx.motion_unavailable || !(fx.elapsed>0.f && fx.elapsed<=.05f)) {
		fx.motion_view = {};
		return false;
	}
	last=fx.motion_view;
	auto &current=fx.motion_view;
	current.identity=identity;
	current.frame=fx.frame;
	current.focal={projection[0],projection[5]};
	current.eye={eye[0],eye[1],eye[2]};
	current.front={-view[2],-view[6],-view[10]};
	glu::mul(current.vp.data(),projection,view);
	if (last.identity!=identity || last.frame+1!=fx.frame || last.focal!=current.focal) return false;
	float distance2=0.f, heading=0.f;
	for (size_t i=0;i<3;++i) {
		const float d=current.eye[i]-last.eye[i];
		distance2+=d*d;
		heading+=current.front[i]*last.front[i];
	}
	// A discontinuity must never leave a trail. A still camera can still see moving effects.
	continuous=distance2<144.f && heading>.982f;
	if (!continuous || (distance2<.000004f && heading>.999999f)) return false;
	if (!fx.motion_prog) {
		try { fx.motion_prog=glu::program(shader::vertex,shader::motion); }
		catch (const std::exception &e) {
			fx.motion_unavailable=true;
			fprintf(stderr,"[relit] Camera motion blur unavailable: %s\n",e.what());
			return false;
		}
	}
	static const bool trace=std::getenv("OPENBG_MOTION_TRACE")!=nullptr;
	if (trace) fprintf(stderr,"[motion] %d %.5f %.5f\n",fx.frame,distance2,heading);
	return true;
}

bool practice_projectile_enabled() {
	return cfg.practice && cfg.player_view && cfg.motion>0.f && cfg.lens>0.f && fx.scene.paint;
}

optics::ProjectileWakes projectile_wakes(bool continuous) {
	const bool eligible=practice_projectile_enabled();
	optics::ProjectileWakes wakes;
	if (eligible && continuous) {
		const float shutter=std::min(1.25f,1.25f*cfg.motion*(1.f/60.f)/fx.elapsed);
		for (int i=0;i<fx.projectile_count;++i) {
			const unsigned id=fx.projectile_owners[i];
			if (!id) continue;
			const auto first=fx.previous_projectile_owners.cbegin();
			const auto end=first+fx.previous_projectile_count;
			const auto found=std::find(first,end,id);
			if (found==end) continue;
			const auto &previous=fx.previous_projectile_lights[found-first];
			const auto &current=fx.projectile_lights[i];
			std::array<float,4> tail{};
			float distance2=0.f;
			for (int k=0;k<3;++k) {
				tail[k]=previous[k]-current[k];
				distance2+=tail[k]*tail[k];
			}
			if (!(distance2>.36f && distance2<36.f*36.f)) continue;
			const float length=std::sqrt(distance2);
			const float scale=std::min(shutter,20.f/length);
			for (int k=0;k<3;++k) tail[k]*=scale;
			tail[3]=std::min(1.f,length*scale*.22f);
			wakes.pairs[2*wakes.count]=current;
			wakes.pairs[2*wakes.count+1]=tail;
			++wakes.count;
			static const bool trace=std::getenv("OPENBG_WAKE_TRACE")!=nullptr;
			if (trace) fprintf(stderr,"[wake] %d %u %.4f %.4f %.4f %.4f\n",fx.frame,id,tail[0],tail[1],tail[2],tail[3]);
		}
	}
	fx.previous_projectile_count=eligible ? fx.projectile_count : 0;
	if (fx.previous_projectile_count) {
		fx.previous_projectile_owners=fx.projectile_owners;
		fx.previous_projectile_lights=fx.projectile_lights;
	}
	return wakes;
}

void draw_camera_motion(const MotionFrame &last,const float *projection,const float *to_world,const float *eye) {
	glBindFramebuffer(GL_FRAMEBUFFER,GLuint(fx.destination));
	glViewport(0,0,fx.scene.w,fx.scene.h);
	Program blur(fx.motion_prog);
	blur.texture("lighting",0,fx.lit.colour);
	blur.texture("surface",1,fx.scene.surface);
	blur.texture("emission",2,fx.scene.emission);
	blur.set("focal",projection[0],projection[5]);
	blur.set("projDepth",projection[10],projection[14]);
	blur.set("shutter",cfg.motion*std::min(1.f,(1.f/120.f)/fx.elapsed));
	glUniformMatrix4fv(blur.at("previousVP"),1,GL_FALSE,last.vp.data());
	glUniformMatrix3fv(blur.at("toWorld"),1,GL_FALSE,to_world);
	glUniform3fv(blur.at("eye"),1,eye);
	blur.draw();
}

void set_lights(const Program &p,const float *eye) {
	struct Candidate {
		float weight;
		const render::SceneLight *light;
	};
	std::vector<Candidate> candidates;
	for (const auto &l : render::g_lighting.lights) {
		if (l.position_static || l.shape!=render::SceneLight::kSphere || !l.rendered || l.intensity<=0 || l.outer<=0) continue;
		float power = *std::max_element(l.colour.begin(),l.colour.end()) * l.intensity;
		if (power<0.002f) continue;
		float d2 = 0;
		for (int i=0; i<3; ++i) d2 += (l.pos[i]-eye[i])*(l.pos[i]-eye[i]);
		candidates.push_back({power/(d2+100.0f),&l});
	}
	const int count = int(std::min<size_t>(8,candidates.size()));
	std::partial_sort(candidates.begin(), candidates.begin()+count, candidates.end(),
	                  [](auto a,auto b){ return a.weight>b.weight; });
	float lights[8][4] = {}, energy[8][4] = {};
	for (int j=0;j<count;++j) {
		const auto &l = *candidates[j].light;
		float radius = std::clamp(l.outer*1.6f,6.0f,46.0f);
		for (int i=0; i<3; ++i) {
			lights[j][i]=l.pos[i];
			energy[j][i]=std::clamp(l.colour[i]*l.intensity*2.25f,0.0f,7.0f);
		}
		lights[j][3]=1.0f/(radius*radius);
		// Large moving projectors already have a world-space light. Restore
		// near-field spill without washing the whole stage in its colour.
		if (cfg.player_view && l.projectile_source)
			energy[j][3]=l.spill_control;
		if (cfg.verbose && (fx.frame%120 == 0 || getenv("OPENBG_RELIT_LIGHTS")))
			fprintf(stderr,"[relit light %d] %s radius %.1f power %.2f %.2f %.2f\n",fx.frame,l.name.c_str(),radius,
			        energy[j][0],energy[j][1],energy[j][2]);
	}
	p.set("nLights",count);
	glUniform4fv(p.at("lights"),count,&lights[0][0]);
	glUniform4fv(p.at("energy"),count,&energy[0][0]);
}
}  // namespace

void debug_messages() {
#if defined(GL_KHR_debug) && !defined(__APPLE__)
	if (!getenv("OPENBG_RELIT_GL_DEBUG") || !SDL_GL_ExtensionSupported("GL_KHR_debug")) return;
	auto callback=reinterpret_cast<PFNGLDEBUGMESSAGECALLBACKPROC>(SDL_GL_GetProcAddress("glDebugMessageCallback"));
	if (!callback) return;
	glEnable(GL_DEBUG_OUTPUT);
	glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
	callback([](GLenum,GLenum type,GLuint id,GLenum,GLsizei,const GLchar *message,const void *){
		if (type==GL_DEBUG_TYPE_ERROR || type==GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR)
			fprintf(stderr,"[gl message %u] %s\n",id,message);
	},nullptr);
#endif
}

// All scene material blending uses RGB. Reuse its spare half-float
// alpha channel as a coverage signal for additive effects only.
void begin_effects() {
	gl.mask(0,GL_FALSE,GL_FALSE,GL_FALSE,GL_TRUE);
	const GLfloat zero[4]={};
	gl.clear(GL_COLOR,0,zero);
	write_effects(false);
}
bool layer_ids() { return cfg.ids; }
bool arctic_materials() { return cfg.arctic && drawing && cfg.mode == Mode::Quality && !cfg.debug && !cfg.ids; }
float arena_light() { return drawing && cfg.mode==Mode::Quality ? cfg.lighting : 0.f; }
float pyros_fire_colour() {
	return drawing && cfg.mode == Mode::Quality && !cfg.debug && !cfg.ids ? cfg.fire : 0.f;
}
float projectile_spill_damping() {
	return cfg.player_view && (cfg.practice || cfg.power_plant) ? .12f : 1.f;
}
bool horizon_active() { return fx.scene.focus!=0; }
bool authored_coat() {
	return cfg.authored_coat || cfg.armor_reflections>0.f ||
	       (cfg.source<=0.f && cfg.paint_specular>0.f && cfg.lens>0.f);
}
void write_focus(bool enabled) {
	if (fx.scene.focus && fx.focus_write!=enabled) {
		gl.mask(3,enabled,enabled,enabled,enabled);
		fx.focus_write=enabled;
	}
}
void write_effects(bool enabled,bool additive) {
	write_focus(enabled && !cfg.ids);
	gl.mask(0,GL_TRUE,GL_TRUE,GL_TRUE,enabled && additive);
	if (fx.scene.emission) gl.mask(2,enabled,enabled,enabled,enabled);
}
float fight_fov() { return cfg.fov; }

void write_surface(bool enabled) {
	if (fx.write==enabled) return;
	fx.write=enabled;
	gl.mask(1,enabled,enabled,enabled,enabled);
	if (fx.scene.paint) gl.mask(4,enabled,enabled,enabled,enabled);
}

void filter(unsigned unit, unsigned texture) {
	if (!fx.sampler) return;
	bool use=false;
	if (texture) {
		auto [it,fresh] = fx.mipmapped.try_emplace(texture,false);
		if (fresh) {
			GLint min_filter=0,wrap_s=0,wrap_t=0;
			glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,&min_filter);
			glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,&wrap_s);
			glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,&wrap_t);
			it->second = min_filter==GL_LINEAR_MIPMAP_LINEAR && wrap_s==GL_REPEAT && wrap_t==GL_REPEAT;
		}
		use = it->second;
	}
	const unsigned bit=1u<<unit;
	if (bool(fx.filter_mask & bit)!=use) {
		gl.bindSampler(unit,use ? fx.sampler : 0);
		fx.filter_mask ^= bit;
	}
}
void environment_filter() {
	if (!cfg.player_view || !(cfg.lens>0.f) || (fx.filter_mask&16u)) return;
	gl.bindSampler(4,fx.cube_sampler);
	fx.filter_mask|=16u;
}
void reset_filter() {
	for (unsigned i=0;fx.filter_mask;++i) {
		if (fx.filter_mask & (1u<<i)) {
			gl.bindSampler(i,0);
			fx.filter_mask &= ~(1u<<i);
		}
	}
}


game::UltraVideo video_options(bool recommended) {
	using game::UltraSetting;
	using game::VideoPipeline;
	game::UltraVideo o;
	o.pipeline = cfg.mode == Mode::Fast ? VideoPipeline::Fast :
	             cfg.mode == Mode::Quality ? VideoPipeline::Ultra : VideoPipeline::Classic;
	o[UltraSetting::Lens] = cfg.lens;
	o[UltraSetting::Bloom] = cfg.veil;
	o[UltraSetting::Glow] = cfg.bloom;
	o[UltraSetting::Grade] = recommended ? option("OPENBG_RELIT_GRADE", 1.f, 0.f, 1.f) : cfg.grade;
	o[UltraSetting::Exposure] = cfg.exposure;
	o[UltraSetting::Motion] = recommended ? option("OPENBG_MOTION_BLUR", 1.f, 0.f, 1.f) : cfg.motion;
	o[UltraSetting::Fov] = cfg.fov;
	o[UltraSetting::Paint] = cfg.paint;
	o[UltraSetting::Coat] = recommended ? option("OPENBG_RELIT_COAT", 1.f, 0.f, 1.f) : cfg.coat;
	o[UltraSetting::Authored] = recommended ? option("OPENBG_AUTHORED_COAT", 1.f, 0.f, 1.f) : float(cfg.authored_coat);
	o[UltraSetting::Specular] = recommended ? option("OPENBG_FIGHTER_PAINT_SPECULAR", 1.f, 0.f, 1.f) : cfg.paint_specular;
	o[UltraSetting::Reflections] = recommended ? option("OPENBG_ARMOR_REFLECTIONS", 1.f, 0.f, 1.f) : cfg.armor_reflections;
	o[UltraSetting::Geometry] = cfg.geometry_rays;
	o[UltraSetting::Source] = cfg.source;
	o[UltraSetting::Lights] = recommended ? option("OPENBG_ARENA_LIGHTS", 1.f, 0.f, 1.f) : cfg.lighting;
	o[UltraSetting::Contact] = recommended ? option("OPENBG_CONTACT", 1.f, 0.f, 1.f) : cfg.contact;
	o[UltraSetting::Effects] = cfg.effect;
	o[UltraSetting::Projectile] = cfg.projectile;
	o[UltraSetting::Fire] = cfg.fire;
	o[UltraSetting::Arctic] = cfg.arctic;
	o[UltraSetting::Detail] = recommended ? option("OPENBG_RELIT_DETAIL", 1.f, 0.f, 1.f) : float(cfg.detail);
	o[UltraSetting::CityLights] = recommended ? option("OPENBG_CITY_LIGHTS", 2.f, 0.f, 2.f) : cfg.city;
	o[UltraSetting::Dof] = recommended ? option("OPENBG_DOF", 0.f, 0.f, 4.f) : cfg.dof;
	o[UltraSetting::Deck] = recommended ? option("OPENBG_RELIT_DECK", 0.f, 0.f, 2.f) : cfg.deck;
	o[UltraSetting::Pyramid] = recommended ? option("OPENBG_RELIT_PYRAMID", 1.f, 0.f, 1.f) : cfg.pyramid;
	o[UltraSetting::Fence] = recommended ? option("OPENBG_PLANT_FENCE", 1.f, 0.f, 1.f) : cfg.fence;
	o[UltraSetting::Ring] = recommended ? option("OPENBG_PLANT_RING", 1.f, 0.f, 1.f) : cfg.plant;
	o[UltraSetting::Haze] = recommended ? option("OPENBG_DESERT_HAZE", 1.f, 0.f, 1.f) : cfg.haze;
	o[UltraSetting::Trim] = recommended ? option("OPENBG_DESERT_TRIM", 1.f, 0.f, 1.f) : cfg.trim;
	o[UltraSetting::Seams] = recommended ? option("OPENBG_DESERT_SEAMS", 1.f, 0.f, 1.f) : cfg.seams;
	return o;
}

void apply_video_options(const game::UltraVideo &o) {
	using game::UltraSetting;
	using game::VideoPipeline;
	cfg.mode = o.pipeline == VideoPipeline::Ultra ? Mode::Quality :
	           o.pipeline == VideoPipeline::Fast ? Mode::Fast : Mode::Classic;
	cfg.last = cfg.mode == Mode::Fast ? Mode::Fast : Mode::Quality;
	cfg.lens = o[UltraSetting::Lens];
	cfg.veil = o[UltraSetting::Bloom];
	cfg.bloom = o[UltraSetting::Glow];
	cfg.grade = o[UltraSetting::Grade];
	cfg.exposure = o[UltraSetting::Exposure];
	cfg.motion = o[UltraSetting::Motion];
	cfg.fov = o[UltraSetting::Fov];
	cfg.paint = o[UltraSetting::Paint];
	cfg.coat = o[UltraSetting::Coat];
	cfg.authored_coat = o[UltraSetting::Authored] > 0.f;
	cfg.paint_specular = o[UltraSetting::Specular];
	cfg.armor_reflections = o[UltraSetting::Reflections];
	cfg.geometry_rays = o[UltraSetting::Geometry] > 0.f;
	cfg.source = o[UltraSetting::Source];
	cfg.lighting = o[UltraSetting::Lights];
	cfg.contact = o[UltraSetting::Contact];
	cfg.effect = o[UltraSetting::Effects];
	cfg.projectile = o[UltraSetting::Projectile];
	cfg.fire = o[UltraSetting::Fire];
	cfg.arctic = o[UltraSetting::Arctic] > 0.f;
	cfg.detail = o[UltraSetting::Detail] > 0.f;
	cfg.city = o[UltraSetting::CityLights];
	cfg.dof = o[UltraSetting::Dof];
	cfg.deck = o[UltraSetting::Deck];
	cfg.pyramid = o[UltraSetting::Pyramid];
	cfg.fence = o[UltraSetting::Fence];
	cfg.plant = o[UltraSetting::Ring];
	cfg.haze = o[UltraSetting::Haze];
	cfg.trim = o[UltraSetting::Trim];
	cfg.seams = o[UltraSetting::Seams];
	cfg.use_authored_coat = cfg.authored_coat;
	fx.motion_view = {};
	fx.optics_history.valid = false;
}

bool key(const SDL_Event &event) {
	if ((event.type!=SDL_KEYDOWN && event.type!=SDL_KEYUP) || !(event.key.keysym.mod & KMOD_CTRL)) return false;
	auto k=event.key.keysym.sym;
	if (k==SDLK_F8 && !(event.key.keysym.mod & KMOD_SHIFT)) return false;
	if (k!=SDLK_F5 && k!=SDLK_F6 && k!=SDLK_F7 && k!=SDLK_F8 && k!=SDLK_F10 && k!=SDLK_F11 && k!=SDLK_F12) return false;
	if (event.type==SDL_KEYUP || event.key.repeat) return true;
	if (k==SDLK_F6) cfg.mode = cfg.mode==Mode::Classic ? cfg.last : Mode::Classic;
	if (k==SDLK_F7) cfg.mode = cfg.mode==Mode::Fast ? Mode::Quality : Mode::Fast;
	if (k==SDLK_F8) {
		cfg.motion=cfg.motion>0.f ? 0.f : default_motion;
		fx.motion_view={};
		fprintf(stderr,"[relit] Camera motion blur %s (Quality with native optics)\n",cfg.motion>0.f ? "on" : "off");
		return true;
	}
	if (k==SDLK_F12) {
		if (cfg.coat<=0.f) {
			cfg.coat=.55f;
			cfg.use_authored_coat=false;
		} else if (cfg.authored_coat && !cfg.paint_buffer_unavailable && !cfg.use_authored_coat) {
			cfg.use_authored_coat=true;
		} else cfg.coat=0.f;
		const char *finish = cfg.coat<=0.f ? "off" :
		                     cfg.use_authored_coat ? "authored paint at 55%" : "color estimate at 55%";
		fprintf(stderr,"[relit] layered armor %s (Quality with reflections)\n",finish);
		return true;
	}
	if (k==SDLK_F10) {
		cfg.pyramid=cfg.pyramid>0.f ? 0.f : 1.f;
		fprintf(stderr,"[relit] City pyramid reflection %s (Quality with native optics and City deck)\n",
		        cfg.pyramid>0.f ? "on" : "off");
		return true;
	}
	if (k==SDLK_F11) {
		cfg.dof=cfg.dof<1.f ? 1.f : cfg.dof<2.f ? 2.f : cfg.dof<3.f ? 3.f : cfg.dof<4.f ? 4.f : 0.f;
		fprintf(stderr,"[relit] horizon depth of field %g, Neo Vegas in Quality\n",cfg.dof);
		return true;
	}
	if (k==SDLK_F5) {
		cfg.fov=cfg.fov<74.f ? 76.5f : cfg.fov<80.f ? 82.5f : 70.5f;
		fprintf(stderr,"[relit] fighter camera %.1f degrees at 4:3\n",cfg.fov);
		return true;
	}
	if (cfg.mode!=Mode::Classic) cfg.last=cfg.mode;
	fprintf(stderr,"[relit] preset %s\n",name(cfg.mode));
	return true;
}

void projectile(unsigned actor, const float *xyz, float authored) {
	if (!drawing || !cfg.player_view) return;
	const float amount=cfg.projectile;
	if (!(amount>0.f)) return;
	int i=0;
	while (i<fx.projectile_count && fx.projectile_owners[i]!=actor) ++i;
	if (i==int(fx.projectile_lights.size())) return;
	const float power=amount*std::clamp(authored*.25f,1.f,1.4f);
	if (i==fx.projectile_count) {
		fx.projectile_owners[i]=actor;
		fx.projectile_lights[i]={xyz[0],xyz[1],xyz[2],power};
		++fx.projectile_count;
	} else fx.projectile_lights[i][3]=std::max(fx.projectile_lights[i][3],power);
}
void fighter(const render::FighterRenderer *model) {
	if (!drawing) return;
	robot = model!=nullptr;
	if (model) fx.models.push_back(model);
}

bool begin(int w, int h, int frame, bool horizon) {
	if (cfg.mode==Mode::Classic || cfg.failed || w<2 || h<2) {
		fx.optics_history.valid=false;
		fx.motion_view={};
		return false;
	}
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&fx.destination);
	glActiveTexture(GL_TEXTURE0);
	try {
		if (!fx.vao) fx.init();
		if (cfg.mode==Mode::Quality) fx.prepare_options();
		GLint limit=1;
		glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES,&limit);
		int n = cfg.mode==Mode::Fast ? 1 : std::min(4,limit);
		// Sign lighting and reflection sampling use the skyline classification
		// even while the depth-of-field strength is zero.
		const bool skyline = !cfg.dof_unavailable && cfg.mode==Mode::Quality &&
		                     (cfg.ids || (horizon && (cfg.dof>0.f || cfg.city>0.f || cfg.deck>0.f)));
		const bool optics_buffers = cfg.mode==Mode::Quality && n>1 && cfg.lens>0.f && fx.lens.back();
		const bool paint_mask = cfg.mode==Mode::Quality && !cfg.ids && authored_coat() && !cfg.paint_buffer_unavailable;
		if (bool(fx.scene.focus)!=skyline || bool(fx.scene.paint)!=paint_mask ||
		    bool(fx.scratch[0].fbo)!=optics_buffers || n!=fx.samples ||
		    fx.scene.w!=w || fx.scene.h!=h || bool(fx.scene.emission)!=(cfg.mode==Mode::Quality)) {
			auto resize = [&](int samples,bool keep_horizon) {
				bool use_paint = paint_mask && !cfg.paint_buffer_unavailable;
				try { fx.resize(w,h,samples,keep_horizon,use_paint); }
				catch (const std::exception &) {
					if (!use_paint) throw;
					cfg.paint_buffer_unavailable=true;
					fprintf(stderr,"[relit] Authored paint buffer unavailable. Using color-based armor shading.\n");
					fx.resize(w,h,samples,keep_horizon);
				}
			};
			try { resize(n,skyline); }
			catch (const std::exception &) {
				if (skyline) {
					// Failure of the extra mask must not cost the player AA or lighting.
					cfg.dof_unavailable=true;
					fprintf(stderr,"[relit] Horizon buffer unavailable. Keeping the full scene in focus.\n");
					try { resize(n,false); }
					catch (const std::exception &) { resize(1,false); }
				} else {
					if (n==1) throw;
					resize(1,false);
				}
			}
		}
		(fx.samples>1 ? fx.ms : fx.scene).bind();
		fx.frame=frame;
		gpu.begin(frame);
		fx.models.clear();
		fx.projectile_count=0;
		const GLfloat zero[4] = {};
		write_surface(true);
		gl.clear(GL_COLOR,1,zero);
		if (fx.scene.paint) {
			gl.mask(4,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
			gl.clear(GL_COLOR,4,zero);
		}
		if (fx.scene.focus) {
			const GLfloat protected_surface[4] = {1,0,0,1};
			write_focus(true);
			gl.clear(GL_COLOR,3,protected_surface);
			write_focus(false);
		}
		if (fx.scene.emission) {
			gl.mask(2,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
			gl.clear(GL_COLOR,2,zero);
			gl.mask(2,GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
		}
		write_surface(false);
		fx.have_deck = fx.have_plant = false;
		drawing = true;
		return true;
	} catch (const std::exception &e) {
		fprintf(stderr,"[relit] %s. Returning to classic.\n",e.what());
		glBindFramebuffer(GL_FRAMEBUFFER,GLuint(fx.destination));
		cfg.failed=true;
		return false;
	}
}

// Draw an atlas once, based entirely on GPU buffers submitted this frame.
// This never requests another animation update, light or random value.
static int draw_contacts() {
	if (!(cfg.contact>0.f) || cfg.mode==Mode::Fast || fx.models.empty()) return 0;
	constexpr int size=256;
	try {
		if (!fx.contact_prog) fx.contact_prog=glu::program(shader::contactVS,shader::contactFS);
		if (!fx.contacts.fbo) fx.contacts.create(4*size,2*size);
	} catch (const std::exception &e) {
		fprintf(stderr,"[relit] contact shadows disabled: %s\\n",e.what());
		fx.contacts.release();
		cfg.contact=0;
		return 0;
	}
	fx.contacts.bind();
	const GLfloat zero[4]={};
	gl.clear(GL_COLOR,0,zero);
	glEnable(GL_BLEND);
	gl.equation(GL_MAX);
	Program contact(fx.contact_prog);
	int n=int(std::min<size_t>(fx.models.size(),8));
	for (int i=0;i<n;++i) {
		glViewport((i%4)*size,(i/4)*size,size,size);
		glUniform3fv(contact.at("origin"),1,fx.models[size_t(i)]->pose_origin().data());
		fx.models[size_t(i)]->draw_flat();
	}
	gl.equation(GL_FUNC_ADD);
	glDisable(GL_BLEND);
	glBindVertexArray(fx.vao);
	return n;
}

void set_player_view(bool eligible, bool practice, unsigned step_ms, bool desert, bool power_plant) {
	cfg.power_plant=power_plant;
	cfg.desert=desert;
	fx.elapsed=std::min(100u,step_ms)*.001f;
	cfg.practice=practice;
	cfg.geometry_view = eligible && drawing && cfg.mode==Mode::Quality && !cfg.ids;
	cfg.player_view = cfg.geometry_view && !cfg.debug;
}
bool full_arena_detail() { return drawing && cfg.player_view && cfg.detail; }
bool tag_practice_projectile() {
	return drawing && practice_projectile_enabled();
}
float plant_fence() { return drawing && cfg.player_view && cfg.lens>0.f ? cfg.fence : 0.f; }
void note_plant_floor() {
	if (!drawing || !cfg.player_view || !render::g_reflections_enabled ||
	    cfg.plant<=0.f || cfg.lens<=0.f || !fx.scratch[0].fbo) return;
	fx.have_plant = true;
}
bool tag_city_deck() {
	if (!drawing || !cfg.player_view || cfg.deck<=0.f || !fx.deck_finish || !render::g_reflections_enabled) return false;
	fx.have_deck = true;
	return true;
}

bool begin_fighter_source() {
	const bool painted = cfg.paint_specular>0.f && fx.scene.paint && render::g_reflections_enabled;
	if (!fx.source_lens || !fx.scene.emission || !cfg.player_view || cfg.lens<=0.f ||
	    (cfg.source<=0.f && !painted) || !fx.scratch[0].fbo) return false;
	if (std::none_of(fx.models.begin(),fx.models.end(),[](auto *m){return m->has_specular();})) return false;
	drawing = robot = false;
	return true;
}

void resolve(const float *projection,const float *view,const float *eye,const render::ArenaRenderer &arena,
             unsigned source,ViewIdentity identity) {
	drawing = robot = false;
	gpu.mark(1);
	write_effects(true);
	write_focus(true);
	reset_filter();
	write_surface(true);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_BLEND);
	glBindVertexArray(fx.vao);
	if (fx.samples>1) {
		fx.scene.bind();
		Program s(fx.resolve);
		s.texture("colourMS",0,fx.ms.colour,GL_TEXTURE_2D_MULTISAMPLE);
		s.texture("surfaceMS",1,fx.ms.surface,GL_TEXTURE_2D_MULTISAMPLE);
		s.texture("emissionMS",2,fx.ms.emission,GL_TEXTURE_2D_MULTISAMPLE);
		s.texture("focusMS",3,fx.ms.focus ? fx.ms.focus : fx.ms.surface,GL_TEXTURE_2D_MULTISAMPLE);
		s.set("hasFocus",int(fx.ms.focus!=0));
		s.texture("paintMS",4,fx.ms.paint ? fx.ms.paint : fx.ms.surface,GL_TEXTURE_2D_MULTISAMPLE);
		s.set("hasPaint",int(fx.ms.paint!=0));
		s.set("sampleCount",fx.samples);
		s.draw();
	}
	const int w = fx.scene.w, h = fx.scene.h;
	const float to_world[] = {view[0],view[4],view[8],view[1],view[5],view[9],view[2],view[6],view[10]};
	MotionFrame previous_view;
	bool continuous=false;
	const bool motion=prepare_camera_motion(identity,projection,view,eye,previous_view,continuous);
	const auto wakes=projectile_wakes(continuous);
	gpu.mark(2);
	const int count=draw_contacts();
	fx.lit.bind();
	Program shade(fx.shade);
	shade.texture("scene",0,fx.scene.colour);
	shade.texture("surface",1,fx.scene.surface);
	shade.texture("radiance",2,render::environment_map(),GL_TEXTURE_CUBE_MAP);
	shade.set("nCasters",count);
	shade.set("contactStrength",cfg.contact);
	shade.texture("silhouettes",4,count ? fx.contacts.colour : fx.scene.surface);
	if (count) {
		std::array<std::array<float,3>,8> origins{};
		for (int i=0;i<count;++i) origins[size_t(i)]=fx.models[size_t(i)]->pose_origin();
		glUniform3fv(shade.at("caster"),count,origins.front().data());
	}
	shade.set("hasCube",int(render::environment_map()!=0));
	shade.set("quality",int(cfg.mode!=Mode::Fast));
	shade.set("reflections",int(render::g_reflections_enabled));
	shade.set("debugView",cfg.debug);
	shade.set("paintAmount",cfg.paint);
	shade.set("coatStrength",cfg.player_view ? cfg.coat : 0.f);
	shade.set("armorReflections",cfg.player_view && fx.scene.emission ? cfg.armor_reflections : 0.f);
	fx.rays.bind(shade,arena,fx.models,fx.frame,cfg.geometry_rays && cfg.geometry_view &&
	             render::g_reflections_enabled && (cfg.player_view || cfg.debug==4 || cfg.debug>=9));
	shade.texture("paintMask",6,fx.scene.paint ? fx.scene.paint : fx.scene.surface);
	shade.set("hasPaintMask",int(fx.scene.paint && cfg.use_authored_coat));
	shade.set("hasArmorPaint",int(fx.scene.paint!=0));
	shade.set("optics",int(cfg.player_view && cfg.lens>0.f && fx.scratch[0].fbo));
	shade.set("focal",projection[0],projection[5]);
	shade.set("pixel",1.0f/w,1.0f/h);
	glUniformMatrix3fv(shade.at("toWorld"),1,GL_FALSE,to_world);
	glUniform3fv(shade.at("camera"),1,eye);
	set_lights(shade,eye);
	shade.set("nBolts",fx.projectile_count);
	shade.texture("boltSource",5,fx.scene.emission ? fx.scene.emission : fx.scene.colour);
	shade.set("separateBolt",int(fx.scene.emission!=0));
	if (fx.projectile_count) {
		glUniform4fv(shade.at("bolt"),fx.projectile_count,fx.projectile_lights.front().data());
		if (cfg.verbose && std::getenv("OPENBG_RELIT_LIGHTS")) {
			const auto &p=fx.projectile_lights[0];
			fprintf(stderr,"[projectile %d] %d at %.2f %.2f %.2f\n",fx.frame,fx.projectile_count,p[0],p[1],p[2]);
		}
	}
	shade.draw();
	gpu.mark(3);
	const Buffer *in=&fx.lit;
	Program down(fx.down);
	down.texture("focusMask",1,fx.scene.focus ? fx.scene.focus : fx.scene.surface);
	down.set("skyline",int(fx.scene.focus!=0));
	down.texture("citySurface",2,fx.scene.surface);
	down.set("practiceLamps",cfg.practice && cfg.player_view ? cfg.lighting : 0.f);
	down.set("cityLight",fx.scene.focus && !cfg.ids ? cfg.city : 0.f);
	down.set("focal",projection[0],projection[5]);
	glUniformMatrix3fv(down.at("toWorld"),1,GL_FALSE,to_world);
	glUniform3fv(down.at("camera"),1,eye);
	for (const auto &b : fx.bloom) {
		if (&b==&fx.bloom[4] && !(cfg.player_view && cfg.lighting>0)) break;
		b.bind();
		down.texture("image",0,in->colour);
		down.set("first",int(in==&fx.lit));
		down.set("texel",1.0f/in->w,1.0f/in->h);
		down.draw();
		in=&b;
	}
	glBindFramebuffer(GL_FRAMEBUFFER,GLuint(fx.destination));
	glViewport(0,0,w,h);
	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_ALWAYS);
	gpu.mark(4);
	const bool grade=cfg.player_view && cfg.grade>0.f && fx.graded_finish;
	const bool lens=cfg.player_view && cfg.lens>0.f && fx.scratch[0].fbo;
	if (!lens) fx.optics_history.valid=false;
	if (lens) {
		glDisable(GL_DEPTH_TEST);
		fx.scratch[0].bind();
	}
	Program finish(fx.have_deck ? fx.deck_finish : grade ? fx.graded_finish : fx.finish);
	finish.texture("lighting",0,fx.lit.colour);
	finish.texture("surface",1,fx.scene.surface);
	finish.texture("blur0",2,fx.bloom[0].colour);
	finish.texture("blur1",3,fx.bloom[1].colour);
	finish.texture("blur2",4,fx.bloom[2].colour);
	finish.texture("blur3",5,fx.bloom[3].colour);
	finish.texture("authored",6,fx.scene.colour);
	finish.texture("emission",7,fx.scene.emission ? fx.scene.emission : fx.scene.colour);
	finish.set("hasEmission",int(fx.scene.emission!=0));
	finish.set("effectAmount",cfg.effect);
	finish.set("referenceGrade",grade ? cfg.grade : 0.f);
	if (fx.have_deck) {
		finish.set("deckStrength",cfg.deck);
		finish.set("hasSkyline",int(fx.scene.focus!=0 && !cfg.ids));
		finish.set("deckFocal",projection[0],projection[5]);
		glUniformMatrix3fv(finish.at("deckToWorld"),1,GL_FALSE,to_world);
		glUniform3fv(finish.at("deckEye"),1,eye);
	}
	finish.texture("focusMask",8,fx.scene.focus ? fx.scene.focus : fx.scene.surface);
	finish.texture("farColour",9,fx.scene.focus ? fx.bloom[0].far_colour : fx.lit.colour);
	if (fx.scene.focus) glGenerateMipmap(GL_TEXTURE_2D);
	finish.set("dof",!cfg.ids && fx.scene.focus ? cfg.dof : 0.f);
	finish.set("pixel",1.0f/w,1.0f/h);
	finish.set("projDepth",projection[10],projection[14]);
	finish.set("debugView",cfg.debug);
	finish.set("singleSample",int(fx.samples==1));
	finish.set("bloom",cfg.bloom);
	finish.texture("blur4",10,fx.bloom[4].colour);
	finish.texture("blur5",11,fx.bloom[5].colour);
	finish.texture("blur6",12,fx.bloom[6].colour);
	finish.set("diffusion",cfg.player_view ? cfg.lighting : 0.f);
	finish.set("trainingRoom",int(cfg.practice));
	finish.set("exposure",cfg.exposure);
	finish.set("ceiling",1.0f);
	finish.set("nativeLens",int(lens));
	finish.draw();
	if (lens) {
		optics::Frame frame{
		    .width = w,
		    .height = h,
		    // The composition above no longer needs the lit buffer. Borrow it
		    // for the optical result when the camera pass will present it.
		    .destination = motion ? fx.lit.fbo : GLuint(fx.destination),
		    .programs = fx.lens,
		    .surface = fx.scene.surface,
		    .emission = fx.scene.emission,
		    .authored = fx.scene.colour,
		    .focus = fx.scene.focus,
		    .source = fx.source_lens ? source : 0,
		    .source_program = fx.source_lens,
		    .fighter_paint = cfg.source<=0.f ? fx.scene.paint : 0,
		    .surface_tags = fx.scene.paint,
		    .projection_depth = {projection[10], projection[14]},
		    .focal = {projection[0], projection[5]},
		    .to_world = to_world,
		    .eye = eye,
		    .strength = cfg.lens,
		    .veil = cfg.veil,
		    .seconds = fx.elapsed,
		    .fighter_strength = cfg.source>0.f ? cfg.source : cfg.paint_specular,
		    .pyramid = fx.have_deck ? cfg.deck*cfg.pyramid : 0.f,
		    .plant = fx.have_plant ? cfg.plant : 0.f,
		    .haze = cfg.desert ? cfg.haze : 0.f,
		    .trim = cfg.desert ? cfg.trim : 0.f,
		    .seams = cfg.desert ? cfg.seams : 0.f,
		    .wakes = wakes,
		};
		auto target = [](const Buffer &b) { return optics::Target{b.fbo, b.colour, b.w, b.h}; };
		for (size_t i=0;i<frame.scratch.size();++i) frame.scratch[i] = target(fx.scratch[i]);
		for (size_t i=0;i<frame.blur.size();++i) frame.blur[i] = target(fx.bloom[i]);
		for (size_t i=0;i<frame.meter.size();++i)
			for (size_t j=0;j<frame.meter[i].size();++j) frame.meter[i][j] = target(fx.meter[i][j]);
		optics::draw(frame, fx.optics_history);
		if (motion) draw_camera_motion(previous_view,projection,to_world,eye);
	}
	gpu.mark(5);
	glDepthFunc(GL_LESS);
	glActiveTexture(GL_TEXTURE0);
	if (cfg.verbose && (fx.frame<=2 || fx.frame%250==0)) {
		if (GLenum err = glGetError()) fprintf(stderr,"[relit] GL error 0x%x at frame %d\n",err,fx.frame);
	}
}
// Optional numeric companion to a requested verification screenshot.
// Only the final, resolved surface is read. No readback during normal play.
void capture_surface(const char *path,int w,int h) {
	if (!std::getenv("OPENBG_CAPTURE_DEPTH") || cfg.mode==Mode::Classic || !fx.scene.surface ||
	    fx.scene.w!=w || fx.scene.h!=h || w<1 || h<1) return;
	GLint saved=0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D,&saved);
	std::vector<float> packed(size_t(w)*h*4), row(w);
	auto capture=[&](GLuint id,const char *suffix,int channel=-1) {
		if (!id) return;
		glBindTexture(GL_TEXTURE_2D,id);
		glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,packed.data());
		FILE *out=std::fopen((std::string(path)+suffix).c_str(),"wb");
		if (!out) return;
		for (int y=h-1;y>=0;--y) {
			for (int x=0;x<w;++x) {
				const auto *p=packed.data()+4*(size_t(y)*w+x);
				row[x]=channel>=0 ? p[channel] : std::max(p[0],std::max(p[1],p[2]));
			}
			std::fwrite(row.data(),sizeof(float),w,out);
		}
		std::fclose(out);
	};
	capture(fx.scene.surface,".z.f32",3);
	capture(fx.scene.emission,".effect.f32");
	capture(fx.scene.paint,".paint.f32",0);
	if (getenv("OPENBG_CAPTURE_MATERIAL")) capture(fx.scene.paint,".gold.f32",1);
	capture(fx.scene.focus,cfg.ids ? ".layer.f32" : ".protect.f32",0);
	glBindTexture(GL_TEXTURE_2D,GLuint(saved));
}

void shutdown() {
	gpu.shutdown();
	fx.release();
	fx.rays.arena.release();
	fx.rays.fighters.release();
	fx.rays.emission.release();
	if (fx.rays.material_atlas) glDeleteTextures(1,&fx.rays.material_atlas);
	if (fx.sampler) gl.deleteSamplers(1,&fx.sampler);
	if (fx.cube_sampler) gl.deleteSamplers(1,&fx.cube_sampler);
	for (auto p : {fx.shade, fx.resolve, fx.down, fx.finish, fx.contact_prog, fx.graded_finish, fx.deck_finish, fx.motion_prog}) if (p) gl.deleteProgram(p);
	if (fx.source_lens) gl.deleteProgram(fx.source_lens);
	for (GLuint id : fx.lens) if (id) gl.deleteProgram(id);
	if (fx.vao) glDeleteVertexArrays(1,&fx.vao);
	fx = {};
}
}  // namespace relit
