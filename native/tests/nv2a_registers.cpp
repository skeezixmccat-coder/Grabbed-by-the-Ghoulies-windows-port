#include <array>
// Tests the renderer's real MMIO handlers, without game data or a visible window.
#include <stdexcept>
#include <cstdarg>
#include "../runtime/nv2a_gl/nv2a_shaders_common.h"
#define NV2A_SYNTHETIC_TEST
#include "../runtime/nv2a_gl/nv2a_gl.cpp"

extern "C" unsigned long long g_harvest_all_calls=0, g_harvest_block_calls=0;
struct ExpectedStop {};
extern "C" __declspec(noreturn) void Nv2aGlUnknown(const char*, ...) { throw ExpectedStop{}; }
extern "C" __declspec(noreturn) void Nv2aGlFail(const char* what, const char*, int) { throw std::runtime_error(what); }
extern "C" void update_irq(NV2AState*) {}
extern "C" void Nv2aGlPresent(NV2AState*) { throw std::runtime_error("unexpected presentation"); }
extern "C" void Nv2aGlLog(const char* fmt, ...) {
    if (!getenv("GH_RT_ONLY")) return;
    va_list v; va_start(v,fmt); vprintf(fmt,v); va_end(v); puts("");
}
extern "C" void Nv2aWakeGpuThread() {}   // gpu.inc: wakes the idle GPU thread for a fence request
extern "C" bool Nv2aGlTraceEnabled() { return false; }
// Guest-write tracking is provided by the runtime (gpu.inc); this fixture has
// a synthetic generation advance for texture-memory visibility checks.
static uint64_t g_test_memory_generation = 1;
static bool g_test_pending_write = false;
static unsigned g_test_harvest_calls = 0;
static uint8_t* g_test_write_watch = nullptr;
// Per-page generations as in gpu.inc; one shared counter unless a test asks.
static bool g_test_page_generations = false;
static uint64_t g_test_page_gen[8] = {};
static uint64_t TestRangeGeneration(uint32_t start, uint32_t size) {
    if (!g_test_page_generations) return g_test_memory_generation;
    uint64_t g=0; for (unsigned p=start>>12;p<=(start+size-1)>>12;++p) g=std::max(g,g_test_page_gen[p]); return g;
}
static uint64_t TestStamp(uint32_t start, uint32_t size) {
    ++g_test_memory_generation;
    if (g_test_page_generations) for (unsigned p=start>>12;p<=(start+size-1)>>12;++p) g_test_page_gen[p]=g_test_memory_generation;
    return g_test_memory_generation;
}
extern "C" uint64_t Nv2aGlHarvestRange(uint32_t start, uint32_t size) {
    ++g_test_harvest_calls;
    if (g_test_write_watch) {
        void* pages[4]={}; ULONG_PTR count=4; ULONG granularity=0;
        unsigned lo=start & ~4095u, hi=(start+size+4095u)&~4095u;
        if (GetWriteWatch(WRITE_WATCH_FLAG_RESET,g_test_write_watch+lo,hi-lo,pages,&count,&granularity)) throw std::runtime_error("fixture write watch failed");
        if (count) ++g_test_memory_generation;
        if (g_test_page_generations) for (ULONG_PTR i=0;i<count;++i) g_test_page_gen[(static_cast<uint8_t*>(pages[i])-g_test_write_watch)>>12]=g_test_memory_generation;
    }
    if (g_test_pending_write && start < 48 && uint64_t(start) + size > 32) { ++g_test_memory_generation; g_test_pending_write=false; }
    return g_test_memory_generation;
}
extern "C" uint64_t Nv2aGlHarvestAll() { return Nv2aGlHarvestRange(0, 0x4000000); }
extern "C" uint64_t Nv2aGlCurrentGeneration(uint32_t a, uint32_t n) { return TestRangeGeneration(a,n); }
extern "C" uint64_t Nv2aGlWriteGeneration() { return g_test_memory_generation; }
// As gpu.inc: the touched 1 MiB blocks, each once per texture-fetch epoch.
// GH_RC3_HARVEST_ALL=1 runs the fixture with RC3's whole-memory scan instead.
extern "C" uint64_t g_texture_fetch_epoch;
extern "C" bool Nv2aHarvestWhole() { static const bool on = getenv("GH_RC3_HARVEST_ALL") != nullptr; return on; }
extern "C" void Nv2aGlHarvestBlocks(uint32_t start, uint32_t size) {
    static uint64_t seen[64] = {};
    if (!size) return;
    for (uint32_t b = start >> 20; b <= (start + size - 1) >> 20 && b < 64; ++b)
        if (seen[b] != g_texture_fetch_epoch) { seen[b] = g_texture_fetch_epoch; Nv2aGlHarvestRange(b << 20, 1u << 20); }
}
extern "C" { int g_ab_arm = 0; bool Nv2aAbNamed(const char*) { return false; } void Nv2aAbFrame(double) {} }   // lab A/B (runtime only)
extern "C" uint64_t Nv2aGlStampRange(uint32_t a, uint32_t n) { return TestStamp(a,n); }
extern "C" void Nv2aGlDumpProgram(unsigned, const char*) {}   // F9 draw dump writes shader text (runtime only)
extern "C" uint64_t Nv2aGlRangeGeneration(uint32_t a, uint32_t n) { return TestRangeGeneration(a,n); }
extern "C" void GhRtCamera(float* q) { q[0]=-sinf(0.145f); q[1]=q[2]=0; q[3]=cosf(0.145f); }
extern "C" unsigned long long g_nv2a_present_epoch = 0;
extern "C" unsigned long long g_barrier_causes[130] = {};
extern "C" bool Nv2aFlipTooEarly() { return false; }   // frame limit (runtime only)
extern "C" { CONDITION_VARIABLE g_field_edge = CONDITION_VARIABLE_INIT; }
extern "C" long long g_gpu_idle_ticks = 0;   // pusher diagnostics (runtime only)
extern "C" void Nv2aGlDumpTexture(uint32_t, unsigned, unsigned, unsigned, unsigned, unsigned) {}
extern "C" void Nv2aGlDumpShader(const char*, const char*) {}
// Effects prepared from the disc (effect_disc.inc, runtime only): the tests have no disc.
#include "../runtime/nv2a_gl/effect_source.h"
extern "C" const char* GhEffectsFromDisc(EffectSink, void*) { return "no disc in the tests"; }
extern "C" uint64_t GhDiscStamp() { return 0; }
extern "C" const char* GhEffectFileName(uint32_t) { return nullptr; }
extern "C" uint32_t GhBuiltInVertex(uint32_t, const uint32_t**) { return 0; }
extern "C" bool GhBuiltInColour(uint32_t, EffectSource*) { return false; }

static void CheckAt(bool ok, int line) { if (!ok) throw std::runtime_error("check failed at nv2a_registers.cpp line " + std::to_string(line)); }
#define Check(ok) CheckAt((ok), __LINE__)
static void Write(unsigned index, unsigned value) {
    Nv2aGlWrite(NV_PGRAPH_RDI_INDEX, index);
    Nv2aGlWrite(NV_PGRAPH_RDI_DATA, value);
}
template<class Fn> static void Stops(Fn fn) {
    try { fn(); } catch (const ExpectedStop&) {
        // Production stops the process. The fixture unwinds the one MMIO lock.
        qemu_mutex_unlock(&g_nv2a_gl_state.pgraph.pgraph_lock);
        return;
    }
    throw std::runtime_error("unsupported operation succeeded");
}

// Synthetic DXT blocks deliberately poison padding texels. Sampling the edge
// must use the logical 1/2-row or 1/2-column image, not its padded storage.
// Transform feedback checks actual generated fixed-function vertex output.
// Non-unit W distinguishes post-divide viewport translation from adding it
// to the pre-divide numerator without homogeneous scaling.
static void TestAnisotropy() {
    SetEnvironmentVariableA("GH_ANISOTROPY","16"); Nv2aAnisotropyInit();
    Check(g_anisotropy>=1 && g_anisotropy<=16);
    Check(Nv2aTextureAnisotropy(GL_TEXTURE_2D,true,GL_LINEAR_MIPMAP_LINEAR,GL_LINEAR)==g_anisotropy);
    Check(Nv2aTextureAnisotropy(GL_TEXTURE_2D,false,GL_LINEAR_MIPMAP_LINEAR,GL_LINEAR)==1);
    Check(Nv2aTextureAnisotropy(GL_TEXTURE_2D,true,GL_NEAREST,GL_NEAREST)==1);
    Check(Nv2aTextureAnisotropy(GL_TEXTURE_CUBE_MAP,true,GL_LINEAR_MIPMAP_LINEAR,GL_LINEAR)==1);
    GLuint texture; glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture);
    Nv2aApplyAnisotropy(GL_TEXTURE_2D,g_anisotropy);
    if(g_anisotropy_supported) { GLfloat v=0;glGetTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_MAX_ANISOTROPY_EXT,&v);Check(v==g_anisotropy); }
    Nv2aApplyAnisotropy(GL_TEXTURE_2D,1);
    if(g_anisotropy_supported) { GLfloat v=0;glGetTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_MAX_ANISOTROPY_EXT,&v);Check(v==1); }
    Check(glGetError()==GL_NO_ERROR); glDeleteTextures(1,&texture);
    SetEnvironmentVariableA("GH_ANISOTROPY","3");
    bool rejected=false;try {Nv2aAnisotropyInit();}catch(const ExpectedStop&){rejected=true;}Check(rejected);
    SetEnvironmentVariableA("GH_ANISOTROPY",nullptr);Nv2aAnisotropyInit();Check(g_anisotropy==1);
}

static void TestEmptyDraw() {
    auto* d=&g_nv2a_gl_state; auto* pg=&d->pgraph;
    uint32_t objects[8]={0,0,0,0,0x97,0,0,0};
    d->pramin.ramin_ptr=reinterpret_cast<uint8_t*>(objects); d->pramin.ramin_size=sizeof objects;
    pgraph_handle_method(d,0,0,16);
    GLuint tex,fbo,query; glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
    uint8_t sentinel[4]={17,34,51,255}; glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,sentinel);
    glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glGenQueries(1,&query); pg->gl_zpass_pixel_count_queries=&query; pg->gl_zpass_pixel_count_query_count=1;
    auto saved=pgraph_draw_state_update;
    pgraph_draw_state_update=[](NV2AState* d) {
        if(d->pgraph.zpass_pixel_count_enable) glBeginQuery(GL_SAMPLES_PASSED,d->pgraph.gl_zpass_pixel_count_queries[0]);
    };
    pg->draw_begin_active=false; pg->opengl_enabled=true;
    for(bool query_enabled : {false,true}) {
        pg->zpass_pixel_count_enable=query_enabled;
        pg->surface_color.draw_dirty=pg->surface_zeta.draw_dirty=false;
        pgraph_handle_method(d,0,NV097_SET_BEGIN_END,PRIM_TYPE_TRIANGLES);
        Check(pg->draw_begin_active && !pg->surface_color.draw_dirty);
        pgraph_handle_method(d,0,NV097_SET_BEGIN_END,0);
        Check(!pg->draw_begin_active && !pg->surface_color.draw_dirty && !pg->surface_zeta.draw_dirty);
        if(query_enabled) { GLuint samples=1; glGetQueryObjectuiv(query,GL_QUERY_RESULT,&samples); Check(samples==0); }
        uint8_t got[4]={}; glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,got); Check(!memcmp(got,sentinel,4));
    }
    try { pgraph_handle_method(d,0,NV097_SET_BEGIN_END,0); throw std::runtime_error("unpaired END accepted"); }
    catch(const ExpectedStop&) {}
    pgraph_draw_state_update=saved; pg->zpass_pixel_count_enable=false;
    pg->gl_zpass_pixel_count_queries=nullptr; pg->gl_zpass_pixel_count_query_count=0;
    glBindFramebuffer(GL_FRAMEBUFFER,0); glDeleteQueries(1,&query); glDeleteTextures(1,&tex); glDeleteFramebuffers(1,&fbo);
    Check(glGetError()==GL_NO_ERROR);
    puts("PASS: empty BEGIN/END preserves framebuffer and dirty flags, closes zero-sample query; unmatched END fails");
}

