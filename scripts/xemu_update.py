"""Copies a game's title update (E:\\TDATA\\<title>\\$u) out of an xemu drive.  xemu_update.py <xbox_hdd.qcow2 or raw image> <output folder> [title id]
Only reads the drive, and only that folder. Close xemu first."""
import sys,struct,zlib,os
class Disk:
    def __init__(s,p):
        s.f=open(p,'rb'); h=s.f.read(104); s.q=h[:4]==b'QFI\xfb'
        if not s.q: return
        back,=struct.unpack_from('>Q',h,8); s.cb,s.size,crypt,n,l1=struct.unpack_from('>IQIIQ',h,20)
        if back or crypt: raise SystemExit('this drive has a base image or is encrypted: not supported')
        if struct.unpack_from('>I',h,4)[0]>=3 and struct.unpack_from('>Q',h,72)[0]&~3: raise SystemExit('unknown qcow2 features')
        s.f.seek(l1); s.l1=struct.unpack(f'>{n}Q',s.f.read(8*n)); s.l2={}
    def cluster(s,i):
        k=s.cb-3; a=s.l1[i>>k]&0x00fffffffffffe00
        if not a: return None
        if a not in s.l2: s.f.seek(a); s.l2[a]=struct.unpack(f'>{1<<k}Q',s.f.read(8<<k))
        e=s.l2[a][i&((1<<k)-1)]
        if e>>62&1:
            x=62-(s.cb-8); o=e&((1<<x)-1); n=((e>>x)&((1<<(s.cb-8))-1))+1; s.f.seek(o); return zlib.decompressobj(-12).decompress(s.f.read(n*512-(o&511)),1<<s.cb)
        o=e&0x00fffffffffffe00
        if not o or e&1: return None
        s.f.seek(o); return s.f.read(1<<s.cb)
    def read(s,o,n):
        if not s.q: s.f.seek(o); return s.f.read(n)
        r=bytearray(); c=1<<s.cb
        while n:
            i,x=o>>s.cb,o&(c-1); m=min(n,c-x); d=s.cluster(i); r+=d[x:x+m].ljust(m,b'\0') if d else bytes(m); o+=m; n-=m
        return bytes(r)
class Fatx:
    def __init__(s,d,base,size):
        s.d,s.b=d,base; h=d.read(base,16)
        if h[:4]!=b'FATX': raise SystemExit('no Xbox E: partition there')
        s.c=struct.unpack_from('<I',h,8)[0]*512; s.root,=struct.unpack_from('<I',h,12); n=size//s.c; s.w=2 if n<0xfff0 else 4
        fat=(n*s.w+4095)&~4095; s.fat=d.read(base+4096,fat); s.data=base+4096+fat
    def chain(s,c):
        end=0xfff0 if s.w==2 else 0xfffffff0; seen=set()
        while 0<c<end and c not in seen: seen.add(c); yield s.d.read(s.data+(c-1)*s.c,s.c); c=int.from_bytes(s.fat[c*s.w:c*s.w+s.w],'little')
    def dir(s,c):
        for b in s.chain(c):
            for i in range(0,len(b),64):
                n=b[i]
                if n in(0,0xff): return
                if n==0xe5 or n>42: continue
                yield b[i+2:i+2+n].decode('latin1'),b[i+1]&16,*struct.unpack_from('<II',b,i+44)
def main(img,out,tid='43430008'):
    v=Fatx(Disk(img),0xABE80000,0x1312D6000); c=v.root
    for want in('TDATA',tid,'$u'):
        e=next((x for x in v.dir(c) if x[0].lower()==want.lower() and x[1]),None)
        if not e: print(f'{want}: not on this drive (no update downloaded)'); return 1
        c=e[2]
    def go(c,o):
        os.makedirs(o,exist_ok=True)
        for n,d,k,z in v.dir(c):
            if n in('.','..') or any(x in n for x in '/\\:'): continue
            if d: go(k,o+'/'+n); continue
            b=b''.join(v.chain(k))[:z] if z else b''; open(o+'/'+n,'wb').write(b); t=''
            if b[:4]==b'XBEH': q=struct.unpack_from('<I',b,0x118)[0]-struct.unpack_from('<I',b,0x104)[0]; t='title %08X version 0x%X'%(struct.unpack_from('<I',b,q+8)[0],struct.unpack_from('<I',b,q+0xac)[0])
            print(f'{len(b):>9} of {z}  {o}/{n}  {t}')
    go(c,out); return 0
if __name__=='__main__': sys.exit(main(*sys.argv[1:]))
