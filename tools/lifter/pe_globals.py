#!/usr/bin/env python3
"""Generic PE32+ runtime image backing emitter for lifted AArch64/host closures.

Replaces the old isolated 64-byte `g_rva_*` slots with a real PE virtual image:

  * Reserves `SizeOfImage` bytes of zeroed storage as `__gate_pe_image` in `.bss`
    (NOBITS: no file bloat in the ELF/NRO).
  * Defines every referenced `g_rva_<rva>` symbol as an alias into that image at
    its exact PE RVA (`__gate_pe_image + rva`), preserving all relative layout.
  * Copies the PE headers plus all non-executable data sections (except
    `.pdata`/`.reloc`) from the user's local PE at runtime (`gate_pe_image_init`)
    and applies the PE DIR64 base relocations with delta
    `__gate_pe_image - ImageBase`, so every embedded pointer becomes a valid
    address inside the mapped image (and code pointers become exact dispatch
    keys `__gate_pe_image + code_rva`).

Zero game bytes are stored in this tool; all generated artifacts are written to
a caller-provided private (gitignored) directory.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Set, Tuple

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from formats import PE

# IMAGE_SCN_MEM_EXECUTE
_SCN_MEM_EXECUTE = 0x20000000
# Sections never read as data by lifted code (exception/unwind + loader data).
_DEFAULT_SKIP_SECTIONS = {".pdata", ".reloc"}


def _section_size(s: dict) -> int:
    """Bytes of a copied section that belong to the PE virtual layout."""
    vsize = s["virtual"] or s["raw"]
    return min(s["raw"], vsize)


def collect_image_chunks(
    pe: PE, skip_sections: Set[str] | None = None
) -> List[Dict[str, int]]:
    """Return ordered raw chunks `{rva, file_off, size}` to copy into the image."""
    skip = _DEFAULT_SKIP_SECTIONS if skip_sections is None else skip_sections
    chunks: List[Dict[str, int]] = []

    # PE headers start at RVA 0 / file offset 0.
    nt = struct.unpack_from("<I", pe.b, 0x3C)[0]
    size_of_headers = struct.unpack_from("<I", pe.b, nt + 24 + 60)[0]
    if size_of_headers > 0:
        chunks.append({"rva": 0, "file_off": 0, "size": size_of_headers})

    for s in pe.sections:
        if s["flags"] & _SCN_MEM_EXECUTE:
            continue
        if s["name"] in skip:
            continue
        if s["raw"] == 0:
            continue
        size = _section_size(s)
        if size <= 0:
            continue
        chunks.append({"rva": s["rva"], "file_off": s["file"], "size": size})

    chunks.sort(key=lambda c: c["rva"])
    # Sanity: chunks must be strictly disjoint and inside SizeOfImage.
    for i, c in enumerate(chunks):
        if c["rva"] + c["size"] > pe.size:
            raise SystemExit(f"chunk 0x{c['rva']:x}+0x{c['size']:x} exceeds SizeOfImage")
        if i and chunks[i - 1]["rva"] + chunks[i - 1]["size"] > c["rva"]:
            raise SystemExit("overlapping PE image chunks")
    return chunks


def collect_tls_template(pe: PE) -> Optional[Tuple[int, int, int]]:
    """Return `(raw_rva, raw_size, total_size)` of the PE TLS template, if any."""
    if len(pe.dd) <= 9:
        return None
    dir_rva, dir_size = pe.dd[9]
    if not dir_rva or dir_size < 40:
        return None
    off = pe.off(dir_rva, 40)
    start_raw, end_raw, _index, _callbacks, zero_fill, _chars = struct.unpack_from(
        "<QQQQII", pe.b, off
    )
    if end_raw <= start_raw:
        return None
    raw_rva = start_raw - pe.base
    raw_size = end_raw - start_raw
    if raw_rva < 0 or raw_rva + raw_size > pe.size:
        raise SystemExit("PE TLS template escapes SizeOfImage")
    # Ensure the template is inside copied non-executable image chunks.
    chunks = collect_image_chunks(pe)
    if not any(c["rva"] <= raw_rva and raw_rva + raw_size <= c["rva"] + c["size"] for c in chunks):
        raise SystemExit("PE TLS template is outside copied image chunks")
    return raw_rva, raw_size, raw_size + zero_fill


def collect_image_relocs(pe: PE, chunks: Sequence[Dict[str, int]]) -> List[int]:
    """Return sorted DIR64 relocation slot RVAs that fall inside copied chunks."""
    ranges = sorted((c["rva"], c["rva"] + c["size"]) for c in chunks)
    starts = [r[0] for r in ranges]
    import bisect

    out: List[int] = []
    for rva, rtype in pe.relocs():
        if rtype != 10:  # IMAGE_REL_BASED_DIR64
            continue
        i = bisect.bisect_right(starts, rva) - 1
        if i < 0:
            continue
        s, e = ranges[i]
        if s <= rva and rva + 8 <= e:
            out.append(rva)
    out.sort()
    return out


def _blob_and_chunks(pe: PE, chunks: Sequence[Dict[str, int]]) -> Tuple[bytearray, List[Tuple[int, int, int]]]:
    """Concatenate raw chunk bytes; return (blob, [(rva, src_off, size)])."""
    blob = bytearray()
    meta: List[Tuple[int, int, int]] = []
    for c in chunks:
        src = bytes(pe.b[c["file_off"] : c["file_off"] + c["size"]])
        if len(src) != c["size"]:
            raise SystemExit(f"short PE read at file offset 0x{c['file_off']:x}")
        meta.append((c["rva"], len(blob), c["size"]))
        blob += src
    return blob, meta


def emit_image_asm(
    pe: PE,
    symbols: Iterable[int],
    blob_name: str,
    reloc_bin_name: str,
    reloc_count: int,
) -> str:
    """Emit assembly reserving the PE virtual image and defining `g_rva_*` aliases."""
    lines: List[str] = [
        "/* Auto-generated private PE virtual-image backing. Do NOT commit to Git. */",
        ".section .bss",
        ".balign 4096",
        ".globl __gate_pe_image",
        ".globl __gate_pe_image_end",
        "__gate_pe_image:",
        f"    .space 0x{pe.size:x}",
        "__gate_pe_image_end:",
        "",
        ".section .rodata",
        ".balign 16",
        ".globl __gate_pe_raw_blob",
        "__gate_pe_raw_blob:",
        f'    .incbin "{blob_name}"',
        ".balign 4",
        ".globl __gate_pe_reloc_table",
        "__gate_pe_reloc_table:",
    ]
    if reloc_count > 0:
        lines.append(f'    .incbin "{reloc_bin_name}"')
    else:
        lines.append("    .long 0")
    lines.append("")
    lines.append("/* Exact RVA aliases into the mapped PE image. */")
    for rva in sorted(set(symbols)):
        lines.append(f".globl g_rva_{rva:x}")
        lines.append(f".set g_rva_{rva:x}, __gate_pe_image + 0x{rva:x}")
    return "\n".join(lines) + "\n"


def emit_init_c(
    pe: PE,
    meta: Sequence[Tuple[int, int, int]],
    reloc_count: int,
    tls: Optional[Tuple[int, int, int]] = None,
) -> str:
    """Emit `gate_pe_image_init()`: copy raw chunks into the image and relocate."""
    lines: List[str] = [
        "/* Auto-generated private PE virtual-image loader. Do NOT commit to Git. */",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "#include <string.h>",
        '#include "gx_win32_compat.h"',
        "",
        "extern uint8_t __gate_pe_image[];",
        "extern const uint8_t __gate_pe_raw_blob[];",
        "extern const uint32_t __gate_pe_reloc_table[];",
        "",
        f"#define GATE_PE_PREFERRED_BASE UINT64_C(0x{pe.base:x})",
        f"#define GATE_PE_IMAGE_SIZE 0x{pe.size:x}u",
        f"#define GATE_PE_RELOC_COUNT {reloc_count}u",
        "",
        "typedef struct gate_pe_chunk {",
        "    uint32_t rva;",
        "    uint32_t src_off;",
        "    uint32_t size;",
        "} gate_pe_chunk;",
        "",
        "static const gate_pe_chunk g_gate_pe_chunks[] = {",
    ]
    for rva, off, size in meta:
        lines.append(f"    {{ 0x{rva:x}u, 0x{off:x}u, 0x{size:x}u }},")
    lines += [
        "};",
        "",
        "void gate_pe_image_init(void) {",
        "    size_t i;",
        "    uint64_t delta;",
        "    for (i = 0; i < sizeof(g_gate_pe_chunks) / sizeof(g_gate_pe_chunks[0]); i++) {",
        "        memcpy(__gate_pe_image + g_gate_pe_chunks[i].rva,",
        "               __gate_pe_raw_blob + g_gate_pe_chunks[i].src_off,",
        "               g_gate_pe_chunks[i].size);",
        "    }",
        "    delta = (uint64_t)(uintptr_t)__gate_pe_image - GATE_PE_PREFERRED_BASE;",
        "    for (i = 0; i < (size_t)GATE_PE_RELOC_COUNT; i++) {",
        "        uint64_t *slot = (uint64_t *)(void *)(__gate_pe_image + __gate_pe_reloc_table[i]);",
        "        *slot = (uint64_t)(*slot + delta);",
        "    }",
        "    gx_win32_set_image_base((uint64_t)(uintptr_t)__gate_pe_image);",
    ]
    if tls is not None:
        raw_rva, raw_size, total_size = tls
        lines.append(
            f"    gx_win32_set_tls_template(__gate_pe_image + 0x{raw_rva:x}u, "
            f"0x{raw_size:x}u, 0x{total_size:x}u);"
        )
    lines.append("}")
    return "\n".join(lines) + "\n"


def write_image_outputs(
    pe: PE,
    rvas: Iterable[int],
    out_dir: Path,
    name: str = "pe_image",
) -> Dict[str, object]:
    """Generate `<name>.s`, `<name>.bin`, `<name>_relocs.bin`, `<name>_init.c`."""
    out_dir.mkdir(parents=True, exist_ok=True)
    chunks = collect_image_chunks(pe)
    relocs = collect_image_relocs(pe, chunks)
    blob, meta = _blob_and_chunks(pe, chunks)
    tls = collect_tls_template(pe)

    blob_name = f"{name}.bin"
    reloc_name = f"{name}_relocs.bin"
    blob_path = out_dir / blob_name
    reloc_path = out_dir / reloc_name
    asm_path = out_dir / f"{name}.s"
    init_path = out_dir / f"{name}_init.c"

    blob_path.write_bytes(bytes(blob))
    reloc_path.write_bytes(b"".join(struct.pack("<I", r) for r in relocs))
    asm_path.write_text(
        emit_image_asm(pe, rvas, blob_name, reloc_name, len(relocs)),
        encoding="utf-8",
    )
    init_path.write_text(emit_init_c(pe, meta, len(relocs), tls), encoding="utf-8")

    return {
        "image_base": f"0x{pe.base:x}",
        "image_size": pe.size,
        "chunks": len(meta),
        "copied_bytes": len(blob),
        "reloc_count": len(relocs),
        "symbol_count": len(set(rvas)),
        "tls_template_rva": f"0x{tls[0]:x}" if tls else None,
        "tls_template_size": tls[1] if tls else None,
        "tls_total_size": tls[2] if tls else None,
        "blob_sha256": hashlib.sha256(bytes(blob)).hexdigest(),
        "asm": str(asm_path),
        "init": str(init_path),
    }


def collect_manifest_rvas(manifest: Dict) -> Set[int]:
    rvas: Set[int] = set()
    funcs = manifest.get("functions")
    if not funcs:
        raise SystemExit("manifest has no per-function data_rvas (use lift_closure.py output)")
    for fn in funcs:
        for r in fn.get("data_rvas", []):
            rvas.add(int(r, 16))
    return rvas


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe", type=Path, required=True, help="local PE32+ executable")
    p.add_argument("--manifest", type=Path, required=True, help="private manifest.json from lift_closure.py")
    p.add_argument("--out-dir", type=Path, required=True, help="private output directory")
    p.add_argument("--name", default="pe_image")
    args = p.parse_args()

    pe = PE(str(args.exe))
    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    rvas = collect_manifest_rvas(manifest)
    summary = write_image_outputs(pe, rvas, args.out_dir, args.name)
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
