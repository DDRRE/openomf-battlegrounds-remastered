// A display-space correction for icons tied to world positions. Scripts
// continue to see exactly the projection of the original fighter camera.
#pragma once
#include "game/runtime.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace render {
class ProjectedMarkers {
	using Vec3 = std::array<float,3>;
	using Primitive = game::World::Primitive;
	struct Point { float x=0, y=0; Vec3 pos{}; };
	// As in World::projected(), retain just the latest HUD queries.
	std::array<Point,32> anchors_{};
	size_t count_=0;
	std::array<float,16> current_{};
	static Vec3 project(const std::array<float,16> &m,const Vec3 &v) {
		auto coord=[&](int i){ return m[i]*v[0]+m[4+i]*v[1]+m[8+i]*v[2]+m[12+i]; };
		const float w=coord(3);
		return w>.0001f ? Vec3{coord(0)/w,coord(1)/w,w} : Vec3{};
	}
public:
	void add(float x, float y, const Vec3 &pos) {
		anchors_[count_++%anchors_.size()] = {x,y,pos};
	}
	void clear() { count_=0; }
	void set_view(const std::array<float,16> &rendered) { current_=rendered; }
	// The original follows_view flag compares only X. A static announcement
	// and a centred opponent can share both coordinates. Recognise the
	// target meter by its own backing plate and move its three bars using
	// that same anchor. Other overlay elements stay exactly as authored.
	static const Primitive *meter(const Primitive &t,const std::vector<const Primitive *> &visible) {
		if (!t.follows_view || !t.mesh || !t.texture || game::World::full_width(t)) return nullptr;
		if (t.kind==Primitive::Quad && t.texture->name=="TargetMiniStats") return &t;
		if (t.kind!=Primitive::StatusBar || t.texture->name!="HealthBar") return nullptr;
		for (auto *p:visible) {
			if (p->kind!=Primitive::Quad || !p->follows_view || p->mesh!=t.mesh ||
			    !p->texture || p->texture->name!="TargetMiniStats" || game::World::full_width(*p)) continue;
			auto inside=[&](int axis) {
				return std::min(t.box[axis],t.box[axis+2])>=std::min(p->box[axis],p->box[axis+2])-.0001f &&
				       std::max(t.box[axis],t.box[axis+2])<=std::max(p->box[axis],p->box[axis+2])+.0001f;
			};
			if (inside(0) && inside(1)) return p;
		}
		return nullptr;
	}
	// Draw a copy so the next game tick sees no presentation edits.
	bool place(Primitive &t,float wide_k,const std::vector<const Primitive *> &visible) const {
		const auto *plate=meter(t,visible);
		if (!plate) return true;
		const float x=.5f*(plate->box[0]+plate->box[2]);
		const float y=.5f*(plate->box[1]+plate->box[3]);
		float best=.095f;
		const Point *chosen=nullptr;
		for (size_t i=0;i<std::min(count_,anchors_.size());++i) {
			const auto &p=anchors_[(count_-1-i)%anchors_.size()];
			if (std::abs(x-p.x)>=.0001f) continue;
			float dy=std::abs(y-p.y);
			if (dy<best) { best=dy; chosen=&p; }
		}
		if (!chosen) return true;
		// A script may have queried the previous view before the camera
		// turned. Subtract its actual 4:3 HUD coordinates, not today's
		// unturned reprojection, or a fast pan leaves a one-tick offset.
		auto b=project(current_,chosen->pos);
		if (!(b[2]>0) || !(wide_k>0)) return false;
		float dx=.5f+.5f*b[0]/wide_k-chosen->x, dy=.5f+.5f*b[1]-chosen->y;
		if (!std::isfinite(dx) || !std::isfinite(dy)) return false;
		t.box[0]+=dx; t.box[2]+=dx; t.box[1]+=dy; t.box[3]+=dy;
		return true;
	}
};
} // namespace render
