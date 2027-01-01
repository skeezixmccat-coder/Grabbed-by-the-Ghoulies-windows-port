// SPDX-License-Identifier: GPL-2.0-only
// Optional local replay: use one unmodified D4 translated vertex program
// with generated vertices and a flat test material. No retail meshes needed.
static void TestRoomShader() {
    using namespace gh_rt;
    const char* path=getenv("GH_RT_RECIPES");
    if (!path) return;
    FILE* file=fopen(path,"rb"); Check(file!=nullptr);
    std::string vs;
    uint32_t head[4];
    while (fread(head,sizeof head,1,file)==1) {
        Check(head[0]==0x31525347 && head[1]<=(4u<<20));
        std::string s(head[1],'\0'); Check(fread(s.data(),1,s.size(),file)==s.size());
        if(s[0]!='\1') continue;
        s=s.substr(1,s.find('\1',1)-1);
        if (s.find("DP4(R1,x, v0, c[96])")==s.npos || s.find("DPH(oPos,x, R1, c[99])")==s.npos ||
            s.find("MUL(oPos,xyz, R12, c[58])")==s.npos || s.find("MAD(oPos,xyz, R12, R1.x, c[59])")==s.npos) continue;
        auto at=s.find("gl_PointSize *= @"); if(at!=s.npos) s[s.find('@',at)]='1';
        vs=s; break;
    }
    fclose(file); Check(!vs.empty());
    GLuint p=glCreateProgram();
    auto add=[&](GLenum type,const char* text) {
        GLuint shader=glCreateShader(type); glShaderSource(shader,1,&text,nullptr);
        glCompileShader(shader); GLint ok=0; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok){char msg[1024]={};glGetShaderInfoLog(shader,sizeof msg,nullptr,msg);puts(msg);}
        Check(ok); glAttachShader(p,shader); glDeleteShader(shader);
    };
    vs.insert(vs.rfind('}'),"  rtPaint=coat.rgb;\n");   // captured for the shadows too
    vs.insert(vs.find("void main()"),"out vec3 rtPaint; uniform vec4 coat;\n");
    add(GL_VERTEX_SHADER,vs.c_str());
    add(GL_FRAGMENT_SHADER,"#version 330\nuniform vec4 coat; out vec4 col; void main(){ col=coat; }");
    glBindAttribLocation(p,0,"v0"); feedbackLayout(p); glLinkProgram(p);
    GLint ok=0;glGetProgramiv(p,GL_LINK_STATUS,&ok); Check(ok); glUseProgram(p);
    const unsigned w=1280,h=960;
    GLuint tex[2],vao,vbo,fbo;
    glGenTextures(2,tex);
    glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    for(int i=0;i<2;i++) {
        glBindTexture(GL_TEXTURE_2D,tex[i]);
        glTexStorage2D(GL_TEXTURE_2D,1,i?GL_DEPTH24_STENCIL8:GL_RGBA8,w,h);
        glFramebufferTexture2D(GL_FRAMEBUFFER,i?GL_DEPTH_STENCIL_ATTACHMENT:GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex[i],0);
    }
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glViewport(0,0,w,h);glEnable(GL_DEPTH_TEST);glClearColor(.06f,.05f,.09f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glGenVertexArrays(1,&vao);glBindVertexArray(vao);glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,0,nullptr);glEnableVertexAttribArray(0);
    glUniform2f(glGetUniformLocation(p,"surfaceSize"),640,480);
    glUniform2f(glGetUniformLocation(p,"clipRange"),0,1);
    auto* pg=&g_nv2a_gl_state.pgraph;
    ShaderBinding binding{};binding.gl_program=p;binding.gl_primitive_mode=GL_TRIANGLES;
    pg->shader_binding=&binding;pg->primitive_mode=PRIM_TYPE_TRIANGLES;
    pg->surface_color.bound_w=640;pg->surface_color.bound_h=480;pg->gl_color_buffer=tex[0];
    pg->regs[NV_PGRAPH_CONTROL_0]=0x3f034405;pg->regs[NV_PGRAPH_CONTROL_1]=0xffff0070;
    pg->regs[NV_PGRAPH_CSV0_D]=0x80040000;pg->regs[NV_PGRAPH_BLEND]=0x542;pg->regs[NV_PGRAPH_SETUPRASTER]=0x58208000;
    auto constant=[&](int i,float x,float y,float z,float w) {
        float c[]={x,y,z,w};memcpy(pg->vsh_constants[i],c,sizeof c);
        char name[16];sprintf(name,"c[%d]",i);glUniform4fv(glGetUniformLocation(p,name),1,c);
    };
    constant(58,240,-240,1,0);constant(59,320.53125f,240.53125f,0,0);
    constant(99,1.44f,0,0,0);constant(100,0,1.92f,0,0);
    constant(101,0,0,-1.0012f,-1.0006f);constant(102,0,0,-1,0);
    g_ao=AoFrame{};g_ao.tex=tex[0];g_ao.epoch=g_nv2a_present_epoch;
    Check(enabled());AoCountDraw(pg,true);Check(g_ao.world==1 && g_ao.cameras==1);
    Camera cam{};Check(camera(g_ao,cam) && fabsf(cam.proj[0]-1.08f)<1e-5f);
    pg->regs[NV_PGRAPH_BLEND]|=NV_PGRAPH_BLEND_EN;Check(!start(pg,6,false));pg->regs[NV_PGRAPH_BLEND]=0x542;
    pg->regs[NV_PGRAPH_CONTROL_0]|=NV_PGRAPH_CONTROL_0_ALPHATESTENABLE;Check(!start(pg,6,false));pg->regs[NV_PGRAPH_CONTROL_0]=0x3f034405;
    const float a=0.29f,co=cosf(a),si=sinf(a);
    auto box=[&](float x,float y,float z,float sx,float sy,float sz,unsigned rgb) {
        const int indices[6][6]={{0,1,2,1,2,3},{4,5,6,5,6,7},{0,4,1,4,1,5},{2,6,3,6,3,7},{0,2,4,2,4,6},{1,3,5,3,5,7}};
        const float shades[]={.68f,.86f,.59f,1,.92f,.74f};
        constant(96,1,0,0,x);constant(97,0,co,-si,y*co-z*si);constant(98,0,si,co,z*co+y*si);
        for(int j=0;j<6;j++) {
            float v[18];int at=0;
            for(int k:indices[j]) {
                v[at++]=(k&1?.5f:-.5f)*sx;v[at++]=(k&2?.5f:-.5f)*sy;v[at++]=(k&4?.5f:-.5f)*sz;
            }
            float s=shades[j]/255.f;
            glUniform4f(glGetUniformLocation(p,"coat"),s*((rgb>>16)&255),s*((rgb>>8)&255),s*(rgb&255),1);
            glBufferData(GL_ARRAY_BUFFER,sizeof v,v,GL_STREAM_DRAW);
            Check(start(pg,6,false));glDrawArrays(GL_TRIANGLES,0,6);finish();
        }
    };
    box(0,-39,-120,300,2,230,0xc9ab82);
    box(0,1,-170,300,80,3,0x6c7175);box(0,-33,-167,300,10,4,0x554244);
    for(int i=-3;i<=3;i++)box(i*40,1,-166,4,80,6,0x46363b);
    for(int side : {-1,1}){
        float x=side*51.f;
        box(x,-22,-123,27,32,30,0x744332);box(x,-4,-123,31,4,34,0x995734);
        for(int k=0;k<3;k++) {box(x,-12-k*10,-107,22,8,2,0xb16b40);box(x,-12-k*10,-105,5,2,2,0xcaa453);}
    }
    box(0,-12,-90,66,4,25,0x9c5735);
    for(int i : {-1,1})for(int j : {-1,1})box(i*27,-26,-90+j*9,5,24,5,0x6f392c);
    box(-12,-8,-90,17,4,13,0x83303d);box(-11,-5,-90,14,2,11,0x446050);
    box(16,-8,-90,8,4,8,0x9c7137);box(16,-1,-90,3,12,3,0xffe6af);
    box(9,-32,-60,13,12,10,0x667954);
    glBindFramebuffer(GL_FRAMEBUFFER,0);glUseProgram(0);
    Check(glGetError()==GL_NO_ERROR);
    g_render_scale=2;
    pg->gl_zeta_buffer=tex[1]; pg->gl_framebuffer=fbo;
    pg->surface_color.bound_valid=pg->surface_zeta.bound_valid=true;
    pg->surface_zeta.bound_w=640; pg->surface_zeta.bound_h=480;
    pg->surface_color.bound_fmt=GL_RGBA8; pg->surface_zeta.bound_fmt=GL_DEPTH24_STENCIL8;
    // Exercise the same shared pass, framebuffer and shader restoration as a room.
    snapshot(tex[0],w,h,"fixture-before.bmp");
    glBindFramebuffer(GL_FRAMEBUFFER,fbo); glUseProgram(p);
    AoApply(pg,"synthetic room",true);
    GLint bound=0;glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&bound);Check(GLuint(bound)==fbo);
    glGetIntegerv(GL_CURRENT_PROGRAM,&bound);Check(GLuint(bound)==p);
    Check(g_ao.applied && g_ao.rtCount==432);
    glBindFramebuffer(GL_FRAMEBUFFER,0);glUseProgram(0);
    snapshot(tex[0],w,h,"fixture-after.bmp");
    Check(glGetError()==GL_NO_ERROR);
    printf("PASS: D4 cached vertex program, viewport and model transforms, blend/cutout rejection, %u draws %u triangles\n",g_ao.rtDraws,g_ao.rtCount);
    AoBeforeClear(pg,GL_DEPTH_BUFFER_BIT); Check(!g_ao.rtCount && !g_ao.rtDraws);
    pg->shader_binding=nullptr;
}

