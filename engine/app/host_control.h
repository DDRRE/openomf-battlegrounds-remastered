#pragma once

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace game { class NetGame; class World; }

// Deployment controls live outside the game simulation. Clock reads here
// measure host availability and never feed back into the world's time base.
namespace hosting {
struct Options {
	std::string data, match, arena, join, name, bind = "127.0.0.1";
	std::string status_file, identity_file, password_file, probe;
	std::vector<std::string> choose, rules;
	int limit=0, team=0;
	std::vector<std::filesystem::path> addons;
	int frames = std::numeric_limits<int>::max(), port = 2002, players = 16;
	int drain_seconds = 0, empty_seconds = 0, stale_seconds = 10;
	bool json = false, dedicated = true, host = true, validate = false, list = false;
};
class Control {
	using Clock = std::chrono::steady_clock;
	Clock::time_point last_heartbeat{}, deadline{}, empty_since{};
	std::string phase_, modifiers_;
	int users_ = 0;
	bool status_pending_ = false;
	bool saw_player_ = false, draining_ = false, finished_ = false, started_ = false;
	bool scored_end_ = false, completed_ = false;
	FILE *events_ = nullptr;
	void publish(const std::string &phase, int tick, bool force = false, const std::string &message = {});
	int probe() const;
public:
	Options options;
	~Control();
	std::optional<int> parse(int argc, char **argv);
	std::optional<int> configure(game::World &world);
	bool step(game::NetGame &net, game::World &world, int tick);
	void stop(int tick);
	void failed(const std::string &message) noexcept;
};
}  // namespace hosting
