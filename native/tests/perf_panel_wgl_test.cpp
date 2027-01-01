// SPDX-License-Identifier: GPL-2.0-only
// Hidden synthetic WGL test. No original game assets or gameplay process.
#include "../runtime/nv2a_gl/compat.h"
#include "../runtime/direct_present_bridge.hpp"
#include "../runtime/pacing_trace.hpp"
#include <vector>
#include <cstdarg>
extern "C" __declspec(noreturn) void Nv2aGlFail(const char* expr,const char* source,int line) {
    std::fprintf(stderr,"fixture: %s (%s:%d)\n",expr,source,line);std::exit(1);
}
static PROC Load(const char* name) {
    PROC p=wglGetProcAddress(name);
    if(!p || p==reinterpret_cast<PROC>(1) || p==reinterpret_cast<PROC>(2) ||
       p==reinterpret_cast<PROC>(3) || p==reinterpret_cast<PROC>(-1)) {
        p=GetProcAddress(GetModuleHandleW(L"opengl32.dll"),name);
    }
    if(!p && std::strcmp(name,"glFrameTerminatorGREMEDY")!=0)Nv2aGlFail("Missing GL entry point",name,0);
    return p;
}
#include "../runtime/nv2a_gl/gl_loader.inc"
static void Nv2aGlLog(const char* fmt,...) {
    va_list args;va_start(args,fmt); std::vfprintf(stderr,fmt,args);std::fputc('\n',stderr);va_end(args);
}
#define Nv2aGlUnknown(...) Nv2aGlFail("unexpected post failure",__FUNCTION__,__LINE__)

static GLuint PostCompile(GLenum type, const std::vector<const char*>& parts, const char* what, bool optional) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, GLsizei(parts.size()), parts.data(), nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = {}; glGetShaderInfoLog(s, sizeof log, nullptr, log);
        if (!optional) Nv2aGlUnknown("presenter shader %s failed to compile: %s", what, log);
        Nv2aGlLog("presenter: optional %s shader compile failed: %s", what, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
static GLuint PostProgram(const std::vector<const char*>& vs, const std::vector<const char*>& fs, const char* what, bool optional = false) {
    GLuint p = glCreateProgram(), v = PostCompile(GL_VERTEX_SHADER, vs, what, optional);
    if (!v) { glDeleteProgram(p); return 0; }
    GLuint f = PostCompile(GL_FRAGMENT_SHADER, fs, what, optional);
    if (!f) { glDeleteShader(v); glDeleteProgram(p); return 0; }
    glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDeleteShader(v); glDeleteShader(f);
    if (!ok) {
        char log[2048] = {}; glGetProgramInfoLog(p, sizeof log, nullptr, log);
        if (!optional) Nv2aGlUnknown("presenter program %s failed to link: %s", what, log);
        Nv2aGlLog("presenter: optional %s program link failed: %s", what, log);
        glDeleteProgram(p);
        return 0;
    }
    glUseProgram(p);
    for (int i = 0; i < 3; ++i) { char n[4] = {'t', char('0' + i), 0}; GLint l = glGetUniformLocation(p, n); if (l >= 0) glUniform1i(l, i); }
    return p;
}


#include "../runtime/nv2a_gl/gh_direct_overlay.inc"

static bool Near(GLubyte a,GLubyte b){return std::abs(int(a)-int(b))<=2;}
int main(){
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.style=CS_OWNDC;wc.lpfnWndProc=DefWindowProcW;wc.hInstance=instance;wc.lpszClassName=L"GhouliesGpuPanelFixture";
    assert(RegisterClassW(&wc));
    HWND hwnd=CreateWindowW(wc.lpszClassName,L"",WS_POPUP,0,0,640,480,nullptr,nullptr,instance,nullptr);
    assert(hwnd); HDC dc=GetDC(hwnd);assert(dc);
    PIXELFORMATDESCRIPTOR pfd{};pfd.nSize=sizeof pfd;pfd.nVersion=1;pfd.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;
    pfd.iPixelType=PFD_TYPE_RGBA;pfd.cColorBits=32;pfd.iLayerType=PFD_MAIN_PLANE;
    const int pf=ChoosePixelFormat(dc,&pfd);assert(pf&&SetPixelFormat(dc,pf,&pfd));
    HGLRC gl=wglCreateContext(dc);assert(gl&&wglMakeCurrent(dc,gl));
    LoadGlFunctions();glDrawBuffer(GL_BACK);glReadBuffer(GL_BACK);
    GhDirectOverlay overlay;overlay.Prepare();assert(!direct::panel_failures.load());
    RECT picture{0,0,640,480};
    glClearColor(0.05f,0.2f,0.35f,1.f);glClear(GL_COLOR_BUFFER_BIT);
    assert(!overlay.Draw(picture,480,0));
    GLubyte baseline[4]{};
    glReadPixels(34,446,1,1,GL_RGBA,GL_UNSIGNED_BYTE,baseline);
    assert(overlay.Draw(picture,480,1));
    overlay.Presented(1);
    GLubyte interior[4]{},outside[4]{},ghost[4]{};
    glReadPixels(34,446,1,1,GL_RGBA,GL_UNSIGNED_BYTE,interior);
    glReadPixels(300,300,1,1,GL_RGBA,GL_UNSIGNED_BYTE,outside);
    glReadPixels(26,451,1,1,GL_RGBA,GL_UNSIGNED_BYTE,ghost); // bright top of the ghost at y=28 from top
    assert(Near(outside[0],baseline[0])&&Near(outside[1],baseline[1])&&Near(outside[2],baseline[2]));
    assert(!Near(interior[1],baseline[1]) && ghost[1]>baseline[1]+90);
    assert(direct::panel_updates.load()==1 && direct::panel_presented.load()==1);
    assert(overlay.Draw(picture,480,1)&&direct::panel_updates.load()==1); // no repeated tile upload
    glClear(GL_COLOR_BUFFER_BIT);assert(!overlay.Draw(picture,480,2));
    glReadPixels(34,446,1,1,GL_RGBA,GL_UNSIGNED_BYTE,interior);
    assert(Near(interior[0],baseline[0])&&Near(interior[1],baseline[1])&&Near(interior[2],baseline[2]));
    assert(SwapBuffers(dc)&&glGetError()==GL_NO_ERROR);
    wglMakeCurrent(nullptr,nullptr);wglDeleteContext(gl);ReleaseDC(hwnd,dc);DestroyWindow(hwnd);
    std::printf("Synthetic hardware WGL passed: theme upright, clipped, untouched elsewhere, one tile refresh, no draw off, a real swap.\n");
}
