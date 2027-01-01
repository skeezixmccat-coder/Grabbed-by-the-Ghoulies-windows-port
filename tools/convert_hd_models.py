"""Writes the two upscaling models as ONNX files (half-precision weights, full-precision arithmetic) (run with a Python that has torch). No other package needed."""
import torch,sys,struct
SRC,DST=sys.argv[1].rstrip('/\\')+'/',sys.argv[2].rstrip('/\\')+'/'   # folder with the two .pth files, output folder
def vi(n):
    n&=(1<<64)-1; o=b''
    while True:
        b=n&127; n>>=7
        if n: o+=bytes([b|128])
        else: return o+bytes([b])
def I(f,n): return vi(f<<3)+vi(n)
def B(f,b): b=b.encode() if isinstance(b,str) else b; return vi(f<<3|2)+vi(len(b))+b
def attr_i(n,v): return B(5,B(1,n)+I(3,v)+I(20,2))
def attr_f(n,v): return B(5,B(1,n)+vi(2<<3|5)+struct.pack('<f',v)+I(20,1))
def attr_is(n,v): return B(5,B(1,n)+b''.join(I(8,x) for x in v)+I(20,7))
def attr_s(n,v): return B(5,B(1,n)+B(4,v)+I(20,3))
class G:
    def __init__(s): s.nodes=[]; s.init=[]; s.n=0
    def op(s,t,ins,*attrs,out=None): s.n+=1; out=out or 't%d'%s.n; s.nodes.append(B(1,b''.join(B(1,i) for i in ins)+B(2,out)+B(3,out+t)+B(4,t)+b''.join(attrs))); return out
    def tensor(s,name,dims,typ,raw): s.init.append(B(5,b''.join(I(1,d) for d in dims)+I(2,typ)+B(8,name)+B(9,raw)))
def convert(src,dst,scale):
    sd=torch.load(SRC+src,map_location='cpu',weights_only=True); sd=sd.get('params_ema',sd.get('params',sd)) if 'params' in sd or 'params_ema' in sd else sd
    ks=[k for k in sd if k.endswith('weight')]; print(src,ks[:2],ks[-6:],sd[ks[0]].dtype); g=G(); H=lambda t:t.half().numpy().tobytes()
    def conv(x,k,out=None):
        w,b=sd[k+'.weight'],sd[k+'.bias']; g.tensor(k+'.w',w.shape,10,H(w)); g.tensor(k+'.b',b.shape,10,H(b)); return g.op('Conv',[x,g.op('Cast',[k+'.w'],attr_i('to',1)),g.op('Cast',[k+'.b'],attr_i('to',1))],attr_is('kernel_shape',[3,3]),attr_is('pads',[1,1,1,1]),attr_is('strides',[1,1]),out=out)
    act=lambda x:g.op('LeakyRelu',[x],attr_f('alpha',.2))
    g.tensor('k02',[1],1,struct.pack('<f',.2))
    old='conv_first.weight' in sd; assert not old
    f=conv('input','model.0'); x=f
    for r in range(23):
        r0=x
        for d in (1,2,3):
            p='model.1.sub.%d.RDB%d.'%(r,d); fs=[x]
            for c in range(1,5): fs.append(act(conv(fs[0] if c==1 else g.op('Concat',fs,attr_i('axis',1)),p+'conv%d.0'%c)))
            y=conv(g.op('Concat',fs,attr_i('axis',1)),p+'conv5.0'); x=g.op('Add',[g.op('Mul',[y,'k02']),x])
        x=g.op('Add',[g.op('Mul',[x,'k02']),r0])
    x=g.op('Add',[f,conv(x,'model.1.sub.23')]); ups={1:0,4:2}[scale]; at=2
    if ups: g.tensor('up',[4],1,struct.pack('<4f',1,1,2,2))
    for _ in range(ups): x=act(conv(g.op('Upsample',[x,'up'],attr_s('mode','nearest')),'model.%d'%(at+1))); at+=3
    x=act(conv(x,'model.%d'%at)); conv(x,'model.%d'%(at+2),out='output')
    def io(f,n,names): return B(f,B(1,n)+B(2,B(1,I(1,1)+B(2,b''.join(B(1,I(1,d) if isinstance(d,int) else B(2,d)) for d in names)))))
    graph=b''.join(g.nodes)+B(2,'rrdb')+b''.join(g.init)+io(11,'input',['n',3,'h','w'])+io(12,'output',['n',3,'H','W'])
    open(dst,'wb').write(I(1,4)+B(2,'ghoulies-native')+B(7,graph)+B(8,B(1,'')+I(2,9)))
    used=g.n; print(dst,len(graph),used,'unused',len(sd)-sum(1 for _ in g.init)+1)
convert('1x_DXTDecompressor_Source_V3-300000_G.pth',DST+'cleanup.onnx',1)
convert('4x-AnimeSharp.pth',DST+'upscale.onnx',4)
