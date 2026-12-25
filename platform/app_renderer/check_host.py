#!/usr/bin/env python3
"""Host-only actual portable app/input/audio/scene integration QA.
Renderer provider is explicitly SYNTHETIC. No SDK, device, window or GPU.
Also compile the direct public renderer binder, requiring exactly its 8
unresolved public API edges (no fake definitions/link).
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

MODULE = Path(__file__).resolve().parent
PLATFORM = MODULE.parent

def require(ok, message):
    if not ok:
        raise SystemExit(message)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out",type=Path,required=True,help="fresh output directory")
    parser.add_argument("--sanitize",action="store_true")
    parser.add_argument("--no-leak-check",action="store_true",help="only when LSan unsupported by local environment")
    args=parser.parse_args()
    require(args.sanitize or not args.no_leak_check,"--no-leak-check requires --sanitize")
    cc=os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc")
    nm=os.environ.get("NM") or shutil.which("nm")
    require(cc and nm,"C11 host compiler and nm required (CC/NM optional)")
    inc=["-I"+str(PLATFORM/n) for n in ("app","input","audio","save","renderer")]
    src=[PLATFORM/n for n in ("app/gx_app.c","input/gx_input.c","audio/gx_audio.c","renderer/gx_render_contract.c")]
    src += [MODULE/n for n in ("gx_app_renderer.c","qa_integration.c")]
    require(all(f.is_file() for f in src),"Missing public project sources")
    out=args.out.resolve()
    require(not out.exists(),"Use a fresh output directory")
    out.mkdir(parents=True);(out/"tmp").mkdir()
    env=dict(os.environ,TMP=str(out/"tmp"),TEMP=str(out/"tmp"),TMPDIR=str(out/"tmp"))
    def run(argv,capture=False):
        return subprocess.run([str(v) for v in argv],cwd=out,env=env,check=True,
             stdout=subprocess.PIPE if capture else None).stdout
    common=["-std=c11","-Wall","-Wextra","-Werror","-pedantic",*inc]
    ext=".exe" if os.name=="nt" else ""
    q=out/("qa"+ext); run([cc,*common,"-O2",*src,"-lm","-o",q]);run([q])
    if args.sanitize:
        q=out/("qa-san"+ext)
        run([cc,*common,"-O1","-g","-fsanitize=address,undefined","-fno-omit-frame-pointer",*src,"-lm","-o",q])
        env["ASAN_OPTIONS"]="halt_on_error=1"+(":detect_leaks=0" if args.no_leak_check else "")
        env["UBSAN_OPTIONS"]="halt_on_error=1";run([q])
    binder=out/"public-bind.o";run([cc,*common,"-O2","-c",MODULE/"gx_ar_public_renderer.c","-o",binder])
    undefined={line.split()[-1] for line in run([nm,"-u",binder],True).decode().splitlines() if line.strip()}
    expected={"gx_render_open","gx_render_submit","gx_render_poll","gx_render_present",
              "gx_render_retire_begin","gx_render_retire_poll","gx_render_close","gx_render_get_snapshot"}
    require(undefined==expected,"Direct binder has unexpected unresolved symbols: "+repr(sorted(undefined)))
    print("PUBLIC BINDER compile-only: exact eight real renderer ABI references; not linked to any GPU backend.")

if __name__=="__main__":
    main()
