#!/usr/bin/env bash
# Swayz: the end-to-end test of the REAL plugin library under the sanitizers (macOS or Linux / WSL).
#
#   tools/check_sanitizers.sh
#
# Not part of tools/build_all.py (Windows has no ASan/TSan for this). It compiles src/Swayz.cpp with the SDK framework
# into a library three times, builds tests/plugin_e2e.cpp with the same flags, and runs each:
#   plain    -O2                                  (+ bit-identical to Sway 1.0.0, if ../Sway/src/Sway.cpp is there)
#   asan     -fsanitize=address,undefined         any report fails
#   tsan     -fsanitize=thread                    reports in Swayz's own code fail; races inside the SDK framework's
#                                                 prepare / sample-rate / block-size bookkeeping (mpc_plugin.h) are
#                                                 known, shared by every SDK plugin, and only counted
# Needs clang++ (or g++; set CXX). The SDK is two folders up (<sdk>/plugins/Swayz) or $MPC_SDK. Output: build/sanitize/.
set -euo pipefail
PROJ="$(cd "$(dirname "$0")/.." && pwd)"
SDK="${MPC_SDK:-$(cd "$PROJ/../.." && pwd)}"
CXX="${CXX:-clang++}"
OUT="$PROJ/build/sanitize"
[ -f "$SDK/framework/mpc_plugin.h" ] || { echo "No MPC Plugin SDK at $SDK (set MPC_SDK)"; exit 1; }
mkdir -p "$OUT"
if [ "$(uname)" = "Darwin" ]; then EXT=dylib; LIBFLAG=-dynamiclib; LIBS=""; else EXT=so; LIBFLAG=-shared; LIBS="-ldl -lpthread"; fi
COMMON=(-std=c++17 -fPIC -fvisibility=hidden -fvisibility-inlines-hidden -Wall -Wextra -I"$SDK/framework")

build() {   # build <tag> <flags...>: the plugin library and the e2e test with the same flags
  local tag=$1; shift
  "$CXX" "${COMMON[@]}" "$@" $LIBFLAG "$PROJ/src/Swayz.cpp" -o "$OUT/swayz-$tag.$EXT"
  "$CXX" "${COMMON[@]}" "$@" "$PROJ/tests/plugin_e2e.cpp" $LIBS -o "$OUT/plugin_e2e-$tag"
}

echo "== plain (-O2)"
build plain -O2
OLD=()     # an array, so a path with spaces stays one argument
if [ -f "$PROJ/../Sway/src/Sway.cpp" ]; then
  "$CXX" "${COMMON[@]}" -O2 $LIBFLAG "$PROJ/../Sway/src/Sway.cpp" -o "$OUT/sway-1.0.0.$EXT"
  OLD=("$OUT/sway-1.0.0.$EXT")
fi
"$OUT/plugin_e2e-plain" "$OUT/swayz-plain.$EXT" ${OLD[@]+"${OLD[@]}"}

echo "== ASan + UBSan"
build asan -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all
ASAN_OPTIONS="abort_on_error=0:halt_on_error=1" UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" \
  "$OUT/plugin_e2e-asan" "$OUT/swayz-asan.$EXT"

echo "== TSan"
build tsan -O1 -g -fno-omit-frame-pointer -fsanitize=thread
LOG="$OUT/tsan-report.txt"       # its name must not match the raw-log glob below
rm -f "$OUT"/tsan-raw.* "$LOG"
# log_path is relative (run from $OUT) because TSAN_OPTIONS cannot hold a path with spaces; TSan writes tsan-raw.<pid>
(cd "$OUT" && TSAN_OPTIONS="halt_on_error=0:exitcode=0:report_signal_unsafe=0:log_path=tsan-raw" \
  "$OUT/plugin_e2e-tsan" "$OUT/swayz-tsan.$EXT")
: > "$LOG"
for f in "$OUT"/tsan-raw.*; do if [ -f "$f" ]; then cat "$f" >> "$LOG"; fi; done
rm -f "$OUT"/tsan-raw.*
# One report = from "WARNING: ThreadSanitizer" to "SUMMARY:". It is Swayz's if the top frame (#0) of either access
# is in Swayz's own source (src/); the framework calling into Swayz further down the stack does not count.
python3 - "$LOG" <<'EOF'
import re, sys
text = open(sys.argv[1], encoding="utf-8", errors="replace").read()
reports = re.findall(r"WARNING: ThreadSanitizer.*?SUMMARY: ThreadSanitizer[^\n]*", text, re.S)
# Frames print as "file:line" on macOS and "/full/path/file:line" on Linux, so match the file name alone.
mine = re.compile(r"(^|[\s/])(Swayz\.cpp|swayz_engine\.h)(:\d+)?\b")
own = [r for r in reports if any(mine.search(f) for f in re.findall(r"^\s+#0 [^\n]*", r, re.M))]
where = sorted(set(re.sub(r"\S*/", "", m) for r in reports for m in re.findall(r"SUMMARY: ThreadSanitizer: data race (.*)", r)))
print("  TSan: %d report(s): %d in Swayz's code, %d inside the SDK framework (known)" % (len(reports), len(own), len(reports) - len(own)))
for w in where:
    print("    " + w)
if own:
    print(own[0])
    sys.exit(1)
EOF
echo "== all sanitizer checks passed"