// Exercise production GLSL with non-symmetric packed bytes and a colour grid.
static void TestDotTextures() {
    auto deleteProgram=reinterpret_cast<PFNGLDELETEPROGRAMPROC>(Load("glDeleteProgram"));
    auto deleteShader=reinterpret_cast<PFNGLDELETESHADERPROC>(Load("glDeleteShader"));
    GLuint fbo,target,source,vao; glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenTextures(1,&target); glBindTexture(GL_TEXTURE_2D,target);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,1,1,0,GL_RGBA,GL_FLOAT,nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,target,0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    float grid[16*4]; for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
        float* p=&grid[(y*4+x)*4]; p[0]=x/3.f; p[1]=y/3.f; p[2]=(x+y)/6.f; p[3]=1;
    }
    glGenTextures(1,&source); glBindTexture(GL_TEXTURE_2D,source);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,4,4,0,GL_RGBA,GL_FLOAT,grid);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenVertexArrays(1,&vao); glBindVertexArray(vao);
    glViewport(0,0,1,1); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    auto compile=[](GLenum type,const char* text) {
        GLuint shader=glCreateShader(type); glShaderSource(shader,1,&text,nullptr); glCompileShader(shader);
        GLint ok; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok) { char log[4096]; glGetShaderInfoLog(shader,sizeof log,nullptr,log); throw std::runtime_error(log); }
        return shader;
    };
    const char* vs="#version 330\n" STRUCT_VERTEX_DATA
        "noperspective out VertexData g_vtx; uniform vec4 coords[4];\n"
        "void main(){ vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2); gl_Position=vec4(p*2-1,0,1);"
        "g_vtx.inv_w=1; g_vtx.D0=vec4(0); g_vtx.D1=vec4(0); g_vtx.Fog=0;"
        "g_vtx.T0=coords[0]; g_vtx.T1=coords[1]; g_vtx.T2=coords[2]; g_vtx.T3=coords[3]; }";
    GLuint vertex=compile(GL_VERTEX_SHADER,vs); unsigned cases=0;
    for(bool linear : {false,true}) for(unsigned stage : {2u,3u}) for(unsigned map : {0u,4u}) for(bool dotColour : {false,true}) {
        PshState state={};
        state.shader_stage_program=4|(0x11<<((stage-1)*5))|(9<<(stage*5));
        state.other_stage_input=(map<<((stage-2)*4))|(map<<((stage-1)*4));
        state.rect_tex[stage]=linear;
        unsigned output=8+(dotColour ? stage-1 : stage);
        state.final_inputs_0=output; state.final_inputs_1=(output|0x10)<<8;
        QString* generated=psh_translate(state); GLuint fragment=compile(GL_FRAGMENT_SHADER,qstring_get_str(generated)); qobject_unref(generated);
        GLuint program=glCreateProgram(); glAttachShader(program,vertex); glAttachShader(program,fragment); glLinkProgram(program);
        GLint linked=0; glGetProgramiv(program,GL_LINK_STATUS,&linked); Check(linked!=0); glUseProgram(program); for(int k=0;k<4;++k){ char nm[16]; sprintf(nm,"texScale%d",k); GLint l=glGetUniformLocation(program,nm); if(l>=0) glUniform1f(l,1.0f); }
        char sampler[32]; sprintf(sampler,"texSamp%u",stage); glUniform1i(glGetUniformLocation(program,sampler),0);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,source);
        for(unsigned packed : {0x00314059u,0x40c0a055u,0x80e0107fu,0xff2040ffu}) {
            float coords[4][4]={};
            coords[0][0]=((packed>>16)&255)/255.f; coords[0][1]=((packed>>8)&255)/255.f;
            coords[0][2]=(packed&255)/255.f; coords[0][3]=(packed>>24)/255.f;
            float scale=linear?4.f:1.f;
            coords[stage-1][0]=scale; coords[stage][1]=scale;
            // Include the implicit HILO z=1 term and non-unit Q (no divide).
            coords[stage-1][2]=.1f*scale; coords[stage][2]=.05f*scale; coords[stage-1][3]=coords[stage][3]=4;
            glUniform4fv(glGetUniformLocation(program,"coords"),4,&coords[0][0]); glDrawArrays(GL_TRIANGLES,0,3);
            float got[4]; glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,got);
            float a,b;
            if(map==4) { a=(packed>>16)/65535.f+.1f; b=(packed&65535)/65535.f+.05f; }
            else { a=coords[0][0]+.1f*coords[0][2]; b=coords[0][1]+.05f*coords[0][2]; }
            int x=std::min(3,int(a*4)),y=std::min(3,int(b*4));
            for(int c=0;c<4;c++) if(fabsf(got[c]-(dotColour?0.f:grid[(y*4+x)*4+c]))>.0001f)
                throw std::runtime_error("dot texture result differs from golden coordinate/zero colour");
            ++cases;
        }
        deleteProgram(program); deleteShader(fragment);
    }
    // Pixel coordinates must survive a 2D host target, projective Q and
    // repeat/mirror addressing. Poisoned padding catches a lost guest pitch.
    uint32_t linearPixels[8]={0xff0000ff,0xff00ff00,0xff123456,0xff123456,
                              0xffff0000,0xffffffff,0xff123456,0xff123456};
    TextureShape shape={}; shape.color_format=0x12; shape.dimensionality=2;
    shape.width=shape.height=2; shape.depth=shape.levels=1; shape.pitch=16;
    glPixelStorei(GL_UNPACK_ROW_LENGTH,7); glPixelStorei(GL_UNPACK_ALIGNMENT,8);
    TextureBinding* linearTexture=generate_texture(shape,reinterpret_cast<uint8_t*>(linearPixels),nullptr);
    GLint row,alignment; glGetIntegerv(GL_UNPACK_ROW_LENGTH,&row); glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);
    Check(row==7 && alignment==8 && linearTexture->gl_target==GL_TEXTURE_2D);
    glPixelStorei(GL_UNPACK_ROW_LENGTH,0); glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    PshState linearState={}; linearState.shader_stage_program=1; linearState.rect_tex[0]=true;
    linearState.final_inputs_0=8; linearState.final_inputs_1=0x1800;
    QString* linearCode=psh_translate(linearState); GLuint linearFrag=compile(GL_FRAGMENT_SHADER,qstring_get_str(linearCode)); qobject_unref(linearCode);
    GLuint linearProgram=glCreateProgram(); glAttachShader(linearProgram,vertex); glAttachShader(linearProgram,linearFrag); glLinkProgram(linearProgram);
    GLint linearLinked=0; glGetProgramiv(linearProgram,GL_LINK_STATUS,&linearLinked); Check(linearLinked!=0); glUseProgram(linearProgram);
    glUniform1i(glGetUniformLocation(linearProgram,"texSamp0"),0); { GLint l=glGetUniformLocation(linearProgram,"texScale0"); if(l>=0) glUniform1f(l,1.0f); } glBindTexture(GL_TEXTURE_2D,linearTexture->gl_texture);
    const float border[4]={.25f,.5f,.75f,1}; glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
    unsigned linearCases=0;
    for(GLenum wrap : {GL_REPEAT,GL_MIRRORED_REPEAT,GL_CLAMP_TO_EDGE,GL_CLAMP_TO_BORDER})
    for(GLenum filter : {GL_NEAREST,GL_LINEAR}) for(float q : {1.f,2.f}) {
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,wrap); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,wrap);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
        for(int y=-1;y<3;++y) for(int x=-1;x<3;++x) {
            float coords[4][4]={}; coords[0][0]=(x+.5f)*q; coords[0][1]=(y+.5f)*q; coords[0][3]=q;
            glUniform4fv(glGetUniformLocation(linearProgram,"coords"),4,&coords[0][0]); glDrawArrays(GL_TRIANGLES,0,3);
            float got[4]; glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,got);
            int ix=x,iy=y;
            if(wrap==GL_REPEAT) { ix=(x+2)%2; iy=(y+2)%2; }
            else { ix=std::min(1,std::max(0,x)); iy=std::min(1,std::max(0,y)); }
            bool atBorder=wrap==GL_CLAMP_TO_BORDER && (x<0||x>1||y<0||y>1);
            uint32_t pixel=linearPixels[iy*4+ix]; const unsigned shifts[]={16,8,0,24};
            for(unsigned c=0;c<4;++c) {
                float expected=atBorder?border[c]:((pixel>>shifts[c])&255)/255.f;
                if(fabsf(got[c]-expected)>.003f) throw std::runtime_error("linear texture wrap/pitch/pixel-coordinate sampling failed");
            }
            ++linearCases;
        }
    }
    Check(glGetError()==GL_NO_ERROR); texture_binding_destroy(linearTexture); deleteProgram(linearProgram); deleteShader(linearFrag);
    printf("PASS: %u real-GL linear texture samples, repeat/mirror/edge/border, pitch, filter and projective Q\n",linearCases);

    // Depth replacement must actually update/test the depth attachment.
    GLuint depth; glGenTextures(1,&depth); glBindTexture(GL_TEXTURE_2D,depth);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT32F,1,1,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,depth,0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LESS);
    for(unsigned stage : {2u,3u}) for(unsigned map : {0u,4u}) {
        PshState state={}; state.shader_stage_program=4|(0x11<<((stage-1)*5))|(0xa<<(stage*5));
        state.other_stage_input=(map<<((stage-2)*4))|(map<<((stage-1)*4));
        state.final_inputs_0=8; state.final_inputs_1=0x1800;
        QString* generated=psh_translate(state); GLuint fragment=compile(GL_FRAGMENT_SHADER,qstring_get_str(generated)); qobject_unref(generated);
        GLuint program=glCreateProgram(); glAttachShader(program,vertex); glAttachShader(program,fragment); glLinkProgram(program);
        GLint linked=0; glGetProgramiv(program,GL_LINK_STATUS,&linked); Check(linked!=0); glUseProgram(program); for(int k=0;k<4;++k){ char nm[16]; sprintf(nm,"texScale%d",k); GLint l=glGetUniformLocation(program,nm); if(l>=0) glUniform1f(l,1.0f); }
        for(GLenum func : {GL_LESS,GL_ALWAYS}) for(float z : {0.f,.25f,.5f,.9f,1.f,-.25f,1.25f}) for(float w : {0.f,1.f,2.f}) {
            glDepthFunc(func);
            float coords[4][4]={}; coords[0][0]=coords[0][1]=coords[0][2]=coords[0][3]=1;
            coords[stage-1][0]=z; coords[stage][0]=w;
            glUniform4fv(glGetUniformLocation(program,"coords"),4,&coords[0][0]);
            glClearDepth(.75); glClearColor(.125f,.125f,.125f,.125f); glClear(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
            glDrawArrays(GL_TRIANGLES,0,3);
            float got=0,color[4]; glReadPixels(0,0,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&got); glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,color);
            float value=w==0 ? 1.f : z/w; bool pass=value>=0 && value<=1 && (func==GL_ALWAYS || value<.75f);
            if(fabsf(got-(pass?value:.75f))>.0001f || fabsf(color[0]-(pass?1.f:.125f))>.0001f)
                throw std::runtime_error("DOT_ZW depth replacement/test/discard differs from golden result");
            ++cases;
        }
        deleteProgram(program); deleteShader(fragment);
    }
    glDisable(GL_DEPTH_TEST); glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,0,0); glDeleteTextures(1,&depth);
    for(unsigned map : {1u,2u,3u}) {   // signed byte mappings (xemu sign1/2/3): generate and compile
        PshState state={}; state.shader_stage_program=4|(0x11<<5); state.other_stage_input=map; state.final_inputs_0=9;
        QString* generated=psh_translate(state); GLuint fragment=compile(GL_FRAGMENT_SHADER,qstring_get_str(generated)); qobject_unref(generated);
        deleteShader(fragment);
    }
    for(unsigned map : {5u,6u,7u}) {
        PshState state={}; state.shader_stage_program=4|(0x11<<5); state.other_stage_input=map; state.final_inputs_0=9;
        try { psh_translate(state); throw std::runtime_error("unsupported dot mapping accepted"); } catch(const ExpectedStop&) {}
    }
    glUseProgram(0); glBindFramebuffer(GL_FRAMEBUFFER,0); deleteShader(vertex);
    glDeleteTextures(1,&source); glDeleteTextures(1,&target); glDeleteFramebuffers(1,&fbo);
    Check(glGetError()==GL_NO_ERROR);
    printf("PASS: %u real-GL dot/HILO dependent texture/depth samples and zero combiner colours; signed mappings compile; HILO hemisphere mappings fail\n",cases);
}



static std::vector<GLint> FixedStateSnapshot() {
    const GLenum ints[]={GL_BLEND,GL_CULL_FACE,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_DITHER,
        GL_POLYGON_OFFSET_FILL,GL_POLYGON_OFFSET_LINE,GL_POLYGON_OFFSET_POINT,
        GL_DEPTH_WRITEMASK,GL_STENCIL_WRITEMASK,GL_BLEND_SRC_RGB,GL_BLEND_DST_RGB,
        GL_BLEND_EQUATION_RGB,GL_CULL_FACE_MODE,GL_FRONT_FACE,GL_DEPTH_FUNC,
        GL_STENCIL_FUNC,GL_STENCIL_REF,GL_STENCIL_VALUE_MASK,GL_STENCIL_FAIL,
        GL_STENCIL_PASS_DEPTH_FAIL,GL_STENCIL_PASS_DEPTH_PASS};
    std::vector<GLint> out;
    for(GLenum name:ints) { GLint v=0;glGetIntegerv(name,&v);out.push_back(v); }
    GLint color[4];glGetIntegerv(GL_COLOR_WRITEMASK,color);out.insert(out.end(),color,color+4);
    GLfloat f[4];glGetFloatv(GL_BLEND_COLOR,f);
    for(auto v:f) { GLint bits;memcpy(&bits,&v,4);out.push_back(bits); }
    for(GLenum name:{GL_POLYGON_OFFSET_FACTOR,GL_POLYGON_OFFSET_UNITS}) {
        GLfloat v;GLint bits;glGetFloatv(name,&v);memcpy(&bits,&v,4);out.push_back(bits);
    }
    Check(glGetError()==GL_NO_ERROR);return out;
}
static void TestFixedStateGroups() {
    auto* pg=&g_nv2a_gl_state.pgraph;
    const uint32_t regs[]={NV_PGRAPH_CONTROL_0,NV_PGRAPH_CONTROL_1,NV_PGRAPH_CONTROL_2,
        NV_PGRAPH_BLEND,NV_PGRAPH_BLENDCOLOR,NV_PGRAPH_SETUPRASTER,NV_PGRAPH_ZOFFSETFACTOR,NV_PGRAPH_ZOFFSETBIAS};
    using Key=std::array<uint32_t,8>;
    Key saved;for(int i=0;i<8;i++)saved[i]=pg->regs[regs[i]];
    std::vector<Key> sequence;Key k={};
    // Start with every optional group disabled, then change individual groups
    // and enable parameters that were changed while their group was disabled.
    sequence.push_back(k);
    k[0]|=NV_PGRAPH_CONTROL_0_RED_WRITE_ENABLE;sequence.push_back(k);
    k[0]|=NV_PGRAPH_CONTROL_0_ALPHA_WRITE_ENABLE|NV_PGRAPH_CONTROL_0_GREEN_WRITE_ENABLE|NV_PGRAPH_CONTROL_0_BLUE_WRITE_ENABLE;sequence.push_back(k);
    k[0]|=NV_PGRAPH_CONTROL_0_ZWRITEENABLE;sequence.push_back(k);
    SET_MASK(k[0],NV_PGRAPH_CONTROL_0_ZFUNC,3);sequence.push_back(k);
    k[0]|=NV_PGRAPH_CONTROL_0_ZENABLE;sequence.push_back(k);
    SET_MASK(k[1],NV_PGRAPH_CONTROL_1_STENCIL_MASK_WRITE,0x5a);sequence.push_back(k);
    SET_MASK(k[1],NV_PGRAPH_CONTROL_1_STENCIL_FUNC,2);SET_MASK(k[1],NV_PGRAPH_CONTROL_1_STENCIL_REF,37);
    SET_MASK(k[1],NV_PGRAPH_CONTROL_1_STENCIL_MASK_READ,0x7f);sequence.push_back(k);
    SET_MASK(k[2],NV_PGRAPH_CONTROL_2_STENCIL_OP_FAIL,1);SET_MASK(k[2],NV_PGRAPH_CONTROL_2_STENCIL_OP_ZFAIL,2);SET_MASK(k[2],NV_PGRAPH_CONTROL_2_STENCIL_OP_ZPASS,3);sequence.push_back(k);
    k[1]|=NV_PGRAPH_CONTROL_1_STENCIL_TEST_ENABLE;sequence.push_back(k);
    SET_MASK(k[3],NV_PGRAPH_BLEND_SFACTOR,4);SET_MASK(k[3],NV_PGRAPH_BLEND_DFACTOR,5);SET_MASK(k[3],NV_PGRAPH_BLEND_EQN,0);
    k[4]=0x7f33aa55;sequence.push_back(k);
    k[3]|=NV_PGRAPH_BLEND_EN;sequence.push_back(k);
    k[4]=0xff102030;sequence.push_back(k);
    SET_MASK(k[5],NV_PGRAPH_SETUPRASTER_CULLCTRL,2);sequence.push_back(k);
    k[5]|=NV_PGRAPH_SETUPRASTER_CULLENABLE;sequence.push_back(k);
    k[5]^=NV_PGRAPH_SETUPRASTER_FRONTFACE;sequence.push_back(k);
    k[6]=0x3f800000;k[7]=0x40000000;sequence.push_back(k);
    k[5]|=NV_PGRAPH_SETUPRASTER_POFFSETFILLENABLE;sequence.push_back(k);
    k[5]|=NV_PGRAPH_SETUPRASTER_POFFSETLINEENABLE|NV_PGRAPH_SETUPRASTER_POFFSETPOINTENABLE;sequence.push_back(k);
    k[0]|=NV_PGRAPH_CONTROL_0_DITHERENABLE;sequence.push_back(k);
    for(unsigned i=0;i<20;i++) {k[0]^=NV_PGRAPH_CONTROL_0_RED_WRITE_ENABLE;sequence.push_back(k);}
    for(int i=18;i>=0;i--)sequence.push_back(sequence[i]);
    auto apply=[&](const Key& v,bool delta){for(int i=0;i<8;i++)pg->regs[regs[i]]=v[i];Nv2aApplyFixedState(pg,delta);};
    // Both passes start from the same fully configured enabled state so even
    // inactive parameters queried below have an identical baseline.
    Key all=sequence[19];
    std::vector<std::vector<GLint>> expected;
    g_fixed_gl_state_valid=false;apply(all,false);
    for(auto& v:sequence){apply(v,false);expected.push_back(FixedStateSnapshot());}
    g_fixed_gl_state_valid=false;apply(all,false);
    auto before=g_fixed_group_skips;
    for(size_t i=0;i<sequence.size();i++) {
        apply(sequence[i],true);Check(FixedStateSnapshot()==expected[i]);
        auto calls=g_fixed_group_calls;apply(sequence[i],true);Check(g_fixed_group_calls==calls);
    }
    Check(g_fixed_group_skips>before+100);
    // A clear may override masks without changing register values. The same
    // production invalidation must restore all of them on the next draw.
    glColorMask(1,1,1,1);glDepthMask(1);glStencilMask(0xff);glDisable(GL_DITHER);
    g_fixed_gl_state_valid=false;apply(sequence.back(),true);Check(FixedStateSnapshot()==expected.back());
    // Soft shadows: a see-through silhouette keeps its distance. The same registers must switch both ways.
    auto blends=[]{std::vector<GLint> v(4);const GLenum n[]={GL_BLEND_SRC_RGB,GL_BLEND_DST_RGB,GL_BLEND_SRC_ALPHA,GL_BLEND_DST_ALPHA};for(int i=0;i<4;i++)glGetIntegerv(n[i],&v[i]);return v;};
    const std::vector<GLint> usual={GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA}, kept={GL_ONE,GL_ZERO,GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA};
    Check(!SoftBlendKnown(all[3]) && !SoftBlendKnown(0)); SET_MASK(all[3],NV_PGRAPH_BLEND_EQN,2); Check(SoftBlendKnown(all[3]) && SoftBlendKnown(0x54a));
    apply(all,true);Check(blends()==usual);g_soft.see_through=true;apply(all,true);Check(blends()==kept);
    g_soft.see_through=false;apply(all,true);Check(blends()==usual);
    g_fixed_gl_state_valid=false;apply(saved,false);g_fixed_gl_state_valid=false;
    puts("PASS: incremental fixed-state groups match reference GL state through masks, blend/depth/stencil/culling/offset transitions, disabled parameter changes, repeated state and clear invalidation");
}


