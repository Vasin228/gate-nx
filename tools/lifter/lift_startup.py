#!/usr/bin/env python3
"""Lift complete PE32+ (.pdata) functions to LLVM IR and compile to AArch64 ELF object.

Strictly generic: takes the user's local PE32+ executable and target RVAs.
All generated artifacts must be written under a private, gitignored directory.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from formats import PE
from lifter.ir_lifter import FunctionLifter, build_module_ir


def find_range(rows: dict, rva: int) -> tuple[int, int]:
    if rva in rows:
        return rva, rows[rva][0]
    for s, v in rows.items():
        if s <= rva < v[0]:
            return s, v[0]
    raise SystemExit(f"RVA 0x{rva:x} not found in PE .pdata")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe", type=Path, required=True, help="local PE32+ executable")
    p.add_argument("--rva", action="append", required=True, help="hex RVA of function to lift (repeatable)")
    p.add_argument("--out", type=Path, required=True, help="private output directory")
    p.add_argument("--triple", default="aarch64-none-elf", help="LLVM target triple")
    p.add_argument("--opt-level", default="O2", help="optimization level (O0..O3)")
    args = p.parse_args()

    opt = shutil.which("opt")
    llc = shutil.which("llc")
    if not opt or not llc:
        raise SystemExit("opt and llc must be on PATH")

    pe = PE(args.exe)
    rows, _, _, _ = pe.unwind()
    imps, _ = pe.imports()
    iat = {rva: f"{dll}!{sym}" for _, dll, sym, rva in imps}

    rvas = [int(x, 16) for x in args.rva]
    lifter = FunctionLifter(image_base=pe.base, iat_map=iat, image_size=pe.size)

    lifted = []
    for rva in rvas:
        s, e = find_range(rows, rva)
        off = pe.off(s, e - s)
        code = bytes(pe.b[off : off + (e - s)])
        fn = lifter.lift(code, s)
        lifted.append(fn)

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    ll_path = out / "lifted.ll"
    opt_ll_path = out / "lifted_opt.ll"
    obj_path = out / "lifted_aarch64.o"

    ir_text = build_module_ir(lifted, target_triple=args.triple)
    ll_path.write_text(ir_text, encoding="utf-8")

    # Verify & optimize IR
    subprocess.run(
        [opt, f"-passes=verify,mem2reg,instcombine,simplifycfg", "-S", str(ll_path), "-o", str(opt_ll_path)],
        check=True,
    )
    # Compile directly to AArch64 object (x18 reserved for Horizon OS TLS)
    llc_args = [
        llc,
        f"-mtriple={args.triple}",
        "-relocation-model=pic",
        f"-{args.opt_level}",
        "-filetype=obj",
        str(opt_ll_path),
        "-o",
        str(obj_path),
    ]
    if args.triple.startswith("aarch64"):
        llc_args[2:2] = ["-mcpu=cortex-a57", "-mattr=+reserve-x18"]
    subprocess.run(llc_args, check=True)

    manifest = {
        "triple": args.triple,
        "functions": [
            {
                "name": fn.name,
                "rva": f"0x{fn.rva:x}",
                "end_rva": f"0x{fn.end_rva:x}",
                "bytes": fn.end_rva - fn.rva,
                "direct_calls": sorted(f"0x{x:x}" for x in fn.direct_calls),
                "iat_calls": sorted(sym for _, sym in fn.iat_calls),
                "data_rvas": sorted(f"0x{x:x}" for x in fn.data_rvas),
                "unsupported_count": len(fn.unsupported),
                "unsupported": [(f"0x{a:x}", s) for a, s in fn.unsupported],
            }
            for fn in lifted
        ],
        "artifacts": {
            "lifted_ll_sha256": hashlib.sha256(ll_path.read_bytes()).hexdigest(),
            "lifted_opt_ll_sha256": hashlib.sha256(opt_ll_path.read_bytes()).hexdigest(),
            "lifted_aarch64_o_bytes": obj_path.stat().st_size,
            "lifted_aarch64_o_sha256": hashlib.sha256(obj_path.read_bytes()).hexdigest(),
        },
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    main()
