"""PDB symbol joins, reachable-block scanning and deliberately narrow P2 input selection."""
import bisect,os
from collections import defaultdict, Counter
from formats import *
from iced_x86 import (Decoder,FlowControl as F, Mnemonic as M, OpKind as O, Register as R, InstructionInfoFactory, OpAccess, MemorySizeExt)
from leafint import recognize
PROCS={0x110f,0x1110,0x1146,0x1147}; DATA={0x110c,0x110d,0x1112,0x1113}
def filepart(s):return s.replace('\\','/').rsplit('/',1)[-1]
def ztext(b,start,end):
    n=b.find(b'\0',start,end);check(n>=0,'unterminated CV string');return b[start:n].decode('utf8','replace')
def read_symbols(msf,pe,symi,mods,ipi):
    unmapped=[];pubs=defaultdict(list);procs=defaultdict(list);split=defaultdict(list);thunks=defaultdict(list);data=defaultdict(list);counts=Counter()
    def data_entry(b,q,e,k,mod):
        a=pe.rva(u16(b,q+8),u32(b,q+4))
        if a is not None:data[a].append((mod,k,u32(b,q),ztext(b,q+10,e)))
    # Public records and data are NOT independent functions.
    b=msf.stream(symi)
    for k,q,e in records(b):
        if k==0x110e:
            a=pe.rva(u16(b,q+8),u32(b,q+4));counts['public_records']+=1
            if a is not None:pubs[a].append((u32(b,q),ztext(b,q+10,e)))
            else:
                counts['unmapped_publics']+=1;unmapped.append((u16(b,q+8),u32(b,q+4),u32(b,q),ztext(b,q+10,e)))
        elif k in DATA:data_entry(b,q,e,k,-1)
    del b
    for mi,(name,obj,s,n) in enumerate(mods):
        if s==0xffff or n<4:continue
        b=msf.stream(s,n);check(len(b)==n and u32(b,0)==4,'unrecognised module symbols')
        for k,q,e in records(b,4,n):
            if k in PROCS:
                a=pe.rva(u16(b,q+32),u32(b,q+28));l=u32(b,q+12); ti=u32(b,q+24)
                if k in (0x1146,0x1147):ti=ipi.resolve(ti) or 0
                counts['procedure_records']+=1
                if a is not None:procs[a].append((l,mi,ti,ztext(b,q+35,e)))
                else:counts['unmapped_procedures']+=1
            elif k==0x1132:
                p=pe.rva(u16(b,q+26),u32(b,q+20));a=pe.rva(u16(b,q+24),u32(b,q+16))
                if p is not None and a is not None:split[p].append((a,u32(b,q+8)));counts['separated_code']+=1
            elif k==0x1102:
                a=pe.rva(u16(b,q+16),u32(b,q+12))
                if a is not None:thunks[a].append((u16(b,q+18),mi,b[q+20],ztext(b,q+21,e)));counts['thunk_records']+=1
            elif k in DATA:data_entry(b,q,e,k,mi)
    return pubs,procs,split,thunks,data,counts,unmapped
PRIM={0x3:('void',0),0x10:('char',1),0x20:('u8',1),0x21:('u16',2),0x22:('u32',4),0x23:('u64',8),0x11:('i16',2),0x12:('i32',4),0x13:('i64',8),0x30:('bool',1),0x40:('f32',4),0x41:('f64',8),0x68:('i8',1),0x69:('u8',1),0x70:('char',1),0x72:('i16',2),0x73:('u16',2),0x74:('i32',4),0x75:('u32',4),0x76:('i64',8),0x77:('u64',8)}
def primitive(types,idx):
    if idx in PRIM:return PRIM[idx]
    k,p=types.record(idx)
    if k==0x1507: # LF_ENUM: underlying type
        return PRIM.get(u32(types.b,p+4))
    return None