static void TestDepthColorCompute() {
    unsigned scale=g_render_scale;g_render_scale=1;
    GLuint tex[2];glGenTextures(2,tex);
    auto genSamplers=reinterpret_cast<PFNGLGENSAMPLERSPROC>(Load("glGenSamplers"));
    auto deleteSamplers=reinterpret_cast<PFNGLDELETESAMPLERSPROC>(Load("glDeleteSamplers"));
    GLuint samplers[2];genSamplers(2,samplers);
    const char* code="#version 430 core\nlayout(local_size_x=1) in; void main(){}";
    GLuint sh=glCreateShader(GL_COMPUTE_SHADER);glShaderSource(sh,1,&code,nullptr);glCompileShader(sh);
    GLuint callerProgram=glCreateProgram();glAttachShader(callerProgram,sh);glLinkProgram(callerProgram);glDeleteShader(sh);
    GLint linked=0;glGetProgramiv(callerProgram,GL_LINK_STATUS,&linked);Check(linked!=0);glUseProgram(callerProgram);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);glPixelStorei(GL_UNPACK_IMAGE_HEIGHT,0);
    glPixelStorei(GL_PACK_ALIGNMENT,4);glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    auto run=[&](unsigned w,unsigned h,uint32_t base,unsigned renderScale=1,GLenum format=GL_RGBA8) {
        g_render_scale=renderScale;
        std::vector<uint32_t> input(size_t(w)*h),out(input.size());
        for(size_t i=0;i<input.size();i++){uint32_t z=(base+uint32_t(i))&0xffffff;input[i]=(z<<8)|((z^(z>>8))&255);}
        Nv2aForeignBindTexture(GL_TEXTURE_2D,tex[0]);
        // Deliberately retain the default mipmap min filter, as real render
        // targets need not be sampler-complete.
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH24_STENCIL8,w,h,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,input.data());
        Nv2aForeignBindTexture(GL_TEXTURE_2D,tex[1]);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        // Nondefault helper-unit bindings/samplers must survive, including on
        // helper reallocation. Samplers would override the depth views if leaked.
        for(unsigned i=0;i<2;i++){glActiveTexture(GL_TEXTURE4+i);glBindTexture(GL_TEXTURE_2D,tex[i]);glBindSampler(4+i,samplers[i]);}
        Nv2aForeignActiveTexture(GL_TEXTURE2);
        glEnable(GL_SCISSOR_TEST);glScissor(1,1,1,1);
        GLint active,program,read,draw;glGetIntegerv(GL_ACTIVE_TEXTURE,&active);glGetIntegerv(GL_CURRENT_PROGRAM,&program);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        glBindImageTexture(0,tex[1],0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA8);
        if(format==GL_RGBA8) Nv2aDepthColorCompute(tex[0],tex[1],w/renderScale,h/renderScale);
        else Nv2aOwnedCopyDepthAsColor(tex[0],tex[1],w/renderScale,h/renderScale,format);
        GLint v;glGetIntegerv(GL_ACTIVE_TEXTURE,&v);Check(v==active);glGetIntegerv(GL_CURRENT_PROGRAM,&v);Check(v==program);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&v);Check(v==read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&v);Check(v==draw);
        glGetIntegeri_v(GL_IMAGE_BINDING_NAME,0,&v);Check(v==GLint(tex[1]));glGetIntegeri_v(GL_IMAGE_BINDING_ACCESS,0,&v);Check(v==GL_READ_ONLY);
        for(unsigned i=0;i<2;i++) {
            glActiveTexture(GL_TEXTURE4+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&v);Check(v==GLint(tex[i]));
            glGetIntegeri_v(GL_SAMPLER_BINDING,4+i,&v);Check(v==GLint(samplers[i]));
        }
        Nv2aForeignActiveTexture(active);
        Check(glIsEnabled(GL_SCISSOR_TEST));Check(glGetError()==GL_NO_ERROR);
        glGetTextureSubImage(tex[1],0,0,0,0,w,h,1,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,GLsizei(out.size()*4),out.data());
        for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++) {
            uint32_t expected=input[size_t(h-1-y)*w+x];
            if(format==GL_RGB8)expected|=0xff000000;
            if(out[size_t(y)*w+x]!=expected) {
                fprintf(stderr,"depth copy mismatch base=%x x=%u y=%u got=%08x expected=%08x\n",base,x,y,out[size_t(y)*w+x],expected);Check(false);
            }
        }
        glBindImageTexture(0,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA8);
    };
    // Exhaust all 16,777,216 D24 codes, cycling every stencil byte, rather than
    // accepting an approximate normalized-depth reconstruction from a few pixels.
    for(uint32_t base=0;base<0x1000000;base+=1024*256)run(1024,256,base);
    // Rounded dispatch edges, allocation changes, and actual 3x dimensions.
    run(17,19,0xffff00);run(3,5,0);run(1920,1440,0x555555,3);run(17,19,0x123456,1,GL_RGB8);
    glDisable(GL_SCISSOR_TEST);Nv2aForeignDeleteTextures(2,tex);g_render_scale=scale;
    for(unsigned i=0;i<2;i++)glBindSampler(4+i,0);
    deleteSamplers(2,samplers);glUseProgram(0);reinterpret_cast<PFNGLDELETEPROGRAMPROC>(Load("glDeleteProgram"))(callerProgram);
    puts("PASS: shader depth-to-color copy preserves all 24-bit depth codes, every stencil value, exact row/byte order, odd dimensions, 3x 1920x1440 data, RGB8 fallback and caller GL state");
}

static void TestShaderStateEquality() {
    ShaderState a={},b={};
    auto* x=reinterpret_cast<uint8_t*>(&a);auto* y=reinterpret_cast<uint8_t*>(&b);
    for(size_t i=0;i<sizeof a;++i)x[i]=uint8_t(i*37+11);
    memcpy(&b,&a,sizeof a);Check(Nv2aShaderStateEqual(&a,&b));
    for(size_t i=0;i<sizeof a;++i) {
        y[i]^=1;Check(!Nv2aShaderStateEqual(&a,&b));Check(!shader_equal(&a,&b));y[i]^=1;
    }
    Check(Nv2aShaderStateEqual(&a,&b));
    puts("PASS: vectorized shader-state equality detects a difference in every byte, including inactive program storage and padding");
}

static void TestStateReuse() {
    static_assert(ffs(0)==0 && ffs(1)==1 && ffs(int(0x80000000u))==32);
    for(unsigned bit=0;bit<32;++bit) {
        uint32_t mask=1u<<bit; Check(ffs(int(mask))==int(bit+1));
        Check(GET_MASK(mask,mask)==1); uint32_t v=~mask;
        SET_MASK(v,mask,1);Check(v==0xffffffffu);SET_MASK(v,mask,0);Check(v==~mask);
    }

    auto getUniform = reinterpret_cast<PFNGLGETUNIFORMFVPROC>(Load("glGetUniformfv"));
    auto compile=[](GLenum type,const char* src) {
        GLuint sh=glCreateShader(type); glShaderSource(sh,1,&src,nullptr); glCompileShader(sh);
        GLint ok=0; glGetShaderiv(sh,GL_COMPILE_STATUS,&ok); Check(ok!=0); return sh;
    };
    GLuint v=compile(GL_VERTEX_SHADER,"#version 330\nlayout(location=0) in vec2 pos; layout(location=3) in vec4 col; out vec4 color; void main(){gl_Position=vec4(pos,0,1);color=col;}");
    GLuint f=compile(GL_FRAGMENT_SHADER,"#version 330\nin vec4 color; uniform vec4 tint; out vec4 result; void main(){result=color*tint;}");
    ShaderBinding b[2]={}; Nv2aUniformCache cache[2]={};
    for(unsigned i=0;i<2;++i) {
        b[i].gl_program=glCreateProgram(); b[i].uniform_cache=&cache[i];
        glAttachShader(b[i].gl_program,v); glAttachShader(b[i].gl_program,f); glLinkProgram(b[i].gl_program);
        GLint ok=0; glGetProgramiv(b[i].gl_program,GL_LINK_STATUS,&ok); Check(ok!=0);
    }
    ShaderBinding alias=b[0]; alias.gl_primitive_mode=GL_TRIANGLE_STRIP;
    GLfloat white[4]={1,1,1,1}, half[4]={.5f,.25f,.75f,1}, got[4]={};
    GLint loc[2]={glGetUniformLocation(b[0].gl_program,"tint"),glGetUniformLocation(b[1].gl_program,"tint")};
    glUseProgram(b[0].gl_program); Nv2aUniform4fv(&b[0],0,loc[0],white);
    auto calls=g_uniform_calls; Nv2aUniform4fv(&alias,0,loc[0],white); Check(g_uniform_calls==calls);
    Nv2aUniform4fv(&alias,0,loc[0],half); getUniform(b[0].gl_program,loc[0],got); Check(!memcmp(got,half,sizeof got));
    // A clone must update the original's cache; restoring through the original
    // binding cannot incorrectly skip because it remembers an older value.
    Nv2aUniform4fv(&b[0],0,loc[0],white); getUniform(b[0].gl_program,loc[0],got); Check(!memcmp(got,white,sizeof got));
    glUseProgram(b[1].gl_program); Nv2aUniform4fv(&b[1],0,loc[1],half);
    glUseProgram(b[0].gl_program); Nv2aUniform4fv(&b[0],0,loc[0],white);
    getUniform(b[1].gl_program,loc[1],got); Check(!memcmp(got,half,sizeof got));
    GLuint vao, buffers[3], texture, fb; glGenVertexArrays(1,&vao); glBindVertexArray(vao);
    memset(g_attrib_state,0,sizeof g_attrib_state);
    glGenBuffers(3,buffers);
    GLfloat positions[6]={-1,-1,3,-1,-1,3};
    Nv2aBindArrayBuffer(buffers[0]); glBufferData(GL_ARRAY_BUFFER,sizeof positions,positions,GL_STATIC_DRAW);
    Nv2aAttribPointer(0,buffers[0],2,GL_FLOAT,GL_FALSE,0,nullptr); Nv2aAttribEnable(0,true);
    uint8_t red[12]={255,0,0,255,255,0,0,255,255,0,0,255};
    uint8_t green[12]={0,255,0,255,0,255,0,255,0,255,0,255};
    for(unsigned i=1;i<3;++i) { Nv2aBindArrayBuffer(buffers[i]); glBufferData(GL_ARRAY_BUFFER,12,i==1?red:green,GL_STATIC_DRAW); }
    glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glGenFramebuffers(1,&fb); glBindFramebuffer(GL_FRAMEBUFFER,fb); glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glViewport(0,0,1,1); glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE); glColorMask(1,1,1,1);
    auto checkPixel=[&](uint8_t r,uint8_t g,uint8_t blue) { glDrawArrays(GL_TRIANGLES,0,3); uint8_t px[4]={};glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,px);Check(px[0]==r&&px[1]==g&&px[2]==blue&&px[3]==255); };
    GLfloat blue[4]={0,0,1,1}; Nv2aAttribEnable(3,false); Nv2aAttribValue(3,blue); checkPixel(0,0,255);
    calls=g_attrib_calls; Nv2aAttribEnable(3,false); Nv2aAttribValue(3,blue); Check(calls==g_attrib_calls); checkPixel(0,0,255);
    for(unsigned i=1;i<3;++i) {
        Nv2aBindArrayBuffer(buffers[i]); Nv2aAttribPointer(3,buffers[i],4,GL_UNSIGNED_BYTE,GL_TRUE,0,nullptr); Nv2aAttribEnable(3,true);
        checkPixel(i==1?255:0,i==2?255:0,0);
    }
    Nv2aAttribEnable(3,false); Nv2aAttribValue(3,blue); checkPixel(0,0,255);
    // Re-enable the same VBO, then restore an unchanged generic value.
    Nv2aAttribEnable(3,true); checkPixel(0,255,0);
    Nv2aAttribEnable(3,false); calls=g_attrib_calls; Nv2aAttribValue(3,blue); Check(g_attrib_calls==calls+1); checkPixel(0,0,255);
    glBindFramebuffer(GL_FRAMEBUFFER,0); glBindVertexArray(g_nv2a_gl_state.pgraph.gl_vertex_array);
    memset(g_attrib_state,0,sizeof g_attrib_state); g_fixed_gl_state_valid=false;g_scissor_viewport_valid=false;
    glUseProgram(0); Check(glGetError()==GL_NO_ERROR);
    auto* pg=&g_nv2a_gl_state.pgraph;
    unsigned saved_length=pg->inline_buffer_length; auto& a=pg->vertex_attributes[15];
    Check(!a.inline_buffer); pg->inline_buffer_length=3;
    GLfloat original[4]; memcpy(original,a.inline_value,sizeof original);
    memcpy(a.inline_value,half,sizeof half); pgraph_allocate_inline_buffer_vertices(pg,15);
    float* storage=a.inline_buffer; Check(storage && storage==a.inline_buffer_storage);
    for(unsigned k=0;k<3;++k) Check(!memcmp(storage+4*k,half,sizeof half));
    a.inline_buffer=nullptr; memcpy(a.inline_value,white,sizeof white);
    pgraph_allocate_inline_buffer_vertices(pg,15); Check(storage==a.inline_buffer);
    for(unsigned k=0;k<3;++k) Check(!memcmp(storage+4*k,white,sizeof white));
    a.inline_buffer=nullptr; memcpy(a.inline_value,original,sizeof original);pg->inline_buffer_length=saved_length;
    puts("PASS: real-GL state reuse preserves buffer identity, normalized arrays, constant/array transitions, program switches and shared-program aliases");
}


