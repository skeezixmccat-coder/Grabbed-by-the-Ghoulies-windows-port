// SPDX-License-Identifier: GPL-2.0-only
// The first start: a plain window that asks for the disc and makes the art from it, then a few simple questions.
// The answers only fill in the ordinary settings, which all stay changeable.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

internal sealed class FirstWindow : Form {
    readonly Session d;readonly string folder,hd;readonly Label status;readonly Button browse,find,plain;readonly Panel bar;double done;bool busy;
    static readonly Color Back=Color.FromArgb(39,22,45),Light=Color.FromArgb(255,245,206),Green=Color.FromArgb(193,252,55);
    public FirstWindow(Session session,string artFolder,string hdFolder){
        d=session;folder=artFolder;hd=hdFolder;
        AutoScaleDimensions=new SizeF(96,96);AutoScaleMode=AutoScaleMode.Dpi;
        Text="Ghoulies Remastered   |   Unofficial fan project";BackColor=Back;ForeColor=Light;Font=new Font("Segoe UI",11);
        ClientSize=new Size(680,330);FormBorderStyle=FormBorderStyle.FixedSingle;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
        Controls.Add(new Label{Text="Welcome!",Font=new Font("Segoe UI",24,FontStyle.Bold),ForeColor=Green,Bounds=new Rectangle(32,22,610,52)});
        Controls.Add(new Label{Text="Choose the disc image (.iso) of your own copy of Grabbed by the Ghoulies.\nIt is only read, never changed. You need to do this once.",Bounds=new Rectangle(34,82,610,54)});
        browse=Make("Choose disc image…",34,150,290,Green,Back);find=Make("Find it for me",340,150,190,Color.FromArgb(79,39,85),Light);
        status=new Label{Name="status",Bounds=new Rectangle(34,212,610,58)};Controls.Add(status);
        bar=new Panel{Bounds=new Rectangle(34,274,610,12),BackColor=Color.FromArgb(79,39,85),Visible=false};
        bar.Paint+=(s,e)=>{using(var b=new SolidBrush(Green))e.Graphics.FillRectangle(b,0,0,(int)(bar.Width*done),bar.Height);};Controls.Add(bar);
        plain=Make("Start the game anyway",34,282,220,Back,Light);plain.Height=34;plain.Visible=false;
        browse.Click+=async delegate{
            using(var f=new OpenFileDialog{Filter="Xbox disc image (*.iso)|*.iso",Title="Choose your Grabbed by the Ghoulies disc image"})if(f.ShowDialog(this)==DialogResult.OK)await Try(f.FileName);
        };
        find.Click+=async delegate{await Search();};
        plain.Click+=async delegate{
            try{Busy(true,"Starting…");await d.Play(s=>status.Text=s);busy=false;DialogResult=DialogResult.Cancel;}
            catch(Exception e){Busy(false,e.Message);plain.Visible=true;}
        };
        Shown+=async delegate{if(File.Exists(d.S.IsoPath))await Try(d.S.IsoPath);else await Search();};
        FormClosing+=(s,e)=>{if(busy)e.Cancel=true;};
    }
    Button Make(string text,int x,int y,int w,Color back,Color fore){
        var b=new Button{Text=text,Bounds=new Rectangle(x,y,w,46),BackColor=back,ForeColor=fore,FlatStyle=FlatStyle.Flat,Font=new Font("Segoe UI",11,FontStyle.Bold)};b.FlatAppearance.BorderSize=0;Controls.Add(b);return b;
    }
    void Busy(bool on,string text){busy=on;browse.Enabled=find.Enabled=!on;status.Text=text;if(on)plain.Visible=false;}
    async Task Search(){
        Busy(true,"Looking for your disc image…");string p=null;
        try{p=await Task.Run(()=>DiscInfo.Find(DiscInfo.LikelyFolders(d.Root)));}finally{Busy(false,"No disc image found in the usual places. Please choose it yourself.");}
        if(p!=null)await Try(p);
    }
    async Task Try(string iso){
        Busy(true,"Checking the disc image…");
        try{
            var info=await Task.Run(()=>Session.Inspect(iso,d.S.GameLanguage));
            if(!info.Supported){Busy(false,"This one does not work. "+info.Message);return;}
            if(!String.Equals(d.S.IsoPath,iso,StringComparison.OrdinalIgnoreCase))d.S.IsoPath=iso;
            bar.Visible=true;var report=new Progress<Tuple<string,double>>(p=>{if(!busy)return;status.Text=p.Item1+"…";done=p.Item2;bar.Invalidate();});
            await Task.Run(()=>ArtBuilder.Make(iso,folder,hd,(s,v)=>((IProgress<Tuple<string,double>>)report).Report(Tuple.Create(s,v))));
            busy=false;DialogResult=DialogResult.OK;
        }catch(Exception e){
            bar.Visible=false;Busy(false,"The launcher’s pictures could not be made. "+e.Message);plain.Visible=true;
        }
    }
}

