#!/usr/bin/env python3
"""Builds and runs the DSP tests (tests/<name>.cpp) with the SDK's zig (native), from any folder. Exit code = the test's.

The tests include src/ and the SDK framework's dsp/ headers. tools/check_sanitizers.sh runs the end-to-end stress test
of the real library under ASan/UBSan and TSan (macOS or Linux).
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
TESTS = ["dsp_test"]   # tests/<name>.cpp, each built against src/ and run with no arguments


def compiler():
    for py in (os.path.join(SDK, ".sdk-tools", "zigenv", "Scripts", "python.exe"),
               os.path.join(SDK, ".sdk-tools", "zigenv", "bin", "python")):
        if os.path.isfile(py):
            return [py, "-m", "ziglang", "c++"]
    sys.exit("No zig in %s/.sdk-tools: run `python tools/build.py examples/SimpleSynth` in the SDK once to install it."
             % SDK)


def main():
    cxx = compiler()
    os.makedirs(os.path.join(PROJ, "build"), exist_ok=True)
    for name in TESTS:
        exe = os.path.join(PROJ, "build", name + (".exe" if os.name == "nt" else ""))
        subprocess.check_call(cxx + ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror",
                                     "-I" + os.path.join(PROJ, "src"), "-I" + os.path.join(SDK, "framework"),
                                     os.path.join(PROJ, "tests", name + ".cpp"), "-o", exe])
        r = subprocess.call([exe])
        if r:
            sys.exit(r)


if __name__ == "__main__":
    main()
