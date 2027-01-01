// Reads every texture from a Grabbed by the Ghoulies disc image. Nothing here depends on
// the disc's version: files, bundles and texture descriptions are found by their structure.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

public sealed class Texture {
    public int Format, Width, Height; public byte[] Raw; public ulong Hash;
    // The name the game looks for: the hash of format, size and original bytes (see texture_packs.inc).
    public string FileName { get { return string.Format("{0:x16}_{1}x{2}_{3:x2}.png",Hash,Width,Height,Format); } }
}

public sealed class Disc : IDisposable {
    sealed class Entry { public string Name; public long Offset; public int Size; }
    readonly FileStream file; readonly object gate=new object(); readonly List<Entry> entries=new List<Entry>(); long start=-1;
    public Disc(string path) {
        file=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read);
        foreach(long at in new long[]{0,0x18300000,0xFD90000,0x2080000}) {   // plain images and full-disc images
            if(at+0x10800>file.Length) continue;
            if(Encoding.ASCII.GetString(Read(at+0x10000,20))=="MICROSOFT*XBOX*MEDIA") { start=at; break; }
        }
        if(start<0) { file.Dispose(); throw new InvalidDataException("This file is not an Xbox disc image."); }
        byte[] head=Read(start+0x10014,8); Walk(U32(head,0),(int)U32(head,4),"",0);
    }
    public void Dispose() { file.Dispose(); }
    byte[] Read(long at,int size) {
        if(at<0||size<0||at+size>file.Length) throw new InvalidDataException("The disc image is cut short or damaged.");
        var b=new byte[size]; lock(gate) { file.Position=at; int got=0; while(got<size) { int n=file.Read(b,got,size-got); if(n<=0) throw new EndOfStreamException("The disc image could not be read."); got+=n; } }
        return b;
    }
    void Walk(uint sector,int size,string prefix,int depth) {
        if(depth>16||size<=0||size>16<<20) return;
        byte[] t=Read(start+sector*2048L,size); var todo=new Stack<int>(); var seen=new HashSet<int>(); todo.Push(0);
        while(todo.Count>0) {
            int o=todo.Pop()*4; if(o+14>size||!seen.Add(o)) continue;
            int left=BitConverter.ToUInt16(t,o),right=BitConverter.ToUInt16(t,o+2),n=t[o+13]; if(left==0xFFFF||o+14+n>size) continue;
            string name=prefix+Encoding.ASCII.GetString(t,o+14,n); uint s=U32(t,o+4); long z=U32(t,o+8);
            if((t[o+12]&16)!=0) Walk(s,(int)z,name+"/",depth+1);
            else if(z<=int.MaxValue) entries.Add(new Entry{Name=name,Offset=start+s*2048L,Size=(int)z});
            if(left!=0) todo.Push(left); if(right!=0) todo.Push(right);
        }
    }
    static uint U32(byte[] b,int o) { return BitConverter.ToUInt32(b,o); }
    static bool Bundle(string n) { return n.EndsWith(".bnl",StringComparison.OrdinalIgnoreCase); }
    static bool Single(string n) { return n.StartsWith("demand/",StringComparison.OrdinalIgnoreCase)||n.StartsWith("font/",StringComparison.OrdinalIgnoreCase); }

    public List<Texture> Textures(Action<double> progress,CancellationToken stop) {
        var files=entries.FindAll(e=>Bundle(e.Name)||Single(e.Name)); if(!files.Exists(e=>Bundle(e.Name))) throw new InvalidDataException("This Xbox disc image is not Grabbed by the Ghoulies.");
        var found=new Dictionary<string,Texture>(StringComparer.Ordinal); int done=0;
        Parallel.ForEach(files,new ParallelOptions{MaxDegreeOfParallelism=Math.Min(6,Math.Max(1,Environment.ProcessorCount-1)),CancellationToken=stop},e=>{
            var local=new List<Texture>(); byte[] b=Read(e.Offset,e.Size);
            try { if(Bundle(e.Name)) FromBundle(b,local); else FromSingle(b,local); }
            catch(Exception x) { if(x is OperationCanceledException) throw; throw new InvalidDataException("The game file "+e.Name+" could not be understood: "+x.Message,x); }
            foreach(var t in local) t.Hash=Hash(t);
            lock(found) foreach(var t in local) found[t.FileName]=t;
            progress(Interlocked.Increment(ref done)/(double)files.Count);
        });
        var all=new List<Texture>(found.Values); all.Sort((x,y)=>string.CompareOrdinal(x.FileName,y.FileName));
        if(all.Count==0) throw new InvalidDataException("No textures were found on this disc image.");
        return all;
    }
    static void FromBundle(byte[] b,List<Texture> to) {   // 40-byte header, then one zlib stream; all offsets count from the file's start
        if(b.Length<48) return;
        byte[] x; using(var m=new MemoryStream()) {
            m.Write(b,0,40); using(var z=new DeflateStream(new MemoryStream(b,42,b.Length-42),CompressionMode.Decompress)) z.CopyTo(m,1<<20); x=m.ToArray();
        }
        int count=(int)(U32(b,0)&0xFFFF); long lists=U32(b,16),pixels=U32(b,24),described=U32(b,32);
        for(int i=0;i<count;i++) {
            int r=40+i*160+128; long at=described+U32(x,r+16),size=U32(x,r+20),list=lists+U32(x,r+24); if(U32(x,r+28)==0) continue;
            Scan(x,(int)at,(int)size,pixels+U32(x,(int)list+8),to);
        }
    }
    static void FromSingle(byte[] b,List<Texture> to) {
        if(b.Length<48||U32(b,28)==0) return;
        long at=U32(b,16),size=U32(b,20),list=U32(b,24); if(at+size>b.Length||list+16>b.Length) return;
        Scan(b,(int)at,(int)size,list+U32(b,(int)list+8),to);
    }
    // A texture description: format, 28, width, height, 0, flags, 0, sizes, speed, frames, 0, 0, then 20 bytes per frame.
    static void Scan(byte[] b,int at,int size,long pixels,List<Texture> to) {
        for(int o=at,end=at+size-28;o<=end;o++) {
            if(b[o+4]!=28||b[o+1]!=0||b[o+2]!=0||b[o+3]!=0||b[o+5]!=0||b[o+6]!=0||b[o+7]!=0) continue;
            if(b[o+12]!=0||b[o+13]>15||b[o+14]!=0||b[o+15]<1||b[o+15]>12||b[o+17]==0||b[o+18]!=0||b[o+19]!=0) continue;
            int f=b[o],w=BitConverter.ToUInt16(b,o+8),h=BitConverter.ToUInt16(b,o+10); long bytes=Pixels.Stored(f,w,h);
            if(bytes<0||w<4||h<4||w>4096||h>4096) continue;   // the game's HD textures start at 4x4
            long first=0,step=0;
            for(int k=0;k<b[o+17]&&o+28+k*20<=at+size;k++) {
                long off=U32(b,o+20+k*20),len=U32(b,o+24+k*20);
                if(k==0) { first=off; step=len; } else if(len==0) { off=first+k*step; len=step; }   // later frames follow the first; the game fills in their entries itself
                if(len<bytes||pixels+off+bytes>b.Length) continue;
                to.Add(new Texture{Format=f,Width=w,Height=h,Raw=Pixels.Packed(f,w,h,b,(int)(pixels+off))});
            }
        }
    }
    public static ulong Hash(Texture t) {
        ulong h=1469598103934665603; const ulong p=1099511628211;
        unchecked {
            foreach(int v in new[]{t.Format,t.Width,t.Height}) for(int i=0;i<4;i++) { h^=(byte)(v>>(8*i)); h*=p; }
            foreach(byte v in t.Raw) { h^=v; h*=p; }
        }
        return h;
    }
}

