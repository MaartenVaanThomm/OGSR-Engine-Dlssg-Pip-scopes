"""Read-only SquashFS 4 reader (gzip or LZ4 blocks), enough to take one file out of gamedata.sq_*.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D
"""
import struct,sys,zlib
def lz4(src,cap):
    o=bytearray(); i=0
    while i<len(src):
        t=src[i]; i+=1
        n=t>>4
        if n==15:
            while True:
                b=src[i]; i+=1; n+=b
                if b!=255: break
        o+=src[i:i+n]; i+=n
        if i>=len(src): break
        off=src[i]|src[i+1]<<8; i+=2
        m=t&15
        if m==15:
            while True:
                b=src[i]; i+=1; m+=b
                if b!=255: break
        m+=4
        s=len(o)-off
        if off>=m: o+=o[s:s+m]
        else:
            for k in range(m): o.append(o[s+k])
    return bytes(o)
class Sq:
    def __init__(s,p):
        s.f=open(p,'rb'); h=s.f.read(96)
        (magic,ic,mt,s.bs,fc,s.comp,bl,fl,ids,vM,vm,s.root,bu,idt,xa,s.it,s.dt,s.ft,lt)=struct.unpack('<IIIIIHHHHHHQQQQQQQQ',h)
        assert magic==0x73717368 and s.comp in(1,5); s.fc=fc; s.cache={}
    def dec(s,d,cap): return zlib.decompress(d) if s.comp==1 else lz4(d,cap)
    def meta(s,pos):
        if pos not in s.cache:
            s.f.seek(pos); h,=struct.unpack('<H',s.f.read(2)); d=s.f.read(h&0x7fff)
            s.cache[pos]=(d if h&0x8000 else s.dec(d,8192), pos+2+(h&0x7fff))
        return s.cache[pos]
    def read(s,pos,off,n):
        out=b''
        while len(out)<n:
            d,nx=s.meta(pos); c=d[off:off+n-len(out)]; out+=c; off+=len(c)
            if off>=len(d): pos,off=nx,0
        return out,(pos,off)
    def inode(s,ref):
        pos,off=s.it+(ref>>16),ref&0xffff
        def r(fmt):
            nonlocal pos,off
            d,(pos,off)=s.read(pos,off,struct.calcsize(fmt)); return struct.unpack(fmt,d)
        typ,_,_,_,_,_=r('<HHHHII')
        if typ==1: blk,_,size,o,_=r('<IIHHI'); return ('d',blk,o,size)
        if typ==8: _,size,blk,_,_,o,_=r('<IIIIHHI'); return ('d',blk,o,size)
        if typ==2:
            start,frag,fo,size=r('<IIII')
        elif typ==9:
            start,size,_,_,frag,fo,_=r('<QQQIIII')
        else: return (typ,)
        n=size//s.bs if frag!=0xffffffff else (size+s.bs-1)//s.bs
        return ('f',start,frag,fo,size,list(r('<%dI'%n)))
    def ls(s,node):
        _,blk,off,size=node; pos=s.dt+blk; left=size-3
        while left>0:
            d,(pos,off)=s.read(pos,off,12); count,start,num=struct.unpack('<III',d); left-=12
            for _ in range(count+1):
                d,(pos,off)=s.read(pos,off,8); eo,_,t,ns=struct.unpack('<HhHH',d)
                nm,(pos,off)=s.read(pos,off,ns+1); left-=8+ns+1
                yield nm.decode('cp1251'),(start<<16)|eo
    def walk(s,ref=None,prefix=''):
        for nm,r in s.ls(s.inode(s.root if ref is None else ref)):
            n=s.inode(r)
            if n[0]=='d': yield from s.walk(r,prefix+nm+'/')
            else: yield prefix+nm,n
    def cat(s,n):
        _,start,frag,fo,size,blocks=n; out=b''; p=start
        for b in blocks:
            ln=b&0xffffff
            s.f.seek(p); d=s.f.read(ln); p+=ln
            out+=bytes(s.bs) if ln==0 else (d if b&0x1000000 else s.dec(d,s.bs))
        if frag!=0xffffffff:
            s.f.seek(s.ft+8*(frag//512)); mp,=struct.unpack('<Q',s.f.read(8))
            e,_=s.read(mp,16*(frag%512),16); st,ln,_=struct.unpack('<QII',e)
            s.f.seek(st); d=s.f.read(ln&0xffffff)
            if not ln&0x1000000: d=s.dec(d,s.bs)
            out+=d[fo:fo+size-len(out)]
        return out[:size]
