#!/usr/bin/env python3
"""End-to-end host verification for the generic AMD64 -> LLVM IR lifter.

Compiles synthetic AMD64 machine code through the lifter, verifies with LLVM,
compiles to a native host executable via clang, and checks exact CPU state results.
Zero game code or assets.
"""
from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from lifter.ir_lifter import FunctionLifter, build_module_ir


def main() -> None:
    clang = shutil.which("clang")
    opt = shutil.which("opt")
    if not clang or not opt:
        raise SystemExit("clang and opt must be on PATH")

    # Synthetic AMD64 function 1 (0x1000):
    #   push rbp
    #   mov rbp, rsp
    #   sub rsp, 0x20
    #   mov rax, [rip+disp -> g_rva_2000]
    #   mov rbx, 0x2B992DDFA232
    #   cmp rax, rbx
    #   jne .done
    #   xor rax, rcx
    #   not rax
    #   mov rdx, 0xFFFFFFFFFFFF
    #   and rax, rdx
    #   mov [rip+disp -> g_rva_2000], rax
    # .done:
    #   add rsp, 0x20
    #   pop rbp
    #   ret
    #
    # Hand-encoded tiny clean test:
    #   0: 48 8b 05 f9 0f 00 00    mov rax, [rip+0xff9]  ; rva 0x2000
    #   7: 48 39 c8                cmp rax, rcx
    #   a: 75 0b                   jne +11 -> 0x17
    #   c: 48 31 d0                xor rax, rdx
    #   f: 48 f7 d0                not rax
    #  12: 48 89 05 e7 0f 00 00    mov [rip+0xfe7], rax  ; rva 0x2000
    #  19: c3                      ret
    code1 = bytes.fromhex(
        "488b05f90f0000"
        "4839c8"
        "750c"
        "4831d0"
        "48f7d0"
        "488905e70f0000"
        "c3"
    )
    # Synthetic AMD64 function 2 (0x1100): stack frame + local + IAT call + cmove
    #   0: 55                      push rbp
    #   1: 48 89 e5                mov rbp, rsp
    #   4: 48 83 ec 20             sub rsp, 0x20
    #   8: 48 c7 45 f8 05 00 00 00 mov qword ptr [rbp-8], 5
    #  10: ff 15 ea 0f 00 00       call qword ptr [rip+0xfea] ; IAT 0x2100
    #  16: 48 03 45 f8             add rax, [rbp-8]
    #  1a: 48 83 f8 10             cmp rax, 16
    #  1e: 48 0f 44 c1             cmove rax, rcx
    #  22: 48 83 c4 20             add rsp, 0x20
    #  26: 5d                      pop rbp
    #  27: c3                      ret
    code2 = bytes.fromhex(
        "55"
        "4889e5"
        "4883ec20"
        "48c745f805000000"
        "ff15ea0f0000"
        "480345f8"
        "4883f810"
        "480f44c1"
        "4883c420"
        "5d"
        "c3"
    )

    # Function 3 (0x1200): tail-jump IAT thunk: jmp qword ptr [rip+0xefa] -> IAT 0x2100
    code3 = bytes.fromhex("ff25fa0e0000")
    # Function 4 (0x1300): sub rsp,0x20; call 0x1200; add rsp,0x20; ret
    code4 = bytes.fromhex("4883ec20" "e8f7feffff" "4883c420" "c3")

    lifter = FunctionLifter(
        image_base=0x140000000,
        iat_map={0x2100: "TEST.dll!GetMagic"},
    )
    f1 = lifter.lift(code1, 0x1000)
    f2 = lifter.lift(code2, 0x1100)
    assert not f1.unsupported, f1.unsupported
    assert not f2.unsupported, f2.unsupported
    f3 = lifter.lift(code3, 0x1200, name="fn_1200")
    f4 = lifter.lift(code4, 0x1300, name="fn_1300")
    assert not f3.unsupported, f3.unsupported
    assert not f4.unsupported, f4.unsupported

    # Emit host target triple
    triple = subprocess.check_output([clang, "-dumpmachine"], text=True).strip()
    ll_text = build_module_ir([f1, f2, f3, f4], target_triple=triple)

    harness_c = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct {
    uint64_t r[16];
    uint8_t zf, sf, cf, of;
} GateCpu;

uint64_t g_rva_2000 = 0x1122334455667788ULL;
extern void fn_1000(GateCpu *cpu);
extern void fn_1100(GateCpu *cpu);
extern void fn_1200(GateCpu *cpu);
extern void fn_1300(GateCpu *cpu);

