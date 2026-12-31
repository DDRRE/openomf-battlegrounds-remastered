// Full-screen OpenGL pass helpers shared by the optional presentation code.
#pragma once

#include "gl_api.h"

namespace relit {

struct Program {
	GLuint p;
	explicit Program(GLuint id) : p(id) { glUseProgram(p); }
	GLint at(const char *key) const { return glGetUniformLocation(p,key); }
	void set(const char *key,int value) const { glUniform1i(at(key),value); }
	void set(const char *key,float value) const { glUniform1f(at(key),value); }
	void set(const char *key,float a,float b) const { glUniform2f(at(key),a,b); }
	void texture(const char *key,int i,GLuint id,GLenum target=GL_TEXTURE_2D) const {
		glActiveTexture(GL_TEXTURE0+i);
		glBindTexture(target,id);
		set(key,i);
	}
	void draw() const { glDrawArrays(GL_TRIANGLES,0,3); }
};

}  // namespace relit
