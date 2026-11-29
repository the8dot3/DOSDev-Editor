# DE 0.9: report

DE 0.9 is on branch `claude/charming-turing-ul7ctz`, after DE 0.8.1
(`10edb2a`). The design note, written first, is `docs/DE-0.9-design.md`.

## Commits

| Commit | What |
|--------|------|
| `75664fe` | Design note |
| `c5ca0ca` | Breakpoints and bookmarks (MARKS.C), GDB with DE.GDB |
| `7cb882c` | The word's other uses, the column guide, tabs and spaces; DOSDEV_SCREEN |
| `193c660` | Version 0.9 and the documents |
| (this one) | This report |

Parts 3, 4 and 5 share one commit: their code touched the same lines of
DIALOG.C, MAIN.C and DE.H, and splitting them afterwards was more risk
than it was worth.

## Keys

| Key | Does | Menu |
|-----|------|------|
| F5 | Toggle a breakpoint | Project > Toggle breakpoint |
| | List breakpoints (Enter, Del, Remove all) | Project > Breakpoints... |
| Ctrl-F2 | Toggle a bookmark | Search > Toggle bookmark |
| Shift-F2 / Alt-F2 | Next / previous bookmark, round the end | Search |
| | List bookmarks in every file | Search > Bookmarks list... |

F5 was free (Alt-F5 is the user screen). Alt-B/N/P were not used: Alt
plus a letter opens menus (Alt-P is Project). The BIOS gives Ctrl-F2,
Shift-F2 and Alt-F2 their own scan codes, which DE already translates.

## How the marks look

The gutter's last column (the space after the line number): a red square
(FEh) for a breakpoint, a yellow arrow (10h) for a bookmark, a red arrow
for both. A dot (07h) was tried first and was too small to see in DOS.
Error and warning marks still colour the number, so all three show
together. With line numbers off, a file with marks keeps a one-column
gutter. Colours per row: Borland and dark 1Ch / 1Eh, Paper 14h / 15h; the
contrast test checks both on every palette, and that they differ from
each other and from the gutter.

## GDB

`DE.GDB`, in the project's folder:

    # Written by DE for Project > Debug: its breakpoints. DE writes it again each time.
    break MAIN.C:5
    run

