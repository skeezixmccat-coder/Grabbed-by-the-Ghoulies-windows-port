static void TestResolutionScale() {
    g_render_scale=2;
    GLuint tex,copy,fbo; glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
    const uint8_t pixels[]={255,0,0,255, 0,255,0,255, 0,0,255,255, 11,22,33,44, 55,66,77,88, 99,110,121,132};
    Nv2aSurfaceImage(GL_RGBA8,3,2,GL_RGBA,GL_UNSIGNED_BYTE,4,pixels);
    GLint w=0,h=0; glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&w); glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&h);
    Check(w==6 && h==4);
    glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    Check(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glEnable(GL_SCISSOR_TEST); glScissor(1,2,3,4);
    glPixelStorei(GL_PACK_ALIGNMENT,1); glPixelStorei(GL_PACK_ROW_LENGTH,0);
    uint8_t got[24]={}; Nv2aReadSurface(tex,3,2,GL_RGBA,GL_UNSIGNED_BYTE,4,got);
    Check(!memcmp(got,pixels,24));
    GLint read=0,draw=0,rect[4]={}; glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
    glGetIntegerv(GL_SCISSOR_BOX,rect); Check(read==fbo && draw==fbo && glIsEnabled(GL_SCISSOR_TEST) && rect[0]==1 && rect[2]==3);
    glGenTextures(1,&copy); glBindTexture(GL_TEXTURE_2D,copy);
    // Direct textures keep render scale: the copy is 6x4 at scale 2.
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,6,4,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    for (unsigned mode=0;mode<3;++mode) {
        g_scissor_viewport_valid=(mode==1);
        if (mode==2) glDisable(GL_SCISSOR_TEST); else glEnable(GL_SCISSOR_TEST);
    Nv2aOwnedCopyFlipped(tex,copy,3,2);
    { uint8_t big[6*4*4]={}; glGetTextureSubImage(copy,0,0,0,0,6,4,1,GL_RGBA,GL_UNSIGNED_BYTE,sizeof big,big);
      for (int y=0;y<2;++y) for (int x=0;x<3;++x) for (int sy=0;sy<2;++sy) for (int sx=0;sx<2;++sx)
          Check(!memcmp(big+((y*2+sy)*6+x*2+sx)*4, pixels+((1-y)*3+x)*4, 4)); }
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        glGetIntegerv(GL_SCISSOR_BOX,rect);
        Check(read==fbo && draw==fbo && !!glIsEnabled(GL_SCISSOR_TEST)==(mode!=2) && rect[0]==1 && rect[2]==3);
    }
    g_scissor_viewport_valid=false;
    glDisable(GL_SCISSOR_TEST); glBindFramebuffer(GL_FRAMEBUFFER,0);
    glDeleteTextures(1,&copy); glDeleteTextures(1,&tex); glDeleteFramebuffers(1,&fbo);
    // Packed depth/stencil resolves must preserve both components.
    for (bool stencil : {false,true}) {
        glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
        uint32_t z24[4]={0x12345612,0x789abc34,0xabcdef56,0xfedcba78};
        uint16_t z16[4]={0x1234,0x5678,0x9abc,0xdef0};
        GLenum format=stencil?GL_DEPTH_STENCIL:GL_DEPTH_COMPONENT, type=stencil?GL_UNSIGNED_INT_24_8:GL_UNSIGNED_SHORT;
        const uint8_t* data=stencil?reinterpret_cast<uint8_t*>(z24):reinterpret_cast<uint8_t*>(z16);
        unsigned bpp=stencil?4:2;
        Nv2aSurfaceImage(stencil?GL_DEPTH24_STENCIL8:GL_DEPTH_COMPONENT16,2,2,format,type,bpp,data);
        uint8_t result[16]={}; Nv2aReadSurface(tex,2,2,format,type,bpp,result);
        Check(!memcmp(result,data,4*bpp)); glDeleteTextures(1,&tex);
    }
    // High-resolution scan-out keeps distinct samples inside one Xbox pixel.
    std::vector<uint8_t> blank(640*480*4,0);
    glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
    Nv2aSurfaceImage(GL_RGBA8,640,480,GL_RGBA,GL_UNSIGNED_BYTE,4,blank.data());
    glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
    glEnable(GL_SCISSOR_TEST); glScissor(1,0,1,1); glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE); glClearColor(1,0,0,1); glClear(GL_COLOR_BUFFER_BIT);
    Nv2aRememberScanout(tex,0,640,480,2560,g_test_memory_generation);
    std::vector<uint32_t> scan(1280*960);
    Check(Nv2aGlReadScaledScanout(0,2560,scan.data()));
    Check(scan[0]==0 && (scan[1]&0xffffff)==0xff0000);
    ++g_test_memory_generation; Check(!Nv2aGlReadScaledScanout(0,2560,scan.data()));
    Nv2aForgetScanout(tex); glDisable(GL_SCISSOR_TEST); glBindFramebuffer(GL_FRAMEBUFFER,0);
    glDeleteTextures(1,&tex); glDeleteFramebuffers(1,&fbo);
    Check(glGetError()==GL_NO_ERROR);
    g_render_scale=1;
    SetEnvironmentVariableA("GH_RENDER_SCALE","3"); Nv2aResolutionInit(); Check(g_render_scale==3); g_render_scale=1;
    SetEnvironmentVariableA("GH_RENDER_SCALE","6"); Nv2aResolutionInit(); Check(g_render_scale==6); g_render_scale=1;
    SetEnvironmentVariableA("GH_RENDER_SCALE","12"); Nv2aResolutionInit(); Check(g_render_scale==12); g_render_scale=1;
    for(const char* bad:{"0","7","9","13","1x"}){bool stopped=false;SetEnvironmentVariableA("GH_RENDER_SCALE",bad);try{Nv2aResolutionInit();}catch(const ExpectedStop&){stopped=true;}Check(stopped&&g_render_scale==1);}
    SetEnvironmentVariableA("GH_RENDER_SCALE","7");
    bool rejected=false; try { Nv2aResolutionInit(); } catch(const ExpectedStop&) { rejected=true; } Check(rejected);
    SetEnvironmentVariableA("GH_RENDER_SCALE",nullptr); Nv2aResolutionInit(); Check(g_render_scale==1);
    puts("PASS: 2x actual GL storage, guest colour/Z16/Z24S8 resolves, flipped render-to-texture, restored FBO/scissor, full-resolution scan-out, CPU-write invalidation and invalid-scale refusal");
}

