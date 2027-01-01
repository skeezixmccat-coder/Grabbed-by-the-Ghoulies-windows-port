// SPDX-License-Identifier: GPL-2.0-only
using System;
using System.IO;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Windows.Forms;
using System.Collections.Generic;

internal class Art : IDisposable {
    public string Dir=ArtBuilder.Folder();
    public Dictionary<string,Rectangle> Spots=new Dictionary<string,Rectangle>();
    Dictionary<string,Bitmap> images=new Dictionary<string,Bitmap>();
    public Art(){
        foreach(var line in File.ReadAllLines(Path.Combine(Dir,"layers.txt"))){
            string[] p=line.Split(' ');
            Spots[p[0]]=new Rectangle(int.Parse(p[1]),int.Parse(p[2]),int.Parse(p[3]),int.Parse(p[4]));
        }
    }
    public Bitmap this[string name] {
        get {
            Bitmap value;
            if(!images.TryGetValue(name,out value)) {
                using(var b=new Bitmap(Path.Combine(Dir,name+".png"))) {
                    value=b.Clone(new Rectangle(0,0,b.Width,b.Height),PixelFormat.Format32bppPArgb);
                    images.Add(name,value);
                }
            }
            return value;
        }
    }
    public void Dispose(){foreach(var b in images.Values)b.Dispose();}
    public static readonly Color Ink=Color.FromArgb(39,22,45), Plum=Color.FromArgb(79,39,85), Green=Color.FromArgb(193,252,55),
      Cream=Color.FromArgb(255,245,206), Muted=Color.FromArgb(93,67,65), Red=Color.FromArgb(147,40,34), Teal=Color.FromArgb(23,93,72);
    public static void Setup(Graphics g) {
        g.InterpolationMode=InterpolationMode.HighQualityBicubic;
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.PixelOffsetMode=PixelOffsetMode.HighQuality;
        g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
    }
    public static void Txt(Graphics g,string s,RectangleF area,float size,Color color,bool bold=false,bool center=false,bool story=false,bool multi=false){
        if(String.IsNullOrEmpty(s))return;
        using(var font=new Font(story?"Georgia":"Segoe UI",size,(bold?FontStyle.Bold:0)|(story?FontStyle.Italic:0),GraphicsUnit.Pixel))
        using(var brush=new SolidBrush(color))
        using(var fmt=new StringFormat{Alignment=center?StringAlignment.Center:StringAlignment.Near,LineAlignment=StringAlignment.Center,Trimming=StringTrimming.EllipsisCharacter,FormatFlags=multi?0:StringFormatFlags.NoWrap}){
            g.DrawString(s,font,brush,area,fmt);
        }
    }
    // One line that gets smaller instead of losing its end.
    public static void TxtFit(Graphics g,string s,RectangleF area,float size,Color color){
        for(;size>13;size-=1)using(var font=new Font("Segoe UI",size,FontStyle.Bold,GraphicsUnit.Pixel))if(g.MeasureString(s,font).Width<=area.Width)break;
        Txt(g,s,area,size,color,true);
    }
    public static void Shape(Graphics g,RectangleF r,Color c,float tilt) {
        using(var brush=new SolidBrush(c))g.FillPolygon(brush,new PointF[]{new PointF(r.Left+tilt,r.Top+1),new PointF(r.Right,r.Top),new PointF(r.Right-tilt,r.Bottom-1),new PointF(r.Left,r.Bottom)});
    }
    public static void Stroke(Graphics g,Color color,float size,float x,float y,float right,float bottom) {
        using(var p=new Pen(color,size){StartCap=LineCap.Round,EndCap=LineCap.Round})g.DrawLine(p,x,y,right,bottom);
    }
    public static RectangleF Fit(Image b,RectangleF box,float zoom) {
        float scale=Math.Min(box.Width/b.Width,box.Height/b.Height)*zoom;
        float w=b.Width*scale,h=b.Height*scale;
        return new RectangleF(box.X+(box.Width-w)*.5f,box.Y+(box.Height-h)*.5f,w,h);
    }
    public void Letter(Graphics g,string word,RectangleF box,bool dark,bool left) {
        var img=this["type-"+ArtBuilder.Key(word)+(dark?"-dark":"")];
        var r=Fit(img,box,1);
        if(left)r.X=box.X;
        g.DrawImage(img,r);
    }
}

