// SPDX-License-Identifier: GPL-2.0-only
// Rebuild a sparse, three-resolution 3D index of submitted triangles each view.
// No reliance on the shadow key. Triangles live at one resolution only.
// Nodes contain the actual triangle index, never depth or opacity samples.
static const char* const giCommon=R"GLSL(#version 430
layout(location=0) uniform vec4 proj;
layout(location=1) uniform vec4 sizePx;
layout(location=2) uniform vec4 control; // viewport bias, gain, filter step
layout(location=3) uniform int count;
layout(location=4) uniform int divBy;
layout(location=5) uniform int turn;
struct Face { vec4 a; vec4 e; vec4 f; };
)GLSL" RT_ROOM_GLSL R"GLSL(
layout(std430,binding=1) buffer Mesh { Face tris[]; };
layout(std430,binding=2) buffer Grid { uint used; uint valid; uint lit; uint heads[]; };
// A compact cell range avoids one dependent list fetch per triangle.
// Fits the index allocation (bytes[3]) including per-face scratch.
layout(std430,binding=3) buffer Links {
    uint starts[3033369];
    uint indices[5242880];
    uvec2 boxes[196608];
};
const int dims[3]=int[3](144,36,9);
const int bases[3]=int[3](0,2985984,3032640);
const int cells=3033369;
const uint capacity=5242880u;
const vec3 gridMin=vec3(-576,-576,-960);
const float span=1152., reach=105.;
int addr(ivec3 p,int level) {
    int n=dims[level];
    return bases[level]+p.x+n*(p.y+n*p.z);
}
ivec3 cell(vec3 v,int n) { return clamp(ivec3(floor((v-gridMin)*(float(n)/span))),ivec3(0),ivec3(n-1)); }
// Whether the triangle's plane passes through this cell: most cells of a slanting wall's box are empty.
bool crosses(vec3 a,vec3 n,ivec3 p,int cellsAcross) {
    if(turn==0) return true;
    float width=span/float(cellsAcross); vec3 mid=gridMin+(vec3(p)+0.5)*width;
    return abs(dot(n,mid-a))<=dot(abs(n),vec3(0.5*width+0.02))+1e-4*length(n);
}
)GLSL";
static const char* const giReset=R"GLSL(
layout(local_size_x=128) in;
void main() {
    uint i=gl_GlobalInvocationID.x;
    if(i<uint(cells)) heads[i]=0u;
    if(i==0u) {used=0u; valid=0u; lit=0u;}
}
)GLSL";
static const char* const giBuild=R"GLSL(
layout(local_size_x=64) in;
vec3 paint(uint i) { return unpackUnorm4x8(floatBitsToUint(room[i].w)).rgb; }
float packRGB(vec3 c) { return uintBitsToFloat(packUnorm4x8(vec4(c,0.25))); }
void main() {
    int id=int(gl_GlobalInvocationID.x);
    if(id>=count) return;
    boxes[id]=uvec2(0);
    uint at=3u*(alive[id]&0x3fffffffu);
    vec3 a=corner(at), b=corner(at+1u), c=corner(at+2u);
    if((alive[id]>>31)!=0u && !beyondPicture(a,b,c,proj,control.xy)) return;
    vec3 lo=min(a,min(b,c)), hi=max(a,max(b,c));
    if(any(isnan(a)) || any(isnan(b)) || any(isnan(c)) ||
       any(greaterThan(max(abs(lo),abs(hi)),vec3(15000))) ||
       (turn==0 && lo.z > -30.) || hi.z < -600. || any(greaterThan(lo,gridMin+span)) ||
       any(lessThan(hi,gridMin))) return;
    vec3 e=b-a,f=c-a,n=cross(e,f);
    if(dot(n,n)<1e-8) return;
    vec3 ca=paint(at),cb=paint(at+1u),cc=paint(at+2u);
    tris[id]=Face(vec4(a,packRGB(ca)),vec4(e,packRGB(cb)),vec4(f,packRGB(cc)));
    int level=0; ivec3 p,q,d;
    for(;level<3;level++) {
        p=cell(lo-0.005,dims[level]); q=cell(hi+0.005,dims[level]); d=q-p+1;
        if(d.x*d.y*d.z<=(turn==0?48:level==0?1024:48) || level==2) break;
    }
    boxes[id]=uvec2(uint(addr(p,level)),uint(d.x | d.y<<8 | d.z<<16 | dims[level]<<24));
    atomicAdd(valid,1u);
    if(dot(ca+cb+cc,vec3(1))>0.03) atomicAdd(lit,1u);
    for(int z=p.z;z<=q.z;z++) for(int y=p.y;y<=q.y;y++) for(int x=p.x;x<=q.x;x++) {
        if(crosses(a,n,ivec3(x,y,z),dims[level])) atomicAdd(heads[addr(ivec3(x,y,z),level)],1u);
    }
}
)GLSL";
static const char* const giAllocate=R"GLSL(
layout(local_size_x=128) in;
void main() {
    uint c=gl_GlobalInvocationID.x;
    if(c>=uint(cells)) return;
    uint amount=heads[c];
    // Empty cells keep a zero end pointer and require no second read.
    if(amount!=0u) {
        uint base=atomicAdd(used,amount);
        starts[c]=base; heads[c]=base;
    }
}
)GLSL";
static const char* const giFill=R"GLSL(
layout(local_size_x=64) in;
void main() {
    uint id=gl_GlobalInvocationID.x;
    if(id>=uint(count) || used>capacity) return;
    uvec2 box=boxes[id];
    if(box.y==0u) return;
    uint n=box.y>>24;
    uvec3 d=(uvec3(box.y)>>uvec3(0,8,16))&255u;
    int level=n==144u?0:n==36u?1:2; uint from=box.x-uint(bases[level]);
    ivec3 low=ivec3(from%n,(from/n)%n,from/(n*n));
    vec3 a=tris[id].a.xyz, across=cross(tris[id].e.xyz,tris[id].f.xyz);
    for(uint z=0u;z<d.z;z++) for(uint y=0u;y<d.y;y++) for(uint x=0u;x<d.x;x++) {
        if(!crosses(a,across,low+ivec3(x,y,z),int(n))) continue;
        uint c=box.x+x+n*(y+n*z);
        indices[atomicAdd(heads[c],1u)]=id;
    }
}
)GLSL";
static const char* const giTrace=R"GLSL(
layout(local_size_x=8,local_size_y=8) in;
layout(binding=4) uniform sampler2D distanceTex;
layout(binding=5) uniform sampler2D paintedTex;
layout(binding=0,rgba16f) writeonly uniform image2D incoming;
layout(binding=1,rgba16f) writeonly uniform image2D normals;
float depthAt(ivec2 p) {return texelFetch(distanceTex,clamp(p,ivec2(0),ivec2(sizePx.zw)-1),0).r;}
vec3 viewAt(ivec2 p,float d) {
    vec2 pixel=vec2(min(p*divBy+divBy/2,ivec2(sizePx.xy)-1))+0.5;
    return vec3((2.*pixel/sizePx.xy-1.-control.xy)*proj.xy*d,-d);
}
vec3 slope(ivec2 p,ivec2 axis,vec3 c,float z) {
    float a=depthAt(p-axis), b=depthAt(p+axis);
    return abs(z-a)<abs(z-b)?c-viewAt(p-axis,a):viewAt(p+axis,b)-c;
}
vec3 rgb(float v) { return unpackUnorm4x8(floatBitsToUint(v)).rgb; }
// Nearest positive Moller-Trumbore intersection across all grid levels.
// An unsupported material still occludes a luminous surface behind it.
void testFace(Face t,vec3 o,vec3 d,inout float best,inout vec3 radiance) {
    vec3 h=cross(d,t.f.xyz),s=o-t.a.xyz;
    float det=dot(t.e.xyz,h);
    if(abs(det)<1.e-7) return;
    float u=dot(s,h)/det;
    if(u<0. || u>1.) return;
    vec3 q=cross(s,t.e.xyz);
    float v=dot(d,q)/det, hit=dot(t.f.xyz,q)/det;
    if(v<0. || u+v>1. || hit<0.18 || hit>=best) return;
    best=hit;
    radiance=(1.-u-v)*rgb(t.a.w)+u*rgb(t.e.w)+v*rgb(t.f.w);
}
vec3 ray(vec3 o,vec3 d) {
    vec3 signD=mix(vec3(-1),vec3(1),greaterThanEqual(d,vec3(0)));
    vec3 inv=signD/max(abs(d),vec3(1.e-7));
    float best=reach;
    vec3 flux=vec3(0);
    for(int l=0;l<3;l++) {
        int n=dims[l];
        float width=span/float(n);
        ivec3 p=cell(o,n);
        vec3 next=(gridMin+(vec3(p)+max(signD,vec3(0)))*width-o)*inv;
        vec3 delta=abs(inv)*width;
        // A segment crosses <= 3 + sqrt(3)*reach/12 boundaries at the finest level.
        for(int step=0;step<30;step++) {
            int c=addr(p,l);
            uint end=heads[c];
            if(end!=0u) {
                uint start=starts[c];
                if(end-start>384u) { if(turn==0) return vec3(0); end=min(end,start+1024u); }
                for(uint j=start;j<end;j++) testFace(tris[indices[j]],o,d,best,flux);
            }
            int ax=next.x<next.y?0:1; if(next.z<next[ax]) ax=2;
            if(next[ax]>=best) break;
            p[ax]+=int(signD[ax]); next[ax]+=delta[ax];
            if(p[ax]<0 || p[ax]>=n) break;
        }
    }
    if(best>=reach) return vec3(0);
    // Refine only the colour of an already intersected surface. Reject
    // mismatched, hidden or offscreen samples and keep the mesh material.
    vec3 point=o+d*best;
    if(turn==0 && point.z < -32.) {   // only as before: what hides the spot would change the light
        vec2 uv=0.5+0.5*(point.xy/(-point.z*proj.xy)+control.xy);
        if(all(greaterThan(uv,vec2(0))) && all(lessThan(uv,vec2(1)))) {
            ivec2 h=ivec2(uv*sizePx.zw);
            float err=abs(depthAt(h)+point.z);
            float match=1.-smoothstep(0.2,0.75-0.01*point.z,err);
            flux=mix(flux,texelFetch(paintedTex,ivec2(uv*sizePx.xy),0).rgb,0.75*match);
        }
    }
    return flux*flux*(1.-smoothstep(8.,reach,best));
}
void main(){
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(p,ivec2(sizePx.zw)))) return;
    float z=depthAt(p);
    vec3 n=vec3(0), energy=vec3(0);
    if(z>(turn>0?6.:30.) && z<460. && used<=capacity && valid>0u) {
        vec3 c=viewAt(p,z);
        vec3 v=cross(slope(p,ivec2(1,0),c,z),slope(p,ivec2(0,1),c,z));
        if(dot(v,v)>1.e-10 && all(lessThan(abs(c.xy),vec2(550)))) {
            n=normalize(v); if(dot(n,c)>0.) n=-n;
            vec3 org=c+n*(0.22+0.001*z);
            // Cosine-weighted, stratified hemisphere. Static 4x4 interleave
            // gives the spatial filter 64 directions with no history smearing.
            vec3 t=normalize(cross(n,abs(n.y)<0.92?vec3(0,1,0):vec3(1,0,0)));
            vec3 b=cross(n,t);
            int phase=(p.x&3)+4*(p.y&3)+turn;
            float spin=turn>0 ? 6.2831853*fract(52.9829189*fract(dot(vec2(p)+5.588238*float(turn),vec2(0.06711056,0.00583715)))) : 0.;
            vec3 sum=vec3(0);
            for(int i=0;i<4;i++) {
                float j=float(16*i+((phase*7)&15))+0.5;
                float r=sqrt(j/64.), angle=j*2.39996323+spin;
                vec3 d=t*(r*cos(angle))+b*(r*sin(angle))+n*sqrt(1.-r*r);
                sum+=ray(org,d);
            }
            energy=sum*0.25*(turn>0?smoothstep(6.,12.,z):smoothstep(30.,50.,z))*(1.-smoothstep(330.,460.,z));
        }
    }
    imageStore(incoming,p,vec4(energy,1));
    imageStore(normals,p,vec4(n,0));
}
)GLSL";
static const char* const giFilter=R"GLSL(
layout(local_size_x=8,local_size_y=8) in;
layout(binding=4) uniform sampler2D distanceTex;
layout(binding=5) uniform sampler2D inputTex;
layout(binding=6) uniform sampler2D normalTex;
layout(binding=0,rgba16f) writeonly uniform image2D filtered;
void main(){
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(p,ivec2(sizePx.zw)))) return;
    vec3 n=texelFetch(normalTex,p,0).xyz;
    if(dot(n,n)<0.5){ imageStore(filtered,p,vec4(0)); return; }
    float z=texelFetch(distanceTex,p,0).r;
    vec3 sum=vec3(0); float w=0.;
    for(int j=-2;j<=2;j++) for(int i=-2;i<=2;i++) {
        ivec2 off=ivec2(i,j)*int(control.w);
        ivec2 q=clamp(p+off,ivec2(0),ivec2(sizePx.zw)-1);
        float dz=texelFetch(distanceTex,q,0).r-z;
        float a=max(0.,dot(n,texelFetch(normalTex,q,0).xyz));
        // The endpoints share a phase. Give them half weight each.
        float k=(abs(i)==2?0.5:1.)*(abs(j)==2?0.5:1.)*a*a*a*a/(1.+abs(dz)/(0.35+z*0.02*control.w));
        sum+=texelFetch(inputTex,q,0).rgb*k;
        w+=k;
    }
    imageStore(filtered,p,vec4(sum/max(0.001,w),1));
}
)GLSL";
static const char* const giComposite=R"GLSL(
layout(local_size_x=8,local_size_y=8) in;
layout(binding=4) uniform sampler2D depthTex;
layout(binding=5) uniform sampler2D distanceTex;
layout(binding=6) uniform sampler2D lightTex;
layout(binding=1,rgba16f) readonly uniform image2D normalTex;
layout(binding=0,rgba8) uniform image2D colour;
void main(){
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(p,ivec2(sizePx.xy)))) return;
    float d=texelFetch(depthTex,p,0).r;
    float z=proj.w/(d+proj.z);
    if(d>=1. || z<=(turn>0?6.:30.) || z>=460.) return;
    vec2 at=(vec2(p)-float(divBy/2))/float(divBy);
    ivec2 base=ivec2(floor(at)); vec2 f=fract(at);
    vec3 bounce=vec3(0); float w=0.;
    // The four samples around; where none lies on this surface (along an edge),
    // the twelve around those as well, or the edge would be dotted.
    for(int ring=0;ring<2;ring++) {
        for(int i=0;i<16;i++) {
            ivec2 j=ivec2(i&3,i>>2)-1; bool inner=all(greaterThanEqual(j,ivec2(0)))&&all(lessThanEqual(j,ivec2(1)));
            if(inner!=(ring==0)) continue;
            ivec2 q=clamp(base+j,ivec2(0),ivec2(sizePx.zw)-1);
            vec2 k=inner ? mix(1.-f,f,vec2(j)) : vec2(.1);
            float far=texelFetch(distanceTex,q,0).r, dz=abs(far-z);
            vec3 n=imageLoad(normalTex,q).xyz;
            if(turn>0 && dot(n,n)>0.5) {   // off the sample's own surface, so that slanting floors blend
                vec2 there=vec2(min(q*divBy+divBy/2,ivec2(sizePx.xy)-1))+0.5;
                vec3 a=vec3((2.*(vec2(p)+0.5)/sizePx.xy-1.-control.xy)*proj.xy*z,-z), b=vec3((2.*there/sizePx.xy-1.-control.xy)*proj.xy*far,-far);
                dz=min(dz,2.*abs(dot(a-b,n)));
            }
            float m=(k.x*k.y+0.001)/(1.+dz/(0.09+0.004*z));
            bounce+=texelFetch(lightTex,q,0).rgb*m; w+=m;
        }
        if(w>0.2 || turn==0) break;
    }
    if(w<0.025) return;
    bounce/=w;
    vec4 c=imageLoad(colour,p);
    // The available diffuse proxy is already shaded. Preserve hue and
    // blacks; compress bright emitters and keep painted highlights intact.
    vec3 baseColour=c.rgb*c.rgb;
    float level=dot(c.rgb,vec3(.2126,.7152,.0722));
    vec3 diffuse=clamp((baseColour+0.035)/(0.10+level),0.,1.);
    // Lift local colour in dim painted interiors. Strong lamp hits
    // roll off instead of becoming flat patches at a hard ceiling.
    vec3 gain=6.5*control.z*diffuse*bounce/(1.+9.*bounce);
    gain*=smoothstep(.012,.095,level)*(1.-smoothstep(.48,.94,level));
    vec3 delta=sqrt(baseColour+gain)-c.rgb;
    float cap=max(0.0001,0.205*control.z);
    vec3 result=c.rgb+delta*cap*inversesqrt(delta*delta+cap*cap);
    imageStore(colour,p,vec4(result,c.a));
}
)GLSL";

