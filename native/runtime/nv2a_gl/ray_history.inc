// SPDX-License-Identifier: GPL-2.0-only
// Traced light gathered over time, attached to the room. A few rays per picture
// leave blotches; with the same rays in every picture those stay on the screen
// while the room moves behind them. So the rays change from picture to picture,
// and each spot keeps the average of what it received lately: it is looked up
// where that spot was in the previous picture, and only if the same surface was
// there. The average runs over time, not pictures, so it is the same at any rate.
static const char* const historyShader=R"GLSL(#version 430
layout(local_size_x=8,local_size_y=8) in;
layout(location=0) uniform vec4 proj;      // now: inverse x and y
layout(location=1) uniform vec4 sizePx;
layout(location=2) uniform vec4 bias;      // now xy, before zw
layout(location=3) uniform vec4 before;    // projection before xy, share of the new picture, usable
layout(location=4) uniform int divBy;
layout(location=5) uniform vec4 move[3];   // from this picture's view to the previous one's
layout(binding=4) uniform sampler2D distanceTex;
layout(binding=5) uniform sampler2D newTex;
layout(binding=6) uniform sampler2D oldTex;
layout(binding=0,rgba16f) writeonly uniform image2D result;
layout(binding=2,r32f) readonly uniform image2D oldDistance;
void main() {
    ivec2 p=ivec2(gl_GlobalInvocationID.xy), size=ivec2(sizePx.zw);
    if(any(greaterThanEqual(p,size))) return;
    vec3 now=texelFetch(newTex,p,0).rgb;
    float z=texelFetch(distanceTex,p,0).r;
    vec4 kept=vec4(0); float sum=0.;
    if(before.w>0. && z>6. && z<600.) {
        vec2 pixel=vec2(min(p*divBy+divBy/2,ivec2(sizePx.xy)-1))+0.5;
        vec4 c=vec4((2.*pixel/sizePx.xy-1.-bias.xy)*proj.xy*z,-z,1);
        vec3 q=vec3(dot(move[0],c),dot(move[1],c),dot(move[2],c));
        if(q.z<-6.) {
            vec2 uv=0.5+0.5*(q.xy/-q.z*before.xy+bias.zw);
            vec2 at=(uv*sizePx.xy-0.5-float(divBy/2))/float(divBy), f=fract(at);
            ivec2 b=ivec2(floor(at));
            for(int i=0;i<4;i++) {
                ivec2 j=ivec2(i&1,i>>1), k=b+j;
                if(any(lessThan(k,ivec2(0))) || any(greaterThanEqual(k,size))) continue;
                vec2 m=mix(1.-f,f,vec2(j));
                float w=m.x*m.y*(1.-smoothstep(0.008,0.025,abs(imageLoad(oldDistance,k).r+q.z)/-q.z));
                kept+=texelFetch(oldTex,k,0)*w; sum+=w;
            }
            // Uncovered just now, as beside someone who moves: begin with what lies around it.
            if(sum<=0.02) {
                kept=vec4(0); sum=0.;
                for(int y=-2;y<=2;y++) for(int x=-2;x<=2;x++) {
                    ivec2 k=b+3*ivec2(x,y);
                    if(any(lessThan(k,ivec2(0))) || any(greaterThanEqual(k,size))) continue;
                    float w=1.-smoothstep(0.02,0.08,abs(imageLoad(oldDistance,k).r+q.z)/-q.z);
                    kept+=texelFetch(oldTex,k,0)*w; sum+=w;
                }
                if(sum>0.5) kept.a=min(kept.a,6.*sum); else sum=0.;
            }
        }
    }
    float age=0.;
    if(sum>0.02) {
        kept/=sum; age=kept.a*min(1.,sum*4.);
        // What moved, or a light that changed: stay within what is seen nearby now.
        vec3 mean=vec3(0), square=vec3(0);
        for(int y=-2;y<=2;y++) for(int x=-2;x<=2;x++) {
            vec3 v=texelFetch(newTex,clamp(p+ivec2(x,y),ivec2(0),size-1),0).rgb; mean+=v; square+=v*v;
        }
        mean/=25.; vec3 spread=2.5*sqrt(max(square/25.-mean*mean,vec3(0)))+0.002;
        kept.rgb=clamp(kept.rgb,mean-spread,mean+spread);
    }
    float share=max(before.z,1./(age+1.));
    imageStore(result,p,vec4(mix(kept.rgb,now,share),min(age+1.,255.)));
}
)GLSL";
struct History { GLuint light[2], distance; unsigned w,h; Seen view; float proj[2],bias[2]; unsigned long long epoch; LONGLONG at; bool filled; };
static unsigned turn;         // changes the rays from picture to picture

