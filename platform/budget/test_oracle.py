import ctypes as C, random, sys, json, hashlib, pathlib
lib=C.CDLL(str(pathlib.Path(sys.argv[1]).resolve()))
U32,U64=C.c_uint32,C.c_uint64
class Q(C.Structure):
    _fields_=[(x,U32) for x in ('kind','format','width','height','layers','mips','samples','stride','row_align','sub_align','alloc_align')]+[('element_count',U64)]
class M(C.Structure):
    _fields_=[(x,U32) for x in ('width','height','blocks_x','blocks_y')]+[(x,U64) for x in ('offset','row_bytes','row_pitch','layer_pitch','bytes')]
class L(C.Structure):
    _fields_=[('payload',U64),('charged',U64),('mip_count',U32),('mip',M*15)]
class S(C.Structure):
    _fields_=[('ticket',U64),('bytes',U64),('state',U32)]
class Ledger(C.Structure):
    _fields_=[(x,U64) for x in ('magic','budget','used','peak','last_ticket')]+[('slots',S*64)]
for name,types in [('layout',[C.POINTER(Q),C.POINTER(L)]),('init',[C.POINTER(Ledger),U64]),('validate',[C.POINTER(Ledger)]),('reserve',[C.POINTER(Ledger),C.POINTER(Q),C.c_size_t,C.POINTER(U64)]),('transition',[C.POINTER(Ledger),U64,U32]),('lookup',[C.POINTER(Ledger),U64,C.POINTER(S)])]:
    f=getattr(lib,'gx_budget_'+name); f.argtypes=types; f.restype=C.c_int
MAX=(1<<64)-1
r=random.Random(0x475842)
byref=C.byref
def fields(x): return tuple(getattr(x,k) for k,_ in x._fields_)
def poison(t):
    x=t(); C.memset(byref(x),0xa7,C.sizeof(x)); return x
