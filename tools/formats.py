"""Read-only, bounded PE32+/MSF7/CodeView readers. No image loading."""
from __future__ import annotations
import struct, mmap, uuid, hashlib
from array import array
from bisect import bisect_right
from pathlib import Path
from collections import Counter

class FormatError(ValueError): pass
def check(b, msg):
    if not b: raise FormatError(msg)
def u16(b,o): return struct.unpack_from('<H',b,o)[0]
def u32(b,o): return struct.unpack_from('<I',b,o)[0]
def i32(b,o): return struct.unpack_from('<i',b,o)[0]
def u64(b,o): return struct.unpack_from('<Q',b,o)[0]
def string(b,o,lim=65536):
    z=b.find(b'\0',o,min(len(b),o+lim));check(z>=o,'unterminated name')
    return b[o:z].decode('utf-8','replace')
def sha_file(file): 
    with open(file,'rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def guid(b): return str(uuid.UUID(bytes_le=bytes(b)))
class PE:
    def __init__(self,path):
        with open(path,'rb') as f:self.b=b=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
        check(b[:2]==b'MZ','not MZ'); nt=u32(b,60);check(b[nt:nt+4]==b'PE\0\0','not PE')
        h=nt+4;self.machine=u16(b,h);check(self.machine==0x8664,'not AMD64')
        n=u16(b,h+2);o=h+20;check(u16(b,o)==0x20b,'not PE32+')
        self.base=u64(b,o+24); self.size=u32(b,o+56)
        check(u32(b,o+108)>=14 and u16(b,h+16)>=224,'short directories')
        self.dd=[struct.unpack_from('<II',b,o+112+8*i) for i in range(14)]
        so=o+u16(b,h+16); self.sections=[]
        for i in range(n):
            x=so+40*i
            vs,va,rs,rp=struct.unpack_from('<IIII',b,x+8);ch=u32(b,x+36)
            check(rp+rs<=len(b),'bad section')
            self.sections.append(dict(index=i+1,name=b[x:x+8].rstrip(b'\0').decode('ascii','replace'),rva=va,virtual=vs,raw=rs,file=rp,flags=ch,perms=''.join(c for c,bit in [('r',0x40000000),('w',0x80000000),('x',0x20000000)] if ch&bit)))
        self.secby=sorted(self.sections,key=lambda s:s['rva']);self.starts=[s['rva'] for s in self.secby]
    def section(self,r):
        i=bisect_right(self.starts,r)-1
        if i>=0:
            s=self.secby[i]
            if r<s['rva']+max(s['raw'],s['virtual']):return s
    def off(self,r,n=1):
        s=self.section(r);check(s is not None and r>=s['rva'] and r+n<=s['rva']+s['raw'],'unbacked RVA')
        return s['file']+r-s['rva']
    def rva(self,seg,off):
        if not (0<seg<=len(self.sections)): return None
        s=self.sections[seg-1]
        if off>max(s['raw'],s['virtual']):return None
        return s['rva']+off
    def rsds(self):
        r,n=self.dd[6];check(n%28==0,'bad debug directory')
        for d in range(0,n,28):
            o=self.off(r+d,28)
            if u32(self.b,o+12)==2:
                p=u32(self.b,o+24);l=u32(self.b,o+16)
                if l>=24 and p+l<=len(self.b) and self.b[p:p+4]==b'RSDS':
                    return guid(self.b[p+4:p+20]),u32(self.b,p+20)
        raise FormatError('missing RSDS')
    def unwind(self):
        r,n=self.dd[3];check(n%12==0,'invalid exception directory')
        o=self.off(r,n);b=self.b
        rows={}; handlers=set(); duplicates=0
        for p in range(o,o+n,12):
            a,z,x=struct.unpack_from('<III',b,p)
            check(a<z and self.section(a) and self.section(z-1),'invalid range')
            if a in rows: duplicates+=1
            q=self.off(x,4);flags=b[q]>>3
            handler=None; chain=None
            where=x+4+((b[q+2]+1)&~1)*2
            if flags&4:chain=struct.unpack_from('<III',b,self.off(where,12))[:2]
            elif flags&3:
                handler=u32(b,self.off(where,4));handlers.add(handler)
            rows[a]=(z,x,handler,chain)
        return rows,handlers,n//12,duplicates
    def imports(self):
        ans=[];stats={}
        for typ,idx,stride in [('normal',1,20),('delay',13,32)]:
            r,n=self.dd[idx]; desc=0;slots=0
            if not r:stats[typ]=(0,0);continue
            for delta in range(0,n,stride):
                o=self.off(r+delta,stride);d=struct.unpack_from('<'+'I'*(stride//4),self.b,o)
                if not any(d):break
                if idx==1:lookup=d[0] or d[4];name=d[3];iat=d[4]
                else:
                    check(d[0]&1,'VA delay imports unsupported');name,iat,lookup=d[1],d[3],d[4]
                dll=string(self.b,self.off(name));desc+=1
                for j in range(65536):
                    v=u64(self.b,self.off(lookup+j*8,8))
                    if not v:break
                    sym=('#'+str(v&0xffff)) if v>>63 else string(self.b,self.off(v,3)+2)
                    ans.append((typ,dll,sym,iat+j*8)); slots+=1
                else:raise FormatError('unterminated import table')
            else:raise FormatError('missing descriptor terminator')
            stats[typ]=(desc,slots)
        return ans,stats
    def relocs(self):
        r,n=self.dd[5];delta=0;rs=[]
        while delta<n:
            o=self.off(r+delta,8);page,size=struct.unpack_from('<II',self.b,o)
            check(8<=size<=n-delta and size%2==0,'bad relocation block')
            for k in range(8,size,2):
                v=u16(self.b,o+k)
                if v>>12:rs.append((page+(v&4095),v>>12))
            delta+=size
        return sorted(rs)

class MSF:
    def __init__(self,path):
        with open(path,'rb') as f:self.m=m=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
        check(m[:32]==b'Microsoft C/C++ MSF 7.00\r\n\x1aDS\x00\x00\x00','not MSF7')
        pg,_,count,n,_,mp=struct.unpack_from('<6I',m,32);self.pg=pg
        check(pg in (512,1024,2048,4096,8192,16384,32768,65536) and len(m)==count*pg,'bad MSF superblock')
        def pages(n):return (n+pg-1)//pg
        a=struct.unpack_from('<%dI'%pages(n),m,mp*pg);d=self.readpages(a,n)
        ns=u32(d,0);check(ns<1_000_000,'too many streams');sizes=struct.unpack_from('<%dI'%ns,d,4)
        self.streams=[];p=4+ns*4
        for l in sizes:
            l=0 if l==0xffffffff else l
            num=pages(l);arr=struct.unpack_from('<%dI'%num,d,p);p+=num*4
            check(not arr or max(arr)<count,'bad stream page')
            self.streams.append((l,arr))
        check(p==len(d),'wrong MSF directory size')
    def readpages(self,a,n):
        pg=self.pg; m=self.m; blocks=[]; i=0
        while i<len(a):
            first=a[i];j=i+1
            while j<len(a) and a[j]==a[j-1]+1:j+=1
            blocks.append(m[first*pg:(first+j-i)*pg]); i=j
        return b''.join(blocks)[:n]
    def stream(self,i,limit=None):
        check(0<=i<len(self.streams),'bad stream index')
        n,a=self.streams[i]
        if limit is not None:n=min(n,limit);a=a[:(n+self.pg-1)//self.pg]
        return self.readpages(a,n)
    def identity(self):
        b=self.stream(1,28)
        return guid(b[12:28]),u32(b,8)
    def dbi(self):
        b=self.stream(3);check(i32(b,0)==-1 and u16(b,58)==0x8664,'unknown DBI')
        size=u32(b,24);end=64+size;pos=64;mods=[]
        while pos<end:
            stream=u16(b,pos+34);symbols=u32(b,pos+36)
            name=string(b,pos+64); zero=b.index(0,pos+64);obj=string(b,zero+1);zero2=b.index(0,zero+1)
            mods.append((name,obj,stream,symbols));pos=(zero2+4)&~3
        check(pos==end,'bad DBI module boundaries')
        off=64+sum(u32(b,k) for k in [24,28,32,36,40,52]);hdr=u32(b,48)
        opts=list(struct.unpack_from('<%dH'%(hdr//2),b,off))
        check(all(k>=len(opts) or opts[k]==65535 for k in (3,4)),'OMAP remap present and unsupported')
        return u16(b,20),mods,opts
def records(b,start=0,end=None):
    if end is None:end=len(b)
    while start<end:
        n=u16(b,start)
        check(n>=2 and start+2+n<=end,'invalid CodeView record')
        yield u16(b,start+2),start+4,start+2+n
        start+=n+2

class Types:
    def __init__(self,m,idx):
        self.b=b=m.stream(idx);self.first=u32(b,8);self.last=u32(b,12)
        start=u32(b,4);end=start+u32(b,16);self.pos=array('I');p=start
        while p<end:self.pos.append(p);p+=2+u16(b,p)
        check(p==end and len(self.pos)==self.last-self.first,'bad type index')
    def record(self,i):
        if not self.first<=i<self.last:return None,None
        p=self.pos[i-self.first];return u16(self.b,p+2),p+4
    def func(self,i):
        k,p=self.record(i);b=self.b
        if k not in (0x1008,0x1009): return None
        q=p+(12 if k==0x1009 else 4);n=u16(b,q+2);a=u32(b,q+4)
        ka,pa=self.record(a)
        if ka!=0x1201 or u32(b,pa)!=n or n>512:return None
        args=struct.unpack_from('<%dI'%n,b,pa+4)
        return dict(ret=u32(b,p),args=list(args),call=b[q],this=u32(b,p+8) if k==0x1009 else 0,member=k==0x1009,class_type=u32(b,p+4) if k==0x1009 else 0)
    def resolve(self,i):
        k,p=self.record(i)
        if k in (0x1601,0x1602):return u32(self.b,p+4)
        return None

