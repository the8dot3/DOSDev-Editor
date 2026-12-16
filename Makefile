# DE, the DOSDev Editor, built from Linux with a DJGPP cross compiler.
#   make          build/DE.EXE
#   make test     the host tests (DE's own code, on Linux)
#   make test TK=../dosdev-toolkit   also compares DOS.C with TK's TKDOS.C
#   make package  build/DE.ZIP: DE as a FreeDOS-style package, ready to
#                 add with Modules > Add software
#   make ddev     build/de-VERSION.ddev: DE as a DOSDev module package
#                 (Modules > Add a package), checked by test/package.sh
#   make dist     the .ddev copied into dist/, with SHA256SUMS and ABOUT.md
#   make clean    removes the output folder
# The compiler is found on PATH; name another with CC=. The output folder
# is OUT (build by default): make OUT=/tmp/de-out.
# GCC takes .C for C++, so -x c says the sources are C.
.RECIPEPREFIX = >
CC     = i586-pc-msdosdjgpp-gcc
STRIP  = i586-pc-msdosdjgpp-strip
CFLAGS = -Wall -O2 -g
OUT    = build
# The version is DE.H's; the .ddev's files carry DE.LSM's date.
# (No '#' is written inside $(shell ...): GNU Make before 4.3 takes it as
# the start of a comment there.)
VERSION := $(shell sed -n 's/^.define DE_VERSION "\(.*\)"/\1/p' src/DE.H)
DATE    := $(shell tr -d '\r' < DE.LSM | awk '$$1 == "Entered-date:" { print $$2; exit }')
DDEV    = $(OUT)/de-$(VERSION).ddev
# DE's source in the .ddev, as DOSDev's own DE module has it: enough to
# build it, test it and read it with TOUR.md.
PKGSRC  = src test docs Makefile BUILD.BAT DE.LSM DE.TXT project.ini README.md CHANGELOG.md CONTRACT.md TOUR.md LICENSE DLLICENS.TXT
SRC    = $(addprefix src/,MAIN.C EDITOR.C SUGGEST.C PROJECT.C SYMBOLS.C HELP.C REF.C DIALOG.C BUFFER.C SYNTAX.C SCREEN.C VIEW.C FILES.C LEARN.C DL.C HINT.C SESSION.C MARKS.C RECOVER.C DEBUG.C DWARF.C DBGDOS.C DOS.C)

all: $(OUT)/DE.EXE

$(OUT)/DE.EXE: $(SRC) src/DE.H $(OUT)/MANUAL.H
> mkdir -p $(OUT)
> cmp -s $(OUT)/MANUAL.H src/MANUAL.H || cp $(OUT)/MANUAL.H src/MANUAL.H
> $(CC) $(CFLAGS) -o $@ -x c $(SRC) -x none -ldbg

# The manual inside DE (F1) is DE.TXT, as C strings. src/MANUAL.H is kept
# in the repository, so BUILD.BAT, in DOS, has it too. It is made in OUT
# and copied over src/MANUAL.H only when its content differs, so building
# from a source folder that can't be written (or whose files have any
# times at all) never touches it.
$(OUT)/MANUAL.H: DE.TXT
> mkdir -p $(OUT)
> awk 'BEGIN { print "/* Made from DE.TXT by make: change DE.TXT, not this. */"; print "static const char *const MANUAL[] = {" } { gsub(/\r/, ""); gsub(/\\/, "\\\\"); gsub(/"/, "\\\""); print "    \"" $$0 "\"," } END { print "    0"; print "};" }' DE.TXT > $@

# TK=<TK's folder> also compares DOS.C with TK's TKDOS.C (test/tkcheck.sh).
TK =
test:
> sh test/run.sh
> sh test/tkcheck.sh $(TK)
> if [ -f $(DDEV) ]; then sh test/package.sh $(OUT); fi

# The package, laid out as FreeDOS packages are: APPINFO\DE.LSM describes
# it, BIN\DE.EXE goes on E:\BIN (the Workbench's PATH), and the manual and
# the source go to Docs and sources. CWSDPMI.EXE (dos/) goes in BIN beside it,
# so DE by itself runs on any DOS. The packaged DE.EXE is stripped of its
# debugging information; the build's own keeps it, for GDB (F6).
package: $(OUT)/DE.ZIP

$(OUT)/DE.ZIP: $(OUT)/DE.EXE DE.LSM DE.TXT $(wildcard dos/CWSDPMI.EXE dos/CWSDPMI.DOC)
> rm -rf $(OUT)/PKG $@
> mkdir -p $(OUT)/PKG/APPINFO $(OUT)/PKG/BIN $(OUT)/PKG/DOC/DE $(OUT)/PKG/SOURCE/DE/SRC
> cp DE.LSM $(OUT)/PKG/APPINFO/
> cp $(OUT)/DE.EXE $(OUT)/PKG/BIN/
> $(STRIP) $(OUT)/PKG/BIN/DE.EXE 2>/dev/null || true
> cp DE.TXT $(OUT)/PKG/DOC/DE/
> if [ -f dos/CWSDPMI.EXE ]; then cp dos/CWSDPMI.EXE $(OUT)/PKG/BIN/ && cp dos/CWSDPMI.DOC $(OUT)/PKG/DOC/DE/; fi
> cp $(SRC) src/DE.H src/MANUAL.H $(OUT)/PKG/SOURCE/DE/SRC/
> cp Makefile BUILD.BAT DE.LSM DE.TXT project.ini $(OUT)/PKG/SOURCE/DE/
> cd $(OUT)/PKG && { 7zz a -tzip -bso0 -bsp0 ../DE.ZIP APPINFO BIN DOC SOURCE >/dev/null 2>&1 || zip -qr ../DE.ZIP APPINFO BIN DOC SOURCE 2>/dev/null || python3 -m zipfile -c ../DE.ZIP APPINFO BIN DOC SOURCE; }
> rm -rf $(OUT)/PKG
> @echo "$@ is ready: add it with Modules > Add software."

