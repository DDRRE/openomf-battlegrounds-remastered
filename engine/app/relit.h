#pragma once

// The presentation layer has no World mutator, clock or random generator.
#include <SDL.h>

namespace game { struct UltraVideo; }
namespace render { class ArenaRenderer; class FighterRenderer; }
namespace relit {
inline constexpr float stock_fight_fov = 70.5f;
struct ViewIdentity {
	const void *owner = nullptr;
	unsigned camera = 0, scene = 0;
	bool operator==(const ViewIdentity &) const = default;
};
#ifdef OPENBG_RELIT
game::UltraVideo video_options(bool recommended);
void apply_video_options(const game::UltraVideo &options);
bool begin(int w, int h, int frame, bool horizon);
bool horizon_active();
bool authored_coat();
bool arctic_materials();
float arena_light();
float pyros_fire_colour();
float projectile_spill_damping();
float plant_fence();
void note_plant_floor();
bool layer_ids();
void write_focus(bool enabled);
void set_player_view(bool eligible, bool practice, unsigned step_ms, bool desert=false, bool power_plant=false);
bool full_arena_detail();
bool tag_city_deck();
bool tag_practice_projectile();
bool begin_fighter_source();
void resolve(const float *projection, const float *view, const float *eye, const render::ArenaRenderer &arena,
             unsigned source = 0, ViewIdentity identity = {});
void shutdown();
void capture_surface(const char *path,int w,int h);
bool key(const SDL_Event &event);
void write_surface(bool enabled);
void begin_effects();
void write_effects(bool enabled,bool additive=true);
float fight_fov();
void filter(unsigned unit, unsigned texture);
void reset_filter();
void environment_filter();
void fighter(const render::FighterRenderer *model);
void projectile(unsigned actor, const float *xyz, float authored);
extern bool drawing;
extern bool robot;
void debug_messages();
#else
inline bool begin(int, int, int, bool) { return false; }
inline void set_player_view(bool,bool,unsigned,bool=false,bool=false) {}
inline bool full_arena_detail() { return false; }
inline bool tag_practice_projectile() { return false; }
inline bool begin_fighter_source() { return false; }
inline void resolve(const float *, const float *, const float *, const render::ArenaRenderer &, unsigned = 0, ViewIdentity = {}) {}
inline void shutdown() {}
inline void capture_surface(const char *,int,int) {}
inline float arena_light() { return 0.f; }
inline bool arctic_materials() { return false; }
inline float pyros_fire_colour() { return 0.f; }
inline float projectile_spill_damping() { return 1.f; }
inline float fight_fov() { return stock_fight_fov; }
inline void begin_effects() {}
inline bool key(const SDL_Event &) { return false; }
inline void fighter(const render::FighterRenderer *) {}
inline void projectile(unsigned, const float *, float) {}
inline void debug_messages() {}
#endif
}  // namespace relit
