#!/bin/sh
# m27's Swift value walk over native x86_64 values (tests/host/swiftvalue.swift): Optional<AnyObject> and
# Optional of a no-payload enum (one byte, nil = the case count) and Optional<URL> (a one-witness class
# existential in a struct; its witness table must be native, which every table here is)
# beside an affected enum is walked (nil, NSObject, Swift object, tagged NSNumber), as Optional<NSObject>
# is; a nested Optional<Optional<AnyObject>> is walked too, its second nil (an extra inhabitant whose
# encoding differs between arm64 and x86_64) a patch. An Any whose boxed value holds a native nil is walked with no
# patch (it is already in the encoding native code reads). Every line must match the expected list.
#   OUT=dir LIB=build tests/host/swiftvalue.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
LIB=$(cd "${LIB:-$repo/build}" && pwd)
OUT=${OUT:-$(mktemp -d -t m27-swiftvalue)}
mkdir -p "$OUT"
xcrun swiftc -O -target x86_64-apple-macos27.0 -o "$OUT/swiftvalue" "$here/swiftvalue.swift"
codesign -s - -f "$OUT/swiftvalue" 2>/dev/null
timeout -s KILL 60 "$OUT/swiftvalue" "$LIB/libm27.dylib" >"$OUT/out" 2>"$OUT/err"
cat "$OUT/out"
fail=0
for e in payload "inner nil" "outer nil"; do
    for c in "AnyObject? nil" "AnyObject? NSObject" "AnyObject? Swift object" "AnyObject? tagged NSNumber" "NSObject? (control)" \
             "Trend? nil" "Trend? up" "Trend? down" "URL? nil" "URL? live" \
             "Error? nil" "Error? err" "Error?? outer nil" "Error?? inner nil" "Error?? err" \
             "Titles? nil" "Titles? nils" "Titles? live" "String?? outer nil" "String?? inner nil"; do
        grep -q "^$c, $e walk [0-9]" "$OUT/out" || { echo "FAIL $c, $e: not walked"; fail=1; }
    done
    grep -q "^AnyObject??, $e walk [0-9]" "$OUT/out" || { echo "FAIL nested Optional, $e: not walked"; fail=1; }
done
for e in "outer nil" "inner nil"; do
    grep -q "^boxed Any native $e walk 0" "$OUT/out" || { echo "FAIL boxed Any native $e: not walked"; fail=1; }
done
grep -q "^Error?? native outer nil walk 1$" "$OUT/out" || { echo "FAIL Error?? native outer nil walk"; fail=1; }
# expandedOfferTitles' result: its nil (word 1 = 2 on x86_64) is one patch for the guest
grep -q "^borrow shared weak: copy word 2 original 1$" "$OUT/out" || { echo "FAIL borrow shared weak"; fail=1; }
grep -q "^borrow shared weak owner kept: true$" "$OUT/out" || { echo "FAIL borrow shared weak owner"; fail=1; }
grep -q "^Titles? native nil walk 1$" "$OUT/out" || { echo "FAIL Titles? native nil walk"; fail=1; }
# a String? nil inside the tuple is one more site each: (nil, nil) has two, ("Get", nil) one
grep -q "^Titles? native nils walk 2$" "$OUT/out" || { echo "FAIL Titles? native nils walk"; fail=1; }
grep -q "^Titles? native live walk 1$" "$OUT/out" || { echo "FAIL Titles? native live walk"; fail=1; }
[ $fail = 0 ] && echo "swiftvalue: PASS" || echo "swiftvalue: FAIL"
exit $fail