static void TestVertexConstantBatches() {
    auto getUniform = reinterpret_cast<PFNGLGETUNIFORMFVPROC>(Load("glGetUniformfv"));
    auto* pg = &g_nv2a_gl_state.pgraph;
    const char* vs = "#version 330\nuniform vec4 c[192]; void main(){gl_Position=c[gl_VertexID % 192];}";
    const char* fs = "#version 330\nout vec4 color; void main(){color=vec4(1);}";
    auto compile = [](GLenum stage, const char* source) {
        GLuint sh=glCreateShader(stage); glShaderSource(sh,1,&source,nullptr); glCompileShader(sh);
        GLint ok=0; glGetShaderiv(sh,GL_COMPILE_STATUS,&ok); Check(ok!=0); return sh;
    };
    GLuint v=compile(GL_VERTEX_SHADER,vs), f=compile(GL_FRAGMENT_SHADER,fs);
    ShaderBinding bindings[2] = {};
    for (auto& b : bindings) {
        b.gl_program=glCreateProgram(); glAttachShader(b.gl_program,v); glAttachShader(b.gl_program,f);
        glLinkProgram(b.gl_program); GLint ok=0; glGetProgramiv(b.gl_program,GL_LINK_STATUS,&ok); Check(ok!=0);
        for (unsigned i=0;i<NV2A_VERTEXSHADER_CONSTANTS;++i) {
            char name[32]; sprintf(name,"c[%u]",i); b.vsh_constant_loc[i]=glGetUniformLocation(b.gl_program,name);
            Check(b.vsh_constant_loc[i]>=0);
        }
    }
    auto fill = [&](unsigned i, float x) { float a[4]={x,x+1,x+2,x+3}; memcpy(pg->vsh_constants[i],a,sizeof a); pg->vsh_constants_dirty[i]=true; };
    float expected[NV2A_VERTEXSHADER_CONSTANTS][4] = {};
    auto verify = [&](ShaderBinding& b) {
        for (unsigned i=0;i<NV2A_VERTEXSHADER_CONSTANTS;++i) {
            float got[4];
            // Both programs normally assign the same locations, but query the selected program explicitly.
            char name[32]; sprintf(name,"c[%u]",i); getUniform(b.gl_program,glGetUniformLocation(b.gl_program,name),got);
            Check(!memcmp(got,expected[i],sizeof got)); Check(!pg->vsh_constants_dirty[i]);
        }
    };
    for (bool scalar : {true,false}) {
        auto& b=bindings[0]; glUseProgram(b.gl_program);
        for (unsigned i=0;i<NV2A_VERTEXSHADER_CONSTANTS;++i) fill(i,float(i));
        memcpy(expected,pg->vsh_constants,sizeof expected);
        auto calls=g_vsh_upload_calls;
        pgraph_upload_vertex_constants(pg,&b,true,scalar); verify(b);
        Check(g_vsh_upload_calls-calls==(scalar?NV2A_VERTEXSHADER_CONSTANTS:1));
        calls=g_vsh_upload_calls; pgraph_upload_vertex_constants(pg,&b,false,scalar); Check(g_vsh_upload_calls==calls);
        // Dirty runs separated by a clean constant, and an inactive location.
        fill(2,1002); fill(3,1003); fill(5,1005); fill(6,1006); fill(7,1007); fill(191,1191);
        GLint saved=b.vsh_constant_loc[6]; b.vsh_constant_loc[6]=-1;
        for(unsigned i : {2u,3u,5u,7u,191u}) memcpy(expected[i],pg->vsh_constants[i],16);
        pgraph_upload_vertex_constants(pg,&b,false,scalar); b.vsh_constant_loc[6]=saved; verify(b);
        // A different primitive alias of this program retains all constants;
        // only its actual dirty edits need uploading, including through aliases.
        ShaderBinding alias=b;alias.gl_primitive_mode=GL_TRIANGLE_STRIP;
        calls=g_vsh_upload_calls;
        pgraph_upload_vertex_constants(pg,&alias,Nv2aProgramChanged(&b,&alias),false);
        Check(calls==g_vsh_upload_calls);verify(alias);
        fill(95,2095);memcpy(expected[95],pg->vsh_constants[95],16);
        pgraph_upload_vertex_constants(pg,&alias,Nv2aProgramChanged(&b,&alias),false);
        Check(g_vsh_upload_calls==calls+1);verify(alias);
        // Switching programs must repopulate even though all dirty bits were cleared.
        auto& other=bindings[1]; glUseProgram(other.gl_program);
        memcpy(expected,pg->vsh_constants,sizeof expected);
        pgraph_upload_vertex_constants(pg,&other,Nv2aProgramChanged(&alias,&other),scalar); verify(other);
        glUseProgram(b.gl_program); pgraph_upload_vertex_constants(pg,&b,true,scalar); verify(b);
    }
    // Bounded GL submission microbenchmark: identical 64-vector updates,
    // alternating scalar/batched order. This measures call overhead, not FPS.
    auto& bench=bindings[0]; glUseProgram(bench.gl_program);
    for(unsigned i=64;i<NV2A_VERTEXSHADER_CONSTANTS;++i) bench.vsh_constant_loc[i]=-1;
    LARGE_INTEGER frequency; QueryPerformanceFrequency(&frequency);
    for(unsigned pass=0;pass<4;++pass) {
        bool scalar=(pass==0 || pass==3); glFinish();
        LARGE_INTEGER start, end; QueryPerformanceCounter(&start);
        for(unsigned draw=0;draw<10000;++draw) {
            fill(0,float(draw)); pgraph_upload_vertex_constants(pg,&bench,true,scalar);
        }
        glFinish(); QueryPerformanceCounter(&end);
        printf("BENCH: 10000 identical 64-vector updates, %s %.3f ms\n",scalar?"scalar":"batched",
               1000.0*(end.QuadPart-start.QuadPart)/frequency.QuadPart);
    }
    // Query the real GL values after switching away and back with dirty bits
    // already consumed by another program. Aliases share the same cache.
    Nv2aUniformCache caches[2]={};
    for(unsigned n=0;n<2;++n) {
        bindings[n].uniform_cache=&caches[n];
        for(unsigned i=0;i<NV2A_VERTEXSHADER_CONSTANTS;++i) {
            char name[32];sprintf(name,"c[%u]",i);
            bindings[n].vsh_constant_loc[i]=glGetUniformLocation(bindings[n].gl_program,name);
            fill(i,float(i+5000));
        }
    }
    memcpy(expected,pg->vsh_constants,sizeof expected);
    for(auto& b:bindings){glUseProgram(b.gl_program);pgraph_upload_vertex_constants(pg,&b,true,false);verify(b);}
    auto& cached=bindings[0];glUseProgram(cached.gl_program);
    auto calls=g_vsh_upload_calls, vectors=g_vsh_upload_vectors;
    pgraph_upload_vertex_constants(pg,&cached,true,false);verify(cached);
    Check(g_vsh_upload_calls==calls);
    // A dirty value with identical bits must also skip safely.
    pg->vsh_constants_dirty[12]=true;
    pgraph_upload_vertex_constants(pg,&cached,false,false);verify(cached);Check(g_vsh_upload_calls==calls);
    auto& other=bindings[1];glUseProgram(other.gl_program);
    fill(90,9090);fill(100,9100);memcpy(expected,pg->vsh_constants,sizeof expected);
    pgraph_upload_vertex_constants(pg,&other,true,false);verify(other);
    Check(g_vsh_upload_calls==calls+1 && g_vsh_upload_vectors==vectors+11);
    glUseProgram(cached.gl_program);pgraph_upload_vertex_constants(pg,&cached,true,false);verify(cached);
    Check(g_vsh_upload_calls==calls+2 && g_vsh_upload_vectors==vectors+22);
    ShaderBinding alias=cached;alias.gl_primitive_mode=GL_TRIANGLE_STRIP;
    fill(95,9195);memcpy(expected,pg->vsh_constants,sizeof expected);
    pgraph_upload_vertex_constants(pg,&alias,false,false);verify(alias);
    calls=g_vsh_upload_calls;pgraph_upload_vertex_constants(pg,&cached,true,false);verify(cached);
    Check(g_vsh_upload_calls==calls);
    glUseProgram(other.gl_program);pgraph_upload_vertex_constants(pg,&other,true,false);verify(other);
    puts("PASS: per-program vertex constants retain exact GL values across switches and aliases, skip identical dirty values and trim without splitting unchanged holes");
    glUseProgram(0); Check(glGetError()==GL_NO_ERROR);
    // A deliberate bucket collision in unused program storage must never reuse
    // another shader. Full equality remains authoritative.
    ShaderState a={}, b={}; a.program_length=b.program_length=1;
    b.program_data[NV2A_MAX_TRANSFORM_PROGRAM_LENGTH-1][0]=123;
    Check(shader_hash(&a)==shader_hash(&b)); Check(!shader_equal(&a,&b));
    GHashTable* table=g_hash_table_new(shader_hash,shader_equal);
    g_hash_table_insert(table,&a,&bindings[0]); g_hash_table_insert(table,&b,&bindings[1]);
    Check(g_hash_table_lookup(table,&a)==&bindings[0] && g_hash_table_lookup(table,&b)==&bindings[1]);
    delete table;
    puts("PASS: real GL scalar/batched constants match, clean/inactive gaps and program switches preserved; shader hash collision uses full equality");
}

static void TestFixedViewportTranslation() {
    auto feedbackVaryings=reinterpret_cast<PFNGLTRANSFORMFEEDBACKVARYINGSPROC>(Load("glTransformFeedbackVaryings"));
    auto bindBufferBase=reinterpret_cast<PFNGLBINDBUFFERBASEPROC>(Load("glBindBufferBase"));
    auto beginFeedback=reinterpret_cast<PFNGLBEGINTRANSFORMFEEDBACKPROC>(Load("glBeginTransformFeedback"));
    auto endFeedback=reinterpret_cast<PFNGLENDTRANSFORMFEEDBACKPROC>(Load("glEndTransformFeedback"));
    auto getBuffer=reinterpret_cast<PFNGLGETBUFFERSUBDATAPROC>(Load("glGetBufferSubData"));
    auto deleteBuffers=reinterpret_cast<PFNGLDELETEBUFFERSPROC>(Load("glDeleteBuffers"));
    ShaderState state={}; state.fixed_function=true; state.skinning=SKINNING_OFF;
    state.primitive_mode=PRIM_TYPE_POINTS; state.psh.final_inputs_0=4; // final D = diffuse
    state.polygon_front_mode=state.polygon_back_mode=POLY_MODE_FILL;
    ShaderBinding* binding=generate_shaders(state);
    const char* varying="gl_Position";
    feedbackVaryings(binding->gl_program,1,&varying,GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(binding->gl_program);
    GLint linked=0; glGetProgramiv(binding->gl_program,GL_LINK_STATUS,&linked); Check(linked!=0);
    // Relinking can change locations; the values below are queried afresh.
    GLuint vao,buffer; glGenVertexArrays(1,&vao); glBindVertexArray(vao);
    glGenBuffers(1,&buffer); glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffer);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,16,nullptr,GL_DYNAMIC_READ);
    bindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffer);
    glUseProgram(binding->gl_program); glEnable(GL_RASTERIZER_DISCARD);
    float identity[4][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}};
    for(unsigned i=0;i<4;++i) { char n[32]; sprintf(n,"c[%u]",i); glUniform4fv(glGetUniformLocation(binding->gl_program,n),1,identity[i]); }
    unsigned count=0;
    for(float width : {320.f,560.f,640.f}) for(float w : {0.5f,1.f,2.f}) for(float ox : {0.f,80.f,-12.f}) {
        float height=480,oy=17;
        float inverse[16]={2/width,0,0,0, 0,-2/height,0,0, 0,0,1,0, -1,1,0,1};
        glUniformMatrix4fv(glGetUniformLocation(binding->gl_program,"invViewport"),1,GL_FALSE,inverse);
        glUniform4f(glGetUniformLocation(binding->gl_program,"c[59]"),ox,oy,0,0);
        glVertexAttrib4f(0,42*w,63*w,0.25f*w,w);
        beginFeedback(GL_POINTS); glDrawArrays(GL_POINTS,0,1); endFeedback();
        float got[4]={}; getBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,0,16,got);
        float expected[4]={((42+ox)*2/width-1)*w,(1-(63+oy)*2/height)*w,-0.5f*w,w};
        for(unsigned i=0;i<4;++i) if(fabsf(got[i]-expected[i])>0.0001f)
            throw std::runtime_error("fixed-function viewport translation incorrect");
        ++count;
    }
    glDisable(GL_RASTERIZER_DISCARD); glUseProgram(0);
    bindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,0); deleteBuffers(1,&buffer);
    Check(glGetError()==GL_NO_ERROR);
    printf("PASS: %u generated fixed-function GL vertex outputs, viewport XY offsets and non-unit W\n",count);
}

static void TestDxtLogicalExtents() {
    GLuint fbo, target, vao;
    glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glGenTextures(1,&target); glBindTexture(GL_TEXTURE_2D,target);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,target,0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glGenVertexArrays(1,&vao); glBindVertexArray(vao);
    const char* vs="#version 330\nvoid main(){ vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2); gl_Position=vec4(p*2.0-1.0,0,1); }";
    const char* fs="#version 330\nuniform sampler2D source; out vec4 color; void main(){ color=texture(source,vec2(1.0)); }";
    auto compile=[](GLenum stage,const char* code) {
        GLuint shader=glCreateShader(stage); glShaderSource(shader,1,&code,nullptr); glCompileShader(shader);
        GLint ok=0; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok); Check(ok!=0); return shader;
    };
    GLuint program=glCreateProgram();
    glAttachShader(program,compile(GL_VERTEX_SHADER,vs));
    glAttachShader(program,compile(GL_FRAGMENT_SHADER,fs));
    glLinkProgram(program); GLint linked=0; glGetProgramiv(program,GL_LINK_STATUS,&linked); Check(linked!=0);
    glUseProgram(program); glUniform1i(glGetUniformLocation(program,"source"),0);
    glActiveTexture(GL_TEXTURE0); glViewport(0,0,1,1);
    glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    const unsigned shapes[][2]={{256,2},{2,256},{1,1},{2,2},{8,1},{1,8},{4,4}};
    unsigned cases=0;
    for (unsigned fmt : {0x0cu,0x0eu,0x0fu}) for (const auto& wh : shapes) {
        unsigned w=wh[0],h=wh[1],bs=fmt==0x0c?8:16;
        std::vector<uint8_t> data(((w+3)/4)*((h+3)/4)*bs,0);
        for(unsigned by=0;by<(h+3)/4;by++) for(unsigned bx=0;bx<(w+3)/4;bx++) {
            uint8_t* b=&data[(by*((w+3)/4)+bx)*bs];
            unsigned co=fmt==0x0c?0:8;
            if(fmt==0x0e) memset(b,255,8); // DXT3 opaque alpha
            if(fmt==0x0f) { b[0]=255; b[1]=0; } // DXT5 alpha endpoint 0
            b[co]=0; b[co+1]=0xf8; // RGB565 red, index 0
            b[co+2]=0x1f; b[co+3]=0; // blue padding, index 1
            uint32_t indices=0;
            for(unsigned y=0;y<4;y++) for(unsigned x=0;x<4;x++)
                if(bx*4+x>=w || by*4+y>=h) indices|=1u<<(2*(y*4+x));
            memcpy(b+co+4,&indices,4);
        }
        TextureShape shape={}; shape.dimensionality=2; shape.color_format=fmt;
        shape.width=w; shape.height=h; shape.depth=1; shape.levels=1;
        TextureBinding* texture=generate_texture(shape,data.data(),nullptr);
        GLint tw=0,th=0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&tw);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&th);
        if(tw!=w || th!=h) throw std::runtime_error("DXT logical extent expanded to storage block");
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        for(GLenum filter : {GL_NEAREST,GL_LINEAR}) {
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
            glDrawArrays(GL_TRIANGLES,0,3);
            uint8_t pixel[4]={}; glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
            if(pixel[0]!=255 || pixel[1]!=0 || pixel[2]!=0 || pixel[3]!=255)
                throw std::runtime_error("DXT edge sampled poisoned padding");
            ++cases;
        }
        texture_binding_destroy(texture);
    }
    Check(glGetError()==GL_NO_ERROR);
    glUseProgram(0); glBindFramebuffer(GL_FRAMEBUFFER,0);
    glDeleteTextures(1,&target); glDeleteFramebuffers(1,&fbo);
    printf("PASS: %u real-GL DXT1/3/5 logical extents and edge samples (nearest/linear, poisoned padding)\n",cases);
}

