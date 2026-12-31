// Local review pins capture the displayed replay view on an explicit request.
#pragma once

#include "overlay.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace app {
class ReplayReview {
public:
    void sync(uint32_t session, bool paused) {
        if (session != session_) {
            clear();
            session_ = session;
        }
        if (!paused) {
            open_ = false;
            pending_ = -1;
        }
    }

    void request(int action) {
        if (!session_) return;
        if (action >= 0 && action < int(pins_.size())) {
            pending_ = action;
        } else if (action == int(pins_.size()) && std::any_of(
                       pins_.begin(), pins_.end(), [](const Pin &p) { return p.texture != 0; })) {
            open_ = !open_;
            shown_ = 1;
        }
    }

    bool key(int sym, bool keyboard = true) {
        if (!open_) return false;
        if (sym == SDLK_ESCAPE) {
            if (keyboard) held_keys_ |= key_flag(sym);
            open_ = false;
            return true;
        }
        if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_SPACE) {
            if (keyboard) held_keys_ |= key_flag(sym);
            if (shown_ == pins_.size()) open_ = false;
            else ++shown_;
            return true;
        }
        return false;
    }

    bool showing() const { return open_; }
    bool holding(int sym) const { return (held_keys_ & key_flag(sym)) != 0; }
    bool release(int sym) {
        const unsigned flag = key_flag(sym);
        const bool consumed = (held_keys_ & flag) != 0;
        held_keys_ &= ~flag;
        return consumed;
    }

    void capture(int width, int height, unsigned time_ms) {
        if (pending_ < 0 || width <= 0 || height <= 0) return;
        const int index = pending_;
        pending_ = -1;
        if (!fbo_) glGenFramebuffers(1, &fbo_);
        GLint saved_draw = 0, saved_read = 0, saved_texture = 0, saved_active = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &saved_draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &saved_read);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &saved_active);
        GLint samples = 0;
        glGetIntegerv(GL_SAMPLE_BUFFERS, &samples);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved_texture);

        const float scale = std::min({1.f, 640.f / width, 360.f / height});
        const int w = std::max(1, int(width * scale)), h = std::max(1, int(height * scale));
        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
#ifdef __APPLE__
        const auto check_framebuffer = glCheckFramebufferStatus;
#else
        static const auto check_framebuffer = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(
            SDL_GL_GetProcAddress("glCheckFramebufferStatus"));
#endif
        bool complete = check_framebuffer &&
                        check_framebuffer(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        GLuint resolve_fbo = 0, resolve_tex = 0;
        const bool scissor = glIsEnabled(GL_SCISSOR_TEST);
        if (complete) {
            if (scissor) glDisable(GL_SCISSOR_TEST);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(saved_draw));
            // A multisample blit must resolve at the original dimensions.
            // Perform the downsample only after that resolve.
            if (samples>0) {
                glGenTextures(1, &resolve_tex);
                glBindTexture(GL_TEXTURE_2D, resolve_tex);
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
                glGenFramebuffers(1, &resolve_fbo);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_fbo);
                glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,resolve_tex,0);
                complete = check_framebuffer(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
                if (complete) {
                    glBlitFramebuffer(0,0,width,height,0,0,width,height,GL_COLOR_BUFFER_BIT,GL_NEAREST);
                    glBindFramebuffer(GL_READ_FRAMEBUFFER, resolve_fbo);
                    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_);
                }
            }
            if (complete) glBlitFramebuffer(0,0,width,height,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_LINEAR);
            if (scissor) glEnable(GL_SCISSOR_TEST);
        }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(saved_draw));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(saved_read));
        glBindTexture(GL_TEXTURE_2D, GLuint(saved_texture));
        glActiveTexture(GLenum(saved_active));
        if (resolve_fbo) glDeleteFramebuffers(1,&resolve_fbo);
        if (resolve_tex) glDeleteTextures(1,&resolve_tex);
        if (!complete) {
            glDeleteTextures(1, &tex);
            return;
        }

        Pin &pin = pins_[size_t(index)];
        if (pin.texture) glDeleteTextures(1, &pin.texture);
        pin = {tex, float(w) / h, time_ms};
        fprintf(stderr, "[review] pin %d at %u ms (%dx%d)\n", index + 1, time_ms,w,h);
    }

    void draw(render::OverlayRenderer &overlay, int width, int height) const {
        const float ink[4] = {.94f,.96f,1.f,1.f};
        const float panel[4] = {.025f,.04f,.065f,.96f};
        if (!open_) {
            std::string summary = "Review pins  ";
            for (unsigned i=0;i<pins_.size();++i) {
                auto &pin = pins_[i];
                if (i) summary += "    ";
                summary += std::to_string(i+1) + ": " + (pin.texture ? clock(pin.time_ms) : "empty");
            }
            overlay.rect(.016f,.02f,.53f,.077f,panel,width,height);
            overlay.label(summary,.028f,.037f,.023f,ink,width,height,false);
            return;
        }
        overlay.rect(.022f,.18f,.978f,.70f,panel,width,height);
        overlay.label("Replay review",.05f,.208f,.036f,ink,width,height,false);
        for (unsigned i=0;i<pins_.size();++i) {
            float x = .05f + float(i)*.304f;
            float y = .286f;
            const auto &pin = pins_[i];
            if (i<shown_ && pin.texture) {
                const float available_w=.286f, available_h=.30f;
                const float box_h=std::min(available_h,available_w*width/(height*pin.aspect));
                const float box_w=box_h*pin.aspect*height/width;
                const float left=x + (available_w-box_w)*.5f;
                overlay.texture_rect(pin.texture,left,y,left+box_w,y+box_h,width,height);
            }
            const std::string label=std::to_string(i+1) + "  " +
                (!pin.texture ? "Empty" : i<shown_ ? clock(pin.time_ms) : "Hidden");
            overlay.label(label,x,.595f,.026f,ink,width,height,false);
        }
        const char *hint = shown_==pins_.size() ? "Enter closes review" : "Enter reveals the next frame";
        overlay.label(hint,.05f,.645f,.025f,ink,width,height,false);
    }

    void shutdown() {
        clear();
        if (fbo_) glDeleteFramebuffers(1, &fbo_);
        fbo_ = 0;
    }

private:
    struct Pin {
        GLuint texture = 0;
        float aspect = 1.f;
        unsigned time_ms = 0;
    };
    std::array<Pin,3> pins_{};
    GLuint fbo_ = 0;
    uint32_t session_ = 0;
    int pending_ = -1;
    bool open_ = false;
    unsigned shown_ = 1, held_keys_ = 0;

    static unsigned key_flag(int sym) {
        switch (sym) {
        case SDLK_ESCAPE: return 1u;
        case SDLK_RETURN: return 2u;
        case SDLK_KP_ENTER: return 4u;
        case SDLK_SPACE: return 8u;
        default: return 0u;
        }
    }

    static std::string clock(unsigned ms) {
        char label[32];
        std::snprintf(label, sizeof label, "%u:%02u.%03u",ms/60000,(ms/1000)%60,ms%1000);
        return label;
    }

    void clear() {
        for (auto &p : pins_) {
            if (p.texture) glDeleteTextures(1, &p.texture);
            p={};
        }
        pending_ = -1;
        open_ = false;
    }
};
}  // namespace app
