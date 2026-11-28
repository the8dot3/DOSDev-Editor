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
- In DOS, a session's paths come back in lower case (`main.c`), as
  DJGPP's `_fixpath` gives them; harmless, as DOS ignores case.
