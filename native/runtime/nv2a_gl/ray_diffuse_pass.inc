// SPDX-License-Identifier: GPL-2.0-only
// The same capture supplies both experiments. No extra draw or CPU transfer.
static void diffusePass(GLuint colour,GLuint depth,unsigned w,unsigned h,const Camera& cam,
                        float gain,unsigned n,bool marks,bool measure) {
    if (!n || n>maxTriangles || gain<=0 || !init()) return;
    const unsigned div=(w+319)/320, x=(w+div-1)/div, y=(h+div-1)/div;
    static GLuint linear=0,exclude=0,normal=0;
    static AoTargets t;
    if (!linear) {
        linear=AoProgram(kAoDistance,"GI distance");
        exclude=AoProgram(kAoMarks,"GI stencil");
    }
    glActiveTexture(GL_TEXTURE4);
    if (x!=t.w || y!=t.h) {
        GLuint old[]={t.distance,t.shade,t.smooth,normal}; glDeleteTextures(4,old);
        t={AoTexture(GL_R32F,x,y),AoTexture(GL_RGBA16F,x,y),AoTexture(GL_RGBA16F,x,y),x,y};
        normal=AoTexture(GL_RGBA16F,x,y);
    }
    if (!meshReady) plainMesh(cam,n);
    bindMesh(n); stamp("-");
    glMemoryBarrier(GL_TRANSFORM_FEEDBACK_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    const float* p=cam.proj;
    auto params=[&](GLuint shader,bool ao,float step=0) {
        glUseProgram(shader);
        glUniform4f(0,1.f/p[0],1.f/p[1],p[2],p[3]);
        glUniform4f(1,float(w),float(h),float(x),float(y));
        glUniform4f(2,cam.bias[0],cam.bias[1],gain,step);
        glUniform1i(3,ao?div:n);
        if (!ao) { glUniform1i(4,div); glUniform1i(5,turn); if (shader==programs[4]) setView(); }
    };
    glUseProgram(programs[3]);glDispatchCompute((3033369+127)/128,1,1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    params(programs[4],false);glDispatchCompute((n+63)/64,1,1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    glUseProgram(programs[8]);glDispatchCompute((3033369+127)/128,1,1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    params(programs[9],false);glDispatchCompute((n+63)/64,1,1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    stamp("b.grid");
    if (measure) {
        // One explicit diagnostic readback per test capture, never during play.
        auto get=reinterpret_cast<PFNGLGETBUFFERSUBDATAPROC>(wglGetProcAddress("glGetBufferSubData"));
        if (get) {
            glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
            unsigned stats[3]={}; glBindBuffer(GL_SHADER_STORAGE_BUFFER,buffers[2]);
            get(GL_SHADER_STORAGE_BUFFER,0,sizeof stats,stats);
            Nv2aGlLog("RT diffuse: %u links, %u nondegenerate triangles, %u with guest material, %ux%u x 4 rays",stats[0],stats[1],stats[2],x,y);
        }
    }
    auto use=[](unsigned unit,GLuint tex){glActiveTexture(GL_TEXTURE0+unit);glBindTexture(GL_TEXTURE_2D,tex);};
    auto run=[&](GLuint out, GLenum fmt,bool full=false) {
        glBindImageTexture(0,out,0,GL_FALSE,0,full?GL_READ_WRITE:GL_WRITE_ONLY,fmt);
        glDispatchCompute(((full?w:x)+7)/8,((full?h:y)+7)/8,1);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    };
    for(int i=4;i<=6;i++) glBindSampler(i,sampler);
    use(5,colour); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    use(4,depth); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
    params(linear,true);run(t.distance,GL_R32F);
    if(marks) {
        glTexParameteri(GL_TEXTURE_2D,GL_DEPTH_STENCIL_TEXTURE_MODE,GL_STENCIL_INDEX);
        params(exclude,true);run(t.distance,GL_R32F);
        glTexParameteri(GL_TEXTURE_2D,GL_DEPTH_STENCIL_TEXTURE_MODE,GL_DEPTH_COMPONENT);
    }
    stamp("b.distance"); use(4,t.distance);
    glBindImageTexture(1,normal,0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F);
    params(programs[5],false);run(t.shade,GL_RGBA16F); stamp("b.trace");
    glBindImageTexture(1,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA16F);
    static History kept; const GLuint calm=gather(kept,t.shade,t.distance,w,h,x,y,div,cam);
    stamp("b.history"); use(4,t.distance);use(5,calm);use(6,normal);params(programs[6],false,1);run(t.smooth,GL_RGBA16F);
    use(5,t.smooth);params(programs[6],false,2);run(t.shade,GL_RGBA16F);
    if (seqOn) { const float d[2]={float(x),float(y)}; fwrite(d,4,2,seqFile); seqTexture(t.distance,x,y,1); seqTexture(t.shade,x,y,4); seqTexture(normal,x,y,4); }
    stamp("b.smooth"); use(4,depth);use(5,t.distance);use(6,t.shade);
    glBindImageTexture(1,normal,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA16F);
    params(programs[7],false);run(colour,GL_RGBA8,true); stamp("b.paint");
    glBindImageTexture(1,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA16F); remember(kept,t.distance);
    glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT|GL_TEXTURE_UPDATE_BARRIER_BIT|GL_TRANSFORM_FEEDBACK_BARRIER_BIT);
    glBindImageTexture(0,0,0,GL_FALSE,0,GL_READ_ONLY,GL_RGBA8);
    for(int i=6;i>=4;i--){use(i,0);glBindSampler(i,0);}
    for(unsigned i=0;i<5;i++) glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,0,0,0);
}

