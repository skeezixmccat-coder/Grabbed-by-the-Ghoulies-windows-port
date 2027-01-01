// SPDX-License-Identifier: GPL-2.0-only
#include "../runtime/perf_panel.hpp"
#include <cassert>
#include <cmath>
using namespace perfpanel;
int main(){
    {   // on time, but the game moved two frames' worth in every other picture: that has to show
        perfpanel::History e{},u{}; e.frequency=u.frequency=1000000;
        for(unsigned i=1;i<=120;++i){ e.Add(i,1000000+i*16683,16.683f); u.Add(i,1000000+i*16683,i%2?33.37f:0.f); }
        const auto a=e.Read(1000000+120*16683), b=u.Read(1000000+120*16683);
        if(a.p95_ms>17||b.p95_ms<33||std::abs(a.fps-b.fps)>.01f||b.fps<59.5f){std::printf("uneven movement not shown: %.1f %.1f, %.1f fps\n",a.p95_ms,b.p95_ms,b.fps);return 1;}
        std::puts("uneven movement shows while the rate stays 60");
    }

    History h; h.frequency=1000000;
    assert(h.Read(0).n==0);
    for(unsigned i=1;i<=110;++i)h.Add(i,1000000+i*10000);
    auto stable=h.Read(2100000);
    assert(stable.n>=99 && std::fabs(stable.fps-100.f)<0.001f && stable.p95_ms==10.f);
    auto count=h.size;
    h.Add(110,2130000); // repaint/repeated content
    assert(h.size==count);
    assert(h.Read(2300000).fps<85.f); // an in-flight stall cannot still show 100
    assert(h.Read(3200001).n==0);
    h.Clear();assert(h.size==0 && h.Read(2100000).n==0);
    int64_t t=1000000;
    for(unsigned i=1;i<=85;++i){ t+=(i%8==0?19000:8200);h.Add(i,t); }
    const View sampled=h.Read(t);
    assert(sampled.n==84 && sampled.fps<110.f && sampled.p95_ms==19.f && sampled.avg_ms>9.f);
    Panel p;p.Draw(h,t,120);
    assert(p.rgba[3]==0);
    for(unsigned i=0;i<p.rgba.size();i+=4)for(unsigned c=0;c<3;++c)assert(p.rgba[i+c]<=p.rgba[i+3]);
    assert(Panel::width<=92 && Panel::height<=50);
    assert(Panel::Mark(sampled.p95_ms,1000.f/120.f)==0xEA5858u);
    // The graph fills its whole width at every usual rate, and is empty once pictures stop.
    auto columns=[](const Panel& q){int k=0;for(int x=5;x<Panel::width-5;++x)k+=q.rgba[(45*Panel::width+x)*4+1]>60;return k;};
    for(unsigned rate:{20u,30u,60u,90u,144u,240u}){
        History g;g.frequency=1000000;int64_t at=1000000;
        for(unsigned i=1;i<=500;++i){at+=1000000/rate;g.Add(i,at);}
        Panel q;q.Draw(g,at,rate);std::printf("%u FPS: %d of %d columns\n",rate,columns(q),Panel::width-10);assert(columns(q)==Panel::width-10);
        q.Draw(g,at+1100000,rate);assert(columns(q)==0);
    }
    std::printf("perf panel: 100fps steady; repeated content ignored; stalls lower rate; p95 detects 19ms tails; compact premultiplied tile\n");
}
