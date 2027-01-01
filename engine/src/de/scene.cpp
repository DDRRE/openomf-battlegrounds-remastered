#include <atomic>
#include <optional>
#include <span>
#include "de/scene.h"

#include "de/lighting.h"
#include "de/value.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <tuple>
#include <fstream>
#include <functional>
#include <string_view>

namespace de {

namespace {

std::vector<uint8_t> read_file(const std::filesystem::path &p) {
	std::ifstream f(p, std::ios::binary);
	return {std::istreambuf_iterator<char>(f), {}};
}

std::array<uint8_t, 16> key(const Guid &g) {
	std::array<uint8_t, 16> k;
	memcpy(k.data(), g.bytes, 16);
	return k;
}

bool contains_ci(const std::string &s, const char *needle) {
	std::string a = s, b = needle;
	for (auto &ch : a) {
		ch = char(tolower(ch));
	}
	for (auto &ch : b) {
		ch = char(tolower(ch));
	}
	return a.find(b) != std::string::npos;
}

bool is_actor_class(const std::string &path) { return path == "Actor" || path.rfind("Actor\\", 0) == 0; }

// References chunk list after the DE_CObject chunk: BOOL-terminated references.
std::vector<Reference> actor_components(const ObjectsFile::ObjectData &d) {
	std::vector<Reference> out;
	if (d.references.empty()) {
		return out;
	}
	Contents c(d.references);
	Chunk obj = begin_chunk(c);
	c.seek(obj.end);
	if (c.remaining() == 0) {
		return out;
	}
	Chunk act = begin_chunk(c);
	if (act.version >= 1 && act.version <= 3) {
		while (c.pos() < act.end && c.boolean()) {
			out.push_back(Reference::read(c));
		}
	}
	return out;
}

std::vector<Reference> texture_images(const ObjectsFile::ObjectData &d) {
	std::vector<Reference> out;
	if (d.references.empty()) {
		return out;
	}
	Contents c(d.references);
	Chunk obj = begin_chunk(c);
	c.seek(obj.end);
	if (c.remaining() == 0) {
		return out;
	}
	Chunk tm = begin_chunk(c);
	if (tm.version == 1 || tm.version == 2) {
		int32_t n = c.i32();
		for (int32_t i = 0; i < n && c.pos() < tm.end; ++i) {
			out.push_back(Reference::read(c));
		}
	}
	return out;
}

}  // namespace

MultiStageInfo read_multistage(const ObjectsFile::ObjectData &d) {
	MultiStageInfo out;
	if (d.references.empty()) return out;
	try {
		Contents c(d.references);
		for (int skip = 0; skip < 2; ++skip) {  // DE_CObject, DE_CTextureProcess
			Chunk ch = begin_chunk(c);
			c.seek(ch.end);
			if (c.remaining() == 0) return out;
		}
		Chunk ms = begin_chunk(c);
		out.version = ms.version;
		if (ms.version < 1 || ms.version > 8) return out;
		auto mode_of = [](const std::string &name) {
			return name == "Add" ? 1 : name == "Modulate" ? 2 : name == "AddToLightMap" ? 3 : name == "SemiTranslucent" ? 4 : 0;
		};
		auto read_name = [&]() {
			uint32_t len = c.u32();
			auto b = c.bytes(len);
			std::string name(b.begin(), b.end());
			while (!name.empty() && name.back() == 0) name.pop_back();
			return name;
		};
		int32_t n = c.i32();
		if (ms.version < 4) {
			// v1: [manager][mode name][RGBA]; v2/v3 are not in the shipped data.
			for (int32_t i = 0; i < n && c.pos() < ms.end && ms.version == 1; ++i) {
				StageInfo st;
				st.manager = Reference::read(c);
				st.mode = mode_of(read_name());
				for (float &v : st.colour) v = c.f32();
				out.stages.push_back(st);
			}
			return out;
		}
		for (int32_t i = 0; i < n && c.pos() < ms.end; ++i) {
			StageInfo st;
			st.manager = Reference::read(c);
			if (c.boolean()) {
				st.colour_value = Reference::read(c);
			} else {
				for (float &v : st.colour) v = c.f32();
			}
			if (ms.version == 4) {
				st.mode = mode_of(read_name());
			} else {
				st.mode = c.i32();
			}
			st.flag_2c = c.boolean();
			out.first_marked = c.i32();
			if (ms.version >= 6) st.flag_30 = c.boolean();
			if (ms.version == 7) c.boolean();
			if (ms.version == 8) st.disabled = c.boolean();
			out.stages.push_back(st);
		}
	} catch (const std::exception &) {
	}
	return out;
}

namespace {

uint32_t u16_at(std::span<const uint8_t> d, size_t o) {
	return o <= d.size() && d.size() - o >= 2 ? uint32_t(d[o] | d[o + 1] << 8) : 0;
}

uint32_t u32_at(std::span<const uint8_t> d, size_t o) {
	return o <= d.size() && d.size() - o >= 4 ? uint32_t(d[o] | d[o + 1] << 8 | d[o + 2] << 16 | uint32_t(d[o + 3]) << 24) : 0;
}

std::vector<std::span<const uint8_t>> pe_resources(std::span<const uint8_t> d, std::string_view type_name,
                                                  uint32_t type_id = 0, std::optional<uint32_t> resource_id = {}) {
	std::vector<std::span<const uint8_t>> out;
	auto u16 = [&](size_t o) { return u16_at(d, o); };
	auto u32 = [&](size_t o) { return u32_at(d, o); };
	if (d.size() < 0x40 || d[0] != 'M' || d[1] != 'Z') return out;
	size_t pe = u32(0x3c);
	if (pe > d.size() - 24 || u32(pe) != 0x4550) return out;
	uint32_t nsec = u16(pe + 6), opt = u16(pe + 20);
	size_t sec = pe + 24 + opt;
	if (opt < 120 || sec > d.size() || nsec > (d.size() - sec) / 40 || u16(pe + 24) != 0x10b) return out;
	uint32_t rsrc = u32(pe + 24 + 96 + 2 * 8), resource_bytes = u32(pe + 24 + 96 + 2 * 8 + 4);
	auto offset = [&](uint32_t rva, size_t size) -> size_t {
		for (uint32_t i = 0; i < nsec; ++i) {
			size_t h = sec + i * 40;
			uint32_t va = u32(h + 12), rs = u32(h + 16), ro = u32(h + 20);
			if (rva < va || rva - va >= rs || size > rs - (rva - va)) continue;
			size_t delta = rva - va;
			if (ro <= d.size() && delta <= d.size() - ro && size <= d.size() - ro - delta)
				return size_t(ro) + delta;
		}
		return 0;
	};
	size_t base = offset(rsrc, resource_bytes);
	if (!rsrc || !base || resource_bytes < 16) return out;
	auto within = [&](size_t o, size_t n) { return o <= resource_bytes && n <= resource_bytes - o; };
	constexpr uint32_t flag = 0x80000000;
	auto matches_type = [&](uint32_t id) {
		if (type_name.empty()) return id == type_id;
		if (!(id & flag)) return false;
		size_t o = id & ~flag;
		if (!within(o, 2) || u16(base + o) != type_name.size() || !within(o + 2, type_name.size() * 2)) return false;
		for (size_t i = 0; i < type_name.size(); ++i)
			if (u16(base + o + 2 + i * 2) != uint8_t(type_name[i])) return false;
		return true;
	};
	auto walk = [&](auto &self, size_t dir, int depth) -> void {
		if (!within(dir, 16)) return;
		size_t count = u16(base + dir + 12) + u16(base + dir + 14);
		size_t start = dir + 16;
		if (!within(start, count * 8)) return;
		for (size_t i = 0; i < count; ++i) {
			uint32_t id = u32(base + start + i * 8), ent = u32(base + start + i * 8 + 4);
			if (depth == 0 && !matches_type(id)) continue;
			if (depth == 1 && resource_id && id != *resource_id) continue;
			if (depth < 2) {
				if (ent & flag) self(self, ent & ~flag, depth + 1);
			} else if (!(ent & flag) && within(ent, 16)) {
				uint32_t size = u32(base + ent + 4);
				size_t o = offset(u32(base + ent), size);
				if (o && size) out.push_back(d.subspan(o, size));
			}
		}
	};
	walk(walk, 0, 0);
	return out;
}

CursorImage cursor_dib(std::span<const uint8_t> bytes) {
	if (bytes.size() < 44 || u32_at(bytes, 4) != 40 || u16_at(bytes, 16) != 1 || u32_at(bytes, 20)) return {};
	uint32_t width = u32_at(bytes, 8), height = u32_at(bytes, 12) / 2;
	uint32_t hot_x = u16_at(bytes, 0), hot_y = u16_at(bytes, 2), bpp = u16_at(bytes, 18);
	if (!width || width > 256 || !height || height > 256 || u32_at(bytes, 12) != height * 2 ||
	    hot_x >= width || hot_y >= height || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24)) return {};
	uint32_t colours = u32_at(bytes, 36);
	if (bpp < 24 && !colours) colours = 1u << bpp;
	if (colours > (bpp < 24 ? 1u << bpp : 256u)) return {};
	size_t pixels = 44 + 4 * colours;
	size_t stride = (width * bpp + 31) / 32 * 4;
	size_t mask = pixels + stride * height, mask_stride = (width + 31) / 32 * 4;
	if (mask + mask_stride * height > bytes.size()) return {};
	CursorImage out{int(width), int(height), int(hot_x), int(hot_y), std::vector<uint8_t>(width * height * 4)};
	for (uint32_t y = 0; y < height; ++y) {
		for (uint32_t x = 0; x < width; ++x) {
			size_t row = height - 1 - y;
			size_t pixel = pixels + stride * row;
			if (bpp == 24) {
				pixel += x * 3;
			} else {
				uint32_t bit = x * bpp;
				uint32_t idx = (bytes[pixel + bit / 8] >> (8 - bpp - bit % 8)) & ((1u << bpp) - 1u);
				if (idx >= colours) return {};
				pixel = 44 + idx * 4;
			}
			size_t rgba = (y * width + x) * 4;
			out.rgba[rgba] = bytes[pixel + 2];
			out.rgba[rgba + 1] = bytes[pixel + 1];
			out.rgba[rgba + 2] = bytes[pixel];
			out.rgba[rgba + 3] = bytes[mask + mask_stride * row + x / 8] & (0x80 >> (x % 8)) ? 0 : 255;
		}
	}
	return out;
}

}  // namespace

