#!/usr/bin/env python3
"""Stock devkitPro offline native-link recipe for the actual app/renderer adapters.
No NRO packaging, deployment or execution; this recipe requires installed
official libnx/deko3d/devkitA64/UAM, not stubs.
"""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys

MODULE=Path(__file__).resolve().parent
PLATFORM=MODULE.parent
TITLE="GATE-nx AppRenderer (NOT GAME)"
AUTHOR="GATE-nx"
VERSION="0.1.0"

def require(ok,msg):
    if not ok: raise SystemExit(msg)
def exe(folder,name):
    return folder/(name+(".exe" if os.name=="nt" else ""))

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out",type=Path,required=True,help="fresh link output directory")
    p.add_argument("--shader-input-dir",type=Path,help="exact project-owned DKSH outputs accepted by renderer/build.py")
    p.add_argument("--package-nro",action="store_true",help="also package linked ELF as an offline diagnostic NRO (not deployed or run)")
    a=p.parse_args()
    devkit=os.environ.get("DEVKITPRO")
    require(devkit,"Missing installed official DEVKITPRO; native link refused before creating output.")
    sdk=Path(devkit).resolve()
    a64=Path(os.environ.get("DEVKITA64",str(sdk/"devkitA64"))).resolve()
    nx=sdk/"libnx";specs=nx/"switch.specs"
    di=Path(os.environ.get("DEKO3D_INCLUDE",str(nx/"include"))).resolve()
    dl=Path(os.environ.get("DEKO3D_LIB",str(nx/"lib"/"libdeko3d.a"))).resolve()
    gcc=exe(a64/"bin","aarch64-none-elf-gcc");cxx=exe(a64/"bin","aarch64-none-elf-g++");nm=exe(a64/"bin","aarch64-none-elf-nm")
    nacptool=exe(sdk/"tools"/"bin","nacptool");elf2nro=exe(sdk/"tools"/"bin","elf2nro")
    prereqs=[gcc,cxx,nm,specs,nx/"include"/"switch.h",nx/"lib"/"libnx.a",di/"deko3d.h",dl]
    if a.package_nro:prereqs+=[nacptool,elf2nro]
    for f in prereqs:
        require(f.is_file(),"Missing installed official prerequisite: "+str(f))
    src=[PLATFORM/n for n in ("app/gx_app.c","input/gx_input.c","input/gx_input_nx.c",
       "audio/gx_audio.c","audio/gx_audio_nx.c","renderer/gx_render_contract.c","renderer/gx_renderer_nx.c")]
    src += [MODULE/n for n in ("gx_app_renderer.c","gx_ar_public_renderer.c","gx_app_renderer_nx.c","own_consumer_nx.c")]
    shader_builder=PLATFORM/"renderer"/"build.py"
    require(shader_builder.is_file() and all(q.is_file() for q in src),"Missing public project sources")
    out=a.out.resolve()
    require(not out.exists(),"Use a fresh output directory")
    out.mkdir(parents=True);(out/"tmp").mkdir()
    env=dict(os.environ,DEVKITPRO=sdk.as_posix(),DEVKITA64=a64.as_posix(),TMP=str(out/"tmp"),TEMP=str(out/"tmp"),TMPDIR=str(out/"tmp"))
    def run(argv,capture=False):
        return subprocess.run([str(v) for v in argv],cwd=out,env=env,check=True,
             stdout=subprocess.PIPE if capture else None).stdout
    shader=out/"own-shaders"
    cmd=[sys.executable,"-B",shader_builder,"--out",shader,"--shaders-only"]
    if a.shader_input_dir is not None:cmd+=["--shader-input-dir",a.shader_input_dir.resolve()]
    run(cmd)
    require((shader/"gx_surface_shaders.h").is_file(),"Missing verified own shader output")
    inc=["-I"+str(PLATFORM/n) for n in ("app","input","audio","save","renderer")]
    inc+=["-I"+str(MODULE),"-I"+str(di),"-I"+str(nx/"include"),"-I"+str(shader)]
    arch=["-march=armv8-a","-mtune=cortex-a57","-mno-outline-atomics","-mtp=soft","-fPIC","-ftls-model=local-exec","-ffixed-x18"]
    flags=[*arch,"-std=c11","-O2","-Wall","-Wextra","-Werror","-ffunction-sections","-fdata-sections","-D__SWITCH__",*inc]
    obj=[]
    for i,s in enumerate(src):
        q=out/("%02d-%s.o"%(i,s.stem));run([gcc,*flags,"-c",s,"-o",q]);obj.append(q)
    elf=out/"gx-app-renderer-own-consumer-link-only.elf"
    run([cxx,*arch,"-specs="+str(specs),"-Wl,--no-relax,--gc-sections,--no-undefined",*obj,dl,"-L"+str(nx/"lib"),"-lnx","-o",elf])
    require(not run([nm,"-u",elf],True).strip(),"ELF has unresolved symbols")
    print("LINK ONLY:",elf.name,elf.stat().st_size,hashlib.sha256(elf.read_bytes()).hexdigest())
    if a.package_nro:
        nacp=out/"control.nacp"
        nro=out/"gate-nx-own-app-renderer-NOT-GAME.nro"
        run([nacptool,"--create",TITLE,AUTHOR,VERSION,nacp])
        run([elf2nro,elf,nro,"--nacp="+str(nacp)])
        b=nro.read_bytes()
        require(len(b)>=128 and b[16:20]==b"NRO0","Malformed NRO.")
        total=struct.unpack_from("<I",b,24)[0]
        require(total>=128 and total+56<=len(b) and b[total:total+4]==b"ASET","Missing expected NRO assets header.")
        ver,io,iz,no,nz,ro,rz=struct.unpack_from("<I6Q",b,total+4)
        require(ver==0 and iz==rz==0 and no==56 and nz==0x4000 and total+no+nz==len(b)
                and b[total+no:total+no+nz]==nacp.read_bytes(),"Unexpected NRO assets.")
        print("OFFLINE NRO:",nro.name,len(b),hashlib.sha256(b).hexdigest())

if __name__=="__main__":
    main()
