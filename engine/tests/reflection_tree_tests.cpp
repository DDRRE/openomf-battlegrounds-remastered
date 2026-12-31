#include "../app/relit_scene_rays.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
void check(bool ok) {
	if (!ok) {
		std::fputs("reflection tree layout or refit failed\n",stderr);
		std::exit(1);
	}
}

// Decode the shader's stackless tree for a fixed +Z ray. With the fixture's
// right triangles the XY inclusion test is independent of the packed UVs.
float hit(const relit::ReflectionTree &tree,float x,float y) {
	const auto &p=tree.texels();
	int n=0;
	float nearest=1950.f;
	while (n<tree.nodes()) {
		const auto &lo=p[size_t(n)*2], &hi=p[size_t(n)*2+1];
		if (x<lo[0] || x>hi[0] || y<lo[1] || y>hi[1] || lo[2]>=nearest) {
			check(int(lo[3])>n);
			n=int(lo[3]);
			continue;
		}
		++n;
		const int leaf=int(hi[3]);
		for (int j=0;j<leaf%8;++j) {
			const size_t at=size_t(tree.nodes())*2+size_t(leaf/8+j)*5;
			const auto &a=p[at], &e1=p[at+1], &e2=p[at+2];
			const float u=(x-a[0])/e1[0], v=(y-a[1])/e2[1];
			if (u>=0.f && v>=0.f && u+v<=1.f && a[2]>.24f && a[2]<nearest) nearest=a[2];
			check(a[3]==7.f && e1[3]==.125f && e2[3]==.25f && p[at+4][0]==.5f);
		}
	}
	return nearest;
}

render::ReflectionTriangle triangle(float x,float z) {
	return {{x,0,z},{x+2,0,z},{x,2,z},{1,1,1},{.125f,.25f},{.625f,.25f},{.125f,.75f},7};
}
}

int main() {
	std::vector<render::ReflectionTriangle> faces;
	for (int i=0;i<15;++i) faces.push_back(triangle(float(i)*3.f,8.f));
	faces.push_back(triangle(6.f,3.f));
	relit::ReflectionTree t;
	t.update(faces,true);
	check(t.nodes()>1);
	check(hit(t,6.25f,.25f)==3.f && hit(t,12.25f,.25f)==8.f);
	check(hit(t,7.95f,1.95f)==1950.f && hit(t,90.f,1.f)==1950.f);
	faces.back()=triangle(12.f,2.f);
	t.update(faces,false);
	check(hit(t,6.25f,.25f)==8.f && hit(t,12.25f,.25f)==2.f);
	t.update({},false);
	check(t.nodes()==0 && t.texels().empty());
}
