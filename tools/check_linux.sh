#!/usr/bin/env bash
# Swayz: the extra checks that need Linux (or WSL), on top of python tools/build_all.py.
#
#   tools/check_linux.sh        arm32 libc-import check, then the sanitizer end-to-end checks (tools/check_sanitizers.*)
#
# Run tools/build_all.py first (it makes the arm32 build this inspects). Needs readelf, python3 and clang++ or g++
# (g++ is used when there is no clang++). The SDK is two folders up (<sdk>/plugins/Swayz) or $MPC_SDK.
set -euo pipefail
PROJ="$(cd "$(dirname "$0")/.." && pwd)"
SLUG=swayz
cd "$PROJ"
command -v clang++ >/dev/null || export CXX="${CXX:-g++}"

echo "== arm32 imports that pass structs to libc (the DualBank fstat lesson)"
ARM32=$(find build -name "$SLUG-arm32.so" | head -1)
[ -n "$ARM32" ] || { echo "no arm32 build: run python tools/build_all.py first"; exit 1; }
if readelf --dyn-syms "$ARM32" | grep -E ' (fstat|stat|lstat|__fxstat|__xstat)' ; then
  echo "WARNING: struct-passing libc call in arm32 build"; else echo "none"; fi

echo "== sanitizers: the real plugin library end to end under ASan/UBSan and TSan"
if [ -f tools/check_sanitizers.sh ]; then bash tools/check_sanitizers.sh; else python3 tools/check_sanitizers.py; fi
echo "== all Linux checks passed"