and `GDB MAIN.EXE` becomes `GDB -x DE.GDB MAIN.EXE`. Seen in DOSBox-X with
the payload's DJGPP 2.05 (GCC 9.3, GDB 8.0.1) on mounted drives: a file
built with `gcc -g` in DOS, `gdb -x DE.GDB MAIN.EXE` stops at
`Breakpoint 1, square (n=1) at MAIN.C:5`; lower-case file names work
too; and from inside DE, F5 then Project > Debug built the program and
GDB stopped at the breakpoint. No breakpoints: the command is as before
and a DE.GDB DE wrote is removed. Another debugger starts without them,
and DE says so once. DE does not check for -g (it cannot tell from what
it knows); the manual says it is needed. In DOSBox-X, DJGPP needed
`TMPDIR` on a writable drive and CWSDPMI loaded with `-p -s-` (the
payload's C: was mounted read-only); that is the test setup, not DE.

## The word's other uses

Marked with the theme's mark background, keeping the syntax colour:
colour 0 in Borland blue and the dark palettes, 9 on Paper (text,
function, type and constant colours are 3:1 or more on it). Seen in DOS
in all four themes, and with a mouse click (XTest) on a name: clear in
Borland, Midnight and Paper, quieter but visible in Solar. Default: on.
Not marked: keywords and the language's own names, one-letter names,
anything in a comment or string. The row cache's key has a hash of the
word, computed again only when the cursor or its line changes.

## Guide, tabs and spaces

Guide at column: a dim bar (B3h) where a line is shorter, the mark
background where longer; default off. Show tabs and line-end spaces: a
dim arrow and dots; default off. Both seen in DOS (132x43 for the guide).

## DOSDEV_SCREEN

DE.CFG's `screen=` wins; else `DOSDEV_SCREEN` if it is COLSxROWS with
sane numbers and the display offers it; else DOS's size. Options > Screen
size's first line, "DOSDev's setting (WxH)" or "DOS's own size (WxH)",
forgets DE's own choice. Seen in DOS with `SET DOSDEV_SCREEN=132x43`.

## DE.SES additions

    breakpoint = MAIN.C:12
    bookmark = GAME.C:40

## Tests

`make test`: 519 passed, 0 failed (0.8.1: 473). New groups: breakpoints
and bookmarks (toggling, the gutter, following inserts and deletes, next
and previous, the lists with Enter and Del, DE.GDB and the command, no
breakpoints, another debugger, the session), the word's uses, the guide,
tabs and spaces (with and without the row cache, both views, scrolled),
DOSDEV_SCREEN (DE.CFG wins, not offered, ten hostile values, the list's
first line both ways). The contrast test covers the two marks. All make
targets with GNU Make 4.3 and 4.2.1; no cross warnings; `DE /CHECK`
writes `DE 0.9 ok` in DOS.

## Not verified

- A real (not emulated) machine, and a 486's speed with the word marks.
- GDB on a program DE's Debug built with an older GCC or without -g.
- (Fixed after the review: a cut line's mark no longer lands on the
  next line; see below.)

## Review and fixes

The rule, as built (`marks_moved` in MARKS.C, `keep_marks`/`give_marks`
in BUFFER.C): a mark belongs to the text of its line. An insertion with
only spaces before the point moves the line's marks down with its text.
A deletion keeps the first line's marks if text is left before the cut;
otherwise, if the last line keeps text after the cut, its marks move up
with that text. Every other mark on the lines taken out goes into the
change's undo record and comes back when undo (or redo of an insertion)
puts the text back. Two marks never meet, so none is merged.

1. Alt-Up/Down: `move_lines` puts the marks its deletion kept on the
   lines' new places. Fixed.
2. Deleting whole lines and joins: marks go with the text, into the undo
   record, back on undo, away again on redo. The collapse assertion in
   DETEST.C is replaced. Tests: the reviewer's cases, undo/redo chains,
   duplicate line (no mark on the copy), Replace all removing lines, one
   buffer in both views. Fixed.
3. A DE.GDB without DE's first line is the user's: DE writes DE-BP.GDB
   and says so. Fixed.
4. Only breakpoints in the project's folder and its folders, as paths
   from it with `/`; outside ones are counted in a note. DE.SES keeps
   only project marks, relative. Checked in GDB 8.0.1: `break
   SRC/UTIL.C:3`, `A/TWICE.C:3` and `B/TWICE.C:3` each stop in the right
   file, and Project > Debug from DE stopped at `SRC/UTIL.C:3`. Fixed.
5. `-x` goes after GDB's own options (`-x`, `-ex`, `--command` and their
   values), before `--args` or the program; quoted "GDB" and paths to
   GDB.EXE are recognised; untitled buffers are not counted. Fixed.
6. Reload and a shorter file drop marks past the end (dropped, not
   clamped: a clamped mark would sit on a line it was never on); DE.SES
   lines past the end are dropped at attach; `A.C:2x` is rejected; the
   list names open files by their buffer. Fixed.
7. The row cache key holds the word itself; the `ab`/`bC` collision is a
   test. Fixed.
8. The guide leaves A_SELECT and A_MATCH cells alone. Fixed.
9. Save as onto a name with stored marks: no duplicates; F5 removes what
   it shows. Fixed.
10. The size list's first line shows the size that will be used. Fixed.
11. The not-GDB note matches DE.TXT: once a run. Fixed.
12. Pascal, BASIC and assembly mark uses ignoring case. Fixed.

In DOSBox-X: F5 on `return`, Alt-Up, Alt-Down, Ctrl-K, Ctrl-Z: the mark
stays on `return` through each, goes with the cut and comes back.

Package: `make ddev` makes `de-0.9.ddev` (module id `de`, version 0.9),
checked by test/package.sh (63 checks, run by `make test` too); two
builds give the same bytes. Its SHA-256 is in dist/SHA256SUMS (the
package holds this report, so the sum cannot be written here). Added to a real DOSDev 0.17.1 payload: plain `add` refuses while
the built-in DE 0.6 is there; `add --replace` takes its place, and
`dosdev modules` shows `de ... 0.9 yours added`.

Tests: 563 passed, 0 failed, plus the 63 package checks; all targets
with GNU Make 4.3 and 4.2.1, no warnings.

DE 0.9.1 followed: TK's fixes to the DOS layer, taken back. See
`DE-0.9.1-notes.md`.