// Exercise the actual method path and bytes copied, not just class decoding.
static void TestBlitNullContexts() {
    uint32_t objects[32] = {};
    objects[4] = NV_CONTEXT_SURFACES_2D; objects[8] = NV_IMAGE_BLIT;
    objects[12] = 0x30; // NV01_NULL
    objects[16] = objects[20] = 2; // NV_DMA_IN_MEMORY, base zero
    objects[17] = objects[21] = 255; // inclusive DMA limit
    uint8_t vram[256]; for (unsigned i=0;i<sizeof(vram);++i) vram[i]=uint8_t(i);
    auto* d=&g_nv2a_gl_state;
    d->pramin.ramin_ptr=reinterpret_cast<uint8_t*>(objects); d->pramin.ramin_size=sizeof(objects);
    d->vram_ptr=vram; d->vram_size=sizeof(vram);
    auto surf=[&](uint32_t m,uint32_t v){pgraph_handle_method(d,1,m,v);};
    auto blit=[&](uint32_t m,uint32_t v){pgraph_handle_method(d,2,m,v);};
    surf(0,16); surf(NV062_SET_CONTEXT_DMA_IMAGE_SOURCE,64); surf(NV062_SET_CONTEXT_DMA_IMAGE_DESTIN,80);
    surf(NV062_SET_COLOR_FORMAT,NV062_SET_COLOR_FORMAT_LE_A8R8G8B8);
    surf(NV062_SET_PITCH,16|(16<<16)); surf(NV062_SET_OFFSET_SOURCE,0); surf(NV062_SET_OFFSET_DESTIN,128);
    blit(0,32); blit(NV09F_SET_CONTEXT_SURFACES,16); blit(NV09F_SET_OPERATION,NV09F_SET_OPERATION_SRCCOPY);
    blit(NV09F_CONTROL_POINT_IN,1|(1<<16)); blit(NV09F_CONTROL_POINT_OUT,0);
    for(uint32_t binding : {0u,48u}) {
        memset(vram+128,0,64);
        blit(0x184,binding); blit(0x188,binding); blit(NV09F_SIZE,2|(2<<16));
        Check(!memcmp(vram+128,vram+20,8) && !memcmp(vram+144,vram+36,8));
        Check(vram[136]==0 && vram[152]==0);
    }
    for(unsigned slot : {0x184u,0x188u}) {
        blit(0x184,0); blit(0x188,0);
        objects[12]=0x57; // real colour-key/effect class remains unsupported
        blit(slot,48); memset(vram+128,0,64);
        try { blit(NV09F_SIZE,2|(2<<16)); throw std::runtime_error("non-null effect accepted"); }
        catch(const ExpectedStop&) {}
        Check(vram[128]==0);
    }
    puts("PASS: SRCCOPY actual bytes with reset/null-object contexts; real effects rejected before copying");
}

static void TestReadbackRows() {
    GLuint tex,fbo; glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
    const uint8_t pixels[]={255,0,0,255, 0,255,0,255, 0,0,255,255, 11,22,33,44, 55,66,77,88, 99,110,121,132};
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,3,2,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glPixelStorei(GL_PACK_ROW_LENGTH,7); glPixelStorei(GL_PACK_ALIGNMENT,8);
    uint8_t dest[40]; memset(dest,0xcd,sizeof dest);
    glo_readpixels(GL_RGBA,GL_UNSIGNED_BYTE,4,20,3,2,dest);
    Check(!memcmp(dest,pixels+12,12) && !memcmp(dest+20,pixels,12));
    for(unsigned row=0;row<2;++row) for(unsigned x=12;x<20;++x) Check(dest[row*20+x]==0xcd);
    GLint length,align; glGetIntegerv(GL_PACK_ROW_LENGTH,&length); glGetIntegerv(GL_PACK_ALIGNMENT,&align);
    Check(length==7 && align==8 && glGetError()==GL_NO_ERROR);
    glPixelStorei(GL_PACK_ROW_LENGTH,0); glPixelStorei(GL_PACK_ALIGNMENT,4);
    glBindFramebuffer(GL_FRAMEBUFFER,0); glDeleteFramebuffers(1,&fbo); glDeleteTextures(1,&tex);
    puts("PASS: real GL readback exact RGBA, vertical flip, padded pitch and restored pack state");
}

static void TestMutableTexture() {
    auto* d=&g_nv2a_gl_state; auto* pg=&d->pgraph; pg->opengl_enabled=true;
    pg->regs[NV_PGRAPH_SHADERPROG]=1; // stage zero actually samples its texture

    uint32_t objects[8]={0,0,0,0,2,255,0,0};
    uint8_t vram[256]={};
    for(unsigned i=32;i<48;i+=4) { vram[i+2]=255; vram[i+3]=255; } // red BGRA
    d->pramin.ramin_ptr=reinterpret_cast<uint8_t*>(objects); d->pramin.ramin_size=sizeof objects;
    d->vram_ptr=vram; d->vram_size=sizeof vram; pg->dma_a=pg->dma_b=16;
    for(unsigned i=0;i<4;++i) pg->regs[NV_PGRAPH_TEXCTL0_0+i*4]=0;
    pg->regs[NV_PGRAPH_TEXCTL0_0]=NV_PGRAPH_TEXCTL0_0_ENABLE;
    pg->regs[NV_PGRAPH_TEXCTL1_0]=8<<16;
    pg->regs[NV_PGRAPH_TEXFMT0]=(2<<6)|(0x12<<8)|(1<<16);
    pg->regs[NV_PGRAPH_TEXFILTER0]=(1<<16)|(1<<24);
    pg->regs[NV_PGRAPH_TEXADDRESS0]=3|(3<<8);
    pg->regs[NV_PGRAPH_TEXPALETTE0]=0;
    pg->regs[NV_PGRAPH_TEXIMAGERECT0]=(2<<16)|2;
    pg->regs[NV_PGRAPH_TEXOFFSET0]=32;
    pg->texture_dirty[0]=true;
    auto pixel=[&]() {
        Nv2aForeignActiveTexture(GL_TEXTURE0); Nv2aForeignBindTexture(GL_TEXTURE_2D,pg->texture_binding[0]->gl_texture);
        uint8_t rgba[16]={}; glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
        return unsigned(rgba[0]) | unsigned(rgba[1])<<8 | unsigned(rgba[2])<<16 | unsigned(rgba[3])<<24;
    };
    pgraph_bind_textures(d); Check(pixel()==0xff0000ff && !pg->texture_dirty[0]);
    auto uploads=g_nv2a_texture_uploads;
    pgraph_bind_textures(d); Check(g_nv2a_texture_uploads==uploads);
    auto binds=g_texture_gl_binds, hits=g_texture_unit_hits;
    pgraph_bind_textures(d);
    Check(g_texture_gl_binds==binds && g_texture_unit_hits==hits+1);
    Nv2aForeignActiveTexture(GL_TEXTURE0); Nv2aForeignBindTexture(GL_TEXTURE_2D,0);
    pgraph_bind_textures(d);
    GLint rebound=0; Nv2aForeignActiveTexture(GL_TEXTURE0); glGetIntegerv(GL_TEXTURE_BINDING_2D,&rebound);   // query unit 0 (empty units 1-3 leave a later unit active)
    Check(rebound==pg->texture_binding[0]->gl_texture && g_texture_gl_binds>binds);
    // Another unit may change the same texture object's sampler state.
    pg->texture_binding[0]->param_valid=false;
    pgraph_bind_textures(d); Check(pg->texture_binding[0]->param_valid);
    puts("PASS: unchanged native texture units skip GL binds/resolution; foreign binds and invalid sampler records revalidate");
    for(unsigned i=32;i<48;i+=4) { vram[i+2]=0; vram[i+1]=255; }
    g_test_pending_write=true; // write after the pusher harvest, before this texture fetch
    pgraph_bind_textures(d);
    if(pixel()!=0xff00ff00) throw std::runtime_error("unchanged binding hid modified texture memory");
    Check(g_nv2a_texture_uploads==uploads+1);
    Nv2aGlTextureBarrier(); Nv2aGlBatchLock(true);
    pgraph_bind_textures(d); auto harvests=g_test_harvest_calls;
    pgraph_bind_textures(d); Check(g_test_harvest_calls==harvests);
    Nv2aGlBatchLock(false);
    for(unsigned i=32;i<48;i+=4) { vram[i]=255; vram[i+1]=0; }
    g_test_pending_write=true;
    Nv2aGlTextureBarrier(); Nv2aGlBatchLock(true); pgraph_bind_textures(d); Nv2aGlBatchLock(false);
    Check(pixel()==0xffff0000 && !g_test_pending_write);
    ++uploads;
    puts("PASS: pusher-span texture checks coalesce; publication/synchronization barrier refetches modified pixels");
    pg->regs[NV_PGRAPH_TEXFILTER0]=(2<<16)|(2<<24);
    pg->regs[NV_PGRAPH_TEXADDRESS0]=4|(4<<8);
    pgraph_bind_textures(d); pixel();
    GLint filter,wrap; glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,&filter);
    glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,&wrap);
    Check(filter==GL_LINEAR && wrap==GL_CLAMP_TO_BORDER && g_nv2a_texture_uploads==uploads+1);
    Check(glGetError()==GL_NO_ERROR);
    texture_binding_destroy(pg->texture_binding[0]); pg->texture_binding[0]=nullptr;
    // Non-fetching stages must not interpret retained invalid wrap/filter/DMA
    // state. A fetching stage must reject the same zero wrap as REPEAT (as xemu).
    pg->regs[NV_PGRAPH_TEXADDRESS0]=0xffff0000;
    for(unsigned mode : {0u,4u,5u,0xau,0x11u}) {
        pg->regs[NV_PGRAPH_SHADERPROG]=mode; pgraph_bind_textures(d);
        Check(glGetError()==GL_NO_ERROR);
    }
    pg->regs[NV_PGRAPH_SHADERPROG]=1;
    pgraph_bind_textures(d);   // sampled zero wrap: REPEAT, as xemu (GL rejects 0 there)
    { GLint wrap=0; Nv2aForeignActiveTexture(GL_TEXTURE0); Nv2aForeignBindTexture(GL_TEXTURE_2D,pg->texture_binding[0]->gl_texture);
      glGetTexParameteriv(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,&wrap); Check(wrap==GL_REPEAT && glGetError()==GL_NO_ERROR); }
    pg->regs[NV_PGRAPH_TEXADDRESS0]=4|(4<<8);
    puts("PASS: unchanged texture registers observe new memory; clean binds reuse upload; changed sampler state takes effect");
}

static void TestVertexMirrorHarvest() {
    auto* d=&g_nv2a_gl_state;
    uint8_t vram[8192]={}; d->vram_ptr=vram; d->vram_size=sizeof vram;
    GLuint buffer; glGenBuffers(1,&buffer); Nv2aBindArrayBuffer(buffer);
    glBufferData(GL_ARRAY_BUFFER,sizeof vram,nullptr,GL_DYNAMIC_DRAW);
    d->pgraph.gl_memory_buffer=buffer;
    auto read=reinterpret_cast<PFNGLGETBUFFERSUBDATAPROC>(Load("glGetBufferSubData"));
    vram[32]=17; g_test_pending_write=true; Nv2aGlHarvestAll();
    pgraph_update_memory_buffer(d,32,16,false);
    uint8_t value=0; read(GL_ARRAY_BUFFER,32,1,&value); Check(value==17 && !g_test_pending_write);
    vram[32]=93; g_test_pending_write=true; Nv2aGlHarvestAll();
    pgraph_update_memory_buffer(d,32,16,false);
    read(GL_ARRAY_BUFFER,32,1,&value); Check(value==93 && !g_test_pending_write);
    // Poison the mirror while leaving its generation unchanged: invalidation
    // must actually refetch, rather than simply accepting the method.
    d->pgraph.regs[NV_PGRAPH_CTX_SWITCH1]=0x97; d->pgraph.draw_begin_active=false;
    vram[32]=61;
    pgraph_handle_method(d,0,NV097_INVALIDATE_VERTEX_CACHE_FILE,0);
    pgraph_update_memory_buffer(d,32,16,false);
    read(GL_ARRAY_BUFFER,32,1,&value); Check(value==61);
    // Packed-CMP conversion has an independent cache. Mutate the same element
    // without changing its format, offset or count, then inspect real GL data.
    uint32_t objects[8]={0,0,0,0,2,sizeof(vram)-1,0,0};
    d->pramin.ramin_ptr=reinterpret_cast<uint8_t*>(objects); d->pramin.ramin_size=sizeof objects;
    auto* pg=&d->pgraph; pg->dma_vertex_a=16;
    for(auto& a:pg->vertex_attributes) a.count=0;
    auto& a=pg->vertex_attributes[0]; a={};
    a.count=1; a.format=NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_CMP;
    a.offset=32; a.stride=4; a.needs_conversion=true;
    a.converted_size=4; a.converted_count=3; a.gl_type=GL_FLOAT;
    glGenBuffers(1,&a.gl_converted_buffer);
    uint32_t packed=1023; memcpy(vram+32,&packed,4);
    pgraph_bind_vertex_attributes(d,1,false,0);
    float xyz[3]={}; Nv2aBindArrayBuffer(a.gl_converted_buffer); read(GL_ARRAY_BUFFER,0,sizeof xyz,xyz);
    Check(xyz[0]==1 && xyz[1]==0 && xyz[2]==0);
    packed=1023<<11; memcpy(vram+32,&packed,4);
    pgraph_handle_method(d,0,NV097_INVALIDATE_VERTEX_CACHE_FILE,0);
    pgraph_bind_vertex_attributes(d,1,false,0);
    Nv2aBindArrayBuffer(a.gl_converted_buffer); read(GL_ARRAY_BUFFER,0,sizeof xyz,xyz);
    Check(xyz[0]==0 && xyz[1]==1 && xyz[2]==0);
    for(unsigned bad:{1u,0x80000000u}) {
        try { pgraph_handle_method(d,0,NV097_INVALIDATE_VERTEX_CACHE_FILE,bad); throw std::runtime_error("bad invalidation accepted"); }
        catch(const ExpectedStop&) {} Check(a.converted_elements==1);
    }
    pg->draw_begin_active=true;
    try { pgraph_handle_method(d,0,NV097_INVALIDATE_VERTEX_CACHE_FILE,0); throw std::runtime_error("mid-batch invalidation accepted"); }
    catch(const ExpectedStop&) {} Check(a.converted_elements==1); pg->draw_begin_active=false;
    reinterpret_cast<PFNGLDELETEBUFFERSPROC>(Load("glDeleteBuffers"))(1,&a.gl_converted_buffer);
    free(a.converted_buffer); a={};
    reinterpret_cast<PFNGLDELETEBUFFERSPROC>(Load("glDeleteBuffers"))(1,&buffer); d->pgraph.gl_memory_buffer=0;g_array_buffer_valid=false;
    Check(glGetError()==GL_NO_ERROR);
    puts("PASS: vertex mirror and packed-CMP cache refetch on invalidation; bad parameters and mid-BEGIN fail");
}

#include "resolution_tests.inc"

