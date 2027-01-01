// SPDX-License-Identifier: GPL-2.0-only
// Reads the first picture of a silent Bink movie (BIKi), with its transparency.
// Written after FFmpeg's binkvideo decoder and using its constant tables: Copyright (c) 2009 Konstantin Shishkov,
// (c) 2011 Peter Ross, LGPL-2.1-or-later, used here under the GPL as section 3 of that licence allows.
using System;
using System.IO;

internal static class Bink {
    const string TreeBits=
        "000102030405060708090a0b0c0d0e0f0001030507090b0d0f131517191b1d1f0002010905150d1d03130b1b07170f1f0002060109050d1d03130b1b07170f1f000402060109050d03130b"+
        "1b07170f1f0004020a060e0109050d030b07170f1f00020a060e0109050d030b1b07170f1f00010503130b1b3b072717370f2f1f3f000103130b2b1b3b072717370f2f1f3f0001050d0313"+
        "0b1b072717370f2f1f3f000201050d03130b1b0717370f2f1f3f000109050d03130b1b0717370f2f1f3f00020103130b1b3b072717370f2f1f3f00010503072717370f4f2f6f1f5f3f7f00"+
        "010503071737770f4f2f6f1f5f3f7f0002010503072717370f2f6f1f5f3f7f";
    const string TreeLens=
        "040404040404040404040404040404040104050505050505050505050505050502020404050505050505050505050505020303040404050505050505050505050303030304040404050505"+
        "050505050503030404040404040404040405050505020404040404040404040505050505050103030505050606060606060606060601020505060606060606060606060606010304040505"+
        "050506060606060606060202030404050505050506060606060601040404040505050505060606060606020202050505060606060606060606060103030306060606070707070707070701"+
        "03030305060707070707070707070702020303030606060606070707070707";
    const string ScanOrder=
        "0001080902030a0b04050c0d06070e0f14151c1d16171e1f101118192021282922232a2b3031383932333a3b12131a1b24252c2d26272e2f34353c3d36373e3f";
    const string Runs=
        "00081018202830383931292119110901020a121a222a323a3b332b231b130b03040c141c242c343c3d352d251d150d05060e161e262e363e3f372f271f170f073b3a3938303132332b2a29"+
        "28202122231b1a1918101112130b0a090800010203040506070f0e0d0c141516171f1e1d1c242526272f2e2d2c343536373f3e3d3c1911121a1b130b03020a090100081018202830383931"+
        "292a323a3b332b2322211d15161e1f170f07060e0d05040c141c242c343c3d352d2e363e3f372f272625030b020a0109000810181119121a131b232b222a2129202830383139323a333b3c"+
        "343d353e363f372f272e262d252c241c141d151e161f170f070e060d050c04181910110809000102030a0b12131a1b1c1d14150c0d040506070e0f16171e1f27262f2e37363f3e3d3c3534"+
        "2d2c252423222b2a33323b3a39383130292821200001020308090a0b1011121318191a1b2021222328292a2b3031323338393a3b040506070c0d0e0f141516171c1d1e1f242526272c2d2e"+
        "2f343536373c3d3e3f06070f0e0d050c04030b020a0901000810181119121a131b141c151d161e171f272f262e252d242c232b222a21292028313038393a323b333c343d3536373f3e0001"+
        "0203040506070f0e0d0c0b0a090810111213141516171f1e1d1c1b1a191820212223242526272f2e2d2c2b2a292830313233343536373f3e3d3c3b3a39380008090102030b0a12131b1a19"+
        "1110182028292122232b2a32313038393a3b33343c3d3e3f3736352d2c2425262e2f271f17161e1d1c14150d0c0405060e0f07181910110809000102030a0b12131a1b1c1d14150c0d0405"+
        "06070e0f16171e1f26272e2f36373e3f3c3d34352c2d242522232a2b32333a3b383930312829202100080109020a030b131b121a1119101820282129222a232b333b323a313930383c343d"+
        "353e363f372f272e262d252c241f171e161d151c140c040d050e060f0700081018191a1b130b0302010911120a040c141c1d1e1f170f0706050d15160e242c343c3d3e3f372f2726252d35"+
        "362e20283038393a3b332b2322212931322a0008090102030b0a131b1a1211101819212028292a22232b333b3a3231393830343c3d35363e3f372f27262e2d2c24251d1c1415161e1f170e"+
        "0f0706050d0c04181008000102030b131b1a19110a09121c140c040506070f171f1e1d150e0d163c342c242526272f373f3e3d352e2d36383028202122232b333b3a39312a293200080901"+
        "020a12111018191a1b130b0307060e0f1716150d05040c141c1d1e1f3f3e36372f2e2d353d3c342c24252627383031393a322a2928202122232b333b000108091011181920212829303138"+
        "393a3b32332a2b22231a1b12130a0b020304050c0d14151c1d24252c2d34353c3d3e3f36372e2f26271e1f16170e0f0607";
    const string Quant=
        "00100000016315001e83d002a5350014e7b0016577002f1e6002724c0010000000eeda00241020017f9b000be80000611e001083c000a5520021f88001dc530027fad001f6970014819"+
        "000a7430015a310009688002346f0030ee5001fbfa002c096001d00000283960019247001f9aa002346f001fbfa001dc5300231b80012f12001e06c000cb1000119a8001c48c0019748"+
        "0014e8600122af002c6280027f2000297b50023f320025000001ab6b001d12200159b300126690008d43000ee1f00075ed001490c0010288000f735000ef51000e0f100072ad000a4d8"+
        "00065170015555001d9710028afc00386f1001bdf9001dc9f003ed33003431100155550013e780030158001ff7a000fe00000817d001604f000dc6d002d4b50027b1900354e70029e1f"+
        "001b577000df04001cd96000c8b6002f09500413dc002a54e003ab730026aab0035a1e002185e002a238002f095002a54e0027b19002ecf5001941800280900010ec0001778a0025b66"+
        "0021f0b001be090018394003b2e0003542a00374f1002feee003155500239e40026c2d001ccee001888c000bc590013d7e0009d3c001b6bb00158b5001499c0013f170012bec00098e6"+
        "000dbcb00086c9001aaab0024fce0032dbb00468ad0022d7800253c7004e87f00413d5001aaab0018e16003c1ae0027f580013d80000a1dc001b863001138800389e200319df0042a21"+
        "00345a700222d400116c500240fc000fae3003acba00518d30034ea1004964f003055500430a50029e760034ac5003acba0034ea100319df003a833001f91e00320b40015270001d56d"+
        "002f23f002a6ce0022d8b001e4790049f980042935004522d003bea9003daab002c85d0030738002402a001eaaf000eb6f0018cde000c48a0022469001aee20019c020018edd00176e7"+
        "000bf2000112be000a87b0020000002c62a003d07a0054a690029cf6002caef005e3cc004e4990020000001ddb40048204002ff360017d01000c23c00210770014aa30043f0f003b8a6"+
        "004ff5a003ed2e00290320014e86002b4610012d1100468df0061dca003f7f5005812c003a000005072c003248d003f35300468df003f7f5003b8a600463700025e24003c0d80019620"+
        "002334f00389190032e910029d0d002455e0058c50004fe3f0052f690047e65004a00000356d6003a243002b3650024cd20011a85001dc3e000ebd900292180020510001ee69001dea2"+
        "001c1e2000e55900149b0000ca2d002aaab003b2e300515f80070de20037bf2003b93e007da650068621002aaab0027cf000602b1003fef3001fc0100102fa002c09f001b8da005a96a"+
        "004f632006a9ce0053c3e0036aed001be090039b2d001916b005e12900827b80054a9c00756e5004d555006b43b00430bc005446f005e1290054a9c004f632005d9eb00328300050121"+
        "0021d80002ef14004b6cc0043e160037c11003072800765c0006a855006e9e2005fddb0062aab00473c8004d85a00399dc003111800178b20027afd0013a770036d76002b16a0029337"+
        "0027e2e00257d800131cc001b7960010d910038000004daca006acd5009423800492ae004e32200a4ea5008900c003800000343fb007e3880053e9f0029ac100153e80039cd0002429e"+
        "0076e5b0068322008bede006df110047c57002496b004bbab0020edd007b78600ab421006f1ed009a20d0065800008cc8e0057ff7006e9d2007b786006f1ed0068322007ae0400424bf"+
        "006917b002c6b8003d9cb0062feb005917d00492d7003f964009b58c008bcef00912f8007dd300081800005d7f70065bf6004b9f10040670001ee69003416c0019cbc0047faa00388dc"+
        "0036138003459c003134c001915c00240f500161cf00400000058c54007a0f400a94d300539ec00595dd00bc798009c9320040000003bb680090409005fe6d002fa01001847700420ee"+
        "00295470087e1f007714c009feb5007da5d00520640029d0d00568c30025a21008d1be00c3b94007efea00b0258007400000a0e59006491a007e6a7008d1be007efea007714c008c6e0"+
        "004bc4800781b10032c3f004669f00712320065d220053a1a0048abc00b18a0009fc7f00a5ed3008fcc90094000006adac007448700566ca00499a5002350b003b87b001d7b30052430"+
        "0040a20003dcd3003bd4500383c5001cab30029361001945a0050000006ef69009893100d3a070068867006fb5500eb97e00c3b7e0050000004aa4200b450b0077e08003b881001e595"+
        "005292a0033a9900a9da70094d9f00c7e62009d0f4006687d0034450006c2f4002f0aa00b062d00f4a78009ebe400dc2ee009100000c91ef007db61009e05000b062d009ebe40094d9f"+
        "00af898005eb59009621d003f74f0058046008d6be007f46a00688a0005ad6b00ddec800c7b9f00cf68700b3bfb00b9000008591700915a8006c07d005c00e002c24d004a69a0024d9f"+
        "0066d3c0050ca7004d407004ac9600464b60023d5f0033839001f9710060000008527e00b716e00fdf3c007d6e100860cc011ab6300eadcb0060000005991c00d860d008fda30047702"+
        "00246b30063165003dfea00cbd2e00b29f100efe0f00bc78b007b096003eb930081d24003873200d3a9c012595d00be7df010838400ae00000f15850096da800bd9fa00d3a9c00be7df"+
        "00b29f100d2a500071a6b00b4289004c25f00699ee00a9b4a0098bb2007d727006d01a010a4f000efabe00f8e3c00d7b2e00de00000a048200ae6ca0081a2f006e6770034f9000594b9"+
        "002c38c007b6490060f2f005cb3c0059be700545a7002b00c003dd110025e87008000000b18a800f41e801529a500a73d700b2bbb0178f2f0139264008000000776cf012081200bfcd9"+
        "005f40200308ef00841dc0052a8e010fc3e00ee297013fd6900fb4b900a40c80053a1a00ad186004b442011a37b018772700fdfd401604b000e80000141cb100c923500fcd4d011a37b"+
        "00fdfd400ee2970118dc0009788f00f0362006587f008cd3d00e246300cba4300a743400915770163140013f8fe014bda5011f992012800000d5b5800e890d00acd9400933490046a15"+
        "00770f7003af6500a4861008143f007b9a60077a890070789003956500526c200328b400c0000010a4fd016e2db01fbe7800fadc3010c19802356c701d5b9600c000000b323701b0c1a"+
        "011fb46008ee030048d6600c62ca007bfd50197a5d01653e301dfc1e0178f1600f612c007d7270103a490070e6401a7539024b2bb017cfbd0210709015c00001e2b0a012db4f017b3f4"+
        "01a7539017cfbd01653e301a54a000e34d7016851300984be00d33dc0153695013176500fae4e00da03302149e101df57d01f1c7801af65b01bc0000140904015cd94010345e00dccee"+
        "0069f2000b2972005871800f6c9100c1e5e00b967800b37ce00a8b4e0056018007ba22004bd0e011000001794660206c0c02cf87f016362a017bced03210440299714011000000fdc79"+
        "0265125019794e00ca68500672fb0118bf400afa6d024180401fa18102a7a80021600a015c9a900b1b77016fd3c009ff0d0257b66033fd33021bba202ec9f701ed00002abcf901ab6b0"+
        "02194440257b66021bba201fa1810254d38014203001fe73000d7c0e012b42301e0d5201b0bcf01636ee0134d9e02f28a902a711b02c12ff0263256027500001c621b01ee33c016f4db"+
        "0138cfb009616e00fd00c007d4b7015d9ce0112b060106a8000fe46400ef0040079d7700af25b006b67f016000001e83cf029f53d03a328601cbe9001eb842040c9c2035d2930160000"+
        "01486ba0319630020f7560105f060085891016b51e00e350602eb5aa028ef20036f8e102b30fe01c322500e5fc701dc03000cefb7030819304347ac02ba78603c8ce5027e0000374ee7"+
        "022921202b7494030819302ba786028ef2003045d001a0b89029494d011735d0183469026e410023003901cbf8f018fb0903d0771036ecba03909860316e52032e000024bb33027f8e4"+
        "01db5570194d0900c23bb01476a600a225601c470a01637ad0153e8701490fa01354b9009dad600e2a94008aff001c0000026d64d03566aa04a11c20249572027190e0527525044805e"+
        "01c000001a1fd603f1c3e029f4f9014d60700a9f4401ce68301214f003b72d90341911045f6f0036f889023e2bb0124b5b025dd5401076e903dbc30055a1090378f6404d1069032c000"+
        "046646c02bffb90374e8e03dbc300378f64034191103d702002125f50348bd601635bc01ece570317f5b02c8beb02496b601fcb2204dac61045e77804897c203ee97f040c00002ebfb5"+
        "032dfae025cf86020338000f734b01a0b5f00ce5e2023fd5301c46dc01b09c401a2ce10189a6000c8ae201207a500b0e77022000002f28cc040d818059f0fe02c6c5302f79da0642089"+
        "0532e29022000001fb8f104ca24b032f29c0194d0900ce5f702317e8015f4db048300703f4303054f4ff042c01402b935101636ee02dfa79013fe1a04af6cc067fa67043774305d93ee"+
        "03da00005579f10356d61043288804af6cc043774303f430304a9a70028406003fce6001af81b025684503c1aa5036179d02c6ddd0269b3c05e5152054e23705825fe04c64ad04ea000"+
        "038c43703dc67802de9b502719f7012c2db01fa01800fa96e02bb39b022560c020d50001fc8c801de00700f3aee015e4b700d6cfe02c000003d079e053ea79074650c0397d2003d7083"+
        "081938306ba52502c00000290d750632c61041eeac020be0c010b12102d6a3b01c6a0c05d6b54051de4006df1c205661fb038644b01cbf8f03b8060019df6d06103260868f570574f0b"+
        "07919ca04fc00006e9dce0452423056e92806103260574f0b051de400608ba00341713052929a022e6ba03068d204dc82104600710397f1e031f61107a0ee206dd974072130c062dca3"+
        "065c000049766504ff1c903b6aae0329a120184776028ed4d01444ac0388e1402c6f5a02a7d0f02921f4026a973013b5ad01c55280115fdf";

