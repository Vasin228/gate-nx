"""Narrow offline integer-leaf compiler. Builds a symbolic bit-provenance graph, not an instruction executor."""
from __future__ import annotations
import struct
from iced_x86 import Decoder, Mnemonic as M, OpKind as O, Register as R, FlowControl as F, MemorySizeExt
from capstone import Cs,CS_ARCH_ARM64,CS_MODE_LITTLE_ENDIAN
from capstone.arm64_const import ARM64_OP_REG,ARM64_OP_IMM,ARM64_OP_MEM
from leafint import ACC,IMM

class Unsupported(ValueError): pass
def insist(p,s):
    if not p:raise Unsupported(s)
# Symbols are bits, not concrete runtime values. Constants carry no input ID.
ZERO=(None,False); ONE=(None,True)
def flip(v):return (v[0],not v[1]) if v is not None else None
def expr(guest,base):
    ii=list(Decoder(64,guest,ip=base))
    insist(2<=len(ii)<=12 and sum(i.len for i in ii)==len(guest) and not any(i.is_invalid for i in ii),'incomplete/large decoder range')
    insist(ii[-1].mnemonic==M.RET and ii[-1].op_count==0,'no plain return')
    acc=[None]*64;field=None;reads=0;sites=[];writes_flags=0
    for i in ii[:-1]:
        insist(i.flow_control==F.NEXT and not i.has_lock_prefix and i.segment_prefix not in (R.FS,R.GS),'control/prefix/TLS outside subset')
        insist(i.op0_kind==O.REGISTER and i.op0_register in ACC,'unhandled destination')
        w=ACC[i.op0_register]*8; a=acc[:w];mn=i.mnemonic
        if mn in (M.MOV,M.MOVZX,M.MOVSX,M.MOVSXD):
            insist(i.op_count==2,'move operands')
            if i.op1_kind==O.MEMORY:
                insist(field is None and i.memory_base==R.RCX and i.memory_index==R.NONE and not i.is_ip_rel_memory_operand,'only one read from Win64 this')
                size=MemorySizeExt.size(i.memory_size);off=i.memory_displacement
                insist(size==4 and 0<=off<=65535,'only 32-bit object fields in this milestone')
                field=(off,size);reads+=1;src=[(b,False) for b in range(8*size)]
                sites.append((i.ip-base,i.len,'field_read'))
            elif i.op1_kind==O.REGISTER and i.op1_register in ACC:
                src=acc[:ACC[i.op1_register]*8];sites.append((i.ip-base,i.len,'bit_transform'))
            else:raise Unsupported('unhandled input operand')
            insist(len(src)<=w and (len(src)==w or mn!=M.MOV),'move width')
            fill=src[-1] if mn in (M.MOVSX,M.MOVSXD) else ZERO;a=src+[fill]*(w-len(src))
        elif mn==M.NOT:
            insist(i.op_count==1,'not operands');a=[flip(v) for v in a];sites.append((i.ip-base,i.len,'bit_transform'))
        elif mn in (M.AND,M.OR,M.XOR,M.SHL,M.SHR,M.SAR):
            insist(i.op_count==2 and i.op1_kind in IMM,'requires immediate bitwise operation')
            n=i.immediate(1);writes_flags+=1
            if mn in (M.SHL,M.SHR,M.SAR):
                n=n&(63 if w==64 else 31)
                if mn==M.SHL:a=([ZERO]*n+a)[:w]
                else:a=(a+[a[-1] if mn==M.SAR else ZERO]*n)[n:n+w]
            elif mn==M.AND:a=[v if n&(1<<k) else ZERO for k,v in enumerate(a)]
            elif mn==M.OR:a=[ONE if n&(1<<k) else v for k,v in enumerate(a)]
            else:a=[flip(v) if n&(1<<k) else v for k,v in enumerate(a)]
            sites.append((i.ip-base,i.len,'bit_transform'))
        else:raise Unsupported('unhandled opcode family')
        acc[:w]=a
        if w==32:acc[32:]=[ZERO]*32
    insist(reads==1 and acc[0] is not None and acc[0][0] is not None and all(x==ZERO for x in acc[1:8]),'not a canonical ABI bool bit projection')
    sites.append((ii[-1].ip-base,ii[-1].len,'return'))
    return {'offset':field[0],'size':field[1],'bit':acc[0][0],'invert':bool(acc[0][1]),'sites':sites,'x86_flag_writers':writes_flags}