// Exact 1x scan-out read must preserve the pending record, inaccessible
// guest pages, visibility sequence and generation. Its bytes must equal the old download.
static void TestOwnedScanout() {
    auto* d=&g_nv2a_gl_state; auto* old_ram=d->vram_ptr; auto old_size=d->vram_size;
    constexpr uint32_t bytes=640*480*4;
    auto* ram=static_cast<uint8_t*>(VirtualAlloc(nullptr,bytes,MEM_RESERVE|MEM_COMMIT|MEM_WRITE_WATCH,PAGE_READWRITE));
    Check(ram!=nullptr); d->vram_ptr=ram; d->vram_size=bytes;
    InitializeCriticalSection(&g_owned_lock); g_owned_gpu_tid=GetCurrentThreadId();
    GLuint tex,pbo; glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
    std::vector<uint32_t> source(640*480), scan(source.size());
    for (unsigned y=0;y<480;++y) for (unsigned x=0;x<640;++x)
        source[y*640+x]=0xff000000u|((x&255)<<16)|((y&255)<<8)|((x+y)&255);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,640,480,0,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,source.data());
    auto generation=Nv2aOwnedRegister(0,bytes,640,480,2560,4,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,false,tex);
    Check(g_owned.size()==1); auto* owner=g_owned[0]; auto seq=owner->seq;
    auto completed=g_owned_stats[2];
    glGenBuffers(1,&pbo); glBindBuffer(GL_PIXEL_PACK_BUFFER,pbo); glBufferData(GL_PIXEL_PACK_BUFFER,16,nullptr,GL_STREAM_READ);
    glPixelStorei(GL_PACK_ALIGNMENT,8); glPixelStorei(GL_PACK_ROW_LENGTH,17);
    Check(!Nv2aGlReadScanout(4,2560,scan.data()) && !Nv2aGlReadScanout(0,2564,scan.data()));
    Check(Nv2aGlReadScanout(0,2560,scan.data()) && scan==source);
    Check(g_owned.size()==1 && g_owned[0]==owner && owner->seq==seq && owner->gen==generation && g_owned_stats[2]==completed);
    MEMORY_BASIC_INFORMATION info{}; Check(VirtualQuery(ram,&info,sizeof info) && info.Protect==PAGE_NOACCESS);
    GLint align,row,binding; glGetIntegerv(GL_PACK_ALIGNMENT,&align); glGetIntegerv(GL_PACK_ROW_LENGTH,&row);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&binding); Check(align==8 && row==17 && binding==pbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0); glPixelStorei(GL_PACK_ALIGNMENT,1); glPixelStorei(GL_PACK_ROW_LENGTH,0);
    Nv2aOwnedFlush(0,bytes); Check(g_owned.empty());
    for (unsigned y=0;y<480;++y) Check(!memcmp(ram+y*2560,scan.data()+(479-y)*640,2560));
    Check(!Nv2aGlReadScanout(0,2560,scan.data()));
    reinterpret_cast<PFNGLDELETEBUFFERSPROC>(Load("glDeleteBuffers"))(1,&pbo); glDeleteTextures(1,&tex); DeleteCriticalSection(&g_owned_lock);
    d->vram_ptr=old_ram; d->vram_size=old_size; VirtualFree(ram,0,MEM_RELEASE);
    Check(glGetError()==GL_NO_ERROR);
    puts("PASS: actual 1x GL scan-out matches guest download byte-for-byte without completing ownership, changing protections/fence/generation or leaking pack/PBO state; nonmatches fall back");
}

// Complete a tiny owned surface while the requested flush also spans a
// CPU-written, unowned page. ResetWriteWatch must not erase that CPU write
// without publishing its generation first.
static void TestOwnedFlushWriteWatch() {
    auto* d=&g_nv2a_gl_state;
    auto* old_ram=d->vram_ptr; auto old_size=d->vram_size;
    auto* ram=static_cast<uint8_t*>(VirtualAlloc(nullptr,8192,MEM_RESERVE|MEM_COMMIT|MEM_WRITE_WATCH,PAGE_READWRITE));
    Check(ram!=nullptr); d->vram_ptr=ram; d->vram_size=8192;
    InitializeCriticalSection(&g_owned_lock); g_owned_gpu_tid=GetCurrentThreadId();
    GLuint texture; glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture);
    uint8_t rgba[]={11,22,33,255}; glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
    g_test_write_watch=ram;
    g_owned_register_surface_gen=g_test_memory_generation;
    auto generation=Nv2aOwnedRegister(4096,4,1,1,4,4,GL_RGBA,GL_UNSIGNED_BYTE,false,texture);
    ram[32]=93; // not owned, and not inside the pending surface
    Nv2aOwnedFlush(0,8192);
    if (g_test_memory_generation<=generation) throw std::runtime_error("owned flush erased a CPU write outside its downloaded surfaces");
    Check(ram[32]==93 && !memcmp(ram+4096,rgba,4) && g_owned.empty());
    g_test_write_watch=nullptr; glDeleteTextures(1,&texture); DeleteCriticalSection(&g_owned_lock);
    d->vram_ptr=old_ram; d->vram_size=old_size; VirtualFree(ram,0,MEM_RELEASE);
    puts("PASS: actual MEM_WRITE_WATCH CPU write survives a broader owned-surface flush and exact downloaded pixels are retained");
}

