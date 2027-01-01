// SPDX-License-Identifier: GPL-2.0-only
// Four nested resolutions of a light-plane grid, all covering the same
// 1536-unit square. Each triangle goes to the finest level whose projected
// bounds touch <= 4 x 4 cells. Expand by the entire ray cone before binning.
// Depth is never reduced to a shadow map. Every entry is a 3D triangle.
static const char* const common = R"GLSL(#version 430
layout(location=0) uniform vec4 proj; // inverse xy, depth multiplier and offset
layout(location=1) uniform vec4 sizePx;
layout(location=2) uniform vec4 light; // view direction toward the key, gain
layout(location=3) uniform int count;
layout(location=4) uniform int divBy;
layout(location=5) uniform vec4 bias;
struct Triangle { vec4 a; vec4 e; vec4 f; };
)GLSL" RT_ROOM_GLSL R"GLSL(
layout(std430, binding=1) buffer Mesh { Triangle tris[]; };
layout(std430, binding=2) buffer Grid { uint heads[]; };
// Triangle and next link, 18 and 22 bits. The rest is its height along the light, rounded
// outwards, so that most of a crowded cell is passed over without reading the triangle.
layout(std430, binding=3) buffer Links { uvec2 lists[]; };
const uint none=0x3fffffu;
const int dims[4] = int[4](512,128,32,4);
const int bases[4] = int[4](0,262144,278528,279552);
const float reach = 64.0, aperture = 0.022, span = 1536.0;
mat3 basis() {
    vec3 d = normalize(light.xyz);
    vec3 seed = abs(d.z)<0.85 ? vec3(0,0,1) : vec3(1,0,0);
    vec3 u = normalize(cross(d, seed));
    return transpose(mat3(u, cross(d,u), d));
}
ivec2 cell(vec2 xy, int n) { return clamp(ivec2(floor((xy/span+0.5)*float(n))),ivec2(0),ivec2(n-1)); }
int address(ivec2 p,int l) { return bases[l] + p.y*dims[l] + p.x; }
)GLSL";
static const char* const resetGrid = R"GLSL(
layout(local_size_x=128) in;
void main() { uint i=gl_GlobalInvocationID.x; if (i<279568u) heads[i]=0xffffffffu; }
)GLSL";
static const char* const buildGrid = R"GLSL(
layout(local_size_x=64) in;
void main() {
    int id=int(gl_GlobalInvocationID.x);
    if(id>=count) return;
    uint at=3u*(alive[id]&0x3fffffffu);
    vec3 a=corner(at), b=corner(at+1u), c=corner(at+2u);
    if((alive[id]>>31)!=0u && !beyondPicture(a,b,c,proj,bias.xy)) return;
    vec3 lo=min(a,min(b,c)), hi=max(a,max(b,c));
    if(any(isnan(a)) || any(isnan(b)) || any(isnan(c)) ||
       any(greaterThan(max(abs(lo),abs(hi)),vec3(15000))) || (bias.z>0. ? lo.z > 200. : lo.z > -30.0) || hi.z < -720.0) return;   // also behind the camera
    mat3 B=basis();
    a=B*a; b=B*b; c=B*c;
    vec3 e=b-a, f=c-a, normal=cross(e,f);
    if(dot(normal,normal)<1e-9) return;
    lo=min(a,min(b,c)); hi=max(a,max(b,c));
    vec2 low=lo.xy-(reach*aperture+0.02), high=hi.xy+(reach*aperture+0.02);
    if(any(greaterThan(low,vec2(span*0.5))) || any(lessThan(high,vec2(-span*0.5)))) return;
    tris[id]=Triangle(vec4(a,lo.z),vec4(e,hi.z),vec4(f,0));
    int l=0;
    ivec2 p,q;
    for(;l<4;++l) {
        p=cell(low,dims[l]); q=cell(high,dims[l]);
        if(all(lessThan(q-p,ivec2(4)))) break;
    }
    if(l>=4) return;
    uint k=uint(id)*16u;
    uint low14=uint(clamp(floor((lo.z+1024.)*8.),0.,16383.))<<18, high10=uint(clamp(ceil((hi.z+1024.)*0.5),0.,1023.))<<22;
    for(int y=p.y;y<=q.y;++y) for(int x=p.x;x<=q.x;++x) {
        uint prev=atomicExchange(heads[address(ivec2(x,y),l)],k);
        lists[k++]=uvec2(uint(id)|low14,(prev&none)|high10);
    }
}
)GLSL";
static const char* const traceGrid = R"GLSL(
layout(local_size_x=8,local_size_y=8) in;
layout(binding=4) uniform sampler2D distanceTex;
layout(binding=0,r16) writeonly uniform image2D visibility;
float depthAt(ivec2 p) {return texelFetch(distanceTex,clamp(p,ivec2(0),ivec2(sizePx.zw)-1),0).r;}
vec3 viewAt(ivec2 p,float d) {
    vec2 pixel=vec2(min(p*divBy+divBy/2,ivec2(sizePx.xy)-1))+0.5;
    return vec3((2.0*pixel/sizePx.xy-1.0-bias.xy)*proj.xy*d,-d);
}
vec3 slope(ivec2 p,ivec2 stepPx,vec3 c,float z) {
    float a=depthAt(p-stepPx),b=depthAt(p+stepPx);
    return abs(z-a)<abs(z-b)?c-viewAt(p-stepPx,a):viewAt(p+stepPx,b)-c;
}
// Double-sided Moller-Trumbore. Coordinates are in the orthonormal key
// basis. A finite segment prevents ceilings darkening an entire room.
float intersectTri(vec3 o,vec3 d,Triangle t,float best) {
    if(t.a.w>o.z+best || t.e.w<o.z+0.16) return best;
    vec3 h=cross(d,t.f.xyz);
    float det=dot(t.e.xyz,h);
    if(abs(det)<1.e-7) return best;
    vec3 s=o-t.a.xyz;
    float u=dot(s,h)/det;
    if(u<0.0 || u>1.0) return best;
    vec3 q=cross(s,t.e.xyz);
    float v=dot(d,q)/det;
    if(v<0.0 || u+v>1.0) return best;
    float hit=dot(t.f.xyz,q)/det;
    return hit>0.16 && hit<best ? hit : best;
}
float trace(ivec2 p,float z) {
    if(!(z>(bias.z>0.?6.0:30.0) && z<600.0)) return 0.0;
    vec3 c=viewAt(p,z);
    vec3 normal=cross(slope(p,ivec2(1,0),c,z),slope(p,ivec2(0,1),c,z));
    if(dot(normal,normal)<1.e-10) return 0.0;
    vec3 n=normalize(normal);
    if(dot(n,c)>0.0) n=-n;
    float cosine=dot(n,light.xyz);
    if(cosine<0.04) return 0.0;
    vec3 o=basis()*(c+n*(0.16+0.0007*z));
    if(any(greaterThan(abs(o.xy),vec2(span*0.5)))) return 0.0;
    // Two opposing samples per pixel. The 2x2 phase is stable under pause.
    float phase=float((p.x&1)+2*(p.y&1))*0.78539816, wide=0.74;
    if(bias.z>0.) { phase=6.2831853*fract(52.9829189*fract(dot(vec2(p)+5.588238*bias.z,vec2(0.06711056,0.00583715)))); wide=sqrt(fract(0.61803399*bias.z+0.5)); }
    vec2 disc=aperture*wide*vec2(cos(phase),sin(phase));
    vec2 best=vec2(reach);
    int limit=int(abs(bias.w)); bool legacyList=limit==256, all=limit==8193;
    for(int l=0;l<4;++l) {
        uint k=heads[address(cell(o.xy,dims[l]),l)]&none;
        for(int steps=0;k!=none;++steps) {
            // A cell can hold a thousand and more (a fireplace, a rack of coats). Giving up
            // must never mean "no shadow": that cut square holes. What was found so far counts.
            if(steps>=limit) { if(bias.w<0.) return 1.0; if(legacyList) return 0.0; break; }
            uvec2 link=lists[k]; k=link.y&none;
            uint low=link.x>>18, high=link.y>>22;
            if(!all && low!=0u && float(low)*0.125-1024.>o.z+max(best.x,best.y)) continue;
            if(!all && high!=1023u && float(high)*2.-1024.<o.z+0.16) continue;
            Triangle t=tris[link.x&0x3ffffu];
            best.x=intersectTri(o,vec3(disc,1),t,best.x);
            best.y=intersectTri(o,vec3(-disc,1),t,best.y);
            if(max(best.x,best.y)<=6.0) break;   // cannot get darker
        }
    }
    if(bias.w<0.) return 0.0;   // GH_RT_MARK: only what gave up
    vec2 shadow=1.0-smoothstep(vec2(6.0),vec2(reach),best);
    return dot(shadow,vec2(0.5))*smoothstep(0.04,0.6,cosine)*
        (bias.z>0.?smoothstep(6.,12.,z):smoothstep(30.,50.,z))*(1.0-smoothstep(400.,600.,z));
}
void main() {
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(p,ivec2(sizePx.zw)))) return;
    imageStore(visibility,p,vec4(1.0-trace(p,depthAt(p))));
}
)GLSL";

