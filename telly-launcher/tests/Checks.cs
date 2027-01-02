// Same frontend and event loop as the real entry point. Writes only inside this launcher.
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Linq;
using System.Diagnostics;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Collections.Generic;

static class Checks {
    static string here=AppDomain.CurrentDomain.BaseDirectory;
    static string evidence=Path.Combine(here,"evidence");
    static string fixture=Path.Combine(here,"tests","case-"+Guid.NewGuid().ToString("N"));
    static string transcript=Path.Combine(evidence,"checks.txt");
    static Telly w;
    static int fails=1;
    static void Log(string msg){Console.WriteLine(msg);for(int i=0;;i++)try{File.AppendAllText(transcript,msg+Environment.NewLine);break;}catch(IOException){if(i>20)throw;System.Threading.Thread.Sleep(50);}}
    static void Ok(bool pass,string what){if(!pass)throw new Exception(what);Log("PASS  "+what);}
    [DllImport("user32.dll")]static extern IntPtr SendMessage(IntPtr h,int msg,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll")]static extern bool PrintWindow(IntPtr h,IntPtr dc,uint flags);
    static void Snap(string name){
        w.Update();
        using(var b=new Bitmap(w.ClientSize.Width,w.ClientSize.Height)) {
            using(var g=Graphics.FromImage(b)){
                IntPtr dc=g.GetHdc();
                try{if(!PrintWindow(w.Handle,dc,1))throw new Exception("Cannot capture client");}
                finally{g.ReleaseHdc(dc);}
            }
            b.Save(Path.Combine(evidence,name+".png"),ImageFormat.Png);
        }
    }
    static ActionBox Get(string key){var c=w.Controls[key] as ActionBox;if(c==null)throw new Exception("Missing "+key);return c;}
    static void Key(string key,Keys k){
        var btn=Get(key);
        btn.Focus();
        var msg=Message.Create(btn.Handle,0x100,(IntPtr)k,IntPtr.Zero);
        if(!btn.PreProcessMessage(ref msg))SendMessage(btn.Handle,0x100,(IntPtr)k,IntPtr.Zero);
        if(!btn.IsDisposed)SendMessage(btn.Handle,0x101,(IntPtr)k,IntPtr.Zero);
    }
    static void Click(string key,double x=.5){
        var b=Get(key);IntPtr where=(IntPtr)((b.Height/2<<16)+(int)(x*b.Width));
        SendMessage(b.Handle,0x0201,(IntPtr)1,where);
        if(!b.IsDisposed)SendMessage(b.Handle,0x0202,IntPtr.Zero,where);
    }
    static async Task Until(Func<bool> when){for(int i=0;i<150&&!when();i++)await Task.Delay(85);if(!when())throw new Exception("Wait timed out.");}
    static string Digest(string path){return LaunchCore.Hash(File.ReadAllBytes(path));}
    static async Task Answer(){
        await Task.Yield();
        try{
            w.ClientSize=new Size(1280,720);await Until(()=>w.Ready);
            Ok(w.Page=="setup-look"&&Get("answer0").Chosen,"a new player is asked, HD suggested");Snap("setup-look");
            Click("next");Ok(w.Page=="setup-rays"&&Get("answer0").Chosen,"ray tracing question, off suggested");
            Click("answer1");Ok(Get("answer1").Chosen&&!Get("answer0").Chosen,"one answer at a time");Snap("setup-rays");
            Click("back");Click("next");Ok(Get("answer1").Chosen,"answers survive going back");
            Click("next");Ok(w.Page=="setup-play"&&(Get("answer0").Chosen||Get("answer1").Chosen),"controller or keyboard question");Click("answer1");Snap("setup-play");
            Ok(!File.Exists(w.D.Config),"nothing saved until the last answer");
            Click("next");var s=LaunchCore.ReadSettings(w.D.Config);
            Ok(!s.Fullscreen&&!LaunchCore.StartInfo(w.D.Root,s,"a","b",false).EnvironmentVariables.ContainsKey("GH_FULLSCREEN"),"everyone else starts in a window");
            Ok(w.Page=="setup-done"&&s.RenderScale>1&&s.Widescreen&&s.RayShadows==100&&s.RayBounce==0&&s.FirstPersonFov==124&&File.Exists(s.IsoPath),"answers saved as ordinary settings");Snap("setup-done");
            Click("keys");Ok(w.Page=="keys","keys from the setup");Click("back");Ok(w.Page=="setup-done","and back to the setup");
            Click("back");Ok(w.Page=="home","on to the launcher");
            Click("advanced");Click("Fullscreen");Ok(w.D.S.Fullscreen,"full screen switch on");Snap("advanced-setup");Click("Fullscreen");Ok(!w.D.S.Fullscreen,"and off again");Click("setup");Ok(w.Page=="setup-look"&&!Get("answer0").Chosen&&!Get("answer1").Chosen&&!Get("answer2").Chosen,"setup again, nothing chosen for a returning player");
            w.D.S.Volume=44;Click("next");Click("next");Click("next");s=LaunchCore.ReadSettings(w.D.Config);
            Ok(s.Volume==44&&s.RenderScale>1&&s.RayShadows==100,"without an answer everything stays");
            Click("back");Click("advanced");Click("setup");Click("answer1");Snap("setup-look-handheld");Click("next");Click("next");Click("next");Snap("setup-done-handheld");s=LaunchCore.ReadSettings(w.D.Config);
            Ok(s.Fullscreen&&LaunchCore.StartInfo(w.D.Root,s,"a","b",false).EnvironmentVariables["GH_FULLSCREEN"]=="1","handheld starts in full screen");
            Ok(s.RenderScale==3&&s.AmbientOcclusion==0&&s.BouncedColour==0&&s.RayShadows==0&&s.RayBounce==0&&s.SoftShadows>0&&s.Bloom>0&&s.Contrast>0&&s.Sharpening>0&&s.Anisotropy==16&&s.AntiAliasing=="SMAA"&&s.ReplaceTextures&&s.Widescreen&&s.Volume==44,"handheld leaves out only the costly light effects");
            Click("back");Click("advanced");Click("setup");Click("answer0");Click("next");Click("next");Click("next");s=LaunchCore.ReadSettings(w.D.Config);var full=Telly.Defaults();
            Ok(s.AmbientOcclusion==full.AmbientOcclusion&&s.AmbientOcclusion>0&&s.BouncedColour==full.BouncedColour&&s.RenderScale==full.RenderScale,"HD brings them back");
            Click("back");Click("advanced");Click("setup");Click("answer2");Click("next");Click("answer2");Click("next");Click("answer0");Click("next");Snap("setup-done-pad");s=LaunchCore.ReadSettings(w.D.Config);
            Ok(s.RenderScale==1&&!s.Widescreen&&!s.ReplaceTextures&&s.Bloom==0&&s.RayBounce>0&&s.Volume==44,"original look");
            Click("back");Click("graphics");Click("resettodefault");var d=Telly.Defaults();var now=w.D.S;
            Ok(now.Bloom==d.Bloom&&now.Bloom>0&&now.RenderScale==d.RenderScale&&now.SoftShadows==d.SoftShadows&&now.Widescreen,"reset puts the page back to the defaults");
            Ok(now.Volume==44&&now.RayBounce>0&&File.Exists(now.IsoPath)&&LaunchCore.ReadSettings(w.D.Config).Bloom==0,"reset leaves other pages alone and saves nothing yet");
            w.D.Load();
            foreach(var hot in Directory.GetFiles(ArtBuilder.Folder(),"*-hot.png"))using(var b=new Bitmap(hot)){
                int edge=0;for(int x=0;x<b.Width;x++)edge=Math.Max(edge,Math.Max(b.GetPixel(x,0).A,b.GetPixel(x,b.Height-1).A));for(int y=0;y<b.Height;y++)edge=Math.Max(edge,Math.Max(b.GetPixel(0,y).A,b.GetPixel(b.Width-1,y).A));
                Ok(edge<4,"light fades out before the edge: "+Path.GetFileName(hot));
            }
            fails=0;
        }catch(Exception e){Log("FAIL "+e);}
        finally{try{w.D.Load();}catch{}w.Close();}
    }
    static void Press(string row,Keys k,bool repeat=false){
        var b=Get(row);var m=Message.Create(b.Handle,0x100,(IntPtr)k,(IntPtr)(repeat?1<<30:0));
        b.PreProcessMessage(ref m);if(!b.IsDisposed)SendMessage(b.Handle,0x101,(IntPtr)k,IntPtr.Zero);
    }
    static void Mouse(string row,int down,int wp){var b=Get(row);IntPtr at=(IntPtr)((b.Height/2<<16)+b.Width/2);SendMessage(b.Handle,down,(IntPtr)wp,at);if(!b.IsDisposed)SendMessage(b.Handle,down+1,(IntPtr)(wp&~0xffff),at);}
    static string OwnKeys(string start){
        Click("controls");Click("keys");Ok(w.Page=="keys"&&w.D.S.Keys==""&&Get("key11").ReadValue()=="Space","keys page shows the original keys");Snap("keys");
        Click("key0");Ok(w.Waiting,"a click waits for a key");Snap("keys-waiting");
        Press("key0",Keys.Escape);Ok(!w.Waiting&&w.Page=="keys"&&w.D.S.Keys=="","Esc keeps the old key and the page");
        foreach(var no in new[]{Keys.F10,Keys.Menu,Keys.LWin}){if(!w.Waiting)Click("key0");Press("key0",no);Ok(w.Waiting&&w.D.S.Keys=="","refused: "+no);}
        Press("key0",Keys.I,true);Ok(w.Waiting&&w.D.S.Keys=="","a held key does not count");Press("key0",Keys.I);Ok(!w.Waiting&&Get("key0").ReadValue()=="I","a fresh press does");
        Click("key0");Click("key1");Ok(w.WaitingFor(Get("key1"))&&Get("key0").ReadValue()=="I","a click on another row changes to that one");Press("key1",Keys.Escape);
        Click("key11");Press("key11",Keys.Back);Ok(Get("key11").ReadValue()=="Backspace"&&Get("key12").ReadValue()=="Space"&&w.Hint.Contains("now uses Space"),"a key in use swaps");Snap("keys-swapped");
        Key("key11",Keys.Enter);Ok(w.Waiting,"Enter waits too");Press("key11",Keys.Enter);Ok(Get("key11").ReadValue()=="Enter"&&Get("key10").ReadValue()=="Backspace"&&!w.Waiting,"Enter can be chosen");
        Key("key11",Keys.Space);Ok(w.Waiting,"Space waits too");Press("key11",Keys.Space);Ok(Get("key11").ReadValue()=="Space"&&!w.Waiting,"Space can be chosen");
        Click("resettodefault");Ok(w.D.S.Keys==""&&Get("key0").ReadValue()=="W","reset gives the original keys back");
        var keys=new[]{Keys.ShiftKey,Keys.ControlKey,Keys.Tab,Keys.Up,Keys.Left,Keys.PageDown,Keys.Capital,Keys.Oem1,Keys.NumPad7,Keys.D1,Keys.Delete,Keys.Home,Keys.Add};
        for(int i=0;i<13;i++){Click("key"+(i+4));Press("key"+(i+4),keys[i]);if(w.Waiting||KeyMap.Read(w.D.S.Keys)[i+4]!=(int)keys[i])throw new Exception("key "+keys[i]);}
        Click("key17");Mouse("key17",0x204,2);Ok(Get("key17").ReadValue()=="Right click","right click");
        Click("key18");Mouse("key18",0x207,16);Ok(Get("key18").ReadValue()=="Middle click","middle click");
        Click("key19");Mouse("key19",0x20B,0x10020);Ok(Get("key19").ReadValue()=="Mouse 4","side button");
        Click("key20");Click("key20");Ok(Get("key20").ReadValue()=="Left click"&&!w.Waiting,"left click on the waiting row");
        Click("key21");Press("key21",Keys.K);Press("key21",Keys.J);Ok(Get("key21").ReadValue()=="K","nothing changes without a click first");
        for(int i=0;i<4;i++){Click("key"+i);Press("key"+i,new[]{Keys.I,Keys.M,Keys.J,Keys.L}[i]);}
        var all=KeyMap.Read(w.D.S.Keys);Ok(all.Distinct().Count()==22&&!all.Intersect(KeyMap.Original).Except(new[]{9,0x26,0x25}).Any(),"all 22 actions changed, none twice");Snap("keys-own");
        foreach(string bad in new[]{"87","x",w.D.S.Keys+",9",w.D.S.Keys.Replace("73,","27,"),w.D.S.Keys.Replace("73,","77,")})Ok(KeyMap.Read(bad).SequenceEqual(KeyMap.Original),"damaged list means the original keys");
        var plain=w.D.S.Keys;w.D.S.Keys="";Ok(!LaunchCore.StartInfo(w.D.Root,w.D.S,"a","b",false).EnvironmentVariables.ContainsKey("GH_KEYS"),"original keys pass nothing on");w.D.S.Keys=plain;
        Press("key0",Keys.Escape);Ok(w.Page=="controls","Esc returns to Controls");Ok(KeyMap.Names(plain,18,19,20,21)=="Your own keys"&&KeyMap.Names(plain,0,1,2,3)=="I  J  M  L"&&KeyMap.Names("",15,16)=="R  /  V","key lists stay readable, White is R and Black is V");Snap("controls-own");w.ClientSize=new Size(960,540);Click("keys");Snap("keys-small");w.ClientSize=new Size(1280,720);
        Ok(start==Digest(w.D.Config),"keys staged until Apply");File.WriteAllText(Path.Combine(evidence,"keys.txt"),plain);return plain;
    }
    static async Task Exercise(){
        await Task.Yield();
        try{
            w.ClientSize=new Size(1280,720);
            await Until(()=>w.Ready);
            Ok(w.Page=="home"&&w.Ready,"actual form opened, mounted ISO recognized by content");
            string start=Digest(w.D.Config);
            Snap("fixture-home");foreach(var n in new[]{"play","disc","graphics","audio"}){var c=Get(n);c.Hot=true;c.BringToFront();Snap("glow-"+n);c.Hot=false;w.Invalidate(true);}
            w.ClientSize=new Size(960,540);
            Snap("home-small");
            w.ClientSize=new Size(1280,720);
            Key("graphics",Keys.Enter);
            Ok(w.Page=="graphics","Enter opens focused destination");
            Key("RenderScale",Keys.Right);
            Ok(w.D.S.RenderScale==8,"keyboard steps across supported values");
            Key("RenderScale",Keys.Left);
            Key("RenderScale",Keys.Escape);
            Ok(w.Page=="home"&&!w.D.Dirty,"Escape returns with correct edit state");
            w.KeysShown=false;
            Click("graphics");
            Ok(w.Page=="graphics","mouse to Graphics");
            Snap("graphics");
            w.ClientSize=new Size(960,540);
            Snap("graphics-small");
            w.ClientSize=new Size(1280,720);
            Click("audio");Snap("audio");
            Key("Volume",Keys.PageDown);
            Ok(w.D.S.Volume==95,"slider keyboard adjustment");
            Key("Volume",Keys.End);
            Ok(w.D.S.Volume==100,"slider upper bound");
            Key("advanced",Keys.Enter);
            Key("ReplaceTextures",Keys.Space);
            Ok(!w.D.S.ReplaceTextures,"keyboard Space toggles HD textures once");
            Key("ReplaceTextures",Keys.Space);
            Click("controls");Snap("controls");Get("audio").Hot=true;Snap("glow-tab");Get("audio").Hot=false;
            Click("advanced");Snap("advanced");
            Click("disc");Snap("disc");
            Ok(start==Digest(w.D.Config),"browsing all pages writes nothing");
            var iso=(TextBox)w.Controls["IsoPath"];var old=iso.Text;
            iso.Text=Path.Combine(fixture,"invalid.iso");
            await Until(()=>!w.Checking);
            Ok(!w.Ready,"invalid ISO rejected");
            Click("back");Snap("invalid-iso");
            Click("ready");((TextBox)w.Controls["IsoPath"]).Text=old;
            await Until(()=>w.Ready);
            Get("GameLanguage").Step(1);
            await Until(()=>w.Ready);
            Click("graphics");
            Get("FrameRate").Step(-100);
            Get("RenderScale").Step(-1);
            Get("FrameRate").Focus();
            w.KeysShown=true;Snap("focus");
            Click("Widescreen");
            Click("AmbientOcclusion",.68);
            Ok(w.D.S.GameLanguage=="fr"&&w.D.S.FrameRate==0&&w.D.S.RenderScale==5&&!w.D.S.Widescreen&&w.D.S.AmbientOcclusion!=55,"language, cap, scale, checkbox and mouse slider");
            Click("controls");Get("StickDeadZone").Step(-3);Get("GameFov").Step(5);Get("FirstPersonFov").Step(4);
            Click("audio");Get("Volume").Step(-12);Get("RoomEcho").Step(-10);Get("Speakers").Step(1);Get("Speakers").Step(1);
            Ok(w.D.S.Speakers==3&&Get("Speakers").ReadValue()=="3D headphones","3D headphones can be chosen");Get("Speakers").Focus();w.KeysShown=true;Snap("headphones");w.KeysShown=false;Get("Speakers").Step(-1);
            string own=OwnKeys(start);
            Click("advanced");Get("RayBounce").Step(62);Click("RayShadows");
            Ok(w.D.S.RayShadows==100&&Get("RayShadows").ReadValue()=="On","RT shadows switch on with the mouse");
            Key("RayShadows",Keys.Space);
            Ok(w.D.S.RayShadows==0&&Get("RayShadows").ReadValue()=="Off","RT shadows switch off with Space");
            w.D.S.RayShadows=60;Ok(Get("RayShadows").ReadValue()=="On","an old in-between amount shows as on");
            Key("RayShadows",Keys.Right);Snap("advanced-on");
            Click("BroadOcclusion");Click("ReplaceTextures");Click("DumpTextures");
            Ok(start==Digest(w.D.Config),"edits staged until Apply");
            Click("apply");
            var d=new Session(fixture,false);
            Ok(d.S.Keys==own&&own!="","own keys saved and read again");
            Ok(!w.D.Dirty&&d.S.Volume==88&&d.S.FrameRate==0&&d.S.RoomEcho==90&&d.S.StickDeadZone==27&&d.S.RayBounce==62,"Apply and fresh load");
            Ok(File.Exists(w.D.LastBackup)&&Digest(w.D.LastBackup)==start,"byte-exact backup");
            Ok(File.ReadAllText(d.Config).Contains("\"extra\":[1,\"kept\",true]"),"unknown nested settings survived");
            Click("hd");
            await Until(()=>File.Exists(Path.Combine(fixture,"hd.args")));
            await Task.Delay(100);
            Ok(File.ReadAllLines(Path.Combine(fixture,"hd.args")).SequenceEqual(new[]{"--iso",old}),"HD tool stub received exact --iso and working directory");
            Click("back");Click("play");
            await Until(()=>!w.Busy);
            string[] info=File.ReadAllLines(Path.Combine(d.Native,"dummy.args"));
            string[] expect={"GH_KEYS="+own,"GH_GAME_LANGUAGE=fr","GH_ISO_PATH="+old,"GH_RT_BOUNCE=62","GH_RT_SHADOWS=100","GH_FRAME_RATE="+d.S.Cap,"GH_AO_WIDE=0","GH_VOLUME=88","GH_REVERB=90","GH_FOV=91","GH_FIRST_FOV=128","GH_STICK_DEAD_ZONE=27","GH_HD_TEXTURES=0","GH_SPEAKERS=2","GH_RENDER_SCALE=5","GH_WIDESCREEN=0","GH_TEXTURE_DUMP="+LaunchCore.TextureDumpFolder(fixture),"GH_TEXTURE_REPLACE="+LaunchCore.TextureReplaceFolder(fixture),"GH_NO_AUDIO_CAPTURE=1","GH_MENU_SETTINGS="+d.Menu,"GH_SCREENSHOTS="+Path.Combine(fixture,"screenshots"),"cwd="+d.Native};
            foreach(string entry in expect)if(!info.Contains(entry))throw new Exception("Missing child setting "+entry);
            Ok(info[2]=="43200"&&Path.GetFileName(info[1])=="report.txt"&&Digest(info[0])==LaunchCore.XbeHash&&!info.Any(x=>x.StartsWith("GH_FOREIGN_FLAG=")||x.StartsWith("GH_STORAGE_NAME=")),"Play to dummy child, 21 environment/CWD checks, args, XBE hash and flag scrubbing");
            string logs=Path.GetDirectoryName(info[1]);
            Ok(File.ReadAllText(Path.Combine(logs,"stdout.txt")).Trim()=="dummy stdout"&&File.ReadAllText(Path.Combine(logs,"stderr.txt")).Trim()=="dummy stderr"&&!File.ReadAllText(Path.Combine(logs,"settings.json")).Contains(":\\"),"dual pipe logs and redacted settings");
            Ok(w.D.Pending&&w.D.S.RoomEcho==67&&w.D.S.RayBounce==30&&w.D.S.RayShadows==100&&w.D.S.Volume==56&&LaunchCore.ReadSettings(d.Config).Volume==88,"dummy exit 6 and F10 preview without disk commit");
            Click("audio");Click("apply");
            Ok(!File.Exists(d.Menu)&&Directory.GetFiles(fixture,"in-game-settings.txt.telly-*.bak").Length==1&&LaunchCore.ReadSettings(d.Config).Volume==56,"F10 commit and archive");
            File.WriteAllText(d.Menu,"Volume=32\n");
            await Until(()=>w.D.S.Volume==32);
            Ok(File.Exists(d.Menu),"idle auto-refresh stages F10 without deleting it");
            Click("apply");
            Get("Volume").Step(3);
            File.WriteAllText(d.Menu,"Volume=75\n");
            await Until(()=>w.D.Stale);
            bool rejected=false;try{w.D.Apply();}catch(IOException){rejected=true;}
            Ok(rejected&&w.D.S.Volume==35&&File.ReadAllText(d.Menu)=="Volume=75\n","pending edit conflict guard");
            w.D.Load();Click("revert");
            Ok(w.D.S.Volume==75&&!w.D.Stale,"Revert reload");
            Ok(File.Exists(d.Menu),"revert leaves pending input intact");
            for(int i=0;i<8;i++){w.D.S.Volume=40+i;w.D.Apply();}Ok(Directory.GetFiles(fixture,"launcher-settings.json.telly-*.bak").Length==5&&File.Exists(w.D.LastBackup)&&LaunchCore.ReadSettings(w.D.Config).Volume==47,"only the newest five backups are kept");
            Log("PASS  finished without a real game or upscaler");fails=0;
        }catch(Exception e){Log("FAIL "+e);}
        finally{
            try{w.D.Load();}catch{}
            w.Busy=false;w.Close();
        }
    }
    // The start without a window, as other launchers use it, with the stand-in for the game.
    // A tiny disc image with nothing but a program file, at the start or after a video partition.
    static string Image(string name,byte[] xbe,long start){
        string path=Path.Combine(fixture,name);
        using(var f=File.Create(path)){
            f.SetLength(start+64*2048+xbe.Length);var head=new byte[2048];var sign=System.Text.Encoding.ASCII.GetBytes("MICROSOFT*XBOX*MEDIA");
            sign.CopyTo(head,0);sign.CopyTo(head,0x7ec);BitConverter.GetBytes(40u).CopyTo(head,20);BitConverter.GetBytes(2048u).CopyTo(head,24);
            f.Position=start+32*2048;f.Write(head,0,2048);
            var dir=new byte[2048];for(int i=0;i<dir.Length;++i)dir[i]=0xff;var file="default.xbe";
            new byte[4].CopyTo(dir,0);BitConverter.GetBytes(64u).CopyTo(dir,4);BitConverter.GetBytes((uint)xbe.Length).CopyTo(dir,8);dir[12]=0x80;dir[13]=(byte)file.Length;
            System.Text.Encoding.ASCII.GetBytes(file).CopyTo(dir,14);f.Position=start+40*2048;f.Write(dir,0,2048);
            f.Position=start+64*2048;f.Write(xbe,0,xbe.Length);
        }
        return path;
    }
    static void Untouched(string iso){
        byte[] known;using(var f=File.OpenRead(iso))known=LaunchCore.ReadExecutable(f);
        Ok(LaunchCore.Hash(known)==LaunchCore.XbeHash,"the known program file");
        var plain=(byte[])known.Clone();plain[LaunchCore.MediaCheckAt]=0x7d;
        Ok(LaunchCore.Hash(plain)==LaunchCore.UntouchedXbeHash,"undoing the one byte gives the untouched program file");
        foreach(long start in LaunchCore.PartitionOffsets){
            string image=Image("untouched.iso",plain,start),before=Digest(image),cache=Path.Combine(fixture,"untouched-cache");
            Ok(DiscInfo.Inspect(image).Supported,"untouched disc accepted, game partition at "+start.ToString("x"));
            Ok(Digest(LaunchCore.PrepareDisc(image,cache))==LaunchCore.XbeHash&&Digest(image)==before,"the game gets the program file it was made with and the image is not written to");
            Directory.Delete(cache,true);File.Delete(image);
        }
        foreach(int at in new[]{0x2000,LaunchCore.MediaCheckAt,known.Length-1}) foreach(var from in new[]{known,plain}){
            var odd=(byte[])from.Clone();odd[at]^=0x55;string image=Image("changed.iso",odd,0);var info=DiscInfo.Inspect(image);bool refused=false;
            try{LaunchCore.PrepareDisc(image,Path.Combine(fixture,"changed-cache"));}catch(InvalidDataException){refused=true;}
            Ok(!info.Supported&&refused&&info.Message.Contains(Digest(image,64*2048).Substring(0,8))&&!Directory.Exists(Path.Combine(fixture,"changed-cache")),"any other change refused, with its checksum: "+at.ToString("x"));
            File.Delete(image);
        }
    }
    static string Digest(string file,int from){return LaunchCore.Hash(File.ReadAllBytes(file).Skip(from).ToArray());}
    static void Alone(string iso){
        string root=Path.Combine(fixture,"alone"),native=Path.Combine(root,"build","native"),cfg=Path.Combine(root,"launcher-settings.json"),bad=Path.Combine(root,"bad.iso");
        Directory.CreateDirectory(native);File.WriteAllText(Path.Combine(root,"fixture.tag"),"test");File.WriteAllText(bad,"invalid");
        Environment.SetEnvironmentVariable("RECOMPLAUNCHER","1");
        try{
            Ok(Unattended.Run(new[]{"--play","--iso="+iso},root)==Unattended.Missing,"without a window: missing game files have their own code");
            File.Copy(Path.Combine(here,"tests","Dummy.exe"),Path.Combine(native,"ghoulies-native.exe"));File.WriteAllText(Path.Combine(native,"ghoulies_runtime.dll"),"x");
            Ok(Unattended.Run(new[]{"--prepare","--iso="+bad},root)==Unattended.Disc&&!File.Exists(cfg),"without a window: wrong disc refused, nothing saved");
            Ok(Unattended.Run(new[]{"--play","--nonsense"},root)==Unattended.Failed,"without a window: unknown argument refused");
            File.WriteAllText(cfg,"{\"Volume\":70}");
            Ok(Unattended.Run(new[]{"--prepare","--iso="+iso},root)==0,"without a window: prepared");
            var s=LaunchCore.ReadSettings(cfg);var d=Telly.Defaults();
            Ok(s.Volume==70&&s.RenderScale==d.RenderScale&&s.Bloom==d.Bloom&&s.RayBounce==0&&s.RayShadows==0&&s.IsoPath==iso,"first settings are HD and keep what was set before");
            string once=Digest(cfg);Ok(Unattended.Run(new[]{"--prepare","--iso="+iso},root)==0&&Digest(cfg)==once,"a second time changes nothing");
            Ok(Unattended.Run(new[]{"--play","--iso",iso},root)==0,"without a window: played, normal end is 0");
            s=LaunchCore.ReadSettings(cfg);
            Ok(s.Volume==56&&s.RoomEcho==67&&s.RayShadows==100&&!File.Exists(Path.Combine(root,"in-game-settings.txt")),"what F10 changed is in the settings afterwards");
            var env=File.ReadAllLines(Path.Combine(native,"dummy.args"));
            Ok(env.Contains("GH_ISO_PATH="+iso)&&env.Contains("GH_VOLUME=70")&&!env.Any(x=>x.StartsWith("GH_STORAGE_NAME=")),"the game got the disc and the settings");
            Ok(Unattended.Run(new[]{"--play"},root)==0,"without --iso the last disc is used");
            // Every setting recomplauncher.json names exists, and every value it can write is accepted.
            var json=new JavaScriptSerializer();var file=json.Deserialize<Dictionary<string,object>>(File.ReadAllText(Path.Combine(here,"..","recomplauncher.json")));int tried=0;
            foreach(Dictionary<string,object> row in (System.Collections.ArrayList)file["settings"]){
                var values=new List<KeyValuePair<string,string>>();
                foreach(var x in (Dictionary<string,object>)row["defaults"])values.Add(new KeyValuePair<string,string>(x.Key,(string)x.Value));
                if(row.ContainsKey("choices"))foreach(Dictionary<string,object> c in (System.Collections.ArrayList)row["choices"])foreach(var x in (Dictionary<string,object>)c["set"])values.Add(new KeyValuePair<string,string>(x.Key,(string)x.Value));
                else{var sl=(Dictionary<string,object>)row["slider"];foreach(string end in new[]{"min","max"})values.Add(new KeyValuePair<string,string>((string)sl["key"],sl[end].ToString()));}
                foreach(var v in values){
                    if(typeof(Settings).GetField(v.Key)==null)throw new Exception("recomplauncher.json names an unknown setting: "+v.Key);
                    var got=json.Deserialize<Settings>("{\""+v.Key+"\":"+v.Value+"}");var field=typeof(Settings).GetField(v.Key);var before=field.GetValue(got);got.Validate();if(!before.Equals(field.GetValue(got)))throw new Exception("recomplauncher.json value not taken: "+v.Key+"="+v.Value);tried++;
                }
            }
            Ok(tried>90,"recomplauncher.json: all "+tried+" setting values are known and valid");
        }finally{Environment.SetEnvironmentVariable("RECOMPLAUNCHER",null);}
    }
    [STAThread] static int Main(){
        Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        Directory.CreateDirectory(evidence);
        File.WriteAllText(transcript,DateTime.UtcNow.ToString("o")+"\n");
        Directory.CreateDirectory(fixture);
        try{
            var live=new Session(Environment.GetEnvironmentVariable("GHOULIES_TEST_GAME")??here,false);
            var iso=live.S.IsoPath;
            Ok(!live.Dirty&&!File.ReadAllText(live.Config).Contains("\"Keys\""),"settings from before own keys do not count as edited");
            var p=live.Target("cache.xbe","report.txt");
            Ok(p.FileName==Path.Combine(live.Native,"ghoulies-native.exe")&&p.WorkingDirectory==live.Native&&!p.EnvironmentVariables.ContainsKey("GH_THROW_TRACE")&&p.EnvironmentVariables["GH_FRAME_RATE"]==live.S.Cap.ToString()&&File.Exists(p.FileName)&&File.Exists(Path.Combine(live.Native,"ghoulies_runtime.dll")),"read-only launch plan resolves runtime and current cap");
            string beside=Path.Combine(fixture,"beside");Directory.CreateDirectory(Path.Combine(beside,"build","native"));
            bool alone=false;try{Session.FindRoot(beside);}catch(FileNotFoundException){alone=true;}Ok(alone,"launcher on its own says what is missing");
            File.WriteAllText(Path.Combine(beside,"build","native","ghoulies-native.exe"),"x");File.WriteAllText(Path.Combine(beside,"build","native","ghoulies_runtime.dll"),"x");
            Ok(Session.FindRoot(beside)==beside,"launcher beside a game uses that game");
            Ok(live.Hd().Arguments=="--iso "+LaunchCore.Quote(iso),"HD plan");
            foreach(var lang in GameLanguages.Codes)Ok(Session.Inspect(iso,lang).Supported,"ISO "+lang);
            Untouched(iso);
            Alone(iso);
            Ok(Settings.RateFor(59)==60&&Settings.RateFor(143)==144&&Settings.RateFor(119)==120&&Settings.RateFor(240)==240&&Settings.RateFor(0)==60,"automatic cap boundaries");
            string cfg=Path.Combine(fixture,"launcher-settings.json");
            var json=new JavaScriptSerializer();
            Environment.SetEnvironmentVariable("GH_FOREIGN_FLAG","1");
            var input=new Settings{IsoPath=iso,GameLanguage="en",FrameRate=100,RenderScale=6,Widescreen=true,RayBounce=0,RayShadows=0,StickDeadZone=30,AntiAliasing="SMAA",Fxaa=true,Anisotropy=16,FineImage=true,CompactDepth=true,Bloom=40,Sharpening=60,Contrast=75,AmbientOcclusion=55,SoftShadows=40,BouncedColour=30,PerfOverlay=true};
            string initial=json.Serialize(input).TrimEnd('}')+",\"Future\":{\"extra\":[1,\"kept\",true]}}";
            File.WriteAllText(cfg,initial);
            var test=new Session(fixture,false);
            File.AppendAllText(cfg," ");
            test.S.Volume=80;
            bool caught=false;
            try{test.Apply();}catch(IOException){caught=true;}
            Ok(caught&&File.ReadAllText(cfg)==initial+" ","concurrent config update refused");
            File.WriteAllText(cfg,initial);
            test.Load();
            var profile=new Session(fixture,true);
            Ok(profile.Target("cache.xbe","report.txt").EnvironmentVariables["GH_STORAGE_NAME"]=="test-run","test profile switch");
            File.WriteAllText(Path.Combine(fixture,"fixture.tag"),"test");
            File.WriteAllText(Path.Combine(fixture,"invalid.iso"),"invalid");
            Directory.CreateDirectory(test.Native);
            string dummy=Path.Combine(here,"tests","Dummy.exe");
            File.Copy(dummy,Path.Combine(test.Native,"ghoulies-native.exe"));
            File.Copy(dummy,Path.Combine(fixture,"Ghoulies HD Textures.exe"));
            File.WriteAllText(Path.Combine(test.Native,"ghoulies_runtime.dll"),"inert test marker");
            string art=ArtBuilder.Folder(),none=Path.Combine(fixture,"no-hd");
            if(Directory.Exists(art))Directory.Delete(art,true);
            Ok(!ArtBuilder.Ready(art,none,false),"art missing at the first start");
            Ok(Telly.ScreenScale(1920,1080)==5&&Telly.ScreenScale(2560,1440)==6&&Telly.ScreenScale(3440,1440)==6&&Telly.ScreenScale(3840,2160)==6&&Telly.ScreenScale(1280,800)==4,"HD draws more than the screen shows");
            bool wrong=false;string bad=Path.Combine(fixture,"bad.iso");
            using(var f=File.Create(bad))f.SetLength(200*2048);
            try{ArtBuilder.Make(bad,art,none,(s,d)=>{});}catch(InvalidDataException){wrong=true;}
            Ok(wrong&&!Directory.Exists(art)&&!Directory.Exists(art+".part"),"a wrong disc leaves no art behind");
            Directory.CreateDirectory(Path.Combine(fixture,"new"));var blank=new Session(Path.Combine(fixture,"new"),false);blank.S.IsoPath=iso;
            using(var f=new FirstWindow(blank,art,none)){
                f.StartPosition=FormStartPosition.Manual;f.Location=new Point(-12000,-12000);f.ShowInTaskbar=false;
                Ok(f.ShowDialog()==DialogResult.OK&&ArtBuilder.Ready(art,none,true)&&Directory.GetFiles(art,"*.png").Length>=50,"first window makes the art from the disc and closes");
            }
            Ok(!File.Exists(blank.Config),"nothing saved before the questions");
            using(w=new Telly(blank){Newcomer=true}){
                w.StartPosition=FormStartPosition.Manual;w.Location=new Point(-12000,-12000);w.ShowInTaskbar=false;
                w.Shown+=async delegate{await Answer();};Application.Run(w);
            }
            if(fails!=0)return fails;fails=1;
            using(w=new Telly(test)){
                w.StartPosition=FormStartPosition.Manual;w.Location=new Point(-12000,-12000);
                w.ShowInTaskbar=false;
                w.Shown+=async delegate{await Exercise();};
                Application.Run(w);
            }
        }catch(Exception e){Log("FAIL "+e);fails=1;}
        finally{
            string xbe=Path.Combine(fixture,"native-storage","launcher-cache","default.xbe");
            if(File.Exists(xbe)&&Digest(xbe)==LaunchCore.XbeHash)File.Delete(xbe);
        }
        return fails;
    }
}
