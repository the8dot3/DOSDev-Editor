#!/bin/sh
# Keeps DE's DOS layer and TK's from drifting apart again. TK, the DOSDev
# Toolkit, began its TKDOS.C from DE's src/DOS.C, and has fixed things since
# that DE then lacked (DE 0.9.1 took them back). This compares each function
# the two files share, after TK's names are turned into DE's (the table
# below) and comments, blank lines and indentation are set aside:
#   sh test/tkcheck.sh TK        TK: TK's folder, or its TKDOS.C
#   make test TK=../dosdev-toolkit
# Without TK it says so and passes: TK is another repository, not always
# there. It fails on a shared function that differs, naming it, with the
# difference; a function that differs on purpose is in the list below with
# the checksum of TK's version DE was compared with, and it fails again
# when TK's changes, so someone reads it.
# It needs awk, sed, cksum and diff.
set -e
T="$(cd "$(dirname "$0")" && pwd)"; R="$(cd "$T/.." && pwd)"
TK="${1:-}"
if [ -z "$TK" ]; then
    echo "tkcheck.sh: skipped: no TK given (make test TK=<TK's folder> compares DOS.C with TK's TKDOS.C)"
    exit 0
fi
[ -d "$TK" ] && TK="$TK/TKDOS.C"
[ -f "$TK" ] || { echo "tkcheck.sh: there's no $TK" >&2; exit 2; }
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT

# Each function's lines, comments and blank lines out, each line trimmed:
# one file per function, in DIR/NAME. A function is a line at the left
# margin that names it, "{" alone below it, and "}" alone at the end.
functions() { # file dir
    mkdir -p "$2"
    awk -v dir="$2" '
    { line = $0; out = ""
      for (i = 1; i <= length(line); i++) {
          c = substr(line, i, 1); d = substr(line, i, 2)
          if (incom) { if (d == "*/") { incom = 0; i++ } continue }
          if (instr) { out = out c; if (c == "\\") { out = out substr(line, i + 1, 1); i++ } else if (c == q) instr = 0; continue }
          if (d == "/*") { incom = 1; i++; continue }
          if (c == "\"" || c == "\047") { instr = 1; q = c }
          out = out c
      }
      gsub(/^[ \t]+|[ \t]+$/, "", out); gsub(/[ \t]+/, " ", out)
      if (!body && prev ~ /^[A-Za-z_].*[A-Za-z_0-9]\(.*\)$/ && $0 == "{") {
          name = prev; sub(/\(.*/, "", name); sub(/.*[ *]/, "", name)
          body = 1; f = dir "/" name; print prevout > f
      }
      if (body && out != "") print out > f
      if (body && $0 == "}") { body = 0; close(f) }
      prev = $0; prevout = out
    }' "$1"
}
functions "$R/src/DOS.C" "$W/de"
functions "$TK" "$W/tk"

# TK's names, as DE's.
for f in "$W"/tk/*; do
    sed -e 's/\btk_plat_/plat_/g' -e 's/\btk_pointer_lost\b/scr_pointer_lost/g' -e 's/\btk_pointer\b/scr_pointer/g' \
        -e 's/\btk_mouse\b/mouse/g' -e 's/\bTK_Size\b/ScreenSize/g' \
        -e 's/\bTK_\(SHIFT\|CTRL\|ALT\)\b/KM_\1/g' -e 's/\bTK_\(PRESS\|RELEASE\|DRAG\|WHEEL\)\b/M_\1/g' \
        -e 's/\bTK_\([A-Z0-9]*\)\b/DK_\1/g' "$f" > "$f.de"
    mv "$f.de" "$f"
done
for f in "$W"/tk/*; do
    n="$(basename "$f")"
    case "$n" in tk_*) mv "$f" "$W/tk/$(echo "$n" | sed 's/^tk_plat_/plat_/')" ;; esac
done

# On purpose: the function, the checksum (cksum) of TK's version DE was
# compared with, and why DE's differs.
cat > "$W/purpose" <<'EOF'
take_screen 50543332 DE notes that it has the screen (have_screen), for back_to_dos
plat_init 2251371693 DE ignores SIGINT and sets its crash handlers here (TK does it in TKMAIN.C); TK's returns -1
give_screen 3355019246 DE has no character shapes, and notes it has given the screen
plat_done 543635293 DE also puts back the key repeat, the signals and frees its copy; no shapes
mode_was_set 1808234333 DE has no character shapes to mark lost
plat_set_size 3052958073 DE's takes rows then columns, and no 0, 0 for DOS's own
plat_key 110395771 DE gives the wheel's steps at once; TK's tells double presses apart
plat_pending 1710803597 TK's asks tk_plat_peek, which also moves the pointer
EOF

bad=0; same=0
for f in "$W"/tk/*; do
    n="$(basename "$f")"
    [ -f "$W/de/$n" ] || continue
    if cmp -s "$f" "$W/de/$n"; then
        same=$((same + 1))
        continue
    fi
    sum="$(cksum < "$f" | awk '{ print $1 }')"
    want="$(awk -v n="$n" '$1 == n { print $2 }' "$W/purpose")"
    if [ -z "$want" ]; then
        echo "  DIFFERS  $n: DE's DOS.C and TK's TKDOS.C (TK's names as DE's) differ:"
        diff "$W/de/$n" "$f" | sed 's/^/      /' || true
        bad=1
    elif [ "$want" != "$sum" ]; then
        echo "  CHANGED  $n differs on purpose, but TK's has changed since DE compared it (checksum $want, now $sum):"
        echo "      read TK's $n for a fix DE needs, then put $sum in test/tkcheck.sh"
        bad=1
    fi
done
on_purpose="$(awk '{ print $1 }' "$W/purpose" | while read -r n; do [ -f "$W/de/$n" ] && [ -f "$W/tk/$n" ] && echo "$n"; done | wc -l)"
if [ "$bad" = 0 ]; then
    echo "tkcheck.sh: $same functions the same as TK's, $on_purpose different on purpose ($(basename "$TK"))"
fi
exit $bad
