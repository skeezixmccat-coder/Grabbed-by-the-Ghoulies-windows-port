// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <atomic>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace perfpanel {
// The direct path counts completed app swaps of new guest-rendered scan-out
// content. A flip/field, an old/replayed content token, and WM_PAINT repaint
// are not new frames. This does not measure the physical monitor.
inline std::atomic<uint32_t> game_frames{0};   // frames the game finished, shown or not
// The longest step the game took since the last picture. A picture can leave on
// time and still hold two frames' worth of movement: that is a hitch to the eye,
// so the graph and the millisecond number show whichever was longer.
inline std::atomic<float> step_ms{0};
inline void Stepped(float ms) { float was=step_ms.load(std::memory_order_relaxed); while(was<ms && !step_ms.compare_exchange_weak(was,ms,std::memory_order_relaxed)); }
struct Sample { int64_t at=0; float ms=0, seen=0; };
struct View { float fps=0, avg_ms=0, p95_ms=0; unsigned n=0; };
class History {
public:
    static constexpr unsigned cap=512;
    int64_t frequency=0;
    Sample ring[cap]{};
    uint64_t last_content=0;
    int64_t prior=0;
    unsigned head=0, size=0;

    void Clear() {last_content=0;prior=0;head=0;size=0;}
    void Add(uint64_t content,int64_t at,float step=0) {
        if(!content || content<=last_content || !frequency || at<=prior)return;
        if(prior) {
            const float ms=float((at-prior)*1000.0/frequency);
            ring[head]={at,ms,std::max(ms,step)};
            head=(head+1)%cap;
            size=std::min(cap,size+1);
        }
        last_content=content;prior=at;
    }
    Sample Age(unsigned i) const { return ring[(head+cap-1-i)%cap]; }
    View Read(int64_t now) const {
        View v{};
        if(!frequency||!size)return v;
        float scratch[cap]; double sum=0;
        for(unsigned i=0;i<size;++i) {
            const Sample s=Age(i);
            if(now-s.at>frequency)break;
            scratch[v.n++]=s.seen;sum+=s.ms;
        }
        if(!v.n||sum<=0)return v;
        // Count completions across measured time. Include any still-open
        // interval since the latest completion, so repeated pictures cannot
        // leave a previous high rate stuck on screen.
        const double since=std::max<int64_t>(0,now-prior)*1000.0/frequency;
        if(v.n<4||sum<50)return View{};
        v.fps=float(v.n*1000.0/(sum+since));
        v.avg_ms=float(sum/v.n);
        const unsigned kth=(95*v.n+99)/100-1;
        std::nth_element(scratch,scratch+kth,scratch+v.n);
        v.p95_ms=scratch[kth];
        return v;
    }
};

