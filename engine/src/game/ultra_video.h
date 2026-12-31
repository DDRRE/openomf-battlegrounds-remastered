#pragma once

#include <array>
#include <cstddef>

namespace game {

enum class VideoPipeline { Classic, Ultra, Fast };
enum class UltraPage { Optics, Armor, Lighting, Arenas };
enum class UltraUnit { Percent, Degrees, Number, Switch };
enum class UltraSetting { Lens, Bloom, Glow, Grade, Exposure, Motion, Fov, Paint, Coat, Authored, Specular, Reflections, Geometry, Source, Lights, Contact, Effects, Projectile, Fire, Arctic, Detail, CityLights, Dof, Deck, Pyramid, Fence, Ring, Haze, Trim, Seams, Count };

struct UltraControl {
	const char *key;
	const char *label;
	UltraPage page;
	float lo, hi;
	UltraUnit unit;
};
inline constexpr auto ultra_count = static_cast<std::size_t>(UltraSetting::Count);
inline constexpr std::array<UltraControl, ultra_count> ultra_controls{{
	{"Native optics", "Native optics", UltraPage::Optics, 0.f, 1.f, UltraUnit::Percent},
	{"Optical bloom", "Optical bloom", UltraPage::Optics, 0.f, 1.f, UltraUnit::Percent},
	{"Glow strength", "Glow strength", UltraPage::Optics, 0.f, 1.f, UltraUnit::Percent},
	{"2022 color grade", "Post-processing shaders", UltraPage::Optics, 0.f, 1.f, UltraUnit::Percent},
	{"Exposure", "Exposure", UltraPage::Optics, 0.4f, 2.4f, UltraUnit::Percent},
	{"Camera motion blur", "Camera motion blur", UltraPage::Optics, 0.f, 1.f, UltraUnit::Percent},
	{"Camera FOV", "Camera FOV", UltraPage::Optics, 60.f, 100.f, UltraUnit::Degrees},
	{"Metallic paint", "Metallic paint", UltraPage::Armor, 0.f, 1.f, UltraUnit::Percent},
	{"Layered coat", "Layered coat", UltraPage::Armor, 0.f, 1.f, UltraUnit::Percent},
	{"Paint masks", "Paint masks", UltraPage::Armor, 0.f, 1.f, UltraUnit::Switch},
	{"Paint highlights", "Paint highlights", UltraPage::Armor, 0.f, 1.f, UltraUnit::Percent},
	{"Armor reflections", "Armor reflections", UltraPage::Armor, 0.f, 1.f, UltraUnit::Percent},
	{"Geometry reflections", "Geometry reflections", UltraPage::Armor, 0.f, 1.f, UltraUnit::Switch},
	{"Fighter lighting", "Fighter lighting", UltraPage::Armor, 0.f, 1.f, UltraUnit::Percent},
	{"Arena lighting", "Arena lighting", UltraPage::Lighting, 0.f, 1.f, UltraUnit::Percent},
	{"Contact shadows", "Contact shadows", UltraPage::Lighting, 0.f, 1.f, UltraUnit::Percent},
	{"Particle lighting", "Particle lighting", UltraPage::Lighting, 0.f, 1.f, UltraUnit::Percent},
	{"Projectile lighting", "Projectile lighting", UltraPage::Lighting, 0.f, 1.f, UltraUnit::Percent},
	{"Pyros fire color", "Pyros fire color", UltraPage::Lighting, 0.f, 1.f, UltraUnit::Percent},
	{"Iceberg ice and weather", "Iceberg ice and weather", UltraPage::Lighting, 0.f, 1.f, UltraUnit::Switch},
	{"Arena texture detail", "Arena texture detail", UltraPage::Lighting, 0.f, 1.f, UltraUnit::Switch},
	{"Neo Vegas signs", "Sign lighting", UltraPage::Arenas, 0.f, 2.f, UltraUnit::Percent},
	{"Neo Vegas depth of field", "Depth of field", UltraPage::Arenas, 0.f, 4.f, UltraUnit::Percent},
	{"Neo Vegas wet deck", "Wet deck", UltraPage::Arenas, 0.f, 2.f, UltraUnit::Percent},
	{"Neo Vegas pyramid reflection", "Pyramid reflection", UltraPage::Arenas, 0.f, 1.f, UltraUnit::Percent},
	{"Power Plant rails", "Power Plant rails", UltraPage::Arenas, 0.f, 1.f, UltraUnit::Percent},
	{"Power Plant ring reflection", "Power Plant ring", UltraPage::Arenas, 0.f, 1.f, UltraUnit::Percent},
	{"Desert distance haze", "Desert haze", UltraPage::Arenas, 0.f, 1.f, UltraUnit::Percent},
	{"Desert stone highlights", "Desert stone light", UltraPage::Arenas, 0.f, 1.f, UltraUnit::Percent},
	{"Desert floor seams", "Desert floor seams", UltraPage::Arenas, 0.f, 1.f, UltraUnit::Percent},
}};

struct UltraVideo {
	VideoPipeline pipeline = VideoPipeline::Classic;
	std::array<float, ultra_count> values{};
	bool operator==(const UltraVideo &) const = default;
	float &operator[](UltraSetting i) { return values[static_cast<std::size_t>(i)]; }
	float operator[](UltraSetting i) const { return values[static_cast<std::size_t>(i)]; }
};

}  // namespace game
