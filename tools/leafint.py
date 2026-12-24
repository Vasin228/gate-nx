"""Conservative data-flow recognizer for input-dependent integer leaves; never executes guest bytes."""
from iced_x86 import Mnemonic as M, OpKind as O, Register as R, FlowControl as F, MemorySizeExt
ACC={R.AL:1,R.AX:2,R.EAX:4,R.RAX:8}
IARG=({R.CL:1,R.CX:2,R.ECX:4,R.RCX:8},{R.DL:1,R.DX:2,R.EDX:4,R.RDX:8})
IMM={O.IMMEDIATE8,O.IMMEDIATE16,O.IMMEDIATE32,O.IMMEDIATE64,O.IMMEDIATE8TO16,O.IMMEDIATE8TO32,O.IMMEDIATE8TO64,O.IMMEDIATE32TO64}
def recognize(ii,sig,ret,args):
    if ret[0] in ('void','f32','f64') or any(t[0] in ('void','f32','f64') for t in args) or len(ii)<2:return
    initialized=0;deps=[];has_input=False;ops=0;bool_proof=False;written=False
    for i in ii[:-1]:
        if i.flow_control!=F.NEXT or i.has_lock_prefix or i.segment_prefix in (R.FS,R.GS) or i.op0_kind!=O.REGISTER:return
        dst=ACC.get(i.op0_register,0)
        if not dst or i.op_count not in (1,2):return
        if i.mnemonic in (M.MOV,M.MOVZX,M.MOVSX,M.MOVSXD):
            if i.op_count!=2:return
            if i.op1_kind==O.MEMORY:
                # The only data source besides the single explicit argument: one scalar field of valid this.
                if not sig['this'] or i.memory_base!=R.RCX or i.memory_index!=R.NONE or i.is_ip_rel_memory_operand or not 0<=i.memory_displacement<65536:return
                w=MemorySizeExt.size(i.memory_size)
                if w not in (1,2,4,8) or w>dst:return
                dep={'base':'this','access':'read','offset':i.memory_displacement,'bytes':w}
                if dep not in deps:deps.append(dep)
                has_input=True
            elif i.op1_kind==O.REGISTER:
                argw=IARG[int(bool(sig['this']))].get(i.op1_register,0);prev=ACC.get(i.op1_register,0)
                if argw and len(args)==1 and argw<=args[0][1]:has_input=True
                elif prev and initialized>=prev:pass
                else:return
            else:return # constants may use the separate constant-only smoke contract
            initialized=8 if dst==4 else dst;bool_proof=False;written=True
        elif i.mnemonic in (M.AND,M.OR,M.XOR,M.ADD,M.SUB,M.SHL,M.SHR,M.SAR,M.NEG,M.NOT,M.INC,M.DEC):
            if not written or initialized<dst:return
            if i.op_count==2:
                if i.op1_kind not in IMM:return
                imm=i.immediate(1)
            else:imm=None
            initialized=max(initialized,8 if dst==4 else dst);ops+=1
            bool_proof=(i.mnemonic==M.AND and imm==1)
        else:return
    if not has_input or not written or initialized<ret[1] or (ret[0]=='bool' and not bool_proof):return
    if not ops:return # select a value-changing operation rather than another trivial getter
    return ('scalar_field_arithmetic' if deps else 'scalar_arg_arithmetic'),deps,ops