public static class Pixels {
    static int Pitch(int w) { return (w*4+63)&~63; }
    static bool Linear(int f) { return f==0x12||f==0x1E; }
    static bool Swizzled(int f) { return f==0x06||f==0x07||f==0x3A; }
    public static long Stored(int f,int w,int h) {   // bytes of the full-size picture; -1 for a kind the game does not use
        if(f==0x0C) return (long)((w+3)/4)*((h+3)/4)*8; if(f==0x0E||f==0x0F) return (long)((w+3)/4)*((h+3)/4)*16;
        if(Linear(f)) return (long)Pitch(w)*h; if(Swizzled(f)) return (w&(w-1))==0&&(h&(h-1))==0?(long)w*h*4:-1; return -1;
    }
    public static byte[] Packed(int f,int w,int h,byte[] b,int at) {
        if(!Linear(f)) { var r=new byte[Stored(f,w,h)]; Buffer.BlockCopy(b,at,r,0,r.Length); return r; }
        var o=new byte[w*h*4]; for(int y=0;y<h;y++) Buffer.BlockCopy(b,at+y*Pitch(w),o,y*w*4,w*4); return o;
    }
    // Red, green, blue, alpha, as the game's shaders see them.
    public static byte[] Rgba(Texture t) {
        int w=t.Width,h=t.Height; var o=new byte[w*h*4]; byte[] r=t.Raw;
        if(t.Format==0x0C||t.Format==0x0E||t.Format==0x0F) { Blocks(t,o); return o; }
        bool redFirst=t.Format==0x3A,solid=t.Format==0x1E||t.Format==0x07;
        for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
            int s=(Swizzled(t.Format)?Morton(x,y,w,h):y*w+x)*4,d=(y*w+x)*4;
            o[d]=r[s+(redFirst?0:2)]; o[d+1]=r[s+1]; o[d+2]=r[s+(redFirst?2:0)]; o[d+3]=solid?(byte)255:r[s+3];
        }
        return o;
    }
    static int Morton(int x,int y,int w,int h) { int o=0,bit=0; for(int m=1;m<w||m<h;m<<=1) { if(m<w) { if((x&m)!=0) o|=1<<bit; bit++; } if(m<h) { if((y&m)!=0) o|=1<<bit; bit++; } } return o; }
    static void Blocks(Texture t,byte[] o) {
        int w=t.Width,h=t.Height,n=t.Format==0x0C?8:16,bw=(w+3)/4; byte[] b=t.Raw; var p=new int[16]; var al=new int[8];
        for(int by=0;by<(h+3)/4;by++) for(int bx=0;bx<bw;bx++) {
            int s=(by*bw+bx)*n,c=s+n-8,c0=b[c]|b[c+1]<<8,c1=b[c+2]|b[c+3]<<8; bool four=n==16||c0>c1;
            for(int i=0;i<2;i++) { int v=i==0?c0:c1; p[i*4]=(v>>11)*255; p[i*4+1]=(v>>5&63)*255; p[i*4+2]=(v&31)*255; p[i*4+3]=255; }
            for(int k=0;k<3;k++) { double q=k==1?63:31,a=p[k]/q,e=p[4+k]/q; p[k]=(int)(a+.5); p[4+k]=(int)(e+.5); p[8+k]=(int)((four?(2*a+e)/3:(a+e)/2)+.5); p[12+k]=four?(int)((a+2*e)/3+.5):0; }
            p[11]=255; p[15]=four?255:0; uint bits=BitConverter.ToUInt32(b,c+4); ulong ab=n==16?BitConverter.ToUInt64(b,s):0;
            if(t.Format==0x0F) { int A=b[s],B=b[s+1]; al[0]=A; al[1]=B; for(int i=1;i<7;i++) al[i+1]=A>B?((7-i)*A+i*B+3)/7:i<5?((5-i)*A+i*B+2)/5:i==5?0:255; ab>>=16; }
            for(int i=0;i<16;i++) {
                int x=bx*4+(i&3),y=by*4+(i>>2); if(x>=w||y>=h) continue; int d=(y*w+x)*4,q=(int)(bits>>(2*i)&3)*4;
                o[d]=(byte)p[q]; o[d+1]=(byte)p[q+1]; o[d+2]=(byte)p[q+2]; o[d+3]=(byte)(t.Format==0x0C?p[q+3]:t.Format==0x0E?(int)(ab>>(4*i)&15)*17:al[(int)(ab>>(3*i)&7)]);
            }
        }
    }
}
