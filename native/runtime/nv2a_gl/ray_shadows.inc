// SPDX-License-Identifier: GPL-2.0-only
// Included by ambient_occlusion.inc after D4's shared camera/receiver helpers.
extern "C" void GhRtCamera(float*);
namespace gh_rt {
constexpr unsigned maxTriangles = 196608;
static unsigned stride() { return 3*8*sizeof(float); }
constexpr GLsizeiptr bytes[] = {maxTriangles*96, maxTriangles*48, (3033369+3)*4, (3033369+5242880)*4+maxTriangles*8};
static GLuint buffers[4], programs[11], sampler;
static bool failed;
// The triangles of each picture go to a stream of their own, one of three, so the
// next picture can be drawn while the last is still being traced. Before one is
// used again its picture must be done; that also keeps the queue to two pictures.
static FILE* seqFile; static bool seqOn; static void seqTexture(GLuint t,unsigned w,unsigned h,int parts);   // see GH_RT_SEQ
constexpr int kStreams=3;
static GLuint streams[kStreams]; static GLsync passes[kStreams]; static int stream;
static unsigned latePass;
static void paceStream() {
    static const int used=[] { const char* e=getenv("GH_RT_STREAMS"); return e ? std::max(1,std::min(kStreams,atoi(e))) : kStreams; }();
    stream=(stream+1)%used; buffers[0]=streams[stream];
    GLsync& s=passes[stream]; if (!s) return;
    if (glClientWaitSync(s,0,0)==GL_TIMEOUT_EXPIRED) { ++latePass; LongCall wait("ray tracing, waiting for the card"); glClientWaitSync(s,GL_SYNC_FLUSH_COMMANDS_BIT,16000000ull); }
    glDeleteSync(s); s=nullptr;
}
static bool diagnostics() {
    static const bool v = getenv("GH_RT_TRACE") != nullptr;
    return v;
}
static void fail(const char* stage, GLenum error=GL_NO_ERROR) {
    Nv2aGlLog("RT disabled for session at %s (GL %#x)",stage,error);
    failed=true;
}
static void begin(unsigned offset, unsigned n) {
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffers[0],offset*stride(),n*stride());
    glBeginTransformFeedback(GL_TRIANGLES);
}
static void finish() {
    glEndTransformFeedback();
    glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,0,0,0,0);
}
// The view the picture is drawn with, taken from the draws themselves: c96..98
// carry each object's place in view space, and everything standing at the
// room's own origin shares one matrix, the camera's. The title's camera object
// (GhRtCamera) is already a frame ahead by the time a picture is shaded.
struct Seen { float m[12]; unsigned tris; };
static Seen seen[256]; static unsigned seenCount;
static void see(const float* m, unsigned n) {
    for (unsigned i=0;i<seenCount;i++) if (!memcmp(seen[i].m,m,48)) { seen[i].tris+=n; return; }
    if (seenCount<256) { memcpy(seen[seenCount].m,m,48); seen[seenCount++].tris=n; }
}
static bool rigid(const float* m);
static const Seen* view() {
    const Seen* best=nullptr;
    for (unsigned i=0;i<seenCount;i++) {
        if (rigid(seen[i].m) && (!best || seen[i].tris>best->tris)) best=&seen[i];
    }
    return best;
}
// Diagnostics: how long the card spends on each step (GH_RT_TRACE=1).
static void stamp(const char* what) {
    if (!diagnostics()) return;
    struct Row { GLuint q[24]={}; const char* name[24]={}; unsigned n=0; }; static Row rows[8]; static unsigned at=0, pictures=0; static std::vector<std::pair<const char*,double>> sums;
    Row* r=&rows[at];
    if (what) { if (r->n<24) { if (!r->q[0]) glGenQueries(24,r->q); r->name[r->n]=what; glQueryCounter(r->q[r->n++],GL_TIMESTAMP); } return; }
    at=(at+1)&7; r=&rows[at]; GLuint64 ready=0;   // the oldest of eight
    if (r->n>1) glGetQueryObjectui64v(r->q[r->n-1],GL_QUERY_RESULT_AVAILABLE,&ready);
    if (ready) {
        GLuint64 last=0;
        for (unsigned i=0;i<r->n;i++) { GLuint64 t=0; glGetQueryObjectui64v(r->q[i],GL_QUERY_RESULT,&t); if (i) { auto s=std::find_if(sums.begin(),sums.end(),[&](auto& e) { return !strcmp(e.first,r->name[i]); }); if (s==sums.end()) { sums.push_back({r->name[i],0.}); s=sums.end()-1; } s->second+=double(t-last)*1e-6; } last=t; }
        if (++pictures==120) { char line[900]; int n=0; for (auto& s : sums) n+=snprintf(line+n,sizeof line-n," %s %.2f",s.first,s.second/pictures); Nv2aGlLog("RT steps, ms:%s",line); sums.clear(); pictures=0; }
    }
    r->n=0;
}
#include "ray_mesh.inc"
#include "ray_grid.inc"
#include "ray_diffuse.inc"
static bool init() {
    if (failed) return false;
    if (buffers[0]) return true;
    glGenBuffers(4,buffers); streams[0]=buffers[0]; glGenBuffers(kStreams-1,streams+1);
    for (int i=1;i<kStreams;i++) { glBindBuffer(GL_SHADER_STORAGE_BUFFER,streams[i]); glBufferData(GL_SHADER_STORAGE_BUFFER,bytes[0],nullptr,GL_DYNAMIC_COPY); }
    for (int i=0;i<4;i++) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers[i]);
        glBufferData(GL_SHADER_STORAGE_BUFFER,bytes[i],nullptr,GL_DYNAMIC_COPY);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
    if (GLenum error=glGetError()) { fail("buffer allocation",error); return false; }
    const char* bodies[]={resetGrid,buildGrid,traceGrid,giReset,giBuild,giTrace,giFilter,giComposite,giAllocate,giFill,meshIngest};
    for (int i=0;i<11;i++) {
        const char* parts[]={i==10?"":i<3?common:giCommon,bodies[i]};
        GLuint shader=glCreateShader(GL_COMPUTE_SHADER);
        glShaderSource(shader,2,parts,nullptr); glCompileShader(shader);
        GLint ok=0; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        char msg[2048]={};
        if (!ok) {
            glGetShaderInfoLog(shader,sizeof msg,nullptr,msg); glDeleteShader(shader);
            fail(msg); return false;
        }
        GLuint p=programs[i]=glCreateProgram();
        glAttachShader(p,shader); glLinkProgram(p); glDeleteShader(shader);
        glGetProgramiv(p,GL_LINK_STATUS,&ok);
        if (!ok) { glGetProgramInfoLog(p,sizeof msg,nullptr,msg); fail(msg); return false; }
    }
    glGenSamplers(1,&sampler);
    glSamplerParameteri(sampler,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glSamplerParameteri(sampler,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    Nv2aGlLog("RT OpenGL triangle queries: shadows %.0f%%, diffuse %.0f%%, %s, GL %s",strength()*100,bounce()*100,glGetString(GL_RENDERER),glGetString(GL_VERSION));
    return true;
}
static bool fullView(const AoFrame&);
static bool start(PGRAPHState* pg, unsigned count, bool multi, bool lasting) {
    AoFrame& f=g_ao;
    if (strength()<=0 && bounce()<=0) return false;
    if (failed || f.done || f.rtOverflow || !f.world || f.cameras!=1 || f.epoch!=g_nv2a_present_epoch ||
        pg->gl_color_buffer!=f.tex || pg->surface_color.bound_w!=640 || pg->surface_color.bound_h!=480 ||
        pg->surface_type==NV097_SET_SURFACE_FORMAT_TYPE_SWIZZLE) return false;
    const uint32_t c=pg->regs[NV_PGRAPH_CONTROL_0];
    const uint32_t raster=pg->regs[NV_PGRAPH_SETUPRASTER];
    if (!(c & NV_PGRAPH_CONTROL_0_ZENABLE) || !(c & NV_PGRAPH_CONTROL_0_ZWRITEENABLE) ||
        c & (NV_PGRAPH_CONTROL_0_ALPHATESTENABLE | NV_PGRAPH_CONTROL_0_Z_PERSPECTIVE_ENABLE) ||
        pg->regs[NV_PGRAPH_BLEND] & NV_PGRAPH_BLEND_EN ||
        pg->regs[NV_PGRAPH_CONTROL_1] & NV_PGRAPH_CONTROL_1_STENCIL_TEST_ENABLE ||
        GET_MASK(pg->regs[NV_PGRAPH_CSV0_D],NV_PGRAPH_CSV0_D_MODE)!=2 ||
        GET_MASK(raster,NV_PGRAPH_SETUPRASTER_FRONTFACEMODE)!=POLY_MODE_FILL ||
        GET_MASK(raster,NV_PGRAPH_SETUPRASTER_BACKFACEMODE)!=POLY_MODE_FILL ||
        pg->primitive_mode<PRIM_TYPE_TRIANGLES || pg->primitive_mode>PRIM_TYPE_TRIANGLE_FAN) return false;
    float m[4]; const bool plain=AoReadCamera(pg->vsh_constants,m);
    if (!plain || memcmp(m,f.proj,sizeof m)) return false;
    if (memcmp(f.rtViewport,pg->vsh_constants[58],8) || memcmp(f.rtViewport+2,pg->vsh_constants[59],8)) return false;
    if (!legacyRays() && !fullView(f)) return false;   // a mirror's half-size picture gets no traced light
    GLenum mode=pg->shader_binding->gl_primitive_mode;
    auto faces=[&](unsigned n) { return mode==GL_TRIANGLES ? n/3 : n>=3 ? n-2 : 0u; };
    unsigned n=0;
    if (multi) { for (unsigned k=0;k<pg->draw_arrays_length;k++) n+=faces(pg->gl_draw_arrays_count[k]); }
    else n=faces(count);
    if (!n) return false;
    if (n>maxTriangles-f.rtCount) {
        f.rtOverflow=true;
        static bool told=false;
        if(!told) { Nv2aGlLog("RT: triangle budget exceeded, leaving this view unchanged"); told=true; }
        return false;
    }
    if (!init()) return false;
    static const bool idle=getenv("GH_RT_IDLE")!=nullptr; if (idle) return false;   // measuring: everything but the capture
    if (!f.rtCount) { paceStream(); newPicture(); }
    bool write; { LongCall room("ray tracing, storing a draw"); write=take(pg,n,multi,multi || lasting); }
    f.rtCount=std::max(1u,unsigned(alive.size())); ++f.rtDraws;
    return write;
}
#include "ray_history.inc"
// The light the title itself gives its characters' shadows wherever no lamp is close:
// the same direction in every room, high above and a little to one side. So the room's
// shadows lie as Cooper's own does. Short reach, low contrast.
static bool key(float out[3]) {
    const float a=legacyRays()?-0.42f:0.f,b=legacyRays()?1.f:0.925f,c=legacyRays()?0.33f:-0.38f;
    const float s=1.f/sqrtf(a*a+b*b+c*c);
    if (!legacyRays()) {
        if (!current) return false;
        for (int i=0;i<3;i++) out[i]=s*(a*current->m[4*i]+b*current->m[4*i+1]+c*current->m[4*i+2]);
        return true;
    }
    float q[4]; GhRtCamera(q);
    const float x=q[0], y=q[1], z=q[2], w=q[3], norm=x*x+y*y+z*z+w*w;
    if (!(norm>0.995f && norm<1.005f)) return false;
    out[0]=s*(a*(1-2*(y*y+z*z))+b*2*(x*y+z*w)+c*2*(x*z-y*w));
    out[1]=s*(a*2*(x*y-z*w)+b*(1-2*(x*x+z*z))+c*2*(y*z+x*w));
    out[2]=s*(a*2*(x*z+y*w)+b*2*(y*z-x*w)+c*(1-2*(x*x+y*y)));
    return true;
}
static bool fullView(const AoFrame& f) {
    const float* v=f.rtViewport;
    return v[0]>0 && v[0]<=640 && v[1]<0 && v[1]>=-480 && fabsf(v[2]-320)<4 && fabsf(v[3]-240)<4;
}
// c99..102 project to guest clip space. D4 then applies the viewport in
// its own vertex program. In widescreen c58.x is 240 on a 640-wide target.
// Keep the pixel-centre offset too. Apply the same inverse to both ends.
static bool camera(const AoFrame& f, Camera& out) {
    const float* v=f.rtViewport; if (!fullView(f)) return false;
    out={{f.proj[0]*v[0]/320.f,-f.proj[1]*v[1]/240.f,f.proj[2],f.proj[3]},
         {v[2]/320.f-1,1-v[3]/240.f}};
    return true;
}
static void dispatch(GLuint colour, GLuint depth, unsigned w, unsigned h, const float proj[4],
                     const float light[3], float gain, unsigned n, bool marks, const float* bias=nullptr) {
    if (!n || n>maxTriangles || gain<=0 || !init()) return;
    static GLuint shared[4] = {};
    if (!shared[0]) {
        shared[0]=AoProgram(kAoDistance,"rt linear distance");
        shared[1]=AoProgram(kAoMarks,"rt exclusion");
        shared[2]=AoProgram(kAoSmooth,"rt filter");
        shared[3]=AoProgram(kAoApply,"rt composite");
    }
    // Bounded query count even at 12x. D4's bilateral resolve works on the full colour surface.
    const unsigned div=(w+959)/960, x=(w+div-1)/div, y=(h+div-1)/div;
    static AoTargets t;
    glActiveTexture(GL_TEXTURE4);
    if (x!=t.w || y!=t.h) {
        GLuint old[]={t.distance,t.shade,t.smooth}; glDeleteTextures(3,old);
        t={AoTexture(GL_R32F,x,y),AoTexture(GL_R16,x,y),AoTexture(GL_R16,x,y),x,y};
    }
    if (!meshReady) { Camera c{{proj[0],proj[1],proj[2],proj[3]},{bias?bias[0]:0,bias?bias[1]:0}}; plainMesh(c,n); }
    bindMesh(n); stamp("-");
    glMemoryBarrier(GL_TRANSFORM_FEEDBACK_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glUseProgram(programs[0]); glDispatchCompute((279568+127)/128,1,1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    static const float longest=[] { const char* e=getenv("GH_RT_LIST"); const float n=float(e?std::max(1,atoi(e)):8192); return getenv("GH_RT_MARK")?-n:n; }();   // triangles looked at in one cell
    auto params=[&](GLuint p) {
        glUseProgram(p);
        glUniform4f(0,1.f/proj[0],1.f/proj[1],proj[2],proj[3]);
        glUniform4f(1,float(w),float(h),float(x),float(y));
        glUniform4f(2,light[0],light[1],light[2],gain);
        glUniform1i(3,n); glUniform1i(4,div);
        static const bool ab=getenv("GH_RT_AB")!=nullptr; static const float turns[3]={8192,8193,256};   // measuring: one after the other in one run
        const unsigned long long part=g_nv2a_present_epoch/240%3; static unsigned long long last=9; if (ab && last!=part) { last=part; Nv2aGlLog("RT list variant %.0f begins",turns[part]); }
        glUniform4f(5,bias?bias[0]:0,bias?bias[1]:0,float(turn),ab?turns[part]:longest);
    };
    params(programs[1]); setView(); glDispatchCompute((n+63)/64,1,1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    stamp("s.grid");
    for (int u=4;u<=6;u++) glBindSampler(u,sampler);
    glBindTexture(GL_TEXTURE_2D,colour);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    auto use=[](GLenum u,GLuint t){glActiveTexture(u);glBindTexture(GL_TEXTURE_2D,t);};
    auto compute=[&](int i,GLuint target,GLenum fmt) {
        const bool full=i==3;
        if (i<0) params(programs[2]);
        else {
            glUseProgram(shared[i]);
            glUniform4f(0,1.f/proj[0],1.f/proj[1],proj[2],proj[3]);
            glUniform4f(1,float(w),float(h),float(x),float(y));
            glUniform4f(2,0,gain,0,0); glUniform1i(3,div);
        }
        glBindImageTexture(0,target,0,GL_FALSE,0,full?GL_READ_WRITE:GL_WRITE_ONLY,fmt);
        glDispatchCompute(((full?w:x)+7)/8,((full?h:y)+7)/8,1);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    };
    use(GL_TEXTURE4,depth); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
    compute(0,t.distance,GL_R32F);
    if (marks) {
        glTexParameteri(GL_TEXTURE_2D,GL_DEPTH_STENCIL_TEXTURE_MODE,GL_STENCIL_INDEX);
        compute(1,t.distance,GL_R32F);
        glTexParameteri(GL_TEXTURE_2D,GL_DEPTH_STENCIL_TEXTURE_MODE,GL_DEPTH_COMPONENT);
    }
    stamp("s.distance"); use(GL_TEXTURE4,t.distance); compute(-1,t.shade,GL_R16); stamp("s.trace");
    static History kept; Camera cam{{proj[0],proj[1],proj[2],proj[3]},{bias?bias[0]:0,bias?bias[1]:0}};
    const GLuint calm=gather(kept,t.shade,t.distance,w,h,x,y,div,cam);
    use(GL_TEXTURE4,t.distance); use(GL_TEXTURE5,calm); stamp("s.history"); compute(2,t.smooth,GL_R16); stamp("s.smooth");
    if (seqOn) { const float d[2]={float(x),float(y)}; fwrite(d,4,2,seqFile); seqTexture(t.distance,x,y,1); seqTexture(t.smooth,x,y,1); }
    use(GL_TEXTURE4,depth); use(GL_TEXTURE5,t.distance); use(GL_TEXTURE6,t.smooth);
    compute(3,colour,GL_RGBA8); stamp("s.paint");
    remember(kept,t.distance);
    glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT|GL_TRANSFORM_FEEDBACK_BARRIER_BIT);
    glBindImageTexture(0,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA8);
    for (int u=6;u>=4;--u) { use(GL_TEXTURE0+u,0); glBindSampler(u,0); }
    for (unsigned i=0;i<5;i++) glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,0,0,0);
}
#include "ray_diffuse_pass.inc"
// Opt-in evidence only. Never read GPU data back on the play path.
static void snapshot(GLuint tex,unsigned w,unsigned h,const char* file) {
    if (w>3840 || h>2880) return;
    std::vector<unsigned char> pixels(size_t(w)*h*4);
    glGetTextureSubImage(tex,0,0,0,0,w,h,1,GL_BGRA,GL_UNSIGNED_BYTE,(GLsizei)pixels.size(),pixels.data());
    if(FILE* f=fopen(file,"wb")) {
        BITMAPFILEHEADER hdr={0x4d42,DWORD(54+pixels.size()),0,0,54};
        BITMAPINFOHEADER info={40,LONG(w),LONG(h),1,32,BI_RGB,DWORD(pixels.size())};
        fwrite(&hdr,sizeof hdr,1,f); fwrite(&info,sizeof info,1,f);
        fwrite(pixels.data(),pixels.size(),1,f); fclose(f);
    }
}
// GH_RT_SEQ=SECONDS: records 48 pictures in a row of traced light, distance and
// surface direction, with the view, from the first steady turn after that time.
static int seqLeft=48;
static void seqTexture(GLuint t,unsigned w,unsigned h,int parts) {
    std::vector<float> v(size_t(w)*h*parts);
    glGetTextureSubImage(t,0,0,0,0,w,h,1,parts==1?GL_RED:GL_RGBA,GL_FLOAT,(GLsizei)(v.size()*4),v.data()); fwrite(v.data(),4,v.size(),seqFile);
}
static void follow(const Camera& cam) {
    const Seen* v=current; float q[4]; GhRtCamera(q); static Seen last; static unsigned n,turning; static double worst,sum; static unsigned long long epoch;
    if (!v) { Nv2aGlLog("RT view: none among %u",seenCount); return; }
    const float x=q[0],y=q[1],z=q[2],w=q[3];
    const float g[3]={2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y)};   // the title's own: its back axis in the room
    auto angle=[](const float* a,const float* b) { const double d=a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; return acos(std::max(-1.0,std::min(1.0,d)))*57.29578; };
    const double off=angle(v->m+8,g), step=angle(v->m+8,last.m+8); worst=std::max(worst,off); sum+=off; turning=step>0.2 && step<8 ? turning+1 : 0;
    if (++n%30==0) { Nv2aGlLog("RT view: %s, %u written (%u moving, %u mirrored), %zu alive, %u of them out of sight, %zu kept in %u, %u agree, forgot %u times, corrected %u, bridged %u; %u matrices, title's camera off by %.3f degrees on average, %.3f at worst; last step %.3f",isKnown?"known":"guessed",written,movingCount,mirrorCount,alive.size(),awayCount,kept.size(),keptAt,stood,forgets,corrected,bridged,seenCount,sum/30,worst,step); sum=worst=0; }
    last=*v; epoch=g_nv2a_present_epoch;
    static const double after=[] { const char* e=getenv("GH_RT_SEQ"); return e?atof(e):0; }();
    static const DWORD begun=GetTickCount(); seqOn=false;
    if (after<=0 || !seqLeft || (!seqFile && ((GetTickCount()-begun)*0.001<after || (turning<5 && !getenv("GH_RT_SEQ_NOW"))))) return;
    if (!seqFile) { seqFile=fopen("rt-seq.bin","wb"); Nv2aGlLog("RT sequence begins"); }
    if (!seqFile) return;
    seqOn=true; --seqLeft; const float head[24]={v->m[0],v->m[1],v->m[2],v->m[3],v->m[4],v->m[5],v->m[6],v->m[7],v->m[8],v->m[9],v->m[10],v->m[11],q[0],q[1],q[2],q[3],cam.proj[0],cam.proj[1],cam.bias[0],cam.bias[1],float(epoch&0xffffff),float(v->tris),float(off),0};
    fwrite(head,4,24,seqFile);
}
static void apply(PGRAPHState* pg,unsigned w,unsigned h,float fade) {
    const AoFrame& f=g_ao;
    float L[3]={}; Camera cam{};
    if (!failed && !f.rtOverflow && f.rtCount && camera(f,cam) && (strength()>0 || bounce()>0)) settle(cam);
    struct Done { ~Done() { meshReady=false; } } done;
    { static FILE* f_=getenv("GH_RT_COUNT")?fopen("rt-count.txt","w"):nullptr; float a_,b_; memcpy(&a_,&f.rtViewport[2],4); memcpy(&b_,&f.rtViewport[3],4); if (f_ && fabsf(a_-320)<4 && fabsf(b_-240)<4) { fprintf(f_,"%llu %u %u %u %u\n",f.epoch,meshReady?unsigned(alive.size()):0u,awayCount,written,forgets); fflush(f_); } }   // test: what the rays can meet, picture by picture
    turn=legacyRays() ? 0 : (turn+1)&63; if (turn==0 && !legacyRays()) turn=64;
    const unsigned count=unsigned(alive.size());
    const bool shadow=meshReady && strength()>0 && key(L);
    if (failed || !meshReady || f.rtOverflow || !f.rtCount || (!shadow && bounce()<=0) || !camera(f,cam)) {
        static unsigned misses=0;
        if (diagnostics() && misses++%120==0)
            Nv2aGlLog("RT skipped epoch %llu: %u world, %u caster draws, %u triangles, failed %u overflow %u, viewport %.2f %.2f %.2f %.2f",
                f.epoch,f.world,f.rtDraws,f.rtCount,unsigned(failed),unsigned(f.rtOverflow),f.rtViewport[0],f.rtViewport[1],f.rtViewport[2],f.rtViewport[3]);
        return;
    }
    if (diagnostics()) follow(cam);
    static const unsigned capture=[] { const char* v=getenv("GH_RT_CAPTURE"); return v ? unsigned(atoi(v)) : 0u; }();
    static bool captured=false;
    const bool save=diagnostics() && w<=3840 && h<=2880 && capture && !captured && f.epoch>=capture && fade>=0.99f;
    if (save) snapshot(pg->gl_color_buffer,w,h,"rt-before.bmp");
    static GLuint q[8][2]={}; static unsigned frames=0,samples=0; static double sum=0;
    if (diagnostics()) {
        if (!q[0][0]) glGenQueries(16,&q[0][0]);
        if (frames>=8) {
            GLuint64 a=0,b=0,ready=0;
            glGetQueryObjectui64v(q[frames%8][1],GL_QUERY_RESULT_AVAILABLE,&ready);
            if (ready) {
                glGetQueryObjectui64v(q[frames%8][0],GL_QUERY_RESULT,&a);
                glGetQueryObjectui64v(q[frames%8][1],GL_QUERY_RESULT,&b);
                sum+=double(b-a)*1e-6; ++samples;
            }
        }
        if (frames%60==0) {
            Nv2aGlLog("RT epoch %llu: %u world, %u caster draws, %u triangles incl degenerates, key %.3f %.3f %.3f, %ux%u, mean compute %.3f ms (%u), pending %u",
                f.epoch,f.world,f.rtDraws,f.rtCount,L[0],L[1],L[2],w,h,samples?sum/samples:0,samples,latePass);
            samples=0;sum=0;latePass=0;
        }
        glQueryCounter(q[frames%8][0],GL_TIMESTAMP);
    }
    static const bool only=getenv("GH_RT_CAPTURE_ONLY")!=nullptr;   // measuring: capture without tracing
    if (shadow && !only) dispatch(pg->gl_color_buffer,pg->gl_zeta_buffer,w,h,cam.proj,L,0.32f*strength()*fade,count,f.marked!=0,cam.bias);
    if (bounce()>0 && !only) diffusePass(pg->gl_color_buffer,pg->gl_zeta_buffer,w,h,cam,bounce()*fade,count,f.marked!=0,save);
    if (diagnostics()) { glQueryCounter(q[frames%8][1],GL_TIMESTAMP); ++frames; }
    stamp(nullptr);
    if (seqOn && !seqLeft) { fclose(seqFile); Nv2aGlLog("RT sequence done"); }
    if (__glewFenceSync && __glewClientWaitSync && __glewDeleteSync)
    { if (passes[stream]) glDeleteSync(passes[stream]); passes[stream]=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0); }
    if (save) {
        snapshot(pg->gl_color_buffer,w,h,"rt-after.bmp"); captured=true;
        Nv2aGlLog("RT capture epoch %llu: %u triangles, %u caster draws, projection %g %g %g %g",
            f.epoch,f.rtCount,f.rtDraws,cam.proj[0],cam.proj[1],cam.proj[2],cam.proj[3]);
    }
}
} // namespace gh_rt