def arm(expr):
    off=expr['offset'];bit=expr['bit'];words=[]
    insist(0<=bit<32 and expr['size']==4,'bit/field mismatch')
    if off%4==0 and 0<=off//4<4096:
        words += [0xB9400000 | ((off//4)<<10) | 9] # LDR W9,[X0,#scaled]
    else:
        insist(0<=off<=65535,'unrepresentable member displacement')
        words += [0xD2800000 | (off<<5)|10, 0x8B000000 | (10<<16)|10, 0xB9400000|(10<<5)|9]
    load_end=len(words)*4
    words += [0x53000000|(bit<<16)|(bit<<10)|(9<<5)] # UBFX W0,W9,#bit,#1
    if expr['invert']:words.append(0x52000000) # EOR W0,W0,#1
    transform_end=len(words)*4;words.append(0xD65F03C0)
    return struct.pack('<%dI'%len(words),*words),{'field_read':[0,load_end],'bit_transform':[load_end,transform_end],'return':[transform_end,len(words)*4]}
def decode_arm(body):
    """Independently recover the observable expression from Capstone-decoded target instructions."""
    cs=Cs(CS_ARCH_ARM64,CS_MODE_LITTLE_ENDIAN);cs.detail=True;ii=list(cs.disasm(body,0))
    insist(ii and len(ii)*4==len(body) and all(i.size==4 for i in ii),'bad ARM64 text size')
    def form(i):
        ops=[]
        for op in i.operands:
            if op.type==ARM64_OP_REG:ops.append(i.reg_name(op.reg))
            elif op.type==ARM64_OP_IMM:ops.append(op.imm)
            elif op.type==ARM64_OP_MEM:
                insist(not op.mem.index,'unexpected indexed memory');ops.append((i.reg_name(op.mem.base),op.mem.disp))
            else:raise Unsupported('unexpected target operand')
        return (i.mnemonic,ops)
    rows=[form(i) for i in ii];n=0;extra=0;ptr='x0'
    if rows[n][0] in ('mov','movz'):
        m,ops=rows[n];insist(len(ops)==2 and ops[0]=='x10' and isinstance(ops[1],int),'bad field base immediate')
        extra=ops[1];n+=1
        insist(rows[n]==('add',['x10','x0','x10']),'bad field base addition');ptr='x10';n+=1
    m,ops=rows[n];insist(m=='ldr' and len(ops)==2 and ops[0]=='w9' and isinstance(ops[1],tuple) and ops[1][0]==ptr,'bad/missing read');off=ops[1][1]+extra;n+=1
    m,ops=rows[n];n+=1
    if m=='ubfx':insist(len(ops)==4 and ops[:2]==['w0','w9'] and ops[3]==1,'bad extraction');bit=ops[2]
    elif m=='lsr':insist(ops==['w0','w9',31],'unexpected alias shift');bit=31
    else:raise Unsupported('unexpected extraction')
    inv=False
    if rows[n]==('eor',['w0','w0',1]):inv=True;n+=1
    insist(n+1==len(rows) and rows[n]==('ret',[]),'unexpected epilogue or side effect')
    return {'offset':off,'size':4,'bit':bit,'invert':inv}
def elf(code):
    # ELF64 REL, AArch64: a local section and one global STT_FUNC, no asset, relocation or guest payload.
    st=b'\0af_port_leaf\0';sn=b'\0.text\0.symtab\0.strtab\0.shstrtab\0.note.GNU-stack\0'
    sym=b'\0'*24+struct.pack('<IBBHQQ',0,3,0,1,0,0)+struct.pack('<IBBHQQ',1,0x12,0,1,0,len(code))
    out=bytearray(64); sections=[(0,)*10]
    def sec(name,t,flags,b,align,link=0,info=0,es=0):
        out.extend(b'\0'*((-len(out))%align));offset=len(out);out.extend(b)
        sections.append((sn.index(name.encode()+b'\0'),t,flags,0,offset,len(b),link,info,align,es))
    sec('.text',1,6,code,4);sec('.symtab',2,0,sym,8,3,2,24);sec('.strtab',3,0,st,1);sec('.shstrtab',3,0,sn,1);sec('.note.GNU-stack',1,0,b'',1)
    out.extend(b'\0'*((-len(out))%8));shoff=len(out)
    for s in sections:out.extend(struct.pack('<IIQQQQIIQQ',*s))
    out[:64]=struct.pack('<16sHHIQQQIHHHHHH',b'\x7fELF\x02\x01\x01'+b'\0'*9,1,183,1,0,0,shoff,0,64,0,0,64,len(sections),4)
    return bytes(out)
def elf_text(obj):
    h=struct.unpack_from('<16sHHIQQQIHHHHHH',obj)
    insist(h[0][:7]==b'\x7fELF\x02\x01\x01' and h[1:3]==(1,183) and h[10]==0 and h[11]==64 and h[12]==6,'wrong ELF type or layout')
    sections=[struct.unpack_from('<IIQQQQIIQQ',obj,h[6]+64*k) for k in range(h[12])]
    names=sections[h[13]];strings=obj[names[4]:names[4]+names[5]]
    def nm(s):return strings[s[0]:strings.index(0,s[0])].decode()
    text=[s for s in sections if s[1] and nm(s)=='.text'];insist(len(text)==1 and text[0][2]==6 and not any(s[1] in (4,9) for s in sections),'text must be RX and relocation-free')
    s=text[0];b=obj[s[4]:s[4]+s[5]];sy=next(s for s in sections if s[1]==2);ss=sections[sy[6]];strtab=obj[ss[4]:ss[4]+ss[5]];globalfn=struct.unpack_from('<IBBHQQ',obj,sy[4]+2*sy[9])
    insist(sy[7]==2 and globalfn[1:]==(0x12,0,1,0,len(b)) and strtab[globalfn[0]:].split(b'\0',1)[0]==b'af_port_leaf','invalid global function symbol')
    return b

