// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// Which key plays which part of the controller. GH_KEYS holds one Windows key code for each
// Action, in this order; anything else than a complete, valid list leaves the original keys.
// telly-launcher/src/Keys.cs has the same order.
#pragma once

#include <cstdint>
#include <cstring>

namespace keys {
enum Action {WalkUp,WalkDown,WalkLeft,WalkRight,HitUp,HitDown,HitLeft,HitRight,CameraLeft,CameraRight,Pause,
    A,B,X,Y,White,Black,Back,PadUp,PadDown,PadLeft,PadRight,Count};
//                               W    S    A    D    up   down left right Z    C    Enter Space Backsp E    Q    R    V    Tab T    G    F    H
constexpr int kOriginal[Count]={0x57,0x53,0x41,0x44,0x26,0x28,0x25,0x27,0x5A,0x43,0x0D,0x20,0x08,0x45,0x51,0x52,0x56,0x09,0x54,0x47,0x46,0x48};
struct Pad { uint16_t buttons; uint8_t left_trigger,right_trigger; int16_t lx,ly,rx,ry; };   // same bits as Windows' controllers

// Esc, F1 to F24, Alt and the Windows keys belong to the game window and to Windows.
constexpr bool Usable(int k) {
    return k>0 && k<255 && k!=0x03 && k!=0x1B && !(k>=0x70&&k<=0x87) && k!=0x12 && k!=0xA4 && k!=0xA5 && k!=0x5B && k!=0x5C && k!=0x5D && k!=0x2C && k!=0xE5;
}
inline bool Parse(const char* text,int (&out)[Count]) {
    int found[Count]{},n=0;
    for(const char* p=text;;) {
        int value=0,digits=0;
        for(;*p>='0'&&*p<='9'&&digits<4;++p,++digits) value=value*10+(*p-'0');
        if(!digits||digits>3||n==Count||!Usable(value)) return false;
        for(int i=0;i<n;++i) if(found[i]==value) return false;   // one key, one action
        found[n++]=value;
        if(!*p) break;
        if(*p++!=',') return false;
    }
    if(n!=Count) return false;
    std::memcpy(out,found,sizeof found); return true;
}
template<class Down> Pad Read(const int (&k)[Count],Down down) {
    const auto on=[&](Action a){return down(k[a])?1:0;};
    Pad p{};
    p.buttons=uint16_t(on(PadUp)*1|on(PadDown)*2|on(PadLeft)*4|on(PadRight)*8|on(Pause)*0x10|on(Back)*0x20|
        on(White)*0x100|on(Black)*0x200|on(A)*0x1000|on(B)*0x2000|on(X)*0x4000|on(Y)*0x8000);
    p.left_trigger=uint8_t(on(CameraLeft)*255); p.right_trigger=uint8_t(on(CameraRight)*255);
    p.lx=int16_t((on(WalkRight)-on(WalkLeft))*32767); p.ly=int16_t((on(WalkUp)-on(WalkDown))*32767);
    p.rx=int16_t((on(HitRight)-on(HitLeft))*32767); p.ry=int16_t((on(HitUp)-on(HitDown))*32767);
    return p;
}
inline bool Uses(const int (&k)[Count],int key) { for(int v:k) if(v==key) return true; return false; }
} // namespace keys
