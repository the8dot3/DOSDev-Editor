# Changelog

## 0.14.6

- A build's error is listed once. A compiler that says its errors on
  the screen and also writes them to a file its BUILD.BAT adds to
  BUILD.LOG (Open Watcom, from DOSDev 0.35: each file's .ERR) was
  listed twice, once from each. A line BUILD.LOG repeats from what the
  build said is now left out; what one of them says twice (g++ says a
  note again for each error) stays.

## 0.14.5

- A lesson you are working through stays put. If the project's lesson
  was beside the text when you left DE, it is beside the text when you
  open the project again, at the step you were on; one you closed
  stays closed. (The project's DE.SES keeps it: `lesson = 1`.) Made
  for projects that are built and run from DOSDev's menu, where every
  look at the result means leaving the editor.

## 0.14.4

The Learner reads better (DL 0.3.1).

- A long line of code in a lesson is carried on after a space, four
  columns further in, and no longer cut in the middle of a name.
- A lesson's opening step ends with a list of its steps, each with its
  kind (Idea, Build, Check, Try).
- A name in a sentence is shown in the page's own colours instead of
  as a block of the editor's, and words in *italics* stand out.

## 0.14.3

- A lesson not begun shows itself. When DE starts in a project whose
  lesson has never had a step turned, the lesson is beside the text
  already, with the keys still in the text. So a project made from a
  lesson, or put on a course's next chapter, opens with the page to
  read on screen. Once a step is turned, the Learner waits for Alt-L
  as before.

## 0.14.2

- Alt-L is the Learner too, beside F4. DS, DX and DOSDev Paint now have
  the Learner, and F4 means something else in two of them, so Alt-L is
  its key in every DOSDev program. F4 works in DE as before.

## 0.14.1

The Learner reads more than the project's lesson.

- F4 is the Learner. It still starts with the project's lesson; C
  lists everything else there is to read: the project's own notes, and
  DOSDev's lessons, guides and manuals. Each keeps its own place, so
  going from a lesson to a manual and back loses neither.
- A project with no lesson starts at the list, where 0.14.0 said
  there was nothing to show.
- Manuals in plain text read well in a narrow panel: paragraphs are
  wrapped again, and a table of keys keeps its two columns.
- A lesson is its project's: a file of another project brings that
  project's lesson. A manual stays whatever is edited.
- DL is 0.2.0, from its own repository (DOSDev-Learner); its licence
  is DLLICENS.TXT (0.14.0 called it TKLICENS.TXT).

## 0.14.0

The lesson beside the code. A project made from a lesson or a course
has the lesson's text in its folder, as LESSON.MD, and F4 shows it
down the right side of the screen, a step at a time, so the page being
read and the code being written are on one screen.

- F4 shows the lesson with the keys in it; Esc goes back to the text
  and leaves it showing; F4 from inside takes it away. These are the
  Files panel's manners.
- Alt-. and Alt-, turn to the next step and the one before from the
  text, without leaving the code.
- Shift-F4 gives the lesson the whole screen, and Esc flips back. A
  screen too narrow for both does that by itself.
- The step you are on is kept in the project (LESSON.PLC), for DE and
  for DOSDev.
- The reading is done by DL, the DOSDev Learner's core, shared with the
  Toolkit: src/DL.H and src/DL.C, under the Toolkit's zlib licence
  (TKLICENS.TXT). DE's own part is src/LEARN.C.

## 0.13.2

Speed, all through the program. Every kind of key and every command
was timed in DOSBox-X and profiled; these are the ones that were doing
work they had no need to do. Times are on a 2,800-line file in a
project of 40 files, on a 132x60 screen.

- Typing drew the whole screen again at every letter. The word under
  the cursor is lit wherever else it is used, and each letter typed
  makes a new word; now only lines that have the word are drawn again.
  Typing with suggestions: 2.4 ms a key to 1.2.
- The search for suggestions tested every letter of all 1,400 names in
  the reference before asking whether a name began like the word. Now
  it asks that first: the search is four times quicker.
- Opening a file: 209 ms to 16. DE asked the disk for each of the 22
  names a recovery copy could have. One look at the folder now says
  whether any is there. The same at a start, where it asked for 200.
- F12 (go to definition) took over a second every time: it read and
  parsed every file of the project. It now keeps what it found. The
  first F12 in a project still takes that second; after that, 50 ms.
  What is kept is checked against the disk, and a file DE saves is
  always read again.
- Saving a small file: 50 ms to 35. Save no longer reads project.ini
  again, nor asks the disk about headers it already holds.
- Looked at and left alone, because they are already quick: moving and
  scrolling (0.9 ms a key, of which DE's own work is a quarter), the
  menus and dialogs (2 to 7 ms), the Symbols list (16 ms).

## 0.13.1

Speed. Nothing new to learn: the same DE, quicker where it was slow.
Measured in DOSBox-X on a 2,700-line file in a project of 40 files.

- The Files panel comes up ten times faster (330 ms to 33). It asked
  the disk about every name a second time to learn whether it was a
  folder; the folder's own listing already says.
- With the Files panel showing, every key no longer goes to the disk.
  DE looked for project.ini again at each drawing; now the answer is
  kept until a file is saved or a program has run.
- File > Open's list comes up twenty times faster (144 ms to 7), for
  the same reason as the panel. Find in files and the search for a
  name's definition ask the disk less too.
- Going to another open file: 28 ms to 4.
- A split view draws more than twice as fast. Two views on a tall
  screen had more lines than the store of drawn lines could tell apart,
  so most were drawn again at every key. The store is four times the
  size and a line has two places it may sit. It now also serves screens
  up to 160 columns wide (132 before).
- DE asks DJGPP's stat only for what it uses. Before, every question
  about a file also opened it to see whether it was a program.
- Started from DOSDev 0.28.1 or later, File > Open no longer starts
  RESCAN first (a program's start, up to half a second): DOSDev says
  its drives are never out of date.
- DE /SPEED also times the split view, the Files panel and going to
  another file.

## 0.13.0

The Files panel.

- Ctrl-E (Window > Files panel) lists the project's folder down the
  left side: folders that open and close, the file being edited
  marked, files with unsaved changes starred. Enter or a mouse press
  opens a file; Esc goes back to the text; Ctrl-E again closes it.
- The text, the split and the debugger's panel share the screen with
  it. The project's session remembers that it was showing.
- Fixed, from 0.12.0: the debugger said every program was "built for
  speed" and offered to rebuild it, because the compiler's own helper
  library (libgcc), which is optimised, was counted with your files.

## 0.12.0

A debugger inside the editor.

- Alt-F9 (Project > Debug) starts a DJGPP program, C or C++, inside
  DE. It stops at your breakpoints (F5), or at main's first line, with
  the line lit and a Variables panel under the text.
- F8 runs a line, F7 goes into a function, Shift-F8 leaves it, F4 runs
  to the cursor, F9 runs on, Ctrl-F2 ends the program, Alt-F5 shows
  its screen. Ctrl-Break stops a program that won't come back.
- The panel shows parameters, variables and globals: numbers,
  characters, floats, pointers, strings, arrays and structs. What the
  last step changed is in another colour.
- Ctrl-F7 watches a variable or a part of one (`values[i]`,
  `player.x`, `list->next->value`, `*p`). Alt-F7 changes a value in
  the stopped program (`i = 0`).
- A crash stops on the line that did it, with the variables to look
  at, and DE goes on.
- A graphics program's screen and palette are kept and put back
  around each stop.
- Build for debugging or for speed: the `FOR` line of a DOSDev
  project's BUILD.MK, changed with Project > Build for... The debugger
  offers to rebuild a program that was built for speed.
- `DE /DEBUG FILE` opens a file and starts the debugger.
- GDB is still there: Project > Debug in GDB.
- C++ too: a class is shown as its members, a reference as where it
  points.
- TOUR.md has a new section, 8.13, on how the debugger works.

## 0.11.0

The editor grows towards an IDE: finding your way around a project, and
completion that knows your own code.

- Ctrl-P filters project files by relative path. Alt-Left returns to
  the previous location. The project frame and status bar show the
  project name and the build and run keys.
- F7 keeps Build and Search separately. Tab switches lists. F8 resumes
  each list independently and searches leave compiler markers intact.
- C and C++ completion uses common declarations and quoted headers.
  Ctrl-Space still lists ordinary words. Tab only takes visible suggestions.
- Buffered mouse wheel steps count as pending input.

## 0.10.3

The mouse, from the owner's first days with 0.10.2.

- A click is where the button went down and where it came up, as the
  mouse driver saw them (INT 33h functions 5 and 6), not where the mouse
  has got to by the time DE looks. A click and a quick move away
  selected text from the click to the mouse; two quick clicks could be
  taken as one drag from the first to the second.
- A click in the other view (split) lands on the line under the
  pointer. The view was first taken back to its old cursor when the
  wheel had scrolled it away, so the click went somewhere else.
- The scroll bar's mark shows where the view is, so the wheel moves it.
  It showed where the cursor was, and stood still until a click. A press
  on the bar takes the view there.

## 0.10.2

From the second round of walk-throughs of DOSDev (0.21.1), a beginner's
and an experienced programmer's.

- A save can no longer lose a file. It writes the file's recovery copy
  (NAME.EX~) first, then the file in place by the name it was opened by,
  and deletes the copy once the file is written; it never removes a name
  to rename onto it. A save that fails, or is cut short, leaves the copy,
  offered at the next open; if the copy can't be written, the file is
  not touched. No .$$$ any more. (Twins made on Linux while DE was open: DOSBox-X's listing
  didn't show the new one, the remove and the rename reached different
  files, and one was gone.) Started by DOSDev, DE also has DOSBox-X read
  the folder again (RESCAN) before Open and Save as, so it sees such a
  file and warns about the twin.
- DOSDev 0.21.2's incremental BUILD.BAT: a build with nothing to do is a
  good one; the status line says which build ran, in BUILD.BAT's words
  ("Built MAIN.EXE, compiled 1 of 9 files", "MAIN.EXE is up to date,
  nothing to compile"); Project > Rebuild all, Shift-F9 (BUILD ALL). OBJ is
  left out of Find in files. An old one-line BUILD.BAT builds as before.
- The linker's messages go to their lines: "multiple definition of"
  (with a note for "first defined here") and "undefined reference to",
  also after the object's name and DOS's drive; collect2's line is no
  longer counted as the error. Up and Down in F7's list pass over the
  quoted source lines and carets.
- Save as's "Replace it?" has No lit.
- A Free Pascal build adding to BUILD.LOG lists only what it added; a
  log made afresh is read whole.
- The reference's first entries (printf, scanf, fgets, getch, kbhit,
  rand, strlen, strcmp) each have an example; scanf's shows the &.
- A build's marks fade when their file is saved after a change, and a
  message too long for the status line says F7 shows it all.
- GDB starts under a line saying its text is hard to read if the program
  stops in a graphics mode.
- A program run from DE sees DOSDEV_BACK empty, so a Toolkit program
  shows its own one Exit.

## 0.10.1

Fixes from two walk-throughs of DOSDev 0.21.0, one by a beginner, one by
an experienced programmer.

- File names keep the folder's case. `stats.c` typed in Open or Save as
  when the folder has `STATS.C` is `STATS.C`, so the file is never
  renamed on disk (on a long-name drive DE used to save it as typed, and
  the Linux-side build then lost it); a new 8.3 name is kept in
  capitals, as DOS would (`Makefile` excepted); a longer one as typed.
  The command line and DE.SES follow, and so do recovery copies.
- Ctrl-F9 builds first when a file was saved since DE's last build, not
  only when the clocks say a source is newer, and says "Built, then
  ran". A run starts on a cleared DOS screen.
- A message's mark goes when its line is changed. The lit message in
  F7's list is wrapped whole; the status line leaves out its FILE(LINE)
  so "did you mean 'power'?" fits.
- A crash under Ctrl-F9 that leaves DJGPP's traceback: SYMIFY reads it
  and DE goes to the line, saying where.
- Project > Debug is Alt-F9 (free in DE and in DOSDev's DOSBox-X keys).
- File > Exit to DOS from DOSDev leaves "This is a DOS prompt: type EXIT
  to go back to DOSDev." at the prompt. DOSDEV_BACK counts only when it
  is exactly 1, as TK reads it.
- Find in files leaves out BUILD.LOG, DE.SES, DE.GDB, DE-BP.GDB and
  recovery copies. Started at an error, the first F8 goes to the next.
- Replace with nothing found says "Not found".
- After the review: when two names differ only in case, the exact one
  wins, and with two in other cases and none exact DE keeps the name as
  typed; Save as names the file it would replace. A failed build leaves
  the next Ctrl-F9 building, each project its own. F7's lit message is
  read whole up to 2,000 characters (Right and Left scroll it), clicks
  go by drawn rows, and a log line over 511 characters is one message.
  SYMIFY runs in the project's folder on its program. A message's mark
  comes back on Ctrl-Z, survives trimming, moves down with Enter at the
  line's start; F8 passes a message seen to.
- Where a folder holds two names that differ only in case (made on
  Linux), DOS reaches only one of them (seen in DOSBox-X): DE says so on
  opening such a file and asks before saving it, No first.
- After the second review: Save as asks whenever DOS would replace a
  file, also a name the folder doesn't list as typed (a short alias,
  LONGFI~1.C; `notes.` beside NOTES; a long name cut to 8.3 where long
  names are off), as DE 0.10 did. A recovery copy goes to its file only
  when that is sure; with a twin there it is not offered at all, and
  stays on disk, untouched (the status line names it). The twin Save
  question says one of the two files may be replaced or lost. Copies are looked up, never put in capitals, so
  `low.c`'s `low.c$` is found. A name opened again in another case is
  the same buffer (unless the folder holds both). The lit message's
  2,000 characters all show at 80 columns. A deleted line's mark comes
  back with Ctrl-Z. No to the twin question says why on the status
  line; the twin warning is no longer hidden by "is a new file".

## 0.10

Ironing out, after a tester's working day in DOSDev 0.20.1 with DE 0.9.1:
no feature taken away, nothing big added.

- Two ways out when DOSDev starts DE (`DOSDEV_BACK=1`): File > Exit to
  DOSDev (Alt-X) ends with exit code 100, which closes DOSDev's DOS
  session; File > Exit to DOS ends with 0 at the prompt. Typed at a
  prompt, one Exit, as before.
- Replace goes round from the cursor to where it began, as Find does,
  and says how many it replaced after going round. Find and Replace have
  Whole words (Alt-W in the box), kept for the session.
- `DE +LINE:COL FILE` goes to the column; `/LOG:BUILD.LOG` reads DOSDev's
  build log as the build's messages, so an error opened from DOSDev's
  list is marked and shown at once.
- F12 on `<stdio.h>` opens the project's compiler's header (DJGPP's for
  gcc or GDB, Open Watcom's for wcl or WD), as C from a C file.
- The Building box counts the seconds a build takes (a small INT 1Ch
  handler while it runs).
- Recovery copies: a file with changes not saved is kept as NAME.EX~
  beside it at calm moments, removed on save, close and exit, and
  offered by the next DE if DOSBox-X was closed under it (Open it, Keep
  the file, or Show both side by side). Options > Keep recovery copies.
  After the review, rebuilt around six rules (RECOVER.C, tested one by
  one, and by 1,200 random steps with DE killed 104 times): a copy is
  its owner's alone (no two files or nameless buffers share one); an
  unanswered copy is never overwritten; an adopted one stays until saved
  or let go; copies are written whole (a temporary name, then a rename,
  with a length and checksum checked before any offer); an emptied file
  is recovered; undo deletes nothing, and Open it keeps marks and place.
- A new file follows its project: Ctrl-N in a C file with LF is C with
  LF; a new NAME.C takes the line ends of the files beside it. File
  names show as they are on the disk (MAIN.C, not main.c). Ctrl-Space
  in a string or a comment lists nothing.
- The mouse: a drag too fast for its moves to be seen selects up to the
  release; a click between two looks at the mouse counts (the driver's
  press count). The wheel reaches DE in DOSBox-X only with
  `mouse_wheel_key=0`; otherwise DOSBox-X sends Up and Down keys.
- Whole words tests only an edge of the text that is a letter, digit or
  _ (so -> is found in p->q). Clicks made while a build runs are let go.
- The focused button is marked with an arrow each side, as in DS and DX;
  OK and Cancel stand apart.
- Every command a key gives is in a menu (a test holds it); Edit >
  Overtype is Ins's.

## 0.9.1

Fixes only, from TK (the DOSDev Toolkit), whose TKDOS.C began from DE's
`src/DOS.C` and was fixed since:

- A drive that isn't ready (an empty floppy or CD drive) no longer puts
  DOS's "Abort, Retry, Fail?" over DE's screen, where Abort ended DE
  without the screen put back: DE's own critical-error handler answers
  Fail, and DE says it can't read or save the file. DOS's own is back
  while a program runs on DOS's screen, and when DE ends.
- A crash sets the signal's default action first, and puts the screen
  back only once.
- When DE ends, keys left in the BIOS's buffer and its Ctrl+Break note are
  let go, and Ctrl+C (and SIGINT) are as DE found them.
- Leaving a screen size: if DOS's own VESA mode is refused, text mode 3,
  never a mode byte a VESA mode left; the VGA's sizes are offered only in
  text mode 3; DOS's colours are learnt at the start and put back after
  any mode set.
- Also: DOS in a VESA text mode keeps its text; a program's last screen
  at another size is shown as far as it fits; a program that leaves
  another size or mode gets DOS's again before DE's; the mouse driver's
  pointer is hidden only by its reset (a program may show it); a waiting
  key behind Ctrl+Break's 0000h is seen.
- `test/DOSMOCK.C` runs `DOS.C` against a pretend DOS; `make test
  TK=<TK's folder>` compares `DOS.C` with TK's `TKDOS.C` function by
  function (`test/tkcheck.sh`).

## 0.9

- Breakpoints: F5 (Project > Toggle breakpoint) on the cursor's line, a
  red square in the gutter. Project > Debug, when the debug command is GDB,
  writes them into `DE.GDB` in the project's folder (`break NAME.C:LINE`,
  then `run`) and starts `GDB -x DE.GDB ...`, so GDB stops at the first.
  Project > Breakpoints lists them (Enter, Del, Remove all). Other
  debuggers start without them, and DE says so once.
- Bookmarks: Ctrl-F2 sets one (a yellow arrow), Shift-F2 and Alt-F2 go
  to the next and the one before, Search > Bookmarks list shows them all.
  Breakpoints and bookmarks move with their lines, stay when a file is
  closed, and are kept in `DE.SES`.
- The word under the cursor: its other uses on the screen get a darker
  background (Options > Mark the word's other uses, on).
- Options > Guide at column (off, 72, 80, 100, 120) and Show tabs and
  line-end spaces (off).
- `DOSDEV_SCREEN=COLSxROWS`, set by DOSDev, is the screen size when
  `DE.CFG` has none of its own; Options > Screen size's first line goes
  back to it.
- After the review: a mark stays with the text of its line through
  every edit, Alt-Up/Down, undo and redo; a deleted line takes its mark
  with it (and undo brings it back), never onto the next statement; two
  marks never merge. DE.GDB holds only the project's breakpoints, as
  paths from its folder (`break SRC/UTIL.C:3`, checked in GDB 8.0.1); a
  DE.GDB of the user's own is never written over (DE writes `DE-BP.GDB`);
  DE's `-x` goes after the user's own `-x`/`-ex`, before `--args` or the
  program. A reload drops marks past the end; Save as makes no second
  mark. The word under the cursor is compared whole in the row cache
  (two words with one hash were mixed up), and in any case in Pascal,
  BASIC and assembly. The guide leaves selected and matched cells alone.
- DE as a DOSDev package too: `make ddev` makes `de-0.9.ddev` (module
  id `de`, as DOSDev's own), checked by `test/package.sh`; `dist/` has
  it with its checksum. Added to DOSDev 0.17.1 with `add --replace`,
  it takes the place of the built-in DE.

## 0.8.1

- The mouse pointer shows in every screen size. The mouse driver draws
  its text pointer only in the BIOS's own text modes, so in the VESA
  ones (80 by 60, and 132 columns) it could not be seen, though presses
  still landed. DE now keeps the driver's pointer hidden and draws its
  own, in every size, with the same look (the cell's colours swapped).
  It follows the mouse with no key pressed, writing only the cell it
  leaves and the cell it reaches, and is never left behind on a cell.
  Drawing the screen no longer hides and shows the driver's pointer
  around each update, which saves two calls to the driver.

## 0.8

- Function hints: inside a call's brackets the status line shows the
  signature, the argument the cursor is in marked, from a definition or
  prototype in the file, the other open files or the headers it includes
  with quotes, else from the reference. Commas in strings, comments and
  inner calls don't count; the `(` may be 19 lines up. Options > Function
  hints (`hints=` in DE.CFG). This replaces the reference-only signature.
- Sessions: in a project, DE writes `DE.SES` (the open files, their
  places, the file in front, the split) when it ends, on Save all and on
  a build, and opens them again at the next start there. Options > Reopen
  files (`session=`).
- Options > Trim line ends on save (`trim=`, off at first).
- The mouse wheel scrolls the view under the pointer, with a driver that
  reports one. Only the view moves: the cursor and the selection stay, and
  the next key that moves or types brings the view back to them.
- Two views side by side: Window > Split (`Ctrl-\`) and Window > Other
  view (`Alt-F6`). Each view has its own file, cursor, scroll and
  selection, its own line numbers, scroll bar and marks; the one you type
  in has the double frame. A click in the other view moves there. F6,
  opening, F8, F12 and the lists act in the view you are in. With one
  file in both, what you type in one shows in the other, whose cursor
  stays on its text. Each view needs 38 columns: 80 columns split, and a
  screen made narrower ends the split. A session (below) keeps it.
- More colours for C and C++, so a page is no longer mostly one colour.
  A name followed by `(` is a function, whether called or defined. `+ - *
  / % = < > ! & | ^ ~ ? :`, `.` and `->` are operators. Names of two or
  more capitals (`MAX_LEN`, `RED`, a macro `MAX(a, b)`) are constants, as
  are `NULL`, `EOF`, `true`, `false` and `nullptr` (which were coloured as
  numbers). Names ending in `_t`, and the name after `struct`, `union`,
  `enum`, `class` and `typename`, are types. Inside strings and
  characters, escapes (`\n`, `\x1B`, `\033`, `\\`) and printf's
  conversions (`%d`, `%-5.2f`, `%lu`, `%%`) have a colour of their own; a
  `%` followed by a space is not one, so `"100% sure"` stays a string.
  `#define NAME` colours its name as a constant, or as a function when a
  `(` follows with no space; `#` and `##` in a macro and `defined` are
  preprocessor; an `#include "file"` has no escapes. A label at the start
  of a line, and the name after `goto`, are coloured as assembly's labels
  are.
- Pascal: a name followed by `(` is a function, and `:=`, `+` and the
  other operators are operators. Assembly, BASIC and makefiles colour
  their operators.
- The colours of code changed. In Borland blue: plain text is light grey,
  no longer yellow; functions are yellow; keywords and operators white;
  types light cyan; numbers and constants light magenta; strings light
  green with white escapes; the preprocessor light red; brackets, `;` and
  `,` light grey, as plain text; comments cyan (they were light grey).
  The dark palettes (Midnight, Solar) take the same, with comments in
  colour 9; Paper keeps its ink for text and gives functions colour 4,
  and brackets and the preprocessor grey. Every syntax colour has a contrast of at
  least 3:1 with the window on every palette, brackets 4.5:1, and colours
  side by side differ, as a test measures.
- `FILE`, `DIR`, `WINDOW`, `va_list`, `jmp_buf`, `chtype` and `wchar_t`
  are types: a word in a list keeps its list's colour, whatever its
  case.
- Options > Screen size: a list of the text screens the display can
  show, the one now marked. On any VGA, 80 by 25, 43 and 50; with a VESA
  BIOS, the text modes it lists of 108h (80 by 60) and 109h to 10Ch (132
  by 25, 43, 50 and 60). The Options menu shows the size. Save options
  keeps it in DE.CFG (`screen=132x43`), and DE takes it at the start when
  the display offers it. DOS gets its own size, font and colours back
  while a program runs from DE, after Alt-F5, when DE ends, and when it
  crashes: a crash signal, or an exit that skips the usual ending, puts
  back everything DE changed (size, font, colours, blinking, cursor, the
  text DOS had) before DJGPP's report is printed. The mouse is given the whole screen after each change.

## 0.7

- C++ is a language of its own. `.CPP`, `.CXX`, `.CC`, `.HPP`, `.HH` and
  `.HXX` files are C++, in any case. A `.H` file is C unless its first
  4 KB have a line that starts with `class`, `namespace`, `template` or
  `#include <name>` with no dot in the name; it is looked at again when it
  is saved. The status line says `C++`.
- `.C` files no longer colour C++'s words (`class`, `new`, `template` and
  the rest) as keywords.
- C++ colours C++17's keywords, the C++20 ones in common use, the
  alternative words (`and`, `not` ...), `nullptr`, the casts, and
  `override` and `final`. `import` and `module` stay names. A raw string,
  `R"x( ... )x"`, is coloured over as many lines as it takes. DE keeps
  251 delimiters; after that a new one ends at the first `)` followed by
  up to 16 delimiter characters and `"`. Digit
  separators, exponents, prefixes such as `u8` and suffixes such as `"x"s`
  and `10_km` are part of their number or string.
- Ctrl-L and F12 find C++'s classes, structs, enums, namespaces, `using`
  names, and functions in namespaces and class bodies. A method is listed
  as `Foo::bar`, whether it is written in the class or outside it;
  constructors, destructors and operators too. Only the innermost class
  is written, and no namespace. Constructors' member initialiser lists
  are not taken for functions, members initialised in braces (`a_{1}`)
  included. `#if`/`#else` branches that each open a brace no longer lose
  the symbols after them, `#if 0` blocks are passed over, and a `#` line
  inside a comment is not taken as a directive. F12 on `bar` finds
  `Foo::bar`, looks in C files from C++ and the other way round, and opens
  DJGPP's `<vector>` and the like from `DJDIR\INCLUDE\CXX`.
- The reference has 119 entries for the everyday C++ library, each with
  its header. A C++ file sees C's entries too. After `std::`, suggestions
  are the reference's C++ names alone. After `.` or `->`, the reference's
  free functions are not suggested or shown (`s.find(` is not
  `std::find`). There is no `<thread>`.
- F9 on a `.CPP` with no project offers `gpp -Wall -g -o NAME.EXE -x c++
  NAME.CPP`.
- g++'s `required from here` lines are notes, with their place, so F8
  goes to where your code used a template. F8 and Shift-F8 skip notes
  about files outside the project, such as g++'s notes in the C++
  library's headers; F7 still lists them. With no `project.ini`, the
  project is only the file's own folder, not the folders in it. The source lines GCC 9 and
  later show under a message are text, even when they say `error:`. An
  error in a C++ library header (`vector`, `bits/vector.tcc`) has its
  place.
- Keep mine, after a run that changed a file's size, is not asked again
  for the same change. DE took the file's new time but not its new size.
- The syntax state of a file's first line was never set: it was whatever
  the memory held, and a stray value could colour the first line as a
  comment.
- The random-edit test also edits a C++ file and a Pascal file.

## 0.6

- DE no longer saves over a file another program changed. Saving asks when
  the file changed on disk since DE read or saved it: Reload, or Keep mine.
- When DE comes back from running a program or a build, it looks at every
  open file. A file with no unsaved changes that changed on disk is read
  again; one with unsaved changes asks.
- Tab in a Makefile (`Makefile`, `*.MAK`, `*.MK`) types a tab character,
  whatever Options > Tab key inserts says.
- A file changed on disk is also noticed by its size, as DOS file times
  have 2-second steps.
- DE opens files up to 16 MB. A larger file is refused with a message.
- If memory runs out, DE writes each file with unsaved changes as
  `NAME.SAV` before it ends, and says so. A file with no name is written as
  `UNTITLnn.SAV`. It never writes over a file already there: it uses
  `.SA0`, `.SA1` and so on.
- `DE /CHECK FILE` starts DE and stops it with no keyboard, writes
  `DE 0.6 ok` in FILE and ends with exit code 0. A build can use it to see
  that DE.EXE starts.
- `BUILD.BAT` now makes `BUILD\DE.EXE`, where the Linux build puts it.
- The build has no warnings with GCC 12.2 and `-Wall`.
- `make OUT=FOLDER` does not write into the source folder when
  `src/MANUAL.H` already has the content `DE.TXT` gives.
- DE has its own repository. The sources are in `src/`, the tests in `test/`.
- `make` builds into the folder named by `OUT` (`build` by default), and has
  `test` and `package` targets.
- The test that compared DE's palettes with DOSDev's `theme.rs` is gone from
  the tests here. DOSDev owns that check.

## 0.5

- DE follows DOSDev's theme. Every DOSBox-X start in DOSDev sets
  `DOSDEV_THEME` and `DOSDEV_PALETTE`; DE reads the palette.
- Options > Colours: Follow DOSDev (the default), Borland blue, Midnight,
  Paper or Solar. Following DOSDev sets the 16 text colours through the VGA
  BIOS. A missing or malformed palette leaves the colours alone, and DE
  stays in its own Borland blue.
- DE puts the colours it found back while a program it runs has the screen,
  and when it ends.
- Dark palettes use red dialog hot keys. A light one (Paper) has its own
  colour roles.
- `DE.CFG` saves the theme by name (`colours=`). DE 0.4's numbers are still
  read.

## 0.4

- DE knows the SDL3 and PDCurses functions: suggestions, and Ctrl-F1. The
  reference has 53 SDL3 entries and 51 for PDCurses.
- F12 on `#include <SDL3/SDL.h>` opens the header from the project's
  `LIBS/<NAME>/INCLUDE` folders. Find in files leaves `LIBS` out.
- Project > Debug runs the project's debugger (`debug =` in `project.ini`),
  building first if a source is newer than the program.
- The manual has a Libraries topic.
- DOSDev opens DE for F4 and for errors, at the line, when `BIN\DE.EXE` is
  on E:.

## 0.1 to 0.3

DOSDev's changelog does not describe these versions. DE 0.3 came with DOSDev
kit 0.14.1, which is where this history starts.
