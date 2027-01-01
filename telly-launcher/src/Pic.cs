// SPDX-License-Identifier: GPL-2.0-only
// The few picture operations the launcher's art needs: red, green, blue, alpha, eight bits each.
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;

internal sealed class Pic {
    public readonly int W,H;public readonly byte[] P;
    public Pic(int w,int h){W=w;H=h;P=new byte[w*h*4];}
    public Pic(int w,int h,byte[] p){W=w;H=h;P=p;}
    public Pic(int w,int h,int r,int g,int b,int a):this(w,h){for(int i=0;i<P.Length;i+=4){P[i]=(byte)r;P[i+1]=(byte)g;P[i+2]=(byte)b;P[i+3]=(byte)a;}}
    public Pic Copy(){return new Pic(W,H,(byte[])P.Clone());}
    public static byte Byte(double v){return v<=0?(byte)0:v>=255?(byte)255:(byte)v;}
    public static int Round(double v){return (int)Math.Round(v);}

    // Each channel resized with a soft (1: straight line, 3: Lanczos) filter from any part of the source.
    public static byte[] Resample(byte[] s,int sw,int sh,int n,int w,int h,double x0,double y0,double x1,double y1,int reach){
        int[] fx,cx,fy,cy;double[][] kx=Weights(sw,w,x0,x1,reach,out fx,out cx),ky=Weights(sh,h,y0,y1,reach,out fy,out cy);
        var m=new byte[w*sh*n];
        Parallel.For(0,sh,y=>{for(int x=0;x<w;x++)for(int c=0;c<n;c++){double v=.5;var k=kx[x];for(int i=0;i<cx[x];i++)v+=k[i]*s[(y*sw+fx[x]+i)*n+c];m[(y*w+x)*n+c]=Byte(v);}});
        var o=new byte[w*h*n];
        Parallel.For(0,h,y=>{var k=ky[y];for(int x=0;x<w*n;x++){double v=.5;for(int i=0;i<cy[y];i++)v+=k[i]*m[(fy[y]+i)*w*n+x];o[y*w*n+x]=Byte(v);}});
        return o;
    }
    static double[][] Weights(int size,int o,double a,double b,int reach,out int[] first,out int[] count){
        double scale=(b-a)/o,fs=Math.Max(1,scale),sup=reach*fs;var k=new double[o][];first=new int[o];count=new int[o];
        for(int i=0;i<o;i++){
            double c=a+(i+.5)*scale,sum=0;int lo=Math.Max(0,(int)(c-sup+.5)),hi=Math.Min(size,(int)(c+sup+.5));
            var w=new double[hi-lo];for(int j=lo;j<hi;j++)sum+=w[j-lo]=Kernel((j-c+.5)/fs,reach);
            for(int j=0;j<w.Length;j++)w[j]/=sum;
            k[i]=w;first[i]=lo;count[i]=w.Length;
        }
        return k;
    }
    static double Kernel(double x,int reach){
        x=Math.Abs(x);if(x>=reach)return 0;if(reach==1)return 1-x;if(x==0)return 1;
        return Math.Sin(Math.PI*x)/(Math.PI*x)*Math.Sin(Math.PI*x/reach)/(Math.PI*x/reach);
    }
    static byte[] Weighted(byte[] p){var o=(byte[])p.Clone();for(int i=0;i<o.Length;i+=4)for(int c=0;c<3;c++)o[i+c]=(byte)((p[i+c]*p[i+3]+127)/255);return o;}
    static void Unweighted(byte[] p){for(int i=0;i<p.Length;i+=4){int a=p[i+3];if(a!=0&&a!=255)for(int c=0;c<3;c++)p[i+c]=(byte)Math.Min(255,p[i+c]*255/a);}}
    public Pic Size(int w,int h){return Size(w,h,0,0,W,H);}
    public Pic Size(int w,int h,double x0,double y0,double x1,double y1){w=Math.Max(1,w);h=Math.Max(1,h);var o=Resample(Weighted(P),W,H,4,w,h,x0,y0,x1,y1,3);Unweighted(o);return new Pic(w,h,o);}
    public Pic Wide(int w){return Size(w,Round(H*(double)w/W));}
    public Pic High(int h){return Size(Round(W*(double)h/H),h);}
    public Pic Fit(int w,int h){   // cropped evenly to the wanted shape
        double want=w/(double)h,have=W/(double)H,cw=W,ch=H;if(have>want)cw=want*H;else ch=W/want;
        return Size(w,h,(W-cw)/2,(H-ch)/2,(W+cw)/2,(H+ch)/2);
    }
    public Pic Crop(int x0,int y0,int x1,int y1){
        var o=new Pic(x1-x0,y1-y0);
        for(int y=Math.Max(0,-y0);y<o.H&&y+y0<H;y++){int x=Math.Max(0,-x0),n=Math.Min(o.W,W-x0)-x;if(n>0)Buffer.BlockCopy(P,((y+y0)*W+x+x0)*4,o.P,(y*o.W+x)*4,n*4);}
        return o;
    }
    public Rectangle Box(int over){
        int l=W,t=H,r=0,b=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(P[(y*W+x)*4+3]>over){if(x<l)l=x;if(x>=r)r=x+1;if(y<t)t=y;b=y+1;}
        return r==0?new Rectangle(0,0,1,1):Rectangle.FromLTRB(l,t,r,b);
    }
    public Pic Trim(int over){var r=Box(over);return Crop(r.Left,r.Top,r.Right,r.Bottom);}
    public Pic Turned(){var o=new Pic(W,H);for(int i=0,n=W*H;i<n;i++)for(int c=0;c<4;c++)o.P[(n-1-i)*4+c]=P[i*4+c];return o;}
    public Pic Upended(){var o=new Pic(W,H);for(int y=0;y<H;y++)Buffer.BlockCopy(P,y*W*4,o.P,(H-1-y)*W*4,W*4);return o;}
    public void Paste(Pic s,int x,int y){for(int j=0;j<s.H;j++){int d=y+j;if(d<0||d>=H)continue;int f=Math.Max(0,-x),n=Math.Min(s.W,W-x)-f;if(n>0)Buffer.BlockCopy(s.P,(j*s.W+f)*4,P,(d*W+x+f)*4,n*4);}}
    public void Over(Pic s,int x,int y){
        for(int j=Math.Max(0,-y);j<s.H&&j+y<H;j++)for(int i=Math.Max(0,-x);i<s.W&&i+x<W;i++){
            int a=(j*s.W+i)*4,d=((j+y)*W+i+x)*4,sa=s.P[a+3],da=P[d+3];if(sa==0)continue;
            double oa=sa+da*(255-sa)/255.0,k=sa/oa;
            for(int c=0;c<3;c++)P[d+c]=(byte)(s.P[a+c]*k+P[d+c]*(1-k)+.5);
            P[d+3]=(byte)(oa+.5);
        }
    }
    public void Put(Pic s,double x,double y){Over(s,Round(x-s.W/2.0),Round(y-s.H/2.0));}
    public byte[] Alpha(){var o=new byte[W*H];for(int i=0;i<o.Length;i++)o[i]=P[i*4+3];return o;}
    public void Alpha(byte[] a){for(int i=0;i<a.Length;i++)P[i*4+3]=a[i];}
    public Pic Map(Func<int,int> f){for(int i=3;i<P.Length;i+=4)P[i]=(byte)Math.Max(0,Math.Min(255,f(P[i])));return this;}
    public Pic Coloured(int r,int g,int b){var o=new Pic(W,H,r,g,b,0);for(int i=3;i<P.Length;i+=4)o.P[i]=P[i];return o;}
    public Pic Pad(int n){var o=new Pic(W+2*n,H+2*n);o.Paste(this,n,n);return o;}
    public Pic Bright(double f){var o=Copy();for(int i=0;i<P.Length;i++)if((i&3)!=3)o.P[i]=Byte(P[i]*f);return o;}
    public static int Grey(byte[] p,int i){return (p[i]*19595+p[i+1]*38470+p[i+2]*7471+0x8000)>>16;}
    public Pic Contrast(double f){long s=0;for(int i=0;i<P.Length;i+=4)s+=Grey(P,i);int m=(int)(s/(double)(W*H)+.5);var o=Copy();for(int i=0;i<P.Length;i++)o.P[i]=(i&3)==3?(byte)255:Byte(m+f*(P[i]-m));return o;}
    public static byte[] Blur(byte[] s,int w,int h,int n,double r){
        int reach=(int)Math.Ceiling(r*3);var k=new double[2*reach+1];double sum=0;for(int i=-reach;i<=reach;i++)sum+=k[i+reach]=Math.Exp(-i*i/(2*r*r));for(int i=0;i<k.Length;i++)k[i]/=sum;
        var m=new float[s.Length];var o=new byte[s.Length];
        Parallel.For(0,h,y=>{for(int x=0;x<w;x++)for(int c=0;c<n;c++){double v=0;for(int i=-reach;i<=reach;i++)v+=k[i+reach]*s[(y*w+Math.Max(0,Math.Min(w-1,x+i)))*n+c];m[(y*w+x)*n+c]=(float)v;}});
        Parallel.For(0,h,y=>{for(int x=0;x<w*n;x++){double v=.5;for(int i=-reach;i<=reach;i++)v+=k[i+reach]*m[Math.Max(0,Math.Min(h-1,y+i))*w*n+x];o[y*w*n+x]=Byte(v);}});
        return o;
    }
    public Pic Blurred(double r){return new Pic(W,H,Blur(P,W,H,4,r));}
    public Pic Crisp(){var b=Blur(P,W,H,4,1.7);var o=Copy();for(int i=0;i<b.Length;i++){int d=P[i]-b[i];if(Math.Abs(d)>3)o.P[i]=Byte(P[i]+d*.75);}return o;}
    public Pic Outlined(int r,int g,int b,int by){
        var s=Pad(by);var a=s.Alpha();var o=new Pic(s.W,s.H,r,g,b,0);
        for(int y=0;y<s.H;y++)for(int x=0;x<s.W;x++){int m=0;for(int j=Math.Max(0,y-by);j<=Math.Min(s.H-1,y+by);j++)for(int i=Math.Max(0,x-by);i<=Math.Min(s.W-1,x+by);i++)m=Math.Max(m,a[j*s.W+i]);o.P[(y*s.W+x)*4+3]=(byte)m;}
        o.Over(s,0,0);return o;
    }
    // Turned around its middle, on a canvas large enough for all of it.
    public Pic Rotated(double degrees){
        double t=-degrees*Math.PI/180,c=Math.Cos(t),s=Math.Sin(t),mx=W/2.0,my=H/2.0,l=1e9,r=-1e9,u=1e9,d=-1e9;
        foreach(var q in new[]{new PointF(0,0),new PointF(W,0),new PointF(W,H),new PointF(0,H)}){double x=c*(q.X-mx)-s*(q.Y-my)+mx,y=s*(q.X-mx)+c*(q.Y-my)+my;l=Math.Min(l,x);r=Math.Max(r,x);u=Math.Min(u,y);d=Math.Max(d,y);}
        int w=(int)(Math.Ceiling(r)-Math.Floor(l)),h=(int)(Math.Ceiling(d)-Math.Floor(u));var src=Weighted(P);var o=new Pic(w,h);
        Parallel.For(0,h,y=>{
            var wx=new double[4];var wy=new double[4];
            for(int x=0;x<w;x++){
                double dx=x+.5-w/2.0,dy=y+.5-h/2.0,fx=c*dx+s*dy+mx,fy=-s*dx+c*dy+my;if(fx<0||fy<0||fx>=W||fy>=H)continue;
                fx-=.5;fy-=.5;int ix=(int)Math.Floor(fx),iy=(int)Math.Floor(fy);Cubic(fx-ix,wx);Cubic(fy-iy,wy);
                for(int k=0;k<4;k++){double v=0;for(int j=0;j<4;j++){int b=Math.Max(0,Math.Min(H-1,iy+j-1))*W;for(int i=0;i<4;i++)v+=wy[j]*wx[i]*src[(b+Math.Max(0,Math.Min(W-1,ix+i-1)))*4+k];}o.P[(y*w+x)*4+k]=Byte(v+.5);}
            }
        });
        Unweighted(o.P);return o;
    }
    static void Cubic(double t,double[] w){for(int i=0;i<4;i++){double x=Math.Abs(t-(i-1));w[i]=x<1?(1.5*x-2.5)*x*x+1:x<2?((-.5*x+2.5)*x-4)*x+2:0;}}

    public Bitmap Image(){
        var b=new Bitmap(W,H,PixelFormat.Format32bppArgb);var o=new byte[P.Length];for(int i=0;i<o.Length;i+=4){o[i]=P[i+2];o[i+1]=P[i+1];o[i+2]=P[i];o[i+3]=P[i+3];}
        var d=b.LockBits(new Rectangle(0,0,W,H),ImageLockMode.WriteOnly,b.PixelFormat);Marshal.Copy(o,0,d.Scan0,o.Length);b.UnlockBits(d);return b;
    }
    public void Save(string file){using(var b=Image())b.Save(file,ImageFormat.Png);}
    public static Pic Load(string file){
        using(var b=new Bitmap(file)){
            var o=new Pic(b.Width,b.Height);var d=b.LockBits(new Rectangle(0,0,o.W,o.H),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);Marshal.Copy(d.Scan0,o.P,0,o.P.Length);b.UnlockBits(d);
            for(int i=0;i<o.P.Length;i+=4){byte t=o.P[i];o.P[i]=o.P[i+2];o.P[i+2]=t;}return o;
        }
    }
}
