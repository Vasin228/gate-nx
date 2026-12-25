#!/usr/bin/env python3
"""Check the portable own scene contract and exact native consumer payload on host.
No Switch SDK, graphics APIs, device or network access.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parent

def require(ok, message):
    if not ok:
        raise SystemExit(message)

def extract(text, start, end):
    require(text.count(start) == text.count(end) == 1, "Consumer scene markers changed; inspect the test before updating.")
    i = text.index(start)
    j = text.index(end)
    require(i < j, "Consumer scene order changed.")
    return text[i:j]

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="fresh host test directory")
    parser.add_argument("--sanitize", action="store_true", help="also run AddressSanitizer and UndefinedBehaviorSanitizer")
    parser.add_argument("--no-leak-check", action="store_true", help="disable LSan only if unsupported by local sandbox")
    args = parser.parse_args()
    require(args.sanitize or not args.no_leak_check, "--no-leak-check applies only with --sanitize")
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc")
    require(cc, "Set CC to a C11 host compiler.")
    out = args.out.resolve()
    require(not out.exists(), "Use a fresh output directory; no existing files are overwritten.")
    out.mkdir(parents=True)
    (out / "tmp").mkdir()
    env = dict(os.environ)
    env.update(TMP=str(out / "tmp"), TEMP=str(out / "tmp"), TMPDIR=str(out / "tmp"))
    consumer = (ROOT / "own_consumer.c").read_text(encoding="utf-8")
    payload = extract(consumer, "static const gx_render_vertex mesh", "static NX_NORETURN void fault")
    payload += extract(consumer, "static void make_scene", "static void finish_frame")
    # Actual source text of consumer's own scene, with no libnx calls,
    # no mock GPU provider and no substitute geometry.
    prefix = "#include \"gx_render_contract.h\"\n#include <assert.h>\n#include <stdio.h>\n"
    suffix = "\nint main(void){\n gx_render_scene s;gx_render_plan p;\n make_scene(&s);\n assert(gx_render_scene_plan(&s,&p)&&gx_render_check_scene(&s)==GX_RENDER_OK);\n assert(p.vertex_bytes==288&&p.index_bytes==18&&p.draw_count==3&&p.texture_width==32&&p.texture_height==48&&p.pitch==128&&p.texture_bytes==6144);\n printf(\"actual native consumer scene contract: %u vertices, %u indices, %u draws, %ux%u RGBA8 bytes=%u pitch=%u\\n\",p.vertex_count,p.index_count,p.draw_count,p.texture_width,p.texture_height,p.texture_bytes,p.pitch);\n return 0;\n}\n"
    generated = out / "qa_native_consumer_scene.c"
    generated.write_bytes((prefix + payload + suffix).encode("utf-8"))
    def run(argv):
        subprocess.run([str(x) for x in argv], cwd=out, env=env, check=True)
    ext = ".exe" if os.name == "nt" else ""
    common = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic", "-I" + str(ROOT)]
    for name, source in [("qa_scene", ROOT / "qa_scene.c"), ("qa_native_consumer_scene", generated)]:
        target = out / (name + ext)
        run([cc, *common, "-O2", ROOT / "gx_render_contract.c", source, "-lm", "-o", target])
        run([target])
        if args.sanitize:
            target = out / (name + "-san" + ext)
            run([cc, *common, "-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                 ROOT / "gx_render_contract.c", source, "-lm", "-o", target])
            env["ASAN_OPTIONS"] = "halt_on_error=1" + (":detect_leaks=0" if args.no_leak_check else "")
            env["UBSAN_OPTIONS"] = "halt_on_error=1"
            run([target])
    print("Host scene contract only PASS; no native runtime was exercised.")
if __name__ == "__main__":
    main()
