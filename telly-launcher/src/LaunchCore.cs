// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

public sealed class Settings {
    public string IsoPath = "";
    public string GameLanguage = "en";
    public int RenderScale = 3;
    public int FrameRate = 0;    // the most frames per second; 0: as many as the main screen shows
    public int Anisotropy = 1;
    public string AntiAliasing = "Off";
    public bool Fxaa = false;
    public bool FineImage = false;   // linear-light downscale, 16-bit effects, dithered output
    public bool DirectGpuPresenter = true;
    public bool CompactDepth = false;
    public bool DumpTextures = false;
    public bool ReplaceTextures = true;
    public bool Widescreen = true;
    public bool Fullscreen = false;    // start that way; F11 or Alt+Enter still switch it
    public bool PerfOverlay = false;   // FPS / frame-time panel (F8 toggles in game)
    public int Bloom = 0, Contrast = 0, Sharpening = 0;
    public int AmbientOcclusion = 0;   // 0 is off; 100 is meant to be a touch too much
    public int SoftShadows = 0;   // size of the light; 0 keeps the original hard edge
    public int RayBounce = 0, RayShadows = 0;   // traced through the room's triangles; both off is the renderer without it
    public int BouncedColour = 0;   // light between surfaces; 0 is off, 100 a touch too much
    public int StickDeadZone = 0;   // percent, on top of the game's own
    public int Volume = 100, RoomEcho = 100;   // changed in the game's own menu (F10)
    public int Speakers = 0;   // 0: 5.1 when Windows has six speakers or more, 2: stereo, 3: headphones in 3D, 6: 5.1
    public static readonly int[] SpeakerChoices = {0,2,3,6};
    public int GameFov = 86, FirstPersonFov = 124;   // degrees across, 16:9; also from there. 86 is the original
    public string Keys = "";   // the player's own keys, see Keys.cs; empty: the original ones
    public bool BroadOcclusion = true;   // soft shading across corners as well as at contacts
    public static readonly int[] RenderScales = {1, 2, 3, 4, 5, 6, 8, 10, 12};
    public static readonly int[] FrameRates = {30, 50, 60, 90, 100, 120, 144, 165, 240};
    // The highest cap a screen can show in full. Windows calls 59.94 Hz 59 and 143.9 Hz 143.
    public static int RateFor(int hz) {
        if(hz<=1) return 60;   // Windows does not say
        int best=FrameRates[0]; foreach(int r in FrameRates) if(r<=hz+1) best=r; return best;
    }
    [System.Runtime.InteropServices.DllImport("gdi32.dll")] static extern int GetDeviceCaps(IntPtr dc,int index);
    public static int ScreenHz() { using(var g=Graphics.FromHwnd(IntPtr.Zero)) { IntPtr dc=g.GetHdc(); try {return GetDeviceCaps(dc,116);} finally {g.ReleaseHdc(dc);} } }
    public int Cap { get { return FrameRate==0?RateFor(ScreenHz()):FrameRate; } }
    public void Validate() {
        if (Array.IndexOf(RenderScales, RenderScale) < 0 || (FrameRate != 0 && Array.IndexOf(FrameRates, FrameRate) < 0) ||
            (Anisotropy != 1 && Anisotropy != 2 && Anisotropy != 4 && Anisotropy != 8 && Anisotropy != 16))
            throw new InvalidDataException("Invalid graphics settings. Choose 1x-6x, 8x, 10x or 12x, 30/50/60/90/100/120/144/165/240 fps and Original/2x/4x/8x/16x filtering.");
        if (Bloom < 0 || Bloom > 100 || Contrast < 0 || Contrast > 100 || Sharpening < 0 || Sharpening > 100 || AmbientOcclusion < 0 || AmbientOcclusion > 100 || SoftShadows < 0 || SoftShadows > 100 || BouncedColour < 0 || BouncedColour > 100 || RayBounce < 0 || RayBounce > 100 || RayShadows < 0 || RayShadows > 100 || Volume < 0 || Volume > 100 || RoomEcho < 0 || RoomEcho > 100 || StickDeadZone < 0 || StickDeadZone > 30 || GameFov < 70 || GameFov > 120 || FirstPersonFov < 60 || FirstPersonFov > 130 || Array.IndexOf(SpeakerChoices,Speakers) < 0)
            throw new InvalidDataException("Invalid look settings. Every slider is 0-100.");
        if (AntiAliasing == null) AntiAliasing = "Off";
        if (AntiAliasing != "Off" && AntiAliasing != "SMAA") throw new InvalidDataException("Invalid anti-aliasing setting. Choose Off or SMAA.");
        if (IsoPath == null) IsoPath = "";
        Keys = KeyMap.Write(KeyMap.Read(Keys));   // a damaged list means the original keys
        GameLanguage = GameLanguages.Normalize(GameLanguage);
    }
}