def rank_leaves(pe,procs,unw,split,thunks,types,mods):
    ranks={'integer':[],'float':[],'stateful':[]}
    game_mod={i for i,(name,_,_,_) in enumerate(mods) if filepart(name).lower().startswith('module.abioticfactor.')}
    for a,items in procs.items():
        subset=[it for it in items if it[1] in game_mod and 2<=it[0]<=32]
        if not subset or len({i[0] for i in items})!=1 or a in split or a in thunks:continue
        s=pe.section(a);l=subset[0][0]
        if not s or 'x' not in s['perms'] or 'w' in s['perms'] or pe.section(a+l-1)!=s:continue
        if a in unw and unw[a][0]!=a+l:continue
        off=pe.off(a,l);raw=pe.b[off:off+l];ii=list(Decoder(64,raw,ip=pe.base+a))
        if not 2<=len(ii)<=10 or sum(i.len for i in ii)!=l or ii[-1].mnemonic!=M.RET or ii[-1].op_count!=0 or any(i.flow_control!=F.NEXT for i in ii[:-1]):continue
        i=ii[0]
        if i.op_count!=2 or i.has_lock_prefix or i.segment_prefix in (R.FS,R.GS):continue
        for _,mi,ti,name in subset:
            if any(w in name.lower() for w in ('crypt','auth','drm','cheat','secure','hash','token','login')):continue
            sig=types.func(ti)
            if not sig or len(sig['args'])>1 or sig['call'] not in (0,11):continue
            ret=primitive(types,sig['ret']);args=[primitive(types,g) for g in sig['args']]
            if not ret or any(not t for t in args):continue
            # Explicit, machine-checked contracts, no guessed C++ source. A const non-static method may ignore this.
            kind=mode=None;domain={};deps=[];score=0
            k0,k1=i.op0_kind,i.op1_kind
            regs={1:R.AL,2:R.AX,4:R.EAX,8:R.RAX}
            arg_regs=({1:R.DL,2:R.DX,4:R.EDX,8:R.RDX} if sig['this'] else {1:R.CL,2:R.CX,4:R.ECX,8:R.RCX})
            if ret[0] not in ('void','f32','f64') and k0==O.REGISTER and i.op0_register==regs.get(ret[1]):
                if i.mnemonic==M.MOV and k1 in (O.IMMEDIATE8,O.IMMEDIATE16,O.IMMEDIATE32,O.IMMEDIATE64,O.IMMEDIATE32TO64):
                    kind,mode='integer','immediate_return';score=20
                elif i.mnemonic==M.XOR and k1==O.REGISTER and i.op1_register==i.op0_register:
                    kind,mode='integer','zero_return';score=30
                elif i.mnemonic==M.MOV and k1==O.REGISTER and len(args)==1 and args[0][1]==ret[1] and i.op1_register==arg_regs[ret[1]]:
                    kind,mode='integer','scalar_identity';score=0
            # One field access through the first explicit ABI object pointer. No global, TLS, index, IO or hidden calls.
            field=(sig['this'] and i.memory_base==R.RCX and i.memory_index==R.NONE and not i.is_ip_rel_memory_operand and 0<=i.memory_displacement<0x10000)
            if field and not args and ret[0] in ('f32','f64') and i.mnemonic==(M.MOVSS if ret[0]=='f32' else M.MOVSD) and k0==O.REGISTER and i.op0_register==R.XMM0 and k1==O.MEMORY and MemorySizeExt.size(i.memory_size)==ret[1]:
                kind,mode='float','scalar_field_read';deps=[dict(base='this',access='read',offset=i.memory_displacement,bytes=ret[1])];score=1
            if field and ret[0]=='void' and len(args)==1 and k0==O.MEMORY and k1==O.REGISTER and i.mnemonic==M.MOV and args[0][0] not in ('void','f32','f64') and i.op1_register==arg_regs.get(args[0][1]) and MemorySizeExt.size(i.memory_size)==args[0][1]:
                kind,mode='stateful','scalar_field_write';deps=[dict(base='this',access='write',offset=i.memory_displacement,bytes=args[0][1])];score=1
            arith=recognize(ii,sig,ret,args)
            if arith:
                mode,deps,_=arith;kind='integer';score=-40 if not deps else -30
            elif len(ii)!=2:continue
            if not kind:continue
            if sig['this']:domain['this']='valid live object of the declared CodeView class, naturally aligned; only listed memory may be touched'
            domain['arguments']=[dict(type=t[0],bytes=t[1],domain='0 or 1' if t[0]=='bool' else 'all ABI-representable bit patterns') for t in args]
            game_name=any(w in name.lower() for w in ('abiotic','uabf','aabf','fabf'))
            c=dict(kind=kind,pattern=mode,module=filepart(mods[mi][0]),name=name,rva=a,end=a+l,signature=dict(codeview_index=ti,return_type=ret[0],return_bytes=ret[1],call_abi='Win64',this_type_index=sig['this'],class_type_index=sig['class_type'],argument_type_indices=sig['args']),input_domain=domain,dependencies=deps,external_calls=0,global_writes=0,tls=False,reachable_blocks=1,decoded_instructions=len(ii),coverage_bytes=l,code_sha256=hashlib.sha256(raw).hexdigest(),confidence='PDB exact range + complete straight-line instruction whitelist; identities may be folded')
            ranks[kind].append(((score>=0,not game_name,score,len(args),bool(sig['this']),a,name,mi),c))
    return {k:(min(v,key=lambda p:p[0])[1] if v else None) for k,v in ranks.items()},{k:len(v) for k,v in ranks.items()}
