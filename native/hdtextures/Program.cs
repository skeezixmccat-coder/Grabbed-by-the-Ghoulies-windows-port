// "Ghoulies HD Textures": makes the HD texture folder from the player's own disc image.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

public sealed class HdWindow : Form {
    static readonly Color Ink=Color.FromArgb(25,16,39),Panel=Color.FromArgb(37,22,53),Line=Color.FromArgb(103,72,134),Paper=Color.FromArgb(247,240,255),Muted=Color.FromArgb(219,201,235),Wax=Color.FromArgb(190,240,107);
    static bool Plain { get { return SystemInformation.HighContrast; } }
    readonly TextBox iso=new TextBox(); readonly Button browse=new Button(),go=new Button(),open=new Button(); readonly Label state=new Label(),detail=new Label(); readonly Meter meter=new Meter();
    readonly string folder,models; CancellationTokenSource stop; bool closing;
    sealed class Meter : Control {
        public double Value; public Meter() { DoubleBuffered=true; AccessibleRole=AccessibleRole.ProgressBar; AccessibleName="Progress"; }
        protected override void OnPaint(PaintEventArgs e) {
            e.Graphics.Clear(Plain?SystemColors.Window:Ink); using(var b=new SolidBrush(Plain?SystemColors.Highlight:Wax)) e.Graphics.FillRectangle(b,0,0,(int)(Width*Value),Height);
            using(var p=new Pen(Plain?SystemColors.WindowText:Line)) e.Graphics.DrawRectangle(p,0,0,Width-1,Height-1);
        }
    }
    [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
    public HdWindow(string isoPath,string outFolder,string modelFolder) {
        folder=outFolder; models=modelFolder; Text="Ghoulies HD Textures"; Font=new Font("Segoe UI",10); AutoScaleDimensions=new SizeF(96,96); AutoScaleMode=AutoScaleMode.Dpi; ClientSize=new Size(640,330);
        FormBorderStyle=FormBorderStyle.FixedSingle; MaximizeBox=false; StartPosition=FormStartPosition.CenterScreen; try { Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch(ArgumentException) {}
        if(!Plain) { BackColor=Panel; ForeColor=Paper; }
        Words("Make the HD textures",22,14,590,32,15,true,false);
        Words("Reads the textures from your own game disc image and enlarges them with your graphics card. Only needed once. You can stop at any time and carry on later.",22,50,596,44,9,false,true);
        Words("Xbox game image",22,102,300,22,10,true,false);
        iso.SetBounds(22,128,478,27); iso.Text=isoPath; iso.AccessibleName="Xbox game image path"; Controls.Add(iso);
        Style(browse,"&Browse...",510,125,108,33,false); browse.Click+=delegate { using(var d=new OpenFileDialog{Filter="Xbox disc image (*.iso)|*.iso",CheckFileExists=true,Title="Choose your original Xbox game image"}) if(d.ShowDialog(this)==DialogResult.OK) iso.Text=d.FileName; };
        meter.SetBounds(22,176,596,20); Controls.Add(meter);
        state.SetBounds(22,204,596,24); state.AccessibleName="Status"; Controls.Add(state); detail.SetBounds(22,228,596,40); detail.Font=new Font("Segoe UI",9); if(!Plain) detail.ForeColor=Muted; Controls.Add(detail);
        Style(open,"Open &folder",22,280,130,34,false); open.Click+=delegate { try { Directory.CreateDirectory(folder); Process.Start(new ProcessStartInfo(folder){UseShellExecute=true}); } catch(Exception e) { MessageBox.Show(this,e.Message,Text); } };
        Style(go,"Start",464,276,154,42,true); go.Click+=delegate { if(stop!=null) { stop.Cancel(); go.Enabled=false; state.Text="Stopping after the current pictures..."; } else { var ignored=Work(); } };
        AcceptButton=go; Say("Ready.","Pictures already in the folder are kept, including your own.");
        FormClosing+=delegate(object s,FormClosingEventArgs e) { if(stop==null) return; e.Cancel=true; closing=true; stop.Cancel(); go.Enabled=false; state.Text="Stopping after the current pictures..."; };
    }
    void Words(string t,int x,int y,int w,int h,int pt,bool bold,bool soft) { var l=new Label{Text=t,Font=new Font("Segoe UI",pt,bold?FontStyle.Bold:FontStyle.Regular),UseMnemonic=false}; if(soft&&!Plain) l.ForeColor=Muted; l.SetBounds(x,y,w,h); Controls.Add(l); }
    void Style(Button b,string t,int x,int y,int w,int h,bool main) {
        b.Text=t; b.Font=new Font("Segoe UI",main?13:10,FontStyle.Bold); b.SetBounds(x,y,w,h); Controls.Add(b); if(Plain) return;
        b.FlatStyle=FlatStyle.Flat; b.FlatAppearance.BorderColor=main?Wax:Line; b.BackColor=main?Wax:Panel; b.ForeColor=main?Ink:Paper;
    }
    void Say(string a,string b) { state.Text=a; detail.Text=b; }
    static string Time(TimeSpan t) { return t.TotalMinutes<1.5?"about a minute":t.TotalMinutes<90?"about "+(int)Math.Ceiling(t.TotalMinutes)+" minutes":"about "+t.TotalHours.ToString("0.#")+" hours"; }
    async Task Work() {
        string path=iso.Text.Trim().Trim('"'); if(!File.Exists(path)) { Say("Choose your Xbox game image (.iso) first.",""); return; }
        stop=new CancellationTokenSource(); go.Text="Stop"; iso.Enabled=browse.Enabled=false; meter.Value=0; meter.Invalidate(); SetThreadExecutionState(0x80000001);   // no sleep while working
        try {
            var token=stop.Token; Say("Reading the disc image...",""); var ui=SynchronizationContext.Current; Progress last=null;
            await Task.Run(()=>HdTool.Make(path,folder,models,true,0,p=>{ last=p; ui.Post(delegate { if(stop==null) return; meter.Value=p.Fraction; meter.Invalidate();
                if(!stop.IsCancellationRequested) Say(p.Done.ToString("N0")+" of "+p.Total.ToString("N0")+" textures"+(p.HasEstimate?", "+Time(p.Left)+" left":""),p.Kept>0?p.Kept.ToString("N0")+" were already there and are kept.":"Playing at the same time works, but both will be slower."); },null); },delegate{},token),token);
            meter.Value=1; meter.Invalidate(); Say("Done: "+last.Total.ToString("N0")+" HD textures are ready.","Turn on HD textures in the launcher (Advanced) or in the game's F10 menu. Restart the game if it is running.");
        }
        catch(OperationCanceledException) { Say("Stopped. Everything finished so far is kept.","Press Start to carry on."); }
        catch(Exception e) { var x=e is AggregateException?((AggregateException)e).Flatten().InnerException:e; if(x is OperationCanceledException) Say("Stopped. Everything finished so far is kept.","Press Start to carry on."); else Say("This did not work.",x.Message); }
        finally { SetThreadExecutionState(0x80000000); stop.Dispose(); stop=null; go.Text="Start"; go.Enabled=iso.Enabled=browse.Enabled=true; }
        if(closing) Close();
    }
}

public static class HdTool {
    public static void Make(string iso,string folder,string models,bool gpu,int every,Action<Progress> report,Action<string> log,CancellationToken stop) {
        foreach(string f in new[]{"cleanup.onnx","upscale.onnx"}) if(!File.Exists(Path.Combine(models,f))) throw new FileNotFoundException("The file "+f+" is missing from "+models+".");
        List<Texture> all; using(var disc=new Disc(iso)) all=disc.Textures(delegate{},stop); log(all.Count+" textures on the disc image");
        if(every>1) all=all.Where((t,i)=>i%every==0).ToList();
        Directory.CreateDirectory(folder); foreach(string old in Directory.GetFiles(folder,"*.png.part")) File.Delete(old);   // our own unfinished pictures
        double need=0; foreach(var t in all) if(!File.Exists(Path.Combine(folder,t.FileName))) need+=t.Width*t.Height*4*1.0+400;
        long free=new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))).AvailableFreeSpace; if(free<need+300e6) throw new IOException(string.Format("Not enough room on drive {0} About {1:0.0} GB more is needed, {2:0.0} GB is free.",Path.GetPathRoot(Path.GetFullPath(folder)),(need+300e6)/1e9,free/1e9));
        using(var u=new Upscaler(models,gpu)) { u.Log=log; u.Run(all,folder,report,stop); }
    }
    static string Arg(string[] a,string name,string other) { int i=Array.IndexOf(a,name); return i>=0&&i+1<a.Length?a[i+1]:other; }
    [STAThread] public static int Main(string[] args) {
        string here=AppDomain.CurrentDomain.BaseDirectory,settings=Path.Combine(here,"launcher-settings.json"),iso="";
        if(File.Exists(settings)) try { object v; var s=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(settings)); if(s!=null&&s.TryGetValue("IsoPath",out v)&&v is string) iso=(string)v; } catch(ArgumentException) {} catch(InvalidOperationException) {}
        iso=Arg(args,"--iso",iso); string folder=Arg(args,"--out",Path.Combine(here,"textures","replace")),models=Arg(args,"--models",Path.Combine(here,"hd-models"));
        string report=Arg(args,"--report",null);
        if(report!=null) {   // no window; used by the tests
            using(var w=new StreamWriter(report){AutoFlush=true}) try {
                var t=Stopwatch.StartNew(); Progress last=null; string list=Arg(args,"--list",null);
                if(list!=null) { using(var d=new Disc(iso)) File.WriteAllLines(list,d.Textures(delegate{},CancellationToken.None).Select(x=>x.FileName)); w.WriteLine("listed in {0:0.0} s",t.Elapsed.TotalSeconds); return 0; }
                var stop=new CancellationTokenSource(); int after=int.Parse(Arg(args,"--stop-after","0")); if(after>0) stop.CancelAfter(after*1000);
                Make(iso,folder,models,!args.Contains("--cpu"),int.Parse(Arg(args,"--every","1")),p=>{ if(last==null||p.Fraction-last.Fraction>=.02||p.Fraction==1) { last=p; w.WriteLine("{0:0.0} s: {1} of {2}, {3:0.0}%, left {4}",t.Elapsed.TotalSeconds,p.Done,p.Total,p.Fraction*100,p.Left); } },x=>w.WriteLine(x),stop.Token);
                w.WriteLine("done in {0:0.0} s, most memory {1} MB",t.Elapsed.TotalSeconds,Process.GetCurrentProcess().PeakWorkingSet64>>20); return 0;
            } catch(Exception e) { w.WriteLine("FAILED "+e); return 1; }
        }
        Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false); 
        using(var form=new HdWindow(iso,folder,models)) {
            string preview=Arg(args,"--preview",null);
            if(preview!=null) { form.Show(); Application.DoEvents(); using(var b=new Bitmap(form.Width,form.Height)) { form.DrawToBitmap(b,new Rectangle(0,0,b.Width,b.Height)); b.Save(preview); } return 0; }
            Application.Run(form); }
        return 0;
    }
}
