#!/bin/bash
# Tests an unpacked package on the system it is made for: package.sh PACKAGE-DIR SOURCE-DIR HASH-FILE
# It must find its files without CC65_HOME, and make the same code as the package on every other system: HASH-FILE gets sums of it,
# HASH-FILE.gz the code.
set -eu
unset CC65_HOME
p=$(cd "$1" && pwd); src=$(cd "$2" && pwd); out=$(pwd)/$3
w="$(mktemp -d)/a b"; mkdir -p "$w"; cd "$w"
sum() { if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi | cut -c1-64; }
"$p/bin/cl65" -V
cat > hello.c <<'END'
#include <stdio.h>
int main (void) { printf ("Hello %ld\n", 1000000L / 7); return 0; }
END
for t in "sim6502 --turbo:sim65" "sim65c02 --turbo:sim65" "sim816:sim816" "sim6502:sim65"; do
    "$p/bin/cl65" -t ${t%:*} -O -o hello hello.c
    r=$("$p/bin/${t#*:}" hello | tr -d '\r')
    echo "$t: $r"; [ "$r" = "Hello 142857" ]
done
"$p/bin/cl65" -t c64 --turbo -O -o hello.prg hello.c
sum < hello.prg > "$out"
n=0; : > all.s
export LC_ALL=C                                                         # (the order of the files)
for t in "sim6502 --turbo" "sim65c02 --turbo" sim816; do
    for f in "$src"/test/val/*.c "$src"/test816/faults/*.c; do
        if grep -q "__DATE__\|__TIME__" "$f"; then continue; fi
        cp "$f" t.c                                                     # (its path would be in the output)
        echo ";;; $t $(basename "$f")" >> all.s
        if "$p/bin/cc65" -t $t -O -I "$src/test816/faults" -I "$src/test/val" -o t.s t.c > /dev/null 2>&1; then
            tr -d '\r' < t.s >> all.s; n=$((n + 1))
        else echo "; not compiled" >> all.s; fi
    done
done
sum < all.s >> "$out"; echo "$n" >> "$out"; cat "$out"
gzip -n < all.s > "$out.gz"
[ $n -gt 500 ]
