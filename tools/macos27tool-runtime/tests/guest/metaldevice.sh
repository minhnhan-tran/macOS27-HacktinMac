#!/bin/sh
# Metal device acquisition under m27 (issue #15): metaldevice.m built for arm64 (native reference) and arm64e
# (under m27: JIT, --interp, AOT) must print the same default device, device list, texture, command-buffer and
# RenderBox results, and exit 0. Prints SKIP when the machine has no Metal device natively.
#   OUT=dir M27=build/m27 [T=60] tests/guest/metaldevice.sh     exit 1 on any difference
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
OUT=${OUT:-$(mktemp -d -t m27-metaldevice)}
M27=${M27:-$repo/build/m27}
T=${T:-60}
mkdir -p "$OUT"
for a in arm64 arm64e; do
    clang -arch $a -O1 -fobjc-arc -o "$OUT/metaldevice.$a" "$here/metaldevice.m" -framework Foundation -framework Metal &&
        codesign -s - -f "$OUT/metaldevice.$a" 2>/dev/null || exit 2
done
(cd /tmp && timeout -s KILL "$T" "$OUT/metaldevice.arm64" >"$OUT/native.out" 2>/dev/null); nrc=$?
if grep -q '^default (nil)' "$OUT/native.out"; then echo "SKIP metaldevice: no Metal device natively"; exit 0; fi
rm -rf "$OUT/aot"; mkdir -m 700 "$OUT/aot"
timeout -s KILL 120 "$M27" --aot --cache "$OUT/aot" "$OUT/metaldevice.arm64e" >/dev/null 2>&1
fail=0
for mode in jit interp aot; do
    case $mode in
    jit) set -- "$M27" ;;
    interp) set -- "$M27" --interp ;;
    aot) set -- env M27_CACHE="$OUT/aot" "$M27" ;;
    esac
    (cd /tmp && timeout -s KILL "$T" "$@" "$OUT/metaldevice.arm64e" >"$OUT/$mode.out" 2>"$OUT/$mode.err"); rc=$?
    if [ $rc = 0 ] && [ $rc = $nrc ] && cmp -s "$OUT/native.out" "$OUT/$mode.out"; then
        echo "SAME metaldevice $mode ($(head -1 "$OUT/$mode.out"))"
    else
        echo "DIFF metaldevice $mode: native rc $nrc, m27 rc $rc"; fail=1
        diff "$OUT/native.out" "$OUT/$mode.out" | head -6
    fi
done
exit $fail