static void TestGpuDepthExpansion() {
    const unsigned old_scale=g_render_scale;
    GLint old_tex=0,old_read=0,old_draw=0,old_unpack=0,old_align=0,old_skip_y=0,old_skip_x=0,old_swap=0,old_pbo=0;
    GLint old_pack=0,old_pack_align=0,old_pack_skip_y=0,old_pack_skip_x=0,old_pack_swap=0,old_pack_pbo=0,old_scissor[4]={};
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&old_tex);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&old_read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&old_draw);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH,&old_unpack);glGetIntegerv(GL_UNPACK_ALIGNMENT,&old_align);glGetIntegerv(GL_UNPACK_SKIP_ROWS,&old_skip_y);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS,&old_skip_x);glGetIntegerv(GL_UNPACK_SWAP_BYTES,&old_swap);glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&old_pbo);
    glGetIntegerv(GL_PACK_ROW_LENGTH,&old_pack);glGetIntegerv(GL_PACK_ALIGNMENT,&old_pack_align);glGetIntegerv(GL_PACK_SKIP_ROWS,&old_pack_skip_y);
    glGetIntegerv(GL_PACK_SKIP_PIXELS,&old_pack_skip_x);glGetIntegerv(GL_PACK_SWAP_BYTES,&old_pack_swap);glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&old_pack_pbo);
    glGetIntegerv(GL_SCISSOR_BOX,old_scissor);bool old_scissor_on=glIsEnabled(GL_SCISSOR_TEST)!=0;
    GLuint fb[2]={},pbo=0;glGenFramebuffers(2,fb);glBindFramebuffer(GL_READ_FRAMEBUFFER,fb[0]);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fb[1]);
    glEnable(GL_SCISSOR_TEST);glScissor(2,3,5,6);
    glGenBuffers(1,&pbo);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,pbo);glBufferData(GL_PIXEL_UNPACK_BUFFER,4096,nullptr,GL_STREAM_DRAW);
    glPixelStorei(GL_UNPACK_ROW_LENGTH,37);glPixelStorei(GL_UNPACK_ALIGNMENT,8);glPixelStorei(GL_UNPACK_SKIP_ROWS,2);glPixelStorei(GL_UNPACK_SKIP_PIXELS,1);glPixelStorei(GL_UNPACK_SWAP_BYTES,GL_TRUE);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);glPixelStorei(GL_PACK_SWAP_BYTES,GL_FALSE);
    const unsigned shapes[][2]={{3,2},{32,48},{32,48},{31,23}};
    unsigned checks=0;
    for(unsigned scale : {2u,3u,4u,6u,8u,12u}) for(const auto& shape:shapes) {
        const unsigned w=shape[0],h=shape[1];g_render_scale=scale;
        std::vector<uint32_t> source(w*h),result(w*h*scale*scale);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
            source[y*w+x]=(((x*0x17431u+y*0x9125u+scale*19u)&0xffffffu)<<8)|((x*37u+y*13u)&255u);
        source.front()=0;source.back()=0xffffffffu;
        GLuint target=0;glGenTextures(1,&target);Nv2aForeignBindTexture(GL_TEXTURE_2D,target);
        auto before=g_gpu_depth_uploads;Check(Nv2aGpuDepthSurfaceImage(w,h,reinterpret_cast<const uint8_t*>(source.data())));
        Check(g_gpu_depth_uploads==before+1);
        GLint bound=0,read=0,draw=0,row=0,align=0,skip_y=0,skip_x=0,swap=0,buffer=0,rect[4]={};
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&bound);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH,&row);glGetIntegerv(GL_UNPACK_ALIGNMENT,&align);glGetIntegerv(GL_UNPACK_SKIP_ROWS,&skip_y);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS,&skip_x);glGetIntegerv(GL_UNPACK_SWAP_BYTES,&swap);glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&buffer);
        glGetIntegerv(GL_SCISSOR_BOX,rect);
        Check(bound==(GLint)target && read==(GLint)fb[0] && draw==(GLint)fb[1] && glIsEnabled(GL_SCISSOR_TEST));
        Check(row==37 && align==8 && skip_y==2 && skip_x==1 && swap==GL_TRUE && buffer==(GLint)pbo);
        Check(rect[0]==2 && rect[1]==3 && rect[2]==5 && rect[3]==6);
        glGetTextureSubImage(target,0,0,0,0,w*scale,h*scale,1,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,GLsizei(result.size()*4),result.data());
        for(unsigned y=0;y<h*scale;++y)for(unsigned x=0;x<w*scale;++x) {
            Check(result[y*w*scale+x]==source[(y/scale)*w+x/scale]);++checks;
        }
        Nv2aForeignDeleteTextures(1,&target);Check(glGetError()==GL_NO_ERROR);
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,(GLuint)old_pbo);glPixelStorei(GL_UNPACK_ROW_LENGTH,old_unpack);glPixelStorei(GL_UNPACK_ALIGNMENT,old_align);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,old_skip_y);glPixelStorei(GL_UNPACK_SKIP_PIXELS,old_skip_x);glPixelStorei(GL_UNPACK_SWAP_BYTES,old_swap);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,(GLuint)old_pack_pbo);glPixelStorei(GL_PACK_ROW_LENGTH,old_pack);glPixelStorei(GL_PACK_ALIGNMENT,old_pack_align);
    glPixelStorei(GL_PACK_SKIP_ROWS,old_pack_skip_y);glPixelStorei(GL_PACK_SKIP_PIXELS,old_pack_skip_x);glPixelStorei(GL_PACK_SWAP_BYTES,old_pack_swap);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)old_read);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)old_draw);glDeleteFramebuffers(2,fb);
    if(old_scissor_on)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);glScissor(old_scissor[0],old_scissor[1],old_scissor[2],old_scissor[3]);
    Nv2aForeignBindTexture(GL_TEXTURE_2D,(GLuint)old_tex);reinterpret_cast<PFNGLDELETEBUFFERSPROC>(Load("glDeleteBuffers"))(1,&pbo);
    g_render_scale=old_scale;Check(glGetError()==GL_NO_ERROR);
    printf("PASS: %u scaled Z24S8 pixels match native words at 2x/3x/4x/6x/8x/12x; scratch reuse and FBO/scissor/unpack/PBO state restored\n",checks);
}

