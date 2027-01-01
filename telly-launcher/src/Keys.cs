// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// The keyboard and mouse buttons that play the game. native/runtime/keys.hpp has the same order.
using System;
using System.Drawing;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;

public static class KeyMap {
    public const int WalkUp=0,WalkDown=1,WalkLeft=2,WalkRight=3,HitUp=4,HitDown=5,HitLeft=6,HitRight=7,CameraLeft=8,CameraRight=9,Pause=10,
        A=11,B=12,X=13,Y=14,White=15,Black=16,Back=17,PadUp=18,PadDown=19,PadLeft=20,PadRight=21;
    public static readonly string[] Actions={"Walk up","Walk down","Walk left","Walk right","Attack up","Attack down","Attack left","Attack right","Camera, left trigger","Camera, right trigger","Pause",
        "A  –  grab, open, continue","B  –  drop a weapon","X","Y","White","Black","Back","D-pad up","D-pad down","D-pad left","D-pad right"};
    static readonly int[] original={0x57,0x53,0x41,0x44,0x26,0x28,0x25,0x27,0x5A,0x43,0x0D,0x20,0x08,0x45,0x51,0x52,0x56,0x09,0x54,0x47,0x46,0x48};
    public static int[] Original{get{return (int[])original.Clone();}}
    // Esc, F1 to F24, Alt and the Windows keys belong to the game window and to Windows.
    public static bool Usable(int k){return k>0&&k<255&&k!=0x03&&k!=0x1B&&!(k>=0x70&&k<=0x87)&&k!=0x12&&k!=0xA4&&k!=0xA5&&k!=0x5B&&k!=0x5C&&k!=0x5D&&k!=0x2C&&k!=0xE5;}
    // What a settings file says, or the original keys when it says nothing or is damaged.
    public static int[] Read(string text){
        if(String.IsNullOrEmpty(text))return Original;
        var keys=text.Split(',').Select(p=>{int v;return p.Length<=3&&p.All(c=>c>='0'&&c<='9')&&Int32.TryParse(p,out v)?v:0;}).ToArray();
        return keys.Length==original.Length&&keys.All(Usable)&&keys.Distinct().Count()==keys.Length?keys:Original;
    }
    // Empty stands for the original keys, so nothing is stored or passed on for them.
    public static string Write(int[] keys){return keys.SequenceEqual(original)?"":String.Join(",",keys);}
    [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code,uint kind);
    public static string Name(int k){
        switch(k){
            case 1:return "Left click";case 2:return "Right click";case 4:return "Middle click";case 5:return "Mouse 4";case 6:return "Mouse 5";
            case 8:return "Backspace";case 9:return "Tab";case 0x0D:return "Enter";case 0x10:return "Shift";case 0x11:return "Ctrl";case 0x13:return "Pause key";case 0x14:return "Caps Lock";case 0x20:return "Space";
            case 0x21:return "Page Up";case 0x22:return "Page Down";case 0x23:return "End";case 0x24:return "Home";case 0x25:return "←";case 0x26:return "↑";case 0x27:return "→";case 0x28:return "↓";
            case 0x2D:return "Insert";case 0x2E:return "Delete";case 0x6A:return "Num *";case 0x6B:return "Num +";case 0x6D:return "Num -";case 0x6E:return "Num .";case 0x6F:return "Num /";case 0x90:return "Num Lock";case 0x91:return "Scroll Lock";
        }
        if(k>=0x60&&k<=0x69)return "Num "+(k-0x60);
        if(k>=0x30&&k<=0x39||k>=0x41&&k<=0x5A)return ((char)k).ToString();
        uint c=MapVirtualKey((uint)k,2)&0x7fff;   // the sign on this keyboard, such as Ö or ;
        return c>32?Char.ToUpper((char)c).ToString():"Key "+k;
    }
    public static string Names(string text,params int[] actions){
        var keys=Read(text);
        if(actions.Length==4&&actions.Select(a=>keys[a]).SequenceEqual(new[]{0x26,0x28,0x25,0x27}))return "Arrow keys";
        var order=actions.Length==4?new[]{actions[0],actions[2],actions[1],actions[3]}:actions;   // W A S D
        string all=String.Join(actions.Length==4?"  ":"  /  ",order.Select(a=>Name(keys[a])));
        return actions.Length==4&&all.Length>24?"Your own keys":all;
    }
}

internal sealed partial class Telly {
    ActionBox waiting;string keysFrom="controls";
    public bool Waiting{get{return waiting!=null;}}
    public bool WaitingFor(ActionBox b){return waiting!=null&&waiting==b;}
    void OpenKeys(){keysFrom=Page;Navigate("keys");}
    void MakeKeys(){
        DefaultTip="Choose an action, then press the key or mouse button you want. Controllers are not affected.";
        for(int i=0;i<KeyMap.Actions.Length;i++){
            int n=i;var b=Add("key"+i,KeyMap.Actions[i],i<11?222:982,264+43*(i%11),715,43,"Click or press Enter, then press the key or mouse button you want. Esc keeps the old one.",null);
            b.KeyRow=true;b.ReadValue=()=>KeyMap.Name(KeyMap.Read(S.Keys)[n]);b.AccessibleName=b.Label+", "+b.ReadValue();
            b.DoIt=()=>{waiting=b;Hint="Press the key for \""+b.Label+"\", or click a mouse button right here. Esc keeps the old one.";b.Invalidate();info.Invalidate();};
        }
    }
    public void StopWaiting(){
        var b=waiting;waiting=null;if(b==null||b.IsDisposed)return;
        Hint="";b.Invalidate();if(info!=null)info.Invalidate();
    }
    // The key goes to the action that waits. If another action had it, the two swap.
    public void TakeKey(int code){
        var b=waiting;if(b==null)return;
        if(code==0x1B){StopWaiting();return;}
        if(!KeyMap.Usable(code)){Hint="That key is needed by Windows or the game window. Please press another one.";info.Invalidate();return;}
        var keys=KeyMap.Read(S.Keys);int at=Int32.Parse(b.Name.Substring(3)),other=Array.IndexOf(keys,code),old=keys[at];
        keys[at]=code;if(other>=0&&other!=at)keys[other]=old;
        S.Keys=KeyMap.Write(keys);StopWaiting();
        foreach(var o in items)if(o.KeyRow){o.AccessibleName=o.Label+", "+o.ReadValue();o.Invalidate();}
        Say("");Hint=other>=0&&other!=at?"\""+KeyMap.Actions[other]+"\" had that key and now uses "+KeyMap.Name(old)+".":"";info.Invalidate();
    }
    public static int MouseCode(MouseButtons b){return b==MouseButtons.Left?1:b==MouseButtons.Right?2:b==MouseButtons.Middle?4:b==MouseButtons.XButton1?5:b==MouseButtons.XButton2?6:0;}
    protected override void OnMouseDown(MouseEventArgs e){
        base.OnMouseDown(e);
        if(e.Button==MouseButtons.Left)StopWaiting();else if(Waiting)TakeKey(MouseCode(e.Button));
    }
    protected override void OnDeactivate(EventArgs e){base.OnDeactivate(e);StopWaiting();}
    void ResetKeys(){
        StopWaiting();S.Keys="";foreach(var o in items)if(o.KeyRow){o.AccessibleName=o.Label+", "+o.ReadValue();o.Invalidate();}
        Say(D.Dirty?"Defaults set — Apply to keep":"");
    }
}