def code_size(a,procs,unw,thunks,seps):
    if a in procs and any(i[0] for i in procs[a]):return min(i[0] for i in procs[a] if i[0]),'procedure'
    if a in unw:return unw[a][0]-a,'unwind'
    if a in thunks and any(i[0] for i in thunks[a]):return min(i[0] for i in thunks[a] if i[0]),'thunk'
    if a in seps:return seps[a][0],'separated'
    return 0,'unknown'
def scan(pe,a,l,known,iat,call,unknown,stats):
    sec=pe.section(a)
    if not sec or 'x' not in sec['perms'] or not l or a+l>sec['rva']+sec['raw']:
        unknown.writerow([a,a,'range_not_backed_executable','']);return
    f=pe.off(a,l);v=pe.base; dec=Decoder(64,pe.b[f:f+l],ip=v+a);seen=bytearray(l);work=[0]
    def edge(site,target,kind):
        if target in iat:
            cl='blocked';sym=iat[target][1];unknown.writerow([a,site,'direct_execution_of_iat_data',target])
        elif target in known and pe.section(target) is not None and 'x' in pe.section(target)['perms']:cl='original';sym=''
        else:cl='blocked';sym='';unknown.writerow([a,site,'unindexed_direct_target',target])
        call.writerow([a,site,kind,target,cl,sym])
    while work:
        o=work.pop()
        if seen[o]==1:continue
        if seen[o]==2:unknown.writerow([a,a+o,'entry_inside_instruction','']);continue
        dec.position=o;dec.ip=v+a+o
        while o<l:
            if seen[o]==1:break
            if seen[o]==2:unknown.writerow([a,a+o,'overlapping_decode','']);break
            ins=dec.decode()
            if ins.is_invalid or not ins.len or o+ins.len>l:unknown.writerow([a,a+o,'invalid_or_truncated','']);break
            if any(seen[o:o+ins.len]):unknown.writerow([a,a+o,'overlapping_decode','']);break
            seen[o]=1
            if ins.len>1:seen[o+1:o+ins.len]=b'\2'*(ins.len-1)
            site=a+o;o+=ins.len;flow=ins.flow_control;stats['decoded_instructions']+=1;stats['decoded_bytes_with_overlaps']+=ins.len
            if flow==F.NEXT:
                if o==l:unknown.writerow([a,site,'fallthrough_outside_proven_range',a+l])
                continue
            if flow==F.CALL:
                if ins.op0_kind in (O.NEAR_BRANCH16,O.NEAR_BRANCH32,O.NEAR_BRANCH64):edge(site,ins.near_branch_target-v,'call')
                else:unknown.writerow([a,site,'other_call',''])
                if o==l:unknown.writerow([a,site,'call_return_outside_proven_range',a+l])
                continue
            if flow in (F.INDIRECT_CALL,F.INDIRECT_BRANCH):
                t=ins.ip_rel_memory_address-v if ins.is_ip_rel_memory_operand else None
                if t is not None and t in iat:
                    lib,sym=iat[t];call.writerow([a,site,'iat_call' if flow==F.INDIRECT_CALL else 'iat_tail',t,imp_class(lib),sym])
                    if dynamic_api(sym):stats['dynamic_api_calls']+=1
                else:unknown.writerow([a,site,'indirect_call' if flow==F.INDIRECT_CALL else 'indirect_jump',t if t is not None else ''])
                if flow==F.INDIRECT_CALL:
                    if o==l:unknown.writerow([a,site,'call_return_outside_proven_range',a+l])
                    continue
                break
            if flow in (F.UNCONDITIONAL_BRANCH,F.CONDITIONAL_BRANCH):
                t=ins.near_branch_target-v
                if a<=t<a+l:work.append(t-a)
                else:edge(site,t,'outgoing_jump')
                if flow==F.CONDITIONAL_BRANCH:
                    if o==l:unknown.writerow([a,site,'fallthrough_outside_proven_range',a+l])
                    continue
                break
            if flow not in (F.RETURN,):unknown.writerow([a,site,'nonordinary_terminator',flow])
            break
def dynamic_api(s):return s.startswith(('LoadLibrary','GetProcAddress','LdrLoadDll','LdrGetProcedureAddress'))
def imp_class(dll):
    # A classification of a dependency, NOT a claim the required service exists.
    d=dll.lower()
    if d.startswith(('api-ms-win-','ext-ms-win-')) or d in {'kernel32.dll','kernelbase.dll','ntdll.dll','user32.dll','gdi32.dll','ole32.dll','oleaut32.dll','shell32.dll','advapi32.dll','ws2_32.dll','d3d11.dll','dxgi.dll','winmm.dll','bcrypt.dll','secur32.dll','shlwapi.dll','imm32.dll','version.dll','setupapi.dll','iphlpapi.dll','winhttp.dll','dwmapi.dll','comdlg32.dll'}:return 'native_service_required'
    return 'blocked_unverified_provider'

