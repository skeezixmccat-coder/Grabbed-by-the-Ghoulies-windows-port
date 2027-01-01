// SPDX-License-Identifier: GPL-2.0-only
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

internal sealed partial class Telly : Form {
    public readonly Art A=new Art();
    public readonly Session D;
    public bool Ready,Checking,KeysShown,Busy;
    public string Page="home",Detail="",Notice="",DefaultTip="",Hint="";
    string caption=About.Name+"   |   Unofficial fan project";
    int generation;
    bool finding,building;
    readonly Timer poll=new Timer{Interval=2000};
    readonly ToolTip tips=new ToolTip{AutoPopDelay=10000,InitialDelay=700,ReshowDelay=360};
    int ox,oy;
    float scale;
    long stamp;
    Bitmap ground;
    ActionBox info;
    Settings S {get{return D.S;}}
    List<ActionBox> items=new List<ActionBox>();
    public Telly(Session session) {
        D=session;
        if(D.TestProfile)caption+="   •   test-run saves";
        AutoScaleMode=AutoScaleMode.None;DoubleBuffered=true;ResizeRedraw=true;
        BackColor=Color.FromArgb(23,17,30);
        Icon=new Icon(Path.Combine(A.Dir,"Telly.ico"));
        StartPosition=FormStartPosition.CenterScreen;
        var work=Screen.PrimaryScreen.WorkingArea;
        int w=Math.Min(1536,Math.Min(work.Width-60,(work.Height-90)*16/9));
        MinimumSize=SizeFromClientSize(new Size(Math.Min(960,w),Math.Min(540,w*9/16)));
        ClientSize=new Size(w,w*9/16);
        Shown+=async delegate {
            if(Newcomer)StartSetup();else Navigate("home");
            CheckDisc();
            poll.Start();
            if(!File.Exists(S.IsoPath))await Find(false);
        };
        poll.Tick+=delegate{RefreshFiles();};
        FormClosing+=delegate(object sender,FormClosingEventArgs e){
            if(Busy){e.Cancel=true;Say("Close the game window before closing the launcher.");return;}
            if(D.Dirty&&MessageBox.Show(this,"Discard your unapplied changes?",About.Name,MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)e.Cancel=true;
        };
    }
    protected override void Dispose(bool disposing){
        if(disposing){poll.Dispose();tips.Dispose();if(ground!=null)ground.Dispose();A.Dispose();}
        base.Dispose(disposing);
    }
    public void Guard(Action a){try{a();}catch(Exception ex){Fail(ex);}}
    void Fail(Exception ex){
        Say("Check settings");
        MessageBox.Show(this,ex.Message,About.Name,MessageBoxButtons.OK,MessageBoxIcon.Warning);
    }
    void Say(string s){
        Notice=s;RefreshTitle();if(info!=null)info.Invalidate();
        if(Busy&&Controls["play"]!=null)Controls["play"].Invalidate();
    }
    void RefreshTitle(){
        string status=D.Stale?"Changes on disk — Revert to reload":Busy?Notice:D.Dirty?"Unapplied changes":D.Pending?"F10 choices pending — Apply to keep":Notice;
        Text=caption+(String.IsNullOrEmpty(status)?"":"   —   "+status);
    }
    long DiscStamp(){try{var f=new FileInfo(S.IsoPath);return f.Exists?f.Length^f.LastWriteTimeUtc.Ticks:0;}catch{return 0;}}
    void RefreshFiles(){
        if(Busy||building||IsDisposed)return;
        try{
            if(D.Changed()){
                if(D.Dirty){D.Stale=true;RefreshTitle();}
                else {D.Load();Navigate(Page);CheckDisc();Say("Settings refreshed");}
            }else if(stamp!=DiscStamp())CheckDisc();
            var rate=Controls["FrameRate"];if(rate!=null)rate.Invalidate();
        }catch(IOException){}catch(Exception){D.Stale=true;RefreshTitle();}
    }
    public async void CheckDisc(){
        int id=++generation;stamp=DiscStamp();
        string path=S.IsoPath,language=S.GameLanguage;
        Checking=stamp!=0;Ready=false;
        Detail=Checking?"Checking disc contents…":String.IsNullOrWhiteSpace(path)?"Choose your USA Xbox disc image.":"Image not found. Browse to your ISO.";
        DiscState();
        if(!Checking)return;
        try{
            await Task.Delay(245);if(id!=generation||IsDisposed)return;
            var result=await Task.Run(()=>Session.Inspect(path,language));
            if(id!=generation||IsDisposed)return;
            Ready=result.Supported;Detail=(Ready?"USA release verified. ":"Unsupported. ")+result.Message;
        }catch(Exception ex){if(id!=generation||IsDisposed)return;Detail=ex.Message;}
        Checking=false;DiscState();
    }
    void DiscState(){
        if(Page=="disc"){Redraw();if(info!=null)info.Invalidate();}
        var c=Controls["ready"];
        if(c!=null){c.AccessibleName=Detail;Invalidate(true);tips.SetToolTip(c,Detail+"\n"+S.IsoPath);}
    }
    async Task Find(bool manual){
        if(finding||Busy)return;
        finding=true;int id=generation;Say("Searching for a supported ISO…");
        try{
            string p=await Task.Run(()=>DiscInfo.Find(DiscInfo.LikelyFolders(D.Root)));
            if(IsDisposed||Busy||generation!=id)return;
            if(p!=null){
                S.IsoPath=p;
                if(Page=="disc")Navigate("disc");
                CheckDisc();Say("Found ISO");
            } else {
                Say("Choose an ISO in Disc setup");
                if(manual)MessageBox.Show(this,"No supported disc image found nearby. Choose Browse to select one.","Disc setup");
            }
        }catch(Exception e){if(!IsDisposed)Fail(e);}
        finally{finding=false;}
    }
    public IEnumerable<ActionBox> Around(ActionBox c){return items.Where(o=>o!=c&&o.SpriteKey!=""&&o.Bounds.IntersectsWith(c.Bounds));}
    public void Pointed(ActionBox c){if(c.Info)return; Hint=c.Tip;if(info!=null&&!info.IsDisposed)info.Invalidate();}
    public void MoveFrom(ActionBox b,Keys key){
        var r=b.Box;
        bool horiz=key==Keys.Left||key==Keys.Right;
        int sign=key==Keys.Left||key==Keys.Up?-1:1;
        double best=double.MaxValue;ActionBox next=null;
        foreach(var a in items){
            if(a==b||!a.TabStop)continue;
            float x=a.Box.X-r.X+(a.Box.Width-r.Width)*.5f,y=a.Box.Y-r.Y+(a.Box.Height-r.Height)*.5f;
            float direct=sign*(horiz?x:y),other=Math.Abs(horiz?y:x);
            if(direct<30)continue;
            double d=direct+other*2;
            if(d<best){best=d;next=a;}
        }
        if(next!=null)next.Focus();else SelectNextControl(b,sign>0,true,true,true);
    }
    protected override bool ProcessCmdKey(ref Message msg,Keys key){
        KeysShown=true;
        if(Busy&&key!=(Keys.Alt|Keys.F4))return true;
        if(key==Keys.Escape&&Page!="home"){Navigate(Page=="keys"?keysFrom:"home");return true;}
        if(key==(Keys.Control|Keys.S)){Guard(Save);return true;}
        if(key==(Keys.Control|Keys.Enter)){Play();return true;}
        if(key==Keys.F5){Revert();return true;}
        if(key==Keys.Tab||key==(Keys.Tab|Keys.Shift))Invalidate(true);
        return base.ProcessCmdKey(ref msg,key);
    }
    void Revert(){
        if(D.Dirty&&MessageBox.Show(this,"Undo the changes you have not applied?","Revert",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        Guard(delegate{D.Load();Navigate(Page);CheckDisc();Say("Reloaded");});
    }
    // Every row of a page carries the name of its setting. IsoPath and the language are left alone.
    void ResetPage(){
        var d=Defaults();
        foreach(var b in items){
            var f=typeof(Settings).GetField(b.Name);if(f==null||b.ReadValue==null)continue;
            f.SetValue(S,f.GetValue(d));b.AccessibleName=b.Label+", "+b.ReadValue();b.Invalidate();
        }
        Say(D.Dirty?"Defaults set — Apply to keep":"");
    }
    void Save(){
        if(Busy)return;
        if(!Ready&&S.IsoPath.Length>0){
            var check=Session.Inspect(S.IsoPath,S.GameLanguage);
            if(!check.Supported){Navigate("disc");throw new InvalidDataException(check.Message);}
        }
        D.Apply();Say("Settings applied");
    }
    async void Play(){
        if(Busy)return;
        try {
            string since=LaunchCore.RunningGame(D.Root);
            if(since!=null&&MessageBox.Show(this,"This copy of the game is still running (started at "+since+"). A second copy would use the same saves. Start anyway?","Game already running",MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
            if(!Ready&&!Checking){Navigate("disc");Say("Choose a supported disc image");return;}
            Busy=true;
            foreach(Control c in Controls)c.Enabled=false;
            Invalidate(true);
            await D.Play(Say);
            Notice="Game closed";
        }catch(Exception ex){Fail(ex);}
        finally{
            if(Busy){Busy=false;Navigate("home");CheckDisc();RefreshTitle();}
        }
    }
    public void Navigate(string name) {
        if(Busy)return;
        building=true;waiting=null;SuspendLayout();tips.RemoveAll();Page=name;
        info=null;Hint=DefaultTip="";Notice="";
        foreach(var c in Controls.Cast<Control>().ToArray())c.Dispose();
        items.Clear();
        if(Page=="home"){
            ImageButton("play","Play",Play,"Save settings and start the game. Ctrl + Enter",false);
            ImageButton("ready","Check disc",()=>Navigate("disc"),Detail,false);
            foreach(var p in Pages)ImageButton(p,Title(p),()=>Navigate(p),"Open "+Title(p),false);
            tips.SetToolTip(Controls["ready"],Detail+"\n"+S.IsoPath);
        }else if(Page.StartsWith("setup")){
            MakeSetup();
        }else{
            foreach(var p in Pages)ImageButton(p,Title(p),()=>Navigate(p),"Open "+Title(p),true);
            MakePage();
            HintLine();
            Foot("back","‹  Back",184,254,()=>Navigate(Page=="keys"?keysFrom:"home"),"Go back with edits staged. Esc");
            if(Page!="disc")Foot("resettodefault","Reset to default",436,322,()=>{if(Page=="keys")ResetKeys();else ResetPage();},"Put everything on this page back to its default. Nothing is saved until you choose Apply or Play.");
            Foot("revert","Revert",768,238,Revert,"Undo the changes you have not applied yet. F5");
            Foot("apply","Apply",1012,322,Save,"Save your settings without starting the game. Ctrl + S");
            PlayCorner();
        }
        building=false;LayoutScene();ResumeLayout(false);
        var initial=items.FirstOrDefault(a=>!a.Tab&&!a.Info&&!a.Footer);
        if(initial!=null)initial.Focus();
        Hint="";
        RefreshTitle();Invalidate(true);
    }
    void HintLine(){
        info=Add("hint","",224,753,1466,70,"",null);
        info.Info=true;info.Enabled=false;info.TabStop=false;info.Cursor=Cursors.Default;
    }
    void PlayCorner(){
        var play=Add("play","Play",1374,881,378,143,"Apply and play. Ctrl + Enter",Play);
        play.SpriteKey="play";play.Sprite=new Rectangle(1398,898,330,108);
    }
    static string[] Pages={"disc","graphics","audio","controls","advanced"};
    static string Title(string name){return name=="disc"?"Disc setup":Char.ToUpper(name[0])+name.Substring(1);}
    ActionBox Add(string id,string name,int x,int y,int w,int h,string tip,Action act){
        var c=new ActionBox(this,id,name,new Rectangle(x,y,w,h),tip);
        c.DoIt=act;c.TabIndex=Controls.Count;c.AccessibleDescription=tip;
        items.Add(c);Controls.Add(c);return c;
    }
    void Foot(string id,string text,int x,int w,Action act,string tip){
        Add(id,text,x,897,w,107,tip,act).Footer=true;
    }
    void ImageButton(string id,string label,Action action,string tip,bool tab){
        var s=A.Spots[id];Rectangle r=s;
        if(tab){
            int i=Array.IndexOf(Pages,id);
            int[] x={155,485,807,1076,1423,1770};
            r=new Rectangle(x[i],14,x[i+1]-x[i]-5,131);
        }else {
            r.Inflate(24,22);
            if(id=="ready")r=new Rectangle(222,827,364,89);
            if(id=="disc")r=new Rectangle(597,815,364,113);
        }
        var c=Add(id,label,r.X,r.Y,r.Width,r.Height,tip,action);
        c.SpriteKey=id;c.Tab=tab;c.Sprite=s;c.Chosen=tab&&id==(Page=="keys"?"controls":Page);
        if(!tab&&id=="play")tips.SetToolTip(c,tip);
    }
    protected override void OnResize(EventArgs e){
        base.OnResize(e);if(D!=null&&!building&&WindowState!=FormWindowState.Minimized)LayoutScene();
    }
    Rectangle BoundsFor(Rectangle r){
        return new Rectangle(ox+(int)Math.Round(r.X*scale),oy+(int)Math.Round(r.Y*scale),Math.Max(1,(int)Math.Round(r.Width*scale)),Math.Max(1,(int)Math.Round(r.Height*scale)));
    }
    void LayoutScene(){
        scale=Math.Min(ClientSize.Width/1920f,ClientSize.Height/1080f);
        if(scale<=0)return;
        ox=(ClientSize.Width-(int)(1920*scale))/2;oy=(ClientSize.Height-(int)(1080*scale))/2;
        Redraw();
        foreach(var a in items)a.Bounds=BoundsFor(a.Box);
        var iso=Controls["IsoPath"] as TextBox;
        if(iso!=null){
            iso.Font=new Font("Segoe UI",Math.Max(14,27*scale),FontStyle.Regular,GraphicsUnit.Pixel);
            iso.Bounds=BoundsFor(new Rectangle(235,319,1003,53));
        }
    }
    public void Behind(Graphics g,Rectangle r){
        if(ground!=null)g.DrawImage(ground,new Rectangle(0,0,r.Width,r.Height),r,GraphicsUnit.Pixel);
        else g.Clear(BackColor);
    }
    protected override void OnPaintBackground(PaintEventArgs e){if(ground==null)e.Graphics.Clear(BackColor);else Behind(e.Graphics,ClientRectangle);}
    void Redraw(){
        if(ClientSize.Width<=0||ClientSize.Height<=0||building)return;
        if(ground!=null)ground.Dispose();
        ground=new Bitmap(ClientSize.Width,ClientSize.Height,PixelFormat.Format32bppPArgb);
        using(var g=Graphics.FromImage(ground)){
            g.Clear(BackColor);Art.Setup(g);g.TranslateTransform(ox,oy);g.ScaleTransform(scale,scale);
            g.DrawImage(A[Page=="home"?"home":"slate"],0,0,1920,1080);
            if(Page=="home"){
                var line=A.Spots["divider"];g.DrawImage(A["divider"],line);
            }else DrawPage(g);
        }
        Invalidate(true);
    }
    public void DrawHint(Graphics g,float w,float h){
        string txt=D.Stale?"The settings changed on disk. Choose Revert to reload them before saving.":Busy?Notice:Hint!=""?Hint:DefaultTip;
        Art.Txt(g,txt,new RectangleF(6,0,w-12,h),25,Art.Muted,false,false,false,true);
    }
}
