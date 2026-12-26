"""Generic whole-function AMD64 -> LLVM IR static lifter.

Lifts complete PE32+ (.pdata) functions to LLVM IR using iced-x86.
Zero game-specific offsets, bytes, or constants live in this module.

ABI convention (portable across x86_64 host and AArch64 Switch):
  %GateCpu = type { [16 x i64], i8, i8, i8, i8 }
    field 0: GPRs [RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8..R15]
    field 1: ZF (0 or 1)
    field 2: SF (0 or 1)
    field 3: CF (0 or 1)
    field 4: OF (0 or 1)
  Every lifted function has signature: void @fn_<rva_hex>(ptr %cpu)
  IAT imports have signature:          void @iat_<sanitized>(ptr %cpu)
  RIP-relative globals are resolved:   ptr @g_rva_<rva_hex> (or @__gate_resolve_rva)
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from typing import Callable, Dict, List, Optional, Set, Tuple

from iced_x86 import (
    Code,
    ConditionCode,
    Decoder,
    FlowControl,
    Instruction,
    Mnemonic as M,
    OpKind as O,
    Register as R,
)

# Map iced_x86 GPR register -> (slot 0..15, bit_width, is_high_8bit)
_GPR_INFO: Dict[int, Tuple[int, int, bool]] = {
    R.RAX: (0, 64, False), R.EAX: (0, 32, False), R.AX: (0, 16, False), R.AL: (0, 8, False), R.AH: (0, 8, True),
    R.RCX: (1, 64, False), R.ECX: (1, 32, False), R.CX: (1, 16, False), R.CL: (1, 8, False), R.CH: (1, 8, True),
    R.RDX: (2, 64, False), R.EDX: (2, 32, False), R.DX: (2, 16, False), R.DL: (2, 8, False), R.DH: (2, 8, True),
    R.RBX: (3, 64, False), R.EBX: (3, 32, False), R.BX: (3, 16, False), R.BL: (3, 8, False), R.BH: (3, 8, True),
    R.RSP: (4, 64, False), R.ESP: (4, 32, False), R.SP: (4, 16, False), R.SPL: (4, 8, False),
    R.RBP: (5, 64, False), R.EBP: (5, 32, False), R.BP: (5, 16, False), R.BPL: (5, 8, False),
    R.RSI: (6, 64, False), R.ESI: (6, 32, False), R.SI: (6, 16, False), R.SIL: (6, 8, False),
    R.RDI: (7, 64, False), R.EDI: (7, 32, False), R.DI: (7, 16, False), R.DIL: (7, 8, False),
    R.R8:  (8, 64, False), R.R8D: (8, 32, False), R.R8W: (8, 16, False), R.R8L: (8, 8, False),
    R.R9:  (9, 64, False), R.R9D: (9, 32, False), R.R9W: (9, 16, False), R.R9L: (9, 8, False),
    R.R10: (10, 64, False), R.R10D: (10, 32, False), R.R10W: (10, 16, False), R.R10L: (10, 8, False),
    R.R11: (11, 64, False), R.R11D: (11, 32, False), R.R11W: (11, 16, False), R.R11L: (11, 8, False),
    R.R12: (12, 64, False), R.R12D: (12, 32, False), R.R12W: (12, 16, False), R.R12L: (12, 8, False),
    R.R13: (13, 64, False), R.R13D: (13, 32, False), R.R13W: (13, 16, False), R.R13L: (13, 8, False),
    R.R14: (14, 64, False), R.R14D: (14, 32, False), R.R14W: (14, 16, False), R.R14L: (14, 8, False),
    R.R15: (15, 64, False), R.R15D: (15, 32, False), R.R15W: (15, 16, False), R.R15L: (15, 8, False),
}

# Map iced_x86 XMM register -> slot 0..15
_XMM_INFO: Dict[int, int] = {
    getattr(R, f"XMM{i}"): i for i in range(16)
}

# x86-64 segment selectors reported when code reads CS/SS/DS/ES/FS/GS.
_SEG_INFO: Dict[int, int] = {
    R.CS: 0x33,
    R.SS: 0x2B,
    R.DS: 0x2B,
    R.ES: 0x2B,
    R.FS: 0x53,
    R.GS: 0x2B,
}

# Memory operand size in bits by iced_x86 MemorySize enum name suffix
_MEM_BITS = {
    "UINT8": 8, "INT8": 8,
    "UINT16": 16, "INT16": 16,
    "UINT32": 32, "INT32": 32,
    "UINT64": 64, "INT64": 64, "QWORD": 64,
}


def sanitize_symbol(name: str) -> str:
    return re.sub(r"[^A-Za-z0-9_]", "_", name)


@dataclass
class LiftedFunction:
    rva: int
    end_rva: int
    name: str
    llvm_ir: str
    direct_calls: Set[int] = field(default_factory=set)
    iat_calls: Set[Tuple[int, str]] = field(default_factory=set)
    data_rvas: Set[int] = field(default_factory=set)
    unsupported: List[Tuple[int, str]] = field(default_factory=list)


class FunctionLifter:
    def __init__(
        self,
        image_base: int,
        iat_map: Optional[Dict[int, str]] = None,
        resolve_global: Optional[Callable[[int], Optional[str]]] = None,
        image_size: Optional[int] = None,
    ) -> None:
        self.base = image_base
        self.image_size = image_size
        self.iat_map = iat_map or {}
        self.resolve_global = resolve_global
        self._tmp = 0
        self._lines: List[str] = []
        self._direct_calls: Set[int] = set()
        self._iat_calls: Set[Tuple[int, str]] = set()
        self._data_rvas: Set[int] = set()
        self._unsupported: List[Tuple[int, str]] = []
        self._helpers: Set[str] = set()
        self._tail_trampolines: List[Tuple[str, int]] = []

    def _new(self, prefix: str = "t") -> str:
        self._tmp += 1
        # Delimiter prevents collisions between prefixes such as "fv" and "fv2".
        return f"%{prefix}_{self._tmp}"

    def _valid_rva(self, rva: int) -> bool:
        return rva >= 0 and (self.image_size is None or rva < self.image_size)

    def _emit(self, line: str) -> None:
        self._lines.append(line)

    def _xmm_ptr(self, slot: int) -> str:
        p = self._new("xp")
        self._emit(f"  {p} = getelementptr inbounds %GateCpu, ptr %cpu, i32 0, i32 5, i32 {slot}")
        return p

    def _load_xmm(self, reg: int) -> str:
        p = self._xmm_ptr(_XMM_INFO[reg])
        v = self._new("xv")
        self._emit(f"  {v} = load <2 x i64>, ptr {p}, align 8")
        return v

    def _store_xmm(self, reg: int, val: str) -> None:
        p = self._xmm_ptr(_XMM_INFO[reg])
        self._emit(f"  store <2 x i64> {val}, ptr {p}, align 8")

    def _gpr_ptr(self, slot: int) -> str:
        p = self._new("rp")
        self._emit(f"  {p} = getelementptr inbounds %GateCpu, ptr %cpu, i32 0, i32 0, i32 {slot}")
        return p

    def _flag_ptr(self, idx: int) -> str:
        p = self._new("fp")
        self._emit(f"  {p} = getelementptr inbounds %GateCpu, ptr %cpu, i32 0, i32 {idx}")
        return p

    def _load_flag(self, idx: int) -> str:
        p = self._flag_ptr(idx)
        v = self._new("fl")
        b = self._new("fb")
        self._emit(f"  {v} = load i8, ptr {p}, align 1")
        self._emit(f"  {b} = icmp ne i8 {v}, 0")
        return b

    def _store_flag(self, idx: int, cond_i1: str) -> None:
        p = self._flag_ptr(idx)
        z = self._new("fz")
        self._emit(f"  {z} = zext i1 {cond_i1} to i8")
        self._emit(f"  store i8 {z}, ptr {p}, align 1")

    def _load_reg(self, reg: int) -> Tuple[str, int]:
        if reg in _SEG_INFO:
            return str(_SEG_INFO[reg]), 16
        slot, bits, high8 = _GPR_INFO[reg]
        p = self._gpr_ptr(slot)
        v64 = self._new("r")
        self._emit(f"  {v64} = load i64, ptr {p}, align 8")
        if bits == 64:
            return v64, 64
        if high8:
            sh = self._new("rh")
            tr = self._new("rb")
            self._emit(f"  {sh} = lshr i64 {v64}, 8")
            self._emit(f"  {tr} = trunc i64 {sh} to i8")
            return tr, 8
        tr = self._new("rt")
        self._emit(f"  {tr} = trunc i64 {v64} to i{bits}")
        return tr, bits

    def _store_reg(self, reg: int, val: str, bits: int) -> None:
        if reg in _SEG_INFO:
            # Segment selector writes are ignored in 64-bit user mode.
            return
        slot, rbits, high8 = _GPR_INFO[reg]
        p = self._gpr_ptr(slot)
        if rbits == 64:
            v = val if bits == 64 else self._zext(val, bits, 64)
            self._emit(f"  store i64 {v}, ptr {p}, align 8")
            return
        if rbits == 32:
            # x86-64 rule: 32-bit write zero-extends to 64-bit
            v32 = val if bits == 32 else self._cast(val, bits, 32)
            v64 = self._new("zx")
            self._emit(f"  {v64} = zext i32 {v32} to i64")
            self._emit(f"  store i64 {v64}, ptr {p}, align 8")
            return
        # 16-bit or 8-bit write preserves upper bits
        old = self._new("old")
        self._emit(f"  {old} = load i64, ptr {p}, align 8")
        v_sub = val if bits == rbits else self._cast(val, bits, rbits)
        vz = self._zext(v_sub, rbits, 64)
        if high8:
            mask = ~0xFF00 & 0xFFFFFFFFFFFFFFFF
            m = self._new("hm")
            s = self._new("hs")
            nv = self._new("hn")
            self._emit(f"  {m} = and i64 {old}, {mask}")
            self._emit(f"  {s} = shl i64 {vz}, 8")
            self._emit(f"  {nv} = or i64 {m}, {s}")
            self._emit(f"  store i64 {nv}, ptr {p}, align 8")
        else:
            mask = ~((1 << rbits) - 1) & 0xFFFFFFFFFFFFFFFF
            m = self._new("lm")
            nv = self._new("ln")
            self._emit(f"  {m} = and i64 {old}, {mask}")
            self._emit(f"  {nv} = or i64 {m}, {vz}")
            self._emit(f"  store i64 {nv}, ptr {p}, align 8")

    def _zext(self, val: str, src: int, dst: int) -> str:
        if src == dst:
            return val
        r = self._new("zx")
        self._emit(f"  {r} = zext i{src} {val} to i{dst}")
        return r

    def _sext(self, val: str, src: int, dst: int) -> str:
        if src == dst:
            return val
        r = self._new("sx")
        self._emit(f"  {r} = sext i{src} {val} to i{dst}")
        return r

    def _cast(self, val: str, src: int, dst: int) -> str:
        if src == dst:
            return val
        r = self._new("cv")
        if src > dst:
            self._emit(f"  {r} = trunc i{src} {val} to i{dst}")
        else:
            self._emit(f"  {r} = zext i{src} {val} to i{dst}")
        return r

    def _mem_bits(self, ins: Instruction) -> int:
        ms = ins.memory_size
        # Direct width via iced_x86 MemorySize enum values (bytes)
        from iced_x86 import MemorySize
        by_size = {
            MemorySize.UINT8: 8, MemorySize.INT8: 8,
            MemorySize.UINT16: 16, MemorySize.INT16: 16,
            MemorySize.UINT32: 32, MemorySize.INT32: 32,
            MemorySize.UINT64: 64, MemorySize.INT64: 64,
        }
        if ms in by_size:
            return by_size[ms]
        return 64

    def _eff_addr(self, ins: Instruction) -> Tuple[str, Optional[int]]:
        """Compute effective address as an LLVM ptr; returns (ptr, optional_rip_rva)."""
        if ins.is_ip_rel_memory_operand:
            rva = ins.ip_rel_memory_address - self.base
            self._data_rvas.add(rva)
            sym = self.resolve_global(rva) if self.resolve_global else None
            if sym is None:
                sym = f"g_rva_{rva:x}"
            return f"@{sym}", rva

        parts: List[str] = []
        if ins.memory_base != R.NONE:
            bv, _ = self._load_reg(ins.memory_base)
            if ins.memory_base in (R.EAX, R.ECX, R.EDX, R.EBX, R.ESP, R.EBP, R.ESI, R.EDI,
                                   R.R8D, R.R9D, R.R10D, R.R11D, R.R12D, R.R13D, R.R14D, R.R15D):
                bv = self._zext(bv, 32, 64)
            parts.append(bv)
        if ins.memory_index != R.NONE:
            iv, _ = self._load_reg(ins.memory_index)
            if ins.memory_index in (R.EAX, R.ECX, R.EDX, R.EBX, R.ESP, R.EBP, R.ESI, R.EDI,
                                    R.R8D, R.R9D, R.R10D, R.R11D, R.R12D, R.R13D, R.R14D, R.R15D):
                iv = self._zext(iv, 32, 64)
            scale = ins.memory_index_scale
            if scale > 1:
                sv = self._new("sc")
                self._emit(f"  {sv} = mul i64 {iv}, {scale}")
                iv = sv
            parts.append(iv)
        if ins.segment_prefix == R.GS:
            teb = self._new("teb")
            self._emit(f"  {teb} = call i64 @__gate_teb_base()")
            parts.append(teb)
        disp = ins.memory_displacement
        if disp >= (1 << 63):
            disp_s = disp - (1 << 64)
        else:
            disp_s = disp
        if not parts:
            addr = str(disp_s)
        else:
            addr = parts[0]
            for p in parts[1:]:
                t = self._new("ea")
                self._emit(f"  {t} = add i64 {addr}, {p}")
                addr = t
            if disp_s != 0:
                t = self._new("ea")
                self._emit(f"  {t} = add i64 {addr}, {disp_s}")
                addr = t
        ptr = self._new("ptr")
        self._emit(f"  {ptr} = inttoptr i64 {addr} to ptr")
        return ptr, None

    def _op_bits(self, ins: Instruction, idx: int) -> int:
        k = ins.op_kind(idx)
        if k == O.REGISTER:
            reg = ins.op_register(idx)
            if reg in _SEG_INFO:
                return 16
            return _GPR_INFO[reg][1]
        if k == O.MEMORY:
            return self._mem_bits(ins)
        # Immediate — match destination operand width if possible
        if idx > 0:
            return self._op_bits(ins, 0)
        return 64

    def _read_op(self, ins: Instruction, idx: int, want_bits: Optional[int] = None) -> Tuple[str, int]:
        k = ins.op_kind(idx)
        if k == O.REGISTER:
            v, b = self._load_reg(ins.op_register(idx))
            return (self._cast(v, b, want_bits), want_bits) if want_bits and want_bits != b else (v, b)
        if k == O.MEMORY:
            b = want_bits or self._mem_bits(ins)
            ptr, _ = self._eff_addr(ins)
            v = self._new("ld")
            self._emit(f"  {v} = load i{b}, ptr {ptr}, align 1")
            return v, b
        # Immediates
        imm = ins.immediate(idx)
        b = want_bits or self._op_bits(ins, idx)
        # Sign-extend signed 8/32-bit immediates to operand width
        mask = (1 << b) - 1
        return str(imm & mask), b

    def _write_op(self, ins: Instruction, idx: int, val: str, bits: int) -> None:
        k = ins.op_kind(idx)
        if k == O.REGISTER:
            self._store_reg(ins.op_register(idx), val, bits)
        elif k == O.MEMORY:
            mb = self._mem_bits(ins)
            ptr, _ = self._eff_addr(ins)
            v = val if bits == mb else self._cast(val, bits, mb)
            self._emit(f"  store i{mb} {v}, ptr {ptr}, align 1")
        else:
            raise ValueError(f"cannot write operand kind {k}")

    def _set_flags_logic(self, res: str, bits: int) -> None:
        zf = self._new("zf")
        sf = self._new("sf")
        self._emit(f"  {zf} = icmp eq i{bits} {res}, 0")
        self._emit(f"  {sf} = icmp slt i{bits} {res}, 0")
        self._store_flag(1, zf)
        self._store_flag(2, sf)
        self._store_flag(3, "false")
        self._store_flag(4, "false")

    def _set_flags_sub(self, lhs: str, rhs: str, res: str, bits: int) -> None:
        zf = self._new("zf")
        sf = self._new("sf")
        cf = self._new("cf")
        of_pair = self._new("ofp")
        of_val = self._new("of")
        self._emit(f"  {zf} = icmp eq i{bits} {res}, 0")
        self._emit(f"  {sf} = icmp slt i{bits} {res}, 0")
        self._emit(f"  {cf} = icmp ult i{bits} {lhs}, {rhs}")
        self._emit(f"  {of_pair} = call {{ i{bits}, i1 }} @llvm.ssub.with.overflow.i{bits}(i{bits} {lhs}, i{bits} {rhs})")
        self._emit(f"  {of_val} = extractvalue {{ i{bits}, i1 }} {of_pair}, 1")
        self._store_flag(1, zf)
        self._store_flag(2, sf)
        self._store_flag(3, cf)
        self._store_flag(4, of_val)

    def _set_flags_add(self, lhs: str, rhs: str, res: str, bits: int) -> None:
        zf = self._new("zf")
        sf = self._new("sf")
        cf_pair = self._new("cfp")
        cf_val = self._new("cf")
        of_pair = self._new("ofp")
        of_val = self._new("of")
        self._emit(f"  {zf} = icmp eq i{bits} {res}, 0")
        self._emit(f"  {sf} = icmp slt i{bits} {res}, 0")
        self._emit(f"  {cf_pair} = call {{ i{bits}, i1 }} @llvm.uadd.with.overflow.i{bits}(i{bits} {lhs}, i{bits} {rhs})")
        self._emit(f"  {cf_val} = extractvalue {{ i{bits}, i1 }} {cf_pair}, 1")
        self._emit(f"  {of_pair} = call {{ i{bits}, i1 }} @llvm.sadd.with.overflow.i{bits}(i{bits} {lhs}, i{bits} {rhs})")
        self._emit(f"  {of_val} = extractvalue {{ i{bits}, i1 }} {of_pair}, 1")
        self._store_flag(1, zf)
        self._store_flag(2, sf)
        self._store_flag(3, cf_val)
        self._store_flag(4, of_val)

    def _eval_cc(self, cc: int) -> str:
        if cc == ConditionCode.E:
            return self._load_flag(1)
        if cc == ConditionCode.NE:
            zf = self._load_flag(1)
            r = self._new("cc")
            self._emit(f"  {r} = xor i1 {zf}, true")
            return r
        if cc == ConditionCode.B:
            return self._load_flag(3)
        if cc == ConditionCode.AE:
            cf = self._load_flag(3)
            r = self._new("cc")
            self._emit(f"  {r} = xor i1 {cf}, true")
            return r
        if cc == ConditionCode.BE:
            cf = self._load_flag(3)
            zf = self._load_flag(1)
            r = self._new("cc")
            self._emit(f"  {r} = or i1 {cf}, {zf}")
            return r
        if cc == ConditionCode.A:
            cf = self._load_flag(3)
            zf = self._load_flag(1)
            o = self._new("ao")
            r = self._new("cc")
            self._emit(f"  {o} = or i1 {cf}, {zf}")
            self._emit(f"  {r} = xor i1 {o}, true")
            return r
        if cc == ConditionCode.S:
            return self._load_flag(2)
        if cc == ConditionCode.NS:
            sf = self._load_flag(2)
            r = self._new("cc")
            self._emit(f"  {r} = xor i1 {sf}, true")
            return r
        if cc == ConditionCode.O:
            return self._load_flag(4)
        if cc == ConditionCode.NO:
            of = self._load_flag(4)
            r = self._new("cc")
            self._emit(f"  {r} = xor i1 {of}, true")
            return r
        if cc == ConditionCode.L:
            sf = self._load_flag(2)
            of = self._load_flag(4)
            r = self._new("cc")
            self._emit(f"  {r} = xor i1 {sf}, {of}")
            return r
        if cc == ConditionCode.GE:
            sf = self._load_flag(2)
            of = self._load_flag(4)
            r = self._new("cc")
            self._emit(f"  {r} = icmp eq i1 {sf}, {of}")
            return r
        if cc == ConditionCode.LE:
            zf = self._load_flag(1)
            sf = self._load_flag(2)
            of = self._load_flag(4)
            ne = self._new("ln")
            r = self._new("cc")
            self._emit(f"  {ne} = xor i1 {sf}, {of}")
            self._emit(f"  {r} = or i1 {zf}, {ne}")
            return r
        if cc == ConditionCode.G:
            zf = self._load_flag(1)
            sf = self._load_flag(2)
            of = self._load_flag(4)
            eq = self._new("ge")
            nz = self._new("nz")
            r = self._new("cc")
            self._emit(f"  {eq} = icmp eq i1 {sf}, {of}")
            self._emit(f"  {nz} = xor i1 {zf}, true")
            self._emit(f"  {r} = and i1 {nz}, {eq}")
            return r
        raise ValueError(f"unsupported condition code {cc}")

    def _push64(self, val: str) -> None:
        rsp, _ = self._load_reg(R.RSP)
        nrsp = self._new("sp")
        self._emit(f"  {nrsp} = sub i64 {rsp}, 8")
        self._store_reg(R.RSP, nrsp, 64)
        ptr = self._new("pp")
        self._emit(f"  {ptr} = inttoptr i64 {nrsp} to ptr")
        self._emit(f"  store i64 {val}, ptr {ptr}, align 1")

    def _pop64(self) -> str:
        rsp, _ = self._load_reg(R.RSP)
        ptr = self._new("pp")
        self._emit(f"  {ptr} = inttoptr i64 {rsp} to ptr")
        v = self._new("pv")
        self._emit(f"  {v} = load i64, ptr {ptr}, align 1")
        nrsp = self._new("sp")
        self._emit(f"  {nrsp} = add i64 {rsp}, 8")
        self._store_reg(R.RSP, nrsp, 64)
        return v

    def lift(self, code: bytes, start_rva: int, name: Optional[str] = None) -> LiftedFunction:
        self._tmp = 0
        self._lines = []
        self._direct_calls = set()
        self._iat_calls = set()
        self._data_rvas = set()
        self._unsupported = []
        self._helpers = set()
        self._tail_trampolines = []

        end_rva = start_rva + len(code)
        dec = Decoder(64, code, ip=self.base + start_rva)
        insns: List[Instruction] = list(dec)
        func_name = name or f"fn_{start_rva:x}"

        # Identify basic block leaders within [start_rva, end_rva)
        leaders: Set[int] = {start_rva}
        for ins in insns:
            nxt = ins.next_ip - self.base
            fc = ins.flow_control
            if fc in (FlowControl.CONDITIONAL_BRANCH, FlowControl.UNCONDITIONAL_BRANCH):
                if ins.op_count > 0 and ins.op_kind(0) == O.NEAR_BRANCH64:
                    tgt = ins.near_branch_target - self.base
                    if start_rva <= tgt < end_rva:
                        leaders.add(tgt)
                if start_rva <= nxt < end_rva:
                    leaders.add(nxt)
            elif fc in (FlowControl.RETURN, FlowControl.INDIRECT_BRANCH):
                if start_rva <= nxt < end_rva:
                    leaders.add(nxt)

        sorted_leaders = sorted(leaders)
        blocks: Dict[int, List[Instruction]] = {a: [] for a in sorted_leaders}
        cur_leader = start_rva
        for ins in insns:
            irva = ins.ip - self.base
            if irva in blocks:
                cur_leader = irva
            blocks[cur_leader].append(ins)

        self._emit(f"define void @{func_name}(ptr %cpu) {{")
        self._emit("entry:")
        self._emit(f"  br label %bb_{start_rva:x}")

        for bi, b_start in enumerate(sorted_leaders):
            b_insns = blocks[b_start]
            self._emit(f"bb_{b_start:x}:")
            terminated = False
            for ins in b_insns:
                irva = ins.ip - self.base
                m = ins.mnemonic
                nxt = ins.next_ip - self.base
                terminated = self._lift_insn(ins, irva, nxt, start_rva, end_rva)
                if terminated:
                    break
            if not terminated:
                if bi + 1 < len(sorted_leaders):
                    self._emit(f"  br label %bb_{sorted_leaders[bi + 1]:x}")
                else:
                    self._emit("  ret void")

        for lbl, tgt in self._tail_trampolines:
            self._emit(f"{lbl}:")
            self._emit(f"  call void @fn_{tgt:x}(ptr %cpu)")
            self._emit("  ret void")

        self._emit("}")
        return LiftedFunction(
            rva=start_rva,
            end_rva=end_rva,
            name=func_name,
            llvm_ir="\n".join(self._lines) + "\n",
            direct_calls=self._direct_calls,
            iat_calls=self._iat_calls,
            data_rvas=self._data_rvas,
            unsupported=self._unsupported,
        )

    def _lift_insn(self, ins: Instruction, irva: int, nxt: int, fn_start: int, fn_end: int) -> bool:
        m = ins.mnemonic
        cc = ins.condition_code

        if m in (M.NOP, M.ENDBR64, M.FNOP, M.PREFETCHW):
            return False

        if m in (M.INT, M.INT3):
            self._emit("  call void @llvm.trap()")
            self._emit("  unreachable")
            return True

        if m == M.CPUID:
            self._helpers.add("__gate_cpuid")
            self._emit("  call void @__gate_cpuid(ptr %cpu)")
            return False

        if m == M.XGETBV:
            self._helpers.add("__gate_xgetbv")
            self._emit("  call void @__gate_xgetbv(ptr %cpu)")
            return False

        if m == M.RET:
            # Caller/runtime handles return address on real call stack;
            # keep guest RSP balanced as Win64 ret pops the 8-byte return slot.
            rsp, _ = self._load_reg(R.RSP)
            nrsp = self._new("sp")
            self._emit(f"  {nrsp} = add i64 {rsp}, 8")
            self._store_reg(R.RSP, nrsp, 64)
            self._emit("  ret void")
            return True

        if m == M.CALL:
            if ins.op_kind(0) == O.NEAR_BRANCH64:
                tgt = ins.near_branch_target - self.base
                if not self._valid_rva(tgt):
                    self._unsupported.append((irva, str(ins)))
                    self._emit(f"  ; UNSUPPORTED 0x{irva:x}: {ins}")
                    self._emit("  call void @llvm.trap()")
                    self._emit("  unreachable")
                    return True
                self._direct_calls.add(tgt)
                # Win64 ABI: call pushes return address slot (8 bytes)
                self._push64("0")
                self._emit(f"  call void @fn_{tgt:x}(ptr %cpu)")
                return False
            if ins.op_kind(0) == O.MEMORY and ins.is_ip_rel_memory_operand:
                iat_rva = ins.ip_rel_memory_address - self.base
                iat_name = self.iat_map.get(iat_rva)
                if iat_name:
                    sym = "iat_" + sanitize_symbol(iat_name)
                    self._iat_calls.add((iat_rva, sym))
                    # Model Win64 call/ret stack slot so stack-passed args sit at
                    # canonical callee offsets ([rsp+0x28], ...) inside the stub.
                    self._push64("0")
                    self._emit(f"  call void @{sym}(ptr %cpu)")
                    rsp, _ = self._load_reg(R.RSP)
                    nrsp = self._new("sp")
                    self._emit(f"  {nrsp} = add i64 {rsp}, 8")
                    self._store_reg(R.RSP, nrsp, 64)
                    return False
            # Indirect call (e.g. CFG dispatch pointer or vtable slot)
            tgt_val, _ = self._read_op(ins, 0, 64)
            self._helpers.add("__gate_call_indirect")
            self._push64("0")
            self._emit(f"  call void @__gate_call_indirect(ptr %cpu, i64 {tgt_val})")
            return False

        if m == M.JMP:
            if ins.op_kind(0) == O.NEAR_BRANCH64:
                tgt = ins.near_branch_target - self.base
                if fn_start <= tgt < fn_end:
                    self._emit(f"  br label %bb_{tgt:x}")
                else:
                    # Tail-call to another function
                    if not self._valid_rva(tgt):
                        self._unsupported.append((irva, str(ins)))
                        self._emit(f"  ; UNSUPPORTED 0x{irva:x}: {ins}")
                        self._emit("  call void @llvm.trap()")
                        self._emit("  unreachable")
                        return True
                    self._direct_calls.add(tgt)
                    self._emit(f"  call void @fn_{tgt:x}(ptr %cpu)")
                    self._emit("  ret void")
                return True
            if ins.op_kind(0) == O.MEMORY and ins.is_ip_rel_memory_operand:
                iat_rva = ins.ip_rel_memory_address - self.base
                iat_name = self.iat_map.get(iat_rva)
                if iat_name:
                    sym = "iat_" + sanitize_symbol(iat_name)
                    self._iat_calls.add((iat_rva, sym))
                    self._emit(f"  call void @{sym}(ptr %cpu)")
                    # Tail-jump IAT thunk (jmp [__imp_*]): in real code the Win32
                    # callee's ret pops our caller's 8-byte return slot.
                    rsp, _ = self._load_reg(R.RSP)
                    nrsp = self._new("sp")
                    self._emit(f"  {nrsp} = add i64 {rsp}, 8")
                    self._store_reg(R.RSP, nrsp, 64)
                    self._emit("  ret void")
                    return True
            tgt_val, _ = self._read_op(ins, 0, 64)
            self._helpers.add("__gate_call_indirect")
            self._emit(f"  call void @__gate_call_indirect(ptr %cpu, i64 {tgt_val})")
            self._emit("  ret void")
            return True

        if m in (M.JE, M.JNE, M.JB, M.JAE, M.JBE, M.JA, M.JL, M.JGE, M.JLE, M.JG, M.JS, M.JNS, M.JO, M.JNO):
            tgt = ins.near_branch_target - self.base
            cond = self._eval_cc(cc)
            if not (self._valid_rva(tgt) and self._valid_rva(nxt)):
                self._unsupported.append((irva, str(ins)))
                self._emit(f"  ; UNSUPPORTED 0x{irva:x}: {ins}")
                self._emit("  call void @llvm.trap()")
                self._emit("  unreachable")
                return True

            def _branch_target(addr: int) -> str:
                if fn_start <= addr < fn_end:
                    return f"bb_{addr:x}"
                # Tail-jump/branch outside this function's range: model as a
                # trampoline (tail call) to the external target.
                self._direct_calls.add(addr)
                tlbl = f"jt_{irva:x}_{addr:x}"
                self._tail_trampolines.append((tlbl, addr))
                return tlbl

            tlbl = _branch_target(tgt)
            flbl = _branch_target(nxt)
            self._emit(f"  br i1 {cond}, label %{tlbl}, label %{flbl}")
            return True

        if m == M.PUSH:
            v, b = self._read_op(ins, 0, 64)
            self._push64(v)
            return False

        if m == M.POP:
            v = self._pop64()
            self._write_op(ins, 0, v, 64)
            return False

        if m == M.MOV:
            bits = self._op_bits(ins, 0)
            src, sb = self._read_op(ins, 1, bits)
            self._write_op(ins, 0, src, sb)
            return False

        if m == M.MOVZX:
            dbits = self._op_bits(ins, 0)
            src, sb = self._read_op(ins, 1)
            self._write_op(ins, 0, self._zext(src, sb, dbits), dbits)
            return False

        if m in (M.MOVSX, M.MOVSXD):
            dbits = self._op_bits(ins, 0)
            src, sb = self._read_op(ins, 1)
            self._write_op(ins, 0, self._sext(src, sb, dbits), dbits)
            return False

        if m == M.LEA:
            ptr, _ = self._eff_addr(ins)
            bits = self._op_bits(ins, 0)
            addr = self._new("lea")
            self._emit(f"  {addr} = ptrtoint ptr {ptr} to i64")
            self._write_op(ins, 0, self._cast(addr, 64, bits), bits)
            return False

        if m == M.ADD:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            b, _ = self._read_op(ins, 1, bits)
            r = self._new("add")
            self._emit(f"  {r} = add i{bits} {a}, {b}")
            self._set_flags_add(a, b, r, bits)
            self._write_op(ins, 0, r, bits)
            return False

        if m == M.SUB:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            b, _ = self._read_op(ins, 1, bits)
            r = self._new("sub")
            self._emit(f"  {r} = sub i{bits} {a}, {b}")
            self._set_flags_sub(a, b, r, bits)
            self._write_op(ins, 0, r, bits)
            return False

        if m == M.CMP:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            b, _ = self._read_op(ins, 1, bits)
            r = self._new("cmp")
            self._emit(f"  {r} = sub i{bits} {a}, {b}")
            self._set_flags_sub(a, b, r, bits)
            return False

        if m == M.TEST:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            b, _ = self._read_op(ins, 1, bits)
            r = self._new("tst")
            self._emit(f"  {r} = and i{bits} {a}, {b}")
            self._set_flags_logic(r, bits)
            return False

        if m in (M.AND, M.OR, M.XOR):
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            b, _ = self._read_op(ins, 1, bits)
            op = {M.AND: "and", M.OR: "or", M.XOR: "xor"}[m]
            r = self._new(op)
            self._emit(f"  {r} = {op} i{bits} {a}, {b}")
            self._set_flags_logic(r, bits)
            self._write_op(ins, 0, r, bits)
            return False

        if m == M.NOT:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            r = self._new("not")
            self._emit(f"  {r} = xor i{bits} {a}, -1")
            self._write_op(ins, 0, r, bits)
            return False

        if m == M.NEG:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            r = self._new("neg")
            self._emit(f"  {r} = sub i{bits} 0, {a}")
            self._set_flags_sub("0", a, r, bits)
            self._write_op(ins, 0, r, bits)
            return False

        if m in (M.SHL, M.SAL, M.SHR, M.SAR):
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            cnt, cb = self._read_op(ins, 1, bits)
            mask_amt = 63 if bits == 64 else 31
            am = self._new("sa")
            self._emit(f"  {am} = and i{bits} {cnt}, {mask_amt}")
            op = "shl" if m in (M.SHL, M.SAL) else ("lshr" if m == M.SHR else "ashr")
            r = self._new("sh")
            self._emit(f"  {r} = {op} i{bits} {a}, {am}")
            self._write_op(ins, 0, r, bits)
            # Update ZF/SF (caller-visible on nonzero shift)
            zf = self._new("zf")
            sf = self._new("sf")
            self._emit(f"  {zf} = icmp eq i{bits} {r}, 0")
            self._emit(f"  {sf} = icmp slt i{bits} {r}, 0")
            self._store_flag(1, zf)
            self._store_flag(2, sf)
            return False

        if m == M.IMUL:
            if ins.op_count == 1:
                bits = self._op_bits(ins, 0)
                src, _ = self._read_op(ins, 0, bits)
                acc_r = {8: R.AL, 16: R.AX, 32: R.EAX, 64: R.RAX}[bits]
                hi_r = {8: R.AH, 16: R.DX, 32: R.EDX, 64: R.RDX}[bits]
                acc, _ = self._load_reg(acc_r)
                wbits = bits * 2
                a_w = self._sext(acc, bits, wbits)
                b_w = self._sext(src, bits, wbits)
                prod = self._new("imp")
                lo = self._new("iml")
                hi_s = self._new("imhs")
                hi = self._new("imh")
                ov = self._new("imof")
                self._emit(f"  {prod} = mul i{wbits} {a_w}, {b_w}")
                self._emit(f"  {lo} = trunc i{wbits} {prod} to i{bits}")
                self._emit(f"  {hi_s} = lshr i{wbits} {prod}, {bits}")
                self._emit(f"  {hi} = trunc i{wbits} {hi_s} to i{bits}")
                lo_sx = self._sext(lo, bits, wbits)
                self._emit(f"  {ov} = icmp ne i{wbits} {prod}, {lo_sx}")
                self._store_reg(acc_r, lo, bits)
                self._store_reg(hi_r, hi, bits)
                self._store_flag(3, ov)
                self._store_flag(4, ov)
                return False
            if ins.op_count == 2:
                bits = self._op_bits(ins, 0)
                a, _ = self._read_op(ins, 0, bits)
                b, _ = self._read_op(ins, 1, bits)
                r = self._new("mul")
                self._emit(f"  {r} = mul i{bits} {a}, {b}")
                self._write_op(ins, 0, r, bits)
                return False
            if ins.op_count == 3:
                bits = self._op_bits(ins, 0)
                a, _ = self._read_op(ins, 1, bits)
                b, _ = self._read_op(ins, 2, bits)
                r = self._new("mul")
                self._emit(f"  {r} = mul i{bits} {a}, {b}")
                self._write_op(ins, 0, r, bits)
                return False

        if m in (M.CMOVE, M.CMOVNE, M.CMOVB, M.CMOVAE, M.CMOVBE, M.CMOVA,
                 M.CMOVL, M.CMOVGE, M.CMOVLE, M.CMOVG, M.CMOVS, M.CMOVNS, M.CMOVO, M.CMOVNO):
            bits = self._op_bits(ins, 0)
            cond = self._eval_cc(cc)
            src, _ = self._read_op(ins, 1, bits)
            dst, _ = self._read_op(ins, 0, bits)
            r = self._new("cmov")
            self._emit(f"  {r} = select i1 {cond}, i{bits} {src}, i{bits} {dst}")
            self._write_op(ins, 0, r, bits)
            return False

        if m in (M.SETE, M.SETNE, M.SETB, M.SETAE, M.SETBE, M.SETA,
                 M.SETL, M.SETGE, M.SETLE, M.SETG, M.SETS, M.SETNS, M.SETO, M.SETNO):
            cond = self._eval_cc(cc)
            r = self._new("set")
            self._emit(f"  {r} = zext i1 {cond} to i8")
            self._write_op(ins, 0, r, 8)
            return False

        if m == M.INC:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            r = self._new("inc")
            self._emit(f"  {r} = add i{bits} {a}, 1")
            # INC preserves CF
            zf = self._new("zf")
            sf = self._new("sf")
            self._emit(f"  {zf} = icmp eq i{bits} {r}, 0")
            self._emit(f"  {sf} = icmp slt i{bits} {r}, 0")
            self._store_flag(1, zf)
            self._store_flag(2, sf)
            self._write_op(ins, 0, r, bits)
            return False

        if m == M.DEC:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            r = self._new("dec")
            self._emit(f"  {r} = sub i{bits} {a}, 1")
            # DEC preserves CF
            zf = self._new("zf")
            sf = self._new("sf")
            self._emit(f"  {zf} = icmp eq i{bits} {r}, 0")
            self._emit(f"  {sf} = icmp slt i{bits} {r}, 0")
            self._store_flag(1, zf)
            self._store_flag(2, sf)
            self._write_op(ins, 0, r, bits)
            return False

        if m == M.CDQ:
            eax, _ = self._load_reg(R.EAX)
            sx = self._sext(eax, 32, 64)
            hi = self._new("cdq")
            self._emit(f"  {hi} = lshr i64 {sx}, 32")
            self._store_reg(R.EDX, self._cast(hi, 64, 32), 32)
            return False

        if m == M.CQO:
            rax, _ = self._load_reg(R.RAX)
            hi = self._new("cqo")
            self._emit(f"  {hi} = ashr i64 {rax}, 63")
            self._store_reg(R.RDX, hi, 64)
            return False

        if m == M.CDQE:
            eax, _ = self._load_reg(R.EAX)
            self._store_reg(R.RAX, self._sext(eax, 32, 64), 64)
            return False

        if m == M.SBB:
            bits = self._op_bits(ins, 0)
            a, _ = self._read_op(ins, 0, bits)
            b, _ = self._read_op(ins, 1, bits)
            cf = self._load_flag(3)
            cfb = self._zext(cf, 1, bits)
            t = self._new("sbbt")
            r = self._new("sbb")
            self._emit(f"  {t} = sub i{bits} {a}, {b}")
            self._emit(f"  {r} = sub i{bits} {t}, {cfb}")
            # Borrow if a < b or (a == b && cf)
            c1 = self._new("sc1")
            eq = self._new("seq")
            c2 = self._new("sc2")
            ncf = self._new("sncf")
            zf = self._new("zf")
            sf = self._new("sf")
            self._emit(f"  {c1} = icmp ult i{bits} {a}, {b}")
            self._emit(f"  {eq} = icmp eq i{bits} {a}, {b}")
            self._emit(f"  {c2} = and i1 {eq}, {cf}")
            self._emit(f"  {ncf} = or i1 {c1}, {c2}")
            self._emit(f"  {zf} = icmp eq i{bits} {r}, 0")
            self._emit(f"  {sf} = icmp slt i{bits} {r}, 0")
            self._store_flag(1, zf)
            self._store_flag(2, sf)
            self._store_flag(3, ncf)
            self._write_op(ins, 0, r, bits)
            return False

        if m == M.BT:
            bits = self._op_bits(ins, 0)
            val, _ = self._read_op(ins, 0, bits)
            bit, _ = self._read_op(ins, 1, bits)
            mask = bits - 1
            bm = self._new("bm")
            sh = self._new("bsh")
            cf = self._new("bcf")
            self._emit(f"  {bm} = and i{bits} {bit}, {mask}")
            self._emit(f"  {sh} = lshr i{bits} {val}, {bm}")
            self._emit(f"  {cf} = trunc i{bits} {sh} to i1")
            self._store_flag(3, cf)
            return False

        if m == M.BSR:
            bits = self._op_bits(ins, 0)
            src, _ = self._read_op(ins, 1, bits)
            zf = self._new("zf")
            self._emit(f"  {zf} = icmp eq i{bits} {src}, 0")
            self._store_flag(1, zf)
            lz = self._new("lz")
            idx = self._new("bsr")
            old, _ = self._read_op(ins, 0, bits)
            res = self._new("bsrr")
            self._emit(f"  {lz} = call i{bits} @llvm.ctlz.i{bits}(i{bits} {src}, i1 false)")
            self._emit(f"  {idx} = sub i{bits} {bits - 1}, {lz}")
            self._emit(f"  {res} = select i1 {zf}, i{bits} {old}, i{bits} {idx}")
            self._write_op(ins, 0, res, bits)
            return False

        if m == M.CMPXCHG:
            bits = self._op_bits(ins, 0)
            acc_reg = {8: R.AL, 16: R.AX, 32: R.EAX, 64: R.RAX}[bits]
            cmpv, _ = self._load_reg(acc_reg)
            newv, _ = self._read_op(ins, 1, bits)
            if ins.op_kind(0) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                pair = self._new("cx")
                old = self._new("cxo")
                ok = self._new("cxs")
                self._emit(f"  {pair} = cmpxchg ptr {ptr}, i{bits} {cmpv}, i{bits} {newv} acq_rel acquire")
                self._emit(f"  {old} = extractvalue {{ i{bits}, i1 }} {pair}, 0")
                self._emit(f"  {ok} = extractvalue {{ i{bits}, i1 }} {pair}, 1")
                self._store_flag(1, ok)
                # Update accumulator on mismatch
                nacc = self._new("cxa")
                self._emit(f"  {nacc} = select i1 {ok}, i{bits} {cmpv}, i{bits} {old}")
                self._store_reg(acc_reg, nacc, bits)
                return False
            dst, _ = self._read_op(ins, 0, bits)
            ok = self._new("cxs")
            self._emit(f"  {ok} = icmp eq i{bits} {cmpv}, {dst}")
            self._store_flag(1, ok)
            nd = self._new("cxd")
            na = self._new("cxa")
            self._emit(f"  {nd} = select i1 {ok}, i{bits} {newv}, i{bits} {dst}")
            self._emit(f"  {na} = select i1 {ok}, i{bits} {cmpv}, i{bits} {dst}")
            self._write_op(ins, 0, nd, bits)
            self._store_reg(acc_reg, na, bits)
            return False

        if m == M.XADD:
            bits = self._op_bits(ins, 0)
            src, _ = self._read_op(ins, 1, bits)
            if ins.op_kind(0) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                old = self._new("xa")
                self._emit(f"  {old} = atomicrmw add ptr {ptr}, i{bits} {src} acq_rel")
                self._write_op(ins, 1, old, bits)
                sm = self._new("xas")
                self._emit(f"  {sm} = add i{bits} {old}, {src}")
                self._set_flags_add(old, src, sm, bits)
                return False
            dst, _ = self._read_op(ins, 0, bits)
            sm = self._new("xas")
            self._emit(f"  {sm} = add i{bits} {dst}, {src}")
            self._write_op(ins, 0, sm, bits)
            self._write_op(ins, 1, dst, bits)
            self._set_flags_add(dst, src, sm, bits)
            return False

        if m == M.XCHG:
            bits = self._op_bits(ins, 0)
            if ins.op_kind(0) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                src, _ = self._read_op(ins, 1, bits)
                old = self._new("xg")
                self._emit(f"  {old} = atomicrmw xchg ptr {ptr}, i{bits} {src} acq_rel")
                self._write_op(ins, 1, old, bits)
                return False
            if ins.op_kind(1) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                src, _ = self._read_op(ins, 0, bits)
                old = self._new("xg")
                self._emit(f"  {old} = atomicrmw xchg ptr {ptr}, i{bits} {src} acq_rel")
                self._write_op(ins, 0, old, bits)
                return False
            a, _ = self._read_op(ins, 0, bits)
            b, _ = self._read_op(ins, 1, bits)
            self._write_op(ins, 0, b, bits)
            self._write_op(ins, 1, a, bits)
            return False

        if m == M.XORPS:
            dst_r = ins.op_register(0)
            if ins.op_kind(1) == O.REGISTER:
                src_r = ins.op_register(1)
                if dst_r == src_r:
                    self._store_xmm(dst_r, "zeroinitializer")
                    return False
                a = self._load_xmm(dst_r)
                b = self._load_xmm(src_r)
            else:
                a = self._load_xmm(dst_r)
                ptr, _ = self._eff_addr(ins)
                b = self._new("xl")
                self._emit(f"  {b} = load <2 x i64>, ptr {ptr}, align 1")
            r = self._new("xr")
            self._emit(f"  {r} = xor <2 x i64> {a}, {b}")
            self._store_xmm(dst_r, r)
            return False

        if m == M.MOVSS:
            if ins.op_kind(0) == O.REGISTER and ins.op_kind(1) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                f32 = self._new("fs")
                i32v = self._new("fi")
                self._emit(f"  {f32} = load i32, ptr {ptr}, align 1")
                self._emit(f"  {i32v} = zext i32 {f32} to i64")
                vec = self._new("fv")
                self._emit(f"  {vec} = insertelement <2 x i64> zeroinitializer, i64 {i32v}, i32 0")
                self._store_xmm(ins.op_register(0), vec)
                return False
            if ins.op_kind(0) == O.MEMORY and ins.op_kind(1) == O.REGISTER:
                vec = self._load_xmm(ins.op_register(1))
                lo = self._new("fl")
                i32v = self._new("fi")
                ptr, _ = self._eff_addr(ins)
                self._emit(f"  {lo} = extractelement <2 x i64> {vec}, i32 0")
                self._emit(f"  {i32v} = trunc i64 {lo} to i32")
                self._emit(f"  store i32 {i32v}, ptr {ptr}, align 1")
                return False
            if ins.op_kind(0) == O.REGISTER and ins.op_kind(1) == O.REGISTER:
                dv = self._load_xmm(ins.op_register(0))
                sv = self._load_xmm(ins.op_register(1))
                dl = self._new("dl")
                sl = self._new("sl")
                dhi = self._new("dh")
                sl32 = self._new("sm")
                merged = self._new("mg")
                nv = self._new("nv")
                self._emit(f"  {dl} = extractelement <2 x i64> {dv}, i32 0")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {dhi} = and i64 {dl}, -4294967296")
                self._emit(f"  {sl32} = and i64 {sl}, 4294967295")
                self._emit(f"  {merged} = or i64 {dhi}, {sl32}")
                self._emit(f"  {nv} = insertelement <2 x i64> {dv}, i64 {merged}, i32 0")
                self._store_xmm(ins.op_register(0), nv)
                return False

        if m in (M.MOVUPS, M.MOVAPS, M.MOVDQA, M.MOVDQU):
            if ins.op_kind(0) == O.REGISTER and ins.op_kind(1) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                v = self._new("mu")
                self._emit(f"  {v} = load <2 x i64>, ptr {ptr}, align 1")
                self._store_xmm(ins.op_register(0), v)
                return False
            if ins.op_kind(0) == O.MEMORY and ins.op_kind(1) == O.REGISTER:
                ptr, _ = self._eff_addr(ins)
                v = self._load_xmm(ins.op_register(1))
                self._emit(f"  store <2 x i64> {v}, ptr {ptr}, align 1")
                return False
            if ins.op_kind(0) == O.REGISTER and ins.op_kind(1) == O.REGISTER:
                self._store_xmm(ins.op_register(0), self._load_xmm(ins.op_register(1)))
                return False

        if m in (M.MULSD, M.ADDSD, M.SUBSD, M.DIVSD):
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            dl = self._new("dl")
            df = self._new("df")
            self._emit(f"  {dl} = extractelement <2 x i64> {dv}, i32 0")
            self._emit(f"  {df} = bitcast i64 {dl} to double")
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                sf = self._new("sf")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {sf} = bitcast i64 {sl} to double")
            else:
                ptr, _ = self._eff_addr(ins)
                sf = self._new("sf")
                self._emit(f"  {sf} = load double, ptr {ptr}, align 1")
            fop = {M.MULSD: "fmul", M.ADDSD: "fadd", M.SUBSD: "fsub", M.DIVSD: "fdiv"}[m]
            pr = self._new("fm")
            pb = self._new("fb")
            nv = self._new("nv")
            self._emit(f"  {pr} = {fop} double {df}, {sf}")
            self._emit(f"  {pb} = bitcast double {pr} to i64")
            self._emit(f"  {nv} = insertelement <2 x i64> {dv}, i64 {pb}, i32 0")
            self._store_xmm(dst_r, nv)
            return False

        if m == M.MOVSD:
            if ins.op_kind(0) == O.REGISTER and ins.op_kind(1) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                v64 = self._new("sd")
                self._emit(f"  {v64} = load i64, ptr {ptr}, align 1")
                vec = self._new("sv")
                self._emit(f"  {vec} = insertelement <2 x i64> zeroinitializer, i64 {v64}, i32 0")
                self._store_xmm(ins.op_register(0), vec)
                return False
            if ins.op_kind(0) == O.MEMORY and ins.op_kind(1) == O.REGISTER:
                vec = self._load_xmm(ins.op_register(1))
                lo = self._new("sl")
                ptr, _ = self._eff_addr(ins)
                self._emit(f"  {lo} = extractelement <2 x i64> {vec}, i32 0")
                self._emit(f"  store i64 {lo}, ptr {ptr}, align 1")
                return False
            if ins.op_kind(0) == O.REGISTER and ins.op_kind(1) == O.REGISTER:
                dv = self._load_xmm(ins.op_register(0))
                sv = self._load_xmm(ins.op_register(1))
                lo = self._new("sl")
                nv = self._new("nv")
                self._emit(f"  {lo} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {nv} = insertelement <2 x i64> {dv}, i64 {lo}, i32 0")
                self._store_xmm(ins.op_register(0), nv)
                return False

        if m == M.MOVD:
            if ins.op_kind(0) == O.REGISTER and ins.op_register(0) in _XMM_INFO:
                v32, _ = self._read_op(ins, 1, 32)
                v64 = self._zext(v32, 32, 64)
                vec = self._new("mdv")
                self._emit(f"  {vec} = insertelement <2 x i64> zeroinitializer, i64 {v64}, i32 0")
                self._store_xmm(ins.op_register(0), vec)
                return False
            if ins.op_kind(1) == O.REGISTER and ins.op_register(1) in _XMM_INFO:
                vec = self._load_xmm(ins.op_register(1))
                lo = self._new("md")
                v32 = self._new("md32")
                self._emit(f"  {lo} = extractelement <2 x i64> {vec}, i32 0")
                self._emit(f"  {v32} = trunc i64 {lo} to i32")
                self._write_op(ins, 0, v32, 32)
                return False

        if m == M.MOVSB and ins.has_rep_prefix:
            dst_i, _ = self._load_reg(R.RDI)
            src_i, _ = self._load_reg(R.RSI)
            cnt, _ = self._load_reg(R.RCX)
            dp = self._new("mdp")
            sp = self._new("msp")
            nd = self._new("mnd")
            ns = self._new("mns")
            self._emit(f"  {dp} = inttoptr i64 {dst_i} to ptr")
            self._emit(f"  {sp} = inttoptr i64 {src_i} to ptr")
            self._emit(f"  call void @llvm.memmove.p0.p0.i64(ptr {dp}, ptr {sp}, i64 {cnt}, i1 false)")
            self._emit(f"  {nd} = add i64 {dst_i}, {cnt}")
            self._emit(f"  {ns} = add i64 {src_i}, {cnt}")
            self._store_reg(R.RDI, nd, 64)
            self._store_reg(R.RSI, ns, 64)
            self._store_reg(R.RCX, "0", 64)
            return False

        if m == M.MOVQ:
            if ins.op_kind(0) == O.REGISTER and ins.op_register(0) in _GPR_INFO and ins.op_kind(1) == O.REGISTER and ins.op_register(1) in _XMM_INFO:
                vec = self._load_xmm(ins.op_register(1))
                lo = self._new("mq")
                self._emit(f"  {lo} = extractelement <2 x i64> {vec}, i32 0")
                self._store_reg(ins.op_register(0), lo, 64)
                return False
            if ins.op_kind(0) == O.REGISTER and ins.op_register(0) in _XMM_INFO and ins.op_kind(1) == O.REGISTER and ins.op_register(1) in _GPR_INFO:
                v64, _ = self._load_reg(ins.op_register(1))
                vec = self._new("mq")
                self._emit(f"  {vec} = insertelement <2 x i64> zeroinitializer, i64 {v64}, i32 0")
                self._store_xmm(ins.op_register(0), vec)
                return False
            if ins.op_kind(0) == O.REGISTER and ins.op_register(0) in _XMM_INFO and ins.op_kind(1) == O.MEMORY:
                ptr, _ = self._eff_addr(ins)
                v64 = self._new("mq")
                vec = self._new("mv")
                self._emit(f"  {v64} = load i64, ptr {ptr}, align 1")
                self._emit(f"  {vec} = insertelement <2 x i64> zeroinitializer, i64 {v64}, i32 0")
                self._store_xmm(ins.op_register(0), vec)
                return False
            if ins.op_kind(0) == O.MEMORY and ins.op_kind(1) == O.REGISTER and ins.op_register(1) in _XMM_INFO:
                vec = self._load_xmm(ins.op_register(1))
                lo = self._new("mq")
                ptr, _ = self._eff_addr(ins)
                self._emit(f"  {lo} = extractelement <2 x i64> {vec}, i32 0")
                self._emit(f"  store i64 {lo}, ptr {ptr}, align 1")
                return False

        if m == M.UNPCKHPD:
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            sv = self._load_xmm(ins.op_register(1)) if ins.op_kind(1) == O.REGISTER else None
            if sv is None:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("ul")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            sh = self._new("uh")
            self._emit(f"  {sh} = shufflevector <2 x i64> {dv}, <2 x i64> {sv}, <2 x i32> <i32 1, i32 3>")
            self._store_xmm(dst_r, sh)
            return False

        if m == M.PSRLDQ:
            dst_r = ins.op_register(0)
            cnt = min(16, int(ins.immediate(1)))
            dv = self._load_xmm(dst_r)
            bv = self._new("pb")
            self._emit(f"  {bv} = bitcast <2 x i64> {dv} to <16 x i8>")
            mask = ", ".join(f"i32 {i + cnt if i + cnt < 16 else 16}" for i in range(16))
            sh = self._new("ps")
            ov = self._new("po")
            self._emit(f"  {sh} = shufflevector <16 x i8> {bv}, <16 x i8> zeroinitializer, <16 x i32> <{mask}>")
            self._emit(f"  {ov} = bitcast <16 x i8> {sh} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m in (M.UCOMISS, M.COMISS):
            dv = self._load_xmm(ins.op_register(0))
            dl = self._new("dl")
            d32 = self._new("d32")
            df = self._new("df")
            self._emit(f"  {dl} = extractelement <2 x i64> {dv}, i32 0")
            self._emit(f"  {d32} = trunc i64 {dl} to i32")
            self._emit(f"  {df} = bitcast i32 {d32} to float")
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                s32 = self._new("s32")
                sf = self._new("sf")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {s32} = trunc i64 {sl} to i32")
                self._emit(f"  {sf} = bitcast i32 {s32} to float")
            else:
                ptr, _ = self._eff_addr(ins)
                sf = self._new("sf")
                self._emit(f"  {sf} = load float, ptr {ptr}, align 1")
            zf = self._new("zf")
            cf = self._new("cf")
            self._emit(f"  {zf} = fcmp ueq float {df}, {sf}")
            self._emit(f"  {cf} = fcmp ult float {df}, {sf}")
            self._store_flag(1, zf)
            self._store_flag(2, "false")
            self._store_flag(3, cf)
            self._store_flag(4, "false")
            return False

        if m == M.MUL:
            bits = self._op_bits(ins, 0)
            src, _ = self._read_op(ins, 0, bits)
            acc_r = {8: R.AL, 16: R.AX, 32: R.EAX, 64: R.RAX}[bits]
            hi_r = {8: R.AH, 16: R.DX, 32: R.EDX, 64: R.RDX}[bits]
            acc, _ = self._load_reg(acc_r)
            wbits = bits * 2
            a_w = self._zext(acc, bits, wbits)
            b_w = self._zext(src, bits, wbits)
            prod = self._new("mp")
            lo = self._new("ml")
            hi_s = self._new("mhs")
            hi = self._new("mh")
            nz = self._new("mcf")
            self._emit(f"  {prod} = mul i{wbits} {a_w}, {b_w}")
            self._emit(f"  {lo} = trunc i{wbits} {prod} to i{bits}")
            self._emit(f"  {hi_s} = lshr i{wbits} {prod}, {bits}")
            self._emit(f"  {hi} = trunc i{wbits} {hi_s} to i{bits}")
            self._emit(f"  {nz} = icmp ne i{bits} {hi}, 0")
            self._store_reg(acc_r, lo, bits)
            self._store_reg(hi_r, hi, bits)
            self._store_flag(3, nz)
            self._store_flag(4, nz)
            return False

        if m in (M.BTS, M.BTR):
            bits = self._op_bits(ins, 0)
            val, _ = self._read_op(ins, 0, bits)
            bit, _ = self._read_op(ins, 1, bits)
            bm = self._new("bm")
            sh = self._new("bsh")
            cf = self._new("bcf")
            one = self._new("bon")
            self._emit(f"  {bm} = and i{bits} {bit}, {bits - 1}")
            self._emit(f"  {sh} = lshr i{bits} {val}, {bm}")
            self._emit(f"  {cf} = trunc i{bits} {sh} to i1")
            self._emit(f"  {one} = shl i{bits} 1, {bm}")
            self._store_flag(3, cf)
            if m == M.BTS:
                nv = self._new("bts")
                self._emit(f"  {nv} = or i{bits} {val}, {one}")
            else:
                mk = self._new("btk")
                nv = self._new("btr")
                self._emit(f"  {mk} = xor i{bits} {one}, -1")
                self._emit(f"  {nv} = and i{bits} {val}, {mk}")
            self._write_op(ins, 0, nv, bits)
            return False

        if m in (M.ROL, M.ROR):
            bits = self._op_bits(ins, 0)
            val, _ = self._read_op(ins, 0, bits)
            cnt, _ = self._read_op(ins, 1, bits)
            fn = "llvm.fshl" if m == M.ROL else "llvm.fshr"
            r = self._new("rot")
            self._emit(f"  {r} = call i{bits} @{fn}.i{bits}(i{bits} {val}, i{bits} {val}, i{bits} {cnt})")
            self._write_op(ins, 0, r, bits)
            return False

        if m in (M.MULSS, M.ADDSS, M.SUBSS, M.MINSS, M.MAXSS):
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            dl = self._new("dl")
            d32 = self._new("d32")
            df = self._new("df")
            self._emit(f"  {dl} = extractelement <2 x i64> {dv}, i32 0")
            self._emit(f"  {d32} = trunc i64 {dl} to i32")
            self._emit(f"  {df} = bitcast i32 {d32} to float")
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                s32 = self._new("s32")
                sf = self._new("sf")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {s32} = trunc i64 {sl} to i32")
                self._emit(f"  {sf} = bitcast i32 {s32} to float")
            else:
                ptr, _ = self._eff_addr(ins)
                sf = self._new("sf")
                self._emit(f"  {sf} = load float, ptr {ptr}, align 1")
            if m in (M.MULSS, M.ADDSS, M.SUBSS):
                op = {M.MULSS: "fmul", M.ADDSS: "fadd", M.SUBSS: "fsub"}[m]
                res = self._new("fm")
                self._emit(f"  {res} = {op} float {df}, {sf}")
            else:
                cmp = self._new("fc")
                res = self._new("fs")
                pred = "olt" if m == M.MINSS else "ogt"
                self._emit(f"  {cmp} = fcmp {pred} float {df}, {sf}")
                self._emit(f"  {res} = select i1 {cmp}, float {df}, float {sf}")
            rb = self._new("rb")
            rz = self._new("rz")
            dhi = self._new("dh")
            mg = self._new("mg")
            nv = self._new("nv")
            self._emit(f"  {rb} = bitcast float {res} to i32")
            self._emit(f"  {rz} = zext i32 {rb} to i64")
            self._emit(f"  {dhi} = and i64 {dl}, -4294967296")
            self._emit(f"  {mg} = or i64 {dhi}, {rz}")
            self._emit(f"  {nv} = insertelement <2 x i64> {dv}, i64 {mg}, i32 0")
            self._store_xmm(dst_r, nv)
            return False

        if m == M.CVTSS2SD:
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                s32 = self._new("s32")
                sf = self._new("sf")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {s32} = trunc i64 {sl} to i32")
                self._emit(f"  {sf} = bitcast i32 {s32} to float")
            else:
                ptr, _ = self._eff_addr(ins)
                sf = self._new("sf")
                self._emit(f"  {sf} = load float, ptr {ptr}, align 1")
            dval = self._new("f64")
            dbits = self._new("db")
            nv = self._new("nv")
            self._emit(f"  {dval} = fpext float {sf} to double")
            self._emit(f"  {dbits} = bitcast double {dval} to i64")
            self._emit(f"  {nv} = insertelement <2 x i64> {dv}, i64 {dbits}, i32 0")
            self._store_xmm(dst_r, nv)
            return False

        if m in (M.COMISD, M.UCOMISD):
            dv = self._load_xmm(ins.op_register(0))
            dl = self._new("dl")
            df = self._new("df")
            self._emit(f"  {dl} = extractelement <2 x i64> {dv}, i32 0")
            self._emit(f"  {df} = bitcast i64 {dl} to double")
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                sf = self._new("sf")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {sf} = bitcast i64 {sl} to double")
            else:
                ptr, _ = self._eff_addr(ins)
                sf = self._new("sf")
                self._emit(f"  {sf} = load double, ptr {ptr}, align 1")
            zf = self._new("zf")
            cf = self._new("cf")
            self._emit(f"  {zf} = fcmp ueq double {df}, {sf}")
            self._emit(f"  {cf} = fcmp ult double {df}, {sf}")
            self._store_flag(1, zf)
            self._store_flag(2, "false")
            self._store_flag(3, cf)
            self._store_flag(4, "false")
            return False

        if m == M.CVTSD2SS:
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            dl = self._new("dl")
            self._emit(f"  {dl} = extractelement <2 x i64> {dv}, i32 0")
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                sd = self._new("sd")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {sd} = bitcast i64 {sl} to double")
            else:
                ptr, _ = self._eff_addr(ins)
                sd = self._new("sd")
                self._emit(f"  {sd} = load double, ptr {ptr}, align 1")
            f32 = self._new("f32")
            i32v = self._new("i32v")
            i64v = self._new("i64v")
            dhi = self._new("dh")
            mg = self._new("mg")
            nv = self._new("nv")
            self._emit(f"  {f32} = fptrunc double {sd} to float")
            self._emit(f"  {i32v} = bitcast float {f32} to i32")
            self._emit(f"  {i64v} = zext i32 {i32v} to i64")
            self._emit(f"  {dhi} = and i64 {dl}, -4294967296")
            self._emit(f"  {mg} = or i64 {dhi}, {i64v}")
            self._emit(f"  {nv} = insertelement <2 x i64> {dv}, i64 {mg}, i32 0")
            self._store_xmm(dst_r, nv)
            return False

        if m == M.CVTDQ2PS:
            dst_r = ins.op_register(0)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            iv = self._new("iv")
            fv = self._new("fv")
            ov = self._new("ov")
            self._emit(f"  {iv} = bitcast <2 x i64> {sv} to <4 x i32>")
            self._emit(f"  {fv} = sitofp <4 x i32> {iv} to <4 x float>")
            self._emit(f"  {ov} = bitcast <4 x float> {fv} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.SHUFPS:
            dst_r = ins.op_register(0)
            imm = int(ins.immediate(2))
            dv = self._load_xmm(dst_r)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            d4 = self._new("d4")
            s4 = self._new("s4")
            sh = self._new("sh")
            ov = self._new("ov")
            idx0 = imm & 3
            idx1 = (imm >> 2) & 3
            idx2 = 4 + ((imm >> 4) & 3)
            idx3 = 4 + ((imm >> 6) & 3)
            self._emit(f"  {d4} = bitcast <2 x i64> {dv} to <4 x i32>")
            self._emit(f"  {s4} = bitcast <2 x i64> {sv} to <4 x i32>")
            self._emit(f"  {sh} = shufflevector <4 x i32> {d4}, <4 x i32> {s4}, <4 x i32> <i32 {idx0}, i32 {idx1}, i32 {idx2}, i32 {idx3}>")
            self._emit(f"  {ov} = bitcast <4 x i32> {sh} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.PUNPCKLBW:
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            d16 = self._new("d16")
            s16 = self._new("s16")
            sh = self._new("sh")
            ov = self._new("ov")
            mask = ", ".join(f"i32 {i // 2 if i % 2 == 0 else 16 + i // 2}" for i in range(16))
            self._emit(f"  {d16} = bitcast <2 x i64> {dv} to <16 x i8>")
            self._emit(f"  {s16} = bitcast <2 x i64> {sv} to <16 x i8>")
            self._emit(f"  {sh} = shufflevector <16 x i8> {d16}, <16 x i8> {s16}, <16 x i32> <{mask}>")
            self._emit(f"  {ov} = bitcast <16 x i8> {sh} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m in (M.IDIV, M.DIV):
            bits = self._op_bits(ins, 0)
            src, _ = self._read_op(ins, 0, bits)
            acc_r = {8: R.AL, 16: R.AX, 32: R.EAX, 64: R.RAX}[bits]
            hi_r = {8: R.AH, 16: R.DX, 32: R.EDX, 64: R.RDX}[bits]
            wbits = bits * 2
            lo, _ = self._load_reg(acc_r)
            hi, _ = self._load_reg(hi_r)
            hi_w = self._zext(hi, bits, wbits)
            lo_w = self._zext(lo, bits, wbits)
            sh = self._new("idh")
            num = self._new("idn")
            den = self._sext(src, bits, wbits) if m == M.IDIV else self._zext(src, bits, wbits)
            qop, rop = ("sdiv", "srem") if m == M.IDIV else ("udiv", "urem")
            q = self._new("idq")
            r = self._new("idr")
            q_n = self._new("idqn")
            r_n = self._new("idrn")
            self._emit(f"  {sh} = shl i{wbits} {hi_w}, {bits}")
            self._emit(f"  {num} = or i{wbits} {sh}, {lo_w}")
            self._emit(f"  {q} = {qop} i{wbits} {num}, {den}")
            self._emit(f"  {r} = {rop} i{wbits} {num}, {den}")
            self._emit(f"  {q_n} = trunc i{wbits} {q} to i{bits}")
            self._emit(f"  {r_n} = trunc i{wbits} {r} to i{bits}")
            self._store_reg(acc_r, q_n, bits)
            self._store_reg(hi_r, r_n, bits)
            return False

        if m == M.CVTSI2SD:
            dst_r = ins.op_register(0)
            src, sb = self._read_op(ins, 1)
            fval = self._new("f64")
            bits64 = self._new("fb")
            dv = self._load_xmm(dst_r)
            nv = self._new("nv")
            self._emit(f"  {fval} = sitofp i{sb} {src} to double")
            self._emit(f"  {bits64} = bitcast double {fval} to i64")
            self._emit(f"  {nv} = insertelement <2 x i64> {dv}, i64 {bits64}, i32 0")
            self._store_xmm(dst_r, nv)
            return False

        if m == M.PSRAW:
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            if ins.op_kind(1) == O.IMMEDIATE8:
                sh = min(15, int(ins.immediate(1)))
            else:
                sv = self._load_xmm(ins.op_register(1))
                s0 = self._new("ps0")
                self._emit(f"  {s0} = extractelement <2 x i64> {sv}, i32 0")
                sh = None
            w8 = self._new("w8")
            self._emit(f"  {w8} = bitcast <2 x i64> {dv} to <8 x i16>")
            if sh is not None:
                vec_sh = f"<i16 {sh}, i16 {sh}, i16 {sh}, i16 {sh}, i16 {sh}, i16 {sh}, i16 {sh}, i16 {sh}>"
                res = self._new("psr")
                ov = self._new("ov")
                self._emit(f"  {res} = ashr <8 x i16> {w8}, {vec_sh}")
                self._emit(f"  {ov} = bitcast <8 x i16> {res} to <2 x i64>")
                self._store_xmm(dst_r, ov)
            else:
                cmp = self._new("pscmp")
                cl = self._new("pscl")
                cl16 = self._new("ps16")
                sp1 = self._new("sp1")
                sp2 = self._new("sp2")
                res = self._new("psr")
                ov = self._new("ov")
                self._emit(f"  {cmp} = icmp ugt i64 {s0}, 15")
                self._emit(f"  {cl} = select i1 {cmp}, i64 15, i64 {s0}")
                self._emit(f"  {cl16} = trunc i64 {cl} to i16")
                self._emit(f"  {sp1} = insertelement <8 x i16> poison, i16 {cl16}, i32 0")
                self._emit(f"  {sp2} = shufflevector <8 x i16> {sp1}, <8 x i16> poison, <8 x i32> zeroinitializer")
                self._emit(f"  {res} = ashr <8 x i16> {w8}, {sp2}")
                self._emit(f"  {ov} = bitcast <8 x i16> {res} to <2 x i64>")
                self._store_xmm(dst_r, ov)
            return False

        if m == M.CVTTSS2SI:
            dst_r = ins.op_register(0)
            db = self._op_bits(ins, 0)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                s32 = self._new("s32")
                sf = self._new("sf")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {s32} = trunc i64 {sl} to i32")
                self._emit(f"  {sf} = bitcast i32 {s32} to float")
            else:
                ptr, _ = self._eff_addr(ins)
                sf = self._new("sf")
                self._emit(f"  {sf} = load float, ptr {ptr}, align 1")
            iv = self._new("iv")
            self._emit(f"  {iv} = fptosi float {sf} to i{db}")
            self._store_reg(dst_r, iv, db)
            return False

        if m == M.BSWAP:
            dst_r = ins.op_register(0)
            bits = self._op_bits(ins, 0)
            val, _ = self._load_reg(dst_r)
            if bits == 16:
                val = self._zext(val, 16, 32)
                sw = self._new("bsw")
                self._emit(f"  {sw} = call i32 @llvm.bswap.i32(i32 {val})")
                res = self._new("bsw16")
                self._emit(f"  {res} = lshr i32 {sw}, 16")
                res2 = self._new("bsw16t")
                self._emit(f"  {res2} = trunc i32 {res} to i16")
                self._store_reg(dst_r, res2, 16)
            else:
                sw = self._new("bsw")
                self._emit(f"  {sw} = call i{bits} @llvm.bswap.i{bits}(i{bits} {val})")
                self._store_reg(dst_r, sw, bits)
            return False

        if m == M.CVTPD2PS:
            dst_r = ins.op_register(0)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            dv2 = self._new("dv2")
            fv2 = self._new("fv2")
            fv4 = self._new("fv4")
            ov = self._new("ov")
            self._emit(f"  {dv2} = bitcast <2 x i64> {sv} to <2 x double>")
            self._emit(f"  {fv2} = fptrunc <2 x double> {dv2} to <2 x float>")
            self._emit(f"  {fv4} = shufflevector <2 x float> {fv2}, <2 x float> zeroinitializer, <4 x i32> <i32 0, i32 1, i32 2, i32 3>")
            self._emit(f"  {ov} = bitcast <4 x float> {fv4} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.CVTDQ2PD:
            dst_r = ins.op_register(0)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            i4 = self._new("i4")
            i2 = self._new("i2")
            d2 = self._new("d2")
            ov = self._new("ov")
            self._emit(f"  {i4} = bitcast <2 x i64> {sv} to <4 x i32>")
            self._emit(f"  {i2} = shufflevector <4 x i32> {i4}, <4 x i32> poison, <2 x i32> <i32 0, i32 1>")
            self._emit(f"  {d2} = sitofp <2 x i32> {i2} to <2 x double>")
            self._emit(f"  {ov} = bitcast <2 x double> {d2} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.SFENCE:
            self._emit("  fence release")
            return False

        if m in (M.PREFETCHT0, M.PREFETCHW):
            return False

        if m == M.CVTPS2PD:
            dst_r = ins.op_register(0)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            f4 = self._new("f4")
            f2 = self._new("f2")
            d2 = self._new("d2")
            ov = self._new("ov")
            self._emit(f"  {f4} = bitcast <2 x i64> {sv} to <4 x float>")
            self._emit(f"  {f2} = shufflevector <4 x float> {f4}, <4 x float> poison, <2 x i32> <i32 0, i32 1>")
            self._emit(f"  {d2} = fpext <2 x float> {f2} to <2 x double>")
            self._emit(f"  {ov} = bitcast <2 x double> {d2} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.CVTTSD2SI:
            dst_r = ins.op_register(0)
            db = self._op_bits(ins, 0)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
                sl = self._new("sl")
                sd = self._new("sd")
                self._emit(f"  {sl} = extractelement <2 x i64> {sv}, i32 0")
                self._emit(f"  {sd} = bitcast i64 {sl} to double")
            else:
                ptr, _ = self._eff_addr(ins)
                sd = self._new("sd")
                self._emit(f"  {sd} = load double, ptr {ptr}, align 1")
            iv = self._new("iv")
            self._emit(f"  {iv} = fptosi double {sd} to i{db}")
            self._store_reg(dst_r, iv, db)
            return False

        if m == M.MOVHLPS:
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            sv = self._load_xmm(ins.op_register(1))
            s1 = self._new("mhl")
            ov = self._new("ov")
            self._emit(f"  {s1} = extractelement <2 x i64> {sv}, i32 1")
            self._emit(f"  {ov} = insertelement <2 x i64> {dv}, i64 {s1}, i32 0")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.UNPCKLPD:
            dst_r = ins.op_register(0)
            dv = self._load_xmm(dst_r)
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            d0 = self._new("u0")
            s0 = self._new("u1")
            t0 = self._new("ut0")
            ov = self._new("ov")
            self._emit(f"  {d0} = extractelement <2 x i64> {dv}, i32 0")
            self._emit(f"  {s0} = extractelement <2 x i64> {sv}, i32 0")
            self._emit(f"  {t0} = insertelement <2 x i64> poison, i64 {d0}, i32 0")
            self._emit(f"  {ov} = insertelement <2 x i64> {t0}, i64 {s0}, i32 1")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.ROUNDPD:
            dst_r = ins.op_register(0)
            imm = int(ins.immediate(2)) & 3
            if ins.op_kind(1) == O.REGISTER:
                sv = self._load_xmm(ins.op_register(1))
            else:
                ptr, _ = self._eff_addr(ins)
                sv = self._new("vl")
                self._emit(f"  {sv} = load <2 x i64>, ptr {ptr}, align 1")
            rfn = {0: "llvm.roundeven.v2f64", 1: "llvm.floor.v2f64", 2: "llvm.ceil.v2f64", 3: "llvm.trunc.v2f64"}[imm]
            dv2 = self._new("rpd")
            rv2 = self._new("rpr")
            ov = self._new("ov")
            self._emit(f"  {dv2} = bitcast <2 x i64> {sv} to <2 x double>")
            self._emit(f"  {rv2} = call <2 x double> @{rfn}(<2 x double> {dv2})")
            self._emit(f"  {ov} = bitcast <2 x double> {rv2} to <2 x i64>")
            self._store_xmm(dst_r, ov)
            return False

        if m == M.STOSB and ins.has_rep_prefix:
            dst_v, _ = self._load_reg(R.RDI)
            al_v, _ = self._load_reg(R.AL)
            cnt_v, _ = self._load_reg(R.RCX)
            dp = self._new("std")
            nd = self._new("stnd")
            self._emit(f"  {dp} = inttoptr i64 {dst_v} to ptr")
            self._emit(f"  call void @llvm.memset.p0.i64(ptr {dp}, i8 {al_v}, i64 {cnt_v}, i1 false)")
            self._emit(f"  {nd} = add i64 {dst_v}, {cnt_v}")
            self._store_reg(R.RDI, nd, 64)
            self._store_reg(R.RCX, "0", 64)
            return False

        if m == M.CMPSW and ins.has_repe_prefix:
            tag = self._new("cw").lstrip("%")
            l_chk = f"{tag}_chk"
            l_body = f"{tag}_body"
            l_adv = f"{tag}_adv"
            l_done = f"{tag}_done"
            self._emit(f"  br label %{l_chk}")
            self._emit(f"{l_chk}:")
            c_cur, _ = self._load_reg(R.RCX)
            has_c = self._new("cwc")
            self._emit(f"  {has_c} = icmp ne i64 {c_cur}, 0")
            self._emit(f"  br i1 {has_c}, label %{l_body}, label %{l_done}")
            self._emit(f"{l_body}:")
            si_v, _ = self._load_reg(R.RSI)
            di_v, _ = self._load_reg(R.RDI)
            sp = self._new("cws")
            dp = self._new("cwd")
            a = self._new("cwa")
            b = self._new("cwb")
            self._emit(f"  {sp} = inttoptr i64 {si_v} to ptr")
            self._emit(f"  {dp} = inttoptr i64 {di_v} to ptr")
            self._emit(f"  {a} = load i16, ptr {sp}, align 1")
            self._emit(f"  {b} = load i16, ptr {dp}, align 1")
            res = self._new("cwsub")
            self._emit(f"  {res} = sub i16 {a}, {b}")
            self._set_flags_sub(a, b, res, 16)
            nsi = self._new("cwns")
            ndi = self._new("cwnd")
            nc = self._new("cwnc")
            self._emit(f"  {nsi} = add i64 {si_v}, 2")
            self._emit(f"  {ndi} = add i64 {di_v}, 2")
            self._emit(f"  {nc} = sub i64 {c_cur}, 1")
            self._store_reg(R.RSI, nsi, 64)
            self._store_reg(R.RDI, ndi, 64)
            self._store_reg(R.RCX, nc, 64)
            eq = self._new("cweq")
            self._emit(f"  {eq} = icmp eq i16 {a}, {b}")
            self._emit(f"  br i1 {eq}, label %{l_adv}, label %{l_done}")
            self._emit(f"{l_adv}:")
            self._emit(f"  br label %{l_chk}")
            self._emit(f"{l_done}:")
            return False

        self._unsupported.append((irva, str(ins)))
        self._emit(f"  ; UNSUPPORTED 0x{irva:x}: {ins}")
        self._emit("  call void @llvm.trap()")
        self._emit("  unreachable")
        return True


def build_module_ir(
    functions: List[LiftedFunction],
    target_triple: str = "aarch64-none-elf",
    extra_globals: Optional[Set[int]] = None,
    defined_externs: Optional[Set[str]] = None,
) -> str:
    """Assemble complete self-contained LLVM IR module for a cohort of lifted functions."""
    lines: List[str] = [
        f'target triple = "{target_triple}"',
        "%GateCpu = type { [16 x i64], i8, i8, i8, i8, [16 x <2 x i64>] }",
        "",
        "declare void @llvm.trap() noreturn nounwind",
        "declare void @llvm.memmove.p0.p0.i64(ptr nocapture, ptr nocapture readonly, i64, i1 immarg) argmemonly nounwind",
        "declare void @llvm.memset.p0.i64(ptr nocapture writeonly, i8, i64, i1 immarg) argmemonly nounwind",
        "declare i32 @llvm.bswap.i32(i32) nounwind readnone",
        "declare i64 @llvm.bswap.i64(i64) nounwind readnone",
        "declare <2 x double> @llvm.roundeven.v2f64(<2 x double>) nounwind readnone",
        "declare <2 x double> @llvm.floor.v2f64(<2 x double>) nounwind readnone",
        "declare <2 x double> @llvm.ceil.v2f64(<2 x double>) nounwind readnone",
        "declare <2 x double> @llvm.trunc.v2f64(<2 x double>) nounwind readnone",
        "declare i32 @llvm.ctlz.i32(i32, i1 immarg) nounwind readnone",
        "declare i64 @llvm.ctlz.i64(i64, i1 immarg) nounwind readnone",
        "declare i32 @llvm.fshl.i32(i32, i32, i32) nounwind readnone",
        "declare i64 @llvm.fshl.i64(i64, i64, i64) nounwind readnone",
        "declare i32 @llvm.fshr.i32(i32, i32, i32) nounwind readnone",
        "declare i64 @llvm.fshr.i64(i64, i64, i64) nounwind readnone",
        "declare { i8, i1 } @llvm.uadd.with.overflow.i8(i8, i8)",
        "declare { i16, i1 } @llvm.uadd.with.overflow.i16(i16, i16)",
        "declare { i32, i1 } @llvm.uadd.with.overflow.i32(i32, i32)",
        "declare { i64, i1 } @llvm.uadd.with.overflow.i64(i64, i64)",
        "declare { i8, i1 } @llvm.sadd.with.overflow.i8(i8, i8)",
        "declare { i16, i1 } @llvm.sadd.with.overflow.i16(i16, i16)",
        "declare { i32, i1 } @llvm.sadd.with.overflow.i32(i32, i32)",
        "declare { i64, i1 } @llvm.sadd.with.overflow.i64(i64, i64)",
        "declare { i8, i1 } @llvm.ssub.with.overflow.i8(i8, i8)",
        "declare { i16, i1 } @llvm.ssub.with.overflow.i16(i16, i16)",
        "declare { i32, i1 } @llvm.ssub.with.overflow.i32(i32, i32)",
        "declare { i64, i1 } @llvm.ssub.with.overflow.i64(i64, i64)",
        "declare void @__gate_call_indirect(ptr %cpu, i64 %target)",
        "declare void @__gate_cpuid(ptr %cpu)",
        "declare void @__gate_xgetbv(ptr %cpu)",
        "declare i64 @__gate_teb_base()",
        "",
    ]

    defined_names = {f.name for f in functions}
    defined_rvas = {f.rva for f in functions}
    extern_calls: Set[str] = set()
    iat_syms: Set[str] = set()
    all_globals: Set[int] = set(extra_globals or ())

    for fn in functions:
        for d in fn.direct_calls:
            if d not in defined_rvas:
                extern_calls.add(f"fn_{d:x}")
        for _, sym in fn.iat_calls:
            iat_syms.add(sym)
        all_globals.update(fn.data_rvas)

    if defined_externs:
        extern_calls -= defined_externs

    for sym in sorted(iat_syms):
        lines.append(f"declare void @{sym}(ptr %cpu)")
    for sym in sorted(extern_calls):
        if sym not in defined_names:
            lines.append(f"declare void @{sym}(ptr %cpu)")
    for rva in sorted(all_globals):
        lines.append(f"@g_rva_{rva:x} = external global i8")

    lines.append("")
    for fn in functions:
        lines.append(fn.llvm_ir)

    return "\n".join(lines)