std::vector<std::vector<uint8_t>> pe_deobjects_resources(const std::vector<uint8_t> &d) {
	std::vector<std::vector<uint8_t>> out;
	for (auto bytes : pe_resources(d, "DEOBJECTS")) out.emplace_back(bytes.begin(), bytes.end());
	return out;
}

CursorImage decode_game_cursor(const std::vector<uint8_t> &module) {
	// Core's EnsureMouseCursor uses group 111 for the normal arrow on Windows NT.
	for (auto group : pe_resources(module, {}, 12, 111)) {
		if (group.size() < 6 || u16_at(group, 0) != 0 || u16_at(group, 2) != 2) continue;
		size_t count = u16_at(group, 4);
		if (count > (group.size() - 6) / 14) continue;
		for (size_t i = 0; i < count; ++i) {
			uint32_t image_id = u16_at(group, 6 + i * 14 + 12);
			for (auto bytes : pe_resources(module, {}, 1, image_id)) {
				CursorImage cursor = cursor_dib(bytes);
				if (!cursor.rgba.empty()) return cursor;
			}
		}
	}
	return {};
}

CursorImage read_game_cursor(const std::filesystem::path &data_dir) {
	return decode_game_cursor(read_file(engine_directory(data_dir) / "Core.ModuleDLL"));
}