inline const uint8_t* Glyph(char c) {
    static const struct { char c; uint8_t rows[7]; } font[] = {
        {'0',{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}}, {'1',{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
        {'2',{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}}, {'3',{0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}},
        {'4',{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}}, {'5',{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
        {'6',{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}}, {'7',{0x1F,0x01,0x02,0x04,0x08,0x08,0x08}},
        {'8',{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}}, {'9',{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
        {'.',{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}}, {'%',{0x18,0x19,0x02,0x04,0x08,0x13,0x03}},
        {'-',{0x00,0x00,0x00,0x1F,0x00,0x00,0x00}}, {' ',{0,0,0,0,0,0,0}},
        {'A',{0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}}, {'D',{0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}},
        {'C',{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}}, {'G',{0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}},
        {'N',{0x11,0x19,0x15,0x13,0x11,0x11,0x11}}, {'R',{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
        {'E',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}}, {'F',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
        {'M',{0x11,0x1B,0x15,0x15,0x11,0x11,0x11}}, {'P',{0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
        {'S',{0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}}, {'X',{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
    };
    for (const auto& g : font) if (g.c == c) return g.rows;
    return font[13].rows;   // space
}



// Single fixed premultiplied RGBA texture, no allocations/font mutations
// per frame. Only a 92x50 pixel update four times a second.
struct Panel {
    static constexpr int width=92,height=50;
    std::array<uint8_t,width*height*4> rgba{};
    int64_t made_at=0; uint32_t made_last=0; float game_fps=0;
    void Fill(int x,int y,int w,int h,uint32_t rgb,unsigned a=255) {
        if(w<=0||h<=0)return;
        const unsigned src[3]={((rgb>>16)&255)*a/255,((rgb>>8)&255)*a/255,(rgb&255)*a/255};
        const unsigned rest=255-a;
        for(int yy=std::max(0,y);yy<std::min(y+h,height);++yy)for(int xx=std::max(0,x);xx<std::min(x+w,width);++xx) {
            auto* p=&rgba[(yy*width+xx)*4];
            for(unsigned k=0;k<3;++k)p[k]=uint8_t(src[k]+p[k]*rest/255);
            p[3]=uint8_t(a+p[3]*rest/255);
        }
    }
    void Text(const char* str,int x,int y,int s,uint32_t rgb) {
        for(;*str;++str,x+=6*s){
            const auto* lines=Glyph(*str);
            for(int iy=0;iy<7;++iy)for(int ix=0;ix<5;++ix)if(lines[iy]&(0x10>>ix))
                Fill(x+ix*s,y+iy*s,s,s,rgb);
        }
    }
    static uint32_t Mark(float ms,float target) {
        return ms<=1.25f*target?0xA5EE79:ms<=2*target?0xF0A032:0xEA5858;
    }
    void Draw(const History& hist,int64_t now,unsigned target_rate) {
        rgba.fill(0);
        constexpr auto border=0x7A5AAAu, dark=0x180E24u, green=0xB6F083u, lilac=0xCBB9EAu;
        for(int i=0;i<height;++i) {
            const int edge=i==0?7:i==1?4:i==2?3:i<=4?2:i<=7?1:0;
            if(i==0||i==height-1)Fill(edge,i,width-2*edge,1,border,230);
            else {
                Fill(edge,i,1,1,border,230);Fill(width-edge-1,i,1,1,border,230);
                Fill(edge+1,i,width-2*edge-2,1,dark,217);
            }
        }
        static constexpr const char* ghost[9]={"..#####..",".#######.","##..#..##","##..#..##","#########","###...###","#########","#########","#.##.##.#"};
        for(int iy=0;iy<9;++iy)for(int ix=0;ix<9;++ix)if(ghost[iy][ix]=='#')Fill(5+ix,7+iy,1,1,0xE1F5D7,245);
        const auto v=hist.Read(now);
        char txt[16];
        if(v.n)std::snprintf(txt,sizeof txt,"%.0f",std::min(999.f,v.fps));
        else std::snprintf(txt,sizeof txt,"--");
        Text(txt,18,4,2,green);
        Text("SCREEN",55,9,1,lilac);   // new pictures shown; the monitor caps this
        const float target=1000.f/std::max(1u,target_rate);
        const uint32_t made=game_frames.load(std::memory_order_relaxed);
        if(!made_at || now<made_at){made_at=now;made_last=made;}
        else if((now-made_at)*2>=hist.frequency && hist.frequency){
            game_fps=float(double(made-made_last)*hist.frequency/(now-made_at));made_at=now;made_last=made;
        }
        if(game_fps>0)std::snprintf(txt,sizeof txt,"GAME %.0f",std::min(999.f,game_fps));
        else std::snprintf(txt,sizeof txt,"GAME --");
        Text(txt,5,22,1,green);
        if(v.n)std::snprintf(txt,sizeof txt,v.p95_ms>=100?"%.0f":"%.1f",std::min(999.f,v.p95_ms));
        else std::snprintf(txt,sizeof txt,"--");
        Text(txt,width-6*int(std::strlen(txt))-4,22,1,Mark(v.p95_ms,target));
        constexpr int x0=5,y0=34,w=width-10,h=12;
        Fill(x0,y0,w,h,0x0A0612,165);
        for(unsigned i=0;i<hist.size && i<unsigned(w);++i) {
            const auto s=hist.Age(i);
            if(!v.n||now-s.at>5*hist.frequency)break;   // one bar a frame: the full width is 1.4 s at 60 FPS, 2.7 s at 30
            const int bar=std::max(1,int(std::min(1.f,s.seen/(2*target))*h));
            Fill(x0+w-1-int(i),y0+h-bar,1,bar,Mark(s.seen,target),230);
        }
        for(int x=x0;x<x0+w;x+=3)Fill(x,y0+h/2,1,1,lilac,165);
    }
};
} // namespace perfpanel