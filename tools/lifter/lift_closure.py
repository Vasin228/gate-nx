#!/usr/bin/env python3
"""Generic depth-bounded startup-closure lifter for PE32+ AMD64 -> LLVM IR.

Builds a call-graph closure from one or more root RVAs using the user's local
PE32+ executable, lifts every reachable function with `ir_lifter.FunctionLifter`,
and writes a self-contained LLVM IR module plus a private manifest.

Key semantics implemented here (all generic, zero game-specific constants):
  * Chained-unwind `.pdata` fragments (`UNW_FLAG_CHAININFO`, flags & 4) that are
    contiguous with the previous entry are merged into one *logical function*
    (entry = primary fragment start, range = contiguous fragment span). This
    keeps internal cross-fragment jumps/fallthroughs inside one LLVM function.
  * Direct call/jump targets that fall inside a logical function but are not its
    entry become standalone `fn_<rva>` fragment entries spanning to the logical
    function end (models tail jumps into shared/mid-function code).
  * Targets outside every `.pdata` function are lifted as padding-bounded leaf
    slices (`fn_<rva>`): linear decode from the target stops at the next `.pdata`
    start or `int3` alignment padding.
  * Depth-bounded BFS from `--root` RVAs; unresolved callees remain external
    `fn_<rva>` symbols for fail-loud boundary traps.

All generated artifacts belong in a gitignored `private/` or `build/` directory.
"""
from __future__ import annotations

import argparse
import bisect
import hashlib
import json
import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from formats import PE
from lifter.ir_lifter import FunctionLifter, LiftedFunction, build_module_ir


@dataclass
class Node:
    kind: str  # "logical" | "fragment" | "leaf"
    rva: int
    end_rva: int
    depth: int


@dataclass
class ClosureResult:
    nodes: Dict[int, Node] = field(default_factory=dict)
    lifted: Dict[int, LiftedFunction] = field(default_factory=dict)
    external_targets: Set[int] = field(default_factory=set)
    mid_targets: Set[int] = field(default_factory=set)


def build_logical_functions(pe: PE) -> Tuple[Dict[int, int], List[int]]:
    """Merge contiguous UNW_FLAG_CHAININFO `.pdata` fragments into logical functions."""
    rows, _, _, _ = pe.unwind()
    keys = sorted(rows)
    logical: Dict[int, int] = {}
    cur_start: Optional[int] = None
    cur_end: Optional[int] = None
    for a in keys:
        z, x, _, _ = rows[a]
        flags = pe.b[pe.off(x, 4)] >> 3
        chained = bool(flags & 4)
        if chained and cur_start is not None and cur_end == a:
            cur_end = z
            logical[cur_start] = z
        else:
            cur_start = a
            cur_end = z
            logical[a] = z
    return logical, sorted(logical)


class LogicalIndex:
    def __init__(self, logical: Dict[int, int]) -> None:
        self.logical = logical
        self.starts = sorted(logical)

    def owner(self, rva: int) -> Optional[int]:
        i = bisect.bisect_right(self.starts, rva) - 1
        if i >= 0:
            s = self.starts[i]
            if s <= rva < self.logical[s]:
                return s
        return None

    def is_start(self, rva: int) -> bool:
        return rva in self.logical


# Padding opcodes / mnemonics that unambiguously terminate a leaf slice.
_PADDING_BYTES = (0xCC, 0x90)

# Imported lazily so the module can still be imported without iced_x86 until needed.
def _iced():
    from iced_x86 import Decoder, FlowControl, Mnemonic, OpKind  # local import
    return Decoder, FlowControl, Mnemonic, OpKind


