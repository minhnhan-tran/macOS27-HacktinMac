#!/bin/sh
# A guest View body whose ViewBuilder `if` nests two `if`s, the second a Text with a Bool environment
# (ControlCenter's shape, tests/guest/nestedif.swift): the outer Optional's nil is the inner Optional's second
# pointer extra inhabitant, 1 on arm64 against 2 on x86_64, so native SwiftUI must get it converted or it
# unwraps the inner Optional's zeros to a NULL key path. Every line must equal native arm64 under JIT,
# --interp and AOT, with no refusal. The program is arm64 natively and arm64e under m27.
#   OUT=dir M27=/abs/build/m27 [T=60] tests/guest/nestedif.sh
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
OUT=${OUT:-$(mktemp -d -t m27-nestedif)}
M27=${M27:-$repo/build/m27}
T=${T:-60}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd)
for a in arm64e arm64; do
    xcrun swiftc -O -parse-as-library -target $a-apple-macos27.0 -o "$OUT/nestedif.$a" "$here/nestedif.swift" \
        2>"$OUT/build.$a.err" || { cat "$OUT/build.$a.err"; exit 2; }
    codesign -s - -f "$OUT/nestedif.$a" 2>/dev/null
done
rm -rf "$OUT/aot"; mkdir -m 700 "$OUT/aot"
timeout -s KILL "$T" "$M27" --aot --cache "$OUT/aot" "$OUT/nestedif.arm64e" >"$OUT/aot.gen" 2>&1 || echo "nestedif: aot generation failed"
timeout -s KILL "$T" "$OUT/nestedif.arm64" >"$OUT/native.out" 2>/dev/null; nrc=$?
echo "native    rc=$nrc lines=$(wc -l <"$OUT/native.out" | tr -d ' ')"
fail=0
[ $nrc = 0 ] || fail=1
for mode in jit interp aot; do
    case $mode in
    jit) set -- env M27_NO_AOT=1 "$M27" ;;
    interp) set -- env M27_NO_AOT=1 "$M27" --interp ;;
    aot) set -- env M27_CACHE="$OUT/aot" "$M27" ;;
    esac
    timeout -s KILL "$T" "$@" "$OUT/nestedif.arm64e" >"$OUT/$mode.out" 2>"$OUT/$mode.err"; rc=$?
    if [ $rc = $nrc ] && cmp -s "$OUT/native.out" "$OUT/$mode.out" && ! grep -q 'Swift value boundary refused' "$OUT/$mode.err"
    then r=SAME; else r=DIFF; fail=1; fi
    printf '%-9s rc=%s %s\n' "$mode" "$rc" "$r"
    [ $r = SAME ] || { diff "$OUT/native.out" "$OUT/$mode.out" | sed 's/^/    /' | head -16; grep -a 'Swift value' "$OUT/$mode.err" | head -4 | cut -c1-300; }
done
[ $fail = 0 ] && echo "nestedif: PASS" || echo "nestedif: FAIL"
exit $fail