internal sealed partial class Telly {
    public bool Newcomer;
    // One entry per question; more can be added here. An answer is null until something was chosen.
    sealed class Question{public string Page,Heading,Hint;public string[] Names,Texts;public Action<Settings>[] Set;public int Answer=-1;}
    Question[] questions;
    // Twice the rows of the screen, which keeps fine texture and hair still in motion, and never fewer pixels across than it has.
    public static int ScreenScale(int w,int h){foreach(int s in Settings.RenderScales)if(s>=6||480*s>=2*h&&640*s>=w)return s;return 6;}
    static void LookHd(Settings s){
        var screen=Screen.PrimaryScreen.Bounds;s.RenderScale=ScreenScale(screen.Width,screen.Height);s.Anisotropy=16;s.AntiAliasing="SMAA";s.Fxaa=true;s.FineImage=true;s.Widescreen=true;s.ReplaceTextures=true;
        s.BroadOcclusion=true;
        foreach(var a in Amounts)if(a.Key!="RayBounce")typeof(Settings).GetField(a.Key).SetValue(s,a.Value);
    }
    // The chosen amounts of every effect: recipe/defaults.txt, built into the program.
    static readonly Dictionary<string,int> Amounts=ReadAmounts();
    static Dictionary<string,int> ReadAmounts(){
        var o=new Dictionary<string,int>();
        using(var r=new StreamReader(typeof(Telly).Assembly.GetManifestResourceStream("defaults.txt")))
            for(string l;(l=r.ReadLine())!=null;)if(l.Length>0&&l[0]!='#'){var p=l.Split('=');o[p[0]]=int.Parse(p[1]);}
        return o;
    }
    public static Settings Defaults(){var s=new Settings();LookHd(s);return s;}
    [System.Runtime.InteropServices.DllImport("xinput1_4.dll")] static extern int XInputGetState(int index,byte[] state);
    static bool PadFound(){try{for(int i=0;i<4;i++)if(XInputGetState(i,new byte[16])==0)return true;}catch(DllNotFoundException){}catch(EntryPointNotFoundException){}return false;}
    bool pad;
    // HD without the four effects that cost a small graphics chip by far the most. Measured on a Radeon with two cores at 2x:
    // 153 pictures a second became 32 with ambient occlusion, 50 with bounced colour and 74 with ray-traced shadows; the rest cost little.
    static void LookHandheld(Settings s){
        LookHd(s);s.Fullscreen=true;s.RenderScale=3;s.AmbientOcclusion=s.BouncedColour=s.RayShadows=s.RayBounce=0;
    }
    static void LookOriginal(Settings s){
        s.RenderScale=1;s.Anisotropy=1;s.AntiAliasing="Off";s.Fxaa=false;s.FineImage=false;s.Widescreen=false;s.ReplaceTextures=false;
        s.AmbientOcclusion=s.SoftShadows=s.BouncedColour=s.Bloom=s.Contrast=s.Sharpening=0;
    }
    void StartSetup(){
        questions=new[]{
            new Question{Page="setup-look",Heading="How should the game look?",Hint="Not sure? Take HD. You can change your mind at any time.",Names=new[]{"HD","Handheld","Original"},
                Texts=new[]{"A sharp widescreen picture with smooth edges, softer shadows and richer light.","HD without the most demanding light effects, in full screen. For handhelds and smaller graphics chips.","Just like on the Xbox, with its own resolution, 4:3 shape and plain lighting."},
                Set=new Action<Settings>[]{LookHd,LookHandheld,LookOriginal}},
            new Question{Page="setup-rays",Heading="Would you like ray tracing?",Hint="It makes light and shadow more lifelike, but asks a lot of your graphics card.",Names=new[]{"No, thanks","Shadows","Shadows and bounced light"},
                Texts=new[]{"Best for most PCs. The game still looks great.","Furniture and objects shade each other. For fast graphics cards.","Light also carries colour around the room. For the very fastest graphics cards."},
                Set=new Action<Settings>[]{s=>{s.RayShadows=s.RayBounce=0;},s=>{s.RayShadows=100;s.RayBounce=0;},s=>{s.RayShadows=100;s.RayBounce=Amounts["RayBounce"];}}},
            new Question{Page="setup-play",Heading="How will you play?",Hint="Both always work, so you can switch at any time. This only decides which buttons we show you next.",Names=new[]{"Controller","Keyboard"},
                Texts=new[]{"An Xbox controller or one that works like it, with a cable or wireless.","No controller needed. The next page shows you the keys."},
                Set=new Action<Settings>[]{s=>pad=true,s=>pad=false}}};
        pad=PadFound();
        if(Newcomer){foreach(var q in questions)q.Answer=0;questions[2].Answer=pad?0:1;}   // the recommended answers; someone who comes back keeps what they have
        Navigate("setup-look");
    }
    void MakeSetup(){
        int at=Array.FindIndex(questions,q=>q.Page==Page);
        if(at>=0){
            var q=questions[at];int n=q.Names.Length,h=n==2?170:140;
            for(int i=0;i<n;i++){
                int pick=i;var c=Add("answer"+i,q.Names[i],226,288+i*(h+10),1022,h,q.Hint,null);c.Card=true;c.Body=q.Texts[i];c.Chosen=q.Answer==i;
                c.AccessibleRole=AccessibleRole.RadioButton;c.AccessibleDescription=q.Texts[i];
                c.DoIt=()=>{q.Answer=pick;foreach(var o in items)if(o.Card){o.Chosen=o==c;o.Invalidate();}};
            }
            DefaultTip=q.Hint;HintLine();
            if(at==0)Foot("skip","Skip",184,254,()=>{questions=null;Newcomer=false;Guard(Save);Navigate("home");},"Go straight to the launcher.");
            else Foot("back","Back",184,254,()=>Navigate(questions[at-1].Page),"The question before.");
            Foot("next","Next",1396,322,()=>{
                if(at+1<questions.Length){Navigate(questions[at+1].Page);return;}
                foreach(var x in questions)if(x.Answer>=0)x.Set[x.Answer](S);
                Newcomer=false;Save();Navigate("setup-done");
            },"");
        }else{
            DefaultTip="Everything can be changed at any time: in this launcher, or while playing with F10.";HintLine();
            if(S.ReplaceTextures)Command("hd","Make HD textures…",232,650,440,"Optional. Makes sharper versions of the game’s own textures on your PC. It takes a while and starts only when you choose Start.",delegate{using(System.Diagnostics.Process.Start(D.Hd())){}});
            if(!pad)Command("keys","Change keys…",S.ReplaceTextures?700:232,650,300,"Choose your own keys and mouse buttons for the game.",OpenKeys);
            Foot("back","Back",184,254,()=>Navigate("home"),"To the launcher.");
            PlayCorner();
        }
    }
    void DrawSetup(Graphics g){
        var q=Array.Find(questions,x=>x.Page==Page);
        Heading(g,q!=null?q.Heading:"All set!",229,205,1012);
        if(q!=null)return;
        Art.Txt(g,"Picture:  "+(questions!=null&&questions[0].Answer>=0?questions[0].Names[questions[0].Answer]:S.RenderScale>1?"HD":"Original")+"          Ray tracing:  "+(S.RayShadows>0?S.RayBounce>0?"shadows and bounced light":"shadows":S.RayBounce>0?"bounced light":"off"),new RectangleF(236,275,1000,44),26,Art.Muted);
        for(int i=0;i<Playing.Length;i++){
            int y=330+i*41;
            Art.Txt(g,Playing[i][0],new RectangleF(236,y,430,41),27,Art.Ink,true);Art.TxtFit(g,Playing[i][pad?1:2],new RectangleF(680,y,560,41),27,Art.Plum);
            Art.Stroke(g,Color.FromArgb(60,120,83,52),1,236,y+40,1236,y+40);
        }
        Art.Txt(g,pad?"You can see all of this again under Controls.":"The game shows controller buttons:  A is "+KeyMap.Names(S.Keys,KeyMap.A)+",  B is "+KeyMap.Names(S.Keys,KeyMap.B)+",  X is "+KeyMap.Names(S.Keys,KeyMap.X)+",  Y is "+KeyMap.Names(S.Keys,KeyMap.Y)+".",new RectangleF(236,590,1010,44),25,Art.Muted);
    }
}