def leaf_slice_end(pe: PE, rva: int, index: LogicalIndex, max_bytes: int = 0x10000) -> int:
    """Compute the end RVA of a no-.pdata leaf slice starting at `rva`.

    A slice that begins with an unconditional transfer/return instruction is a
    jump/return thunk (e.g. an MSVC IAT or CRT trampoline); its body is exactly
    that one instruction and must never swallow adjacent thunks.
    """
    Decoder, FlowControl, Mnemonic, OpKind = _iced()
    sec = pe.section(rva)
    if sec is None:
        return rva
    sec_end = sec["rva"] + sec["raw"]
    limit = min(sec_end, rva + max_bytes)
    n = limit - rva
    if n <= 0:
        return rva
    off = pe.off(rva, n)
    code = bytes(pe.b[off:off + n])
    dec = Decoder(64, code, ip=pe.base + rva)
    end = rva
    first = True
    for ins in dec:
        irva = ins.ip - pe.base
        if first:
            if ins.mnemonic == Mnemonic.INT3:
                return rva
            if ins.flow_control in (
                FlowControl.UNCONDITIONAL_BRANCH,
                FlowControl.INDIRECT_BRANCH,
                FlowControl.RETURN,
            ):
                return irva + ins.len
        else:
            if index.is_start(irva):
                break
            if ins.mnemonic == Mnemonic.INT3:
                break
        first = False
        end = irva + ins.len
    return end


def resolve_node(target: int, index: LogicalIndex, pe: PE) -> Optional[Node]:
    """Classify a target RVA into a logical function, fragment entry, or leaf slice."""
    owner = index.owner(target)
    if owner is not None:
        if target == owner:
            return Node("logical", target, index.logical[owner], 0)
        return Node("fragment", target, index.logical[owner], 0)
    # No .pdata owner: must be backed executable-section code for a leaf slice.
    sec = pe.section(target)
    if sec is None or target >= sec["rva"] + sec["raw"]:
        return None
    end = leaf_slice_end(pe, target, index)
    if end <= target:
        return None
    return Node("leaf", target, end, 0)


def _section_is_exec(pe: PE, rva: int) -> bool:
    sec = pe.section(rva)
    return sec is not None and (sec["flags"] & 0x20000000) != 0


def pointer_targets(pe: PE, data_rvas: Set[int]) -> Set[int]:
    """Discover code targets reachable through data (vtables, function-pointer tables).

    For every RIP-relative data address referenced by lifted code:
      * if it lies in executable memory, the address itself is a function target
        (e.g. `lea rax, [fn_x]` taking a function pointer);
      * otherwise scan a bounded run of contiguous 8-byte slots while they hold
        pointers into executable sections (covers Itanium/MSVC vtables and
        static function-pointer tables).
    """
    targets: Set[int] = set()
    for d in data_rvas:
        sec = pe.section(d)
        if sec is None:
            continue
        if sec["flags"] & 0x20000000:
            targets.add(d)
            continue
        if d % 8 != 0:
            continue
        for i in range(64):
            rva = d + i * 8
            try:
                off = pe.off(rva, 8)
            except Exception:
                break
            if off + 8 > len(pe.b):
                break
            val = int.from_bytes(pe.b[off:off + 8], "little")
            if val == 0 or not (pe.base <= val < pe.base + pe.size):
                break
            t = val - pe.base
            if not _section_is_exec(pe, t):
                break
            targets.add(t)
    return targets


