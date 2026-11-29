#!/bin/sh
# Checks the package that "make ddev" made: OUT/de-VERSION.ddev, for DOSDev
# (Modules > Add a package). Made after DS's and DX's test/package.sh.
#   sh test/package.sh [OUT]      (OUT is build by default)
# make ddev runs it, and make test does too when the .ddev is there.
# It needs tar, gzip and sha256sum.
set -e
T="$(cd "$(dirname "$0")" && pwd)"; R="$(cd "$T/.." && pwd)"; OUT="${1:-$R/build}"
VERSION="$(sed -n 's/^#define DE_VERSION "\(.*\)"/\1/p' "$R/src/DE.H")"
PKG="$OUT/de-$VERSION.ddev"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
bad=0; n=0
ok()   { n=$((n + 1)); }
fail() { echo "  FAIL  $1"; bad=1; }
check() { # what command...
    what="$1"; shift
    if "$@"; then ok; else fail "$what"; fi
}

[ -f "$PKG" ] || { echo "package.sh: there's no $PKG (make ddev makes it)" >&2; exit 2; }

# ---- the version is the same everywhere it is written ---------------------------------
lsm="$(tr -d '\r' < "$R/DE.LSM" | awk '$1 == "Version:" { print $2; exit }')"
check "DE.LSM's version ($lsm) is DE.H's ($VERSION)" [ "$lsm" = "$VERSION" ]
news="$(sed -n 's/^## \([0-9.]*\)$/\1/p' "$R/CHANGELOG.md" | head -n 1)"
check "CHANGELOG.md's first entry ($news) is DE.H's version ($VERSION)" [ "$news" = "$VERSION" ]
manual="$(tr -d '\r' < "$R/DE.TXT" | sed -n 's/^Version \([0-9.]*\)\. .*/\1/p' | head -n 1)"
check "DE.TXT's version ($manual) is DE.H's ($VERSION)" [ "$manual" = "$VERSION" ]
check "CONTRACT.md's /CHECK line is DE $VERSION ok" grep -qF "DE $VERSION ok" "$R/CONTRACT.md"

# ---- the .ddev: module.ini first, the checksums second, all inside de/ ---------------
tar -tzf "$PKG" > "$W/list"
check "the first member is de/module.ini (it is $(sed -n 1p "$W/list"))" [ "$(sed -n 1p "$W/list")" = de/module.ini ]
check "the second member is de/package.sha256" [ "$(sed -n 2p "$W/list")" = de/package.sha256 ]
out="$(awk '$0 !~ /^de\// || $0 ~ /(^|\/)\.\.(\/|$)/' "$W/list")"
check "every name is inside de/ (not: $out)" [ -z "$out" ]
out="$(tar -tvzf "$PKG" | awk '{ c = substr($1, 1, 1) } c != "-" && c != "d"')"
check "only files and folders, no links or devices (not: $out)" [ -z "$out" ]
out="$(sort "$W/list" | uniq -d)"
check "no name is in it twice (not: $out)" [ -z "$out" ]

mkdir "$W/x"; tar -xzf "$PKG" -C "$W/x"; P="$W/x/de"
if (cd "$P" && sha256sum -c --quiet package.sha256) > "$W/sums" 2>&1; then ok; else fail "the checksums match: $(cat "$W/sums")"; fi
(cd "$P" && find . -type f ! -name package.sha256 | sed 's|^\./||' | LC_ALL=C sort) > "$W/files"
sed 's/^[0-9a-f]*  //' "$P/package.sha256" | LC_ALL=C sort > "$W/listed"
check "package.sha256 lists every other file, and only those" cmp -s "$W/files" "$W/listed"

# ---- module.ini: DOSDev's own DE module, by its id, as yours ----------------------------
cat > "$W/want" <<'EOF'
format = 1
id = de
name = DE, the DOSDev Editor
category = dos-tools
description = DE, DOSDev's own editor for DOS: colours, suggestions, projects, and F4 in DOSDev opens it. E:\BIN\DE.EXE; its manual and source are in Docs.
origin = yours
order = 40
contents = full
author = DOSDev
license = GPL version 2 or later
EOF
echo "version = $VERSION" >> "$W/want"
check "module.ini starts with [module]" [ "$(sed -n 1p "$P/module.ini")" = "[module]" ]
check "module.ini has a [package] section" grep -qx '\[package\]' "$P/module.ini"
while IFS= read -r line; do
    key="${line%% =*}"
    got="$(grep "^$key = " "$P/module.ini" || true)"
    check "module.ini has \"$line\" (it has \"$got\")" [ "$got" = "$line" ]
done < "$W/want"

# ---- what it holds: what DOSDev's built-in DE module holds -------------------------------
for f in drive-e/BIN/DE.EXE docs/DE/DE.TXT docs/DE/LICENSE docs/sources/DE/Makefile docs/sources/DE/BUILD.BAT \
         docs/sources/DE/src/DE.H docs/sources/DE/src/MANUAL.H docs/sources/DE/test/run.sh docs/sources/DE/DE.LSM \
         docs/sources/DE/project.ini docs/sources/DE/TOUR.md docs/sources/DE/CONTRACT.md; do
    check "the package has de/$f" [ -f "$P/$f" ]
done
check "the package's DE.TXT is DE.TXT" cmp -s "$P/docs/DE/DE.TXT" "$R/DE.TXT"
check "the package's LICENSE is LICENSE" cmp -s "$P/docs/DE/LICENSE" "$R/LICENSE"
for f in "$R"/src/*; do
    b="$(basename "$f")"
    check "the package's source has src/$b as it is" cmp -s "$P/docs/sources/DE/src/$b" "$f"
done
out="$(cd "$P/docs/sources/DE" && find . -name build -o -name .git -o -name dist)"
check "the source has no build output, dist or git folder (not: $out)" [ -z "$out" ]
check "BUILD.BAT keeps its CR LF line ends" grep -q "$(printf '\r')\$" "$P/docs/sources/DE/BUILD.BAT"

# ---- DE.EXE -----------------------------------------------------------------------------------
tr -c '[:print:]' '\n' < "$P/drive-e/BIN/DE.EXE" > "$W/strings"
check "DE.EXE holds the manual's first line" grep -qxF "DE, the DOSDev Editor" "$W/strings"
check "DE.EXE holds its version (DE $VERSION ok, for /CHECK)" grep -qF "DE $VERSION ok" "$W/strings"
check "DE.EXE is a DOS program (MZ)" [ "$(head -c 2 "$P/drive-e/BIN/DE.EXE")" = MZ ]
syms="$(od -An -tu4 -j 2060 -N 4 "$P/drive-e/BIN/DE.EXE" | tr -d ' ')"
check "the package's DE.EXE is stripped: its COFF header counts $syms symbols, not more than 0" [ "$syms" = 0 ]
if [ -f "$OUT/DE.EXE" ]; then
    check "...and it is smaller than $OUT/DE.EXE" [ "$(wc -c < "$P/drive-e/BIN/DE.EXE")" -lt "$(wc -c < "$OUT/DE.EXE")" ]
fi

if [ "$bad" = 0 ]; then
    echo "package.sh: $n checks passed ($(basename "$PKG"))"
else
    echo "package.sh: if DE changed since the package was made, make ddev makes it again."
fi
exit $bad