public static class GameLanguages {
    // The exact supported NTSC-U executable ships with these XDVDFS locale directories.
    public static readonly string[] Codes = {"en", "fr", "de", "es", "it"};
    public static readonly string[] Labels = {"English (default)", "Français", "Deutsch", "Español", "Italiano"};
    static readonly string[] Directories = {"english", "french", "german", "spanish", "italian"};
    public static string Normalize(string code) {
        return Array.IndexOf(Codes, code) >= 0 ? code : "en";
    }
    public static string DirectoryName(string code) { return Directories[Array.IndexOf(Codes, Normalize(code))]; }
    public static string DisplayName(string code) { return Labels[Array.IndexOf(Codes, Normalize(code))]; }
}

// What a disc image really contains, read from the image itself. File names are never trusted.
public sealed class DiscInfo {
    public bool Supported; public string Message = "";
    static string Region(uint flags) {
        var names = new List<string>();
        if ((flags & 1) != 0) names.Add("USA/Canada");
        if ((flags & 2) != 0) names.Add("Japan/Asia");
        if ((flags & 4) != 0) names.Add("Europe/Australia");
        if ((flags & 0x80000000) != 0) names.Add("development");
        return names.Count == 0 ? "unknown region" : String.Join(" + ", names);
    }
    // Title, region and version from the executable's certificate.
    public static string Describe(byte[] xbe) {
        if (xbe.Length < 0x180 || BitConverter.ToUInt32(xbe,0) != 0x48454258) return "The disc's program file is damaged or is not an Xbox game.";
        long at = (long)BitConverter.ToUInt32(xbe,0x118) - BitConverter.ToUInt32(xbe,0x104);
        if (at < 0 || at > xbe.Length - 0xb0) return "The disc's program file has no readable certificate.";
        int c = (int)at; string title = Encoding.Unicode.GetString(xbe,c+0xc,80); int end = title.IndexOf('\0'); if (end >= 0) title = title.Substring(0,end);
        var clean = new StringBuilder(); foreach (char ch in title) if (!Char.IsControl(ch)) clean.Append(ch);
        return "Found \""+clean+"\" ("+Region(BitConverter.ToUInt32(xbe,c+0xa0))+", version "+BitConverter.ToUInt32(xbe,c+0xac)+", ID "+BitConverter.ToUInt32(xbe,c+8).ToString("X8")+").";
    }
    public static DiscInfo Inspect(string path) {
        var info = new DiscInfo();
        try {
            using (var f = new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)) {
                byte[] xbe = LaunchCore.ReadExecutable(f);
                info.Supported = LaunchCore.Hash(xbe) == LaunchCore.XbeHash;
                info.Message = Describe(xbe)+(info.Supported?"":LaunchCore.Differs(xbe));
            }
        } catch (Exception e) {
            if (!(e is IOException || e is InvalidDataException || e is UnauthorizedAccessException || e is ArgumentException || e is NotSupportedException || e is System.Security.SecurityException)) throw;
            info.Message = e.Message;
        }
        return info;
    }
    // Looks for .iso files in a few likely folders and one level below them.
    // Returns the first image whose contents are the supported release, or null.
    public static string Find(IEnumerable<string> folders) {
        var files = new List<string>(); var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (string folder in folders) {
            if (String.IsNullOrEmpty(folder)) continue;
            var places = new List<string> {folder};
            try { places.AddRange(Directory.GetDirectories(folder)); } catch (Exception e) { if (!Skippable(e)) throw; }
            foreach (string place in places) {
                if (!seen.Add(place) || seen.Count > 4000) continue;
                try { foreach (var f in new DirectoryInfo(place).GetFiles("*.iso")) if (f.Length > 100L*1024*1024 && (f.Attributes & FileAttributes.Offline) == 0) files.Add(f.FullName); }
                catch (Exception e) { if (!Skippable(e)) throw; }
            }
        }
        // Likely names first; the contents still decide.
        files.Sort((a,b) => (Likely(b)?1:0) - (Likely(a)?1:0));
        foreach (string f in files) if (Inspect(f).Supported) return f;
        return null;
    }
    static bool Likely(string f) { return Path.GetFileName(f).IndexOf("ghoulies",StringComparison.OrdinalIgnoreCase) >= 0; }
    static bool Skippable(Exception e) { return e is IOException || e is UnauthorizedAccessException || e is System.Security.SecurityException || e is ArgumentException; }
    public static List<string> LikelyFolders(string root) {
        string user = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        return new List<string> { root, Path.GetDirectoryName(root.TrimEnd('\\','/')), Path.Combine(user,"Downloads"),
            Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments) };
    }
}