def lift_closure(
    pe: PE,
    roots: List[int],
    max_depth: int,
) -> ClosureResult:
    rows, _, _, _ = pe.unwind()
    imps, _ = pe.imports()
    iat_map = {rva: f"{dll}!{sym}" for _, dll, sym, rva in imps}
    logical, _ = build_logical_functions(pe)
    index = LogicalIndex(logical)
    lifter = FunctionLifter(image_base=pe.base, iat_map=iat_map, image_size=pe.size)

    res = ClosureResult()
    queue: List[int] = []
    for r in roots:
        node = resolve_node(r, index, pe)
        if node is None:
            raise SystemExit(f"root RVA 0x{r:x} is not backed code")
        if r not in res.nodes:
            res.nodes[r] = node
            queue.append(r)

    order: List[int] = []
    qi = 0
    while qi < len(queue):
        rva = queue[qi]
        qi += 1
        node = res.nodes[rva]
        order.append(rva)
        off = pe.off(rva, node.end_rva - rva)
        code = bytes(pe.b[off:off + (node.end_rva - rva)])
        try:
            fn = lifter.lift(code, rva, name=f"fn_{rva:x}")
        except Exception as exc:
            raise SystemExit(f"lift failed for {node} at 0x{rva:x}: {exc!r}") from exc
        res.lifted[rva] = fn

        for t in sorted(fn.direct_calls):
            if t == 0:
                res.external_targets.add(t)
                continue
            if t in res.nodes:
                continue
            sec = pe.section(t) if t > 0 else None
            in_text = (sec is not None and sec["name"] == ".text"
                       and sec["rva"] <= t < sec["rva"] + sec["raw"])
            owner = index.owner(t)
            if owner is None and not in_text:
                res.external_targets.add(t)
                continue
            if node.depth >= max_depth:
                # Depth cap reached: target becomes an external boundary symbol.
                if owner is not None and t != owner:
                    res.mid_targets.add(t)
                res.external_targets.add(t)
                continue
            child = resolve_node(t, index, pe)
            if child is None:
                res.external_targets.add(t)
                continue
            child.depth = node.depth + 1
            if owner is not None and t != owner:
                res.mid_targets.add(t)
            res.nodes[t] = child
            queue.append(t)

        if node.depth < max_depth:
            for t in sorted(pointer_targets(pe, fn.data_rvas)):
                if t in res.nodes:
                    continue
                owner = index.owner(t)
                if owner is None and not _section_is_exec(pe, t):
                    continue
                child = resolve_node(t, index, pe)
                if child is None:
                    continue
                child.depth = node.depth + 1
                res.nodes[t] = child
                queue.append(t)
    return res


def emit_traps_c(externals: List[str], verbose: bool = False) -> str:
    lines = [
        "/* Auto-generated fail-loud boundary traps for unlifted targets. Do NOT commit. */",
        "#include <stdlib.h>",
    ]
    if verbose:
        lines.append("#include <stdio.h>")
    lines += ['#include "gx_win32_compat.h"', ""]
    for name in externals:
        if verbose:
            lines.append(
                f'void {name}(gx_gate_cpu *cpu) {{ fprintf(stderr, "[BOUNDARY] {name} rcx=0x%lx rdx=0x%lx r8=0x%lx r9=0x%lx\\n", '
                "(unsigned long)cpu->r[GX_REG_RCX], (unsigned long)cpu->r[GX_REG_RDX], "
                "(unsigned long)cpu->r[GX_REG_R8], (unsigned long)cpu->r[GX_REG_R9]); "
                "fflush(stderr); abort(); }"
            )
        else:
            lines.append(f"void {name}(gx_gate_cpu *cpu) {{ (void)cpu; abort(); }}")
    return "\n".join(lines) + "\n"