void World::add(const std::string &stem, std::vector<uint8_t> data, bool overrides) {
	auto f = std::make_unique<ObjectsFile>(std::move(data));
	// Within a file the first object with a GUID is found (InternalFindObjectInfo's linear search).
	std::map<std::array<uint8_t, 16>, ObjectRef> own;
	for (uint32_t i = 0; i < f->objects().size(); ++i) own.emplace(key(f->objects()[i].guid), ObjectRef{f.get(), i});
	for (auto &[g, r] : own) {
		if (overrides) guids_.insert_or_assign(g, r);
		else guids_.emplace(g, r);
	}
	files_[stem] = std::move(f);
}

void World::set_file(const std::string &stem, std::vector<uint8_t> data) {
	if (auto it = files_.find(stem); it != files_.end()) {
		for (auto g = guids_.begin(); g != guids_.end();) g = g->second.file == it->second.get() ? guids_.erase(g) : std::next(g);
		files_.erase(it);
	}
	add(stem, std::move(data), true);
}

std::vector<std::filesystem::path> addon_paths() {
	std::vector<std::filesystem::path> out;
	const char *list = getenv("OPENBG_ADDONS");
#ifdef _WIN32
	const char sep = ';';
#else
	const char sep = ':';
#endif
	for (std::string s = list ? list : ""; !s.empty();) {
		size_t q = s.find(sep);
		std::string item = s.substr(0, q);
		if (!item.empty()) out.emplace_back(item);
		s = q == std::string::npos ? "" : s.substr(q + 1);
	}
	return out;
}

