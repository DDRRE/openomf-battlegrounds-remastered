// The solo Practice master runs the fight in a child match. Its rules
// (Last Man Standing) are also used online and cannot identify Practice.
#pragma once
#include "game/session.h"

namespace game {
inline bool is_solo_practice(const World &world) {
	const auto *s=world.session.get();
	if (!s || !s->begun) return false;
	// A broken owner chain must never opt an unrelated match in.
	for (size_t n=0; s && n<=world.sessions.size(); ++n, s=s->owner) {
		if (s->ended || s->record || s->replaying) return false;
		if (!s->owner)
			return s->single_player && s->master_description && s->master_description->name=="Practice";
	}
	return false;
}
} // namespace game