    static byte[] Bytes(string s){var b=new byte[s.Length/2];for(int i=0;i<b.Length;i++)b[i]=Convert.ToByte(s.Substring(2*i,2),16);return b;}
    static readonly byte[] scan=Bytes(ScanOrder),patterns=Bytes(Runs);
    static readonly int[] quant=Numbers();
    static int[] Numbers(){var o=new int[1024];for(int i=0;i<1024;i++)o[i]=Convert.ToInt32(Quant.Substring(7*i,7),16);return o;}
    static readonly byte[] codes=Codes();   // [tree*128 + next seven bits] = symbol | length<<4
    static byte[] Codes(){
        byte[] b=Bytes(TreeBits),l=Bytes(TreeLens);var o=new byte[16*128];
        for(int t=0;t<16;t++)for(int s=0;s<16;s++){int n=l[t*16+s];for(int v=b[t*16+s];v<128;v+=1<<n)o[t*128+v]=(byte)(s|n<<4);}
        return o;
    }
    static InvalidDataException Bad(){return new InvalidDataException("The title movie on this disc could not be read.");}

    sealed class Bits {
        readonly byte[] d;readonly int end;public int At;
        public Bits(byte[] data,int start,int size){d=data;At=start*8;end=(start+size)*8;}
        public int Peek(int n){int v=0;for(int i=0;i<n;i++){int p=At+i;if(p<end)v|=(d[p>>3]>>(p&7)&1)<<i;}return v;}
        public int Get(int n){if(At+n>end)throw Bad();int v=Peek(n);At+=n;return v;}
        public bool Bit(){return Get(1)!=0;}
        public int Signed(int v){return v!=0&&Bit()?-v:v;}
        public void Align(){At=(At+31)&~31;}
    }
    sealed class Tree {
        int kind;readonly byte[] sym=new byte[16];
        public void Read(Bits b){
            kind=b.Get(4);for(int i=0;i<16;i++)sym[i]=(byte)i;
            if(kind==0)return;
            if(b.Bit()){
                var used=new bool[16];int len=b.Get(3);
                for(int i=0;i<=len;i++){sym[i]=(byte)b.Get(4);used[sym[i]]=true;}
                for(int i=0;i<16&&len<15;i++)if(!used[i])sym[++len]=(byte)i;
            }else{
                int len=b.Get(2);var from=(byte[])sym.Clone();var to=new byte[16];
                for(int i=0;i<=len;i++){
                    int size=1<<i;
                    for(int t=0;t<16;t+=size*2){
                        int p=t,q=t+size,o=t;
                        while(p<t+size&&q<t+2*size)to[o++]=b.Bit()?from[q++]:from[p++];
                        while(p<t+size)to[o++]=from[p++];
                        while(q<t+2*size)to[o++]=from[q++];
                    }
                    var x=from;from=to;to=x;
                }
                Array.Copy(from,sym,16);
            }
        }
        public int Next(Bits b){int c=codes[kind*128+b.Peek(7)];b.Get(c>>4);return sym[c&15];}
    }
    const int Types=0,Subs=1,Colours=2,Patterns=3,X=4,Y=5,Dc=6,DcInter=7,RunLengths=8;
    sealed class Bundle {
        public int Len;public readonly Tree Tree=new Tree();public int[] V;public int Put,Take;public bool Over;
        public int Next(){if(Take>=Put)throw Bad();return V[Take++];}
    }
    static int Log2(int v){int n=0;while((v>>=1)!=0)n++;return n;}