World::World(const std::filesystem::path &dir) : World(dir, nullptr) {}

World::World(const std::filesystem::path &dir, const std::function<bool(const std::string &stem)> &keep) : dir_(dir) {
	static std::atomic<uint64_t> serials{0};
	serial_ = ++serials;
	// The file agents in NTFS's order (names upper-cased; FINDINGS 192), whatever this file
	// system lists: DE_CTransferAgent::FindMasterObject(GUID) asks the last agent first.
	std::vector<std::pair<std::string, std::filesystem::path>> paths;
	for (auto &e : std::filesystem::directory_iterator(dir)) {
		if (e.path().extension() != ".DEObjects") continue;
		if (keep && !keep(e.path().stem().string())) continue;
		std::string upper = e.path().filename().string();
		for (char &ch : upper) ch = char(toupper(uint8_t(ch)));
		paths.emplace_back(upper, e.path());
	}
	std::sort(paths.begin(), paths.end());
	// Add-ons after the game's own files, in the order given: a later one wins a GUID clash.
	for (const auto &p : addon_paths()) paths.emplace_back(std::string(), p);
	for (auto &[upper, p] : paths) add(p.stem().string(), read_file(p), true);
	// The objects files built into the engine modules, named after their master object
	// (COREMeshes, COREImages).
	auto engine = engine_directory(dir);
	if (std::filesystem::exists(engine / "Core.ModuleDLL")) {
		for (auto &res : pe_deobjects_resources(read_file(engine / "Core.ModuleDLL"))) {
			try {
				ObjectsFile probe(res);
				std::string stem = probe.master().name;
				if (!stem.empty() && !files_.count(stem)) add(stem, std::move(res), false);
			} catch (const std::exception &) {
			}
		}
	}
}

const ObjectsFile *World::file(const std::string &stem) const {
	auto it = files_.find(stem);
	return it == files_.end() ? nullptr : it->second.get();
}

ObjectRef World::by_guid(const Guid &g) const {
	auto it = guids_.find(key(g));
	return it == guids_.end() ? ObjectRef{} : it->second;
}

ObjectRef World::resolve(const ObjectsFile &from, const Reference &r) const {
	if (r.kind == Reference::kLocal && r.index < from.objects().size()) {
		return {&from, r.index};
	}
	if (r.kind == Reference::kExternal && r.index < from.guid_pool().size()) {
		return by_guid(from.guid_pool()[r.index]);
	}
	return {};
}

Transform Transform::then(const Transform &l) const {
	Transform out;
	// Child axes expressed in this (parent) frame: row_i' = sum_k l.r[i][k] * parent.row_k
	for (int i = 0; i < 3; ++i) {
		for (int j = 0; j < 3; ++j) {
			out.r[i * 3 + j] = l.r[i * 3 + 0] * r[0 * 3 + j] + l.r[i * 3 + 1] * r[1 * 3 + j] + l.r[i * 3 + 2] * r[2 * 3 + j];
		}
	}
	out.t = apply(l.t);
	return out;
}

const Layer *Material::base() const {
	for (auto &l : layers) {
		if (!l.lightmap && !l.reflection && l.image && !l.uvs.empty()) {
			return &l;
		}
	}
	return nullptr;
}

const Layer *Material::light() const {
	for (auto &l : layers) {
		if (l.lightmap && l.image && !l.uvs.empty()) {
			return &l;
		}
	}
	return nullptr;
}

