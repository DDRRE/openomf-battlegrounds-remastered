// Private local handoff between a focused window and a same-build player.
// Never a network protocol. The host does not receive device information.
#pragma once
#include "pad_seats.h"
#include <atomic>
#include <fstream>
#include <cstdint>
#include <string>
#include <memory>
#include <array>
#include <cstring>
#include <vector>

namespace couch {
constexpr uint32_t tag = 0x53454132;
constexpr int width = 960, height = 720;
constexpr size_t plane_bytes = width * height * 4;
using Signal = std::atomic<uint32_t>;
static_assert(Signal::is_always_lock_free);

struct Input {
	pad::SeatPacket pad;
	// SDL_Event also contains pointers, so store only the plain event bodies
	// we use. A control packet contains ordered edges and final held levels.
	struct Event {
		uint32_t type = 0;
		int32_t x = 0, y = 0, a = 0, b = 0;
		char text[SDL_TEXTINPUTEVENT_TEXT_SIZE]{};
	};
	std::array<Event,32> events{};
	std::array<Uint8,SDL_NUM_SCANCODES> keys{};
	uint32_t count = 0, mouse = 0;
	void append(const SDL_Event &ev);
};
static_assert(std::is_trivially_copyable_v<Input>);

struct Shared {
	uint32_t protocol = tag, size = sizeof(Shared), seat = 0, diagnostic = 0;
	alignas(64) Signal quit{0}, can_type{1}, pulse{0}, writes{0}, overflows{0};
	alignas(64) Signal receiving{0}, reads{0}, status{0}, frames{0}, logic{0}, command{0}, player{0};
	// Separate non-blocking SPSC queues. No write by either player can
	// delay input, video or the release of a held control on the other one.
	std::array<Input,32> queue{};
	alignas(64) Signal display{0}, consumed{0};
	alignas(64) std::array<unsigned char,plane_bytes> rgba;
	bool send(const Input &in);
	bool receive(Input &out, uint32_t &seen_overflows, bool &history);
};
enum Stage { Boot, Connecting, Joined, Picking, Playing, Left, Finished, AwaitingFighter };

class Mapping {
public:
	Mapping() = default;
	Mapping(const Mapping &) = delete;
	Mapping &operator=(const Mapping &) = delete;
	~Mapping();
	void create(int which,bool diagnostic);
	void open(const std::string &id);
	Shared *get() const { return shared_; }
	intptr_t handle() const { return native_; }
private:
	intptr_t native_ = -1;
	Shared *shared_ = nullptr;
};

class Client {
public:
	explicit Client(const std::string &id);
	explicit operator bool() const { return bool(remote_); }
	bool keyboard_available() const { return !*this || map_.get()->can_type.load()!=0; }
	bool diagnostic() const { return *this && map_.get()->diagnostic; }
	int seat() const { return int(map_.get()->seat); }
	pad::Gamepad &player() { return remote_->player(); }
	const Uint8 *keys() const { return keys_.data(); }
	SDL_Keymod mods() const { return mods_; }
	bool poll(SDL_Event &ev);
	void present(int frame,Stage stage,unsigned command,int player);
private:
	Mapping map_;
	std::ofstream applied_;
	std::unique_ptr<pad::SeatClient> remote_;
	std::array<Uint8,SDL_NUM_SCANCODES> keys_{};
	uint32_t last_ = 0, pulse_ = 0, generation_ = 0, mouse_ = 0, seen_overflows_ = 0;
	uint64_t sequence_ = 0;
	SDL_Keymod mods_ = KMOD_NONE;
	bool focused_ = false, stalled_ = false;
	std::vector<SDL_Event> received_;
	size_t next_ = 0;
	bool pumping_ = false;
	void read();
	void focus(bool active);
};
} // namespace couch
