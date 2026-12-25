#!/usr/bin/env python3
"""Own generated fixture QA; redirects are scoped to the snapshot TU only."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

NAME = "gx-fixture-snapshot.bin"
CASES = {
    "exact": 513, "maximum": 65536, "one": 1, "missing": None,
    "short": 512, "empty": 0, "long": 514, "maximum-long": 65537,
    "content": 513, "short-report": 513,
    "no-eof": 513, "read-error": 513, "close-error": 513,
    "close-after-content": 513, "alloc-error": 513,
    "arguments": None, "overlap": 513,
}


def pattern(n):
    return bytearray(((i * 37 + (i >> 4)) ^ 0xa5) & 255 for i in range(n))


def inventory(folder):
    return sorted((entry.name, len(data), hashlib.sha256(data).hexdigest())
                  for entry in folder.iterdir()
                  for data in (entry.read_bytes(),))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--sanitizers", action="store_true")
    parser.add_argument("--no-leak-check", action="store_true",
                        help="disable LeakSanitizer only on incompatible hosts")
    args = parser.parse_args()
    if args.no_leak_check and not args.sanitizers:
        parser.error("--no-leak-check requires --sanitizers")
    source = Path(__file__).resolve().parent
    profiles = [("normal", ["-O2"])]
    if args.sanitizers:
        profiles.append(("asan-ubsan", [
            "-O1", "-g", "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer", "-fno-pie", "-no-pie",
        ]))
    with tempfile.TemporaryDirectory(prefix="gx-fixture-qa-") as tmp:
        work = Path(tmp)
        for label, flags in profiles:
            binary = work / ("qa-" + label)
            compile_flags = [
                args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-pedantic", "-fno-builtin", *flags,
            ]
            core_obj = work / ("core-" + label + ".o")
            qa_obj = work / ("qa-" + label + ".o")
            # Only the actual snapshot translation unit sees QA redirections.
            # Both TUs and the final link use the same sanitizer profile.
            subprocess.run([
                *compile_flags, "-DGX_FS_QA_REDIRECT",
                "-include", str(source / "qa_fixture_redirect.h"),
                "-c", str(source / "gx_fixture_snapshot.c"), "-o", str(core_obj),
            ], check=True, timeout=60)
            subprocess.run([
                *compile_flags, "-c", str(source / "qa_fixture_snapshot.c"),
                "-o", str(qa_obj),
            ], check=True, timeout=60)
            subprocess.run([
                args.cc, *flags, str(core_obj), str(qa_obj), "-o", str(binary),
            ], check=True, timeout=60)
            for case, n in CASES.items():
                folder = work / (label + "-" + case)
                folder.mkdir()
                if n is not None:
                    data = pattern(n)
                    if case in ("content", "close-after-content"):
                        data[n // 2] ^= 0x80
                    (folder / NAME).write_bytes(data)
                before = inventory(folder)
                env = dict(os.environ)
                if label == "asan-ubsan":
                    env["ASAN_OPTIONS"] = ("abort_on_error=1:detect_leaks="
                                           + ("0" if args.no_leak_check else "1"))
                    env["UBSAN_OPTIONS"] = "halt_on_error=1"
                result = subprocess.run([str(binary), case], cwd=folder,
                                        env=env, capture_output=True,
                                        text=True, timeout=10)
                if result.returncode or result.stderr or not result.stdout.startswith("PASS " + case + " "):
                    raise RuntimeError(f"{label}/{case}: {result.returncode}\n"
                                       f"{result.stdout}{result.stderr}")
                if inventory(folder) != before:
                    raise RuntimeError(f"{label}/{case}: fixture changed")
                print(f"{label}: {result.stdout.strip()}")
        print(f"FIXTURE SNAPSHOT PASS profiles={len(profiles)} cases={len(CASES)}"
              " inputs unchanged"
              + (" leak-check=disabled" if args.no_leak_check else ""))


if __name__ == "__main__":
    main()