Transform place_under(const Transform &pw, const Transform &local, bool inherit_position, bool inherit_rotation) {
	if (inherit_position && inherit_rotation) return pw.then(local);
	Transform t = inherit_rotation ? Transform{pw.r, {0, 0, 0}}.then(local) : local;
	if (inherit_position) t.t = {t.t[0] + pw.t[0], t.t[1] + pw.t[1], t.t[2] + pw.t[2]};
	return t;
}

Transform ActorInfo::placed(const Transform &parent_world) const { return place_under(parent_world, local, inherit_position, inherit_rotation); }

ActorInfo read_actor(const ObjectsFile &f, const ObjectInfo &o) {
	Contents c(f.object_data(o).contents);
	Chunk ch = begin_chunk(c);
	if (ch.version < 2 || ch.version > 7) {
		throw FormatError("Actor: unsupported version " + std::to_string(ch.version));
	}
	ActorInfo a;
	auto name = c.block();
	a.name.assign(name.begin(), name.end());
	while (!a.name.empty() && a.name.back() == 0) {
		a.name.pop_back();
	}
	for (auto &v : a.local.t) {
		v = c.f32();
	}
	for (auto &v : a.local.r) {
		v = c.f32();
	}
	for (int k = 0; k < 4; ++k) {
		bool b = c.boolean();
		if (k == 0) a.inherit_position = b;
		if (k == 1) a.inherit_rotation = b;
		if (k == 3) a.rendered = b;
	}
	if (ch.version >= 4) {
		a.position_mode = c.i32();
		if (ch.version >= 5) a.flags = c.u32();
	}
	return a;
}

namespace {

std::shared_ptr<FloatValue> child_value(const World &w, const ObjectRef &parent, const std::string &name) {
	for (uint32_t c : ObjectsFile::children(parent.file->object_links(parent.info()))) {
		const ObjectInfo &o = parent.file->objects()[c];
		if (o.name == name && o.class_path.rfind("Value\\FLOAT", 0) == 0) return std::make_shared<FloatValue>(read_float_value(w, {parent.file, c}));
	}
	return nullptr;
}

std::shared_ptr<ScaleModifier> read_scale_modifier(const World &w, const ObjectRef &r) {
	auto m = std::make_shared<ScaleModifier>();
	const float defaults[9] = {1, 1, 1, 0, 0, 0, 0, 0, 0};
	try {
		auto d = r.file->object_data(r.info());
		Contents c(d.contents);
		Chunk ch = begin_chunk(c);
		if (ch.version != 1 && ch.version != 2) return nullptr;
		c.bytes(c.u32());
		const int n = ch.version == 2 ? 9 : 3;
		if (ch.version == 2) m->dynamic = c.boolean();
		for (int i = 0; i < n; ++i) m->v[i] = std::make_shared<FloatValue>(read_embedded_float(c));
		if (ch.version == 1) m->dynamic = c.boolean();
		for (int i = n; i < 9; ++i) m->v[i] = std::make_shared<FloatValue>(), m->v[i]->value = defaults[i];
		Contents rc(d.references);
		Chunk obj = begin_chunk(rc);
		rc.seek(obj.end);
		if (rc.remaining() > 1) {
			Chunk rs = begin_chunk(rc);
			if (rs.version == ch.version) {
				for (int i = 0; i < n && rc.pos() < rs.end; ++i) {
					if (ObjectRef v = read_advanced_reference(w, *r.file, rc)) m->v[i] = std::make_shared<FloatValue>(read_float_value(w, v));
				}
			}
		}
	} catch (const std::exception &) {
		return nullptr;
	}
	return m;
}

}  // namespace

std::array<float, 4> ScaleModifier::uv(const LiveFloat &live) const {
	auto at = [&](int i) { return v[i] ? v[i]->eval(0, live) : 0.0f; };
	return {at(0), at(1), at(6), at(7)};
}

std::array<float, 3> ScaleModifier::scale(const LiveFloat &live) const {
	auto at = [&](int i) { return v[i] ? v[i]->eval(0, live) : 1.0f; };
	return {at(0), at(1), at(2)};
}

