// SPDX-License-Identifier: GPL-2.0-only
// Makes the launcher's pictures from the player's own disc. Nothing of the game is shipped:
// recipe/MEMBERS.tsv and recipe/ASSETS.tsv only say where on the disc each picture lies.
// The numbers in brackets are the picture ids in recipe/ASSETS.tsv.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

internal sealed class ArtBuilder {
    const string Version="telly art 3";
    const string Italic="font/007803f4",Bubbly="font/067b4194",Tv="aid_model_ghoulies_actor_hauntedtv",Horn="aid_model_ghoulies_weapon_projectile_gramophone";
    public static string Folder(){return Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"launcher-art");}
    static string[][] Table(string name){
        using(var r=new StreamReader(typeof(ArtBuilder).Assembly.GetManifestResourceStream(name),Encoding.UTF8))
            return r.ReadToEnd().Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries).Skip(1).Select(x=>x.Split('\t')).ToArray();
    }
    // Which art should be there: remade when the recipe changes or when the HD textures it can use appear.
    static string Stamp(string hd){return Version+(Table("ASSETS.tsv").Where(a=>a[12]=="D4").All(a=>File.Exists(Path.Combine(hd,a[11])))?", HD":", disc");}
    public static bool Ready(string folder,string hd,bool exactly){
        try{string s=File.ReadAllText(Path.Combine(folder,"made.txt"));return exactly?s==Stamp(hd):s.StartsWith(Version+",");}
        catch(IOException){return false;}catch(UnauthorizedAccessException){return false;}
    }

    readonly string hd,to;readonly Action<string,double> say;
    readonly Dictionary<int,Pic> pics=new Dictionary<int,Pic>();
    readonly Dictionary<string,byte[]> fonts=new Dictionary<string,byte[]>();readonly Dictionary<string,Pic> glyphs=new Dictionary<string,Pic>();
    readonly List<string> layers=new List<string>();
    Mesh tv,horn;Pic title,canvas;
    ArtBuilder(string folder,string hdFolder,Action<string,double> report){to=folder;hd=hdFolder;say=report;}

    // Everything is made beside the old art and swapped in at the end, so stopping half way leaves nothing broken.
    public static void Make(string iso,string folder,string hd,Action<string,double> report){
        string part=folder+".part",old=folder+".old";
        if(Directory.Exists(part))Directory.Delete(part,true);
        Directory.CreateDirectory(part);
        var b=new ArtBuilder(part,hd,report);
        try{b.Read(iso);b.Compose();b.Extras();}catch{try{Directory.Delete(part,true);}catch(IOException){}throw;}
        File.WriteAllText(Path.Combine(part,"layers.txt"),String.Join("\n",b.layers));
        File.WriteAllText(Path.Combine(part,"made.txt"),Stamp(hd));
        if(Directory.Exists(old))Directory.Delete(old,true);
        if(Directory.Exists(folder))LaunchCore.Patiently(()=>Directory.Move(folder,old));
        try{LaunchCore.Patiently(()=>Directory.Move(part,folder));}
        catch{if(!Directory.Exists(folder)&&Directory.Exists(old))Directory.Move(old,folder);throw;}
        try{if(Directory.Exists(old))Directory.Delete(old,true);}catch(IOException){}catch(UnauthorizedAccessException){}
        report("Ready",1);
    }

    static uint U(byte[] b,int o){return BitConverter.ToUInt32(b,o);}
    void Read(string iso){
        var members=Table("MEMBERS.tsv");var assets=Table("ASSETS.tsv").Where(a=>!a[1].StartsWith("font/")).ToLookup(a=>a[1]);int done=0;
        using(var disc=new FileStream(iso,FileMode.Open,FileAccess.Read,FileShare.Read))foreach(var m in members){
            say("Reading the disc",.35*done++/members.Length);
            byte[] b=LaunchCore.ReadFile(disc,m[0]);
            if(LaunchCore.Hash(b)!=m[3])throw new InvalidDataException("The file "+m[0]+" on this disc differs from the original game.");
            if(m[0].StartsWith("movie/")){title=Bink.First(b);continue;}
            if(m[0].StartsWith("font/")){fonts[m[0]]=b;continue;}
            if(m[0].EndsWith(".bnl"))using(var x=new MemoryStream()){x.Write(b,0,40);using(var z=new DeflateStream(new MemoryStream(b,42,b.Length-42),CompressionMode.Decompress))z.CopyTo(x,1<<20);b=x.ToArray();}
            foreach(var a in assets[m[0]]){
                int f=Convert.ToInt32(a[6],16),w=int.Parse(a[7]),h=int.Parse(a[8]);
                pics[int.Parse(a[0])]=Picture(b,int.Parse(a[9]),f,w,h,a[12]=="D4");
                if(a[0]=="742")tv=new Mesh(b,Tv,1198);if(a[0]=="4458")horn=new Mesh(b,Horn,1006);
            }
        }
    }
    Pic Picture(byte[] b,int at,int f,int w,int h,bool better){
        var t=new Texture{Format=f,Width=w,Height=h,Raw=Pixels.Packed(f,w,h,b,at)};
        if(better){
            t.Hash=Disc.Hash(t);string file=Path.Combine(hd,t.FileName);
            if(File.Exists(file))try{var p=Pic.Load(file);if(p.W==2*w&&p.H==2*h)return p;}catch(ArgumentException){}catch(System.Runtime.InteropServices.ExternalException){}
        }
        return new Pic(w,h,Pixels.Rgba(t));
    }
    Pic Get(int id){return pics[id];}
    static Pic Part(Pic p,double x0,double y0,double x1,double y1){return p.Crop((int)Math.Round(x0*p.W),(int)Math.Round(y0*p.H),(int)Math.Round(x1*p.W),(int)Math.Round(y1*p.H));}

    // ---- lettering
    struct Glyph{public int Tw,Th,L,R;public Pic P;}
    Glyph Letter(char ch,bool serif){
        string font=serif?Italic:Bubbly;byte[] b=fonts[font];int at=(int)U(b,16),low=(int)U(b,at),high=(int)U(b,at+4),frames=(int)U(b,at+8);
        if(ch<low||ch>high)throw new InvalidDataException("No letter "+ch);
        int rec=at+(int)U(b,at+20)+(ch-low)*24,d=at+(int)U(b,rec);
        var g=new Glyph{Tw=(int)U(b,at+12),Th=(int)U(b,at+16),L=(int)U(b,rec+8),R=(int)U(b,rec+16)};
        string key=font+ch;
        if(!glyphs.TryGetValue(key,out g.P)){
            int f=b[d],w=BitConverter.ToUInt16(b,d+8),h=BitConverter.ToUInt16(b,d+10),list=(int)U(b,24),k=frames-1;
            int first=(int)U(b,d+20),step=(int)U(b,d+24),off=k==0?first:(int)U(b,d+20+20*k),len=k==0?step:(int)U(b,d+24+20*k);if(len==0)off=first+k*step;
            g.P=Picture(b,list+(int)U(b,list+8)+off,f,w,h,true);
            if(!serif)g.P.Map(a=>Pic.Round((a-15)*1.13));
            glyphs[key]=g.P;
        }
        return g;
    }
    Pic Line(string s,int height,double spacing,Color? colour,bool serif,int bold){
        var o=new Pic(height*4*s.Length,height*5);double left=10;
        foreach(char ch in s){
            if(ch==' '){left+=Pic.Round(.98*height);continue;}
            var g=Letter(ch,serif);int size=Pic.Round(height*2.0/(serif?41:30)*g.Th);double q=size/(double)g.Tw;
            o.Over(g.P.Size(size,size),(int)(left-g.L*q),height/2);
            left+=(g.R-g.L+1)*q+spacing*height*2;
        }
        o=o.Trim(20);if(colour!=null)o=o.Coloured(colour.Value.R,colour.Value.G,colour.Value.B);
        if(bold>0){var c=colour??Color.FromArgb(244,253,151);o=o.Outlined(c.R,c.G,c.B,bold);}
        return o.Size(Pic.Round(o.W/2.0),Pic.Round(o.H/2.0));
    }

    // ---- drawing helpers
    static readonly Color Dark=Color.FromArgb(5,2,12);
    static void Shade(Pic to,Pic p,double x,double y,double r=7,double drop=6,double alpha=.86,Color? colour=null){
        var c=colour??Dark;int pad=(int)(3*r+3);var s=p.Pad(pad);var a=Pic.Blur(s.Alpha(),s.W,s.H,1,r);var d=new Pic(s.W,s.H,c.R,c.G,c.B,0);
        for(int i=0;i<a.Length;i++)a[i]=(byte)(alpha*a[i]);
        d.Alpha(a);to.Put(d,x,y+drop);to.Put(p,x,y);
    }
    static void Glow(Pic to,double x,double y,double rx,double ry,int r,int g,int b,double strength){
        var o=new Pic(to.W,to.H,r,g,b,0);
        for(int j=0;j<o.H;j++)for(int i=0;i<o.W;i++)o.P[(j*o.W+i)*4+3]=(byte)(Math.Exp(-Math.Pow((j-y)/ry,2)-Math.Pow((i-x)/rx,2))*strength*255);
        to.Over(o,0,0);
    }
    // A comic panel: the picture inside a four-cornered frame with a dark, round-cornered outline.
    static void Panel(Pic to,Pic p,int[] q,int width){
        int x=Math.Min(q[0],Math.Min(q[2],Math.Min(q[4],q[6]))),y=Math.Min(q[1],Math.Min(q[3],Math.Min(q[5],q[7])));
        int w=Math.Max(q[0],Math.Max(q[2],Math.Max(q[4],q[6])))-x,h=Math.Max(q[1],Math.Max(q[3],Math.Max(q[5],q[7])))-y;
        p=p.Fit(w,h);var o=new Pic(w,h);const int n=4;
        Parallel.For(0,h,j=>{for(int i=0;i<w;i++){
            int whole=0,inner=0;
            for(int v=0;v<n;v++)for(int u=0;u<n;u++){
                double px=x+i+(u+.5)/n,py=y+j+(v+.5)/n,near=1e9;bool inside=true;
                for(int k=0;k<8;k+=2){
                    double ax=q[k],ay=q[k+1],dx=q[(k+2)&7]-ax,dy=q[(k+3)&7]-ay,l=Math.Sqrt(dx*dx+dy*dy),d=((px-ax)*dy-(py-ay)*dx)/-l;
                    if(d<0)inside=false;near=Math.Min(near,d);
                }
                if(inside){whole++;if(near>width/2.0)inner++;}
            }
            int a=(j*w+i)*4;double m=inner/(double)(n*n);
            o.P[a]=(byte)(19+(p.P[a]-19)*m+.5);o.P[a+1]=(byte)(14+(p.P[a+1]-14)*m+.5);o.P[a+2]=(byte)(24+(p.P[a+2]-24)*m+.5);o.P[a+3]=(byte)(whole*255/(n*n));
        }});
        to.Over(o,x,y);
    }

    // ---- models
    sealed class Mesh {
        public readonly double[][] Pos,Nrm,Uv;public readonly List<int[]> Tri=new List<int[]>();   // group, three corners
        public Mesh(byte[] b,string label,int count){
            int n=(int)(U(b,0)&65535);
            for(int i=0;i<n;i++){
                int t=40+i*160;if(U(b,t+156)==0)continue;string s=Encoding.ASCII.GetString(b,t,128);int z=s.IndexOf('\0');if(z>=0)s=s.Substring(0,z);if(s!=label)continue;
                int at=(int)(U(b,t+144)+U(b,32)),size=(int)U(b,t+148),p=(int)(U(b,24)+U(b,(int)(U(b,16)+U(b,t+152)+8)));
                Pos=Floats(b,p,count,3);Nrm=Floats(b,p+count*28,count,3);Uv=Floats(b,p+count*40,count,2);
                byte[] mark=Encoding.ASCII.GetBytes("ndPushBuffer");int k=0;
                for(int o=at;o+mark.Length<at+size;o++){
                    int j=0;while(j<mark.Length&&b[o+j]==mark[j])j++;if(j<mark.Length)continue;
                    int start=o+16,parts=label==Tv?(k==2?7:k==3?3:1):1;
                    for(int c=0;c<parts;c++){
                        int many=(int)U(b,start+4*c),list=at+(int)U(b,start+4*(parts+c))+64,mode=(int)U(b,start+4*(2*parts+c));
                        if(label==Horn&&k!=1)continue;
                        if(many<3||many>65535||list+2*many>b.Length||(mode!=6&&mode!=7))throw new InvalidDataException("A model on this disc could not be read.");
                        for(int v=2;v<many;v++){
                            int e=BitConverter.ToUInt16(b,list+2*(mode==6||label==Horn?v-2:0)),f=BitConverter.ToUInt16(b,list+2*v-2),g=BitConverter.ToUInt16(b,list+2*v);
                            if(e>=count||f>=count||g>=count)throw new InvalidDataException("A model on this disc could not be read.");
                            if(e!=f&&f!=g&&e!=g)Tri.Add(new[]{k,e,f,g});
                        }
                    }
                    k++;
                }
                return;
            }
            throw new InvalidDataException("A model is missing on this disc.");
        }
        static double[][] Floats(byte[] b,int at,int n,int w){var o=new double[n][];for(int i=0;i<n;i++){o[i]=new double[w];for(int j=0;j<w;j++)o[i][j]=BitConverter.ToSingle(b,at+(i*w+j)*4);}return o;}
    }
    static double[] Unit(double x,double y,double z){double l=Math.Max(1e-8,Math.Sqrt(x*x+y*y+z*z));return new[]{x/l,y/l,z/l};}
    static double Dot(double[] a,double[] b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
    static double[] Turn(double[] m,double x,double y,double z){return new[]{m[0]*x+m[1]*y+m[2]*z,m[3]*x+m[4]*y+m[5]*z,m[6]*x+m[7]*y+m[8]*z};}
    static double[] Times(double[] a,double[] b){var o=new double[9];for(int i=0;i<3;i++)for(int j=0;j<3;j++)for(int k=0;k<3;k++)o[i*3+j]+=a[i*3+k]*b[k*3+j];return o;}
    static double[] Basis(double ax,double ay,double az){
        const double d=Math.PI/180;double a=Math.Cos(ax*d),b=Math.Cos(ay*d),c=Math.Cos(az*d),f=Math.Sin(ax*d),g=Math.Sin(ay*d),h=Math.Sin(az*d);
        return Times(Times(new[]{c,-h,0,h,c,0,0,0,1},new[]{1,0,0,0,a,-f,0,f,a}),new[]{b,0,g,0,1,0,-g,0,b});
    }
    static void Sample(Pic p,double u,double v,double[] o){
        double x=Math.Max(0,Math.Min(1,u))*(p.W-1),y=Math.Max(0,Math.Min(1,v))*(p.H-1);int j=(int)x,i=(int)y,jj=Math.Min(p.W-1,j+1),ii=Math.Min(p.H-1,i+1);x-=j;y-=i;
        for(int c=0;c<3;c++)o[c]=(p.P[(i*p.W+j)*4+c]*(1-x)+p.P[(i*p.W+jj)*4+c]*x)*(1-y)+(p.P[(ii*p.W+j)*4+c]*(1-x)+p.P[(ii*p.W+jj)*4+c]*x)*y;
    }
    // Calls paint(triangle, weights, pixel) for every nearest point of the mesh.
    static void Raster(int w,int h,List<int[]> tris,double[][] seen,double[] sx,double[] sy,double eye,Action<int[],double[],int> paint){
        var depth=new double[w*h];for(int i=0;i<depth.Length;i++)depth[i]=-1e5;var q=new double[3];
        foreach(var t in tris){
            int a=t[1],b=t[2],c=t[3];
            int x0=Math.Max(0,(int)Math.Floor(Math.Min(sx[a],Math.Min(sx[b],sx[c])))),x1=Math.Min(w,(int)Math.Ceiling(Math.Max(sx[a],Math.Max(sx[b],sx[c]))));
            int y0=Math.Max(0,(int)Math.Floor(Math.Min(sy[a],Math.Min(sy[b],sy[c])))),y1=Math.Min(h,(int)Math.Ceiling(Math.Max(sy[a],Math.Max(sy[b],sy[c]))));
            double det=(sy[b]-sy[c])*(sx[a]-sx[c])+(sx[c]-sx[b])*(sy[a]-sy[c]);if(Math.Abs(det)<1e-5)continue;
            for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
                double fa=((sy[b]-sy[c])*(x+.5-sx[c])+(sx[c]-sx[b])*(y+.5-sy[c]))/det,fb=((sy[c]-sy[a])*(x+.5-sx[c])+(sx[a]-sx[c])*(y+.5-sy[c]))/det;
                if(fa<-1e-6||fb<-1e-6||fa+fb>1.000001)continue;
                q[0]=fa;q[1]=fb;q[2]=1-fa-fb;
                if(eye>0){q[0]/=eye-seen[a][2];q[1]/=eye-seen[b][2];q[2]/=eye-seen[c][2];double s=q[0]+q[1]+q[2];q[0]/=s;q[1]/=s;q[2]/=s;}
                double z=q[0]*seen[a][2]+q[1]*seen[b][2]+q[2]*seen[c][2];if(z<=depth[y*w+x])continue;
                depth[y*w+x]=z;paint(t,q,y*w+x);
            }
        }
    }
    static double[] Mix(double[][] v,int[] t,double[] q){var a=v[t[1]];var o=new double[a.Length];for(int i=0;i<o.Length;i++)o[i]=q[0]*a[i]+q[1]*v[t[2]][i]+q[2]*v[t[3]][i];return o;}

    // The haunted television with Cooper [60017] on its curved screen.
    Pic Television(double scale,double ax,double ay,double az){
        int w=(int)(30*scale),h=(int)(40*scale),n=tv.Pos.Length;var m=Basis(ax,ay,az);var seen=new double[n][];var sx=new double[n];var sy=new double[n];
        for(int i=0;i<n;i++){var p=tv.Pos[i];var v=seen[i]=Turn(m,p[0],p[1]-16.25,p[2]-7.2);double k=73/(73-v[2]);sx[i]=v[0]*scale*k+w*.5;sy[i]=-v[1]*scale*k+h*.5;}
        var light=Unit(-.45,.72,.69);var shine=Unit(-.39,.41,1);var o=new Pic(w,h);
        Pic cooper=Get(60017),bars=Get(1077);var skins=new Dictionary<int,Pic>{{0,Get(749)},{1,Get(752)},{2,Get(742)},{3,Get(742)},{5,Get(747)},{12,Get(752)}};
        double[] c=new double[3],s=new double[3];
        Raster(w,h,tv.Tri.Where(t=>t[0]!=9&&t[0]!=11).ToList(),seen,sx,sy,73,(t,q,at)=>{   // 9 and 11: plug and mains lead, behind the set
            int k=t[0];var uv=Mix(tv.Uv,t,q);var f=Mix(tv.Pos,t,q);var nn=Mix(tv.Nrm,t,q);var r=Turn(m,nn[0],nn[1],nn[2]);r=Unit(r[0],r[1],r[2]);
            bool metal=k==6||k==7||k==10;double gloss=Math.Max(0,Math.Min(1,Dot(r,shine))),front=Math.Max(0,Math.Min(1,r[2])),rim=(1-front)*(1-front),diffuse=Math.Max(0,Dot(r,light));
            if(k==4){
                Sample(cooper,(uv[0]-.5)*.94+.465,(uv[1]-.49)*1.03+.49,c);Sample(bars,uv[0],uv[1],s);
                double ex=(uv[0]-.5)*2.75,ey=(uv[1]-.49)*2.25,e=ex*ex+ey*ey,fade=1.08-.37*e*e,wave=Math.Sin(uv[1]*Math.PI*192)*8,spot=Math.Exp(-(Math.Pow(uv[0]-.715,2)/.009+Math.Pow(uv[1]-.17,2)/.015));
                c[0]=(c[0]*.90+s[0]*.082+2)*fade+wave+spot*60;c[1]=(c[1]*1.06+s[1]*.082+7)*fade+wave+spot*72;c[2]=(c[2]*1.14+s[2]*.082+21)*fade+wave+spot*80;
            }else{
                Pic skin;if(skins.TryGetValue(k,out skin))Sample(skin,uv[0],uv[1],c);else if(metal){c[0]=124;c[1]=113;c[2]=115;}else{c[0]=77;c[1]=48;c[2]=40;}
                double lit=(.28+.20*Math.Max(0,Math.Min(1,(f[1]-3)/19))+diffuse*.8)*(k==1?.73:1),g1=Math.Pow(gloss,metal?20:32),g2=Math.Pow(gloss,7);
                c[0]=c[0]*lit*1.07+g1*118+g2*26+rim*38;c[1]=c[1]*lit*.95+g1*99+g2*18+rim*58;c[2]=c[2]*lit*.89+g1*68+g2*12+rim*82;
                if(k==2||k==3||k==5){
                    double radius=Math.Sqrt(Math.Pow(f[0]/5.1,2)+Math.Pow((f[1]-16.25)/4.8,2)),e=Math.Exp(-Math.Max(radius-1,0)*4.8)*Math.Max(0,Math.Min(1,(f[2]-5)/2));
                    if(k==5){c[0]+=e*55+20;c[1]+=e*88+19;c[2]+=e*123+4;}else{c[0]+=e*12;c[1]+=e*29;c[2]+=e*49;}
                }
            }
            for(int i=0;i<3;i++)o.P[at*4+i]=Pic.Byte(c[i]);o.P[at*4+3]=255;
        });
        return o;
    }
    // The bell of the gramophone, for Audio.
    Pic Bell(){
        int n=horn.Pos.Length;var m=Basis(0,99,6);var seen=new double[n][];var sx=new double[n];var sy=new double[n];
        for(int i=0;i<n;i++){var p=horn.Pos[i];var v=seen[i]=Turn(m,p[0]+1,p[1],p[2]);sx[i]=v[0]*20+175;sy[i]=-v[1]*20+175;}
        var light=Unit(-.6,.8,.4);var shine=Unit(-.25,.42,.8);var skin=Get(4458);var o=new Pic(350,350);var c=new double[3];
        Raster(350,350,horn.Tri.Where(t=>Math.Min(t[1],Math.Min(t[2],t[3]))>=645&&Math.Max(t[1],Math.Max(t[2],t[3]))<=820).ToList(),seen,sx,sy,0,(t,q,at)=>{
            var uv=Mix(horn.Uv,t,q);var f=Mix(horn.Pos,t,q);var nn=Mix(horn.Nrm,t,q);var r=Turn(m,nn[0],nn[1],nn[2]);r=Unit(r[0],r[1],r[2]);
            Sample(skin,uv[0]-Math.Floor(uv[0]),uv[1]-Math.Floor(uv[1]),c);
            double d=.52+Math.Max(0,Math.Min(1,Dot(r,light))),g=Math.Pow(Math.Max(0,Math.Min(1,Dot(r,shine))),11),k=Math.Max(.23,Math.Min(1.2,1.13-f[2]*.12));
            o.P[at*4]=Pic.Byte((c[0]*d*1.25+g*156)*k);o.P[at*4+1]=Pic.Byte((c[1]*d*1.1+g*140)*k);o.P[at*4+2]=Pic.Byte((c[2]*d*.8+g*110)*k);o.P[at*4+3]=255;
        });
        return o.Trim(0);
    }

    // ---- the front page
    static Pic Paper(Pic sheet,int w,int h,int edge){   // the vine border, its worn lower edge replaced by the upper one
        var p=sheet.Size(w,h);p.Paste(p.Crop(0,0,w,edge).Turned(),0,h-edge);return p;
    }
    Pic Strip(){
        var paper=Get(60654).Turned();
        // Opening still [60861] on more of its own paper, and the balloon [2687]
        var party=Get(60861);var pad=party.Crop(42,44,590,73).Size(712,37);var bg=new Pic(712,420);
        for(int y=0;y<420;y+=37)bg.Paste(y%74==0?pad:pad.Upended(),0,y);
        var art=party.Crop(24,44,622,369);
        for(int y=0;y<art.H;y++)for(int x=0;x<art.W;x++){
            int a=Math.Min(y,art.H-1-y)<22?Math.Min(y,art.H-1-y)*255/22:255,i=(y*art.W+x)*4,xx=art.W-1-x;
            if(xx<28&&art.P[i]>226&&art.P[i+1]>215&&art.P[i+2]>163)a=Math.Min(a,(int)(255*Math.Pow(xx/28.0,.88)));
            art.P[i+3]=(byte)a;
        }
        bg.Over(art.Wide(648).Crisp(),-8,59);
        Shade(bg,Get(2687).Trim(65).Wide(217).Crisp(),448,97,3,3,.88,Color.FromArgb(53,31,35));
        // Two setup panels on the left, one much taller reveal on the right
        var band=new Pic(1920,1080);
        band.Over(Paper(Part(paper,0,0,1,928/1024.0),1130,426,22),66,295);
        Panel(band,bg,new[]{86,315,761,312,697,701,87,699},8);
        Pic flash=Get(1054).Fit(430,396),bars=Get(1077).Fit(430,396);
        for(int i=0;i<flash.P.Length;i+=4){
            for(int c=0;c<3;c++)flash.P[i+c]=(byte)(flash.P[i+c]+.12*(bars.P[i+c]-flash.P[i+c]));
            int l=Pic.Grey(flash.P,i);double t=l<127?l/127.0:(l-127)/128.0;int[] a=l<127?new[]{13,10,27}:new[]{52,86,135},b=l<127?new[]{52,86,135}:new[]{204,242,255};
            for(int c=0;c<3;c++)flash.P[i+c]=(byte)(a[c]+(b[c]-a[c])*t);flash.P[i+3]=255;
        }
        Panel(band,flash,new[]{775,312,1154,316,1117,699,711,701},8);
        var page=Paper(paper,786,724,22);
        var room=Get(67348).Crop(5,5,315,234).Fit(747,765).Bright(.72).Blurred(1.9);
        Glow(room,350,331,314,344,73,151,219,.68);
        foreach(var z in new[]{new[]{75,336,357,15},new[]{662,430,330,-28}})Shade(room,Get(55194).Trim(25).High(z[2]).Rotated(z[3]),z[0],z[1],8,0,.98,Color.FromArgb(102,185,255));
        Panel(page,room.Crop(0,0,747,687),new[]{20,19,763,21,765,705,20,703},8);
        // The little feet come out over the paper, while the antenna stays cropped inside.
        var layout=new Pic(786,934);layout.Over(page,0,0);
        say("Drawing Cooper’s television",.5);
        var layer=new Pic(786,934);Shade(layer,Television(64,2,-14,-5).Wide(930),361,332,17,13,.9,Color.FromArgb(8,3,15));
        layout.Over(layer.Crop(0,24,786,934),0,24);
        Shade(band,layout.Rotated(-3.5),1458,520,9,8,.88);
        Shade(band,Get(60131).Trim(25).High(147).Rotated(-19),1761,206,5,5,.9);
        return band;
    }
    public const int Halo=26;   // room around the lit pictures for the light to fade out
    void Store(string name){
        var r=canvas.Box(0);var tile=canvas.Crop(r.Left,r.Top,r.Right,r.Bottom);layers.Add(name+" "+r.X+" "+r.Y+" "+r.Width+" "+r.Height);tile.Save(File_(name));
        if(name!="slate"&&name!="home"&&name!="ready"&&name!="divider"){
            // A wash of light in the shape of the splat and the letters
            tile=tile.Pad(Halo);var a=tile.Alpha();for(int i=0;i<a.Length;i++)a[i]=a[i]>180?(byte)255:(byte)0;
            a=Pic.Blur(a,tile.W,tile.H,1,6);for(int i=0;i<a.Length;i++)a[i]=(byte)Math.Min(235,2*a[i]);
            var glow=new Pic(tile.W,tile.H,222,255,100,0);glow.Alpha(a);glow.Over(tile.Bright(1.19),0,0);glow.Save(File_(name+"-hot"));
        }
        if(name!="slate")canvas=new Pic(1920,1080);
    }
    string File_(string name){return Path.Combine(to,name+".png");}
    void Compose(){
        say("Setting the page",.38);
        var slate=Get(67279);canvas=new Pic(1920,1080);
        foreach(var c in new[]{new[]{0,180,0,387},new[]{180,460,387,1533},new[]{460,640,1533,1920}})canvas.Paste(slate.Crop(c[0],0,c[1],480).Size(c[3]-c[2],1080),c[2],0);
        canvas=canvas.Contrast(1.11);Glow(canvas,955,16,555,191,73,65,94,.43);
        Store("slate");
        const int focus=589;
        Shade(canvas,Strip(),960,540,11,9);
        say("Lettering",.8);
        title=title.Trim(0);
        Shade(canvas,title.Wide(419),focus,128,6,5);
        Shade(canvas,Line("REMASTERED",25,.25,Color.FromArgb(255,245,207),true,0),focus,263,3,3);
        Store("home");
        Shade(canvas,Get(60040).Trim(25).Size(534,154),focus,747,8,7);
        var play=Line("PLAY",72,.066,Color.FromArgb(36,17,47),false,1).Map(a=>Pic.Round(1.8*(a-56)));
        Shade(canvas,Get(93).Trim(65).Wide(82),focus-play.W/2-17,746,3,3,.58);
        canvas.Put(play,focus+51,744);
        Store("play");
        Pic ready=Line("ISO ready",34,.055,Color.FromArgb(255,244,210),true,1),setup=Line("Disc setup",37,.052,null,false,0),arrow=Get(60061).Trim(25).High(27);
        double x=focus-(82+ready.W+75+setup.W+arrow.W+14)/2.0;
        var disc=new Pic(88,72);disc.Put(Get(60049).Trim(25).Wide(72),38,33);Shade(disc,Get(60940).Trim(25).Wide(38),66,49,2,1,1);
        Shade(canvas,disc,x+35,861,3,3);x+=82;
        Shade(canvas,ready,x+ready.W/2.0,864,3,3);Store("ready");x+=ready.W+37;
        canvas.Paste(new Pic(2,41,173,159,129,255),(int)x-1,842);Store("divider");x+=38;
        Shade(canvas,setup,x+setup.W/2.0,861,3,3);Shade(canvas,arrow,x+setup.W+14+arrow.W/2.0,861,3,3);Store("disc");
        Pic[] icons={Get(61374).Trim(68).High(89),Bell().High(69),Get(15606).Trim(70).Wide(86),Get(43).Trim(68).Wide(81)};
        string[] names={"Graphics","Audio","Controls","Advanced"};var words=names.Select(n=>Line(n,46,.042,null,false,0)).ToArray();
        double gap=(1420-icons.Sum(i=>i.W+18)-words.Sum(i=>i.W))/3.0;x=250;
        for(int i=0;i<4;i++){Shade(canvas,icons[i],x+icons[i].W/2.0,974,3,4);x+=icons[i].W+18;Shade(canvas,words[i],x+words[i].W/2.0,975,3,4);x+=words[i].W+gap;Store(names[i].ToLowerInvariant());}
    }
    public static string Key(string word){return new string(word.ToLowerInvariant().Where(Char.IsLetterOrDigit).ToArray());}
    // Every heading and button of the settings pages. "Light" ones are also drawn on the dark background.
    static readonly string[] Headings={"Display","Light & shade","Renderer","Textures & diagnostics","Xbox game image","Sound & speakers","Sticks & view","How to play","Handy keys","Move & fight","Buttons","How will you play?",
        "How should the game look?","Would you like ray tracing?","All set!"};
    static readonly string[] Light={"Back","Apply","Revert","Reset to default","Next","Skip","Checking","Check ISO","Game running"};
    void Extras(){
        say("Finishing",.9);
        Paper(Get(60654).Turned(),1024,1024,93).Save(File_("page"));
        foreach(var p in new Dictionary<string,int>{{"splat",60040},{"check",60940},{"alert",60131},{"arrow",60061},{"discIcon",60049}})Get(p.Value).Trim(25).Save(File_(p.Key));
        Television(38,2,-13,-6).Wide(560).Trim(25).Save(File_("portrait"));title.Save(File_("logo"));
        foreach(string w in Headings.Concat(Light))Line(w,43,.035,Color.FromArgb(57,27,62),true,1).Save(File_("type-"+Key(w)+"-dark"));
        foreach(string w in Light)Line(w,43,.035,Color.FromArgb(255,245,206),true,1).Save(File_("type-"+Key(w)));
        var icon=Get(61374).Trim(60);double k=Math.Min(245.0/icon.W,245.0/icon.H);var z=new Pic(256,256);Shade(z,icon.Size(Pic.Round(icon.W*k),Pic.Round(icon.H*k)),128,125,4,3,.83);
        Icon(z,Path.Combine(to,"Telly.ico"));
    }
    static void Icon(Pic p,string file){
        int[] sizes={16,24,32,48,64,128,256};var data=sizes.Select(n=>{using(var m=new MemoryStream())using(var b=p.Size(n,n).Image()){b.Save(m,System.Drawing.Imaging.ImageFormat.Png);return m.ToArray();}}).ToArray();
        using(var w=new BinaryWriter(File.Create(file))){
            w.Write((short)0);w.Write((short)1);w.Write((short)sizes.Length);int at=6+16*sizes.Length;
            for(int i=0;i<sizes.Length;i++){w.Write((byte)sizes[i]);w.Write((byte)sizes[i]);w.Write((short)0);w.Write((short)1);w.Write((short)32);w.Write(data[i].Length);w.Write(at);at+=data[i].Length;}
            foreach(var d in data)w.Write(d);
        }
    }
}
