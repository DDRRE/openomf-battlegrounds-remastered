#pragma once
// Optional game-side contact identity. Never affects combat or the random stream.
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace game {
inline bool sound_contact_requested();
struct SoundContact {
	uint32_t key = 0, attack = 0, cause = 0, receiver = 0;
	uint64_t call = 0;
};
struct SoundContactHistory {
	bool track=false;
	bool enabled() const { return track || sound_contact_requested(); }
	struct Contact : SoundContact {
		uint32_t tick = 0;
		bool adjusted = false, acknowledged = false, closed = false;
	};
	struct Copy {
		uint32_t key = 0, tick = 0;
		uint64_t call = 0;
	};
	std::array<Contact,64> contacts{};
	std::array<Copy,64> copies{};
	struct Saved {
		uint32_t actor=0,time=0,tick=0;
		uint64_t call=0;
		std::vector<uint8_t> bytes;
		bool consumed=false;
	};
	std::array<Saved,32> states{};
	uint64_t next = 0, current = 0;
	uint64_t restoring = 0;
	uint32_t restored_arg = 0, state_index=0, copy_index = 0, overrun_tick = 0;

	Contact *find(uint64_t call) {
		if (!call) return nullptr;
		auto &entry = contacts[call % contacts.size()];
		return entry.call == call ? &entry : nullptr;
	}
	uint64_t open(SoundContact identity, uint32_t tick) {
		const uint64_t call = ++next;
		auto &entry = contacts[call % contacts.size()];
		if (entry.call && tick - entry.tick <= 2) overrun_tick = tick + 2;
		entry = {};
		static_cast<SoundContact&>(entry) = identity;
		entry.tick = tick;
		entry.call = call;
		return call;
	}
	void invalidate(uint32_t key) {
		for (auto &entry : copies) if (entry.key == key) entry = {};
	}
	void remember(uint32_t old_key, uint32_t new_key, uint32_t tick) {
		invalidate(new_key);
		const auto *entry = find(current);
		if (entry && entry->key == old_key && entry->tick == tick)
			copies[copy_index++ % copies.size()] = {new_key, tick, current};
	}
	uint64_t copied(uint32_t key, uint32_t tick) const {
		for (const auto &entry : copies)
			if (entry.key == key && tick - entry.tick <= 2) return entry.call;
		return 0;
	}
	void save(uint32_t actor,uint32_t clock,uint32_t tick,bool hit,const std::vector<uint8_t>& bytes) {
		if (!actor || bytes.size()>4096) return;
		const auto *entry=find(current);
		const uint64_t call=hit && entry && entry->receiver==actor ? current : 0;
		for (auto &state : states) {
			if (state.actor!=actor || state.time!=clock) continue;
			if (state.call!=call || state.bytes!=bytes || state.consumed) state={};
			return;
		}
		if (call) states[state_index++ % states.size()]={actor,clock,tick,call,bytes,false};
	}
	uint64_t restore(uint32_t actor,uint32_t clock,uint32_t tick,const std::vector<uint8_t>& bytes) {
		for (auto &state : states) {
			if (state.actor!=actor || state.time!=clock || !state.call || state.consumed ||
				tick-state.tick>2 || state.bytes!=bytes) continue;
			state.consumed=true;
			return state.call;
		}
		return 0;
	}
	void restored(uint32_t key,uint32_t tick) {
		if (!restoring) return;
		if (restored_arg) {
			invalidate(restored_arg);
			restoring=0;
			return;
		}
		invalidate(key);
		copies[copy_index++ % copies.size()]={key,tick,restoring};
		restored_arg=key;
	}
	uint64_t confirm(SoundContact q, uint32_t tick) const {
		if (!q.receiver || tick <= overrun_tick) return 0;
		for (const auto &entry : contacts) {
			if (!entry.closed || !entry.adjusted || !entry.acknowledged ||
				entry.receiver != q.receiver || tick - entry.tick > 2) continue;
			if (q.call ? q.call != entry.call :
				(entry.tick != tick || entry.key != q.key || entry.attack != q.attack || entry.cause != q.cause))
				continue;
			for (const auto &other : contacts)
				if (other.call && other.call != entry.call && other.tick == entry.tick && other.receiver == entry.receiver)
					return 0;
			return entry.call;
		}
		return 0;
	}
};

inline bool sound_contact_requested() {
	static const bool enabled = [] {
		const char *value = std::getenv("OPENBG_HIT_HDR");
		return value && value[0]=='1' && !value[1];
	}();
	return enabled;
}
} // namespace game