std::vector<std::shared_ptr<ScaleModifier>> mesh_modifiers(const World &w, const ObjectRef &mesh) {
	std::vector<std::shared_ptr<ScaleModifier>> out;
	for (auto &ref : actor_components(mesh.file->object_data(mesh.info()))) {
		ObjectRef m = w.resolve(*mesh.file, ref);
		if (!m || m.info().class_path != "ScaleModifier") continue;
		if (auto sm = read_scale_modifier(w, m)) out.push_back(sm);
	}
	return out;
}

std::vector<Material> read_materials(const World &w, const ObjectRef &mesh) {
	std::vector<Material> out;
	auto layer_of = [&](const ObjectRef &tm) {
		Layer layer;
		layer.name = tm.info().name;
		layer.manager = tm;
		layer.environment = tm.info().class_path == "TextureManager\\Reflection";
		layer.reflection = layer.environment || contains_ci(layer.name, "reflection");
		layer.lightmap = contains_ci(layer.name, "lightmap");
		layer.uvs = read_texture_uvs(*tm.file, tm.info());
		layer.corner_colours = read_corner_colours(*tm.file, tm.index);
		if (layer.corner_colours.size() != layer.uvs.size() * 3) layer.corner_colours.clear();
		layer.specular = child_float(w, tm, "SpecularFactor").value_or(1);
		layer.never_disable = child_bool(tm, "NeverDisable");
		for (auto &ref : texture_images(tm.file->object_data(tm.info()))) {
			ObjectRef img = w.resolve(*tm.file, ref);
			if (img && img.info().class_path == "ScaleModifier") {
				if (auto m = read_scale_modifier(w, img)) layer.modifiers.push_back(m);
				continue;
			}
			if (img && img.info().class_path == "Image\\CubeEnvironment" && !layer.cube) layer.cube = img;
			bool flat = img && (img.info().class_path == "Image\\Standard" || img.info().class_path == "Image\\AVI");
			if (flat && !layer.image) layer.image = img;
		}
		if (layer.image) {
			for (uint32_t c : ObjectsFile::children(layer.image.file->object_links(layer.image.info()))) {
				const ObjectInfo &o = layer.image.file->objects()[c];
				if (o.name == "Bump" && o.class_path == "Image\\Standard") {
					layer.bump = {layer.image.file, c};
					layer.bump_factor = child_value(w, layer.bump, "BumpFactor");
					layer.bump_rotate = child_value(w, layer.bump, "RotateValue");
					if (!layer.bump_factor && !layer.bump_rotate) layer.bump = {};
					break;
				}
			}
		}
		return layer;
	};
	for (uint32_t c : ObjectsFile::children(mesh.file->object_links(mesh.info()))) {
		auto &mat = mesh.file->objects()[c];
		if (mat.class_path != "TextureProcess\\MultiStage") {
			continue;
		}
		Material m;
		m.name = mat.name;
		m.glow = child_float(w, mesh, "GlowFactor").value_or(0);
		// The stages in the order (and with the settings) of the reference stream; the texture
		// managers in tree order when it does not parse.
		MultiStageInfo ms = read_multistage(mesh.file->object_data(mat));
		for (auto &st : ms.stages) {
			ObjectRef tm = w.resolve(*mesh.file, st.manager);
			if (!tm || tm.info().class_path.rfind("TextureManager", 0) != 0) continue;
			Layer layer = layer_of(tm);
			layer.mode = st.mode;
			layer.colour = st.colour;
			// A colour Value instead (DE_CRenderMaterialElement::FlatColor: its GetValue(RGBA&),
			// which a ModulatedRGBA takes at its time member, 0; inter values at 0 too).
			if (ObjectRef v = w.resolve(*mesh.file, st.colour_value)) layer.colour = read_color_value(w, v).eval(0), layer.colour_value = true;
			layer.stacked = st.flag_2c;
			layer.disabled = st.disabled;
			m.layers.push_back(std::move(layer));
		}
		if (m.layers.empty()) {
			for (uint32_t t : ObjectsFile::children(mesh.file->object_links(mat))) {
				if (mesh.file->objects()[t].class_path.rfind("TextureManager", 0) == 0) m.layers.push_back(layer_of({mesh.file, t}));
			}
		}
		out.push_back(std::move(m));
	}
	return out;
}

