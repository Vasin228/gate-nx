#!/usr/bin/env python3
"""Build the standalone project-owned surface diagnostic; never deploy or run."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess

ROOT = Path(__file__).resolve().parent
TITLE = "GATE-nx Surface (NOT GAME)"
AUTHOR = "GATE-nx"
VERSION = "0.1.0"
# Exact compiler outputs of the two project-authored GLSL files. The verified
# UAM 1.1.0 source commit is documented in README.md; drift refuses.
PINS = {
    "vert": (
        "da8a614f2a15d93e3ee29f6f158832d9ef71fe8c22381dcd73ce4309afda946d",
        "88741430d202f7e1270ef12bcbc2fd4e081fb7a18e927203cae962dfda1eb1d4",
        0,
    ),
    "frag": (
        "877ce1da734433584fff963641bc17404b65f26f8ef6c20007c682977a5cd123",
        "aba7bd6f1b74ab302ef81e4e1090e59d1df797b277a16ca14cdb89e209bf32e0",
        1,
    ),
}

def sha(data):
    return hashlib.sha256(data).hexdigest()

def require(ok, message):
    if not ok:
        raise SystemExit(message)

def exe(folder, name):
    return folder / (name + (".exe" if os.name == "nt" else ""))

def run(args, cwd, env, capture=False):
    return subprocess.run(
        [str(x) for x in args], cwd=cwd, env=env, check=True,
        stdout=subprocess.PIPE if capture else None,
    ).stdout

def shader_pair(out, env, prebuilt):
    shader_dir = ROOT / "shaders"
    own = {}
    uam = None
    if prebuilt is None:
        uam = os.environ.get("UAM") or shutil.which("uam")
        require(uam, "Set UAM to the official UAM compiler or supply exact project-owned generated shader outputs.")
    for st, (source_hash, binary_hash, program_type) in PINS.items():
        # Canonical LF input even if a Windows Git checkout uses CRLF.
        source = (shader_dir / ("own." + st)).read_bytes().replace(b"\r\n", b"\n")
        require(sha(source) == source_hash, "Unexpected project GLSL bytes: " + st)
        glsl = out / ("own." + st)
        glsl.write_bytes(source)
        target = out / ("own-" + st + ".dksh")
        if prebuilt is None:
            run([uam, "-s", st, "-o", target, glsl], out, env)
            data = target.read_bytes()
        else:
            data = (prebuilt / target.name).read_bytes()
        require(len(data) == 768 and sha(data) == binary_hash,
                "Shader compiler/output drift: " + st + " (expected exact project-owned DKSH).")
        require(struct.unpack_from("<6I", data) == (0x48534B44, 24, 256, 512, 24, 1)
                and struct.unpack_from("<3I", data, 24) == (program_type, 48, 8 if st == 'vert' else 6),
                "Unexpected DKSH control layout: " + st)
        if prebuilt is not None:
            target.write_bytes(data)
        own[st] = data
    lines = ["#ifndef GX_SURFACE_SHADERS_H", "#define GX_SURFACE_SHADERS_H", "#include <stdint.h>"]
    for st, b in own.items():
        lines.append("_Alignas(256) static const uint8_t own_" + st + "[768]={")
        for i in range(0, len(b), 16):
            lines.append("    " + ",".join("0x%02x" % x for x in b[i:i+16]) + ",")
        lines.append("};")
        print(st, "DKSH", sha(b))
    lines.append("#endif")
    (out / "gx_surface_shaders.h").write_bytes(("\n".join(lines) + "\n").encode())

def package(out, env):
    devkitpro = os.environ.get("DEVKITPRO")
    require(devkitpro, "Set DEVKITPRO to an existing official devkitPro installation.")
    sdk = Path(devkitpro).resolve()
    a64 = Path(os.environ.get("DEVKITA64", str(sdk / "devkitA64"))).resolve()
    nx = sdk / "libnx"
    deko_include = Path(os.environ.get("DEKO3D_INCLUDE", str(nx / "include"))).resolve()
    deko_lib = Path(os.environ.get("DEKO3D_LIB", str(nx / "lib" / "libdeko3d.a"))).resolve()
    gcc = exe(a64 / "bin", "aarch64-none-elf-gcc")
    cxx = exe(a64 / "bin", "aarch64-none-elf-g++")
    nm = exe(a64 / "bin", "aarch64-none-elf-nm")
    nacptool = exe(sdk / "tools" / "bin", "nacptool")
    elf2nro = exe(sdk / "tools" / "bin", "elf2nro")
    specs = nx / "switch.specs"
    for q in (gcc, cxx, nm, nacptool, elf2nro, specs, deko_include / "deko3d.h", deko_lib, nx / "lib" / "libnx.a"):
        require(q.is_file(), "Missing required official tool or library: " + str(q))
    env.update(DEVKITPRO=sdk.as_posix(), DEVKITA64=a64.as_posix())
    arch = ["-march=armv8-a", "-mtune=cortex-a57", "-mno-outline-atomics", "-mtp=soft",
            "-fPIC", "-ftls-model=local-exec", "-ffixed-x18"]
    obj = out / "ordinary_surface.o"
    elf = out / "gate-nx-own-surface-NOT-GAME.elf"
    nacp = out / "control.nacp"
    nro = out / "gate-nx-own-surface-NOT-GAME.nro"
    run([gcc, *arch, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
         "-ffunction-sections", "-fdata-sections", "-D__SWITCH__",
         "-I" + str(nx / "include"), "-I" + str(deko_include), "-I" + str(out),
         "-c", ROOT / "ordinary_surface.c", "-o", obj], out, env)
    run([cxx, *arch, "-specs=" + str(specs),
         "-Wl,--no-relax,--gc-sections,--no-undefined", obj, deko_lib,
         "-L" + str(nx / "lib"), "-lnx", "-o", elf], out, env)
    require(not run([nm, "-u", elf], out, env, capture=True).strip(), "ELF has unresolved symbols.")
    run([nacptool, "--create", TITLE, AUTHOR, VERSION, nacp], out, env)
    run([elf2nro, elf, nro, "--nacp=" + str(nacp)], out, env)
    b = nro.read_bytes()
    require(len(b) >= 128 and b[16:20] == b"NRO0", "Malformed NRO.")
    total = struct.unpack_from("<I", b, 24)[0]
    require(total >= 128 and total + 56 <= len(b) and b[total:total+4] == b"ASET",
            "Missing expected NRO assets header.")
    version, io, iz, no, nz, ro, rz = struct.unpack_from("<I6Q", b, total+4)
    require(version == 0 and iz == rz == 0 and no == 56 and nz == 0x4000
            and total+no+nz == len(b) and b[total+no:total+no+nz] == nacp.read_bytes(),
            "Unexpected NRO assets.")
    print("OFFLINE diagnostic only:", nro, len(b), "bytes", sha(b))

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="fresh build output directory")
    parser.add_argument("--shaders-only", action="store_true", help="generate and verify only own DKSH/header")
    parser.add_argument("--shader-input-dir", type=Path, help="optional exact verified project-owned UAM outputs")
    args = parser.parse_args()
    out = args.out.resolve()
    require(not out.exists(), "Use a fresh output directory; no existing files are overwritten.")
    out.mkdir(parents=True)
    (out / "tmp").mkdir()
    env = dict(os.environ)
    env.update(TMP=str(out / "tmp"), TEMP=str(out / "tmp"), TMPDIR=str(out / "tmp"),
               XDG_CACHE_HOME=str(out / "tmp"), MESA_SHADER_CACHE_DISABLE="true")
    prebuilt = args.shader_input_dir.resolve() if args.shader_input_dir else None
    shader_pair(out, env, prebuilt)
    if not args.shaders_only:
        package(out, env)

if __name__ == "__main__":
    main()
