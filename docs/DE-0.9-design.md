# DE 0.9: design note

Written before the code. What the owner asked for, and how DE will do it.

## Keys (checked against DE's key map and what the BIOS delivers)

| Key | Does | Menu |
|-----|------|------|
| F5 | Toggle a breakpoint on the cursor's line | Project > Toggle breakpoint |
| (menu) | List breakpoints: Enter goes, Del removes, first line "Remove all" | Project > Breakpoints... |
| Ctrl-F2 | Toggle a bookmark | Search > Toggle bookmark |
| Shift-F2 | Next bookmark in the file (wraps) | Search > Next bookmark |
| Alt-F2 | Previous bookmark (wraps) | Search > Previous bookmark |
| (menu) | List bookmarks in every open file | Search > Bookmarks... |

F5 is free (Alt-F5 is the user screen). Alt-B/N/P are not used because
Alt+letter opens menus (Alt-P is Project). The BIOS gives Ctrl-F2 (scan
5Fh), Shift-F2 (55h) and Alt-F2 (69h) as their own keys.

## Marks: breakpoints and bookmarks (MARKS.C)

One list for both kinds, like the compiler messages: each mark has a
file (absolute path), a line and a kind, and points at the open buffer
when the file is open. They live while DE runs even for closed files
(a breakpoint must not vanish because its file was closed), follow their
line through every insert and delete (BUFFER.C already tells the
messages and the other view; it tells the marks too), and are written
to DE.SES as `breakpoint = FILE:LINE` and `bookmark = FILE:LINE` lines.

The gutter gets a mark cell: its last column, which today is the space
after the number. A breakpoint is a dot (07h) in red, a bookmark an
arrow (10h) in yellow (each theme row its own pair), both on one line is
the arrow in the breakpoint's red. Error and warning marks keep colouring
the number, so all three can be seen together. With line numbers off, a
file that has marks gets a one-column gutter for them.

## GDB

Project > Debug builds if needed, then runs project.ini's `debug =`
command in the project's folder. If its program is GDB and the project
has breakpoints, DE writes DE.GDB there:

    # Written by DE for Project > Debug: its breakpoints. DE writes it again each time.
    break MAIN.C:12
    break GAME.C:40
    run

and runs `GDB -x DE.GDB MAIN.EXE` instead of `GDB MAIN.EXE`. A file is
named by its name alone: GDB matches a name against the end of the
source paths it knows, and DJGPP's GDB compares names in any case. With
no breakpoints, Debug is as before and DE.GDB is not written (an old one
is deleted). Another debugger (WD, FP, LDEBUG) gets no breakpoints, and
DE says so once. DE cannot tell whether the program was built with -g
from what it knows; the manual says it needs it. To verify in DOSBox-X
with the payload's DJGPP 2.05 GDB 8.0.

## Other uses of the word under the cursor

When the cursor is on an identifier of 2 or more characters that is not
a keyword or built-in type, and not in a comment or string, every
whole-word use of it in code on the visible lines gets the theme's mark
background, keeping its syntax colour: colour 0 in Borland blue and the
dark palettes (black; on Midnight #101318, on Solar #00141a), colour 9 on
Paper. Text, function, type and constant colours were measured on these:
at least 3:1 everywhere (Paper 3.0, the closest). The row cache's key
gains a hash of the marked word, so lines are drawn again only when the
word changes. Options > Mark the word's other uses; default decided
after looking at it in every theme in DOS.

## Column guide; tabs and spaces

Options > Guide at column: off, 72, 80, 100, 120 (default off). The cell
at that column gets the mark background where the line reaches it, and a
dim vertical bar (B3h) where it doesn't. Options > Show tabs and spaces
(default off): a tab's first cell shows an arrow (1Ah), a space at a
line's end a dot (FAh), both dim. Both are in the row cache's key.

## DOSDEV_SCREEN

At the start: DE.CFG's `screen=` wins; else DOSDEV_SCREEN=COLSxROWS if
it parses and the display offers it; else DOS's size. Options > Screen
size gets a first line, "DOSDev's setting (132x50)" or "DOS's own size"
when the variable is absent, which forgets DE's own choice.

## Files

MARKS.C (breakpoints, bookmarks, DE.GDB, their lists), the rest in the
files that own each part. New colour roles at the end of the list:
A_BREAK, A_BOOKMARK, A_USES, A_GUIDE.