static void TestGpuDepthUploadMicrobenchmark() {
    if(!getenv("GH_RC3_DEPTH_UPLOAD_BENCH"))return;
    const unsigned old_scale=g_render_scale;g_render_scale=4;
    GLint old_tex=0,old_pbo=0,old_row=0,old_align=0,old_skip_y=0,old_skip_x=0,old_swap=0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&old_tex);glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&old_pbo);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH,&old_row);glGetIntegerv(GL_UNPACK_ALIGNMENT,&old_align);glGetIntegerv(GL_UNPACK_SKIP_ROWS,&old_skip_y);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS,&old_skip_x);glGetIntegerv(GL_UNPACK_SWAP_BYTES,&old_swap);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);glPixelStorei(GL_UNPACK_SWAP_BYTES,GL_FALSE);
    constexpr unsigned w=640,h=480,warm=4,samples=32;
    std::vector<uint32_t> source(w*h);for(unsigned i=0;i<w*h;++i)source[i]=((i*2654435761u)&0xffffff00u)|(i&255u);
    LARGE_INTEGER freq{};Check(QueryPerformanceFrequency(&freq) && freq.QuadPart>0);
    std::vector<double> submit,drain,total;auto successes=g_gpu_depth_uploads,failures=g_gpu_depth_upload_fallbacks;
    for(unsigned i=0;i<warm+samples;++i) {
        GLuint target=0;glGenTextures(1,&target);Nv2aForeignBindTexture(GL_TEXTURE_2D,target);glFinish();
        LARGE_INTEGER a{},b{},c{};QueryPerformanceCounter(&a);
        const auto* bytes=reinterpret_cast<const uint8_t*>(source.data());
        if (Nv2aCompactDepthEnabled()) Check(Nv2aGpuDepthSurfaceImage(w,h,bytes));
        else Nv2aSurfaceImage(GL_DEPTH24_STENCIL8,w,h,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,4,bytes);
        QueryPerformanceCounter(&b);glFinish();QueryPerformanceCounter(&c);
        Check(glGetError()==GL_NO_ERROR);Nv2aForeignDeleteTextures(1,&target);
        if(i>=warm){double k=1000.0/double(freq.QuadPart);submit.push_back((b.QuadPart-a.QuadPart)*k);drain.push_back((c.QuadPart-b.QuadPart)*k);total.push_back((c.QuadPart-a.QuadPart)*k);}
    }
    auto pct=[](std::vector<double> v,double q){std::sort(v.begin(),v.end());return v[static_cast<size_t>((v.size()-1)*q)];};
    printf("BENCH: 640x480 Z24S8 at 4x, n=%u warm=%u; submit median %.3f ms p95 %.3f, drain median %.3f ms p95 %.3f, total median %.3f ms p95 %.3f; GPU expansions %llu fallbacks %llu; glFinish included\n",
           samples,warm,pct(submit,.5),pct(submit,.95),pct(drain,.5),pct(drain,.95),pct(total,.5),pct(total,.95),g_gpu_depth_uploads-successes,g_gpu_depth_upload_fallbacks-failures);
    Nv2aForeignBindTexture(GL_TEXTURE_2D,(GLuint)old_tex);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,(GLuint)old_pbo);glPixelStorei(GL_UNPACK_ROW_LENGTH,old_row);glPixelStorei(GL_UNPACK_ALIGNMENT,old_align);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,old_skip_y);glPixelStorei(GL_UNPACK_SKIP_PIXELS,old_skip_x);glPixelStorei(GL_UNPACK_SWAP_BYTES,old_swap);g_render_scale=old_scale;
}