    sealed class Plane {
        readonly Bits b;readonly Bundle[] s=new Bundle[9];readonly Tree[] high=new Tree[16];int lastHigh;
        readonly byte[] block=new byte[64];
        public readonly byte[] Out;public readonly int Stride;readonly int bw,bh;
        public Plane(Bits bits,int width,int height,bool chroma){
            b=bits;bw=chroma?(width+15)>>4:(width+7)>>3;bh=chroma?(height+15)>>4:(height+7)>>3;
            Stride=bw*8+8;Out=new byte[Stride*(bh*8+8)];
            int w=(Math.Max(chroma?width>>1:width,8)+7)&~7,common=Log2((w>>3)+511)+1;
            int[] len={common,Log2((w>>4)+511)+1,Log2(bw*64+511)+1,Log2((bw<<3)+511)+1,common,common,common,common,Log2(bw*48+511)+1};
            for(int i=0;i<16;i++)high[i]=new Tree();
            for(int i=0;i<9;i++){
                s[i]=new Bundle{Len=len[i],V=new int[bw*bh*64+4096]};
                if(i==Colours)foreach(var t in high)t.Read(b);
                if(i!=Dc&&i!=DcInter)s[i].Tree.Read(b);
            }
            for(int y=0;y<bh;y++)Row(y);
            b.Align();
        }
        int Count(Bundle u){   // a bundle is refilled once everything in it has been used
            if(u.Over||u.Take<u.Put)return 0;
            int n=b.Get(u.Len);if(n==0)u.Over=true;
            u.Put=u.Take=0;if(n>u.V.Length)throw Bad();return n;
        }
        int Colour(){lastHigh=high[lastHigh].Next(b);return lastHigh<<4|s[Colours].Tree.Next(b);}
        void Fill(Bundle u,int n,int v){if(u.Put+n>u.V.Length)throw Bad();for(int i=0;i<n;i++)u.V[u.Put++]=v;}
        void ReadTypes(Bundle u){
            int n=Count(u);if(n==0)return;
            if(b.Bit()){Fill(u,n,b.Get(4));return;}
            for(int last=0;u.Put<n;){int v=u.Tree.Next(b);if(v<12)Fill(u,1,last=v);else Fill(u,v==12?4:v==13?8:v==14?12:32,last);}
        }
        void ReadColours(Bundle u){int n=Count(u);if(n==0)return;if(b.Bit())Fill(u,n,Colour());else while(u.Put<n)Fill(u,1,Colour());}
        void ReadPatterns(Bundle u){int n=Count(u);while(u.Put<n){int v=u.Tree.Next(b);Fill(u,1,v|u.Tree.Next(b)<<4);}}
        void ReadMotion(Bundle u){int n=Count(u);if(n==0)return;if(b.Bit())Fill(u,n,b.Signed(b.Get(4)));else while(u.Put<n)Fill(u,1,b.Signed(u.Tree.Next(b)));}
        void ReadRuns(Bundle u){int n=Count(u);if(n==0)return;if(b.Bit())Fill(u,n,b.Get(4));else while(u.Put<n)Fill(u,1,u.Tree.Next(b));}
        void ReadDc(Bundle u,bool sign){
            int n=Count(u);if(n==0)return;
            int v=b.Get(sign?10:11);if(sign)v=b.Signed(v);
            Fill(u,1,v);
            while(u.Put<n){int k=Math.Min(n-u.Put,8),size=b.Get(4);for(int i=0;i<k;i++){if(size!=0)v+=b.Signed(b.Get(size));Fill(u,1,v);}}
        }
        void Row(int y){
            ReadTypes(s[Types]);ReadTypes(s[Subs]);ReadColours(s[Colours]);ReadPatterns(s[Patterns]);ReadMotion(s[X]);ReadMotion(s[Y]);
            ReadDc(s[Dc],false);ReadDc(s[DcInter],true);ReadRuns(s[RunLengths]);
            for(int x=0;x<bw;x++){
                int kind=s[Types].Next();
                if(kind==1){
                    if((y&1)==0){Block(s[Subs].Next());for(int j=0;j<16;j++)for(int i=0;i<16;i++)Set(x*8+i,y*8+j,block[(j>>1)*8+(i>>1)]);}
                    x++;continue;   // on odd rows the lower half of a double-size block
                }
                if(kind==0)continue;   // unchanged; before the first picture everything is black
                Block(kind);for(int j=0;j<8;j++)for(int i=0;i<8;i++)Set(x*8+i,y*8+j,block[j*8+i]);
            }
        }
        void Set(int x,int y,byte v){if(x<Stride)Out[y*Stride+x]=v;}
        void Block(int kind){
            var c=s[Colours];
            if(kind==3){   // runs along one of sixteen paths
                int path=b.Get(4)*64,i=0;
                do{
                    int run=s[RunLengths].Next()+1;if(i+run>64)throw Bad();
                    if(b.Bit()){byte v=(byte)c.Next();while(run-->0)block[patterns[path+i++]]=v;}
                    else while(run-->0)block[patterns[path+i++]]=(byte)c.Next();
                }while(i<63);
                if(i==63)block[patterns[path+63]]=(byte)c.Next();
            }else if(kind==5)Intra();
            else if(kind==6){byte v=(byte)c.Next();for(int i=0;i<64;i++)block[i]=v;}
            else if(kind==8){int p=c.Next(),q=c.Next();for(int j=0;j<8;j++){int v=s[Patterns].Next();for(int i=0;i<8;i++)block[j*8+i]=(byte)((v>>i&1)!=0?q:p);}}
            else if(kind==9){for(int i=0;i<64;i++)block[i]=(byte)c.Next();}
            else throw Bad();   // the others need an earlier picture
        }
        void Intra(){
            var d=new int[64];d[0]=s[Dc].Next();
            var coef=new int[128];var mode=new int[128];var used=new int[64];int count=0,start=64,end=64;
            foreach(int v in new[]{4,24,44}){coef[end]=v;mode[end++]=0;}
            foreach(int v in new[]{1,2,3}){coef[end]=v;mode[end++]=3;}
            for(int bits=b.Get(4)-1;bits>=0;bits--)for(int p=start;p<end;){
                if((coef[p]|mode[p])==0||!b.Bit()){p++;continue;}
                int at=coef[p],m=mode[p];
                if(m==1){mode[p]=2;for(int i=0;i<3;i++){at+=4;coef[end]=at;mode[end++]=2;}}
                else if(m==3){d[scan[at]]=Value(bits);used[count++]=at;coef[p]=0;mode[p++]=0;}
                else{
                    if(m==0){coef[p]=at+4;mode[p]=1;}else{coef[p]=0;mode[p++]=0;}
                    for(int i=0;i<4;i++,at++){if(b.Bit()){coef[--start]=at;mode[start]=3;}else{d[scan[at]]=Value(bits);used[count++]=at;}}
                }
            }
            int q=b.Get(4)*64;d[0]=(int)((long)d[0]*quant[q]>>11);
            for(int i=0;i<count;i++)d[scan[used[i]]]=(int)((long)d[scan[used[i]]]*quant[q+used[i]]>>11);
            var t=new int[64];
            for(int i=0;i<8;i++)Turn(d,i,8,t,i,8);
            for(int i=0;i<8;i++){Turn(t,i*8,1,d,i*8,1);for(int j=0;j<8;j++)block[i*8+j]=(byte)((d[i*8+j]+127)>>8);}
        }
        int Value(int bits){if(bits==0)return b.Bit()?-1:1;int v=b.Get(bits)|1<<bits;return b.Bit()?-v:v;}
        static int Mul(int a,int c){return a*c>>11;}
        static void Turn(int[] s,int a,int n,int[] o,int p,int m){
            int a0=s[a]+s[a+4*n],a1=s[a]-s[a+4*n],a2=s[a+2*n]+s[a+6*n],a3=Mul(2896,s[a+2*n]-s[a+6*n]);
            int a4=s[a+5*n]+s[a+3*n],a5=s[a+5*n]-s[a+3*n],a6=s[a+n]+s[a+7*n],a7=s[a+n]-s[a+7*n];
            int b0=a4+a6,b1=Mul(3784,a5+a7),b2=Mul(-5352,a5)-b0+b1,b3=Mul(2896,a6-a4)-b2,b4=Mul(2217,a7)+b3-b1;
            o[p]=a0+a2+b0;o[p+m]=a1+a3-a2+b2;o[p+2*m]=a1-a3+a2+b3;o[p+3*m]=a0-a2-b4;
            o[p+4*m]=a0-a2+b4;o[p+5*m]=a1-a3+a2-b3;o[p+6*m]=a1+a3-a2-b2;o[p+7*m]=a0+a2-b0;
        }
    }

