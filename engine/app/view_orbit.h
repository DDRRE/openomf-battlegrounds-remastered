#pragma once
#include <array>
#include <cmath>

namespace app::view_orbit {
using Vec=std::array<float,3>;
inline constexpr float rad=.0174532925199433f;
inline Vec minus(const Vec &a,const Vec &b) {
		return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};
	}
inline void rotate(Vec &v,float yaw) {
		float c=std::cos(rad*yaw),s=std::sin(rad*yaw),x=v[0],z=v[2];
		v[0]=c*x-s*z; v[2]=s*x+c*z;
	}
inline void pitch(Vec &v,const Vec &axis,float deg) {
		float c=std::cos(rad*deg),s=std::sin(rad*deg);
		auto u=v;
		float dot=u[0]*axis[0]+u[1]*axis[1]+u[2]*axis[2];
		for (int i=0;i<3;++i) {
			int j=(i+1)%3,k=(i+2)%3;
			v[i]=c*u[i]+s*(axis[j]*u[k]-axis[k]*u[j])+(1-c)*axis[i]*dot;
		}
	}


// Transform the presentation camera as a rigid rig. Clip the new eye against
// the same arena collision geometry used by the Practice camera.
template<class Arena>
bool place(float *eye, Vec &f, Vec &up, Vec pivot, float yaw, float tilt, const Arena &arena) {
	if (yaw == 0 && tilt == 0) return false;
	auto offset = minus({eye[0], eye[1], eye[2]}, pivot);
	rotate(offset, yaw);
	rotate(f, yaw);
	rotate(up, yaw);
	const float norm = std::hypot(f[0], f[2]);
	if (norm > 1e-4f && tilt != 0) {
		const Vec axis{-f[2] / norm, 0, f[0] / norm};
		pitch(offset, axis, tilt);
		pitch(f, axis, tilt);
		pitch(up, axis, tilt);
	}
	Vec dest{pivot[0] + offset[0], pivot[1] + offset[1], pivot[2] + offset[2]};
	auto hit = arena.segment_point(pivot, dest);
	if (hit) {
		auto ray = minus(*hit, pivot);
		float dist = std::sqrt(ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2]);
		float scale = dist > 3.f ? 1.f - 3.f / dist : 0.f;
		for (int k = 0; k < 3; ++k) dest[k] = pivot[k] + ray[k] * scale;
	}
	for (int k = 0; k < 3; ++k) eye[k] = dest[k];
	return hit.has_value();
}
}  // namespace app::view_orbit
