// SPDX-License-Identifier: GPL-2.0-only
// Ray tracing is prepared at every start: shaders can also write out triangles, so
// the F10 menu can switch it on at any time. While both parts are off nothing is
// written out or traced, and no memory is set aside. GH_RT=0 leaves it out entirely.
#pragma once
#include "../live_settings.hpp"
namespace gh_rt {
inline float option(const char* name) {
        char buf[8] = {};
        DWORD n = GetEnvironmentVariableA(name, buf, sizeof buf);
        if (!n || n >= sizeof buf) return 0.f;
        char* end = nullptr;
        long x = strtol(buf, &end, 10);
        return *end || x <= 0 || x > 100 ? 0.f : x * 0.01f;
}
inline float startShadows() { static const float v=option("GH_RT_SHADOWS"); return v; }
inline float startBounce() { static const float v=option("GH_RT_BOUNCE"); return v; }
inline float strength() { return live::Now(live::RayShadows,startShadows()>0)>0 ? 1.f : 0.f; }   // on or off
inline float bounce() { return live::Now(live::RayBounce,int(startBounce()*100+0.5f))*0.01f; }
inline bool enabled() {   // the shaders are prepared for it
    static const bool asked=[] { char v[4]={}; return !(GetEnvironmentVariableA("GH_RT",v,sizeof v)==1 && v[0]=='0'); }();
    return asked && __glewBeginTransformFeedback && __glewEndTransformFeedback &&
        __glewTransformFeedbackVaryings && __glewBindBufferRange && __glewDispatchCompute &&
        __glewMemoryBarrier && __glewGenSamplers && __glewTexStorage2D && __glewBindImageTexture;
}
inline bool wanted() { return enabled() && (strength()>0 || bounce()>0); }   // switched on right now
inline void feedbackLayout(GLuint program) {
    // D4 normally overwrites positive W with 1 for manual interpolation.
    // Its reciprocal survives in the varyings, even outside the viewport.
    const GLchar* names[] = {"gl_Position", "g_vtx.inv_w", "rtPaint"};
    glTransformFeedbackVaryings(program, 3, names, GL_INTERLEAVED_ATTRIBS);
}
}