public static class LaunchCore {
    // Texture dump mode writes PNGs made from the player's own game data here (git-ignored).
    public static string TextureDumpFolder(string root) { return Path.Combine(root,"textures","dump"); }
    // HD replacements: PNGs named after a dumped texture's hash, 2x (or any whole multiple) its size.
    public static string TextureReplaceFolder(string root) { return Path.Combine(root,"textures","replace"); }
    public const string XbeHash = "a2a5bbe51ecc11392612bad30ee4238b796d4d0ed7262e7d23dc4120388294b1";
    // An untouched disc has this program file. Tools that shrink disc images, such as extract-xiso, change one
    // byte of it on their way: the check that the game runs from a real disc, which has no meaning here. The port
    // was made from a disc image like that, so the same byte is changed in memory. Any other difference is refused.
    public const string UntouchedXbeHash = "b3fba620caddf0b440127b15d6355b9536aad589d190c027e2e5db4ea133a02c";
    public const int MediaCheckAt = 0x14106f;
    public static byte[] Normalize(byte[] xbe) {
        if (xbe.Length > MediaCheckAt && xbe[MediaCheckAt] == 0x7d && Hash(xbe) == UntouchedXbeHash) xbe[MediaCheckAt] = 0xeb;
        return xbe;
    }
    public static string Differs(byte[] xbe) { return " Its program file is not the one this port supports (checksum "+Hash(xbe).Substring(0,8)+")."; }
    // A virus scanner may hold a new file for a moment. Try again for up to two seconds.
    public static void Patiently(Action a) {
        for(int i=0;;i++) try { a(); return; } catch(IOException) { if(i>=40) throw; } catch(UnauthorizedAccessException) { if(i>=40) throw; } finally { if(i>0) System.Threading.Thread.Sleep(50); }
    }
    public static string Hash(byte[] bytes) {
        using (var h = SHA256.Create()) return BitConverter.ToString(h.ComputeHash(bytes)).Replace("-", "").ToLowerInvariant();
    }
    public static Settings ReadSettings(string file) {
        var s = File.Exists(file) ? new JavaScriptSerializer().Deserialize<Settings>(File.ReadAllText(file)) : new Settings();
        if (s == null) throw new InvalidDataException("The settings file is empty.");
        // Test builds let these two go to 200.
        s.AmbientOcclusion = Math.Min(s.AmbientOcclusion, 100); s.BouncedColour = Math.Min(s.BouncedColour, 100);
        s.Validate(); return s;
    }
    // Telly stages F10 values without consuming the user's file on read.
    public static string MenuSettingsFile(string root) { return Path.Combine(root,"in-game-settings.txt"); }
    public static void MergeMenu(string[] lines, Settings s) {
        foreach(string line in lines) {
            int at=line.IndexOf('='), v; if(at<=0 || !Int32.TryParse(line.Substring(at+1),out v)) continue;
            int level=Math.Max(0,Math.Min(100,v)); bool on=v!=0;
            switch(line.Substring(0,at)) {
                case "AmbientOcclusion": s.AmbientOcclusion=level; break;
                case "BouncedColour": s.BouncedColour=level; break;
                case "RayBounce": s.RayBounce=level; break;
                case "RayShadows": s.RayShadows=on?100:0; break;   // on or off
                case "SoftShadows": s.SoftShadows=level; break;
                case "Bloom": s.Bloom=level; break;
                case "Contrast": s.Contrast=level; break;
                case "Sharpening": s.Sharpening=level; break;
                case "Volume": s.Volume=level; break;
                case "RoomEcho": s.RoomEcho=level; break;
                case "GameFov": s.GameFov=Math.Max(70,Math.Min(120,v)); break;
                case "FirstPersonFov": s.FirstPersonFov=Math.Max(60,Math.Min(130,v)); break;
                case "StickDeadZone": s.StickDeadZone=Math.Min(level,30); break;
                case "BroadOcclusion": s.BroadOcclusion=on; break;
                case "AntiAliasing": s.AntiAliasing=on?"SMAA":"Off"; break;
                case "Fxaa": s.Fxaa=on; break;
                case "FineImage": s.FineImage=on; break;
                case "ReplaceTextures": s.ReplaceTextures=on; break;
                case "PerfOverlay": s.PerfOverlay=on; break;
                case "Anisotropy": if(v==1||v==2||v==4||v==8||v==16) s.Anisotropy=v; break;
            }
        }
        s.Validate();
    }
    static byte[] ReadAt(Stream f, long offset, int count) {
        if (offset < 0 || count < 0 || offset > f.Length - count) throw new InvalidDataException("Disc entry extends beyond the image.");
        f.Position = offset; byte[] b = new byte[count]; int n = 0, got;
        while (n < count && (got = f.Read(b, n, count - n)) != 0) n += got;
        if (n != count) throw new EndOfStreamException("Short disc read."); return b;
    }
    // The game partition starts at byte zero in a game-partition image, and after
    // the video partition in a full original Xbox disc dump. Same data either way.
    public static readonly long[] PartitionOffsets = {0, 0x18300000};
    static DiscEntry DiscRoot(Stream disc) {
        byte[] signature = Encoding.ASCII.GetBytes("MICROSOFT*XBOX*MEDIA");
        foreach (long offset in PartitionOffsets) {
            if (disc.Length < offset + 33 * 2048) continue;
            byte[] d = ReadAt(disc, offset + 32 * 2048, 2048); bool match = true;
            for (int i = 0; i < 20; ++i) if (d[i] != signature[i] || d[0x7ec+i] != signature[i]) match = false;
            if (match) return new DiscEntry(offset, BitConverter.ToUInt32(d, 20), BitConverter.ToUInt32(d, 24), true);
        }
        throw new InvalidDataException("This is not an original Xbox disc image. Use an uncompressed .iso of your game disc.");
    }
    sealed class DiscEntry {
        public readonly long Partition; public readonly uint Sector, Length; public readonly bool IsDirectory;
        public long Position { get { return Partition + (long)Sector * 2048; } }
        public DiscEntry(long partition, uint sector, uint length, bool isDirectory) {
            Partition=partition; Sector=sector; Length=length; IsDirectory=isDirectory;
        }
    }
    static DiscEntry FindInDirectory(Stream disc, DiscEntry entry, string name) {
        if (entry == null || !entry.IsDirectory) return null;
        if (entry.Length < 14 || entry.Length > 16 * 1024 * 1024) throw new InvalidDataException("Invalid disc directory.");
        byte[] dir = ReadAt(disc,entry.Position,(int)entry.Length);
        var pending = new Stack<int>(); var visited = new HashSet<int>(); pending.Push(0);
        while (pending.Count != 0) {
            int p = pending.Pop();
            if (!visited.Add(p)) throw new InvalidDataException("Cyclic disc directory.");
            if (p < 0 || p > dir.Length - 14) throw new InvalidDataException("Invalid disc directory offset.");
            ushort left = BitConverter.ToUInt16(dir,p), right = BitConverter.ToUInt16(dir,p+2);
            if (left == 0xffff) continue;
            int size = dir[p+13];
            if (p + 14 + size > dir.Length) throw new InvalidDataException("Invalid disc filename length.");
            if (String.Equals(Encoding.ASCII.GetString(dir,p+14,size), name, StringComparison.OrdinalIgnoreCase))
                return new DiscEntry(entry.Partition, BitConverter.ToUInt32(dir,p+4), BitConverter.ToUInt32(dir,p+8), (dir[p+12] & 0x10) != 0);
            if (right != 0) pending.Push(right*4); if (left != 0) pending.Push(left*4);
        }
        return null;
    }
    public static byte[] ReadExecutable(Stream disc) {
        var entry=FindInDirectory(disc,DiscRoot(disc),"default.xbe");
        if (entry==null) throw new InvalidDataException("This image has no default.xbe in its root directory.");
        if (entry.IsDirectory || entry.Length == 0 || entry.Length > 64 * 1024 * 1024)
            throw new InvalidDataException("Invalid default.xbe entry.");
        return Normalize(ReadAt(disc,entry.Position,(int)entry.Length));
    }
    // Any file of the disc by its path, such as font/007803f4.
    public static byte[] ReadFile(Stream disc, string path) {
        var at=DiscRoot(disc); foreach(string part in path.Split('/')) at=FindInDirectory(disc,at,part);
        if(at==null || at.IsDirectory || at.Length==0 || at.Length>64*1024*1024) throw new InvalidDataException("This disc image has no "+path+".");
        return ReadAt(disc,at.Position,(int)at.Length);
    }
    public static bool HasGameLanguage(Stream disc, string code) {
        string locale=GameLanguages.Normalize(code);
        if (locale=="en") return true;   // preserve behavior for old settings and images
        var folder=FindInDirectory(disc,FindInDirectory(disc,DiscRoot(disc),"loctext"),GameLanguages.DirectoryName(locale));
        // Check the game’s boot and main menu text entries rather than just the folder name.
        foreach (string name in new[]{"0b32db3f","094bafe5"}) {
            var file=FindInDirectory(disc,folder,name);
            if (file==null || file.IsDirectory || file.Length==0 || file.Position > disc.Length-file.Length) return false;
        }
        return true;
    }
    public static string PrepareDisc(string iso, string cache, string gameLanguage = "en") {
        byte[] xbe;
        using (var f = new FileStream(iso,FileMode.Open,FileAccess.Read,FileShare.Read)) {
            xbe=ReadExecutable(f);
            if (Hash(xbe) != XbeHash) throw new InvalidDataException(DiscInfo.Describe(xbe)+Differs(xbe)+"\n\nThis build only runs the USA release it was made and tested with. No game files were changed.");
            if (!HasGameLanguage(f,gameLanguage))
                throw new InvalidDataException("This game image is missing the "+GameLanguages.DisplayName(gameLanguage)+" text. Choose English or use the complete multilingual USA game image.");
        }
        Directory.CreateDirectory(cache);
        string path = Path.Combine(cache,"default.xbe");
        if (!File.Exists(path) || Hash(File.ReadAllBytes(path)) != XbeHash) File.WriteAllBytes(path,xbe);
        return path;
    }
    // When a game from this very folder is running: its start time, else null. Copies in
    // other folders have saves of their own, and one that has ended but that Windows still
    // lists has no threads. Whatever cannot be looked into does not count: this is a
    // question to the player, never a lock.
    public static string RunningGame(string root) {
        string mine=Path.GetFullPath(Path.Combine(root,"build","native","ghoulies-native.exe")), since=null;
        foreach(var p in Process.GetProcessesByName("ghoulies-native")) using(p) {
            try {
                if(!p.HasExited && p.Threads.Count!=0 && String.Equals(p.MainModule.FileName,mine,StringComparison.OrdinalIgnoreCase)) since=p.StartTime.ToShortTimeString();
            } catch(Exception e) { if(!(e is System.ComponentModel.Win32Exception || e is InvalidOperationException || e is NotSupportedException)) throw; }
        }
        return since;
    }
    public static async Task<int> RunProcess(ProcessStartInfo info,string logs) {
        using(var stdout=new FileStream(Path.Combine(logs,"stdout.txt"),FileMode.Create,FileAccess.Write,FileShare.Read))
        using(var stderr=new FileStream(Path.Combine(logs,"stderr.txt"),FileMode.Create,FileAccess.Write,FileShare.Read))
        using(var p=Process.Start(info)) {
            // Start both readers immediately; never wait for exit before draining a pipe.
            await Task.WhenAll(p.StandardOutput.BaseStream.CopyToAsync(stdout),
                p.StandardError.BaseStream.CopyToAsync(stderr),Task.Run(()=>p.WaitForExit()));
            return p.ExitCode;
        }
    }
    public static string Quote(string arg) {
        if (arg.IndexOf('\0') >= 0) throw new ArgumentException("NUL in argument");
        var b = new StringBuilder("\""); int slashes=0;
        foreach(char c in arg) {
            if(c=='\\') { ++slashes; continue; }
            if(c=='"') b.Append('\\',slashes*2+1); else b.Append('\\',slashes);
            b.Append(c); slashes=0;
        }
        return b.Append('\\',slashes*2).Append('"').ToString();
    }
    // Comparison switches a start file may set; each must be exactly "1" and is shown in the launcher.
    public static readonly string[] LabSwitches = {"GH_RC3_FIELD_PERIOD","GH_RC3_STEP_LIMIT","GH_RC3_PRESENT_WAIT","GH_RC3_HANDOFF","GH_RC3_THROW_ARC","GH_RC3_THROW_SPEED","GH_RC3_WHOLE_FIELDS","GH_RC3_LOADING_TIMER","GH_NO_PREPARE","GH_RC3_FXAA","GH_RC3_TEXTURE_UPLOADS","GH_RC3_TEXTURE_LAYOUT","GH_RC3_HARVEST_ALL","GH_RC3_VERTEX_CHECK","GH_RC3_TEXTURE_STAGING","GH_RC3_SHADOW_COPIES","GH_RC3_LOW_MEMORY","GH_RC3_TEXTURE_KEEP","GH_BOUNCE_MAP","GH_THROW_TRACE"};
    public static string ActiveLabSwitches() {
        var on=new List<string>(); foreach(string k in LabSwitches) if(Environment.GetEnvironmentVariable(k)=="1") on.Add(k); return string.Join(", ",on.ToArray());
    }
    public static ProcessStartInfo StartInfo(string root, Settings s, string xbe, string log, bool test) {
        s.Validate();
        var p = new ProcessStartInfo(Path.Combine(root,"build","native","ghoulies-native.exe"));
        p.UseShellExecute=false; p.CreateNoWindow=true;
        p.RedirectStandardOutput=true; p.RedirectStandardError=true;
        p.WorkingDirectory=Path.GetDirectoryName(p.FileName);
        p.Arguments=Quote(xbe)+" "+Quote(log)+" 43200";
        // Inherited developer flags must never silently change a user's selected mode.
        var remove = new List<string>();
        foreach(string key in p.EnvironmentVariables.Keys) if(key.StartsWith("GH_",StringComparison.OrdinalIgnoreCase) && !(Array.IndexOf(LabSwitches,key.ToUpperInvariant())>=0 && p.EnvironmentVariables[key]=="1")) remove.Add(key);
        foreach(string key in remove) p.EnvironmentVariables.Remove(key);
        p.EnvironmentVariables["GH_ISO_PATH"]=Path.GetFullPath(s.IsoPath);
        if (s.GameLanguage!="en") p.EnvironmentVariables["GH_GAME_LANGUAGE"]=s.GameLanguage;
        p.EnvironmentVariables["GH_RENDER_SCALE"]=s.RenderScale.ToString();
        p.EnvironmentVariables["GH_ANISOTROPY"]=s.Anisotropy.ToString();
        if(s.AntiAliasing=="SMAA") p.EnvironmentVariables["GH_SMAA"]="1";
        if(s.Fxaa) p.EnvironmentVariables["GH_FXAA"]="1";
        if(s.FineImage) p.EnvironmentVariables["GH_FINE_IMAGE"]="1";
        if(s.DirectGpuPresenter) p.EnvironmentVariables["GH_DIRECT_PRESENT"]="1";
        if(s.CompactDepth) p.EnvironmentVariables["GH_RC3_COMPACT_DEPTH"]="1";
        if(s.DumpTextures) p.EnvironmentVariables["GH_TEXTURE_DUMP"]=TextureDumpFolder(root);
        p.EnvironmentVariables["GH_TEXTURE_REPLACE"]=TextureReplaceFolder(root);
        if(!s.ReplaceTextures) p.EnvironmentVariables["GH_HD_TEXTURES"]="0";   // the F10 menu can still switch them on
        if(s.StickDeadZone!=0) p.EnvironmentVariables["GH_STICK_DEAD_ZONE"]=s.StickDeadZone.ToString();
        if(s.RoomEcho!=100) p.EnvironmentVariables["GH_REVERB"]=s.RoomEcho.ToString();
        if(s.Volume!=100) p.EnvironmentVariables["GH_VOLUME"]=s.Volume.ToString();
        p.EnvironmentVariables["GH_SPEAKERS"]=s.Speakers.ToString();
        if(s.GameFov!=86) p.EnvironmentVariables["GH_FOV"]=s.GameFov.ToString();
        p.EnvironmentVariables["GH_FIRST_FOV"]=s.FirstPersonFov.ToString();
        p.EnvironmentVariables["GH_MENU_SETTINGS"]=MenuSettingsFile(root);
        p.EnvironmentVariables["GH_SCREENSHOTS"]=Path.Combine(root,"screenshots");
        p.EnvironmentVariables["GH_WIDESCREEN"]=s.Widescreen?"1":"0";
        if(s.Fullscreen) p.EnvironmentVariables["GH_FULLSCREEN"]="1";
        if(s.PerfOverlay) p.EnvironmentVariables["GH_PERF_OVERLAY"]="1";
        if(s.Bloom>0) p.EnvironmentVariables["GH_BLOOM"]=s.Bloom.ToString();
        if(s.Contrast>0) p.EnvironmentVariables["GH_CONTRAST"]=s.Contrast.ToString();
        if(s.Sharpening>0) p.EnvironmentVariables["GH_SHARPEN"]=s.Sharpening.ToString();
        if(s.AmbientOcclusion>0) p.EnvironmentVariables["GH_AO"]=s.AmbientOcclusion.ToString();
        if(s.AmbientOcclusion>0 && !s.BroadOcclusion) p.EnvironmentVariables["GH_AO_WIDE"]="0";
        if(s.RayBounce>0) p.EnvironmentVariables["GH_RT_BOUNCE"]=s.RayBounce.ToString();
        if(s.RayShadows>0) p.EnvironmentVariables["GH_RT_SHADOWS"]=s.RayShadows.ToString();
        if(s.BouncedColour>0) p.EnvironmentVariables["GH_BOUNCE"]=s.BouncedColour.ToString();
        if(s.SoftShadows>0) p.EnvironmentVariables["GH_SOFT_SHADOWS"]=s.SoftShadows.ToString();
        p.EnvironmentVariables["GH_FRAME_RATE"]=s.Cap.ToString();
        p.EnvironmentVariables["GH_RATE_LAB"]="1";
        p.EnvironmentVariables["GH_PACING_TRACE"]="1";
        p.EnvironmentVariables["GH_PRESENT"]="1";
        p.EnvironmentVariables["GH_KEYBOARD"]="1";
        if(s.Keys!="") p.EnvironmentVariables["GH_KEYS"]=s.Keys;
        p.EnvironmentVariables["GH_NO_FRAMES"]="1";
        p.EnvironmentVariables["GH_NO_AUDIO_CAPTURE"]="1";
        if(test) p.EnvironmentVariables["GH_STORAGE_NAME"]="test-run";
        return p;
    }
}