# The .ddev, as DS's and DX's Makefiles make one (DOSDev's docs/PACKAGES.md):
# a gzip tar of one folder, de/, with module.ini first and package.sha256
# (the SHA-256 of every other file) second. Its module is the one DOSDev
# builds in, id de: DE.EXE (stripped) on E:\BIN, the manual in Docs, the
# source in Docs > sources. DOSDev 0.17.1 keeps its built-in DE unless
# the package is added with --replace. Names are sorted, owners, modes and
# times fixed, so two builds of the same files are the same bytes.
ddev: $(DDEV)
> sh test/package.sh $(OUT)
> @echo "$(DDEV) is ready: add it with Modules > Add a package."

$(DDEV): $(OUT)/DE.EXE $(filter-out src test docs,$(PKGSRC)) $(wildcard src/* test/* test/stubs/* test/stubs/sys/* docs/*)
> rm -rf $(OUT)/ddev $@
> mkdir -p $(OUT)/ddev/de/drive-e/BIN $(OUT)/ddev/de/docs/DE $(OUT)/ddev/de/docs/sources/DE
> printf '%s\n' '[module]' 'format = 1' 'id = de' 'name = DE, the DOSDev Editor' 'category = dos-tools' \
    'description = DE, DOSDev'"'"'s own editor for DOS: colours, suggestions, projects, and F4 in DOSDev opens it. E:\BIN\DE.EXE; its manual and source are in Docs.' \
    'version = $(VERSION)' 'origin = yours' 'order = 40' '' \
    '[package]' 'contents = full' 'author = DOSDev' 'license = GPL version 2 or later' > $(OUT)/ddev/de/module.ini
> cp $(OUT)/DE.EXE $(OUT)/ddev/de/drive-e/BIN/DE.EXE
> if $(STRIP) $(OUT)/ddev/de/drive-e/BIN/DE.EXE 2>/dev/null; then :; else echo "strip ($(STRIP)) did not run: the package holds DE.EXE with its debugging information."; fi
> cp DE.TXT LICENSE DLLICENS.TXT $(OUT)/ddev/de/docs/DE/
> tar -cf - $(PKGSRC) | (cd $(OUT)/ddev/de/docs/sources/DE && tar -xf -)
> cd $(OUT)/ddev && find de -type d -exec chmod 755 {} + && find de -type f -exec chmod 644 {} + && find de -name '*.sh' -exec chmod 755 {} +
> cd $(OUT)/ddev/de && find . -type f ! -name package.sha256 | sed 's|^\./||' | LC_ALL=C sort | xargs sha256sum > package.sha256
> cd $(OUT)/ddev && { echo de/module.ini; echo de/package.sha256; find de ! -path de ! -path de/module.ini ! -path de/package.sha256 | LC_ALL=C sort; } > files.list
> cd $(OUT)/ddev && tar --no-recursion --format=ustar --owner=0 --group=0 --numeric-owner --mtime='$(DATE) 00:00:00 UTC' -cf - -T files.list | gzip -n -9 > de.part
> mv $(OUT)/ddev/de.part $@
> rm -rf $(OUT)/ddev

# dist/ holds the .ddev and DE.ZIP as built from a commit, for people who do not
# build it. ABOUT.md names that commit; dist/ is committed after it.
dist: ddev package
> mkdir -p dist
> rm -f dist/de-*.ddev dist/DE.ZIP
> cp $(DDEV) $(OUT)/DE.ZIP dist/
> cd dist && sha256sum de-$(VERSION).ddev DE.ZIP > SHA256SUMS
> c="$$(git rev-parse --short HEAD)"; printf '%s\n' "# DE $(VERSION), built" '' \
    "These are the built files of DE $(VERSION), made by \`make dist\` from this" \
    "repository: the source as of commit $$c." '' \
    "- \`de-$(VERSION).ddev\`: the package for DOSDev. In DOSDev: Modules > Add a" \
    "  package, pick this file. It takes the place of DOSDev's own DE." \
    "- \`DE.ZIP\`: DE by itself, for any DOS (FreeDOS, MS-DOS) on a 386 or newer," \
    "  without DOSDev: unzip it, and run BIN\\DE.EXE. CWSDPMI.EXE, the DPMI server" \
    "  DE needs, is beside it in BIN: keep the two in one folder, or both in a" \
    "  folder on the PATH. The manual is DOC\\DE\\DE.TXT. (CWSDPMI r7 is CW" \
    "  Sandmann's, unchanged, with its notes in DOC\\DE\\CWSDPMI.DOC; its source" \
    "  is csdpmi7s.zip at www.delorie.com/pub/djgpp/current/v2misc/)" \
    "- \`SHA256SUMS\`: their checksums, to check a download: \`sha256sum -c SHA256SUMS\`." '' \
    "To build it yourself, see the README at the top of the repository." > dist/ABOUT.md

clean:
> rm -rf $(OUT)
# src/MANUAL.H stays: BUILD.BAT needs it, and the build makes it again when DE.TXT changes.

.PHONY: all test package ddev dist clean
