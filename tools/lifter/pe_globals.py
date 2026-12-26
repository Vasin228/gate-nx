#!/usr/bin/env python3
"""Generic PE32+ backing-global emitter for lifted AArch64/host closures.

Given a local PE32+ executable and a lifted manifest.json (or list of hex RVAs),
emits a C source file defining exact section-backed global storage for every
referenced `g_rva_<hex>` symbol (initialized from the real PE raw bytes for
backed sections, zero-initialized for BSS). Zero game data is stored in this tool.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Dict, List, Set

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from formats import PE


def emit_globals_c(pe: PE, rvas: Set[int], span_bytes: int = 64) -> str:
    lines: List[str] = [
        "/* Auto-generated private PE-backed global definitions. Do NOT commit to Git. */",
        "#include <stdint.h>",
        "",
    ]
    sorted_rvas = sorted(rvas)
    for rva in sorted_rvas:
        sym = f"g_rva_{rva:x}"
        if rva == 0:
            lines.append(f"__attribute__((aligned(16))) uint8_t {sym}[16] = {{0}};")
            continue
        sec = pe.section(rva)
        if sec is None:
            lines.append(f"__attribute__((aligned(16))) uint8_t {sym}[{span_bytes}] = {{0}};")
            continue
        sec_off = rva - sec["rva"]
        raw_avail = max(0, sec["raw"] - sec_off)
        n = min(span_bytes, max(16, raw_avail)) if raw_avail > 0 else span_bytes
        if raw_avail > 0:
            file_off = sec["file"] + sec_off
            chunk = bytes(pe.b[file_off : file_off + min(n, raw_avail)])
            if len(chunk) < n:
                chunk += b"\x00" * (n - len(chunk))
            hex_bytes = ",".join(f"0x{b:02x}" for b in chunk)
            lines.append(f"__attribute__((aligned(16))) uint8_t {sym}[{n}] = {{{hex_bytes}}};")
        else:
            lines.append(f"__attribute__((aligned(16))) uint8_t {sym}[{n}] = {{0}};")
    return "\n".join(lines) + "\n"


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe", type=Path, required=True, help="local PE32+ executable")
    p.add_argument("--manifest", type=Path, required=True, help="private manifest.json from lifter")
    p.add_argument("--out", type=Path, required=True, help="output private .c file")
    p.add_argument("--span", type=int, default=64, help="bytes per symbol backing slot (default 64)")
    args = p.parse_args()

    pe = PE(args.exe)
    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    rvas: Set[int] = set()
    for fn in manifest.get("functions", []):
        for r in fn.get("data_rvas", []):
            rvas.add(int(r, 16))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(emit_globals_c(pe, rvas, span_bytes=args.span), encoding="utf-8")
    print(f"EMITTED {len(rvas)} PE-backed globals -> {args.out}")


if __name__ == "__main__":
    main()