def round_up(x,a): return ((x+a-1)//a)*a
geom={1:(1,4,True),2:(1,4,True),3:(1,8,True),4:(1,2,True),5:(1,4,True),6:(1,4,True),7:(4,8,False),8:(4,16,False),9:(1,1,True)}
def oracle(q):
    k,f,w,h,n,m,s,t,ra,sa,aa,z=fields(q)
    if not all(a in [1<<i for i in range(22)] for a in (ra,sa,aa)) or not ra<=sa<=aa:
        return 1,None
    if k in (2,3):
        if any((f,w,h,n,m,s)) or ra!=1 or sa!=1 or not z or not 1<=t<=4096 or (k==3 and t not in (2,4)):
            return 1,None
        raw=z*t; charge=round_up(raw,aa)
        return (2,None) if charge>MAX else (0,(raw,charge,[]))
    if k not in (1,4) or f not in geom or z or t or not(1<=w<=16384 and 1<=h<=16384 and 1<=n<=2048 and 1<=m<=15):
        return 1,None
    b,bb,target=geom[f]
    if m>max(w,h).bit_length() or (k==1 and s!=1) or (k==4 and (not target or m!=1 or s not in (1,2,4,8))):
        return 1,None
    data=last=0; levels=[]
    for i in range(m):
        mw,mh=max(1,w>>i),max(1,h>>i)
        bx,by=(mw+b-1)//b,(mh+b-1)//b
        raw=bx*bb*s; pitch=round_up(raw,ra); layer=round_up(pitch*by,sa)
        offset=round_up(last,sa); size=layer*n
        levels.append((mw,mh,bx,by,offset,raw,pitch,layer,size))
        data+=raw*by*n; last=offset+size
    charge=round_up(last,aa)
    return (2,None) if charge>MAX else (0,(data,charge,levels))
counts={'layout':0,'valid':0,'invalid':0,'overflow':0,'ledger':0,'rejected':0,'corrupt':0}
def check(q):
    o=poison(L); old=bytes(o)
    rc=lib.gx_budget_layout(byref(q),byref(o))
    er,answer=oracle(q)
    assert rc==er,(fields(q),rc,er)
    counts['layout']+=1
    if rc:
        assert bytes(o)==old; counts['invalid' if rc==1 else 'overflow']+=1
    else:
        d,ch,levels=answer
        assert (o.payload,o.charged,o.mip_count)==(d,ch,len(levels))
        for i,v in enumerate(levels): assert fields(o.mip[i])==v
        for i in range(len(levels),15): assert not any(fields(o.mip[i]))
        counts['valid']+=1
def image():
    w=r.choice([1,2,3,4,5,7,8,15,16,31,32,63,64,127,128,255,256,1023,4095,8191,16384,r.randrange(1,16385)])
    h=r.choice([1,3,5,7,8,31,32,64,255,256,511,1024,16384,r.randrange(1,16385)])
    k=r.choice([1,4]); f=r.randrange(1,10) if k==1 else r.choice([1,2,3,4,5,6,9])
    m=r.randrange(1,max(w,h).bit_length()+1) if k==1 else 1
    s=1 if k==1 else r.choice([1,2,4,8])
    a=sorted(r.randrange(22) for _ in range(3))
    return Q(k,f,w,h,r.choice([1,2,6,16,128,2048,r.randrange(1,2049)]),m,s,0,*[1<<i for i in a],0)
def buffer():
    k=r.choice([2,3]); stride=r.choice([2,4]) if k==3 else r.randrange(1,4097)
    a=1<<r.randrange(22)
    z=r.choice([1,2,MAX,MAX//stride,MAX//stride+1 if stride>1 else MAX,r.randrange(1,1<<64),r.randrange(1,1<<24)])
    return Q(k,0,0,0,0,0,0,stride,1,1,a,z)
# Cross every alignment/overflow edge with stride and nearby count.
for t in [1,2,3,4,7,8,16,128,4096]:
    for a in [1,2,4,256,4096,1<<21]:
        for z in [0,1,2,MAX//t-1,MAX//t, min(MAX,MAX//t+1),MAX]:
            check(Q(2,0,0,0,0,0,0,t,1,1,a,z))
for w in [1,2,3,4,5,7,8,9,15,16,17,16383,16384,16385,0]:
    for h in [1,3,4,5,16384]:
        for f in range(1,10):
            for m in [1,max(w,h).bit_length(),min(16,max(w,h).bit_length()+1)]:
                check(Q(1,f,w,h,7,m,1,0,64,256,4096,0))
for i in range(140000):
    q=image() if i%2==0 else buffer()
    if i%3==0:
        k,_=r.choice(q._fields_)
        v=r.choice([0,1,3,7,9,15,16,31,127,256,16384,16385,1<<21,(1<<32)-1])
        setattr(q,k,v)
    check(q)

# Independently model ledger slot order and logical stages. Include both budget and
# resource count pressure, all-or-none refusals and stale ticket after slot reuse.
for run in range(20):
    cap=[1,64,4096,1<<18,MAX][run%5]
    l=poison(Ledger)
    assert lib.gx_budget_init(byref(l),cap)==0
    used=peak=last=0; slots=[None]*64; retired=[]
    for step in range(5000):
        before=bytes(l); choice=r.randrange(4)
        if choice==0:
            cnt=r.choice([0,1,1,2,3,16,17])
            qq=(Q*max(1,cnt))()
            for i in range(cnt):
                qq[i]=Q(2,0,0,0,0,0,0,1,1,1,r.choice([1,4,16,256]),r.randrange(0,100) if run%5!=4 else r.choice([1,MAX,MAX//2]))
            tickets=(U64*max(1,cnt))(*([0xbad]*max(1,cnt)))
            free=[i for i,v in enumerate(slots) if v is None]
            expect=0; new=[]; total=used
            if not 1<=cnt<=16: expect=1
            elif len(free)<cnt or cnt>MAX-last: expect=4
            else:
                for q in qq:
                    er,out=oracle(q)
                    if er: expect=er; break
                    charge=out[1]
                    if charge>cap-total: expect=3; break
                    total+=charge; new.append(charge)
            actual=lib.gx_budget_reserve(byref(l),qq,cnt,tickets)
            assert actual==expect
            if not actual:
                assert list(tickets)==list(range(last+1,last+cnt+1))
                for i,char in zip(free,new):
                    last+=1; slots[i]=(last,char,1)
                used=total; peak=max(used,peak)
            else: assert list(tickets)==[0xbad]*max(1,cnt)
        elif choice in (1,2):
            active=[v[0] for v in slots if v]
            ticket=r.choice(active+[last+1,0]+retired[-40:]) if active or retired else r.choice([0,1])
            action=r.randrange(0,6)
            found=next((i for i,v in enumerate(slots) if v and v[0]==ticket),None)
            if not ticket or not 1<=action<=4: expect=1
            elif found is None: expect=6
            else:
                _,charge,state=slots[found]
                target={(1,1):2,(1,2):0,(2,3):3,(3,4):0}.get((state,action))
                expect=5 if target is None else 0
            actual=lib.gx_budget_transition(byref(l),ticket,action)
            assert actual==expect
            if not actual:
                if target: slots[found]=(ticket,charge,target)
                else: slots[found]=None; used-=charge; retired.append(ticket)
        else:
            active=[v[0] for v in slots if v]; ticket=r.choice(active+[0,last+1]+retired[-40:])
            found=next((v for v in slots if v and v[0]==ticket),None)
            expect=1 if ticket==0 else 0 if found else 6
            out=poison(S); old=bytes(out)
            actual=lib.gx_budget_lookup(byref(l),ticket,byref(out))
            assert actual==expect
            if actual: assert bytes(out)==old
            else: assert fields(out)==found
            assert bytes(l)==before
        if actual:
            assert bytes(l)==before; counts['rejected']+=1
        assert lib.gx_budget_validate(byref(l))==0
        assert (l.used,l.peak,l.last_ticket)==(used,peak,last)
        assert [fields(s) if s.state else None for s in l.slots]==slots
        counts['ledger']+=1
# Exact capacity and generation overflow controls (deliberate synthetic state injection).
l=Ledger(); assert lib.gx_budget_init(byref(l),MAX)==0
one=Q(2,0,0,0,0,0,0,1,1,1,1,1); qarr=(Q*16)(*[one]*16); t=(U64*16)()
for i in range(4): assert lib.gx_budget_reserve(byref(l),qarr,16,t)==0
assert l.used==64
snapshot=bytes(l); assert lib.gx_budget_reserve(byref(l),qarr,1,t)==4 and bytes(l)==snapshot
assert lib.gx_budget_transition(byref(l),1,2)==0
assert lib.gx_budget_reserve(byref(l),qarr,1,t)==0 and t[0]==65 and l.slots[0].ticket==65
assert lib.gx_budget_transition(byref(l),1,1)==6
l.last_ticket=MAX-1
assert lib.gx_budget_transition(byref(l),65,2)==0
snap=bytes(l); assert lib.gx_budget_reserve(byref(l),qarr,2,t)==4 and bytes(l)==snap
assert lib.gx_budget_reserve(byref(l),qarr,1,t)==0 and t[0]==MAX
assert lib.gx_budget_transition(byref(l),MAX,2)==0
snap=bytes(l); assert lib.gx_budget_reserve(byref(l),qarr,1,t)==4 and bytes(l)==snap
# Corrupted field rejection; no ownership/authentication claim.
for attr,v in [('magic',0),('budget',0),('used',MAX),('peak',1),('last_ticket',1)]:
    z=Ledger.from_buffer_copy(l); setattr(z,attr,v)
    assert lib.gx_budget_validate(byref(z))==5; counts['corrupt']+=1
for f,v in [('ticket',0),('bytes',0),('state',4),('ticket',3)]:
    z=Ledger.from_buffer_copy(l); setattr(z.slots[1],f,v)
    assert lib.gx_budget_validate(byref(z))==5; counts['corrupt']+=1
for f in ['ticket','bytes']:
    z=Ledger.from_buffer_copy(l); setattr(z.slots[0],f,1)
    assert lib.gx_budget_validate(byref(z))==5; counts['corrupt']+=1
assert lib.gx_budget_validate(None)==1
assert lib.gx_budget_init(None,1)==1
old=bytes(l); assert lib.gx_budget_init(byref(l),0)==1 and bytes(l)==old
print(json.dumps(counts,sort_keys=True))

