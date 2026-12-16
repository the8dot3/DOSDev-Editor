#!/bin/sh
# DE's tests on Linux: the editor's own code, driven by scripted keys, under
# the address and undefined-behaviour sanitizers. DOS.C is type-checked
# against stand-ins for DJGPP's headers (stubs/), then run against a pretend
# DOS (DOSMOCK.C) that checks the order in which it changes and puts back
# the machine.
#   sh test/run.sh      (or: make test)
set -e
T="$(cd "$(dirname "$0")" && pwd)"; D="$T/../src"; W="$(mktemp -d)"
gcc -x c -std=gnu99 -Wall -Wextra -fsyntax-only -I"$T/stubs" -I"$D" "$D/DOS.C"
gcc -x c -std=gnu99 -g -O1 -Wall -Wextra -fsanitize=address,undefined -I"$T/stubs" -I"$D" -o "$W/dosmock" "$D/DOS.C" "$T/DOSMOCK.C"
(cd "$W" && ./dosmock)
# DOS.C's tick_code is TICKER.ASM assembled: checked when nasm is here.
if command -v nasm >/dev/null 2>&1; then
    nasm -f bin -o "$W/tick.bin" "$D/TICKER.ASM"
    want="$(od -An -v -tx1 "$W/tick.bin" | tr -s ' \n' ' ' | sed 's/^ //; s/ $//' | tr 'a-f' 'A-F')"
    have="$(awk '/tick_code\[[0-9]*\] = \{/ { on = 1; next } on && /^\};/ { exit } on' "$D/DOS.C" | tr -d ' \n' | tr ',' '\n' | sed '/^$/d; s/^0x//' | tr '\n' ' ' | sed 's/ $//')"
    if [ "$want" = "$have" ]; then echo "TICKER.ASM: the same as DOS.C's bytes"; else echo "TICKER.ASM and DOS.C's tick_code differ"; exit 1; fi
else
    echo "TICKER.ASM: not checked (no nasm)"
fi
gcc -x c -std=gnu99 -g -O1 -Wall -Wextra -fsanitize=address,undefined -DDE_NO_MAIN -DDE_TEST -I"$D" -o "$W/detest" \
    "$D/BUFFER.C" "$D/SYNTAX.C" "$D/SCREEN.C" "$D/VIEW.C" "$D/FILES.C" "$D/LEARN.C" "$D/DL.C" "$D/HINT.C" "$D/SESSION.C" "$D/MARKS.C" "$D/RECOVER.C" "$D/DEBUG.C" "$D/DWARF.C" "$D/EDITOR.C" "$D/SUGGEST.C" "$D/HELP.C" "$D/REF.C" "$D/DIALOG.C" "$D/PROJECT.C" "$D/SYMBOLS.C" "$D/MAIN.C" "$T/HOSTPLAT.C" "$T/DETEST.C" -lm
"$W/detest" "$W/files" "$T"
rm -rf "$W"
