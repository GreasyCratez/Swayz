#!/usr/bin/env python3
"""Swayz: test, build and check everything with Akai's MPC Plugin SDK.

    python tools/build_all.py          DSP tests, native build, skin + previews, native + arm32 + arm64, host_sim, zip
    python tools/build_all.py test     DSP tests only

Run it with a Python that has Pillow (the skin is drawn from code). The project lives in <sdk>/plugins/Swayz; set
MPC_SDK=/path/to/mpc-plugin-builder-sdk to build it from anywhere else. Works on Windows, macOS and Linux.
tools/check_sanitizers.sh (macOS / Linux) adds the end-to-end stress test under ASan/UBSan and TSan, and
tests/measure.cpp (macOS / Linux) measures the effect and renders docs/demo-audio/.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
NAME = "Swayz"
SLUG = "swayz"


def step(title, cmd, cwd=None):
    print("== " + title, flush=True)
    r = subprocess.call(cmd, cwd=cwd)
    if r != 0:
        sys.exit("FAILED: " + title)


def main():
    if not os.path.isfile(os.path.join(SDK, "tools", "build.py")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)
    step("DSP tests", [sys.executable, os.path.join(HERE, "run_tests.py")])
    if len(sys.argv) > 1 and sys.argv[1] == "test":
        return
    build = [sys.executable, os.path.join(SDK, "tools", "build.py"), PROJ]
    shutil.rmtree(os.path.join(PROJ, "skins"), ignore_errors=True)
    step("native build (parameter list for the skin)", build + ["--target", "native"])
    step("skin: SWAY page (two circles), BENT board, previews",
         [sys.executable, os.path.join(HERE, "make_skin.py"), os.path.join(PROJ, "build", "params.json"),
          os.path.join(PROJ, "skins"), "--preview", os.path.join(PROJ, "docs", "skin-preview")])
    # the catalogue screenshot is the main page's render
    os.makedirs(os.path.join(PROJ, "docs", "screenshots"), exist_ok=True)
    shutil.copyfile(os.path.join(PROJ, "docs", "skin-preview", NAME + " - SWAY.png"),
                    os.path.join(PROJ, "docs", "screenshots", SLUG + ".png"))
    step("native + arm32 + arm64, validate", build)
    ext = ".dll" if os.name == "nt" else (".dylib" if sys.platform == "darwin" else ".so")
    host = os.path.join(SDK, ".sdk-tools", "host_sim" + (".exe" if os.name == "nt" else ""))
    step("host_sim (the MPC host's load sequence and quirks)",
         [host, os.path.join(PROJ, "build", "native", SLUG + ext), "test", "--wav", os.path.join(PROJ, "build", "test.wav")])
    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    step("package (dist/)", [sys.executable, os.path.join(SDK, "tools", "package.py"), PROJ,
                             "--out", os.path.join(PROJ, "dist")])
    print("\nOutput: " + os.path.join(PROJ, "build", "GreasyCratez - VST - " + NAME))


if __name__ == "__main__":
    main()
