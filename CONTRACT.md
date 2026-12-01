# How DE and DOSDev work together

DE runs by itself. DOSDev starts it, and DE follows what DOSDev tells it in
these ways. DOSDev's side of each is in DOSDev's documentation.

## Command line

    DE [FILE ...]
    DE +LINE FILE
    DE FILE +LINE
    DE +LINE:COL FILE /LOG:BUILD.LOG

DOSDev opens a file at a line with `DE +LINE FILE`, for F4 and for the
errors a build lists. Since DE 0.10, `+LINE:COL` (or `FILE +LINE:COL`)
also goes to the column, counted as GCC 11 and later count it, which is
how DOSDev's Linux build reports it: 1 is the first, and a tab goes to
the next multiple of 8 (GCC's `-ftabstop`), so the cursor lands on the
character GCC meant in a line with tabs. (DJGPP's GCC 9, in DE's own
builds in DOS, counts bytes; Open Watcom gives no column.)

Started at a line, DE reads the project's `BUILD.LOG` (the folder with
`project.ini`, or the file's own) as the messages of a build, if the log
is at least as new as the file: the line is marked in the gutter, its
message is on the status line, and F7 and F8 list and step through the
log. A file changed after the build has a log that may point anywhere,
and is not read. `/LOG:NAME` (any case) names a log to read whatever its
age. For an error from DOSDev's list, `DE +25:5 MAIN.C` in the project's
folder is all it takes. The older forms work as before. `DE /SPEED FILE` times the editor and is not used by
DOSDev.

    DE /CHECK FILE

`DE /CHECK FILE` is for a build to prove that the DE.EXE it made starts. It
needs no keyboard. DE sets the screen up as at a normal start, puts it back,
writes `DE 0.10.3 ok` and a line feed (not a carriage return) in FILE, and
ends with exit code 0. If it cannot start, or cannot write FILE, it says why
on the error output and ends with exit code 1. The number is DE's version.

## Environment

DOSDev sets these in every DOSBox-X start:

- `DOSDEV_PALETTE`: 96 hex digits, the red, green and blue bytes of the 16
  text colours. DE 0.5 and later read it when Options > Colours is Follow DOSDev. DE
  sets the colours through the VGA BIOS, and puts back the ones it found
  when it ends and while a program it runs has the screen. A value that is
  missing, or is not 96 hex digits, is not used.
- `DOSDEV_THEME`: the name of DOSDev's theme. DE does not read it.
- `DOSDEV_BACK`: set to `1` (exactly; since 0.10.1, as TK reads it) when
  DOSDev starts DE itself. DE 0.10 and later then have two ways out: File > Exit to DOSDev
  (Alt-X) ends DE with exit code 100, and File > Exit to DOS with 0.
  DOSDev runs `IF ERRORLEVEL 100 EXIT` after DE, so 100 closes the DOS
  session. Without it, Exit (Alt-X) ends with 0, as before. Every way out
  asks first about changes not saved. Since 0.10.2 the programs DE runs
  (Ctrl-F9, Debug) see `DOSDEV_BACK` empty, and DE puts it back after.
  `DOSDEV=1`, set in every DOSDev session, DE does not read.
- `DOSDEV_SCREEN`: the screen size DOSDev's user chose, as `COLSxROWS`
  (`132x50`); absent for DOS's own size. DE 0.9 and later use it at the
  start when `DE.CFG` has no `screen` of its own, and the display offers
  it. Anything else in it is passed over.

DE also reads `INCLUDE` and `DJDIR` to find headers for F12 on an
`#include` line: the project's compiler's first (since 0.10). A project
whose `debug` is GDB, or whose `project.ini`, `Makefile` or `BUILD.BAT`
names gcc, is DJGPP's (`DJDIR`'s include folder); one with WD, or wcl,
wcc or owcc, is Open Watcom's (`INCLUDE`). With neither, DJGPP's if
`DJDIR` is set.

## BUILD.BAT (since 0.10.2)