static void TestTexturePackPath() {
    // The stepped layout conversion must equal the bit-by-bit reference.
    unsigned shapes=0;
    for(unsigned bpp : {1u,2u,4u}) for(unsigned d : {1u,4u}) for(unsigned w=1;w<=64;w*=2) for(unsigned h=1;h<=64;h*=2) {
        std::vector<uint8_t> src(size_t(w)*h*d*bpp); uint32_t r=w*31+h; for(auto& v:src) { r=r*1664525u+1013904223u; v=uint8_t(r>>24); }
        const unsigned pitch=w*bpp+8; std::vector<uint8_t> got(size_t(pitch)*h*d,0xCD),want(got);
        for(unsigned z=0;z<d;++z) for(unsigned y=0;y<h;++y) for(unsigned x=0;x<w;++x) {
            unsigned o=0,bit=0; for(unsigned i=0;i<16;++i) { if((1u<<i)<w) o|=((x>>i)&1)<<bit++; if((1u<<i)<h) o|=((y>>i)&1)<<bit++; if((1u<<i)<d) o|=((z>>i)&1)<<bit++; }
            memcpy(&want[size_t(z)*pitch*h+size_t(y)*pitch+x*bpp],&src[size_t(o)*bpp],bpp);
        }
        unswizzle_box(src.data(),w,h,d,got.data(),pitch,pitch*h,bpp); Check(got==want); ++shapes;
    }
    // Worker-built smaller sizes: the plain 2x2 average of the level above, down to 1x1.
    TexReplaceJob j{}; j.w=13; j.h=6; j.bgra.resize(13*6*4); for(size_t i=0;i<j.bgra.size();++i) j.bgra[i]=uint8_t(i*37+i/7);
    Nv2aBuildMips(j); Check(j.mips.size()==3);
    unsigned w=13,h=6; const std::vector<uint8_t>* up=&j.bgra;
    for(auto& m:j.mips) {
        unsigned nw=std::max(1u,w/2),nh=std::max(1u,h/2); Check(m.size()==size_t(nw)*nh*4);
        for(unsigned y=0;y<nh;++y) for(unsigned x=0;x<nw;++x) for(unsigned c=0;c<4;++c) {
            unsigned sum=0; for(unsigned dy=0;dy<2;++dy) for(unsigned dx=0;dx<2;++dx) sum+=(*up)[(size_t(std::min(h-1,2*y+dy))*w+std::min(w-1,2*x+dx))*4+c];
            Check(m[(size_t(y)*nw+x)*4+c]==(sum+2)/4);
        }
        w=nw; h=nh; up=&m;
    }
    Check(w==1&&h==1);
    printf("PASS: stepped texture layout equals the reference for %u shapes; worker-built smaller sizes equal the 2x2 average\n",shapes);
}
static void TestFxaaPresentation() {
    char old_fx[16]={},old_sm[16]={},old_cas[16]={};
    GetEnvironmentVariableA("GH_FXAA",old_fx,sizeof old_fx);
    GetEnvironmentVariableA("GH_SMAA",old_sm,sizeof old_sm);
    GetEnvironmentVariableA("GH_SHARPEN",old_cas,sizeof old_cas);
    SetEnvironmentVariableA("GH_FXAA","1");
    SetEnvironmentVariableA("GH_SMAA","1");
    SetEnvironmentVariableA("GH_SHARPEN","40");
    // Match the dedicated present context, not test residue from PGRAPH draws.
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glDisable(GL_STENCIL_TEST); glDisable(GL_RASTERIZER_DISCARD);
    glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
    glActiveTexture(GL_TEXTURE0);
    PresentPostInit();
    SetEnvironmentVariableA("GH_FXAA", *old_fx ? old_fx : nullptr);
    SetEnvironmentVariableA("GH_SMAA", *old_sm ? old_sm : nullptr);
    SetEnvironmentVariableA("GH_SHARPEN", *old_cas ? old_cas : nullptr);
    auto& p=g_post;
    Check(p.smaa && p.fxaa && p.fxaa_texel>=0);
    p.bloom=p.contrast=p.sharpen=0;
    p.downscale=true;
    p.test_tw=p.test_th=0;
    const unsigned w=64,h=48;
    std::vector<uint32_t> src(w*h);
    for(unsigned y=0;y<h;++y) for(unsigned x=0;x<w;++x)
        src[y*w+x]=(x>=7+2*y/3 ? 0x00e7f6e2u : 0x00212224u) | 0x60000000u;
    GLuint tex=0; glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0); glPixelStorei(GL_UNPACK_ALIGNMENT,4); glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,0); glPixelStorei(GL_UNPACK_SKIP_PIXELS,0); glPixelStorei(GL_UNPACK_SWAP_BYTES,0);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,src.data());
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0); glPixelStorei(GL_PACK_ALIGNMENT,4); glPixelStorei(GL_PACK_ROW_LENGTH,0);
    auto read=[&](GLuint in,unsigned ow,unsigned oh){
        std::vector<uint32_t> pixels(ow*oh);
        glGetTextureSubImage(in,0,0,0,0,ow,oh,1,GL_RGBA,GL_UNSIGNED_BYTE,(GLsizei)(pixels.size()*4),pixels.data());
        Check(glGetError()==GL_NO_ERROR);
        return pixels;
    };
    unsigned ow=0,oh=0;
    g_present_target_w=w; g_present_target_h=h;
    p.smaa=p.fxaa=false;
    Check(PresentPostProcess(tex,w,h,&ow,&oh,0)==tex && ow==w && oh==h && read(tex,ow,oh)==src);
    p.fxaa=true;
    GLuint out=PresentPostProcess(tex,w,h,&ow,&oh,0);
    Check(out==p.fxaa_out.tex && ow==w && oh==h);
    auto aa=read(out,ow,oh);
    Check(aa!=src && aa.front()==src.front() && aa.back()==src.back());
    for(unsigned i=0;i<aa.size();++i) Check(((aa[i]^src[i]) & 0xff000000u)==0);
    p.smaa=true; p.fxaa=false;
    out=PresentPostProcess(tex,w,h,&ow,&oh,0);
    Check(out==p.smaa_out.tex && ow==w && oh==h);
    auto smaa=read(out,ow,oh);
    p.fxaa=true;
    out=PresentPostProcess(tex,w,h,&ow,&oh,0);
    Check(out==p.fxaa_out.tex && ow==w && oh==h);
    Check(read(out,ow,oh)!=smaa);
    g_present_target_w=63; g_present_target_h=47; // legacy resolve's <5% tolerance
    out=PresentPostProcess(tex,w,h,&ow,&oh,0);
    Check(out==p.fxaa_out.tex && ow==63 && oh==47 && p.fxaa_out.w==63 && p.fxaa_out.h==47);
    g_present_target_w=37; g_present_target_h=27;
    p.sharpen=0.4f;
    // About three rendered pixels per displayed one: FXAA steps aside (it dots
    // thin lines that supersampling already smoothed) unless RC3's way is asked for.
    out=PresentPostProcess(tex,w,h,&ow,&oh,0);
    Check(out==p.sharpened.tex && ow==37 && oh==27 && p.fxaa_out.w==63 && p.fxaa_out.h==47);
    p.fxaa_always=true;
    out=PresentPostProcess(tex,w,h,&ow,&oh,0);
    Check(out==p.sharpened.tex && ow==37 && oh==27 && p.fxaa_out.w==37 && p.fxaa_out.h==27);
    p.fxaa_always=false;
    p.sharpen=0; g_present_target_w=w; g_present_target_h=h;
    g_force_fxaa_target_failure=true; // forces reallocation failure after resize
    out=PresentPostProcess(tex,w,h,&ow,&oh,0);
    Check(!p.fxaa && out==p.smaa_out.tex && read(out,ow,oh)==smaa);
    g_force_fxaa_target_failure=false;
    g_present_target_w=g_present_target_h=0;
    g_render_scale=1;
    Check(!Nv2aGlQueueScaledScanout(0,2560,nullptr)); // untouched 1x/CPU lane
    glDeleteTextures(1,&tex);
    puts("PASS: presenter Off, FXAA, SMAA, stack; FXAA preserves flat pixels and alpha, resize and CAS ordering, failed FXAA resumes exact SMAA, legacy 1x fallback");
}

// GH_FINE_IMAGE: supersamples average as light, flat black/white stay exact, a
// flat grey keeps its mean under dither, and the pattern is the same each frame.
static void TestFineImage() {
    PresentPost saved=g_post; g_post=PresentPost{};
    SetEnvironmentVariableA("GH_FINE_IMAGE","1"); PresentPostInit(); SetEnvironmentVariableA("GH_FINE_IMAGE",nullptr);
    auto& p=g_post; Check(p.fine && p.dither_prog); p.smaa=p.fxaa=false; p.bloom=p.contrast=p.sharpen=0; p.downscale=true; p.test_tw=p.test_th=0;
    const unsigned w=768,h=576; std::vector<uint32_t> src(w*h);
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
        src[y*w+x]=0xff000000u|(x<192?0u:x<384?0xffffffu:x<576?((x^y)&1?0xffffffu:0u):0x232323u);
    GLuint tex=0; glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,src.data());
    g_present_target_w=w/12*4; g_present_target_h=h/12*4; const unsigned tw=w/3,th=h/3;   // 3 samples each way
    auto run=[&]{ unsigned ow=0,oh=0; GLuint out=PresentPostProcess(tex,w,h,&ow,&oh,0); Check(out==p.dithered.tex && ow==tw && oh==th);
        std::vector<uint32_t> o(tw*th); glGetTextureSubImage(out,0,0,0,0,tw,th,1,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(o.size()*4),o.data()); Check(glGetError()==GL_NO_ERROR); return o; };
    const auto a=run(); Check(run()==a);
    double check=0,grey=0; unsigned n=0,spread=0;
    for(unsigned y=2;y<th-2;++y)for(unsigned x=2;x<60;++x){
        Check((a[y*tw+x]&0xffffffu)==0 && (a[y*tw+x+64]&0xffffffu)==0xffffffu);
        check+=a[y*tw+x+128]&255; const unsigned g=a[y*tw+x+192]&255; grey+=g; Check(g>=0x22&&g<=0x24); spread|=1u<<(g-0x22); ++n; }
    Check(fabs(check/n-186.0)<4 && fabs(grey/n-0x23)<0.1);   // a display-value average would be 128
    g_present_target_w=g_present_target_h=0; glDeleteTextures(1,&tex); g_post=saved;
    puts("PASS: fine image averages supersamples as light, keeps black/white exact and grey mean, stable dither");
}

#include "gh_direct_present_tests.inc"