std::vector<ObjectRef> actor_meshes(const World &w, const ObjectRef &actor, bool children) {
	std::vector<ObjectRef> meshes;
	const ObjectsFile &file = *actor.file;
	const auto &objs = file.objects();
	for (uint32_t c : ObjectsFile::children(file.object_links(objs[actor.index]))) {
		if (children && objs[c].class_path == "Mesh\\Standard") meshes.push_back({&file, c});
	}
	for (auto &ref : actor_components(file.object_data(objs[actor.index]))) {
		ObjectRef m = w.resolve(file, ref);
		if (m && m.info().class_path == "Mesh\\Standard") meshes.push_back(m);
	}
	return meshes;
}

std::vector<DrawItem> collect_scene(const World &w, const ObjectsFile &file) {
	const auto &objs = file.objects();
	auto parents = file.parents();
	std::vector<Transform> world(objs.size());
	std::vector<int> state(objs.size(), 0);  // 0 = todo, 1 = in progress, 2 = done
	std::function<const Transform &(uint32_t)> world_of = [&](uint32_t i) -> const Transform & {
		if (state[i] == 2) {
			return world[i];
		}
		state[i] = 1;
		Transform parent;
		if (parents[i] >= 0 && state[uint32_t(parents[i])] != 1) {
			parent = world_of(uint32_t(parents[i]));
		}
		world[i] = parent;
		if (is_actor_class(objs[i].class_path)) {
			try {
				world[i] = read_actor(file, objs[i]).placed(parent);
			} catch (const FormatError &) {
			}
		}
		state[i] = 2;
		return world[i];
	};

	auto materials_of = [&](const ObjectRef &mesh, DrawItem &item) { item.materials = read_materials(w, mesh); };
	std::vector<ActorInfo> info(objs.size());
	std::vector<bool> have(objs.size(), false);
	auto info_of = [&](uint32_t i) -> const ActorInfo * {
		if (!is_actor_class(objs[i].class_path)) return nullptr;
		if (!have[i]) {
			have[i] = true;
			try {
				info[i] = read_actor(file, objs[i]);
			} catch (const FormatError &) {
			}
		}
		return &info[i];
	};
	// Left out at this detail level: the actor or one above it.
	auto hidden = [&](uint32_t i) {
		for (int p = int(i); p >= 0; p = parents[size_t(p)]) {
			if (const ActorInfo *a = info_of(uint32_t(p)); a && !shown_at_detail(a->flags)) return true;
		}
		return false;
	};
	auto position_static = [&](uint32_t i) {
		for (int p = int(i); p >= 0; p = parents[size_t(p)]) {
			if (const ActorInfo *a = info_of(uint32_t(p)); a && a->position_mode != 0) return a->position_mode == 1;
		}
		return false;
	};

	std::vector<DrawItem> out;
	for (uint32_t i = 0; i < objs.size(); ++i) {
		if (!is_actor_class(objs[i].class_path) || hidden(i)) {
			continue;
		}
		// DE_CD3DRenderActor::GetValidActorType: an actor draws the meshes among its components
		// (+0x20); a mesh that is only a child (a mesh affector's collision shape) is not drawn.
		std::vector<ObjectRef> meshes;
		for (auto &ref : actor_components(file.object_data(objs[i]))) {
			ObjectRef m = w.resolve(file, ref);
			if (m && m.info().class_path == "Mesh\\Standard") {
				meshes.push_back(m);
			}
		}
		std::sort(meshes.begin(), meshes.end(), [](const ObjectRef &a, const ObjectRef &b) {
			return std::tie(a.file, a.index) < std::tie(b.file, b.index);
		});
		meshes.erase(std::unique(meshes.begin(), meshes.end(),
		                         [](const ObjectRef &a, const ObjectRef &b) { return a.file == b.file && a.index == b.index; }),
		             meshes.end());
		for (auto &m : meshes) {
			DrawItem item;
			item.actor = objs[i].name;
			item.actor_index = i;
			item.mesh_object = m;
			item.mesh = read_mesh(*m.file, m.info());
			if (item.mesh.faces.empty()) {
				continue;
			}
			item.world = world_of(i);
			item.position_static = position_static(i);
			materials_of(m, item);
			out.push_back(std::move(item));
		}
	}
	return out;
}

}  // namespace de
