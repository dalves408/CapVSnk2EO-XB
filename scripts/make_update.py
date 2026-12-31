"""The game's update for Xbox Live (certificate version 0x102) as a small difference from the USA disc's default.xbe, for src/cvs2_update.h.
Called by patch_gen.py:  data(disc bytes, updated bytes) -> the text of cvs2_update.inc.  Derived from the game, so it lives in src/gen (not published).
Records: signed move of the reading place in the old file, length; then, until that length is made: bytes to copy, bytes that differ, those bytes. All numbers 7 bits a byte."""
import collections,hashlib
def var(n):
    o=bytearray()
    while n>127: o.append(n&127|128); n>>=7
    o.append(n); return bytes(o)
def diff(a,b):
    G=collections.defaultdict(list)
    for i in range(0,len(a)-11): 
        g=a[i:i+12]
        if g.count(g[0])<12: G[g].append(i)
    k=0; p=0; recs=[]; st=0                      # k: old place - new place
    W=48
    while p<len(b):
        n=min(W,len(b)-p); o=p+k; good=sum(1 for x,y in zip(a[max(o,0):o+n],b[p:p+n]) if x==y) if o>=0 else 0
        if good<n*0.55:
            best=(good,k)
            for q in range(p,min(p+W,len(b)-11)):
                for i in G.get(b[q:q+12],())[:8]:
                    c=i-q; o=p+c
                    if o<0: continue
                    s=sum(1 for x,y in zip(a[o:o+n],b[p:p+n]) if x==y)
                    if s>best[0]+4: best=(s,c)
            if best[1]!=k:
                if p>st: recs.append((k,st,p))
                k=best[1]; st=p
        p+=n if good>=n*0.55 else 8
        p=min(p,len(b))
    recs.append((k,st,len(b))); out=bytearray(); old=0
    for k,s,e in recs:
        m=s+k-old; out+=var(m*2 if m>=0 else -m*2-1)+var(e-s); p=s
        while p<e:
            q=p
            while q<e and q+k<len(a) and a[q+k]==b[q]: q+=1
            r=q
            while r<e and not (r+k+2<len(a) and a[r+k:r+k+3]==b[r:r+3] and r+3<=e): r+=1
            out+=var(q-p)+var(r-q)+b[q:r]; p=r
        old=e+k
    return bytes(out)
def undo(a,d,n):
    i=0; o=bytearray(); at=0
    def v():
        nonlocal i; r=s=0
        while 1:
            c=d[i]; i+=1; r|=(c&127)<<s; s+=7
            if c<128: return r
    while len(o)<n:
        m=v(); at+=-(m+1)//2 if m&1 else m//2; e=len(o)+v()
        while len(o)<e:
            c=v(); l=v(); o+=a[at:at+c]+d[i:i+l]; i+=l; at+=c+l
    return bytes(o)
def data(a,b):
    d=diff(a,b); assert undo(a,d,len(b))==b
    f=lambda n,x: "static const unsigned char %s[%d] = {\n%s};\n"%(n,len(x),"".join(",".join(map(str,x[i:i+40]))+",\n" for i in range(0,len(x),40)))
    return "/* written by scripts/make_update.py */\n#define CVS2_UPDATE_SIZE %du\n"%len(b)+f("UPDATE_FROM",hashlib.sha256(a).digest())+f("UPDATE_TO",hashlib.sha256(b).digest())+f("UPDATE_DATA",d)
if __name__=="__main__":
    import sys,time; t=time.time(); a,b=(open(p,"rb").read() for p in sys.argv[1:3]); d=diff(a,b); print(len(d),"bytes, back again:",undo(a,d,len(b))==b,"%.0f s"%(time.time()-t))
