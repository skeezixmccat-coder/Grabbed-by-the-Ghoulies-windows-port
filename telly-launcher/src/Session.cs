// SPDX-License-Identifier: GPL-2.0-only
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Diagnostics;
using System.Web.Script.Serialization;

internal sealed class Session {
    // The game this launcher lies next to. Started from inside the ZIP, Windows unpacks only the launcher.
    public static string FindRoot(string here){
        foreach(var part in new[]{"ghoulies-native.exe","ghoulies_runtime.dll"})
            if(!File.Exists(Path.Combine(here,"build","native",part)))
                throw new FileNotFoundException("The game's own files are not beside the launcher ("+part+" is missing).\n\nExtract the whole ZIP to a folder first, then start Ghoulies.exe from that folder. If you did, your antivirus may have removed the file.");
        return here;
    }
    public readonly string Root, Config, Menu, Native, Logs;
    public readonly bool TestProfile;
    string baseline, menuHash, original;
    Dictionary<string,object> raw;
    public Settings S;
    public bool Stale;
    public bool Pending {get{return menuHash!=null;}}
    public bool Dirty {get{return original!=OnlyValues(S);}}
    public string LastBackup;
    public int GameCode;      // how the last game ended, and where its logs are
    public string LastLogs;
    static readonly JavaScriptSerializer Json=new JavaScriptSerializer();
    public Session(string root,bool test) {
        Root=Path.GetFullPath(root);
        Config=Path.Combine(Root,"launcher-settings.json");
        Menu=LaunchCore.MenuSettingsFile(Root);
        Native=Path.Combine(Root,"build","native");
        Logs=Path.Combine(Root,"logs");
        TestProfile=test;
        Load();
    }
    static byte[] Read(string path) {
        try {
            using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read|FileShare.Delete)) {
                if(f.Length>2097152)throw new InvalidDataException("The settings file is too large to read safely.");
                using(var r=new BinaryReader(f))return r.ReadBytes((int)f.Length);
            }
        } catch(FileNotFoundException){return null;}
    }
    static string Hash(byte[] b){return b==null?null:LaunchCore.Hash(b);}
    static string Decode(byte[] b){using(var r=new StreamReader(new MemoryStream(b),new UTF8Encoding(false,true),true))return r.ReadToEnd();}
    static string OnlyValues(Settings s) {
        // The computed cap can change when the display changes. That is not an edit.
        return String.Join("\n",typeof(Settings).GetFields().Where(f=>!f.IsStatic).OrderBy(f=>f.Name,StringComparer.Ordinal).Select(f=>f.Name+"="+f.GetValue(s)));   // .NET promises no order and really changes it
    }
    public void Load() {
        var cfg=Read(Config);var menu=Read(Menu);
        string json=cfg==null?"{}":Decode(cfg);
        var values=Json.Deserialize<Dictionary<string,object>>(json);
        var s=Json.Deserialize<Settings>(json);
        if(values==null||s==null)throw new InvalidDataException("The settings are empty. No changes made.");
        s.AmbientOcclusion=Math.Min(s.AmbientOcclusion,100);
        s.BouncedColour=Math.Min(s.BouncedColour,100);
        s.Validate();
        if(menu!=null)LaunchCore.MergeMenu(Decode(menu).Split(new[]{'\n','\r'},StringSplitOptions.RemoveEmptyEntries),s);
        raw=values;baseline=Hash(cfg);menuHash=Hash(menu);S=s;original=OnlyValues(S);Stale=false;
    }
    // Nothing chosen yet: the look the first questions recommend. Settings another program already wrote stay.
    public void FirstSettings() {
        if(raw.ContainsKey("RenderScale"))return;
        var all=Json.Deserialize<Dictionary<string,object>>(Json.Serialize(Telly.Defaults()));
        foreach(var item in raw)all[item.Key]=item.Value;
        S=Json.Deserialize<Settings>(Json.Serialize(all));S.Validate();
    }
    public bool Changed(){return Hash(Read(Config))!=baseline||Hash(Read(Menu))!=menuHash;}
    static IOException Conflict(){return new IOException("The settings changed in another window. Nothing further was applied. Use Revert to reload before editing.");}
    public void Check() {
        if(Stale||Changed()){Stale=true;throw Conflict();}
    }
    public void Apply() {
        S.Validate();
        using(var gate=new Mutex(false,@"Local\GhouliesTelly." + LaunchCore.Hash(Encoding.UTF8.GetBytes(Config.ToUpperInvariant())))) {
            try {if(!gate.WaitOne(0))throw new IOException("Another launcher is saving. Try again.");} catch(AbandonedMutexException){}
            try {
                Check();
                if(!Dirty&&!Pending&&baseline!=null)return;
                var known=Json.Deserialize<Dictionary<string,object>>(Json.Serialize(S));
                var merged=new Dictionary<string,object>(raw);
                foreach(var item in known) {
                    foreach(string k in merged.Keys.Where(key=>key!=item.Key&&String.Equals(key,item.Key,StringComparison.OrdinalIgnoreCase)).ToList())merged.Remove(k);
                    merged[item.Key]=item.Value;
                }
                byte[] bytes=new UTF8Encoding(false).GetBytes(Json.Serialize(merged));
                string token=DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-fff")+"-"+Guid.NewGuid().ToString("N");
                string backup=Config+".telly-"+token+".bak", temp=Config+".telly-"+token+".tmp";
                string kept=Menu+".telly-"+token+".bak";
                try {
                    using(var w=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                        w.Write(bytes,0,bytes.Length);w.Flush(true);
                    }
                    Check();
                    if(baseline==null)LaunchCore.Patiently(()=>File.Move(temp,Config));
                    else {
                        LaunchCore.Patiently(()=>File.Replace(temp,Config,backup));
                        LastBackup=backup;
                        // Detect even an external replace between the final check and the swap.
                        if(Hash(Read(backup))!=baseline){
                            Stale=true;
                            if(Hash(Read(Config))==Hash(bytes)) {
                                string restore=temp+".restore";
                                File.Copy(backup,restore);
                                File.Replace(restore,Config,backup+".displaced");
                            }
                            throw Conflict();
                        }
                    }
                    if(Hash(Read(Config))!=Hash(bytes)){Stale=true;throw Conflict();}
                    if(Pending) {
                        if(Hash(Read(Menu))!=menuHash){Stale=true;throw Conflict();}
                        File.Move(Menu,kept);
                        if(Hash(Read(kept))!=menuHash){
                            if(!File.Exists(Menu))File.Move(kept,Menu);
                            Stale=true;throw Conflict();
                        }
                    }
                    baseline=Hash(bytes);menuHash=null;raw=merged;original=OnlyValues(S);
                    Check();
                    Tidy(Config);Tidy(Menu);
                } finally { if(File.Exists(temp))LaunchCore.Patiently(()=>File.Delete(temp)); }
            } finally {gate.ReleaseMutex();}
        }
    }
    // Every change of settings leaves a backup. The newest five of each kind are enough.
    static void Tidy(string file) {
        try {
            foreach(string old in Directory.GetFiles(Path.GetDirectoryName(file),Path.GetFileName(file)+".telly-*.bak").OrderByDescending(f=>f,StringComparer.Ordinal).Skip(5))File.Delete(old);
        } catch(IOException){} catch(UnauthorizedAccessException){}
    }
    public static DiscInfo Inspect(string path,string language) {
        var info=DiscInfo.Inspect(path);
        if(info.Supported) {
            using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
                if(!LaunchCore.HasGameLanguage(f,language)) {
                    info.Supported=false;
                    info.Message="The selected image lacks "+GameLanguages.DisplayName(language)+" menu text.";
                }
            }
        }
        return info;
    }
    static string Reason(string logs) {   // what the game itself wrote last
        try {
            string line=File.ReadAllLines(Path.Combine(logs,"report.txt")).LastOrDefault(l=>l.StartsWith("STOP "));
            return line==null?"":"\n\n"+(line.Length>400?line.Substring(0,400)+"…":line);
        } catch(IOException){return "";} catch(UnauthorizedAccessException){return "";}
    }
    public ProcessStartInfo Hd() {
        string tool=Path.Combine(Root,"Ghoulies HD Textures.exe");
        if(!File.Exists(tool))throw new FileNotFoundException("Ghoulies HD Textures.exe is missing from the game folder.");
        string iso=S.IsoPath.Trim();
        return new ProcessStartInfo(tool,iso.Length>0&&!iso.Contains("\"")?"--iso "+LaunchCore.Quote(iso):""){WorkingDirectory=Root,UseShellExecute=false};
    }
    public ProcessStartInfo Target(string xbe,string report) {
        var p=LaunchCore.StartInfo(Root,S,xbe,report,TestProfile);
        return p;
    }
    public async Task<int> Play(Action<string> state) {
        Check();
        S.Validate();
        string path=S.IsoPath.Trim();
        if(!File.Exists(path))throw new FileNotFoundException("Choose your Xbox ISO in Disc setup.");
        foreach(var part in new[]{"ghoulies-native.exe","ghoulies_runtime.dll"}) if(!File.Exists(Path.Combine(Native,part)))throw new FileNotFoundException("Missing game file: "+part);
        S.IsoPath=Path.GetFullPath(path);
        state("Checking image…");
        string xbe=await Task.Run(()=>LaunchCore.PrepareDisc(S.IsoPath,Path.Combine(Root,"native-storage","launcher-cache"),S.GameLanguage));
        Apply();
        string logs=Path.Combine(Logs,DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-fff"));
        Directory.CreateDirectory(logs);LastLogs=logs;
        var snapshot=Json.Deserialize<Settings>(Json.Serialize(S));
        snapshot.IsoPath=Path.GetFileName(S.IsoPath);
        File.WriteAllText(Path.Combine(logs,"settings.json"),Json.Serialize(snapshot),new UTF8Encoding(false));
        if(S.DumpTextures)Directory.CreateDirectory(LaunchCore.TextureDumpFolder(Root));
        Directory.CreateDirectory(LaunchCore.TextureReplaceFolder(Root));
        var info=Target(xbe,Path.Combine(logs,"report.txt"));
        Check();
        state("Game running");
        int code=GameCode=await LaunchCore.RunProcess(info,logs);
        // F10 writes its own pending file. Preview it here, commit only on Apply or Play.
        Load();
        if(code!=0&&code!=6)throw new InvalidOperationException("The game stopped (code "+code+")."+Reason(logs)+"\n\nAdvanced → Open logs shows the folder of this run. Its report.txt is what a bug report needs.");
        return code;
    }
}
