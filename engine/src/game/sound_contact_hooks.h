#pragma once
#include "game/runtime.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace game {
inline uint32_t contact_actor(const GameObject *actor) {
	for (int i=0; actor && i<16; ++i) {
		if (actor->fighter) return actor->handle;
		actor=actor->component_owner ? actor->component_owner : actor->parent;
	}
	return 0;
}

// Reads the existing native attack table and original block/damage fields.
SoundContact describe_sound_attack(World&, uint32_t key);
bool blocks_sound_contact(World&, uint32_t key);
inline bool sound_contact_debug() {
	static const bool debug=std::getenv("OPENBG_HIT_HDR_TRACE")!=nullptr;
	return debug;
}

class SoundContactScope {
public:
	SoundContactScope(World& world, Brain *caller, Brain *callee, const vm::ScriptMethod& method,
					  const std::vector<uint8_t>& frame)
		: world_(world), previous_(world.sound_contacts.current) {
		if (!world.sound_contacts.enabled() || !method.is_instant() || !callee) return;
		const auto& sig=method.cm->signature;
		auto arg=[&](unsigned offset) {
			uint32_t value=0;
			if (method.param_size()>=offset+4)
				std::memcpy(&value,frame.data()+method.return_size()+offset,4);
			return value;
		};
		if (method.param_size()==8 && sig.ends_with("AttackableReceiveAttack(BRef BAttacker,class CAttackInfo)")) {
			auto contact=describe_sound_attack(world,arg(4));
			const auto cause=contact_actor(caller ? caller->owner : nullptr);
			const auto receiver=contact_actor(callee->owner);
			world_.sound_contacts.current=0; // a nested hazard does not inherit its caller's role
			if (!contact.attack || !receiver || receiver==contact.cause || (cause && cause!=contact.cause)) return;
			contact.receiver=receiver;
			opened_=world_.sound_contacts.open(contact,world.frame());
			world_.sound_contacts.current=opened_;
		} else if (auto *active=world_.sound_contacts.find(previous_)) {
			const auto recipient=contact_actor(callee->owner);
			const auto source=contact_actor(caller ? caller->owner : nullptr);
			if (sig=="BFighterStats:AdjustHealthAndStun(class CObject,float,float,class CAttackInfo)" &&
				recipient==active->receiver && method.param_size()==16 && arg(12)==active->key) {
				float amount;
				const auto bits=arg(4);
				std::memcpy(&amount,&bits,sizeof amount);
				if (std::isfinite(amount) && amount<0) adjustment_=true;
				if (sound_contact_debug()) std::fprintf(stderr,"[contact-proof] adjustment %u %g\n",world.frame(),double(amount));
			}
			if (sig.ends_with("AttackerAttackHit(BRef BAttackable,class CAttackInfo)") &&
				source==active->receiver && (!recipient || recipient==active->cause) &&
				method.param_size()==8 && arg(4)==active->key) acknowledgement_=true;
		}
	}
	// Called only after the engine completes the original instant method.
	void completed() {
		auto *entry=world_.sound_contacts.find(opened_ ? opened_ : previous_);
		if (!entry) return;
		if (adjustment_) entry->adjusted=true;
		if (acknowledgement_) entry->acknowledged=true;
		if (opened_) {
			const auto after=describe_sound_attack(world_,entry->key);
			entry->closed=after.attack==entry->attack && after.cause==entry->cause &&
				!blocks_sound_contact(world_,entry->key);
			if (sound_contact_debug())
				std::fprintf(stderr,"[contact-proof] root %u %u %u id %u adjusted %d acknowledged %d closed %d\n",
					world_.frame(),entry->cause,entry->receiver,entry->attack,int(entry->adjusted),int(entry->acknowledged),int(entry->closed));
		}
	}
	~SoundContactScope() { world_.sound_contacts.current=previous_; }
private:
	World& world_;
	uint64_t previous_, opened_=0;
	bool adjustment_=false, acknowledgement_=false;
};

class RestoredSoundContact {
public:
	RestoredSoundContact(World& world,uint32_t actor,uint32_t clock,const std::vector<uint8_t>& bytes,bool remote)
		: history_(world.sound_contacts), previous_(history_.restoring), argument_(history_.restored_arg) {
		history_.restoring=!remote && history_.enabled() ? history_.restore(actor,clock,world.frame(),bytes) : 0;
		history_.restored_arg=0;
	}
	~RestoredSoundContact() {
		history_.restoring=previous_;
		history_.restored_arg=argument_;
	}
private:
	SoundContactHistory& history_;
	uint64_t previous_;
	uint32_t argument_;
};

inline SoundContact contact_of_sound(const NativeContext& context) {
	if (!context.world.sound_contacts.enabled()) return {};
	const auto* method=context.ex.current_method();
	const auto* actor=context.owner();
	const auto fighter=contact_actor(actor);
	if (!method || !fighter) return {};
	const uint32_t params=context.ex.sp()+method->return_size();
	const auto& sig=method->cm->signature;
	auto& history=context.world.sound_contacts;
	if (sig=="BFighter:FighterPlayNoiseForAttack(class CAttackInfo)" && method->param_size()==4) {
		const auto key=context.mem().get<uint32_t>(params);
		auto call=history.copied(key,context.world.frame());
		if (!call) call=history.current;
		const auto *entry=history.find(call);
		if (!entry || entry->receiver!=fighter || (history.current && history.current!=call)) return {};
		if (key!=entry->key && !history.copied(key,context.world.frame())) return {};
		return *entry;
	}
	if (method->param_size()==8 && sig.ends_with("AttackerBuildAttack(BRef BAttackable,class CAttackInfo)")) {
		auto meta=describe_sound_attack(context.world,context.mem().get<uint32_t>(params+4));
		if (!meta.attack || meta.cause!=fighter) return {};
		meta.receiver=context.world.interface_owner(context.ex,context.mem().get<uint32_t>(params));
		return meta;
	}
	return {};
}
} // namespace game
