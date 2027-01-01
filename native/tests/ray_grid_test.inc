// SPDX-License-Identifier: GPL-2.0-only
// A flat receiver only. The entire blocker is beyond the right clipping
// plane, so a depth-only/screen-space method cannot possibly observe it.
static void TestRayGrid() {
    using namespace gh_rt;
    printf("RT fixture on %s GL %s\n",glGetString(GL_RENDERER),glGetString(GL_VERSION));
    Check(init());
    const unsigned w=320,h=240;
    const float proj[4]={1.4f,1.85f,-1.0012f,-1.0006f};
    const float L[3]={0.70710678f,0,0.70710678f};
    const char* vs=R"GLSL(#version 330
        uniform float shift, blocker;
        out vec3 rtPaint;
        struct VertexData {float inv_w;};
        noperspective out VertexData g_vtx;
        void main(){
            float x=(gl_VertexID%2==0?57.0:63.0)+shift;
            float y=gl_VertexID<2?-12.0:12.0;
            float z=79.;
            if(blocker>0.5){
                z=90.; x=(gl_VertexID%2==0?-80.:80.); y*=4.;
            }
            rtPaint=vec3(1.-blocker,0,0);
            g_vtx.inv_w=1.0/z;
            gl_Position=vec4(1.4*x/z,1.85*y/z,0,1);
        })GLSL";
    GLuint p=glCreateProgram(),s=glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(s,1,&vs,nullptr); glCompileShader(s); glAttachShader(p,s);
    feedbackLayout(p); glLinkProgram(p); GLint ok=0; glGetProgramiv(p,GL_LINK_STATUS,&ok); Check(ok);
    GLuint vao,t[2]; glGenVertexArrays(1,&vao); glBindVertexArray(vao); glGenTextures(2,t);
    unsigned crowd=1;
    auto run=[&](float shift,float gain,bool masked,unsigned num,bool gi=false) {
        std::vector<unsigned> z(w*h),rgb(w*h,0x55808080u);
        for (unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x++) {
            double d=proj[3]/(y<30 ? 18. : 100.)-proj[2];
            z[y*w+x]=(y>=210 ? 0xffffffu : unsigned(d*0xffffff+0.5))<<8 | (masked && y>=100 && y<140 ? 128:0);
        }
        glBindTexture(GL_TEXTURE_2D,t[0]); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,rgb.data());
        glBindTexture(GL_TEXTURE_2D,t[1]); glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH24_STENCIL8,w,h,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,z.data());
        glUseProgram(p); glUniform1f(glGetUniformLocation(p,"shift"),shift);
        glEnable(GL_RASTERIZER_DISCARD);
        glUniform1f(glGetUniformLocation(p,"blocker"),0);
        for(unsigned i=0;i<crowd;i++) { begin(2*i,2); glDrawArrays(GL_TRIANGLE_STRIP,0,4); finish(); }
        if(gi && num==4) {
            glUniform1f(glGetUniformLocation(p,"blocker"),1);
            begin(2,2); glDrawArrays(GL_TRIANGLE_STRIP,0,4); finish();
        }
        glDisable(GL_RASTERIZER_DISCARD); Check(glGetError()==GL_NO_ERROR);
        if(gi) {
            Camera cam{}; memcpy(cam.proj,proj,sizeof proj);
            diffusePass(t[0],t[1],w,h,cam,gain,num,masked,false);
        } else dispatch(t[0],t[1],w,h,proj,L,gain,num,masked);
        glGetTextureSubImage(t[0],0,0,0,0,w,h,1,GL_RGBA,GL_UNSIGNED_BYTE,GLsizei(rgb.size()*4),rgb.data());
        Check(glGetError()==GL_NO_ERROR); glActiveTexture(GL_TEXTURE0);
        return rgb;
    };
    const auto zero=run(0,0,false,2), a=run(0,.32f,false,2), b=run(16,.32f,false,2), mask=run(0,.32f,true,2);
    const int center=120*w+247;
    printf("Off-frustum strip. Receiver RGB red %u -> %u, moved %u, masked %u, new location %u\n",
        zero[center]&255,a[center]&255,b[center]&255,mask[center]&255,b[center+36]&255);
    Check((a[center]&255)<116 && b[center]==zero[center] && (b[center+36]&255)<116 && mask[center]==zero[center]);
    Check(run(0,.32f,false,2)==a && run(0,.32f,false,0)==zero && run(0,.32f,false,maxTriangles+1)==zero);
    crowd=1500; Check(run(0,.32f,false,3000)==a); crowd=1;   // 3000 triangles in one place: no square holes
    for(unsigned i=0;i<w*h;i++){
        Check(zero[i]==0x55808080u && (a[i]>>24)==0x55u);
        if(i/w<78 || i/w>162 || i%w<228 || i%w>265) Check(a[i]==zero[i]);
    }
    if(bounce()>0) {
        const auto red=run(0,1,false,2,true), blocked=run(0,1,false,4,true), masked=run(0,1,true,2,true);
        unsigned changed=0, peak=0;
        for(unsigned i=0;i<w*h;i++){
            Check((red[i]&0xffffff00u)==(zero[i]&0xffffff00u));
            if(i/w<30 || i/w>=210) Check(red[i]==zero[i]);
            if(i/w>=104 && i/w<136) Check(masked[i]==zero[i]);
            if(red[i]!=zero[i]) { ++changed; peak=std::max(peak,(red[i]&255u)-128u); }
        }
        printf("GI offscreen red: %u changed, peak +%u, blocked equals input %d\n",changed,peak,blocked==zero);
        Check(changed>100 && peak>4 && blocked==zero && red==run(0,1,false,2,true));
        Check(run(0,0,false,2,true)==zero && run(0,1,false,0,true)==zero &&
              run(0,1,false,maxTriangles+1,true)==zero);
        puts("PASS: one-bounce offscreen colour, nearer black occluder, zero spill to green/blue, mask, sky and HUD");
    }
    glUseProgram(0); glDeleteProgram(p); glDeleteShader(s); glDeleteTextures(2,t); reinterpret_cast<PFNGLDELETEVERTEXARRAYSPROC>(Load("glDeleteVertexArrays"))(1,&vao);
    Check(glGetError()==GL_NO_ERROR);
    puts("PASS: offscreen strip, moved caster, repeatability, stencil, sky, HUD, alpha, zero and overflow");
}