// Expects the new light at texture unit 5 and its distance at 4. Returns the average.
static GLuint gather(History& k,GLuint fresh,GLuint& distance,unsigned w,unsigned h,unsigned x,unsigned y,unsigned div,const Camera& cam) {
    static GLuint program=0; static bool broken=false;
    if (legacyRays() || !current || broken) { k.filled=false; return fresh; }
    if (!program) {
        GLuint s=glCreateShader(GL_COMPUTE_SHADER); glShaderSource(s,1,&historyShader,nullptr); glCompileShader(s);
        program=glCreateProgram(); glAttachShader(program,s); glLinkProgram(program); glDeleteShader(s);
        GLint ok=0; glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if (!ok) { char m[1024]={}; glGetProgramInfoLog(program,sizeof m,nullptr,m); Nv2aGlLog("RT average over time unavailable: %s",m); broken=true; return fresh; }
    }
    glActiveTexture(GL_TEXTURE6);
    if (k.w!=x || k.h!=y) {
        GLuint old[]={k.light[0],k.light[1],k.distance}; glDeleteTextures(3,old);
        k={}; k.light[0]=AoTexture(GL_RGBA16F,x,y); k.light[1]=AoTexture(GL_RGBA16F,x,y); k.distance=AoTexture(GL_R32F,x,y); k.w=x; k.h=y;
    }
    LARGE_INTEGER now,rate; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&rate);
    const double dt=std::max(0.001,std::min(0.1,double(now.QuadPart-k.at)/rate.QuadPart));
    float m[3][4]; double turned=0,moved=0; const float *a=current->m,*b=k.view.m;
    for (int i=0;i<3;i++) {
        double t=b[4*i+3];
        for (int j=0;j<3;j++) { const double r=double(b[4*i])*a[4*j]+double(b[4*i+1])*a[4*j+1]+double(b[4*i+2])*a[4*j+2]; m[i][j]=float(r); t-=r*a[4*j+3]; if (i==j) turned+=r; }
        m[i][3]=float(t); moved+=t*t;
    }
    const bool usable=k.filled && g_nv2a_present_epoch-k.epoch<=3 && turned>2.8 && moved<60*60;   // not over a cut
    glUseProgram(program);
    glUniform4f(0,1.f/cam.proj[0],1.f/cam.proj[1],0,0); glUniform4f(1,float(w),float(h),float(x),float(y));
    glUniform4f(2,cam.bias[0],cam.bias[1],k.bias[0],k.bias[1]);
    glUniform4f(3,k.proj[0],k.proj[1],float(1-exp(-dt/0.8)),usable);
    glUniform1i(4,div); for (int i=0;i<3;i++) glUniform4f(5+i,m[i][0],m[i][1],m[i][2],m[i][3]);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D,distance);
    glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D,fresh);
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D,k.light[0]);
    glBindImageTexture(0,k.light[1],0,GL_FALSE,0,GL_WRITE_ONLY,GL_RGBA16F); glBindImageTexture(2,k.distance,0,GL_FALSE,0,GL_READ_ONLY,GL_R32F);
    glDispatchCompute((x+7)/8,(y+7)/8,1); glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT|GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glBindImageTexture(2,0,0,GL_FALSE,0,GL_READ_ONLY,GL_R32F);
    std::swap(k.light[0],k.light[1]);
    k.view=*current; k.proj[0]=cam.proj[0]; k.proj[1]=cam.proj[1]; k.bias[0]=cam.bias[0]; k.bias[1]=cam.bias[1]; k.epoch=g_nv2a_present_epoch; k.at=now.QuadPart; k.filled=true;
    return k.light[0];
}
// The distances of this picture become the previous ones. Call when done with them.
static void remember(History& k,GLuint& distance) { if (k.filled && k.epoch==g_nv2a_present_epoch) std::swap(k.distance,distance); }
