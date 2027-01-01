// Pure computations behind natives (game/native_math.h), without game data.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "de/paint_texture_key.h"
#include "game/bone_channels.h"
#include "game/hit_effect_packet.h"
#include "game/replay.h"
#include "game/native_math.h"
#include "game/loading_links.h"

namespace {

int failures = 0;
void check(bool ok, const char *what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) ++failures;
}
bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

// A node of a synthetic actor tree for game::bone_channel.
struct Node {
	Node *parent = nullptr;
	std::vector<Node *> children;
	bool is_actor = true;
	std::string name;
	int channel = -2;
};

// The vertices order `order` visits over `count` spawns from a fresh instance, -1 where a pass ends.
std::vector<int> walk(int order, int n, int count) {
	std::vector<int> out;
	int next = 0;
	for (int i = 0; i < count; ++i) {
		game::MeshStep s = game::mesh_vertex_step(order, n, next);
		out.push_back(s.pass_done ? -1 : s.vertex);
	}
	return out;
}

}  // namespace

int main() {
	{
		std::array<std::array<float, 3>, 3> paint{};
		auto alternate = paint;
		alternate[1][2] = .5f;
		std::string scaled, statics, another_scaled;
		de::append_paint_ref(scaled, 7, 5);
		de::append_paint_ref(statics, 7, 6);
		de::append_paint_ref(another_scaled, 8, 5);
		const auto key = de::paint_texture_key(7, 4, paint, scaled, statics);
		check(key == de::paint_texture_key(7, 4, paint, scaled, statics), "matching paint inputs share a cache key");
		check(key != de::paint_texture_key(7, 4, alternate, scaled, statics), "different paint never shares a cache key");
		check(key != de::paint_texture_key(8, 4, paint, scaled, statics), "image source files contribute to paint identity");
		check(key != de::paint_texture_key(7, 8, paint, scaled, statics), "image indices contribute to paint identity");
		check(key != de::paint_texture_key(7, 4, paint, statics, scaled), "scaled and static layers are distinct");
		check(key != de::paint_texture_key(7, 4, paint, another_scaled, statics), "a different scaled source changes the key");
	}

	using game::replay_seek_delta;
	check(replay_seek_delta(3000, .75, 750, 1.5) == 1000, "Turbo slider advances in scene time");
	check(replay_seek_delta(3000, .25, 2250, 1.5) == -1000, "Turbo slider reverses in scene time");
	check(replay_seek_delta(3000, .5, 0, 1) == 1500, "normal speed unchanged");
	check(replay_seek_delta(3000, .25, 0, .5) == 1500, "slow replay");
	check(replay_seek_delta(3000, 1, 0, 0) == 0, "inactive clock stays parked");
	// RaiseToPower through __ftol.
	check(game::ftol(std::pow(2.0, 3.0)) == 8, "ftol: 2^3 = 8");
	check(game::ftol(-2.7) == -2 && game::ftol(2.7) == 2, "ftol truncates towards zero");
	check(game::ftol(std::pow(2.0, 31.0)) == INT32_MIN, "ftol: 2^31 is out of range, 0x80000000");
	check(game::ftol(-2147483648.0) == INT32_MIN && game::ftol(2147483647.0) == INT32_MAX, "ftol: the int32 limits");
	check(game::ftol(std::pow(10.0, 40.0)) == INT32_MIN && game::ftol(NAN) == INT32_MIN, "ftol: huge and NaN give 0x80000000");
	check(game::ftol(std::pow(2.0, -1.0)) == 0, "ftol: 2^-1 = 0");

	// DampenMomentum subtracts from the length.
	auto m = game::dampen_momentum({-3.01f, 0, 0}, 0.3f);
	check(near(m[0], -2.71f) && m[1] == 0 && m[2] == 0, "DampenMomentum: 3.01 - 0.3 = 2.71, same direction");
	m = game::dampen_momentum({3, 4, 0}, 1);
	check(near(m[0], 2.4f) && near(m[1], 3.2f), "DampenMomentum: (3,4,0) by 1 = length 4");
	m = game::dampen_momentum({0.1f, 0.1f, 0}, 0.3f);
	check(m[0] == 0 && m[1] == 0 && m[2] == 0, "DampenMomentum: shorter than the amount stops");
	m = game::dampen_momentum({0, 0, 0}, 0.3f);
	check(m[0] == 0 && m[1] == 0 && m[2] == 0, "DampenMomentum: zero stays zero");

	// Mesh spawner vertex orders.
	check(walk(1, 3, 7) == std::vector<int>{0, 1, 2, 0, 1, 2, 0}, "order 1 wraps forwards");
	check(walk(2, 3, 7) == std::vector<int>{0, 2, 1, 0, 2, 1, 0}, "order 2 wraps backwards");
	check(walk(3, 3, 7) == std::vector<int>{0, 1, -1, 0, 1, -1, 0}, "order 3: one pass, the last vertex's particle dropped");
	check(walk(4, 3, 7) == std::vector<int>{-1, 2, 2, 1, -1, 2, 2}, "order 4: ends at once from a fresh instance, then backwards (vertex n clamped)");
	int next = 0;
	check(game::mesh_vertex_step(0, 3, next).vertex == -1 && next == 0, "order 0 leaves the vertex to the caller");
	check(game::mesh_vertex_step(7, 3, next).vertex == 0 && next == 0, "an unknown order stays on the current vertex");


	// Bone channel ownership (World::pose_skeleton, game/bone_channels.h). Channels: Body, Pelvis
	// (under Body), LeftThigh (under Pelvis), Head (a root), Chest (under Body), LeftWing1 (under Chest).
	{
		const std::vector<std::pair<std::string, int>> channels = {{"Body", -1}, {"Pelvis", 0}, {"LeftThigh", 1}, {"Head", -1}, {"Chest", 0}, {"LeftWing1", 4}};
		auto channel_of = [&](const std::string &n) {
			for (size_t i = 0; i < channels.size(); ++i) {
				if (channels[i].first == n) return int(i);
			}
			return -1;
		};
		auto channel_parent = [&](int c) { return channels[size_t(c)].second; };
		std::vector<std::unique_ptr<Node>> nodes;
		auto add = [&](Node *parent, const char *name) {
			nodes.push_back(std::make_unique<Node>());
			Node *n = nodes.back().get();
			n->name = name;
			n->parent = parent;
			if (parent) parent->children.push_back(n);
			return n;
		};
		Node *fighter = add(nullptr, "Pyros");
		Node *head = add(fighter, "Head");
		Node *pelvis = add(fighter, "Pelvis");
		Node *thigh = add(pelvis, "LeftThigh");
		Node *chest = add(fighter, "Chest");
		Node *wing_base = add(chest, "WingBase");
		Node *wing = add(wing_base, "LeftWing1");
		Node *debris = add(add(fighter, "DestructionExplosion"), "DebrisParent");
		Node *debris_head = add(debris, "Head");
		Node *debris_pelvis = add(debris, "Pelvis");
		Node *debris_thigh = add(debris, "LeftThigh");
		add(fighter, "Effects")->is_actor = false;
		auto ch = [&](Node *n) { return game::bone_channel(*fighter, *n, 0, channel_of, channel_parent); };
		check(ch(head) == 3 && ch(debris_head) == -1, "bones: a root bone keeps its channel, debris named like it gets none");
		check(ch(thigh) == 2 && ch(debris_thigh) == -1, "bones: a child bone under its parent channel's bone keeps it, a debris copy gets none");
		check(ch(wing) == 5, "bones: a name only one actor has keeps its channel under a non-bone parent (WingBase)");
		check(ch(pelvis) == 1 && ch(debris_pelvis) == -1, "bones: a bone under Body belongs to the actor under the fighter");
		check(ch(chest) == 4 && ch(wing_base) == -1, "bones: a name with no channel gets none");
		thigh->parent = nullptr;
		check(ch(debris_thigh) == 2, "bones: with no owner left, a copy keeps the channel");
	}
	{
		game::LoadingLinks left, right;
		const uint32_t start=UINT32_MAX-62;
		std::string robot("actor\0slot",10), stats=robot+"Stats";
		check(!left.defer(robot,start), "network: an ordinary absent manager can still be removed");
		left.begin(start);
		right.begin(start);
		left.defer(robot,start);
		left.defer(robot,start);
		left.defer(stats,start+1);
		right.defer(robot,start+2);
		unsigned n=0;
		left.resolve(start+3,[&](const auto &) { ++n; return false; });
		check(n==2, "network: unresolved binary ID requests are coalesced per recipient");
		left.resolve(start+650,[&](const auto &id) { return id==robot; });
		left.resolve(start+660,[&](const auto &id) { return id==stats; });
		check(!left.pending(start+665) && right.pending(start+665), "network: fighter and stats resolve independently across time wrap");
		left.defer("arena",start+700);
		left.reset();
		check(!left.pending(start+710) && !left.defer("arena",start+710), "network: reload discards stale requests");
		check(!right.pending(start+3000) && !right.defer(robot,start+3001), "network: timeout discards the old request without a delayed delete");
	}
	{
		using namespace game::hit_effect_packet;
		const Point reference{100, 20, -60};
		Effect hit{12.5568f, 1.f, 1, 2, 32, {104, 22, -61}, {-20, 0, 20}, {12.5f, -19.9f, .2f}, 0x14};
		const std::vector<uint8_t> expected{1, 64, 1, 2, 32, 147, 32, 122, 0, 127, 255, 207, 0, 128, 20, 0, 0, 128, 63};
		check(encode(hit, reference) == expected, "hit effect: stock compact v1 byte layout and damage scale");
		const auto decoded = decode(expected, reference);
		check(decoded && decoded->damage <= hit.damage && hit.damage - decoded->damage < 50.f / 255,
		      "hit effect: damage quantization stays within one stock step");
		hit.damage = -1;
		const auto minimum = encode(hit, reference);
		hit.damage = 25;
		const auto halfway = encode(hit, reference);
		hit.damage = 51;
		const auto maximum = encode(hit, reference);
		check(minimum && (*minimum)[1] == 0 && halfway && (*halfway)[1] == 127 && maximum && (*maximum)[1] == 255,
		      "hit effect: damage clamps to the endpoints and truncates the midpoint");
		auto earlier = expected;
		earlier[1] = 129;
		const auto legacy = decode(earlier, reference);
		check(legacy && legacy->damage == float(129 * 50.0 / 255) && legacy->type == 32,
		      "hit effect: existing v1 payload still decodes with the same damage and attack type");
		check(!decode({}, reference), "hit effect: no state change for an old empty payload");
	}
	printf(failures ? "%d failure(s)\n" : "all passed\n", failures);
	return failures ? 1 : 0;
}
