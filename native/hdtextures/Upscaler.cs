// The picture work: cleans up the disc's texture compression, enlarges four times, halves the result.
// The networks run on the AI runtime that is part of Windows; nothing has to be installed.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading;
using System.Threading.Tasks;
using Windows.AI.MachineLearning;
using Windows.Storage.Streams;

[ComImport,Guid("5B0D3235-4DBA-4D44-865E-8F1D0E4FD04D"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
unsafe interface IMemoryBufferByteAccess { void GetBuffer(out byte* buffer,out uint capacity); }

unsafe sealed class Net : IDisposable {
    static readonly float[] Halves=MakeHalves(); readonly LearningModel model; readonly LearningModelSession session; readonly bool half; readonly int scale;
    public Net(string path,int scale,bool gpu) {
        this.scale=scale; var s=new InMemoryRandomAccessStream(); s.WriteAsync(File.ReadAllBytes(path).AsBuffer()).AsTask().Wait(); s.Seek(0);
        model=LearningModel.LoadFromStream(RandomAccessStreamReference.CreateFromStream(s));
        half=((TensorFeatureDescriptor)model.InputFeatures[0]).TensorKind==TensorKind.Float16;
        session=new LearningModelSession(model,new LearningModelDevice(gpu?LearningModelDeviceKind.DirectXHighPerformance:LearningModelDeviceKind.Cpu));
    }
    static float[] MakeHalves() {
        var t=new float[65536];
        for(int i=0;i<65536;i++) { int e=i>>10&31,m=i&1023; double v=e==0?m*Math.Pow(2,-24):e==31?(m==0?double.PositiveInfinity:double.NaN):(1024+m)*Math.Pow(2,e-25); t[i]=(float)((i&0x8000)!=0?-v:v); }
        return t;
    }
    public float[] Run(float[] x,int n,int h,int w) {
        var shape=new long[]{n,3,h,w}; var bind=new LearningModelBinding(session); var r=new float[(long)n*3*h*w*scale*scale];
        IDisposable input=half?(IDisposable)TensorFloat16Bit.CreateFromArray(shape,x):TensorFloat.CreateFromArray(shape,x);
        using(input) {
            bind.Bind("input",input); object o=session.Evaluate(bind,"").Outputs["output"];
            using((IDisposable)o) using(var mem=half?((TensorFloat16Bit)o).CreateReference():((TensorFloat)o).CreateReference()) {
                byte* p; uint size; ((IMemoryBufferByteAccess)mem).GetBuffer(out p,out size); if(size<(long)r.Length*(half?2:4)) throw new InvalidOperationException("The graphics card returned an incomplete picture.");
                if(half) { ushort* q=(ushort*)p; for(int i=0;i<r.Length;i++) r[i]=Halves[q[i]]; } else Marshal.Copy((IntPtr)p,r,0,r.Length);
            }
        }
        for(int i=0;i<r.Length;i++) { float v=r[i]; if(float.IsNaN(v)) throw new InvalidOperationException("The graphics card returned an invalid picture."); r[i]=v<0?0:v>1?1:v; }
        return r;
    }
    public void Dispose() { session.Dispose(); model.Dispose(); }
}

public sealed class Progress { public int Done,Total,Kept; public double Fraction; public TimeSpan Left; public bool HasEstimate; }

public sealed class Upscaler : IDisposable {
    const int Overlap=32; readonly string models; Net clean,enlarge; int tile=512; public Action<string> Log=delegate{};
    readonly bool gpu;
    public Upscaler(string modelFolder,bool useGpu) { models=modelFolder; gpu=useGpu; Open(); }
    void Open() { clean=new Net(Path.Combine(models,"cleanup.onnx"),1,gpu); enlarge=new Net(Path.Combine(models,"upscale.onnx"),4,gpu); }
    public void Dispose() { if(clean!=null) clean.Dispose(); if(enlarge!=null) enlarge.Dispose(); clean=enlarge=null; }

    // Makes what is missing in the folder. Pictures already there are never touched, so it can be stopped and resumed.
    public void Run(List<Texture> all,string folder,Action<Progress> report,CancellationToken stop) {
        Directory.CreateDirectory(folder); var have=new HashSet<string>(Directory.GetFiles(folder,"*.png").Select(f=>Path.GetFileName(f)).Where(f=>f.Length>=16).Select(f=>f.Substring(0,16)),StringComparer.OrdinalIgnoreCase);
        var todo=all.Where(t=>!have.Contains(t.Hash.ToString("x16"))).ToList(); var p=new Progress{Total=all.Count,Kept=all.Count-todo.Count}; int done=0; double total=todo.Sum(t=>Cost(t)),spent=0;
        var clock=new System.Diagnostics.Stopwatch(); double startAt=0; Exception failed=null; report(new Progress{Total=p.Total,Kept=p.Kept,Done=p.Kept,Fraction=total==0?1:0});
        using(var room=new SemaphoreSlim(96)) {
            var writers=new List<Task>();
            foreach(var size in todo.GroupBy(t=>new Size(t.Width,t.Height)).OrderBy(g=>g.Key.Width*g.Key.Height).ThenBy(g=>g.Key.Width)) {
                var list=size.ToList(); int area=size.Key.Width*size.Key.Height,batch=Math.Max(1,Math.Min(64,256*256/area)),units=Math.Max(1,Math.Min(96,area/(128*128)));   // units: how much memory waits to be saved
                if(area>=256*256) { Dispose(); GC.Collect(); GC.WaitForPendingFinalizers(); Open(); }   // the graphics memory kept for the last size does not fit this one
                for(int i=0;i<list.Count;i+=batch) {
                    stop.ThrowIfCancellationRequested(); if(failed!=null) throw failed;
                    var part=list.GetRange(i,Math.Min(batch,list.Count-i)); var rgba=part.Select(t=>Pixels.Rgba(t)).ToArray(); int w=size.Key.Width,h=size.Key.Height;
                    var input=new float[part.Count][]; Parallel.For(0,part.Count,k=>input[k]=Filled(rgba[k],w,h));
                    float[][] big=Enlarge(input,w,h);
                    for(int k=0;k<part.Count;k++) {
                        int n=k; for(int u=0;u<units;u++) room.Wait(stop);
                        writers.Add(Task.Run(()=>{ try { Save(Path.Combine(folder,part[n].FileName),big[n],rgba[n],w,h); big[n]=null; Interlocked.Increment(ref done); } catch(Exception e) { failed=e; } finally { room.Release(units); } }));
                    }
                    writers.RemoveAll(t=>t.IsCompleted);   // a finished one would keep its picture in memory
                    spent+=part.Sum(t=>Cost(t)); if(!clock.IsRunning) { clock.Start(); startAt=spent; }
                    double pace=spent>startAt?clock.Elapsed.TotalSeconds/(spent-startAt):0;
                    report(new Progress{Total=p.Total,Kept=p.Kept,Done=p.Kept+done,Fraction=spent/total,HasEstimate=clock.Elapsed.TotalSeconds>20,Left=TimeSpan.FromSeconds(pace*(total-spent))});
                }
            }
            Task.WaitAll(writers.ToArray()); if(failed!=null) throw failed;
        }
        report(new Progress{Total=p.Total,Kept=p.Kept,Done=p.Kept+done,Fraction=1});
    }
    static double Cost(Texture t) { return t.Width*t.Height+1500; }

    float[][] Enlarge(float[][] x,int w,int h) {
        for(;;) {
            try {
                if(w<=tile&&h<=tile) return Split(Both(Join(x),x.Length,h,w),x.Length);
                return x.Select(one=>Tiled(one,w,h)).ToArray();
            } catch(Exception e) {   // usually too little graphics memory: start afresh with smaller pieces
                if(e is OperationCanceledException||tile<=128) throw;
                tile/=2; Log("Working in smaller pieces ("+tile+"): "+e.Message); Dispose(); GC.Collect(); GC.WaitForPendingFinalizers(); Open();
            }
        }
    }
    float[] Both(float[] x,int n,int h,int w) { return enlarge.Run(clean.Run(x,n,h,w),n,h,w); }
    static float[] Join(float[][] x) { if(x.Length==1) return x[0]; var o=new float[x.Length*x[0].Length]; for(int i=0;i<x.Length;i++) Array.Copy(x[i],0,o,i*x[0].Length,x[0].Length); return o; }
    static float[][] Split(float[] x,int n) { if(n==1) return new[]{x}; int z=x.Length/n; var o=new float[n][]; for(int i=0;i<n;i++) { o[i]=new float[z]; Array.Copy(x,i*z,o[i],0,z); } return o; }
    float[] Tiled(float[] x,int w,int h) {   // pieces overlap by 32 pixels on each side; only their middles are used
        var o=new float[(long)3*w*h*16]; int core=tile;
        for(int y=0;y<h;y+=core) for(int l=0;l<w;l+=core) {
            int x0=Math.Max(0,l-Overlap),y0=Math.Max(0,y-Overlap),tw=Math.Min(w,l+core+Overlap)-x0,th=Math.Min(h,y+core+Overlap)-y0; var piece=new float[3*tw*th];
            for(int c=0;c<3;c++) for(int r=0;r<th;r++) Array.Copy(x,(c*h+y0+r)*w+x0,piece,(c*th+r)*tw,tw);
            var big=Both(piece,1,th,tw); int cw=Math.Min(core,w-l),ch=Math.Min(core,h-y);
            for(int c=0;c<3;c++) for(int r=0;r<ch*4;r++) Array.Copy(big,((long)c*th*4+(y-y0)*4+r)*tw*4+(l-x0)*4,o,((long)c*h*4+y*4+r)*w*4+l*4,cw*4);
        }
        return o;
    }

    // Colours for the networks, planar. See-through pixels get the colours next to them, so nothing bleeds in from the invisible part.
    static float[] Filled(byte[] p,int w,int h) {
        int n=w*h; var o=new float[3*n]; bool any=false,gaps=false; var known=new bool[n];
        for(int i=0;i<n;i++) { known[i]=p[i*4+3]>12; if(known[i]) any=true; else gaps=true; for(int c=0;c<3;c++) o[c*n+i]=p[i*4+c]/255f; }
        if(!gaps||!any) return o;   // where nothing at all is visible, alpha is not transparency: keep the picture
        var solid=(bool[])known.Clone(); var source=(float[])o.Clone();
        for(int pass=0;pass<6;pass++) {   // first a scattered blur of growing reach, which carries texture along
            int reach=1<<pass; var sum=new float[3*n]; var hits=new float[n];
            for(int f=0;f<5;f++) {
                double a=2*Math.PI*f/5+pass; int dx=(int)Math.Round(Math.Cos(a)*reach),dy=(int)Math.Round(Math.Sin(a)*reach);
                for(int y=0;y<h;y++) { int sy=y+dy; if(sy<0||sy>=h) continue; for(int x=0;x<w;x++) { int sx=x+dx; if(sx<0||sx>=w) continue; int s=sy*w+sx,d=y*w+x; if(known[d]||!solid[s]) continue; hits[d]++; for(int c=0;c<3;c++) sum[c*n+d]+=source[c*n+s]; } }
            }
            for(int i=0;i<n;i++) if(hits[i]>0) { known[i]=true; for(int c=0;c<3;c++) o[c*n+i]=sum[c*n+i]/hits[i]; }
        }
        var edge=new List<int>(); for(int i=0;i<n;i++) if(!known[i]) edge.Add(i);
        while(edge.Count>0) {   // then whatever is left takes the average of its known neighbours, ring by ring
            var ring=new List<int>(); var rest=new List<int>();
            foreach(int i in edge) {
                int x=i%w,y=i/w,hits=0; float r=0,g=0,b=0;
                for(int yy=Math.Max(0,y-1);yy<=Math.Min(h-1,y+1);yy++) for(int xx=Math.Max(0,x-1);xx<=Math.Min(w-1,x+1);xx++) { int s=yy*w+xx; if(!known[s]) continue; hits++; r+=o[s]; g+=o[n+s]; b+=o[2*n+s]; }
                if(hits==0) { rest.Add(i); continue; } o[i]=r/hits; o[n+i]=g/hits; o[2*n+i]=b/hits; ring.Add(i);
            }
            foreach(int i in ring) known[i]=true; edge=rest;
        }
        return o;
    }
    static float[] LanczosX4(float[] a,int w,int h) { return Turn(Rows(Turn(Rows(a,w,h),w*4,h),h,w*4),h*4,w*4); }
    static float[] Turn(float[] a,int w,int h) { var o=new float[w*h]; for(int y=0;y<h;y++) for(int x=0;x<w;x++) o[x*h+y]=a[y*w+x]; return o; }
    static float[] Rows(float[] a,int w,int h) {
        var o=new float[w*4*h]; var k=new double[4][]; 
        for(int p=0;p<4;p++) { k[p]=new double[7]; double c=(p+.5)/4-.5,s=0; for(int i=-3;i<=3;i++) s+=k[p][i+3]=Lanczos(c-i); for(int i=0;i<7;i++) k[p][i]/=s; }
        for(int y=0;y<h;y++) for(int x=0;x<w*4;x++) { double v=0,s=0; for(int i=-3;i<=3;i++) { int q=x/4+i; if(q<0||q>=w) continue; double z=k[x&3][i+3]; v+=z*a[y*w+q]; s+=z; } o[y*w*4+x]=(float)(v/s); }
        return o;
    }
    static double Lanczos(double x) { if(x==0) return 1; if(Math.Abs(x)>=3) return 0; double p=Math.PI*x; return 3*Math.Sin(p)*Math.Sin(p/3)/(p*p); }

    static unsafe void Save(string path,float[] big,byte[] rgba,int w,int h) {
        int n=w*h,bw=w*4,plane=bw*h*4; float[] alpha=null; for(int i=0;i<n;i++) if(rgba[i*4+3]!=255) { alpha=new float[n]; break; }
        if(alpha!=null) { for(int i=0;i<n;i++) alpha[i]=rgba[i*4+3]/255f; alpha=LanczosX4(alpha,w,h); }
        using(var image=new Bitmap(w*2,h*2,PixelFormat.Format32bppArgb)) {
            var d=image.LockBits(new Rectangle(0,0,w*2,h*2),ImageLockMode.WriteOnly,PixelFormat.Format32bppArgb);
            for(int y=0;y<h*2;y++) { byte* o=(byte*)d.Scan0+y*d.Stride;
                for(int x=0;x<w*2;x++,o+=4) {
                    int s=y*2*bw+x*2; float a=1; 
                    if(alpha==null) for(int c=0;c<3;c++) o[2-c]=Byte((big[c*plane+s]+big[c*plane+s+1]+big[c*plane+s+bw]+big[c*plane+s+bw+1])/4);
                    else {   // colours count as much as they are visible
                        float a0=Clip(alpha[s]),a1=Clip(alpha[s+1]),a2=Clip(alpha[s+bw]),a3=Clip(alpha[s+bw+1]),t=a0+a1+a2+a3; a=t/4; if(t<=0) { a0=a1=a2=a3=1; t=4; }
                        for(int c=0;c<3;c++) o[2-c]=Byte((big[c*plane+s]*a0+big[c*plane+s+1]*a1+big[c*plane+s+bw]*a2+big[c*plane+s+bw+1]*a3)/t);
                    }
                    o[3]=Byte(a);
                } }
            image.UnlockBits(d); string part=path+".part"; image.Save(part,ImageFormat.Png); if(File.Exists(path)) File.Delete(part); else File.Move(part,path);   // never a half-written picture under a real name
        }
    }
    static float Clip(float v) { return v<0?0:v>1?1:v; }
    static byte Byte(float v) { return (byte)(Clip(v)*255+.5f); }
}