static void TestGpuDepthExpansionFallback() {
    const unsigned old_scale=g_render_scale;g_render_scale=2;
    GLint old_tex=0,old_read=0,old_draw=0,old_pbo=0,old_row=0,old_align=0,old_skip_y=0,old_skip_x=0,old_swap=0,old_scissor[4]={};
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&old_tex);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&old_read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&old_draw);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&old_pbo);glGetIntegerv(GL_UNPACK_ROW_LENGTH,&old_row);glGetIntegerv(GL_UNPACK_ALIGNMENT,&old_align);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS,&old_skip_y);glGetIntegerv(GL_UNPACK_SKIP_PIXELS,&old_skip_x);glGetIntegerv(GL_UNPACK_SWAP_BYTES,&old_swap);glGetIntegerv(GL_SCISSOR_BOX,old_scissor);
    bool old_scissor_on=glIsEnabled(GL_SCISSOR_TEST)!=0;
    GLuint fb[2]={},target=0;glGenFramebuffers(2,fb);glBindFramebuffer(GL_READ_FRAMEBUFFER,fb[0]);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fb[1]);
    glEnable(GL_SCISSOR_TEST);glScissor(1,2,3,4);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);glPixelStorei(GL_UNPACK_SWAP_BYTES,GL_FALSE);
    const uint32_t source[6]={0x00000000,0x12345678,0x789abc34,0xabcdef56,0x2468acfe,0xffffffff};
    glGenTextures(1,&target);Nv2aForeignBindTexture(GL_TEXTURE_2D,target);auto failures=g_gpu_depth_upload_fallbacks;
    g_force_gpu_depth_upload_failure=true;
    Check(!Nv2aGpuDepthSurfaceImage(3,2,reinterpret_cast<const uint8_t*>(source)));
    g_force_gpu_depth_upload_failure=false;Check(g_gpu_depth_upload_fallbacks==failures+1);
    GLint bound=0,read=0,draw=0,rect[4]={};glGetIntegerv(GL_TEXTURE_BINDING_2D,&bound);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);glGetIntegerv(GL_SCISSOR_BOX,rect);
    Check(bound==(GLint)target && read==(GLint)fb[0] && draw==(GLint)fb[1] && glIsEnabled(GL_SCISSOR_TEST) && rect[0]==1 && rect[1]==2 && rect[2]==3 && rect[3]==4);
    Nv2aSurfaceImage(GL_DEPTH24_STENCIL8,3,2,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,4,reinterpret_cast<const uint8_t*>(source));
    GLint old_pack=0,old_pack_align=0,old_pack_pbo=0,old_pack_y=0,old_pack_x=0,old_pack_swap=0;
    glGetIntegerv(GL_PACK_ROW_LENGTH,&old_pack);glGetIntegerv(GL_PACK_ALIGNMENT,&old_pack_align);glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&old_pack_pbo);
    glGetIntegerv(GL_PACK_SKIP_ROWS,&old_pack_y);glGetIntegerv(GL_PACK_SKIP_PIXELS,&old_pack_x);glGetIntegerv(GL_PACK_SWAP_BYTES,&old_pack_swap);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_SKIP_ROWS,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);glPixelStorei(GL_PACK_SWAP_BYTES,GL_FALSE);
    uint32_t result[24]={};glGetTextureSubImage(target,0,0,0,0,6,4,1,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,sizeof result,result);
    for(unsigned y=0;y<4;++y)for(unsigned x=0;x<6;++x)Check(result[y*6+x]==source[(y/2)*3+x/2]);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,(GLuint)old_pack_pbo);glPixelStorei(GL_PACK_ROW_LENGTH,old_pack);glPixelStorei(GL_PACK_ALIGNMENT,old_pack_align);glPixelStorei(GL_PACK_SKIP_ROWS,old_pack_y);glPixelStorei(GL_PACK_SKIP_PIXELS,old_pack_x);glPixelStorei(GL_PACK_SWAP_BYTES,old_pack_swap);
    Nv2aForeignDeleteTextures(1,&target);glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)old_read);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)old_draw);glDeleteFramebuffers(2,fb);
    if(old_scissor_on)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);glScissor(old_scissor[0],old_scissor[1],old_scissor[2],old_scissor[3]);
    Nv2aForeignBindTexture(GL_TEXTURE_2D,(GLuint)old_tex);glBindBuffer(GL_PIXEL_UNPACK_BUFFER,(GLuint)old_pbo);glPixelStorei(GL_UNPACK_ROW_LENGTH,old_row);glPixelStorei(GL_UNPACK_ALIGNMENT,old_align);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,old_skip_y);glPixelStorei(GL_UNPACK_SKIP_PIXELS,old_skip_x);glPixelStorei(GL_UNPACK_SWAP_BYTES,old_swap);
    g_render_scale=old_scale;Check(glGetError()==GL_NO_ERROR);
    puts("PASS: forced unsupported compact depth upload restores state and uses exact CPU fallback");
}