// Real tab stops and accessible button names, with a shared comic-page drawing surface.
internal sealed class ActionBox : Button {
    public Rectangle Box {get;set;} public Rectangle Sprite;
    public string Tip="",Label="",SpriteKey="";
    public Func<string> ReadValue;
    public Action DoIt;
    public Action<int> Step;
    public Action<double> Drag;
    public Func<double> Position;
    public bool Card;public string Body="";
    public bool IsSwitch,Chosen,Command,Footer,Tab,KeyRow,Hot,Held,Info;
    public Telly W;
    public bool Lit {get{return Hot||(Focused&&W.KeysShown);}}
    public ActionBox(Telly w,string id,string label,Rectangle rect,string tip) {
        Name=id;W=w;Label=label;Box=rect;AccessibleName=label;Tip=tip;
        UseVisualStyleBackColor=false;FlatStyle=FlatStyle.Flat;FlatAppearance.BorderSize=0;
        SetStyle(ControlStyles.SupportsTransparentBackColor|ControlStyles.UserPaint|ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer,true);
        BackColor=Color.Transparent;TabStop=true;Cursor=Cursors.Hand;
    }
    protected override void OnPaintBackground(PaintEventArgs e){}
    protected override void OnPaint(PaintEventArgs e){
        var g=e.Graphics;W.Behind(g,Bounds);Art.Setup(g);
        // On the home page the lights reach over the neighbours, so those are drawn underneath
        if(SpriteKey!=""&&!Tab)foreach(var o in W.Around(this)){
            var keep=g.Save();g.TranslateTransform(o.Left-Left,o.Top-Top);o.Draw(g);g.Restore(keep);
        }
        Draw(g);
    }
    void Draw(Graphics g){
        g.ScaleTransform(Width/(float)Box.Width,Height/(float)Box.Height);
        float w=Box.Width,h=Box.Height;
        bool lit=Lit||Held;
        if(Held)g.TranslateTransform(0,3);
        if(Info){W.DrawHint(g,w,h);return;}
        if(SpriteKey!=""){
            bool status=SpriteKey=="ready"&&!W.Ready;
            var pic=W.A[SpriteKey+(lit&&!status&&SpriteKey!="ready"?"-hot":"")];
            var r=new RectangleF(Sprite.X-Box.X,Sprite.Y-Box.Y,Sprite.Width,Sprite.Height);
            if(Tab)r=Art.Fit(W.A[SpriteKey],new RectangleF(14,20,w-28,h-40),1);
            if(SpriteKey=="play"&&W.Busy){
                var splat=W.A["splat"];
                g.DrawImage(splat,r);
                W.A.Letter(g,W.Notice=="Game running"?"Game running":"Checking",new RectangleF(w*.18f,h*.31f,w*.64f,h*.38f),true,false);
            } else if(!status){
                if(lit)r.Inflate(r.Width*.025f,r.Height*.025f);
                if(pic!=W.A[SpriteKey]){float halo=ArtBuilder.Halo*r.Width/W.A[SpriteKey].Width;r.Inflate(halo,halo);}
                g.DrawImage(pic,r);
            } else {
                var alert=W.A[W.Checking?"discIcon":"alert"];
                g.DrawImage(alert,Art.Fit(alert,new RectangleF(13,12,68,h-24),1));
                W.A.Letter(g,W.Checking?"Checking":"Check ISO",new RectangleF(85,23,w-94,42),false,false);
            }
            if(Chosen||lit&&(SpriteKey!="play"||Focused&&W.KeysShown)){
                float y=h-(Tab?15:SpriteKey=="ready"?5:18);
                Art.Stroke(g,Art.Ink,9,19,y,w-20,y-2);
                Art.Stroke(g,Chosen?Art.Green:Art.Cream,5,19,y,w-20,y-2);
            }
            return;
        }
        if(Footer) {
            var r=new RectangleF(5,6,w-10,h-12);
            bool main=Name=="apply"||Name=="next";
            if(main||lit){
                g.DrawImage(W.A["splat"],r);
                if(lit)Art.Stroke(g,Art.Cream,4,34,h-5,w-34,h-7);
            }
            W.A.Letter(g,Name,new RectangleF(32,31,w-64,43),main||lit,false);
            return;
        }
        var area=new RectangleF(4,4,w-8,h-8);
        if(Card) {   // one answer of the first-time setup
            Art.Shape(g,area,Chosen?Art.Plum:lit?Color.FromArgb(247,221,138):Color.FromArgb(120,226,196,138),9);
            if(lit)Art.Stroke(g,Chosen?Art.Green:Art.Plum,4,22,h-9,w-22,h-10);
            Art.Txt(g,Label,new RectangleF(30,12,w-140,44),33,Chosen?Art.Green:Art.Ink,true);
            Art.Txt(g,Body,new RectangleF(30,56,w-140,h-68),25,Chosen?Art.Cream:Art.Ink,false,false,false,true);
            if(Chosen){var c=W.A["check"];g.DrawImage(c,Art.Fit(c,new RectangleF(w-104,16,80,h-32),1));}
            return;
        }
        if(Command) {
            Art.Shape(g,area,lit?Art.Plum:Art.Ink,9);
            Art.Txt(g,Label,area,27,lit?Art.Green:Art.Cream,true,true);
            if(lit)Art.Stroke(g,Art.Green,4,22,h-9,w-22,h-10);
            return;
        }
        if(lit){
            Art.Shape(g,area,Color.FromArgb(247,221,138),9);
            Art.Stroke(g,Art.Plum,5,7,h-6,14,7);
        } else Art.Stroke(g,Color.FromArgb(78,120,83,52),1,16,h-1,w-14,h-2);
        if(KeyRow){
            bool wait=W.WaitingFor(this);
            Art.Txt(g,Label,new RectangleF(21,0,w-290,h),25,Art.Ink,true);
            Art.Shape(g,new RectangleF(w-262,4,244,h-9),wait?Art.Plum:lit?Art.Ink:Color.FromArgb(226,196,138),6);
            Art.Txt(g,wait?"Press a key…":ReadValue(),new RectangleF(w-262,2,244,h-6),23,wait?Art.Green:lit?Art.Cream:Art.Plum,true,true);
            return;
        }
        float split=Drag!=null?w*.45f:w*.48f;
        if(IsSwitch)split=w-145;
        Art.Txt(g,Label,new RectangleF(21,0,split-22,h),26,Art.Ink,true);
        string val=ReadValue();
        if(Drag!=null){
            float end=w-105,mid=h/2;
            Art.Stroke(g,Color.FromArgb(196,171,126),9,split,mid,end,mid);
            float x=(float)(split+(end-split)*Position());
            if(x>split)Art.Stroke(g,Art.Plum,9,split,mid,x,mid);
            using(var pen=new SolidBrush(Art.Ink))g.FillEllipse(pen,x-14,mid-14,28,28);
            using(var pen=new SolidBrush(lit?Art.Green:Art.Cream))g.FillEllipse(pen,x-9,mid-9,18,18);
            Art.Txt(g,val,new RectangleF(w-98,0,94,h),25,Art.Plum,true,true);
        } else if(IsSwitch) {
            bool on=val=="On";
            Art.Shape(g,new RectangleF(w-127,11,107,h-22),on?Art.Teal:Color.FromArgb(94,72,74),6);
            if(on)g.DrawImage(W.A["check"],w-119,16,33,h-32);
            Art.Txt(g,val,new RectangleF(on?w-87:w-126,0,on?55:104,h),23,Art.Cream,true,true);
        } else {
            Art.Txt(g,val,new RectangleF(split-2,0,w-split-45,h),25,Art.Plum,true,true);
            float cx=w-34,cy=h/2;
            using(var b=new SolidBrush(Art.Plum))g.FillPolygon(b,new PointF[]{new PointF(cx-10,cy-4),new PointF(cx+10,cy-4),new PointF(cx,cy+7)});
        }
    }
    void Shine(){if(SpriteKey==""||Tab){Invalidate();return;}if(Hot)BringToFront();W.Invalidate(true);}
    private int actions;
    protected override void OnClick(EventArgs e){actions++;if(!W.Busy&&DoIt!=null)W.Guard(DoIt);base.OnClick(e);}
    protected override void OnMouseEnter(EventArgs e){base.OnMouseEnter(e);Hot=true;W.Pointed(this);Shine();}
    protected override void OnMouseLeave(EventArgs e){base.OnMouseLeave(e);Hot=false;Shine();}
    protected override void OnGotFocus(EventArgs e){base.OnGotFocus(e);W.Pointed(this);Shine();}
    protected override void OnLostFocus(EventArgs e){base.OnLostFocus(e);Held=false;if(W.WaitingFor(this))W.StopWaiting();Shine();}
    void Slide(int px){
        double x=Box.Width*(double)px/Width;
        if(Drag!=null&&!W.Busy)Drag(Math.Min(1,Math.Max(0,(x-Box.Width*.45)/(Box.Width*.55-105))));
    }
    protected override void OnMouseDown(MouseEventArgs e){
        if(W.Waiting){   // a click on the waiting row, or any other button, is the answer; a left click elsewhere is a change of mind
            if(W.WaitingFor(this)||e.Button!=MouseButtons.Left){W.TakeKey(Telly.MouseCode(e.Button));return;}
            W.StopWaiting();
        }
        W.KeysShown=false;base.OnMouseDown(e);
        if(e.Button!=MouseButtons.Left||W.Busy)return;
        Held=true;Focus();
        if(Drag!=null&&e.X>Width*.415){Capture=true;Slide(e.X);}else if(Drag!=null)Held=false;
        Invalidate();
    }
    protected override void OnMouseMove(MouseEventArgs e){base.OnMouseMove(e);if(Held&&Drag!=null)Slide(e.X);}
    protected override void OnMouseUp(MouseEventArgs e){
        // ButtonBase checks the global window under the pointer when processing a
        // routed release. Keep a matched local press/release on this exact control.
        bool local=Held&&e.Button==MouseButtons.Left&&Drag==null&&ClientRectangle.Contains(e.Location);
        int before=actions;
        Held=false;Invalidate();base.OnMouseUp(e);
        if(local&&!IsDisposed&&Enabled&&actions==before&&!W.Busy)PerformClick();
    }
    protected override void OnMouseCaptureChanged(EventArgs e){base.OnMouseCaptureChanged(e);if(!Capture){Held=false;Invalidate();}}
    protected override void OnMouseWheel(MouseEventArgs e){if(Step!=null&&!W.Busy){Focus();Step(Math.Sign(e.Delta));}base.OnMouseWheel(e);}
    protected override bool ProcessCmdKey(ref Message m,Keys k){
        if(W.Waiting){   // a held key repeats; only a fresh press counts
            if(((long)m.LParam&(1L<<30))==0)W.TakeKey((int)(k&Keys.KeyCode));
            return true;
        }
        W.KeysShown=true;Invalidate();
        if(W.Busy)return true;
        if(k==Keys.Left||k==Keys.Right||k==Keys.Up||k==Keys.Down){
            if(Step!=null&&(k==Keys.Left||k==Keys.Right))Step(k==Keys.Left?-1:1);
            else W.MoveFrom(this,k);
            return true;
        }
        if(Step!=null&&(k==Keys.PageDown||k==Keys.PageUp||k==Keys.Home||k==Keys.End)){
            Step(k==Keys.PageDown?-5:k==Keys.PageUp?5:k==Keys.Home?-10000:10000);return true;
        }
        return base.ProcessCmdKey(ref m,k);
    }
}
