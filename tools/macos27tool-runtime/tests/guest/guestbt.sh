#!/bin/sh
# A fatal fault's report (runtime.c fault_diag) walks the guest's frame chain from x29 after
# the host frames, so a fault inside a native callee names the guest code that made the call, not only the
# innermost guest lr (a shared helper such as a logging thunk says nothing about where a bad value came from).
# tests/guest/guestbt.c faults in native strlen three guest frames deep (main -> a -> b -> c) and prints the
# file vmaddr of a, b and c. Under JIT, --interp and an AOT cache the report must list guest frames in b, a
# and main, in that order (c's own call is the innermost lr). The report also dumps the words behind guest
# x0/x1 when they are readable: x0 here is the bad pointer 8, so no [x0] line may appear.
#   OUT=dir M27=build/m27 [T=30] tests/guest/guestbt.sh     exit 1 on any failure
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
OUT=${OUT:-$(mktemp -d -t m27-guestbt)}
M27=${M27:-$repo/build/m27}
T=${T:-30}
mkdir -p "$OUT"
clang -arch arm64e -O1 -fno-omit-frame-pointer -o "$OUT/guestbt" "$here/guestbt.c" && codesign -s - -f "$OUT/guestbt" 2>/dev/null || exit 2
export M27_CACHE="$OUT/aot"
timeout -s KILL "$T" "$M27" --aot --cache "$M27_CACHE" "$OUT/guestbt" >/dev/null 2>&1
fail=0
# in_fn FUNC ADDR: ADDR is at or after FUNC's start and before the next of the four functions
in_fn() {
    st=$(eval echo \$s_$1); nx=0
    for g in $all; do
        if [ $((g)) -gt $((st)) ] && { [ $nx = 0 ] || [ $((g)) -lt $((nx)) ]; }; then nx=$g; fi
    done
    [ $(($2)) -ge $((st)) ] && { [ $nx = 0 ] || [ $(($2)) -lt $((nx)) ]; }
}
for m in jit interp aot; do
    e=$OUT/$m.err
    case $m in
    jit)    M27_NO_AOT=1 timeout -s KILL "$T" "$M27" "$OUT/guestbt" >/dev/null 2>"$e" ;;
    interp) timeout -s KILL "$T" "$M27" --interp "$OUT/guestbt" >/dev/null 2>"$e" ;;
    aot)    timeout -s KILL "$T" "$M27" "$OUT/guestbt" >/dev/null 2>"$e" ;;
    esac
    rc=$?
    set -- $(sed -n 's/^frames a=\(0x[0-9a-f]*\) b=\(0x[0-9a-f]*\) c=\(0x[0-9a-f]*\)$/\1 \2 \3/p' "$e")
    if [ $# != 3 ]; then echo "FAIL guestbt $m: rc $rc, no frame addresses"; fail=1; continue; fi
    s_a=$1 s_b=$2 s_c=$3
    s_main=$(nm "$OUT/guestbt" | awk '$3 == "_main" { print "0x" $1 }')
    all="$s_a $s_b $s_c $s_main"
    seen=
    for v in $(sed -n 's/^.*  guest #[0-9]* 0x[0-9a-f]* (guestbt+0x[0-9a-f]*, file vmaddr \(0x[0-9a-f]*\)).*$/\1/p' "$e"); do
        for f in c b a main; do if in_fn $f $v; then seen="$seen $f"; break; fi; done
    done
    if [ $rc -lt 128 ] || ! grep -q "host fault" "$e"; then echo "FAIL guestbt $m: rc $rc, no host fault report"; fail=1
    elif grep -q "  \[x0\] 0x8:" "$e"; then echo "FAIL guestbt $m: dumped unreadable x0"; fail=1
    else case "$seen" in
        " b a main"*|" c b a main"*) echo "PASS guestbt $m: guest chain$seen" ;;
        *) echo "FAIL guestbt $m: guest chain '$seen' (want b a main)"; sed -n '/host fault/,$p' "$e" | head -20; fail=1 ;;
        esac
    fi
done
exit $fail
