# DE 0.8: report

DE 0.8 is on branch `claude/charming-turing-ul7ctz`, on top of `a14bf39`
(DE 0.7 and its tour). Each part was pushed as it was finished.

## Commits

| Commit | What |
|--------|------|
| `4a5e344` | Syntax colours: functions, operators, constants, escapes, more types |
| `b8e6c04` | Options > Screen size: 80x43, 80x50 and the VESA text modes |
| `3e7523f` | DE 0.8: version, changelog, manual |
| `3c2105c` | A comment in DOS.C made true |
| `b7a64bb` | TOUR.md follows 0.8 |
| `0f2ab20` | FILE and the library's other types; brackets at 4.5:1 |
| `2176dae` | Two views side by side (VIEW.C) |
| `5e42729` | Two views in the documents |
| `f14b07c` | Brackets drawn as plain text; types light cyan again |
| `25e2d9a` | Function hints (HINT.C) |
| `3d4599c` | Sessions, DE.SES (SESSION.C) |
| `08c57cf` | Options > Trim line ends on save |
| `ddbb35c` | The mouse wheel |
| `a4cba92` | Hints, sessions, trim and the wheel in the documents |
| (this one) | This report |

## What was built

**Colours.** Four new roles: `A_FUNCTION` (a name followed by `(`),
`A_OPERATOR`, `A_CONSTANT` (names in capitals, `NULL`, `EOF`, `nullptr`)
and `A_ESCAPE` (escapes and printf's conversions inside strings, strictly:
no space flag, so "100% sure" is no conversion). Types also come from the
name after `struct`, `union`, `enum`, `class`, `typename`, a name ending in
`_t`, and library types in capitals (`FILE`, `DIR`, `WINDOW`). `#define
NAME` colours the name; labels and `goto` targets are coloured as
assembly's labels. Pascal gets functions and operators; assembly, BASIC
and make get operators. Left out: the program's own `typedef` names, as
no index of the project exists to ask while drawing.

Final rows (text kw type comm str num pre sym func op const esc):

| Row | Before (0.7) | After |
|-----|--------------|-------|
| Borland | 1E 1F 1B 17 1A 1D 1C 1E (sym = text = yellow) | 17 1F 1B 13 1A 1D 1C 17 1E 1F 1D 1F |
| Dark | 1E 1F 1B 17 1A 1D 1C 1E | 17 1F 1B 19 1A 1D 1C 17 1E 1F 1D 1F |
| Light | 1E 1F 1B 18 1A 1D 1C 1E | 1E 1F 1B 18 1A 1D 1C 18 14 1F 1D 1F |

A test measures, on the PC's colours, Midnight, Paper and Solar, each
role's WCAG contrast with the window (3:1, comments 2.5:1, brackets
4.5:1; lowest is 3.1:1, comments on Midnight) and the CIE76 difference
between roles that stand side by side (at least 15; lowest 16.5).

**Screen sizes.** Options > Screen size lists 80x25, 80x43, 80x50 on a VGA,
and the VESA text modes 108h to 10Ch the card lists and can show. Saved as
`screen=` in DE.CFG. DOS gets its size, font and colours back on every way
out (end, a program run, Alt+F5, atexit, crash signals); the mouse's
ranges are set after each change. On DOSBox-X's S3 all eight were offered
and each was seen working.

**Two views.** Window > Split (Ctrl-\), Other view (Alt-F6), a click in a
view. The active view keeps its place in its `Buffer`; the other view is a
`Buffer *` and a `Place` in VIEW.C, put into its buffer only while drawn.
BUFFER.C calls `view_moved` on each change so the other view stays on its
text. A view needs 38 columns of text and numbers; narrower screens end
the split.

**Function hints.** HINT.C walks back up to 20 lines from the cursor,
counting brackets and depth-0 commas and skipping what is coloured as a
string or comment, to the open `(`. The signature is a definition or
prototype in the file, the other open files, or a header the file includes
with quotes, then the reference. Chosen over scanning the project's files:
it needs no disk reading per key, and finds what a learner's own headers
declare. A name is looked up once and kept until a save or a build; a key
that changes nothing in the 20 lines looked at costs 20 additions.
Measured on Linux with a 3,000-line file: first lookup 0.4 ms, a move
inside a call 0.5 microseconds.

**Sessions.** DE.SES, `key = value` lines, in the project's folder: written
when DE ends, on Save all and on each build; read at the start (no file
named: the session; a file named: the session, then that file in front).
Read defensively: a wrong first line means no session, unknown keys are
skipped, missing files left out, numbers clamped. `.SES` is not in
DOSDev's list of source extensions (`projects.rs`, `SOURCES`).