DOSDev 0.21.2's incremental BUILD.BAT carries the line
`REM dosdev-build: 2` in its first 5 lines. For such a BUILD.BAT DE judges
a build by the last line it prints, not by the program's time nor its
exit code: `dosdev-build: ok, ...` is a good build, and what follows
`ok, ` (`built MAIN.EXE, compiled 1 of 9 files`, `MAIN.EXE is up to
date, nothing to compile (9 files)`) is shown on the status line;
`dosdev-build: failed` is a failed one. make's `make: *** [...] Error 1`
is then not counted as an error. Project > Rebuild all (Shift-F9) runs
the build command with ` ALL`. Without the marker, builds are as before. (The strings are in one place, PROJECT.C, beside
`incremental`, to match DOSDev's BUILD-CONTRACT.)

## File names

Since DE 0.10.1, a name typed in Open or Save as, or given on the command
line or in DE.SES, is found in its folder by these rules: the name as it
is if the folder has it exactly; else the one name there that differs
only in case; with two or more such, the name as typed; with none, a new
8.3 name in capitals (`NOTES.C`), except one whose name part is
`makefile` in any case; a longer name as typed. DE never renames a file
on disk by its case, and Save as writes only the buffer's own file or
the one its question named. Since 0.10.2 a save writes the file's
recovery copy (NAME.EX~) first, then the file in place by its name,
never removing it to rename onto it, and deletes the copy after; no
NAME.$$$. Started by DOSDev, DE runs DOSBox-X's `RESCAN X: /Q` for the
file's drive before Open and Save as (at most once a second), its output
into DERESCAN.TMP in TMP.
File > Exit to DOS, from DOSDev,
writes `This is a DOS prompt: type EXIT to go back to DOSDev.` before
the prompt.

## Recovery copies

Since DE 0.10, while a file has changes not saved, DE keeps a copy of it
beside it: the name with the extension cut to its first two letters and
`~` added (`MAIN.C~`, `GAME.CP~`, `README.~` with no extension), or, when
that is taken, the first letter and a digit (`MAIN.C0~` to `MAIN.C9~`).
A file with no name gets `UNTITLnn.~` in the project's folder (or the
folder DE was started in). While one is written it is `...$` (the last
`~` made `$`), renamed when whole. Every name ends in `~` or `$` after the
dot: DOSDev should leave `*~` and `*.??$`/`*.?$`/`*.$` of DE's out of
copies, archives and a project's `.gitignore` (simplest: `*~` and
`*$`). The first line is `DE recovery copy of ` and the owner (the file's
full path, or `UNTITLED run.n`); the last is `DE recovery end LENGTH
CHECKSUM`. A `$` copy whose `~` name is free or damaged is a whole copy
whose rename was cut off: the next DE moves it to a free `~` name and
offers it. DE removes a copy on a save, a close and when it ends; one
left behind means DE ended without that: the next DE offers it.

## project.ini

DE finds the project as the folder with `project.ini`, looking from the
file's folder upwards. It reads only these keys, from any section:

| Key        | Use in DE                                                        |
|------------|------------------------------------------------------------------|
| `name`     | The project's name                                               |
| `build_on` | `dos`: F9 uses `build`. Anything else: F9 uses `BUILD.BAT`       |
| `build`    | The build command, when `build_on = dos`                         |
| `run`      | The command Ctrl-F9 runs                                         |
| `output`   | The program the build makes, checked after a build               |
| `debug`    | The command Project > Debug runs                                 |

Lines that start with `#`, `;` or `[` are skipped. Commands set in Project >
Commands come before `project.ini`, until DE ends.

## BUILD.BAT

A project folder with a `BUILD.BAT` is built by it, in the Workbench, when
`project.ini` does not name a DOS build. DE shows the compiler's messages and
F7 and F8 go to each. DE's own `BUILD.BAT` makes `BUILD\DE.EXE`.

## LIBS/NAME/INCLUDE

A project keeps its libraries in `LIBS\NAME`, with their headers in
`LIBS\NAME\INCLUDE`. F12 on an `#include` looks in the file's folder, the
project's folder, each of these `INCLUDE` folders, the folders on `INCLUDE`,
and `DJDIR\include`, in that order. Find in files leaves `LIBS` out.

## DE.CFG

DE keeps its options in `DE.CFG`, in the folder `DE.EXE` is in. It is a text
file of `key=value` lines: `numbers`, `spaces`, `indent`, `tab`,
`autoindent`, `colours`, `suggest`, `fastkeys`, `hints`, `session`, `trim`,
`uses`, `guide`, `whitespace` and `screen` (the screen size, as `COLSxROWS`, such as `132x43`; only when
one was chosen). DOSDev does not write it.

## DE.SES

In a project's folder, DE writes `DE.SES`: the files that were open, as
`key = value` lines (DE.TXT, "Options and colours"). It is DE's own; `.SES`
is not an extension DOSDev counts as a source, so it never makes a project
look changed since its last build. DOSDev may leave it out of copies. It
also holds the breakpoints and bookmarks (`breakpoint = FILE:LINE`).

## DE.GDB

Project > Debug writes `DE.GDB` in the project's folder when the debug
command is GDB and breakpoints are set in the project's files: GDB
commands (`break PATH:LINE` lines, PATH from the project's folder with
`/`, then `run`), its first line `# Written by DE ...`. A `DE.GDB` that
does not start so is the user's, and DE writes `DE-BP.GDB` instead. DE
puts `-x DE.GDB` in the debug command after GDB's own options and before
`--args` or the program, writes the file again each time, and removes one
it wrote when there are no breakpoints. `.GDB` is not a source
extension; DOSDev may leave `DE.GDB` and `DE-BP.GDB` out of copies.

## de-VERSION.ddev

`make ddev` makes DE as a DOSDev package: module id `de`, as DOSDev's
built-in DE module, origin `yours`, with `E:\BIN\DE.EXE` (stripped), the
manual in Docs and the source in Docs > sources. DOSDev 0.17.1 adds it
only in place of its built-in DE (`add --replace`); it then uses this
one. `dist/` holds the package built from a commit, with `SHA256SUMS`.

## Build interface

DOSDev builds DE with `make -C <source> CC=i586-pc-msdosdjgpp-gcc
OUT=<folder>`, and takes `<folder>/DE.EXE`. `OUT` and `CC` are the Makefile
variables that name the output folder and the compiler.