static void TestAmbientOcclusion() {
    // A floor meeting a wall, open sky at the top, a near "HUD" block and a marked see-through block.
    const float proj[4]={1.08055f,1.92098f,-1.0012f,-1.0006f}; const unsigned w=640,h=480;
    uint32_t c[136][4]={}; float m[4][4]={{proj[0]},{0,proj[1]},{0,0,proj[2],proj[3]},{0,0,-1.0f}}; float cam[4];
    memcpy(c[99],m,sizeof m); Check(AoReadCamera(c,cam) && !memcmp(cam,proj,sizeof cam));
    m[0][1]=0.01f; memcpy(c[99],m,sizeof m); Check(!AoReadCamera(c,cam));   // a rotated (shadow) projection
    memset(c[99],0,sizeof m); Check(!AoReadCamera(c,cam));
    auto in=[](unsigned x,unsigned y,unsigned x0,unsigned y0){return x>=x0&&x<x0+60&&y>=y0&&y<y0+60;};
    std::vector<uint32_t> zs(w*h),src(w*h,0x55808080u);
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const float ny=(y+0.5f)/h*2-1; float d=100; if(ny<0)d=std::min(d,20*proj[1]/-ny);
        uint32_t stencil=0; if(in(x,y,100,80))d=19; if(in(x,y,400,80)){d=70;stencil=0x80;}
        const double z=y>=440?1.0:double(proj[3])/d-proj[2];
        zs[y*w+x]=uint32_t(z*0xffffff+0.5)<<8|stencil; }
    GLuint t[2]; glGenTextures(2,t);
    glBindTexture(GL_TEXTURE_2D,t[1]); glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH24_STENCIL8,w,h,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,zs.data());
    auto run=[&](bool marks,float broad=0,float strength=1){ glBindTexture(GL_TEXTURE_2D,t[0]); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,src.data());
        AoRun(t[0],t[1],w,h,proj,strength,24.0f,broad,0,marks); std::vector<uint32_t> o(w*h);
        glGetTextureSubImage(t[0],0,0,0,0,w,h,1,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(o.size()*4),o.data()); Check(glGetError()==GL_NO_ERROR); return o; };
    const auto a=run(true); Check(run(true)==a);
    // The seam between floor and wall: ny = -20*sy/100.
    const unsigned seam=unsigned((1-20*proj[1]/100)*0.5f*h); unsigned corner=0,wall=0,n=0;
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){ const uint32_t v=a[y*w+x]; Check(v>>24==0x55 && (v&255)<=0x80);
        if(y>=442||(in(x,y,100,80))||(x>=404&&x<456&&y>=84&&y<136)) Check(v==src[0]); }
    for(unsigned x=250;x<350;++x){ corner+=a[(seam+2)*w+x]&255; wall+=a[(seam+200)*w+x]&255; ++n; }
    Check(corner/n<0x68 && wall/n>=0x7e);
    for(unsigned x=250;x<350;++x) Check(abs(int(a[(seam+2)*w+x]&255)-int(corner/n))<=4);   // no pattern left
    for(unsigned y=90;y<130;++y) Check((a[y*w+95]&255)+3>=(a[y*w+60]&255));               // the HUD block casts nothing
    // The broad layer reaches further, leaves the same things alone, and 200% is stronger.
    const auto wide=run(true,110), heavy=run(true,110,2); Check(run(true,110)==wide); unsigned reach[3]={},high=0; n=0;
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) if(y>=444||in(x,y,100,80)||(x>=408&&x<452&&y>=88&&y<132)) Check(wide[y*w+x]==src[0]&&heavy[y*w+x]==src[0]);
    for(unsigned x=250;x<350;++x){ const unsigned p=(seam+45)*w+x; reach[0]+=a[p]&255; reach[1]+=wide[p]&255; reach[2]+=heavy[p]&255; high+=wide[(seam+240)*w+x]&255; ++n; }
    Check(reach[1]/n+4<reach[0]/n && reach[2]/n+4<reach[1]/n && high/n>=0x7c);
    const auto b=run(false); Check(b!=a);   // unmarked, the block shades like anything solid
    for(int u=4;u<7;++u){ glActiveTexture(GL_TEXTURE0+u); GLint v=-1; glGetIntegerv(GL_TEXTURE_BINDING_2D,&v); Check(!v); glGetIntegerv(GL_SAMPLER_BINDING,&v); Check(!v); }
    glUseProgram(0); Nv2aForeignActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,0); glDeleteTextures(2,t); Check(glGetError()==GL_NO_ERROR);
    puts("PASS: ambient occlusion darkens a corner evenly, broad layer reaches further, leaves open wall, sky, HUD, marked parts and alpha alone");
}
static void TestBouncedColour() {
    // The same floor and wall, the wall painted red, with a near "HUD" block and a marked see-through block.
    const float proj[4]={1.08055f,1.92098f,-1.0012f,-1.0006f}; const unsigned w=640,h=480;
    auto in=[](unsigned x,unsigned y,unsigned x0,unsigned y0){return x>=x0&&x<x0+60&&y>=y0&&y<y0+60;};
    const uint32_t grey=0x55404040u, red=0x552020c0u; std::vector<uint32_t> zs(w*h),src(w*h);
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const float ny=(y+0.5f)/h*2-1; float d=100; if(ny<0)d=std::min(d,20*proj[1]/-ny); src[y*w+x]=d<100||y>=440?grey:red;
        uint32_t stencil=0; if(in(x,y,100,80)){d=19;src[y*w+x]=grey;} if(in(x,y,400,80)){d=70;stencil=0x80;src[y*w+x]=grey;}
        const double z=y>=440?1.0:double(proj[3])/d-proj[2]; zs[y*w+x]=uint32_t(z*0xffffff+0.5)<<8|stencil; }
    GLuint t[2]; glGenTextures(2,t);
    glBindTexture(GL_TEXTURE_2D,t[1]); glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH24_STENCIL8,w,h,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,zs.data());
    auto run=[&](const std::vector<uint32_t>& from,float strength,bool first=false,int view=0){ glBindTexture(GL_TEXTURE_2D,t[0]); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,from.data());
        BounceCollect(t[0],t[1],w,h,proj,160.0f,true); BounceAdd(t[0],t[1],w,h,proj,strength,view,first); std::vector<uint32_t> o(w*h);
        glGetTextureSubImage(t[0],0,0,0,0,w,h,1,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(o.size()*4),o.data()); Check(glGetError()==GL_NO_ERROR); return o; };
    const auto a=run(src,1), b=run(src,2); Check(run(src,1)==a);
    for(const auto* o:{&a,&b}) for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){ const uint32_t v=(*o)[y*w+x], s=src[y*w+x]; Check(v>>24==0x55);
        for(int k=0;k<24;k+=8)Check((v>>k&255)>=(s>>k&255));   // it only ever adds light
        if(y>=444||in(x,y,100,80)||(x>=408&&x<452&&y>=88&&y<132)) Check(v==s); }
    const unsigned seam=unsigned((1-20*proj[1]/100)*0.5f*h); auto mean=[&](const std::vector<uint32_t>& o,unsigned y,int k){ unsigned s=0; for(unsigned x=250;x<350;++x)s+=o[y*w+x]>>k&255; return s/100.0f; };
    const float near_red=mean(a,seam-6,0)-64, near_green=mean(a,seam-6,8)-64, far_red=mean(a,8,0)-64, strong=mean(b,seam-6,0)-64;
    printf("bounced colour: floor by the wall red +%.1f green +%.1f, far floor red +%.1f, at 200%% +%.1f\n",near_red,near_green,far_red,strong);
    Check(near_red>4 && near_red>3*near_green && near_red>far_red+2 && strong>near_red*1.15f);   // eased off beside something this bright
    for(unsigned x=250;x<350;++x)Check(fabsf(float(a[(seam-6)*w+x]&255)-64-near_red)<=2.5f);   // no pattern left
    // A grey world stays grey, and a black one stays black.
    std::vector<uint32_t> plain(w*h,0x55606060u), black(w*h,0x55000000u); for(uint32_t v:run(plain,2)){ const int r=v&255,g=v>>8&255,l=v>>16&255; Check(abs(r-g)<=1&&abs(g-l)<=1); } Check(run(black,2)==black);
    // Under a slanted bright edge the added light runs evenly along it, without the coarse map's steps.
    std::vector<uint32_t> window(w*h); for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) window[y*w+x]=y>300+0.3f*(float(x)-320)?0x55e0e0e0u:0x55404040u;
    float ripple[3]={}; for(int k=0;k<3;++k){ const auto o=run(window,3,k==0,k==2); for(unsigned below:{24u,36u,48u}){ std::vector<float> v(w);
        for(unsigned x=60;x<580;++x){ const float edge=300+0.3f*(float(x)-320)-below; for(int j=-2;j<=2;++j) v[x]+=float(o[unsigned(edge+j)*w+x]&255)/5; }
        for(unsigned x=140;x<500;++x){ float s=0; for(int j=-64;j<=64;++j) s+=v[x+j]; ripple[k]=std::max(ripple[k],fabsf(v[x]-s/129)); } } }
    printf("bounced colour: unevenness along a slanted window edge %.2f with the first map, %.2f now (light alone %.2f)\n",ripple[0],ripple[1],ripple[2]);
    Check(ripple[1]<ripple[0]*0.5f);
    for(int u=4;u<8;++u){ glActiveTexture(GL_TEXTURE0+u); GLint v=-1; glGetIntegerv(GL_TEXTURE_BINDING_2D,&v); Check(!v); glGetIntegerv(GL_SAMPLER_BINDING,&v); Check(!v); }
    glUseProgram(0); Nv2aForeignActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,0); glDeleteTextures(2,t); Check(glGetError()==GL_NO_ERROR);
    puts("PASS: bounced colour tints the floor beside a painted wall, fades with distance, leaves sky, HUD, marked parts and alpha alone");
}
static void TestSoftShadows() {
    // The two generated programs and the averaging between them: a silhouette whose edge is
    // halfway across the picture, 50 units from the light, over floors at several distances.
    const char* vs="#version 330\n" STRUCT_VERTEX_DATA "noperspective out VertexData g_vtx; uniform vec4 at; uniform float w; uniform float solid=1.0;\n"
        "void main(){ vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2); gl_Position=vec4(p*2-1,0,1); g_vtx.inv_w=1.0/w; g_vtx.D0=vec4(0,0,0,solid)/w; g_vtx.D1=vec4(0);"
        "g_vtx.B0=vec4(0); g_vtx.B1=vec4(0); g_vtx.Fog=0; g_vtx.T0=vec4(p.x*at.x+at.y,0.5,0,1)*at.z/w; g_vtx.T1=vec4(0); g_vtx.T2=vec4(0); g_vtx.T3=vec4(0); }";
    auto make=[&](int role) {
        PshState state={}; state.soft_shadow=uint8_t(role); state.shader_stage_program=role==2?1:0;
        const unsigned in=role==2?8:4; state.final_inputs_0=in; state.final_inputs_1=(in|0x10)<<8;   // t0 or v0
        QString* text=psh_translate(state); const char* parts[2]={vs,qstring_get_str(text)}; GLuint p=glCreateProgram();
        for(int k=0;k<2;++k){ GLuint s=glCreateShader(k?GL_FRAGMENT_SHADER:GL_VERTEX_SHADER); glShaderSource(s,1,&parts[k],nullptr); glCompileShader(s);
            GLint ok; glGetShaderiv(s,GL_COMPILE_STATUS,&ok); if(!ok){char log[4096];glGetShaderInfoLog(s,sizeof log,nullptr,log);throw std::runtime_error(log);} glAttachShader(p,s); glDeleteShader(s); }
        qobject_unref(text); glLinkProgram(p); GLint ok; glGetProgramiv(p,GL_LINK_STATUS,&ok); Check(ok!=0); return p; };
    const GLuint mask=make(1), overlay=make(2); GLuint fbo,vao,t[2]; glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo); glGenVertexArrays(1,&vao); glBindVertexArray(vao);
    glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glColorMask(1,1,1,1);
    glGenTextures(2,t); Nv2aForeignActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,t[0]); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1536,1536,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D,t[1]); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,1024,1,0,GL_RGBA,GL_FLOAT,nullptr); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t[0],0); Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glViewport(0,0,1536,1536); glDisable(GL_SCISSOR_TEST); glClearColor(0,0,0,0); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST); glScissor(0,0,768,1536);
    glUseProgram(mask); glUniform1f(glGetUniformLocation(mask,"w"),50.0f); glDrawArrays(GL_TRIANGLES,0,3); glDisable(GL_SCISSOR_TEST);
    uint8_t px[4]; glReadPixels(100,100,1,1,GL_RGBA,GL_UNSIGNED_BYTE,px); Check(px[3]==255 && fabsf((px[0]*65536+px[1]*256+px[2])/16384.0f-50.0f)<0.01f);
    // Something half see-through, 80 away, over the solid part and over nothing: the darkness is mixed as the title wants, the distance stays whole.
    const GLint solid=glGetUniformLocation(mask,"solid"); glUniform1f(solid,0.5f); glUniform1f(glGetUniformLocation(mask,"w"),80.0f);
    glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glEnable(GL_SCISSOR_TEST); glScissor(600,0,336,1536);
    uint8_t was[2][4], now[2][4];
    for(int k=0;k<2;++k){ if(k) glBlendFuncSeparate(GL_ONE,GL_ZERO,GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA); else glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_BLEND); glUniform1f(solid,1.0f); glUniform1f(glGetUniformLocation(mask,"w"),50.0f); glScissor(600,0,168,1536); glDrawArrays(GL_TRIANGLES,0,3);
        glScissor(768,0,168,1536); glClear(GL_COLOR_BUFFER_BIT); glEnable(GL_BLEND); glUniform1f(solid,0.5f); glUniform1f(glGetUniformLocation(mask,"w"),80.0f);
        glScissor(600,0,336,1536); glDrawArrays(GL_TRIANGLES,0,3);
        for(int i=0;i<2;++i) glReadPixels(i?800:700,100,1,1,GL_RGBA,GL_UNSIGNED_BYTE,(k?now:was)[i]); }
    for(int i=0;i<2;++i){ auto away=[](const uint8_t* c){ return (c[0]*65536+c[1]*256+c[2])/16384.0f; };
        Check(now[i][3]==was[i][3] && fabsf(away(now[i])-80.0f)<0.01f && fabsf(away(was[i])-80.0f)>1.0f); }
    glDisable(GL_BLEND); glBlendFunc(GL_ONE,GL_ZERO); glUniform1f(solid,1.0f); glUniform1f(glGetUniformLocation(mask,"w"),50.0f);
    glScissor(0,0,768,1536); glDrawArrays(GL_TRIANGLES,0,3); glScissor(768,0,768,1536); glClear(GL_COLOR_BUFFER_BIT); glDisable(GL_SCISSOR_TEST);
    SoftBuild(t[0],1536); Check(g_soft.size==512); const GLuint soft=g_soft.tex;
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t[1],0); glViewport(0,0,1024,1); glUseProgram(overlay);
    Nv2aForeignActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,soft); glUniform1i(glGetUniformLocation(overlay,"texSamp0"),0);
    glUniform1f(glGetUniformLocation(overlay,"w"),1.0f); glUniform4f(glGetUniformLocation(overlay,"softLight"),8.0f,1.0f,0,0);
    std::vector<float> row(4096); float width[4]={}; const float floors[4]={40.0f,50.0f,65.0f,100.0f};   // before the character, touching, near, far
    for(int k=0;k<4;++k){ glUniform4f(glGetUniformLocation(overlay,"at"),1.0f,0.0f,floors[k],0); glDrawArrays(GL_TRIANGLES,0,3);
        glReadPixels(0,0,1024,1,GL_RGBA,GL_FLOAT,row.data()); Check(glGetError()==GL_NO_ERROR); unsigned partly=0;
        for(int x=0;x<1024;++x){ const float a=row[x*4+3]; Check(a>=0 && a<=1.001f && row[x*4]==0 && row[x*4+1]==0 && row[x*4+2]==0);
            if(x>=300&&x<340)Check(a>0.97f); if(x>=700)Check(a<0.03f); if(x>300)Check(a<=row[x*4-1]+0.001f); partly+=a>0.03f&&a<0.97f; }
        width[k]=partly/1024.0f; }
    Check(width[0]<0.01f && width[1]<0.01f && width[2]>2*width[1] && width[3]>1.5f*width[2] && width[3]<0.25f);
    glBindTexture(GL_TEXTURE_2D,0); glBindFramebuffer(GL_FRAMEBUFFER,0); glUseProgram(0); glDeleteTextures(2,t); glDeleteFramebuffers(1,&fbo);
    glDeleteProgram(mask); glDeleteProgram(overlay); Check(glGetError()==GL_NO_ERROR);
    printf("PASS: soft shadow edges are sharp at contact and widen with distance (%.4f, %.4f, %.4f, %.4f of the picture); distances survive the silhouette, also where it is see-through\n",width[0],width[1],width[2],width[3]);
}
#include "ray_grid_test.inc"
#include "ray_room_test.inc"
int main() {
    setvbuf(stdout,nullptr,_IONBF,0);
    try {
        auto* pg = &g_nv2a_gl_state.pgraph;
        qemu_mutex_init(&pg->pgraph_lock);
        Stops([] { Nv2aGlWrite(NV_PGRAPH_RDI_INDEX,0xea0030); Nv2aGlRead(NV_PGRAPH_RDI_DATA); });
        Stops([] { Nv2aGlWrite(NV_PGRAPH_RDI_INDEX,0x3d0000); Nv2aGlRead(NV_PGRAPH_RDI_DATA); });
        // Golden layout is the hardware driver's MMIO/RDI sequence, not a call
        // to the implementation's address-to-register helper.
        for (unsigned i=0; i<8; ++i) {
            const unsigned regs[] = {0x900+i*16,0x904+i*16,0x908+i*16,0x980+i*4};
            const unsigned indices[] = {0xea0010+i*4,0xea0030+i*4,0xea0050+i*4,0xea0090+i*4};
            const unsigned values[] = {0x4000*i+2,0x4000*i+0x3fff,2560,0};
            for (unsigned k=0;k<4;++k) {
                Nv2aGlWrite(regs[k],values[k]); Write(indices[k],values[k]);
                Check(Nv2aGlRead(NV_PGRAPH_RDI_INDEX)==indices[k]+4);
                Nv2aGlWrite(NV_PGRAPH_RDI_INDEX,indices[k]);
                Check(Nv2aGlRead(NV_PGRAPH_RDI_DATA)==values[k]);
                Check(Nv2aGlRead(NV_PGRAPH_RDI_INDEX)==indices[k]+4);
            }
        }
        Nv2aGlWrite(0x9a4,3); Write(0xea0000,3);
        Nv2aGlWrite(0x9a8,0); Write(0xea0004,0);
        Nv2aGlWrite(0x9a0,0); Write(0xea000c,0);
        Nv2aGlWrite(NV_PGRAPH_RDI_INDEX,0x3d0000);
        for (unsigned i=0;i<15;++i) Nv2aGlWrite(NV_PGRAPH_RDI_DATA,0);
        Check(Nv2aGlRead(NV_PGRAPH_RDI_INDEX)==0x3d003c);
        Nv2aGlWrite(NV_PGRAPH_RDI_INDEX,0x3d0000);
        for (unsigned i=0;i<15;++i) Check(Nv2aGlRead(NV_PGRAPH_RDI_DATA)==0);
        // Distinct banks retain their own value, until explicitly synchronized.
        Nv2aGlWrite(0x904,123);
        Nv2aGlWrite(NV_PGRAPH_RDI_INDEX,0xea0030);
        Check(Nv2aGlRead(NV_PGRAPH_RDI_DATA)==0x3fff);
        Stops([] { Write(0xea0030,456); });
        Stops([] { Write(0xea0008,0); }); // hole
        Stops([] { Write(0xea0070,0); }); // after final pitch
        Stops([] { Write(0xea00b0,0); }); // after final zcomp
        Stops([] { Write(0xea1ffc,0); }); // outside bank
        Stops([] { Write(0x3d003c,0); }); // sixteenth word
        Stops([] { Write(0x3d0000,1); }); // nonzero FD state
        Stops([] { Write(0xee0000,0); }); // unknown bank
        Nv2aGlWrite(0x980,0x84000000); Write(0xea0090,0x84000000);
        pg->surface_shape.zeta_format=NV097_SET_SURFACE_FORMAT_ZETA_Z24S8;
        pgraph_validate_depth_tile(pg,0,2560,4,false);
        try { pgraph_validate_depth_tile(pg,0,2560,4,true); return 1; } catch (const ExpectedStop&) {}
        try { pgraph_validate_depth_tile(pg,0,2560,7,false); return 1; } catch (const ExpectedStop&) {}
        try { pgraph_validate_depth_tile(pg,0,1280,4,false); return 1; } catch (const ExpectedStop&) {}
        pg->surface_shape.zeta_format=NV097_SET_SURFACE_FORMAT_ZETA_Z16;
        try { pgraph_validate_depth_tile(pg,0,2560,4,false); return 1; } catch (const ExpectedStop&) {}
        Nv2aGlWrite(0x980,0x80000000);
        Stops([] { Write(0xea0090,0x80000000); }); // unsupported Z16 compression
        // Real hidden WGL context and real Kelvin dispatch: verify both host
        // rasterizer selections. No game data, framebuffer display or emulator.
        auto* context = glo_context_create();
        if (getenv("GH_RT_ONLY")) { TestRayGrid(); TestRoomShader(); glo_context_destroy(context); return 0; }
        glGetFloatv(GL_ALIASED_LINE_WIDTH_RANGE,g_line_limits);g_line_width=-1;g_array_buffer_valid=false;
        pg->regs[NV_PGRAPH_CTX_CONTROL] = NV_PGRAPH_CTX_CONTROL_CHID;
        pg->regs[NV_PGRAPH_CTX_CACHE1] = NV_KELVIN_PRIMITIVE;
        for (unsigned first=0; first<2; ++first) {
            pgraph_handle_method(&g_nv2a_gl_state,0,NV097_SET_FLAT_SHADE_OP,first);
            GLint convention=0; glGetIntegerv(GL_PROVOKING_VERTEX,&convention);
            Check(convention==int(first ? GL_FIRST_VERTEX_CONVENTION : GL_LAST_VERTEX_CONVENTION));
        }
        // Exercise both public dispatch routes, with/without the pusher's
        // batch lock. Removing timing must preserve real register/GL effects.
        const auto old_fifo=pg->regs[NV_PGRAPH_FIFO];
        pg->regs[NV_PGRAPH_FIFO]|=NV_PGRAPH_FIFO_ACCESS;
        for(bool profile : {false,true}) for(bool held : {false,true}) {
            g_nv2a_profile_enabled=profile;
            if(held) Nv2aGlBatchLock(true);
            for(unsigned first : {0u,1u}) {
                Nv2aGlMethod(0,NV097_SET_FLAT_SHADE_OP,first);
                GLint convention=0;glGetIntegerv(GL_PROVOKING_VERTEX,&convention);
                Check(convention==int(first?GL_FIRST_VERTEX_CONVENTION:GL_LAST_VERTEX_CONVENTION));
            }
            if(held) {
                pg->inline_elements_length=0;
                const uint32_t words[]={0x00020001,0x00040003};
                Nv2aGlMethodArray(0,0x1800,words,2);
                Check(pg->inline_elements_length==4);
                for(unsigned i=0;i<4;++i) Check(pg->inline_elements[i]==i+1);
                pg->inline_elements_length=0;Nv2aGlBatchLock(false);
            }
        }
        g_nv2a_profile_enabled=false;pg->regs[NV_PGRAPH_FIFO]=old_fifo;
        puts("PASS: profiled/unprofiled command dispatch preserves GL effects, batch locking and bulk index data");
        auto method = [](unsigned m,unsigned v) { pgraph_handle_method(&g_nv2a_gl_state,0,m,v); };
        method(0x37c,GL_SMOOTH);
        GLint state=0; glGetIntegerv(GL_SHADE_MODEL,&state); Check(state==GL_SMOOTH);
        Check((pg->regs[NV_PGRAPH_CONTROL_3]&0x81)==0x81); // shade + provoking selection
        try { method(0x37c,GL_FLAT); return 1; } catch (const ExpectedStop&) {}
        method(0x16bc,1);
        GLboolean edge=GL_FALSE; glGetBooleanv(GL_EDGE_FLAG,&edge); Check(edge==GL_TRUE);
        try { method(0x16bc,0); return 1; } catch (const ExpectedStop&) {}
        glEnable(GL_MULTISAMPLE); glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE); glEnable(GL_SAMPLE_ALPHA_TO_ONE);
        method(0x1d7c,0xffff0000);
        Check(pg->regs[0x19bc]==0xffff0000);
        Check(!glIsEnabled(GL_MULTISAMPLE) && !glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE) && !glIsEnabled(GL_SAMPLE_ALPHA_TO_ONE));
        try { method(0x1d7c,0xffff0001); return 1; } catch (const ExpectedStop&) {}
        pg->regs[0x1a84]=0x16;
        method(NV097_SET_COMPRESS_ZBUFFER_EN,1); Check(pg->regs[0x1a84]==0x17);
        method(NV097_SET_COMPRESS_ZBUFFER_EN,0); Check(pg->regs[0x1a84]==0x16);
        try { method(NV097_SET_COMPRESS_ZBUFFER_EN,2); return 1; } catch (const ExpectedStop&) {}
        pg->regs[NV_PGRAPH_SETUPRASTER]=0x80000000;
        method(0x380,8); Check(pg->regs[NV_PGRAPH_SETUPRASTER]==0x80008000);
        pg->primitive_mode=PRIM_TYPE_LINES;
        pgraph_apply_line_width(pg);
        GLfloat width=0; glGetFloatv(GL_LINE_WIDTH,&width); Check(width==1.0f);
        method(0x380,0);
        try { pgraph_apply_line_width(pg); return 1; } catch (const ExpectedStop&) {}
        pg->primitive_mode=PRIM_TYPE_TRIANGLES;
        pgraph_apply_line_width(pg); // unused zero line width cannot affect fill
        try { method(0x380,512); return 1; } catch (const ExpectedStop&) {}
        // Golden hardware encoding and full input validation. Consumption is
        // accepted only without coverage antialiasing or smoothing.
        const unsigned swaths[]={0,1,2,3,4,15};
        for (unsigned value : swaths) {
            pg->regs[NV_PGRAPH_SETUPRASTER]=0xf1fff1ffu;
            method(0x9f8,value);
            Check(pg->regs[NV_PGRAPH_SETUPRASTER]==(0xf1fff1ffu|((value&7u)<<25)));
            Check(pg->swath_width_written && pg->swath_width_parameter==value && pg->swath_width_subchannel==0);
            for (unsigned aa=0; aa<3; ++aa) {
                pg->surface_shape.anti_aliasing=aa;
                pgraph_require_swath_raster_semantics(pg);
            }
            pg->surface_shape.anti_aliasing=3;
            try { pgraph_require_swath_raster_semantics(pg); return 1; } catch (const ExpectedStop&) {}
            pg->surface_shape.anti_aliasing=0;
            for (unsigned smooth : {0x200u,0x400u,0x800u}) {
                pg->regs[NV_PGRAPH_SETUPRASTER]|=smooth;
                try { pgraph_require_swath_raster_semantics(pg); return 1; } catch (const ExpectedStop&) {}
                pg->regs[NV_PGRAPH_SETUPRASTER]&=~smooth;
            }
        }
        for (unsigned value : {5u,6u,7u,8u,9u,10u,11u,12u,13u,14u,16u,0x104u,0x80000004u,0xffffffffu}) {
            unsigned before=pg->regs[NV_PGRAPH_SETUPRASTER];
            try { method(0x9f8,value); return 1; } catch (const ExpectedStop&) {}
            Check(pg->regs[NV_PGRAPH_SETUPRASTER]==before && pg->swath_width_parameter==15);
        }
        pg->swath_width_written=false;
        try { pgraph_require_swath_raster_semantics(pg); return 1; } catch (const ExpectedStop&) {}
        try { OpenGL_draw_state_update(&g_nv2a_gl_state); return 1; } catch (const ExpectedStop&) {}
        pg->swath_width_written=true;
        puts("PASS: SWATH_WIDTH encoding/input validation; consumption accepted without coverage AA/smoothing, refused with them and before reset");
        // ZMIN_MAX_CONTROL: Envytools bit mapping, validation and consumption.
        pg->regs[NV_PGRAPH_SETUPRASTER]=0; pg->regs[0x1a84]=0x7;
        try { pgraph_require_depth_control_semantics(pg); return 1; } catch (const ExpectedStop&) {} // reset unestablished
        method(0x1d78,0x111);
        Check(pg->regs[NV_PGRAPH_SETUPRASTER]==((1u<<30)|(1u<<5)) && pg->regs[0x1a84]==0x17);
        try { pgraph_require_depth_control_semantics(pg); return 1; } catch (const ExpectedStop&) {}
        method(0x1d78,1);
        Check(pg->regs[NV_PGRAPH_SETUPRASTER]==(1u<<30) && pg->regs[0x1a84]==0x7);
        for (unsigned bad : {2u,8u,0x1000u,0x80000001u}) {
            try { method(0x1d78,bad); return 1; } catch (const ExpectedStop&) {}
            Check(pg->regs[NV_PGRAPH_SETUPRASTER]==(1u<<30));
        }
        pg->regs[NV_PGRAPH_CONTROL_0]=0;
        pgraph_require_depth_control_semantics(pg); // clip only: any range
        pg->regs[NV_PGRAPH_CONTROL_0]=NV_PGRAPH_CONTROL_0_ZENABLE;
        pg->surface_shape.zeta_format=NV097_SET_SURFACE_FORMAT_ZETA_Z24S8;
        float zmin=0.0f, zmax=16777215.0f;
        memcpy(&pg->regs[NV_PGRAPH_ZCLIPMIN],&zmin,4); memcpy(&pg->regs[NV_PGRAPH_ZCLIPMAX],&zmax,4);
        pgraph_require_depth_control_semantics(pg);
        zmax=1.0f; memcpy(&pg->regs[NV_PGRAPH_ZCLIPMAX],&zmax,4);
        try { pgraph_require_depth_control_semantics(pg); return 1; } catch (const ExpectedStop&) {}
        pg->surface_shape.zeta_format=NV097_SET_SURFACE_FORMAT_ZETA_Z16; zmax=65535.0f;
        memcpy(&pg->regs[NV_PGRAPH_ZCLIPMAX],&zmax,4);
        pgraph_require_depth_control_semantics(pg);
        pg->regs[NV_PGRAPH_SETUPRASTER]|=NV_PGRAPH_SETUPRASTER_Z_FORMAT;
        try { pgraph_require_depth_control_semantics(pg); return 1; } catch (const ExpectedStop&) {}
        pg->regs[NV_PGRAPH_SETUPRASTER]&=~NV_PGRAPH_SETUPRASTER_Z_FORMAT;
        pg->primitive_mode=NV097_SET_BEGIN_END_OP_POINTS;
        try { pgraph_require_depth_control_semantics(pg); return 1; } catch (const ExpectedStop&) {}
        pg->primitive_mode=PRIM_TYPE_TRIANGLES;
        method(0x1d84,3); Check(pg->regs[0x1a84]==0x7); // occlusion cull: latched, output-invariant
        try { method(0x1d84,4); return 1; } catch (const ExpectedStop&) {}
        method(0x17c4,1);   // two-sided lighting: latched; front colours used (as xemu)
        Check(pg->regs[NV_PGRAPH_SETUPRASTER]&(1u<<24));
        pgraph_require_depth_control_semantics(pg);
        try { method(0x17c4,2); return 1; } catch (const ExpectedStop&) {}
        method(0x17c4,0);
        Check(!(pg->regs[NV_PGRAPH_SETUPRASTER]&(1u<<24)));
        method(0x147c,1);
        try { pgraph_require_depth_control_semantics(pg); return 1; } catch (const ExpectedStop&) {}
        method(0x147c,0);
        method(0x320,1);
        try { pgraph_require_depth_control_semantics(pg); return 1; } catch (const ExpectedStop&) {}
        method(0x320,0);
        pgraph_require_depth_control_semantics(pg);
        puts("PASS: ZMIN_MAX_CONTROL bits/validation, depth-value range rule, stipple/smooth/point refusals, two-side latch");
        Check(glGetError()==GL_NO_ERROR);
        // Reasserting clip state must retain pending writes without forcing a
        // readback/rebind. This fixture has no DMA surface at this point, so
        // the previous eager path would try to access one and fail.
        pg->surface_shape.clip_x=80; pg->surface_shape.clip_width=480;
        pg->surface_shape.clip_y=0; pg->surface_shape.clip_height=480;
        pg->surface_color.draw_dirty=true; pg->surface_color.write_enabled_cache=true;
        pg->opengl_enabled=true;
        auto downloads=g_nv2a_readbacks[0];
        method(NV097_SET_SURFACE_CLIP_HORIZONTAL,80|(480<<16));
        method(NV097_SET_SURFACE_CLIP_VERTICAL,480<<16);
        pg->surface_color.pitch=2560; pg->surface_zeta.pitch=2560;
        pg->surface_color.offset=0x204000; pg->surface_zeta.offset=0x400000;
        method(NV097_SET_SURFACE_PITCH,2560|(2560<<16));
        method(NV097_SET_SURFACE_COLOR_OFFSET,0x204000); method(NV097_SET_SURFACE_ZETA_OFFSET,0x400000);
        uint32_t format=0;
        SET_MASK(format,NV097_SET_SURFACE_FORMAT_COLOR,pg->surface_shape.color_format);
        SET_MASK(format,NV097_SET_SURFACE_FORMAT_ZETA,pg->surface_shape.zeta_format);
        SET_MASK(format,NV097_SET_SURFACE_FORMAT_TYPE,pg->surface_type);
        SET_MASK(format,NV097_SET_SURFACE_FORMAT_ANTI_ALIASING,pg->surface_shape.anti_aliasing);
        SET_MASK(format,NV097_SET_SURFACE_FORMAT_WIDTH,pg->surface_shape.log_width);
        SET_MASK(format,NV097_SET_SURFACE_FORMAT_HEIGHT,pg->surface_shape.log_height);
        method(NV097_SET_SURFACE_FORMAT,format);
        uint32_t control=0;
        SET_MASK(control,NV097_SET_CONTROL0_STENCIL_WRITE_ENABLE,bool(pg->regs[NV_PGRAPH_CONTROL_0]&NV_PGRAPH_CONTROL_0_STENCIL_WRITE_ENABLE));
        SET_MASK(control,NV097_SET_CONTROL0_Z_FORMAT,GET_MASK(pg->regs[NV_PGRAPH_SETUPRASTER],NV_PGRAPH_SETUPRASTER_Z_FORMAT));
        SET_MASK(control,NV097_SET_CONTROL0_Z_PERSPECTIVE_ENABLE,bool(pg->regs[NV_PGRAPH_CONTROL_0]&NV_PGRAPH_CONTROL_0_Z_PERSPECTIVE_ENABLE));
        SET_MASK(control,NV097_SET_CONTROL0_COLOR_SPACE_CONVERT,GET_MASK(pg->regs[NV_PGRAPH_CONTROL_0],NV_PGRAPH_CONTROL_0_CSCONVERT));
        method(NV097_SET_CONTROL0,control);
        Check(pg->surface_color.draw_dirty && pg->surface_color.write_enabled_cache && g_nv2a_readbacks[0]==downloads);
        pg->surface_color.draw_dirty=false; pg->surface_color.write_enabled_cache=false;
        puts("PASS: identical clip/format/pitch/offset/control state retains dirty surface without an implicit fence or readback");
        TestDotTextures();
        TestFixedViewportTranslation();
        TestAnisotropy();
        TestVertexConstantBatches();
        TestShaderStateEquality();
        TestStateReuse();
        TestFixedStateGroups();
        TestDepthColorCompute();
        TestDxtLogicalExtents();
        TestReadbackRows();
        TestResolutionScale();
        TestGpuDepthExpansion();
        TestPartialClearTallerDepthTarget(); TestBlitOverDepthSurface();
        TestGpuDepthUploadMicrobenchmark();
        TestGpuDepthExpansionFallback();
        TestOwnedFlushWriteWatch();
        TestOwnedScanout();
        TestMutableTexture();
        TestVertexMirrorHarvest();
        TestEmptyDraw();
        TestTexturePackPath(); TestFxaaPresentation(); TestFineImage(); TestAmbientOcclusion(); TestBouncedColour(); TestSoftShadows();
        VerifyDirectWindow();
        glo_context_destroy(context);
        // M2MF object binding must really load PRAMIN and retain DMA setup.
        uint32_t objects[8]={0,0,0,0,NV_MEMORY_TO_MEMORY_FORMAT,2,3,4};
        g_nv2a_gl_state.pramin.ramin_ptr=reinterpret_cast<uint8_t*>(objects);
        g_nv2a_gl_state.pramin.ramin_size=sizeof(objects);
        pgraph_handle_method(&g_nv2a_gl_state,1,0,16);
        Check(pg->regs[NV_PGRAPH_CTX_SWITCH2]==2 && pg->m2mf_object==16);
        pgraph_handle_method(&g_nv2a_gl_state,1,0x184,0x100);
        pgraph_handle_method(&g_nv2a_gl_state,1,0x188,0x200);
        Check(pg->m2mf_dma_input==0x100 && pg->m2mf_dma_output==0x200);
        try { pgraph_handle_method(&g_nv2a_gl_state,1,0x328,0); return 1; } catch (const ExpectedStop&) {}
        puts("PASS: real hidden GL state (provoking vertex, smooth shading, boundary edges, disabled MSAA, line width), depth-control bits and M2MF setup; unsupported variants stop");
        TestBlitNullContexts();
        puts("PASS: actual PGRAPH MMIO RDI tile/config copies, readback, DWORD increment, FD reset, expanded Z24S8 surface checks, boundaries and explicit failures");
        return 0;
    } catch (const std::exception& e) { fprintf(stderr,"FAIL: %s\n",e.what()); return 1; }
      catch (...) { fputs("FAIL: unexpected stop\n",stderr); return 1; }
}
