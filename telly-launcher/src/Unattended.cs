// SPDX-License-Identifier: GPL-2.0-only
// Starting without the launcher's window, for other launchers and shortcuts:
//   Ghoulies.exe --prepare --iso=DISC   checks the disc and writes the first settings; prints "progress" lines
//   Ghoulies.exe --play --iso=DISC      starts the game straight away and ends with it
// Without --iso the disc of the last time is used. recomplauncher.json describes both for RecompLauncher.
using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;

internal static class Unattended {
    // The exit codes recomplauncher.json explains. The game's own codes are passed on as they are; it has none from 12 to 19.
    public const int Disc=12,Missing=13,Failed=14,Running=15;
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool AllowSetForegroundWindow(int process);
    public static bool Wanted(string[] args){return args.Any(a=>a=="--play"||a=="--prepare");}
    static void Print(string line){
        // No console of our own: whoever started us may read along, in UTF-8.
        try{byte[] b=new UTF8Encoding(false).GetBytes(line.Replace("\r","").Replace("\n"," ")+"\n");using(var o=Console.OpenStandardOutput()){o.Write(b,0,b.Length);o.Flush();}}catch(IOException){}
    }
    static int Stop(int code,string why,bool play){
        Print(why);
        if(play&&Environment.GetEnvironmentVariable("RECOMPLAUNCHER")!="1")MessageBox.Show(why,About.Name+"   |   Unofficial fan project",MessageBoxButtons.OK,MessageBoxIcon.Warning);
        return code;
    }
    public static int Run(string[] args,string here){
        bool play=args.Contains("--play"),prepare=args.Contains("--prepare"),test=false;string iso=null;Session d=null;
        try{
            for(int i=0;i<args.Length;i++){
                if(args[i]=="--play"||args[i]=="--prepare")continue;
                if(args[i]=="--test-profile")test=true;
                else if(args[i].StartsWith("--iso="))iso=args[i].Substring(6);
                else if(args[i]=="--iso"&&i+1<args.Length)iso=args[++i];
                else throw new ArgumentException("Unknown argument: "+args[i]);
            }
            if(play&&prepare)throw new ArgumentException("Use --play or --prepare, not both.");
            d=new Session(Session.FindRoot(here),test);
            return play?Play(d,iso):Prepare(d,iso);
        }
        catch(FileNotFoundException e){return Stop(Missing,e.Message,play);}
        catch(Exception e){return Stop(d!=null&&d.GameCode!=0&&d.GameCode!=6?d.GameCode:Failed,e.Message,play);}
    }
    // Null when the disc is the right one, else what is wrong with it.
    static string Wrong(Session d,string iso){
        if(!String.IsNullOrWhiteSpace(iso))d.S.IsoPath=Path.GetFullPath(iso.Trim());
        if(d.S.IsoPath.Length==0)return "No disc image was given.";
        if(!File.Exists(d.S.IsoPath))return "The disc image is no longer where it was. Choose it again.";
        var info=Session.Inspect(d.S.IsoPath,d.S.GameLanguage);
        return info.Supported?null:"This one does not work: it has to be the USA release. "+info.Message;
    }
    static int Prepare(Session d,string iso){
        Print("progress 0.1 Checking your disc image");
        d.FirstSettings();
        string wrong=Wrong(d,iso);
        if(wrong!=null){Print("wrong-input game "+wrong);return Disc;}
        string cache=Path.Combine(d.Root,"native-storage","launcher-cache"),xbe=Path.Combine(cache,"default.xbe");
        bool done=File.Exists(xbe)&&LaunchCore.Hash(File.ReadAllBytes(xbe))==LaunchCore.XbeHash&&File.Exists(d.Config)&&!d.Dirty;
        if(!done){LaunchCore.PrepareDisc(d.S.IsoPath,cache,d.S.GameLanguage);d.Apply();}
        Print(done?"progress 1 Already built":"progress 1 Ready");
        return 0;
    }
    static int Play(Session d,string iso){
        d.FirstSettings();
        string wrong=Wrong(d,iso);
        if(wrong!=null)return Stop(Disc,wrong,true);
        string since=LaunchCore.RunningGame(d.Root);
        if(since!=null)return Stop(Running,"This copy of the game is still running (started at "+since+"). A second one would use the same saves.",true);
        AllowSetForegroundWindow(-1);   // we were started from the front window; the game may come to the front in our place
        try{Task.Run(()=>d.Play(s=>{})).GetAwaiter().GetResult();}
        finally{
            // What F10 changed belongs in the settings now: no window of ours will ask.
            try{if(d.Pending)d.Apply();}catch(IOException){}catch(UnauthorizedAccessException){}
            try{ShortLog(d);}catch(IOException){}catch(UnauthorizedAccessException){}
        }
        return 0;
    }
    // logs\ghoulies.log: the start and the end of the last run's report, small enough to send along.
    static void ShortLog(Session d){
        if(d.LastLogs==null)return;
        string report=Path.Combine(d.LastLogs,"report.txt");if(!File.Exists(report))return;
        const int head=65536,tail=262144;
        using(var r=new FileStream(report,FileMode.Open,FileAccess.Read,FileShare.ReadWrite))using(var w=new FileStream(Path.Combine(d.Logs,"ghoulies.log"),FileMode.Create,FileAccess.Write)){
            if(r.Length<=head+tail){r.CopyTo(w);return;}
            var b=new byte[head];int n=r.Read(b,0,head);w.Write(b,0,n);
            var cut=Encoding.ASCII.GetBytes("\r\n... the middle is in "+Path.GetFileName(d.LastLogs)+"\\report.txt ...\r\n");w.Write(cut,0,cut.Length);
            r.Position=r.Length-tail;r.CopyTo(w);
        }
    }
}