static void TestPartialClearTallerDepthTarget() {
    auto* d=&g_nv2a_gl_state;auto* pg=&d->pgraph;
    auto* old_ram=d->vram_ptr;auto old_size=d->vram_size;auto old_pramin=d->pramin;
    auto old_zeta=pg->surface_zeta,old_color=pg->surface_color;
    auto old_shape=pg->surface_shape,old_last_shape=pg->last_surface_shape;
    auto old_dma=pg->dma_zeta,old_type=pg->surface_type,old_zeta_gl=pg->gl_zeta_buffer,old_clear=pg->clear_surface;
    auto old_control=pg->regs[NV_PGRAPH_CONTROL_0],old_raster=pg->regs[NV_PGRAPH_SETUPRASTER];
    auto old_rectx=pg->regs[NV_PGRAPH_CLEARRECTX],old_recty=pg->regs[NV_PGRAPH_CLEARRECTY],old_clear_value=pg->regs[NV_PGRAPH_ZSTENCILCLEARVALUE];
    auto old_swath=pg->swath_width_written;auto old_sync=g_owned_sync;auto old_scale=g_render_scale;
    uint32_t old_compression[8];for(unsigned i=0;i<8;++i){old_compression[i]=pg->rdi_memory[36+i];pg->rdi_memory[36+i]=0;}
    constexpr unsigned w=32,h=48,owner_h=32,pitch=w*4,base=4096,ram_bytes=12288,target_bytes=pitch*h,owner_bytes=pitch*owner_h;
    auto* ram=static_cast<uint8_t*>(VirtualAlloc(nullptr,ram_bytes,MEM_RESERVE|MEM_COMMIT|MEM_WRITE_WATCH,PAGE_READWRITE));
    Check(ram!=nullptr && g_owned.empty());d->vram_ptr=ram;d->vram_size=ram_bytes;
    uint32_t dma[3]={NV_DMA_IN_MEMORY_CLASS,ram_bytes-1,0};d->pramin.ramin_ptr=reinterpret_cast<uint8_t*>(dma);d->pramin.ramin_size=sizeof dma;
    InitializeCriticalSection(&g_owned_lock);g_owned_gpu_tid=GetCurrentThreadId();g_owned_sync=false;g_test_write_watch=ram;
    const bool gpu_enabled=Nv2aCompactDepthEnabled();
    for(unsigned scale:{1u,2u,4u}) {
        g_render_scale=scale;memset(ram,0xa5,ram_bytes);
        std::vector<uint32_t> guest(w*h),owner_data(w*owner_h);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) {
            guest[y*w+x]=(((0x32000u+y*0x318u+x*7u)&0xffffffu)<<8)|((x+y*3u)&255u);
            memcpy(ram+base+y*pitch+x*4,&guest[y*w+x],4);
        }
        for(unsigned y=0;y<owner_h;++y)for(unsigned x=0;x<w;++x)
            owner_data[y*w+x]=(((0x47000u+y*0x419u+x*11u)&0xffffffu)<<8)|((x*5u+y*7u)&255u);
        Check(ResetWriteWatch(ram,ram_bytes)==0);
        GLuint owner=0,fbo=0;glGenTextures(1,&owner);Nv2aForeignBindTexture(GL_TEXTURE_2D,owner);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        Nv2aSurfaceImage(GL_DEPTH24_STENCIL8,w,owner_h,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,4,reinterpret_cast<const uint8_t*>(owner_data.data()));
        g_owned_register_surface_gen=g_test_memory_generation;
        Nv2aOwnedRegister(base,owner_bytes,w,owner_h,pitch,4,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,false,owner);
        pg->surface_zeta={};pg->surface_zeta.pitch=pitch;pg->surface_zeta.offset=base;pg->surface_zeta.buffer_dirty=true;pg->surface_color={};
        pg->surface_shape={};pg->surface_shape.clip_width=w;pg->surface_shape.clip_height=h;
        pg->surface_shape.zeta_format=NV097_SET_SURFACE_FORMAT_ZETA_Z24S8;
        pg->surface_shape.anti_aliasing=NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_1;
        pg->last_surface_shape=pg->surface_shape;pg->surface_type=NV097_SET_SURFACE_FORMAT_TYPE_PITCH;
        pg->dma_zeta=0;pg->gl_zeta_buffer=0;pg->swath_width_written=true;
        pg->regs[NV_PGRAPH_SETUPRASTER]=0;pg->regs[NV_PGRAPH_CONTROL_0]=NV_PGRAPH_CONTROL_0_ZWRITEENABLE|NV_PGRAPH_CONTROL_0_STENCIL_WRITE_ENABLE;
        pg->regs[NV_PGRAPH_CLEARRECTX]=(w-1)<<16;pg->regs[NV_PGRAPH_CLEARRECTY]=(h/2-1)<<16;
        pg->regs[NV_PGRAPH_ZSTENCILCLEARVALUE]=0x7329814bu;pg->clear_surface=NV097_CLEAR_SURFACE_Z|NV097_CLEAR_SURFACE_STENCIL;
        glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
        auto uploads=g_nv2a_surface_uploads,expanded=g_gpu_depth_uploads;
        OpenGL_draw_clear(d);
        Check(g_owned.empty() && pg->gl_zeta_buffer!=0 && pg->surface_zeta.draw_dirty);
        Check(g_nv2a_surface_uploads==uploads+1);
        Check(g_gpu_depth_uploads==expanded+((gpu_enabled && scale>1)?1:0));
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) {
            uint32_t expected=y<owner_h?owner_data[(owner_h-1-y)*w+x]:guest[y*w+x],got=0;
            memcpy(&got,ram+base+y*pitch+x*4,4);Check(got==expected);
        }
        pgraph_update_surface_part(d,false,false);Check(g_owned.size()==1);Nv2aOwnedFlush(base,target_bytes);Check(g_owned.empty());
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) {
            uint32_t expected=y<h/2?0x7329814bu:(y<owner_h?owner_data[(owner_h-1-y)*w+x]:guest[y*w+x]),got=0;
            memcpy(&got,ram+base+y*pitch+x*4,4);Check(got==expected);
        }
        for(unsigned i=0;i<base;++i)Check(ram[i]==0xa5);
        for(unsigned i=base+target_bytes;i<ram_bytes;++i)Check(ram[i]==0xa5);
        Nv2aForeignDeleteTextures(1,&pg->gl_zeta_buffer);glDeleteTextures(1,&owner);glBindFramebuffer(GL_FRAMEBUFFER,0);glDeleteFramebuffers(1,&fbo);Check(glGetError()==GL_NO_ERROR);
    }
    g_test_write_watch=nullptr;DeleteCriticalSection(&g_owned_lock);d->vram_ptr=old_ram;d->vram_size=old_size;d->pramin=old_pramin;
    pg->surface_zeta=old_zeta;pg->surface_color=old_color;pg->surface_shape=old_shape;pg->last_surface_shape=old_last_shape;
    pg->dma_zeta=old_dma;pg->surface_type=old_type;pg->gl_zeta_buffer=old_zeta_gl;pg->swath_width_written=old_swath;
    pg->regs[NV_PGRAPH_CONTROL_0]=old_control;pg->regs[NV_PGRAPH_SETUPRASTER]=old_raster;
    pg->regs[NV_PGRAPH_CLEARRECTX]=old_rectx;pg->regs[NV_PGRAPH_CLEARRECTY]=old_recty;pg->regs[NV_PGRAPH_ZSTENCILCLEARVALUE]=old_clear_value;pg->clear_surface=old_clear;
    for(unsigned i=0;i<8;++i)pg->rdi_memory[36+i]=old_compression[i];
    g_owned_sync=old_sync;g_render_scale=old_scale;VirtualFree(ram,0,MEM_RELEASE);
    puts("PASS: taller Z24S8 target partial clear preserves smaller owner and guest tail, at 1x/2x/4x");
}

