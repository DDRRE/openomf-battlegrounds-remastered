#include "relit_post.h"
#include "relit_gl_pass.h"

namespace relit::optics {

void Target::bind() const {
	glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
	glViewport(0,0,width,height);
}

namespace {

// Reuse the seven levels after scene lighting, depth of field and reflections.
void optical_field(const Frame &frame, const History &history, int family, GLuint source) {
	const int levels=family==0 ? 7 : 5;
	Program filter(frame.programs[8]);
	filter.set("family",family);
	float dx=1.f/frame.width, dy=1.f/frame.height;
	for (int i=0;i<levels;++i) {
		const auto &target=frame.blur[i];
		target.bind();
		filter.texture("image",0,source);
		filter.set("pixel",dx,dy);
		filter.set("level",i);
		filter.draw();
		dx=1.f/target.width; dy=1.f/target.height;
		source=target.colour;
	}
	const int write=history.slot;
	frame.meter[family][write].bind();
	Program avg(frame.programs[9]);
	avg.texture("image",0,source);
	avg.texture("previous",1,frame.meter[family][1-write].colour);
	avg.set("first",int(!history.valid));
	avg.set("family",family);
	avg.set("seconds",frame.seconds);
	avg.draw();
}

}  // namespace

void draw(const Frame &frame, History &history) {
	const float dx=1.f/frame.width, dy=1.f/frame.height;
	const GLuint emission=frame.emission ? frame.emission : frame.authored;
	for (int i=0;i<8;++i) {
		if (i==4 || i==5) optical_field(frame,history,i-4,frame.scratch[i%2].colour);
		if (i==7) {
			glBindFramebuffer(GL_FRAMEBUFFER,frame.destination);
			glViewport(0,0,frame.width,frame.height);
			glEnable(GL_DEPTH_TEST);
		} else frame.scratch[(i+1)%2].bind();
		Program layer(i==7 && frame.source ? frame.source_program : frame.programs[i]);
		if (i==7 && frame.source) {
			layer.texture("fighterSource",5,frame.source);
			layer.texture("authored",3,frame.authored);
			layer.set("fighterStrength",frame.fighter_strength);
			layer.set("hasFighterPaint",int(frame.fighter_paint!=0));
			if (frame.fighter_paint) layer.texture("fighterPaint",6,frame.fighter_paint);
		}
		layer.texture("image",0,frame.scratch[i%2].colour);
		layer.texture("surface",1,frame.surface);
		layer.texture("emission",2,emission);
		layer.set("hasEmission",int(frame.emission!=0));
		layer.set("pixel",dx,dy);
		layer.set("projDepth",frame.projection_depth[0],frame.projection_depth[1]);
		layer.set("strength",frame.strength);
		if (i==4 || i==5) {
			for (int j=0;j<(i==4 ? 7 : 5);++j) {
				char name[]="scatter0";
				name[7]+=char(j);
				layer.texture(name,3+j,frame.blur[j].colour);
			}
			layer.texture("meter",10,frame.meter[i-4][history.slot].colour);
			layer.set("veil",frame.veil);
		}
		if (i==7) {
			layer.set("pyramidStrength",frame.pyramid);
			layer.set("plantRing",frame.plant);
			layer.set("desertHaze",frame.haze);
			layer.set("desertTrim",frame.trim);
			layer.set("desertSeams",frame.seams);
			layer.set("wakeCount",frame.wakes.count);
			if (frame.wakes.count) {
				layer.texture("surfaceTags",7,frame.surface_tags);
				glUniform4fv(layer.at("practiceWake"),2*frame.wakes.count,frame.wakes.pairs.front().data());
			}
			if (frame.plant>0.f || frame.pyramid>0.f || frame.haze>0.f || frame.trim>0.f || frame.seams>0.f || frame.wakes.count) {
				layer.texture("authored",3,frame.authored);
				layer.texture("focusMask",4,frame.focus ? frame.focus : frame.surface);
				layer.set("hasFacade",int(frame.focus!=0));
				layer.set("deckFocal",frame.focal[0],frame.focal[1]);
				glUniformMatrix3fv(layer.at("deckToWorld"),1,GL_FALSE,frame.to_world);
				glUniform3fv(layer.at("deckEye"),1,frame.eye);
			}
		}
		layer.draw();
	}
	history.slot=1-history.slot;
	history.valid=true;
}

}  // namespace relit::optics
