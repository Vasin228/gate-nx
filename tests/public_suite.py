"""Run public tests with standard Python and a C++20 compiler on Linux; never installs or downloads anything."""
import argparse, os, shlex, subprocess, sys, tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ubsan", action="store_true", help="run the C++ checks with undefined-behavior diagnostics")
    args = parser.parse_args()
    if sys.version_info < (3, 10) or not sys.platform.startswith("linux"):
        parser.error("Use native Linux with Python 3.10+ and a C++20 compiler for this entry point.")
    runs = [[sys.executable, "-B", "tools/ue54_accept.py"], [sys.executable, "-B", "tests/test_ue54_accept.py"]]
    modules = ("GateNXOfficeInventory","GateNXOfficeCareerBridge","GateNXCareer","GateNXVIntroProgress")
    includes=[q for m in modules for q in ["-I",str(ROOT/"Plugins"/m/"Source"/m/("Private" if m=="GateNXVIntroProgress" else "Public"))]]
    with tempfile.TemporaryDirectory(prefix="gate-nx-public-") as tmp:
        tmp=Path(tmp); flags=["-std=c++20","-O1","-Wall","-Wextra","-pedantic"]
        if args.ubsan: flags+=["-fsanitize=undefined","-fno-sanitize-recover=all"]
        for name in ("OfficeInventory-BackpackHost","OfficeWorkbenchHost","OfficeCareerVitalsHost","PublicRuntimeSmoke"):
            program=tmp/name; runs.append(shlex.split(os.environ.get("CXX","c++"))+flags+includes+[str(ROOT/"tests"/(name+".cpp")),"-o",str(program)])
            if name=="OfficeCareerVitalsHost":
                slot=tmp/"scratch-slot";slot.mkdir();runs.append([str(program),str(slot)])
            else:runs.append([str(program)])
        for command in runs:subprocess.run(command,cwd=ROOT,check=True)
    print("PASS: public source preflight, harness unit tests, and four portable C++ programs. No Unreal executable ran.")
if __name__=="__main__": main()