// The Reaper: a copy over memory last used as a depth buffer must stay at
// render scale, drop the depth it overwrites, and convert back on the GPU.
static void TestBlitOverDepthSurface() {
    auto* d=&g_nv2a_gl_state;auto* pg=&d->pgraph;
    auto* old_ram=d->vram_ptr;auto old_size=d->vram_size;auto old_pramin=d->pramin;
    auto old_zeta=pg->surface_zeta,old_color=pg->surface_color;auto old_blit=pg->image_blit;auto old_ctx=pg->context_surfaces_2d;
    auto old_shape=pg->surface_shape,old_last=pg->last_surface_shape;auto old_enabled=pg->opengl_enabled;
    auto old_dz=pg->dma_zeta,old_dc=pg->dma_color,old_type=pg->surface_type,old_zgl=pg->gl_zeta_buffer,old_cgl=pg->gl_color_buffer;
    auto old_control=pg->regs[NV_PGRAPH_CONTROL_0],old_raster=pg->regs[NV_PGRAPH_SETUPRASTER];
    auto old_swath=pg->swath_width_written;auto old_sync=g_owned_sync;auto old_scale=g_render_scale;
    uint32_t old_compression[8];for(unsigned i=0;i<8;++i){old_compression[i]=pg->rdi_memory[36+i];pg->rdi_memory[36+i]=0;}
    constexpr unsigned n=32,pitch=n*4,len=pitch*n,src=4096,dst=8192,ram_bytes=16384,scale=4,S=n*scale;
    auto* ram=static_cast<uint8_t*>(VirtualAlloc(nullptr,ram_bytes,MEM_RESERVE|MEM_COMMIT|MEM_WRITE_WATCH,PAGE_READWRITE));
    Check(ram!=nullptr && g_owned.empty());memset(ram,0xa5,ram_bytes);Check(ResetWriteWatch(ram,ram_bytes)==0);
    d->vram_ptr=ram;d->vram_size=ram_bytes;pg->opengl_enabled=true;
    uint32_t dma[3]={NV_DMA_IN_MEMORY_CLASS,ram_bytes-1,0};d->pramin.ramin_ptr=reinterpret_cast<uint8_t*>(dma);d->pramin.ramin_size=sizeof dma;
    InitializeCriticalSection(&g_owned_lock);g_owned_gpu_tid=GetCurrentThreadId();g_owned_sync=false;g_test_write_watch=ram;g_test_page_generations=true;for(auto& g:g_test_page_gen)g=g_test_memory_generation;g_render_scale=scale;
    std::vector<uint32_t> fine(S*S),depth(S*S,0x12345678u),got(S*S);   // every host pixel differs
    for(unsigned y=0;y<S;++y)for(unsigned x=0;x<S;++x)fine[y*S+x]=0x80000000u^(y*0x10203u+x*0x3050709u);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);
    auto make=[&](GLint internal,GLenum format,GLenum type,const void* p){GLuint t=0;glGenTextures(1,&t);Nv2aForeignBindTexture(GL_TEXTURE_2D,t);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);glTexImage2D(GL_TEXTURE_2D,0,internal,S,S,0,format,type,p);return t;};
    pg->gl_color_buffer=make(GL_RGBA8,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,fine.data());
    pg->gl_zeta_buffer=make(GL_DEPTH24_STENCIL8,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,depth.data());
    pg->surface_shape={};pg->surface_shape.clip_width=n;pg->surface_shape.clip_height=n;
    pg->surface_shape.color_format=NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8;pg->surface_shape.zeta_format=NV097_SET_SURFACE_FORMAT_ZETA_Z24S8;
    pg->surface_shape.anti_aliasing=NV097_SET_SURFACE_FORMAT_ANTI_ALIASING_CENTER_1;pg->last_surface_shape=pg->surface_shape;
    pg->surface_type=NV097_SET_SURFACE_FORMAT_TYPE_PITCH;pg->swath_width_written=true;pg->dma_zeta=pg->dma_color=0;
    pg->regs[NV_PGRAPH_SETUPRASTER]=0;
    pg->regs[NV_PGRAPH_CONTROL_0]=NV_PGRAPH_CONTROL_0_ZWRITEENABLE|NV_PGRAPH_CONTROL_0_STENCIL_WRITE_ENABLE|NV_PGRAPH_CONTROL_0_ALPHA_WRITE_ENABLE|
        NV_PGRAPH_CONTROL_0_RED_WRITE_ENABLE|NV_PGRAPH_CONTROL_0_GREEN_WRITE_ENABLE|NV_PGRAPH_CONTROL_0_BLUE_WRITE_ENABLE;
    auto bound=[&](Surface& s,uint32_t at,GLint fmt){s={};s.offset=at;s.pitch=pitch;s.draw_dirty=true;s.write_enabled_cache=true;s.bound_valid=true;
        s.bound_addr=at;s.bound_w=s.bound_h=n;s.bound_fmt=fmt;s.bound_pitch=pitch;s.memory_gen=g_test_memory_generation;};
    bound(pg->surface_color,src,GL_RGBA8);bound(pg->surface_zeta,dst,GL_DEPTH24_STENCIL8);
    pg->image_blit={};pg->image_blit.width=pg->image_blit.height=n;
    pg->context_surfaces_2d.color_format=NV062_SET_COLOR_FORMAT_LE_A8R8G8B8;
    pg->context_surfaces_2d.source_pitch=pg->context_surfaces_2d.dest_pitch=pitch;
    GLuint fbo=0;glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);

    pg->surface_zeta.bound_h=n-1;Check(!Nv2aTryGpuBlit(d,src,dst,4));pg->surface_zeta.bound_h=n;   // a depth buffer it does not cover exactly
    Check(Nv2aTryGpuBlit(d,src,dst,4));
    GLuint copy=0;unsigned at_dst=0;for(auto* o:g_owned)if(o->addr==dst){++at_dst;copy=o->tex;Check(o->format==GL_BGRA);}
    Check(at_dst==1 && copy && !pg->surface_zeta.draw_dirty);
    Nv2aForeignBindTexture(GL_TEXTURE_2D,copy);glGetTexImage(GL_TEXTURE_2D,0,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,got.data());Check(got==fine);

    auto converted=g_alias_conversions[1],uploads=g_nv2a_surface_uploads;pg->surface_zeta.buffer_dirty=true;
    pgraph_update_surface_part(d,true,false);
    Check(g_alias_conversions[1]==converted+1 && g_nv2a_surface_uploads==uploads);
    Nv2aForeignBindTexture(GL_TEXTURE_2D,pg->gl_zeta_buffer);glGetTexImage(GL_TEXTURE_2D,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,got.data());Check(got==fine);

    // The room is finished and another picture is about to be bound: copy its pending texture.
    pg->surface_color.bound_addr=0;pg->surface_color.buffer_dirty=true;
    Check(Nv2aTryGpuBlit(d,src,dst,4));copy=0;at_dst=0;for(auto* o:g_owned)if(o->addr==dst){++at_dst;copy=o->tex;}Check(at_dst==1 && copy);
    Nv2aForeignBindTexture(GL_TEXTURE_2D,copy);std::fill(got.begin(),got.end(),0u);glGetTexImage(GL_TEXTURE_2D,0,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,got.data());Check(got==fine);
    Nv2aOwnedFlush(src,len);Check(!Nv2aTryGpuBlit(d,src,dst,4));   // nothing pending: guest memory is the only copy
    Nv2aOwnedFlush(dst,len);Nv2aOwnedFlush(src,len);Check(g_owned.empty());
    Check(!memcmp(ram+src,ram+dst,len));for(unsigned i=0;i<src;++i)Check(ram[i]==0xa5);for(unsigned i=dst+len;i<ram_bytes;++i)Check(ram[i]==0xa5);
    glBindFramebuffer(GL_FRAMEBUFFER,0);glDeleteFramebuffers(1,&fbo);
    Nv2aForeignDeleteTextures(1,&pg->gl_zeta_buffer);Nv2aForeignDeleteTextures(1,&pg->gl_color_buffer);Check(glGetError()==GL_NO_ERROR);
    g_test_write_watch=nullptr;g_test_page_generations=false;DeleteCriticalSection(&g_owned_lock);d->vram_ptr=old_ram;d->vram_size=old_size;d->pramin=old_pramin;
    pg->surface_zeta=old_zeta;pg->surface_color=old_color;pg->image_blit=old_blit;pg->context_surfaces_2d=old_ctx;
    pg->surface_shape=old_shape;pg->last_surface_shape=old_last;pg->opengl_enabled=old_enabled;
    pg->dma_zeta=old_dz;pg->dma_color=old_dc;pg->surface_type=old_type;pg->gl_zeta_buffer=old_zgl;pg->gl_color_buffer=old_cgl;
    pg->regs[NV_PGRAPH_CONTROL_0]=old_control;pg->regs[NV_PGRAPH_SETUPRASTER]=old_raster;pg->swath_width_written=old_swath;
    for(unsigned i=0;i<8;++i)pg->rdi_memory[36+i]=old_compression[i];
    g_owned_sync=old_sync;g_render_scale=old_scale;VirtualFree(ram,0,MEM_RELEASE);
    puts("PASS: copy over a depth buffer stays at render scale, replaces the depth and converts back without an upload");
}