    // Red, green, blue and transparency of the first picture.
    public static Pic First(byte[] f){
        if(f.Length<52||f[0]!='B'||f[1]!='I'||f[2]!='K'||f[3]!='i')throw Bad();
        int w=BitConverter.ToInt32(f,20),h=BitConverter.ToInt32(f,24),frames=BitConverter.ToInt32(f,8);uint flags=BitConverter.ToUInt32(f,36);
        if(w<8||h<8||w>2048||h>2048||(w&15)!=0||(h&15)!=0||frames<1||BitConverter.ToInt32(f,40)!=0)throw Bad();
        int at=BitConverter.ToInt32(f,44)&~1,next=frames>1?BitConverter.ToInt32(f,48)&~1:f.Length;
        if(at<44||next<=at||next>f.Length)throw Bad();
        var b=new Bits(f,at,next-at);Plane alpha=null;
        // Rows are padded to whole 32-bit words counted from the picture's own start.
        if((at&3)!=0){var part=new byte[next-at];Buffer.BlockCopy(f,at,part,0,part.Length);b=new Bits(part,0,part.Length);}
        if((flags&0x100000)!=0){b.Get(16);b.Get(16);alpha=new Plane(b,w,h,false);}
        b.Get(16);b.Get(16);
        Plane y=new Plane(b,w,h,false),v=new Plane(b,w,h,true),u=new Plane(b,w,h,true);   // red comes before blue in this kind
        byte[] cr=Pic.Resample(Cut(v,w/2,h/2),w/2,h/2,1,w,h,0,0,w/2,h/2,1),cb=Pic.Resample(Cut(u,w/2,h/2),w/2,h/2,1,w,h,0,0,w/2,h/2,1);
        var o=new Pic(w,h);
        for(int j=0;j<h;j++)for(int i=0;i<w;i++){
            double l=(y.Out[j*y.Stride+i]-16)*1.164384,r=cr[j*w+i]-128,c=cb[j*w+i]-128;int p=(j*w+i)*4;
            o.P[p]=Pic.Byte(l+1.596027*r+.5);o.P[p+1]=Pic.Byte(l-.391762*c-.812968*r+.5);o.P[p+2]=Pic.Byte(l+2.017232*c+.5);
            o.P[p+3]=alpha==null?(byte)255:alpha.Out[j*alpha.Stride+i];
        }
        return o;
    }
    static byte[] Cut(Plane p,int w,int h){var o=new byte[w*h];for(int y=0;y<h;y++)Buffer.BlockCopy(p.Out,y*p.Stride,o,y*w,w);return o;}
}
