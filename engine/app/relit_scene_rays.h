#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <numeric>
#include <vector>

#include "reflection_geometry.h"

namespace relit {

// A linear, stackless tree. Each node gives the index to skip its entire
// subtree. Refit preserves the leaf order while the fighters animate.
class ReflectionTree {
	using Vec3=std::array<float,3>;
	using Texel=std::array<float,4>;
	using Triangle=render::ReflectionTriangle;
	struct Bounds {
		static constexpr float inf=std::numeric_limits<float>::infinity();
		Vec3 lo{inf,inf,inf}, hi{-inf,-inf,-inf};
		void include(const Vec3 &p) {
			for (int i=0;i<3;++i) { lo[i]=std::min(lo[i],p[i]); hi[i]=std::max(hi[i],p[i]); }
		}
		void include(const Bounds &b) { include(b.lo); include(b.hi); }
	};
	struct Node { Bounds bounds; unsigned escape=0, start=0, size=0; };
	std::vector<Node> nodes_;
	std::vector<unsigned> order_;
	std::vector<Texel> packed_;

	unsigned build(const std::vector<Triangle> &triangles, unsigned first, unsigned end) {
		const unsigned at=unsigned(nodes_.size());
		nodes_.emplace_back();
		if (end-first<=4) {
			nodes_[at].start=first;
			nodes_[at].size=end-first;
		} else {
			Bounds centres;
			for (unsigned i=first;i<end;++i) {
				const auto &t=triangles[order_[i]];
				centres.include(Vec3{t.a[0]+t.b[0]+t.c[0],t.a[1]+t.b[1]+t.c[1],t.a[2]+t.b[2]+t.c[2]});
			}
			int axis=0;
			for (int i=1;i<3;++i)
				if (centres.hi[i]-centres.lo[i]>centres.hi[axis]-centres.lo[axis]) axis=i;
			unsigned middle=first+(end-first)/2;
			const auto key=[&](unsigned i) { const auto &t=triangles[i]; return t.a[axis]+t.b[axis]+t.c[axis]; };
			std::nth_element(order_.begin()+first,order_.begin()+middle,order_.begin()+end,
			                 [&](unsigned a,unsigned b) { const float x=key(a),y=key(b); return x==y ? a<b : x<y; });
			build(triangles,first,middle);
			build(triangles,middle,end);
		}
		nodes_[at].escape=unsigned(nodes_.size());
		return at;
	}

public:
	void update(const std::vector<Triangle> &triangles, bool rebuild) {
		if (rebuild || triangles.size()!=order_.size()) {
			nodes_.clear();
			order_.resize(triangles.size());
			std::iota(order_.begin(),order_.end(),0u);
			if (!order_.empty()) build(triangles,0,unsigned(order_.size()));
		}
		packed_.resize(nodes_.size()*2+order_.size()*5);
		const auto texel=[](const Vec3 &p,float w) { return Texel{p[0],p[1],p[2],w}; };
		for (size_t j=nodes_.size();j-->0;) {
			auto &n=nodes_[j];
			n.bounds={};
			if (n.size==0) {
				const size_t left=j+1, right=nodes_[left].escape;
				n.bounds.include(nodes_[left].bounds);
				n.bounds.include(nodes_[right].bounds);
			} else for (unsigned k=n.start;k<n.start+n.size;++k) {
				const auto &t=triangles[order_[k]];
				n.bounds.include(t.a); n.bounds.include(t.b); n.bounds.include(t.c);
				const size_t o=nodes_.size()*2+size_t(k)*5;
				packed_[o]=texel(t.a,float(t.tile));
				packed_[o+1]={t.b[0]-t.a[0],t.b[1]-t.a[1],t.b[2]-t.a[2],t.uv_a[0]};
				packed_[o+2]={t.c[0]-t.a[0],t.c[1]-t.a[1],t.c[2]-t.a[2],t.uv_a[1]};
				packed_[o+3]=texel(t.colour,float(t.fighter));
				packed_[o+4]={t.uv_b[0]-t.uv_a[0],t.uv_b[1]-t.uv_a[1],t.uv_c[0]-t.uv_a[0],t.uv_c[1]-t.uv_a[1]};
			}
			packed_[2*j]=texel(n.bounds.lo,float(n.escape));
			packed_[2*j+1]=texel(n.bounds.hi,float(n.start*8+n.size));
		}
	}
	const auto &texels() const { return packed_; }
	int nodes() const { return int(nodes_.size()); }
};

}
