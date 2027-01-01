// SPDX-License-Identifier: GPL-2.0-only
#include "../runtime/keys.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace keys;
static void Need(bool ok,const char* what){if(!ok){std::printf("FAIL %s\n",what);std::exit(1);}}
static bool Same(const Pad& a,const Pad& b){return !std::memcmp(&a,&b,sizeof a);}
// The mapping of 1.0.1, copied unchanged: the original keys must keep giving exactly this.
template<class D> static Pad Before(D down){
    Pad p{};
    p.buttons=uint16_t((down(0x0D)?0x10:0)|(down(0x09)?0x20:0)|(down(0x20)?0x1000:0)|(down(0x08)?0x2000:0)|(down('E')?0x4000:0)|(down('Q')?0x8000:0)|
        (down('T')?1:0)|(down('G')?2:0)|(down('F')?4:0)|(down('H')?8:0)|(down('R')?0x100:0)|(down('V')?0x200:0));
    p.lx=int16_t((down('D')-down('A'))*32767);p.ly=int16_t((down('W')-down('S'))*32767);
    p.rx=int16_t((down(0x27)-down(0x25))*32767);p.ry=int16_t((down(0x26)-down(0x28))*32767);
    p.left_trigger=down('Z')?255:0;p.right_trigger=down('C')?255:0;return p;
}
int main(int argc,char** argv){
    int k[Count];std::memcpy(k,kOriginal,sizeof k);
    unsigned pairs=0;
    for(int a=0;a<256;++a)for(int b=a;b<256;++b){auto d=[&](int v){return v==a||v==b;};Need(Same(Read(k,d),Before(d)),"original keys differ from 1.0.1");++pairs;}
    std::printf("PASS original keys as in 1.0.1, %u keys and pairs\n",pairs);
    // Another layout: each new key does what the original key of that action did, and the old key nothing.
    std::string text;int own[Count];for(int i=0;i<Count;++i){own[i]=i<3?(i==2?4:i+1):0x60+i;if(own[i]>=0x70)own[i]=0xBA+i-16;text+=(i?",":"")+std::to_string(own[i]);}
    int got[Count];Need(Parse(text.c_str(),got)&&!std::memcmp(got,own,sizeof own),"a full list");
    for(int i=0;i<Count;++i){auto now=[&](int v){return v==own[i];};auto was=[&](int v){return v==kOriginal[i];};
        Need(!Same(Read(got,now),Pad{})&&Same(Read(got,now),Before(was)),"changed key");Need(Same(Read(got,was),Pad{}),"the old key still works");}
    Need(Uses(got,1)&&!Uses(kOriginal,1),"mouse button in use");
    std::printf("PASS all %d actions on other keys and mouse buttons\n",int(Count));
    const std::string good=text;
    for(const std::string bad:{std::string(),std::string("87"),good+",9",good+",",","+good,good.substr(0,good.size()-2),std::string("27")+good.substr(1),std::string("121")+good.substr(1),
        std::string("2")+good.substr(1),std::string("x")+good.substr(1),std::string("-1")+good.substr(1),std::string("0")+good.substr(1),std::string("255")+good.substr(1),std::string("99999999999")+good.substr(1),std::string("00087")+good.substr(1)}){
        int keep[Count];std::memcpy(keep,kOriginal,sizeof keep);if(Parse(bad.c_str(),keep)){std::printf("%s\n",bad.c_str());Need(false,"a bad list was taken");}
        Need(!std::memcmp(keep,kOriginal,sizeof keep),"a bad list changed keys");}
    std::printf("PASS damaged lists keep the original keys\n");
    if(argc>1){Need(Parse(argv[1],got),"the launcher's list");std::printf("PASS list from the launcher\n");}
}