**Small touches.** Trim line ends on save (off at first, one undo step).
The mouse wheel (CuteMouse's 11h), three lines a step, the view under the
pointer. Not done: lighting the word under the cursor (the row cache
would need the word in its key, and no background was found that keeps
every syntax colour readable on all four palettes).

## Tests

`make test`: 448 passed, 0 failed (0.7: 357). Groups added: syntax rules,
contrast on every palette, screen sizes (every size from 80x25 to 132x60:
editor, dialogs, manual, lists), two views (at 80x25, 132x43, 132x60, a
build while split, a narrow screen), function hints, sessions, trim, the
wheel. Most were written before their code; the colour-row tests failed
first against the old rows. The cross build has no warnings; `make`,
`make test`, `make package` and `make clean` work with GNU Make 4.3 and
4.2.1. `DE /CHECK` in DOSBox-X writes `DE 0.8 ok`.

`build/DE.EXE` is 1,166,302 bytes with `-g` (0.7: 1,060,812).

## Seen in DOS (DOSBox-X, svga_s3)

Each screen size, and DOS's screen back after leaving; a build and a run
at 132x50; the colours on all four themes; a split at 80x25 and 132x50;
a hint from a project header and from the reference; DE ending with a
split, then started with no file and coming back the same.

## Not verified

- The mouse, at any size, in a split, and the wheel: the key typing tool
  cannot move or click the mouse.
- Ctrl-\ and Alt-F6 typed (menus were used: the tool cannot chord).
- The crash handlers and atexit restoring the screen.
- A real VGA, and a real 486's speed for hints and two views.

## Review and fixes

The review found no lost text; its 20,000-key two-view test and the
fuzzing of `syn_line` and hints were clean. Each finding was checked
first, then fixed test-first, in its own commit:

| # | Finding | Commit | What was done |
|---|---------|--------|---------------|
| 1 | A session's column clamped to the wrong line; hints then read past the line | `8dcb077` | Line, column and top are kept per file and put in range when its block ends (the other view too). Hints never read past a line whatever the cursor, and skip lines over 2,000 characters. The reviewer's case is a test. |
| 2 | A failed size change left `scr` at the old size | `81ee7fb` | `scr_sync` after every size change (failed or not), after Alt-F5, after a program, and at each paint. The host platform can fail a change and come back from Alt-F5 another size; tested with a split. |
| 3 | `LONG_MIN - 1` in the session reader | `8dcb077` | Numbers are put in range before any arithmetic. |
| 4 | 16 session files left no room for the file named | `8dcb077` | With a file named, the session opens at most 15. Tested. |
| 5 | Documents; crash colours | `2c04eb7` | A crash or an early exit now calls `give_screen` whenever DE has the screen: size, font, colours, blinking, cursor and DOS's text go back (DOS.C is only type-checked on Linux, so this was checked by reading, not by a test). CHANGELOG, DE.TXT (19 lines, not 20) and TOUR.md corrected; every quoted block and reference checked. |
| 6 | Preprocessor next to function on Paper (ΔE 8.4) | `02b05db` | The pair is in the test; Paper's preprocessor is grey. |
| 7 | The wheel moved the cursor | `37f1a96` | Only the view moves; cursor and selection stay, out of sight if so, and the next key that moves or types brings the view back. The other view is only kept inside its file when drawn, no longer scrolled to its cursor. |
| 8 | Hint caches | `5fef098` | Headers kept in memory (8, 64 KB); a save forgets only what it touched; names kept per file looked from (static functions); long lines skipped. A read counter test. |
| 9 | Session paths in lower case | `8dcb077` | The file's name is written in the case it was opened with (seen in DOS: `MAIN.C`). |

Also: Alt-F6 brings the newly active view inside its file if a reload
shrank it (the reviewer's S1).

`make test`: 466 passed, 0 failed. All make targets work with GNU Make
4.3 and 4.2.1; the cross build has no warnings. In DOS: a hint in a split
at 132x50, back to 80x25, quit (DOS's screen back), and the session
coming back with the split and `MAIN.C` in its case.

## DE 0.8.1: the mouse pointer in the VESA sizes

The owner found the mouse pointer missing in 80x60 and the 132-column
sizes, though presses landed. Confirmed in DOSBox-X's S3: the screenshots
of 0.8 at 132x50 have no pointer, those at 80x25 do. The INT 33h driver
draws its text pointer only in the BIOS's text modes; in a VESA mode its
"show pointer" draws nothing.

DE now draws the pointer itself, in every size (one path, so it looks and
behaves the same everywhere, and drawing no longer hides and shows the
driver's pointer around each update). The driver's pointer stays hidden.
DE's has the driver's look (AND 77FFh, XOR 7700h). It is never in `scr`:
`show` puts it on the copy shown, and a mouse move with no key pressed
writes two cells (`plat_cell`): the one left, from `scr`, and the one
reached. Host tests: it appears where the mouse is, a move writes two
cells, no trail when the screen changes under it, it shows over dialogs,
and a size change forgets it until the mouse reports again.

Seen in DOS with the X pointer moved by XTest: the pointer follows the
mouse at 80x25, 80x60, 132x43 and 132x60, reaches the last row and
column, a click on Options at 80x60 opens the menu, and a click in the
right view of a split at 132x60 makes it active with the cursor where
clicked. The driver reports cells of 8 by 8 virtual pixels in every size,
as DE sets its ranges. The wheel did nothing: DOSBox-X's driver has no
CuteMouse wheel, so it is harmless there; a real wheel is still not
verified. `make test`: 473 passed.
