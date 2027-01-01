// SPDX-License-Identifier: GPL-2.0-only
using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Windows.Forms;

internal sealed partial class Telly {
    void DrawPage(Graphics g){
        Art.Shape(g,new RectangleF(140,153,1642,715),Color.FromArgb(170,9,5,18),8);
        g.DrawImage(A["page"],150,158,1620,693);
        using(var p=new Pen(Art.Ink,4))g.DrawPolygon(p,new Point[]{new Point(194,187),new Point(1729,191),new Point(1723,820),new Point(190,824)});
        Art.Stroke(g,Art.Muted,2,226,747,1689,746);
        if(Page=="controls")DrawControls(g);
        else if(Page=="keys"){
            Heading(g,"Move & fight",226,200,710);Heading(g,"Buttons",986,200,710);
            Art.Stroke(g,Color.FromArgb(92,79,42,36),2,953,217,961,719);
        }
        else if(Page=="graphics"||Page=="advanced"){
            Heading(g,Page=="graphics"?"Display":"Renderer",226,200,710);
            Heading(g,Page=="graphics"?"Light & shade":"Textures & diagnostics",986,200,710);
            Art.Stroke(g,Color.FromArgb(92,79,42,36),2,953,217,961,719);
            if(Page=="advanced"){
                Note(g,"F10   In-game menu      F7   Performance trace",228,684,710);
                if(LaunchCore.ActiveLabSwitches()!="")Note(g,"Comparison switches are active",987,644,708);
                Note(g,D.TestProfile?"Separate test-run saves":"Saves are in the native-storage folder",987,690,708);
            }
        }else{
            var tv=A["portrait"];
            g.DrawImage(tv,Art.Fit(tv,new RectangleF(1296,213,385,516),1));
            if(Page.StartsWith("setup"))DrawSetup(g);
            else if(Page=="disc"){
                Heading(g,"Xbox game image",229,207,1014);
                Note(g,"Original USA release   /   Read-only disc check",227,262,1012);
                Art.Shape(g,new RectangleF(224,309,1026,65),Art.Ink,7);
                Art.Txt(g,Detail,new RectangleF(230,482,1016,93),26,Ready?Art.Teal:Checking?Art.Plum:Art.Red,true,false,false,true);
                Note(g,"Language changes game text. The launcher stays in English.",226,676,1020);
            } else if(Page=="audio"){
                Heading(g,"Sound & speakers",229,213,1000);
                Note(g,"3D headphones places sounds around, behind and above you.",232,558,1015);
                Note(g,"Volume and room echo can also be changed in the game with F10.",232,623,1015);
            }
        }
    }
    // What each control does. Only what the game itself explains or was seen to do.
    string[][] Playing{get{return new[]{
        new[]{"Walk","Left stick",KeyMap.Names(S.Keys,KeyMap.WalkUp,KeyMap.WalkDown,KeyMap.WalkLeft,KeyMap.WalkRight)},
        new[]{"Attack in a direction","Right stick",KeyMap.Names(S.Keys,KeyMap.HitUp,KeyMap.HitDown,KeyMap.HitLeft,KeyMap.HitRight)},
        new[]{"Grab, open, continue","A",KeyMap.Names(S.Keys,KeyMap.A)},
        new[]{"Drop a weapon","B",KeyMap.Names(S.Keys,KeyMap.B)},
        new[]{"Turn the camera","Triggers",KeyMap.Names(S.Keys,KeyMap.CameraLeft,KeyMap.CameraRight)},
        new[]{"Pause","Start (Menu)",KeyMap.Names(S.Keys,KeyMap.Pause)}};}}
    string[][] Asked{get{return new[]{
        new[]{"X  /  Y","X  /  Y",KeyMap.Names(S.Keys,KeyMap.X,KeyMap.Y)},
        new[]{"White  /  Black","LB  /  RB",KeyMap.Names(S.Keys,KeyMap.White,KeyMap.Black)},
        new[]{"Back","View",KeyMap.Names(S.Keys,KeyMap.Back)},
        new[]{"D-pad","D-pad",KeyMap.Names(S.Keys,KeyMap.PadUp,KeyMap.PadDown,KeyMap.PadLeft,KeyMap.PadRight)}};}}
    static void Table(Graphics g,string[][] rows,int y){
        foreach(var r in rows){
            Art.Txt(g,r[0],new RectangleF(992,y,300,40),24,Art.Ink,true);
            Art.Txt(g,r[1],new RectangleF(1296,y,192,40),24,Art.Muted);
            Art.TxtFit(g,r[2],new RectangleF(1494,y,200,40),24,Art.Plum);
            Art.Stroke(g,Color.FromArgb(60,120,83,52),1,992,y+39,1690,y+39);y+=39;
        }
    }
    void DrawControls(Graphics g){
        Heading(g,"Sticks & view",226,200,710);Heading(g,"Handy keys",226,490,710);Heading(g,"How to play",986,200,710);
        Art.Stroke(g,Color.FromArgb(92,79,42,36),2,953,217,961,719);
        string[] keys={"F10","Settings menu","F2","Photo mode","F3","First person","F9","Screenshot","F8","Frame rate","F11","Full screen"};
        for(int i=0;i<6;i++){
            int x=234+i%2*350,y=566+i/2*52;
            Art.Txt(g,keys[i*2],new RectangleF(x,y,70,44),25,Art.Plum,true);Art.Txt(g,keys[i*2+1],new RectangleF(x+72,y,270,44),25,Art.Ink);
        }
        Art.Txt(g,"Controller",new RectangleF(1296,263,192,34),21,Art.Muted);Art.Txt(g,"Keyboard",new RectangleF(1494,263,200,34),21,Art.Muted);
        Table(g,Playing,295);
        Art.Txt(g,"When the game shows this button, press:",new RectangleF(992,540,700,36),21,Art.Muted);
        Table(g,Asked,576);
    }
    void Heading(Graphics g,string s,int x,int y,int w){
        A.Letter(g,s,new RectangleF(x+5,y+6,w-14,45),true,true);
        Art.Stroke(g,Art.Plum,3,x+6,y+59,x+w-7,y+58);
    }
    static void Note(Graphics g,string s,int x,int y,int w){
        Art.Txt(g,s,new RectangleF(x,y,w,47),25,Art.Muted);
    }
    void Edited(ActionBox b){
        b.AccessibleName=b.Label+", "+b.ReadValue();
        b.Invalidate();Say("");
        if(b.Name=="GameLanguage")CheckDisc();
    }
    ActionBox Row(string key,string label,int slot,string tip) {
        bool wide=Page=="audio"||Page=="disc";
        int x=slot<7?222:982,y=264+68*(slot%7),w=715,h=67;
        if(wide){w=1022;h=76;y=(Page=="audio"?292:582)+slot*85;}
        return Add(key,label,x,y,w,h,tip,null);
    }
    void Choose<T>(string key,string label,int slot,T[] values,Func<T,string> describe,string help){
        var f=typeof(Settings).GetField(key);
        var b=Row(key,label,slot,help);
        Func<T> current=()=> (T)f.GetValue(S);
        Action<T> set=v=>{f.SetValue(S,v);Edited(b);};
        b.ReadValue=()=>describe(current());
        b.AccessibleName=label+", "+b.ReadValue();
        b.AccessibleRole=AccessibleRole.ComboBox;
        b.Step=n=>set(values[Math.Min(values.Length-1,Math.Max(0,Array.IndexOf(values,current())+n))]);
        b.DoIt=delegate{
            var menu=new ContextMenuStrip();
            menu.Font=new Font("Segoe UI",Math.Max(14,24*scale),FontStyle.Regular,GraphicsUnit.Pixel);
            menu.BackColor=Art.Cream;menu.ForeColor=Art.Ink;
            foreach(var val in values){
                var item=new ToolStripMenuItem(describe(val)){Checked=Object.Equals(current(),val)};
                item.Click+=delegate{if(!Busy&&!b.IsDisposed)set(val);};menu.Items.Add(item);
            }
            menu.Closed+=delegate{if(!IsDisposed)BeginInvoke(new Action(()=>menu.Dispose()));};
            menu.Show(b,b.Width*43/100,b.Height-3);
        };
    }
    void Toggle(string key,string label,int slot,string help){
        var f=typeof(Settings).GetField(key);var b=Row(key,label,slot,help);
        b.IsSwitch=true;b.AccessibleRole=AccessibleRole.CheckButton;
        b.ReadValue=()=> (bool)f.GetValue(S)?"On":"Off";
        b.AccessibleName=label+", "+b.ReadValue();
        b.Step=n=>{f.SetValue(S,n>0);Edited(b);};
        b.DoIt=()=>b.Step((bool)f.GetValue(S)?-1:1);
    }
    // On or off, kept as 100 or 0. Any amount an older launcher saved counts as on.
    void Switch100(string key,string label,int slot,string help){
        var f=typeof(Settings).GetField(key);var b=Row(key,label,slot,help);
        b.IsSwitch=true;b.AccessibleRole=AccessibleRole.CheckButton;
        b.ReadValue=()=> (int)f.GetValue(S)>0?"On":"Off";
        b.AccessibleName=label+", "+b.ReadValue();
        b.Step=n=>{f.SetValue(S,n>0?100:0);Edited(b);};
        b.DoIt=()=>b.Step((int)f.GetValue(S)>0?-1:1);
    }
    void Slider(string key,string label,int slot,string help,int min=0,int max=100){
        var f=typeof(Settings).GetField(key);var b=Row(key,label,slot,help);
        b.AccessibleRole=AccessibleRole.Slider;b.Cursor=Cursors.Hand;
        Func<int> value=()=> (int)f.GetValue(S);
        b.ReadValue=()=>value()+(min>0?"°":"%");
        b.AccessibleName=label+", "+b.ReadValue();
        Action<int> set=n=>{f.SetValue(S,Math.Max(min,Math.Min(max,n)));Edited(b);};
        b.Position=()=>(value()-min)/(double)(max-min);
        b.Step=n=>set(value()+n);
        b.Drag=p=>set(min+(int)Math.Round(p*(max-min)));
    }
    void Command(string name,string label,int x,int y,int width,string tip,Action a){
        Add(name,label,x,y,width,71,tip,a).Command=true;
    }
    void MakePage(){
        switch(Page) {
        case "keys":MakeKeys();break;
        case "graphics":
            DefaultTip="Choose a value or use ← and →. Page Up and Page Down adjust sliders in steps of five.";
            Choose("RenderScale","Render resolution",0,Settings.RenderScales,v=>v+"×  ("+(640*v)+" × "+(480*v)+")","8× and higher use supersampling and need a fast GPU with enough memory.");
            Choose("FrameRate","Frame rate cap",1,new[]{0}.Concat(Settings.FrameRates).ToArray(),v=>v==0?"Automatic ("+new Settings().Cap+" FPS)":v+" FPS","Automatic follows the main display. It picks the highest cap your screen can show in full.");
            Choose("Anisotropy","Anisotropic filtering",2,new[]{1,2,4,8,16},v=>v==1?"Original":v+"×","Higher values keep angled surfaces clearer in the distance.");
            Choose("AntiAliasing","Anti-aliasing",3,new[]{"Off","SMAA"},v=>v,"SMAA smooths edges at the render resolution.");
            Toggle("Widescreen","Widescreen (16:9)",4,"Switch off for the original 4:3 view.");
            Toggle("FineImage","Cleaner final image",5,"At 2× or above, average supersamples as real light and smooth dark gradients.");
            Toggle("Fxaa","FXAA at output size",6,"Use alone or alongside SMAA at 2× and above.");
            Slider("Bloom","Bloom",7,"Give bright surfaces a soft glow.");
            Slider("Contrast","Contrast",8,"Increase midtone contrast without changing the tint.");
            Slider("Sharpening","Sharpening",9,"Apply contrast-adaptive sharpening to the finished picture.");
            Slider("AmbientOcclusion","Ambient occlusion",10,"Add shading at contacts and in corners. Broad ambient occlusion is on the Advanced page.");
            Slider("SoftShadows","Soft shadows",11,"Keep shadows sharp at the feet and soften them farther away. Try 30–60%.");
            Slider("BouncedColour","Bounced colour",12,"Spread light between visible surfaces. This can brighten dark rooms.");
            Toggle("BroadOcclusion","Broad ambient occlusion",13,"Include soft shading across corners and below furniture when ambient occlusion is enabled.");
            break;
        case "audio":
            DefaultTip="Automatic uses 5.1 with six or more speakers. Speaker changes start with the next Play.";
            Choose("Speakers","Speakers",0,Settings.SpeakerChoices,v=>v==0?"Automatic":v==2?"Stereo":v==3?"3D headphones":"5.1 surround","3D headphones places sounds around, behind and above you; on loudspeakers it sounds wrong. 5.1 uses the game’s own surround mix. Automatic picks 5.1 or stereo.");
            Slider("Volume","Game volume",1,"Adjust the volume of the entire game.");
            Slider("RoomEcho","Room echo",2,"100% uses the room’s own echo level. Set to 0% to remove it.");
            break;
        case "controls":
            DefaultTip="Controller and keyboard both work at any time.";
            Slider("StickDeadZone","Stick dead zone",0,"For sticks that drift: ignore small movements. F10 in the game shows how far yours stray.",0,30);
            Slider("GameFov","Field of view",1,"Horizontal angle at 16:9. The original is 86°. Comic pages and story shots keep their own framing.",70,120);
            Slider("FirstPersonFov","First-person view",2,"Horizontal angle for first-person mode (F3), 124° by default. While you play in it, X and Y (keys "+KeyMap.Names(S.Keys,KeyMap.X)+" and "+KeyMap.Names(S.Keys,KeyMap.Y)+") look down and up, both together look straight ahead.",60,130);
            Command("keys","Change keys…",1420,190,276,"Choose your own keys and mouse buttons for the game.",OpenKeys);
            break;
        case "advanced":
            DefaultTip="Most of these can also be changed while playing, in the F10 menu.";
            Toggle("DirectGpuPresenter","Direct GPU presenter (2×+)",0,"Usually improves pacing. Turn off for the legacy presenter if the picture is unstable.");
            Toggle("CompactDepth","Compact depth uploads",1,"May reduce occasional stutter. Leave off if launch hangs.");
            Slider("RayBounce","Ray-traced bounce",2,"Trace light between surfaces, also from beyond the screen. The most expensive setting: turning it on at all is what costs performance, and 5% costs the same as 100%. F10 can change it in the game.");
            Switch100("RayShadows","Ray-traced shadows",3,"Objects in the room shade each other. Characters keep their soft shadows. F10 can switch it in the game.");
            Toggle("BroadOcclusion","Broad ambient occlusion",4,"Add shading in corners as well as at contacts. Requires ambient occlusion above zero.");
            Toggle("Fullscreen","Start in full screen",5,"Fill the whole screen from the start. F11 or Alt+Enter still switch it while you play.");
            Toggle("ReplaceTextures","HD textures",7,"Use the pictures in the textures\\replace folder.");
            Toggle("DumpTextures","Texture dump mode",8,"Write game textures to the textures\\dump folder while playing. Can cause stutter. Keep dumps private.");
            Toggle("PerfOverlay","FPS and frame time (F8)",9,"Show submitted frame rate and pacing. Press F8 during play to switch it on or off.");
            Command("hd","Make HD textures…",992,490,400,"Open the texture maker with your disc image. It starts only when you choose Start there.",delegate{using(var p=Process.Start(D.Hd())){}});
            Command("logs","Open logs",1406,490,279,"Open the reports of past runs.",delegate{Directory.CreateDirectory(D.Logs);Process.Start(new ProcessStartInfo(D.Logs){UseShellExecute=true});});
            Command("setup","First-time setup…",992,566,693,"Answer the few questions of the first start again. Nothing changes until you choose an answer.",StartSetup);
            break;
        case "disc":
            DefaultTip="The launcher checks the Xbox executable and language before starting. Apply or Play remembers your choice.";
            TextBox iso=new TextBox{Name="IsoPath",AccessibleName="Xbox disc image path",Text=S.IsoPath,TabIndex=Controls.Count,BorderStyle=BorderStyle.FixedSingle,BackColor=Color.Ivory,ForeColor=Art.Ink};
            Controls.Add(iso);tips.SetToolTip(iso,S.IsoPath);
            iso.TextChanged+=delegate{if(!building&&!Busy){S.IsoPath=iso.Text.Trim().Trim('"');tips.SetToolTip(iso,S.IsoPath);Say("");CheckDisc();}};
            iso.KeyDown+=delegate(object sender,KeyEventArgs e){if(e.KeyData==Keys.Enter){CheckDisc();e.SuppressKeyPress=true;}};
            Command("browse","Browse…",226,398,300,"Choose a local Xbox ISO. Opening a file here only stages it.",delegate{
                using(var dialog=new OpenFileDialog{Filter="Xbox disc image (*.iso)|*.iso",CheckFileExists=true,RestoreDirectory=true,Title="Choose your original Xbox game image"}){
                    if(File.Exists(S.IsoPath))dialog.InitialDirectory=Path.GetDirectoryName(S.IsoPath);
                    if(dialog.ShowDialog(this)==DialogResult.OK)iso.Text=dialog.FileName;
                }
            });
            Command("find","Find it",541,398,259,"Search the game folder, its parent, Downloads, Desktop and Documents, including one level below.",async delegate{await Find(true);});
            Choose("GameLanguage","Game language",0,GameLanguages.Codes,v=>GameLanguages.DisplayName(v),"Use original disc text in English, French, German, Spanish or Italian.");
            break;
        }
    }
}
