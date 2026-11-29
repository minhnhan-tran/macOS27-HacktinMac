#!/bin/bash
# nativepreload: a native library DIR/native/NAME.dylib loads into the programs NAME.programs lists, and only
# those (src/native_preload.c). The library's initializer creates the file NATIVEPRELOAD_MARK names.
# Cases: listed by its absolute path; listed through a symlinked directory and by a relative path (both matched
# by real path); not listed; a list naming the program in a comment only; a group-writable library (refused and
# logged, program still runs); a group-writable list (ignored); no list file; no native folder at all.
#   OUT=dir [B=build] [T=60] tests/guest/nativepreload.sh
# Prints PASS/FAIL per case; exit 1 if any failed.
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
OUT=${OUT:-${TMPDIR:-/tmp}/m27-nativepreload}
B=${B:-$repo/build}
T=${T:-60}
M27=${M27:-$B/m27}
rm -rf "$OUT"; mkdir -p "$OUT/if/native" "$OUT/bin" "$OUT/cache"
chmod 755 "$OUT" "$OUT/if" "$OUT/if/native" "$OUT/bin"
cd "$OUT" || exit 2
fails=0
pass() { echo "PASS $*"; }
bad() { echo "FAIL $*"; fails=$((fails + 1)); }

printf 'int main(void) { return 7; }\n' >prog.c
clang -arch arm64e -O1 -o bin/listed prog.c && codesign -s - -f bin/listed 2>/dev/null || exit 2
cp bin/listed bin/other && codesign -s - -f bin/other 2>/dev/null || exit 2
ln -s "$OUT/bin" linked
cat >mark.c <<'EOF'
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
__attribute__((constructor)) static void mark(void)
{
    const char *p = getenv("NATIVEPRELOAD_MARK");
    if (p) close(open(p, O_WRONLY | O_CREAT, 0644));
}
EOF
clang -arch x86_64 -dynamiclib -o if/native/mark.dylib mark.c && codesign -s - -f if/native/mark.dylib 2>/dev/null || exit 2
chmod 644 if/native/mark.dylib

# run NAME PROGRAM: status in rc, whether the library loaded in marked
run() {
    rm -f "$OUT/$1.mark"
    NATIVEPRELOAD_MARK="$OUT/$1.mark" M27_IF_DIR="$OUT/if" M27_AOT_DIR="$OUT/cache" \
        timeout "$T" "$M27" "$2" >"$1.out" 2>&1
    rc=$?
    if [ -e "$OUT/$1.mark" ]; then marked=1; else marked=0; fi
}
expect() { # NAME PROGRAM WANT_MARKED
    run "$1" "$2"
    if [ "$rc" = 7 ] && [ "$marked" = "$3" ]; then pass "$1"; else bad "$1 (status $rc, loaded $marked, want 7 and $3)"; sed -n 1,5p "$1.out"; fi
}

printf '# test list\n  %s  \n' "$OUT/bin/listed" >if/native/mark.programs; chmod 644 if/native/mark.programs
expect listed "$OUT/bin/listed" 1
expect other "$OUT/bin/other" 0
# a program run through a symlinked directory matches the list by its real path ($OUT itself may sit under a
# symlink, e.g. /var -> /private/var)
printf '%s\n' "$(cd "$OUT/bin" && pwd -P)/listed" >if/native/mark.programs
expect via-symlink "$OUT/linked/listed" 1
expect relative bin/listed 1
printf '# %s\n' "$OUT/bin/listed" >if/native/mark.programs
expect comment-only "$OUT/bin/listed" 0
printf '%s\n' "$OUT/bin/listed" >if/native/mark.programs
chmod 664 if/native/mark.dylib
expect group-writable "$OUT/bin/listed" 0
if grep -q "mark.dylib refused" group-writable.out; then pass "group-writable logged"; else bad "group-writable: no refusal logged"; sed -n 1,5p group-writable.out; fi
chmod 644 if/native/mark.dylib
chmod 664 if/native/mark.programs
expect untrusted-list "$OUT/bin/listed" 0
chmod 644 if/native/mark.programs
rm -f if/native/mark.programs
expect no-list "$OUT/bin/listed" 0
mv if/native if/native.off
expect no-folder "$OUT/bin/listed" 0
mv if/native.off if/native

[ "$fails" = 0 ] && echo "nativepreload: all passed" || echo "nativepreload: $fails failed"
[ "$fails" = 0 ]
