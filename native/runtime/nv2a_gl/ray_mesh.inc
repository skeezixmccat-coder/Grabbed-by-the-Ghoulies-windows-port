// SPDX-License-Identifier: GPL-2.0-only
// The room's triangles, kept from picture to picture in the room's own space.
// Writing a draw's triangles out costs the graphics card far more than tracing
// them (it finishes one draw before it starts the next: 8 ms for a room of 1200
// draws at 6x), and almost nothing in a room moves. So a draw is recognized by its
// geometry and its place in the room. Seen again at the same place, it is stored
// once, and then only written out anew every few pictures, for lights that change.
// What moves (characters, thrown things) has a new place or shape in every picture and
// is left out: it receives this light but does not change it, or every breath Cooper
// takes would make the light around him dance.
// What was there before and is out of the picture now stays: the title leaves out what
// the camera cannot see, but light still comes from it.
//
// The camera is not taken from the title: its own is already ahead of the picture being
// drawn. Everything that stands still tells it: where it was in the room is known, and
// where it is in the view is in the draw. The things that stood still agree with each
// other, whatever is in the picture; those that moved do not.
struct Camera { float proj[4], bias[2]; };
static const Seen* current;            // this picture's view
constexpr unsigned kKept=655360;       // triangles that stay; those of one picture only go behind them
struct Kept { float place[12]; bool rigid=false; unsigned at=0, n=0; unsigned long long first=0, drawn=0, written=0; ULONGLONG when=0; };
static std::unordered_map<uint64_t,std::vector<Kept>> kept;   // by shape: one for each place it stands at
static std::vector<unsigned> targets, alive;   // where each written triangle goes; which ones count in this picture
static std::vector<uint64_t> writing;          // of these shapes something is stored, but not there until the picture is done
struct Drawn { uint64_t shape, base; float m[12]; unsigned n; bool boned; };
struct Calm { unsigned long long first=0; ULONGLONG changed=0; uint64_t shape=0; uint32_t buffer=0; bool bends=false; std::vector<float> pose; };
static std::unordered_set<uint32_t> bent;   // vertex memory of characters: all of a body is there, also a foot that never moved
static std::unordered_map<uint64_t,Calm> calm;   // by shape without its pose: when it last moved, and whether it ever bent
static std::vector<Drawn> drawn;
static std::unordered_map<uint64_t,std::vector<uint8_t>> bonesOf;   // by shape: the constants its matrices start at
// What a block of vertex memory holds, in triangles with several bones and with one. A
// character's are mostly the first; a room's block also holds a door or a lid with
// hinges, and that one moving says nothing about the walls beside it.
struct Block { unsigned jointed=0, plain=0; };
static std::unordered_map<uint32_t,Block> blocks;
static bool isBody(uint32_t buffer) { auto i=blocks.find(buffer); return i!=blocks.end() && i->second.jointed>i->second.plain; }
static std::unordered_map<uint32_t,ULONGLONG> stirred;              // by vertex memory: when a part of it last moved
struct Vote { float m[12]; unsigned n, weight; };   // how many draws agree, and how much of the room they are
static Vote votes[64]; static unsigned voteCount, stood=0, forgets, corrected, bridged;   // stood: the weight that agreed in the last picture
static Seen known; static bool isKnown, meshReady; static unsigned keptAt, looseAt, written, awayCount, movingCount, mirrorCount;
static GLuint lists[3];                // room, targets, alive
static bool legacyRays() { static const bool v=getenv("GH_LEGACY_RAYS")!=nullptr; return v; }
static bool keeps() { static const bool v=!getenv("GH_LEGACY_RAYS") && !getenv("GH_RT_NO_MEMORY"); return v; }
static bool rigid(const float* m) {
    for (int a=0;a<3;a++) for (int b=a;b<3;b++) if (!(fabsf(m[4*a]*m[4*b]+m[4*a+1]*m[4*b+1]+m[4*a+2]*m[4*b+2]-(a==b))<0.002f)) return false;
    return true;
}
// A shiny floor is a second drawing of the room, upside down. It is not part of the room.
static bool mirrored(const float* m) {
    return m[0]*(m[5]*m[10]-m[6]*m[9])-m[1]*(m[4]*m[10]-m[6]*m[8])+m[2]*(m[4]*m[9]-m[5]*m[8])<0;
}
// Why the room was forgotten, for the log: a room is forgotten when it changes, not while it is played.
static void forgot(const char* why) {
    ++forgets; static unsigned lines=0; if (lines++>=60) return;
    Nv2aGlLog("RT room forgotten, %u: %s; picture %llu, %zu draws, %u views voted for, %u stood still before, %u triangles kept",forgets,why,g_nv2a_present_epoch,drawn.size(),voteCount,stood,keptAt);
}
static void newPicture() {
    for (uint64_t k : writing) { auto i=kept.find(k); if (i!=kept.end()) for (Kept& e : i->second) if (e.n && e.first==e.written) e.n=0; }   // a picture that was never finished
    writing.clear(); targets.clear(); alive.clear(); drawn.clear(); seenCount=voteCount=0; isKnown=false; looseAt=written=movingCount=mirrorCount=0;
    if (keptAt>kKept-maxTriangles) { forgot("full"); kept.clear(); calm.clear(); bent.clear(); bonesOf.clear(); stirred.clear(); blocks.clear(); keptAt=0; stood=0; }
}
// Characters are bent by the title itself and arrive as finished shapes, often in the
// same few places in memory. Eight of a draw's corners tell one pose from the next.
static uint64_t poseOf(NV2AState* d,unsigned n,bool multi) {
    PGRAPHState* pg=&d->pgraph; const VertexAttribute& a=pg->vertex_attributes[0]; uint64_t h=0;
    if (!a.count || !a.stride || a.size*a.count>16) return n;
    hwaddr len=0; const uint8_t* data=reinterpret_cast<const uint8_t*>(nv_dma_map(d,a.dma_select?pg->dma_vertex_b:pg->dma_vertex_a,&len));
    const unsigned total=multi ? unsigned(pg->gl_draw_arrays_count[0]) : pg->inline_elements_length;
    for (unsigned k=0;k<8 && total;k++) {
        const unsigned i=unsigned(uint64_t(total-1)*k/7); const uint64_t at=a.offset+uint64_t(a.stride)*(multi ? pg->gl_draw_arrays_start[0]+i : pg->inline_elements[i]);
        if (at+16>len) return h;
        uint64_t v[2]={}; memcpy(v,data+at,a.size*a.count); for (uint64_t w : v) { h=(h^w)*0x9E3779B97F4A7C15ull; h^=h>>29; }
    }
    return h;
}
static uint64_t shapeOf(PGRAPHState* pg,unsigned n,bool multi) {
    uint64_t h=1469598103934665603ull; auto mix=[&](uint64_t v) { h=(h^v)*0x9E3779B97F4A7C15ull; h^=h>>29; };
    mix(n); mix(pg->primitive_mode); mix(pg->regs[NV_PGRAPH_TEXOFFSET0]);
    for (int i=0;i<NV2A_VERTEXSHADER_ATTRIBUTES;i++) { const VertexAttribute& a=pg->vertex_attributes[i]; if (a.count) { mix(uint64_t(a.offset)<<8|i); mix(uint64_t(a.stride)<<16|a.format<<8|a.count); } }
    if (multi) for (unsigned k=0;k<pg->draw_arrays_length;k++) mix(uint64_t(unsigned(pg->gl_draw_arrays_start[k]))<<32|unsigned(pg->gl_draw_arrays_count[k]));
    else {
        const uint8_t* p=reinterpret_cast<const uint8_t*>(pg->inline_elements); size_t left=pg->inline_elements_length*sizeof pg->inline_elements[0]; uint64_t v=0;
        for (;left>=8;left-=8,p+=8) { memcpy(&v,p,8); mix(v); } v=0; memcpy(&v,p,left); mix(v);
    }
    return h;
}
// Where something with the matrix m stands in the room, the view undone.
static void placeOf(const float* m,float* out) {
    const float* v=known.m;
    for (int i=0;i<3;i++) for (int j=0;j<4;j++) { double s=0; for (int r=0;r<3;r++) s+=double(v[4*r+i])*(double(m[4*r+j])-(j==3?v[4*r+3]:0)); out[4*i+j]=float(s); }
}
static bool alike(const float* a,const float* b,float turned,float moved) {
    for (int i=0;i<12;i++) if (!(fabsf(a[i]-b[i])<((i&3)==3?moved:turned))) return false;
    return true;
}
// What stands still says where the camera must be. By size, up to a point: a chain of
// two hundred small links that swings must not outvote the walls. A thing recorded at
// several places votes for each; only the true camera collects votes from everything,
// so a picture that was judged wrong does not silence the ones after it.
static unsigned weightOf(const Drawn& d) { return std::min(d.n,200u); }
static void vote(const Drawn& d) {
    auto i=kept.find(d.shape); if (i==kept.end() || !rigid(d.m)) return;
    const std::vector<Kept>& all=i->second; unsigned cast=0;
    for (const Kept& e : all) {
        if (!e.rigid || (!e.n && all.size()!=1) || cast++==4) continue;
        const float* p=e.place; Vote v; v.n=1; v.weight=weightOf(d);
        for (int r=0;r<3;r++) {
            double t=d.m[4*r+3];
            for (int c=0;c<3;c++) { double s=0; for (int k=0;k<3;k++) s+=double(d.m[4*r+k])*p[4*c+k]; v.m[4*r+c]=float(s); t-=s*p[4*c+3]; }
            v.m[4*r+3]=float(t);
        }
        bool counted=false;
        for (unsigned k=0;k<voteCount && !counted;k++) if (alike(votes[k].m,v.m,0.003f,0.15f)) { ++votes[k].n; votes[k].weight+=v.weight; counted=true; }
        if (!counted && voteCount<64) votes[voteCount++]=v;
    }
}
static const Vote* mostVotes() { const Vote* b=nullptr; for (unsigned i=0;i<voteCount;i++) if (votes[i].n>=3 && (!b || votes[i].weight>b->weight)) b=&votes[i]; return b; }
// One draw, once the camera is known. True: write its triangles out.
static bool admit(const Drawn& d,bool drawing,unsigned& to) {
    const unsigned long long now=g_nv2a_present_epoch; float place[12]; placeOf(d.m,place);
    std::vector<Kept>& all=kept[d.shape]; Kept* k=nullptr;
    for (Kept& e : all) if (alike(e.place,place,0.006f,0.2f)) { k=&e; break; }
    if (!k) { all.emplace_back(); k=&all.back(); memcpy(k->place,place,48); k->rigid=rigid(place); k->first=now; movingCount+=d.n;
        Calm& c=calm[d.base]; if (!c.first) c.first=now; else if (c.first!=now) { c.changed=GetTickCount64(); if (d.boned) stirred[c.buffer]=c.changed; }
        return false; }
    if (k->n) {
        if (k->drawn==now) return false;   // the same thing drawn over itself
        k->drawn=now; k->when=GetTickCount64();
        for (unsigned i=0;i<d.n;i++) alive.push_back(k->at+i);
        if (!drawing || now-k->written<8+(d.shape>>32&7)) return false;   // now and then again, for lights that change
        to=k->at; k->written=now; return true;
    }
    if (now==k->first) return false;
    if (now-k->first>3) { k->first=now; return false; }
    if (!drawing) return false;
    { const Calm& c=calm[d.base]; ULONGLONG last=c.changed;
      if (d.boned && isBody(c.buffer)) { auto i=stirred.find(c.buffer); if (i!=stirred.end()) last=std::max(last,i->second); }
      if (last && GetTickCount64()-last<1000) { k->first=now-1; return false; } }   // a character between two steps of its movement
    k->at=to=keptAt; k->n=d.n; keptAt+=d.n; k->drawn=k->written=k->first=now; k->when=GetTickCount64(); writing.push_back(d.shape);   // still there: store it
    for (unsigned i=0;i<d.n;i++) alive.push_back(to+i);
    return true;
}
static void knownNow(const float* m,size_t before) {
    memcpy(known.m,m,48); isKnown=true; unsigned to=0;
    for (size_t i=0;i<before;i++) admit(drawn[i],false,to);
}
// Most things are drawn with bones, a chair with one and a character with many: each
// corner says which one it follows. Their corners in memory never change, so only the
// bones tell a breathing character from a chair. False: not to be made out.
static bool bones(NV2AState* d,uint64_t shape,bool multi,const std::vector<uint8_t>*& list) {
    PGRAPHState* pg=&d->pgraph; static const std::vector<uint8_t> one(1,uint8_t(96)); list=&one;
    struct Pick { unsigned v,at; }; Pick picks[4]; unsigned count=0; bool any=false;
    for (int i=GET_MASK(pg->regs[NV_PGRAPH_CSV0_C],NV_PGRAPH_CSV0_C_CHEOPS_PROGRAM_START);i<NV2A_MAX_TRANSFORM_PROGRAM_LENGTH;i++) {
        const uint32_t* t=pg->program_data[i]; any|=(t[3]&2)!=0;
        if ((t[1]>>21&15)==13) { if ((t[2]>>26&3)!=2 || count==4) return false; picks[count++]={t[1]>>9&15,t[1]>>6&3}; }
        if (t[3]&1) break;
    }
    if (!any) return true;
    auto found=bonesOf.find(shape);
    if (found==bonesOf.end()) {
        std::vector<uint8_t> out; bool used[192]={}, good=count>0;
        for (unsigned p=0;p<count && good;p++) {
            const VertexAttribute& a=pg->vertex_attributes[picks[p].v];
            auto add=[&](float v) { const int at=96+int(floorf(v+0.001f)); if (at<0 || at>189) good=false; else used[at]=true; };
            if (!a.count) { add(a.inline_value[picks[p].at]); continue; }
            if (picks[p].at>=a.count || !a.stride || (a.format!=NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F && a.format!=NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_S32K)) { good=false; break; }
            hwaddr len=0; const uint8_t* data=reinterpret_cast<const uint8_t*>(nv_dma_map(d,a.dma_select?pg->dma_vertex_b:pg->dma_vertex_a,&len));
            auto corner=[&](uint64_t i) { const uint64_t at=a.offset+uint64_t(a.stride)*i+picks[p].at*a.size; if (at+4>len) { good=false; return; }
                if (a.format==NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F) { float v; memcpy(&v,data+at,4); add(v); } else { int16_t v; memcpy(&v,data+at,2); add(v); } };
            if (multi) { for (unsigned k=0;k<pg->draw_arrays_length && good;k++) for (int i=0;i<pg->gl_draw_arrays_count[k] && good;i++) corner(uint64_t(pg->gl_draw_arrays_start[k])+i); }
            else for (unsigned i=0;i<pg->inline_elements_length && good;i++) corner(pg->inline_elements[i]);
        }
        if (good) for (int i=0;i<190;i++) if (used[i]) out.push_back(uint8_t(i));
        if (diagnostics()) { static unsigned told=0; if (told<40) { ++told; Nv2aGlLog("RT bones: %zu used, first %d, %u picks, format %u",out.size(),out.empty()?-1:out[0],count,count?pg->vertex_attributes[picks[0].v].format:0); } }
        found=bonesOf.emplace(shape,std::move(out)).first;
    }
    list=&found->second; return !list->empty();
}
// How the other bones stand to the first, the camera undone.
static bool sameJoints(const PGRAPHState* pg,const std::vector<uint8_t>& list,std::vector<float>& pose) {
    if (list.size()<2) return true;
    const float* m=reinterpret_cast<const float*>(pg->vsh_constants[list[0]]); double inv[9];
    const double det=double(m[0])*(m[5]*m[10]-m[6]*m[9])-double(m[1])*(m[4]*m[10]-m[6]*m[8])+double(m[2])*(m[4]*m[9]-m[5]*m[8]);
    if (!(fabs(det)>1e-9)) return false;
    for (int r=0;r<3;r++) for (int c=0;c<3;c++) { const int a=(c+1)%3,b=(c+2)%3,e=(r+1)%3,f=(r+2)%3; inv[3*r+c]=(double(m[4*a+e])*m[4*b+f]-double(m[4*a+f])*m[4*b+e])/det; }
    const bool first=pose.empty(); if (first) pose.resize((list.size()-1)*12); bool same=true;
    for (size_t k=1;k<list.size();k++) {
        const float* b=reinterpret_cast<const float*>(pg->vsh_constants[list[k]]); float* old=&pose[(k-1)*12];
        for (int r=0;r<3;r++) for (int c=0;c<4;c++) {
            double v=0; for (int j=0;j<3;j++) v+=inv[3*r+j]*(double(b[4*j+c])-(c==3?m[4*j+3]:0));
            if (first) old[4*r+c]=float(v); else if (!(fabs(v-old[4*r+c])<(c==3?0.1:0.006))) same=false;
        }
    }
    return same;
}
// Decides about one draw of n triangles. True: write it out (begin() was called).
static bool take(PGRAPHState* pg,unsigned n,bool multi,bool lasting) {
    const float* m=reinterpret_cast<const float*>(pg->vsh_constants[96]); unsigned to=0;
    Drawn d; const std::vector<uint8_t>* list=nullptr; const bool room=keeps() && lasting;
    if (room) {
        d.base=shapeOf(pg,n,multi); d.shape=d.base^poseOf(&g_nv2a_gl_state,n,multi); d.n=n;
        int streams=0; for (const VertexAttribute& a : pg->vertex_attributes) streams+=a.count!=0;
        if (streams>8 || !bones(&g_nv2a_gl_state,d.shape,multi,list)) { movingCount+=n; return false; }   // faces, mixed from several shapes
        m=reinterpret_cast<const float*>(pg->vsh_constants[(*list)[0]]); memcpy(d.m,m,48); d.boned=list->size()>1 || (*list)[0]!=96;
    }
    if (keeps() && mirrored(m)) { mirrorCount+=n; return false; }
    if (!isKnown || !keeps()) see(m,n);
    if (room) {
        Calm& c=calm[d.base];   // what has bent once is part of a character, also while it stands still
        if (!c.shape) { c.shape=d.shape; c.buffer=pg->vertex_attributes[0].offset; sameJoints(pg,*list,c.pose); Block& b=blocks[c.buffer]; (list->size()>1 ? b.jointed : b.plain)+=n; }
        else if (!c.bends && (c.shape!=d.shape || !sameJoints(pg,*list,c.pose))) {
            c.bends=true; kept.erase(c.shape);
            if (isBody(c.buffer)) { bent.insert(c.buffer); for (const auto& other : calm) if (other.second.buffer==c.buffer) kept.erase(other.second.shape); }
        }
        if (c.bends || bent.count(c.buffer)) { movingCount+=n; return false; }
        drawn.push_back(d);
        if (!isKnown) {
            vote(d); const Vote* best=mostVotes();
            if (!best || best->weight<std::min(5000u,stood/3)) return false;   // settle() counts it in
            knownNow(best->m,drawn.size()-1);
        } else vote(d);
        if (!admit(d,true,to)) return false;
    } else {
        if (keeps() && (isKnown || !drawn.empty())) return false;
        to=kKept+looseAt; looseAt+=n; for (unsigned i=0;i<n;i++) alive.push_back(to+i);
    }
    for (unsigned i=0;i<n;i++) targets.push_back(to+i);
    begin(written,n); written+=n;
    return true;
}
static const char* const meshIngest=R"GLSL(#version 430
layout(local_size_x=64) in;
layout(location=0) uniform vec4 proj;
layout(location=2) uniform vec4 bias;
layout(location=3) uniform int count;
layout(location=8) uniform vec4 view[3];
layout(std430,binding=0) readonly buffer Stream { float raw[]; };
layout(std430,binding=1) writeonly buffer Room { vec4 room[]; };
layout(std430,binding=2) readonly buffer Targets { uint target[]; };
void main() {
    uint id=gl_GlobalInvocationID.x;
    if(id>=uint(count)) return;
    for(uint k=0u;k<3u;k++) {
        uint i=24u*id+8u*k;
        // Positions were divided except behind the camera; undo both.
        float w=1./raw[i+4u];
        vec2 ndc=vec2(raw[i],raw[i+1u])/raw[i+3u];
        vec3 p=vec3((ndc-bias.xy)*proj.xy*w,-w)-vec3(view[0].w,view[1].w,view[2].w);
        vec3 c=vec3(raw[i+5u],raw[i+6u],raw[i+7u]);
        if(any(isnan(c))||any(isinf(c))) c=vec3(0);
        room[3u*target[id]+k]=vec4(view[0].xyz*p.x+view[1].xyz*p.y+view[2].xyz*p.z,
            uintBitsToFloat(packUnorm4x8(vec4(clamp(c,0.,1.),64./255.))));
    }
}
)GLSL";
// Shared by both grids: triangle number -> its corners in this picture's view.
#define RT_ROOM_GLSL R"GLSL(
layout(location=8) uniform vec4 view[3];
layout(std430,binding=0) readonly buffer Room { vec4 room[]; };
layout(std430,binding=4) readonly buffer Alive { uint alive[]; };
vec3 corner(uint i) { vec4 p=vec4(room[i].xyz,1); return vec3(dot(view[0],p),dot(view[1],p),dot(view[2],p)); }
// Kept from earlier: only where the picture cannot show that it is gone.
bool beyondPicture(vec3 a,vec3 b,vec3 c,vec4 proj,vec2 shift) {
    vec3 d=-vec3(a.z,b.z,c.z), x=vec3(a.x,b.x,c.x)/proj.x+shift.x*d, y=vec3(a.y,b.y,c.y)/proj.y+shift.y*d;
    return all(greaterThan(x,d))||all(lessThan(x,-d))||all(greaterThan(y,d))||all(lessThan(y,-d))||all(lessThan(d,vec3(1)));
}
)GLSL"
static bool meshInit() {
    if (lists[0]) return true;
    glGenBuffers(3,lists); glBindBuffer(GL_SHADER_STORAGE_BUFFER,lists[0]); glBufferData(GL_SHADER_STORAGE_BUFFER,GLsizeiptr(kKept+maxTriangles)*48,nullptr,GL_DYNAMIC_COPY);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,0); if (GLenum e=glGetError()) { fail("room buffer",e); return false; }
    return true;
}
static const float* viewRows() { static const float same[12]={1,0,0,0, 0,1,0,0, 0,0,1,0}; return current ? current->m : same; }
static void setView() { const float* m=viewRows(); for (int i=0;i<3;i++) glUniform4f(8+i,m[4*i],m[4*i+1],m[4*i+2],m[4*i+3]); }
// In a new room nothing is known yet. What stands unturned there has the camera's own
// directions, and those are roughly the title's: the light's direction depends on it.
static const Seen* firstView() {
    float q[4]; GhRtCamera(q); const float x=q[0],y=q[1],z=q[2],w=q[3];
    const float r[9]={1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w), 2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w), 2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y)};
    const Seen* best=nullptr;
    for (unsigned i=0;i<seenCount;i++) {
        const float* m=seen[i].m; double same=0; for (int a=0;a<3;a++) for (int b=0;b<3;b++) same+=double(m[4*a+b])*r[3*a+b];
        if (rigid(m) && same>2.97 && (!best || seen[i].tris>best->tris)) best=&seen[i];   // within 10 degrees
    }
    return best;
}
// After the picture's last draw: the written triangles go to their places, and
// the list of all that count is made. Returns how many.
static unsigned settle(const Camera& cam) {
    LongCall long_settle("ray tracing, room list");
    if (!meshInit()) return 0;
    g_slow_rt[0]=forgets; g_slow_rt[1]=written; g_slow_rt[2]=unsigned(targets.empty()?0:drawn.size());
    const unsigned long long now=g_nv2a_present_epoch; awayCount=0;
    if (!drawn.empty()) {
        const Vote* best=mostVotes();
        if (!isKnown && best) knownNow(best->m,drawn.size());
        else if (!isKnown) {   // another room, or the first picture, or too little that stands still
            const Seen* v=firstView(); if (!v) return 0;
            size_t met=0; for (const Drawn& d : drawn) met+=kept.count(d.shape);
            if (met*2<drawn.size()) { forgot("another room"); kept.clear(); calm.clear(); bent.clear(); bonesOf.clear(); stirred.clear(); blocks.clear(); keptAt=0; } else ++bridged;
            alive.clear(); knownNow(v->m,drawn.size());
        } else if (best && !alike(best->m,known.m,0.006f,0.3f)) {
            // The first to agree were something that moves. The room is as it was: place this
            // picture's draws again. What was written out just now belongs nowhere.
            ++corrected; for (const Drawn& d : drawn) { auto i=kept.find(d.shape); if (i!=kept.end()) for (Kept& e : i->second) { if (e.n && e.written==now) { e.n=0; e.first=now-1; } if (e.drawn==now) e.drawn=now-1; } }
            alive.clear(); writing.clear(); for (unsigned i=0;i<targets.size();i++) targets[i]=kKept+i;
            knownNow(best->m,drawn.size());
        }
        if (best) stood=best->weight; else { stood=0; for (const Drawn& d : drawn) stood+=weightOf(d); stood/=4; }
        current=&known;
        const ULONGLONG t=GetTickCount64(); static std::vector<const Kept*> away; away.clear();
        for (auto i=kept.begin();i!=kept.end();) {
            std::vector<Kept>& all=i->second;
            for (size_t j=0;j<all.size();) {
                Kept& k=all[j];
                if (k.n ? t-k.when>600000 : now-k.first>8) { all[j]=all.back(); all.pop_back(); continue; }
                ++j;
            }
            for (const Kept& k : all) if (k.n && k.drawn!=now) away.push_back(&k);
            if (all.empty()) i=kept.erase(i); else ++i;
        }
        std::sort(away.begin(),away.end(),[](const Kept* a,const Kept* b) { return a->drawn!=b->drawn ? a->drawn>b->drawn : a->at<b->at; });   // the latest first, should they not all fit
        for (const Kept* k : away) { if (alive.size()+k->n>maxTriangles) break; for (unsigned j=0;j<k->n;j++) alive.push_back((k->at+j)|0x80000000u); awayCount+=k->n; }
    } else current=legacyRays() || !keeps() ? view() : nullptr;
    if (written) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,lists[1]); glBufferData(GL_SHADER_STORAGE_BUFFER,written*4,targets.data(),GL_STREAM_DRAW);
        glBindBufferRange(GL_SHADER_STORAGE_BUFFER,0,buffers[0],0,bytes[0]); glBindBufferRange(GL_SHADER_STORAGE_BUFFER,1,lists[0],0,GLsizeiptr(kKept+maxTriangles)*48); glBindBufferRange(GL_SHADER_STORAGE_BUFFER,2,lists[1],0,written*4);
        glMemoryBarrier(GL_TRANSFORM_FEEDBACK_BARRIER_BIT|GL_SHADER_STORAGE_BARRIER_BIT);
        glUseProgram(programs[10]); glUniform4f(0,1.f/cam.proj[0],1.f/cam.proj[1],0,0); glUniform4f(2,cam.bias[0],cam.bias[1],0,0); glUniform1i(3,written); setView();
        glDispatchCompute((written+63)/64,1,1); glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    }
    if (!alive.empty()) { glBindBuffer(GL_SHADER_STORAGE_BUFFER,lists[2]); glBufferData(GL_SHADER_STORAGE_BUFFER,alive.size()*4,alive.data(),GL_STREAM_DRAW); }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
    { static const unsigned long long at=getenv("GH_RT_CAPTURE") ? strtoull(getenv("GH_RT_CAPTURE"),nullptr,10) : 0; static bool done=false;
    if (at && now>=at && !done && isKnown && !alive.empty()) {   // test diagnostic: what the rays can meet in this picture
        done=true; std::vector<float> all(size_t(keptAt)*12); glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT); glBindBuffer(GL_SHADER_STORAGE_BUFFER,lists[0]); if (const void* got=glMapBufferRange(GL_SHADER_STORAGE_BUFFER,0,GLsizeiptr(keptAt)*48,GL_MAP_READ_BIT)) { memcpy(all.data(),got,size_t(keptAt)*48); glUnmapBuffer(GL_SHADER_STORAGE_BUFFER); }
        FILE* f=nullptr; if (!fopen_s(&f,"rt-room.bin","wb") && f) {
            fwrite(known.m,4,12,f); fwrite(cam.proj,4,4,f); fwrite(cam.bias,4,2,f); fwrite(&keptAt,4,1,f); fwrite(all.data(),48,keptAt,f);
            for (const auto& i : kept) for (const Kept& k : i.second) if (k.n) {
                uint32_t row[8]={k.at,k.n,uint32_t(k.first),uint32_t(k.written),uint32_t(k.drawn),0,uint32_t(now),k.rigid};
                for (const auto& c : calm) if (c.second.shape==i.first) row[5]=c.second.buffer;
                fwrite(row,4,8,f);
            }
            fclose(f);
        }
    } }
    writing.clear(); meshReady=true;
    return unsigned(alive.size());
}
// For the tests: triangles written straight to the stream, seen from the origin.
static void plainMesh(const Camera& cam,unsigned n) {
    newPicture(); current=nullptr; for (unsigned i=0;i<n;i++) { targets.push_back(kKept+i); alive.push_back(kKept+i); } written=n; settle(cam); meshReady=false;
}
static void bindMesh(unsigned n) {
    glBindBufferRange(GL_SHADER_STORAGE_BUFFER,0,lists[0],0,GLsizeiptr(kKept+maxTriangles)*48);
    for (unsigned i=1;i<4;i++) glBindBufferRange(GL_SHADER_STORAGE_BUFFER,i,buffers[i],0,bytes[i]);
    glBindBufferRange(GL_SHADER_STORAGE_BUFFER,4,lists[2],0,GLsizeiptr(n)*4);
}
