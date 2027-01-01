// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// This object is private to the shared presenter GL context and only draws
// into its WGL backbuffer after the completed picture blit. It never writes
// the retained/post texture, original renderer, game data, or frame dumps.
#include "../perf_panel.hpp"
class GhDirectOverlay {
    GLuint tex=0, program=0, vao=0;
    bool available=false;
    uint32_t mode=~0u;
    int64_t refreshed=0;
    perfpanel::History history{};
    perfpanel::Panel panel{};
    void Disable() {
        available=false;
        ++direct::panel_failures;
        Nv2aGlLog("direct WGL: FPS panel unavailable; direct presentation remains active");
    }
public:
    void Prepare() {
        // Warm once on creation of the actual owned child. Toggling F8 does
        // not create resources or compile a shader during gameplay.
        static const char* vs="#version 330\nout vec2 uv;\nvoid main(){"
          "uv=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));"
          "gl_Position=vec4(uv*2.0-1.0,0.0,1.0);}";
        static const char* fs="#version 330\nuniform sampler2D t0;in vec2 uv;out vec4 o;"
          "void main(){o=texture(t0,vec2(uv.x,1.0-uv.y));}";
        program=PostProgram({vs},{fs},"direct FPS panel",true);
        if(!program){for(unsigned i=0;i<8&&glGetError()!=GL_NO_ERROR;++i){} Disable();return;}
        glGenVertexArrays(1,&vao);
        glActiveTexture(GL_TEXTURE0);
        glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,perfpanel::Panel::width,perfpanel::Panel::height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glBindTexture(GL_TEXTURE_2D,0);glUseProgram(0);
        LARGE_INTEGER f{};QueryPerformanceFrequency(&f);history.frequency=f.QuadPart;
        const GLenum error=glGetError();
        available=vao&&tex&&history.frequency>0&&error==GL_NO_ERROR;
        if(!available){for(unsigned i=0;i<8&&glGetError()!=GL_NO_ERROR;++i){} Disable();}
        else Nv2aGlLog("direct WGL: GPU FPS panel ready (bounded updates, no frame readback)");
    }
    bool Draw(RECT p,int client_h,uint32_t m) {
        if(!available || !(m&1))return false;
        if(mode!=m){mode=m;history.Clear();refreshed=0;}
        const int unit=std::max(2,int(p.bottom-p.top)/420), shift=6*unit;
        constexpr int pw=perfpanel::Panel::width, ph=perfpanel::Panel::height;
        // Do not leak into the letterbox or crop the panel in a tiny window.
        if(p.right-p.left<shift+pw*unit||p.bottom-p.top<shift+ph*unit)return false;
        const auto now=pace::Qpc();
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);glBindSampler(0,0);
        if(!refreshed||now-refreshed>=history.frequency/4) {
            panel.Draw(history,now,direct::panel_rate.load(std::memory_order_relaxed));
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ALIGNMENT,4);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,pw,ph,GL_RGBA,GL_UNSIGNED_BYTE,panel.rgba.data());
            refreshed=now;
            ++direct::panel_updates;
        }
        glViewport(p.left+shift,client_h-p.top-shift-ph*unit,pw*unit,ph*unit);
        glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);glBlendEquation(GL_FUNC_ADD);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(program);glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES,0,3);
        glBindVertexArray(0);glUseProgram(0);glDisable(GL_BLEND);glBindTexture(GL_TEXTURE_2D,0);
        const GLenum error=glGetError();
        if(error!=GL_NO_ERROR){for(unsigned i=0;i<8&&glGetError()!=GL_NO_ERROR;++i){} Disable();return false;}
        return true;
    }
    void Presented(uint64_t content) {
        ++direct::panel_presented;
        if(content>history.last_content)history.Add(content,pace::Qpc(),perfpanel::step_ms.exchange(0,std::memory_order_relaxed));
    }
};
// The F10 menu (game_menu.inc) laid over the backbuffer, one screen pixel per pixel.
class GhMenuPanel {
    GLuint tex=0, program=0, vao=0; unsigned version=0; int w=0,h=0,x=0,y=0; bool shown=false, failed=false;
public:
    void Draw(RECT p,int client_h) {
        if(failed)return;
        if(live::panel_version.load(std::memory_order_acquire)!=version){
            AcquireSRWLockShared(&live::panel_lock);
            const live::Panel& q=live::panel; version=q.version; shown=q.shown;
            if(shown){
                if(!program){
                    static const char* fs="#version 330\nuniform sampler2D t0;uniform vec2 at;out vec4 o;"
                      "void main(){ivec2 s=textureSize(t0,0);ivec2 q=ivec2(gl_FragCoord.xy-at);o=texelFetch(t0,ivec2(q.x,s.y-1-q.y),0);}";
                    program=PostProgram({kPostVs},{fs},"menu",true);
                    glGenVertexArrays(1,&vao);glGenTextures(1,&tex);
                }
                glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ALIGNMENT,4);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
                if(q.w!=w||q.h!=h){
                    w=q.w;h=q.h;glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
                    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
                    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_BGRA,GL_UNSIGNED_BYTE,q.pixels.data());
                }else glTexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,GL_BGRA,GL_UNSIGNED_BYTE,q.pixels.data());
                x=q.x;y=q.y;
            }
            ReleaseSRWLockShared(&live::panel_lock);
        }
        if(!shown)return;
        if(!program){failed=true;Nv2aGlLog("menu: cannot be drawn on this graphics driver");return;}
        const int left=p.left+x, bottom=client_h-p.top-y-h;
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);glBindSampler(0,0);
        glViewport(left,bottom,w,h);
        glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);glBlendEquation(GL_FUNC_ADD);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(program);glUniform2f(glGetUniformLocation(program,"at"),float(left),float(bottom));glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES,0,3);
        glBindVertexArray(0);glUseProgram(0);glDisable(GL_BLEND);glBindTexture(GL_TEXTURE_2D,0);
        if(glGetError()!=GL_NO_ERROR){for(unsigned i=0;i<8&&glGetError()!=GL_NO_ERROR;++i){} failed=true;Nv2aGlLog("menu: drawing failed");}
    }
};