uint64_t g_magic_rsp, g_magic_stackarg;
void iat_TEST_dll_GetMagic(GateCpu *cpu) {
    g_magic_rsp = cpu->r[4];
    g_magic_stackarg = *(const uint64_t *)(uintptr_t)(cpu->r[4] + 0x28);
    cpu->r[0] = 11ULL; /* 11 + 5 == 16 triggers cmove rax, rcx */
}

int main(void) {
    uint8_t stack[4096];
    memset(stack, 0, sizeof(stack));

    /* Test 1a: cmp match -> xor, not, store */
    GateCpu cpu;
    memset(&cpu, 0, sizeof(cpu));
    cpu.r[4] = (uint64_t)(uintptr_t)(stack + sizeof(stack) - 16);
    cpu.r[1] = 0x1122334455667788ULL; /* rcx */
    cpu.r[2] = 0x00000000000000FFULL; /* rdx */
    fn_1000(&cpu);
    uint64_t expect = ~(0x1122334455667788ULL ^ 0xFFULL);
    if (g_rva_2000 != expect || cpu.r[0] != expect) {
        fprintf(stderr, "FAIL t1a: got %llx / %llx expect %llx\n",
                (unsigned long long)g_rva_2000, (unsigned long long)cpu.r[0], (unsigned long long)expect);
        return 1;
    }

    /* Test 1b: cmp mismatch -> skip store */
    g_rva_2000 = 42ULL;
    memset(&cpu, 0, sizeof(cpu));
    cpu.r[4] = (uint64_t)(uintptr_t)(stack + sizeof(stack) - 16);
    cpu.r[1] = 99ULL;
    fn_1000(&cpu);
    if (g_rva_2000 != 42ULL) {
        fprintf(stderr, "FAIL t1b: mutated global %llu\n", (unsigned long long)g_rva_2000);
        return 2;
    }

    /* Test 2: stack frame + local + IAT call + add + cmp + cmove */
    memset(&cpu, 0, sizeof(cpu));
    uint64_t sp0 = (uint64_t)(uintptr_t)(stack + sizeof(stack) - 16);
    cpu.r[4] = sp0;
    cpu.r[1] = 0xCAFEBABEULL; /* rcx */
    cpu.r[5] = 0x1122334455667788ULL; /* rbp: saved at [sp0-8] */
    fn_1100(&cpu);
    /* Direct IAT call must expose callee-entry RSP and stack arg at +0x28. */
    if (g_magic_rsp != sp0 - 0x30 || g_magic_stackarg != 0x1122334455667788ULL) {
        fprintf(stderr, "FAIL t2: iat rsp=%llx arg=%llx\n",
                (unsigned long long)g_magic_rsp, (unsigned long long)g_magic_stackarg);
        return 6;
    }
    if (cpu.r[0] != 0xCAFEBABEULL) {
        fprintf(stderr, "FAIL t2: rax=%llx\n", (unsigned long long)cpu.r[0]);
        return 3;
    }
    if (cpu.r[4] != sp0 + 8) {
        fprintf(stderr, "FAIL t2: rsp unbalanced (%llx vs %llx)\n",
                (unsigned long long)cpu.r[4], (unsigned long long)(sp0 + 8));
        return 4;
    }

    /* Test 3: call IAT tail-jump thunk must return RSP-balanced */
    memset(&cpu, 0, sizeof(cpu));
    cpu.r[4] = sp0;
    fn_1300(&cpu);
    if (g_magic_rsp != sp0 - 0x28) {
        fprintf(stderr, "FAIL t3: iat rsp=%llx expect %llx\n",
                (unsigned long long)g_magic_rsp, (unsigned long long)(sp0 - 0x28));
        return 7;
    }
    if (cpu.r[0] != 11ULL || cpu.r[4] != sp0 + 8) {
        fprintf(stderr, "FAIL t3: rax=%llx rsp=%llx expect sp0+8=%llx\n",
                (unsigned long long)cpu.r[0], (unsigned long long)cpu.r[4],
                (unsigned long long)(sp0 + 8));
        return 5;
    }

    printf("LIFTER PASS: multi-block CFG, flags, globals, stack frame, IAT call, thunk stack balance, cmove verified\n");
    return 0;
}
"""
    with tempfile.TemporaryDirectory() as td:
        ll = Path(td) / "test.ll"
        opt_ll = Path(td) / "test_opt.ll"
        cfile = Path(td) / "harness.c"
        exe = Path(td) / "test_lifter.exe"
        ll.write_text(ll_text, encoding="utf-8")
        cfile.write_text(harness_c, encoding="utf-8")

        subprocess.run([opt, "-passes=verify,mem2reg", "-S", str(ll), "-o", str(opt_ll)], check=True)
        subprocess.run([clang, "-O2", str(opt_ll), str(cfile), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