def emit_dispatch_c(defined: List[Tuple[int, str]]) -> str:
    lines = [
        "/* Auto-generated private lifted-function dispatch registration. Do NOT commit. */",
        "#include <stdint.h>",
        '#include "gx_win32_compat.h"',
        "",
        "extern uint8_t __gate_pe_image[];",
        "",
    ]
    for rva, name in defined:
        lines.append(f"extern void {name}(gx_gate_cpu *cpu);")
    lines += [
        "",
        "void gate_lifted_register_dispatch(void) {",
    ]
    for rva, name in defined:
        lines.append(
            f"    gx_win32_register_dispatch((uint64_t)(uintptr_t)(__gate_pe_image + 0x{rva:x}u), {name});"
        )
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", type=Path, required=True, help="local PE32+ executable")
    p.add_argument("--root", action="append", default=[], help="hex RVA root (repeatable)")
    p.add_argument("--root-file", type=Path, default=None, help="file with hex RVAs, one per line")
    p.add_argument("--max-depth", type=int, default=10)
    p.add_argument("--triple", default="aarch64-none-elf")
    p.add_argument("--out", type=Path, required=True, help="output directory (private)")
    p.add_argument("--name", default="closure")
    p.add_argument("--traps-out", type=Path, default=None)
    p.add_argument("--verbose-traps", action="store_true", help="print trap target and Win64 arg registers")
    p.add_argument("--dispatch-out", type=Path, default=None)
    p.add_argument("--no-ir", action="store_true", help="skip writing the .ll module")
    args = p.parse_args()

    roots = [int(x, 16) for x in args.root]
    if args.root_file is not None:
        for line in args.root_file.read_text(encoding="utf-8").splitlines():
            s = line.strip()
            if s and not s.startswith("#"):
                roots.append(int(s, 16))
    if not roots:
        raise SystemExit("at least one --root or --root-file is required")

    pe = PE(args.exe)
    res = lift_closure(pe, roots, args.max_depth)

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    lifted_list = [res.lifted[k] for k in sorted(res.lifted)]
    defined_names = {fn.name for fn in lifted_list}
    defined_rvas = {fn.rva for fn in lifted_list}

    # Externals referenced by IR: direct-call targets that are not defined.
    referenced_externals = sorted(
        {f"fn_{t:x}" for fn in lifted_list for t in fn.direct_calls if t not in defined_rvas}
    )

    summary = {
        "max_depth": args.max_depth,
        "roots": [f"0x{r:x}" for r in roots],
        "triple": args.triple,
        "func_count": len(lifted_list),
        "clean_count": sum(1 for fn in lifted_list if not fn.unsupported),
        "total_bytes": sum(fn.end_rva - fn.rva for fn in lifted_list),
        "logical_count": sum(1 for n in res.nodes.values() if n.kind == "logical"),
        "leaf_count": sum(1 for n in res.nodes.values() if n.kind == "leaf"),
        "fragment_count": sum(1 for n in res.nodes.values() if n.kind == "fragment"),
        "unsupported_total": sum(len(fn.unsupported) for fn in lifted_list),
        "external_symbol_count": len(referenced_externals),
        "iat_syms": sorted({sym for fn in lifted_list for _, sym in fn.iat_calls}),
    }

    manifest_path = out / "manifest.json"
    if not args.no_ir:
        ir_text = build_module_ir(lifted_list, target_triple=args.triple)
        ll_path = out / f"{args.name}.ll"
        ll_path.write_text(ir_text, encoding="utf-8")
        summary["artifacts"] = {
            "ll_sha256": hashlib.sha256(ll_path.read_bytes()).hexdigest(),
            "ll_bytes": ll_path.stat().st_size,
        }

    # Detailed per-function list (kept in manifest for pe_globals compatibility).
    functions = []
    for k in sorted(res.lifted):
        fn = res.lifted[k]
        node = res.nodes[k]
        functions.append({
            "name": fn.name,
            "kind": node.kind,
            "depth": node.depth,
            "rva": f"0x{fn.rva:x}",
            "end_rva": f"0x{fn.end_rva:x}",
            "bytes": fn.end_rva - fn.rva,
            "direct_calls": sorted(f"0x{x:x}" for x in fn.direct_calls),
            "iat_calls": sorted(sym for _, sym in fn.iat_calls),
            "data_rvas": sorted(f"0x{x:x}" for x in fn.data_rvas),
            "unsupported_count": len(fn.unsupported),
            "unsupported": [(f"0x{a:x}", s) for a, s in fn.unsupported],
        })
    detailed = dict(summary)
    detailed["functions"] = functions
    manifest_path.write_text(json.dumps(detailed, indent=2) + "\n", encoding="utf-8")

    if args.traps_out is not None:
        args.traps_out.parent.mkdir(parents=True, exist_ok=True)
        args.traps_out.write_text(emit_traps_c(referenced_externals, args.verbose_traps), encoding="utf-8")

    if args.dispatch_out is not None:
        args.dispatch_out.parent.mkdir(parents=True, exist_ok=True)
        args.dispatch_out.write_text(
            emit_dispatch_c([(fn.rva, fn.name) for fn in lifted_list]), encoding="utf-8"
        )

    print(json.dumps({k: v for k, v in summary.items() if k != "iat_syms"}, indent=2))
    print(f"IR: {out / (args.name + '.ll')}")


if __name__ == "__main__":
    main()
