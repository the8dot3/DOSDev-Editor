# A tour of DE, the DOSDev Editor

This is a guided reading of DE's source code. It is meant to be read beside
the source, one chapter at a time. It explains what each part of the program
does, how it does it, and why it is done that way.

Everything here was checked against the code at commit `60aa455`, which
is DE 0.11.0; section 8.13, the debugger, was written with DE 0.12.0 and
describes that. (DE 0.11.0 is 0.10.3 with quick open, going back, and completion from your headers; 0.10.3: 0.10.2 with the mouse fixed; 0.10.2: 0.10.1 with fixes from a second round of walk-throughs; 0.10.1: 0.10 with fixes from two walk-throughs; 0.10 had fixes found by a day's use: two ways out, recovery copies,
Replace going round, columns from DOSDev, and more; see CHANGELOG.md),
on 0.9.1: 0.9's breakpoints for GDB and bookmarks, the word under the
cursor's uses marked, a column guide, and DOSDev's screen size, on top
of 0.8's colours, screen sizes, two views, hints and sessions; 0.9.1
took back into `DOS.C` the fixes TK's `TKDOS.C` had made to the same
code (DOS's critical errors, the way out, screen sizes). (The
first edition of this tour described DE 0.6, at `5f6fe6a`, and the second
DE 0.7, at `2874d71`.) References look like
`EDITOR.C:2533`: a file in `src/` and a line number. If the code changes later, the line numbers drift, but the
function names stay useful: search for the name.

A note on words. When a C or DOS term is used for the first time, it is
explained briefly. The [glossary](#11-glossary) at the end explains each one
again, in two sentences.

## Contents

0. [The C you will meet](#0-the-c-you-will-meet)
1. [The map](#1-the-map)
2. [The journey of one typed character](#2-the-journey-of-one-typed-character)
3. [Only DOS.C knows about DOS](#3-only-dosc-knows-about-dos)
4. [The screen: cells, colour roles and themes](#4-the-screen-cells-colour-roles-and-themes)
5. [How a file is stored and edited](#5-how-a-file-is-stored-and-edited)
6. [Syntax colouring: a small state machine](#6-syntax-colouring-a-small-state-machine)
7. [Drawing the editor window](#7-drawing-the-editor-window)
8. [The other parts](#8-the-other-parts)
   - 8.1 [Starting and stopping: MAIN.C](#81-starting-and-stopping-mainc)
   - 8.2 [Menus and dialogs](#82-menus-and-dialogs)
   - 8.3 [Suggestions and the built-in reference](#83-suggestions-and-the-built-in-reference)
   - 8.4 [Symbols and Go to definition](#84-symbols-and-go-to-definition)
   - 8.5 [Projects, building, running and compiler messages](#85-projects-building-running-and-compiler-messages)
   - 8.6 [Running other programs and coming back](#86-running-other-programs-and-coming-back)
   - 8.7 [The help viewer, and how the manual gets inside](#87-the-help-viewer-and-how-the-manual-gets-inside)
   - 8.8 [When memory runs out](#88-when-memory-runs-out)
   - 8.9 [Two views: a view is not a buffer](#89-two-views-a-view-is-not-a-buffer)
   - 8.10 [Function hints: counting arguments](#810-function-hints-counting-arguments)
   - 8.11 [Sessions: a small text format, read with care](#811-sessions-a-small-text-format-read-with-care)
   - 8.12 [Breakpoints and bookmarks: marks that follow their lines](#812-breakpoints-and-bookmarks-marks-that-follow-their-lines)
   - 8.13 [The debugger: running someone else's program a line at a time](#813-the-debugger-running-someone-elses-program-a-line-at-a-time)
9. [How the tests work, and how to add one](#9-how-the-tests-work-and-how-to-add-one)
10. [How to change it: exercises](#10-how-to-change-it-exercises)
11. [Glossary](#11-glossary)
12. [Rough edges](#12-rough-edges)

---

## 0. The C you will meet

Each piece of C below appears all through DE. One short example of
each, copied from `src/`, with its file and function. Read this first,
or come back to it when a line puzzles you.

**Header guards and `extern`.** Every `.C` file includes `DE.H`, which
is wrapped in `#ifndef DE_H` / `#define DE_H` / `#endif` so that a
second inclusion is skipped. `extern` in a header says "this variable
exists, in some other file"; exactly one file makes it. The open files
are made in `EDITOR.C` (`Buffer *files[MAXFILES];`), and every file can
use them because `DE.H` says `extern Buffer *files[MAXFILES];`.

**`enum`: names for numbers.** An `enum` gives each name the next
whole number. Keys that are not characters start at 100h, above every
byte, so a key can be a character or a code without the two meeting.
In `DE.H`, `enum { DK_UP = 0x100, DK_DOWN, DK_LEFT, ...` makes DK_DOWN
101h, DK_LEFT 102h, and so on.

**Bit operations and masks.** A key is one `int`: the low 12 bits say
which key, and bits 12, 13 and 14 are Shift, Ctrl and Alt. `|` sets
bits, `&` keeps the bits a mask has. So Ctrl+N is `KM_CTRL | 'N'`, and
the table of shortcuts is written that way (`EDITOR.C`, the
`shortcuts` table that `shortcut` reads):

```c
{ KM_CTRL | 'N', C_NEW }, { KM_CTRL | 'O', C_OPEN }, { DK_F2, C_SAVE }, { KM_CTRL | 'S', C_SAVE },
```

`move` takes a key apart again: `ctrl = k & KM_CTRL` is not 0 when Ctrl
was held, and `KBASE(k)` is the key without its modifiers.

**Macros with arguments.** `#define KBASE(k) ((k) & 0x0FFF)` in `DE.H`
takes an argument. The preprocessor pastes it in as text before the
compiler runs, so the brackets matter: without them, `KBASE(a + b)`
would be `a + b & 0x0FFF`, which C reads as `a + (b & 0x0FFF)`.

**`unsigned char`, and why bytes are unsigned.** A plain `char` is
signed in DJGPP, so the byte 82h (an e with an accent in code page
437) reads as -126. `toupper` wants 0 to 255, and an array indexed by
a character must not get a negative index, so the code casts first
(`BUFFER.C`, `eq_nocase`):

```c
if (toupper((unsigned char)*a) != toupper((unsigned char)*b))
```

A screen cell is an `unsigned short`, 16 bits: the character in the
low byte, the colour in the high one. `put` in `SCREEN.C` makes one
with `(unsigned short)((ch & 0xFF) | (a & 0xFF) << 8)`.

**Structs, pointers to them, and `->`.** A `Buffer` is one open file:
its lines, cursor, undo list and more. Functions take a `Buffer *`, the
address of one, so they change the caller's file and not a copy.
`b->n` is the field `n` of the struct `b` points to, and `&b->ln[0]` is
the address of its first line (`BUFFER.C`, `buf_new`):

```c
Buffer *b = xrealloc(NULL, sizeof *b);
...
line_set(&b->ln[0], "", 0);
b->n = 1;
```

**`realloc`, and growing by doubling.** A line's text is in memory got
from `realloc`. When it needs more room, the room is doubled, so a line
typed one character at a time is copied only a few times. `xrealloc`
is `realloc` that never returns `NULL`: when memory runs out it saves
the files and stops. From `BUFFER.C`, `line_reserve`:

```c
int c = L->cap ? L->cap : 16;
while (c < need + 1)
    c *= 2;
L->s = xrealloc(L->s, c);
```

**A struct whose inside is hidden.** `DE.H`, at the top level, has
`typedef struct Words Words;`: it names the type but does not say what is in it. Other files
can hold a `Words *` and pass it on, never look inside. Only
`SUGGEST.C`, which writes out `struct Words { ... }`, can.

**`static`, on functions and on variables.** Outside a function,
`static` keeps a name inside its file: `static void *spare;` in
`BUFFER.C` cannot be reached from `EDITOR.C`. Inside a function, a
`static` variable keeps its value from one call to the next:
`static int busy;` in `out_of_memory` (`BUFFER.C`) stops a second
emergency save while the first is running.

**`const`, and `const char *const`.** `const Buffer *b` in a function's
arguments promises the function only reads the file. A table of names
has two: the characters are not changed, and nor is the pointer to
them (`SCREEN.C`, at the top level):

```c
const char *const theme_name[NTHEMES] = { "Follow DOSDev", "Borland blue", "Midnight", "Paper", "Solar" };
```

**Pointers to functions, in a struct, and `(void)x`.** The pick lists
(the Messages window, the symbol lists) share one routine, `pick_run`.
Each list gives it a `Pick` holding functions of its own: one counts
the lines, one gives line `i` (`DE.H`, the `Pick` struct):

```c
int (*count)(const char *filter);
void (*item)(int i, char *tag, char *text, int size, int *tagrole);
```

`msgs_list` in `PROJECT.C` sets `p.count = list_count;` and `pick_run`
calls `p->count(f)`. The messages list does not filter (`p.filter =
0;`), so `list_count` writes `(void)f;`: the argument is unused on
purpose, and the compiler does not warn.

**A function with `...`.** `ed_message` takes a format and any number
of values after it, as `printf` does; `<stdarg.h>`'s `va_list` passes
them on to `vsnprintf` (`EDITOR.C`, `ed_message`):

```c
va_start(ap, fmt);
vsnprintf(msg, sizeof msg, fmt, ap);
va_end(ap);
```

**Reaching DOS: `__dpmi_regs` and `_farpeekw`.** DE runs in protected
mode, so a BIOS call is asked of DPMI with `__dpmi_int`, the registers
in a `__dpmi_regs`, a `union` where `r.x.ax` and `r.h.ah` share bytes.
The BIOS's own memory, below 1 MB, is read through the selector
`_dos_ds` (`DOS.C`, `key_waiting`):

```c
return _farpeekw(_dos_ds, BIOS_KBD_HEAD) != _farpeekw(_dos_ds, BIOS_KBD_TAIL);
```

**`#ifdef` for the tests.** `test/run.sh` builds DE on Linux with
`-DDE_TEST`. Lines between `#ifdef DE_TEST` and `#endif` are compiled
only there; here a test can make the Nth allocation fail
(`BUFFER.C`, `xrealloc`):

```c
#ifdef DE_TEST
    if (de_fail_alloc && --de_fail_alloc == 0)
        q = NULL;
#endif
```

Where each is met first: `__dpmi_regs`, `static`, `Buffer *`, the key
bits and `realloc` in chapter 2; `_farpeekw` and `KBASE` in 3; cells
in 4; `Line` and `Buffer` in 5; `enum` in 6; `Pick` in 8.2;
`DE_TEST` in 8.8.

---

## 1. The map

### What each file is for

| File | Lines | Size | What it is responsible for |
|------|------:|-----:|----------------------------|
| `src/DE.H` | 490 | 29 KB | Every type, constant and function that more than one file shares. It is the program's table of contents. |
| `src/MAIN.C` | 321 | 10 KB | Starting and stopping: the command line, `DE /CHECK`, `DE /SPEED`, the options file `DE.CFG`, and the main loop. |
| `src/EDITOR.C` | 2,647 | 86 KB | The editor itself: the open files, what every key does, the clipboard, find and replace, and drawing the editor window. |
| `src/BUFFER.C` | 779 | 21 KB | One file in memory: its array of lines, the two basic changes (insert and delete), undo and redo, loading and saving, and running out of memory. |
| `src/SYNTAX.C` | 1,169 | 41 KB | Syntax colours: which language a file is in (a `.H` by its text too), and a colour role for every byte of a line, with a state carried from one line to the next, C++'s raw strings included. |
| `src/SCREEN.C` | 360 | 11 KB | The screen as an array of cells, simple drawing (text, boxes, shadows), the colour roles and the five themes. |
| `src/FILES.C` | 380 | 14 KB | The Files panel (0.13): the project's folder listed down the left side, read from disk into `all[]`, with `vis[]` the lines on show; its three rules at its top. A good first file to read whole. |
| `src/VIEW.C` | 214 | 6 KB | Two views side by side: where each view is, which one keys go to, the other view's place, and keeping it on its text when the file changes. |
| `src/HINT.C` | 518 | 17 KB | Function hints: the call the cursor is in, which argument, and the function's signature from the open files, included headers or the reference. |
| `src/SESSION.C` | 288 | 10 KB | `DE.SES`: writing the open files and the split when DE ends, and reading them back, defensively, when it starts. |
| `src/RECOVER.C` | 759 | 27 KB | Recovery copies: a file's changes not saved, kept beside it at calm moments and offered by the next DE; its six rules at its top. |
| `src/MARKS.C` | 523 | 16 KB | Breakpoints and bookmarks: kept as files and lines, moved with their lines, listed, and written into `DE.GDB` for GDB. |
| `src/DEBUG.C` | 869 | 35 KB | The debugger (0.12): where the program stops, stepping, the Variables panel, watches and changing a value; its five rules at its top. Section 8.13. |
| `src/DWARF.C` | 1054 | 47 KB | Reads the notes GCC writes into a program with `-g` (the DWARF format): which address is which line, each function, each variable's type and where it lives. |
| `src/DBGDOS.C` | 134 | 6 KB | The debugger's DOS part, on DJGPP's `libdbg`: loading the program as a child of DE, running it, its registers and memory, its screen, Ctrl+Break. |
| `src/DOS.C` | 1,141 | 39 KB | The only file that knows it runs on DOS: the BIOS screen and keyboard, the mouse, the VGA colours, the screen's size (VGA and VESA text modes), DOS's critical errors, running other programs. Much of it is shared with TK's `TKDOS.C` (README.md, "DE's DOS layer and TK's"). |
| `src/DIALOG.C` | 940 | 34 KB | Menus, input boxes, message boxes, the Open dialog, and a general "pick a line from a list" window. |
| `src/SUGGEST.C` | 612 | 18 KB | Suggestions while typing (the dimmed "ghost"), the Ctrl+Space list, each file's word index, and "which call is the cursor in". |
| `src/REF.C` | 626 | 71 KB | The built-in reference: 492 one-line entries for C, C++, SDL3, PDCurses, DOS, assembly, Pascal and BASIC, and three functions to look them up. |
| `src/SYMBOLS.C` | 1,178 | 43 KB | Finding functions, labels and types from the shape of lines (for C++, with the braces counted); Go to symbol (Ctrl+L) and Go to definition (F12). |
| `src/PROJECT.C` | 1,507 | 49 KB | Projects (`project.ini`, `BUILD.BAT`), building and running, reading compiler messages, the Messages window, Find in files. |
| `src/HELP.C` | 289 | 10 KB | The manual viewer (F1), the reference list (Shift+F1) and one reference entry (Ctrl+F1). |
| `src/MANUAL.H` | 817 | 45 KB | `DE.TXT` turned into a C array of strings by `make`. It is generated: change `DE.TXT`, not this file. |

The source is about 9,950 lines; 9,430 without `MANUAL.H`.

Around the source:

| File | What it is |
|------|------------|
| `test/DETEST.C` (6,555 lines) | The tests: scripted keys played into the real editor code, on Linux. |
| `test/HOSTPLAT.C` (247 lines) | A stand-in for `DOS.C` that the tests use: keys come from a script, the screen goes into an array. |
| `test/DOSMOCK.C` (624 lines) | `DOS.C` itself, run against a pretend DOS that logs what it changes and puts back, in order (after TK's). |
| `test/run.sh` (25 lines) | Compiles and runs the tests (`make test`). |
| `test/tkcheck.sh` | Compares `DOS.C` with TK's `TKDOS.C`, function by function (`make test TK=<TK's folder>`). |
| `test/package.sh` | Checks the `.ddev` that `make ddev` makes. |
| `test/gpp93-real.txt` | What DJGPP's g++ 9.3 printed, inside DOS, for a C++ file with errors: test data for reading messages. |
| `test/stubs/` | Stand-ins for DJGPP's headers, so `DOS.C` can at least be type-checked on Linux. |
| `Makefile`, `BUILD.BAT` | The build on Linux (with a DJGPP cross compiler) and in DOS. |
| `DE.TXT` | The manual. It is also built into DE (F1). |
| `CONTRACT.md`, `CHANGELOG.md` | How DE and DOSDev work together; what changed in each version and why. |

### The order to read them in

1. **`DE.H`**. Read all of it once. Every later file uses its names.
2. **`MAIN.C`**. Short. It shows the order in which things start, and the
   main loop (two lines).
3. **`SCREEN.C`**. Short. The screen array and the colours. Everything that
   draws uses it.
4. **`BUFFER.C`**. The heart of the data: how text is held and changed.
5. **`EDITOR.C`**. The longest file. Read it in this order: `ed_key`
   (`EDITOR.C:2043`), then `move` (`EDITOR.C:944`), `type_char`
   (`EDITOR.C:1082`), then the drawing code from `draw_line`
   (`EDITOR.C:2212`) to `ed_draw` (`EDITOR.C:2542`). The rest is commands
   built from the same pieces.
6. **`SYNTAX.C`**. Start with `syn_line` (`SYNTAX.C:1119`) and `syn_c`
   (`SYNTAX.C:582`).
7. **`DOS.C`**. Now that you know what the rest asks of it.
8. **`DIALOG.C`**, then **`SUGGEST.C`** with **`REF.C`**, **`SYMBOLS.C`**,
   **`PROJECT.C`**, **`HELP.C`**: the features, in any order.
9. **`test/HOSTPLAT.C`** and **`test/DETEST.C`**: how all of it is tested.

### How the parts call each other

```
                  MAIN.C   start, DE.CFG, the main loop
                     |
                  EDITOR.C  keys -> commands -> edits; draws the window
                     |
   +--------+--------+---------+----------+--------+
   |        |        |         |          |        |
DIALOG.C SUGGEST.C SYMBOLS.C PROJECT.C  HELP.C   (the features)
            |  REF.C                    MANUAL.H
   +--------+--------+---------+----------+
                     |
          BUFFER.C   lines, undo, files      SYNTAX.C   colour roles
                     |
                  SCREEN.C  cells, colours, themes
                     |
                  DOS.C     BIOS, VGA, mouse, running programs
```

The lines show the usual direction of calls. A few calls go the other way.
For example, `BUFFER.C` tells `SUGGEST.C` (`words_line`) and `PROJECT.C`
(`msgs_shift`) whenever lines change, and the dialogs call `ed_paint` in
`EDITOR.C` to draw the editor beneath them.

---

## 2. The journey of one typed character

Follow the letter `a` from the keyboard to the screen. It passes through six
files.

```
 key pressed
     |
 DOS.C     plat_key()      BIOS INT 16h -> translate() -> 'a'
     |
 MAIN.C    main()          while (running) ed_step();
     |
 EDITOR.C  ed_step()       ed_key('a') -> type_char()
     |
 BUFFER.C  buf_insert()    raw_insert(): the rest of the line moves right by one
     |
 EDITOR.C  ed_draw()       ed_paint() -> cached_line() -> draw_line()
     |
 SYNTAX.C  syn_line()      a colour role for every byte of the line
     |
 SCREEN.C  attr[] and scr[]   role -> attribute -> cell
     |
 DOS.C     plat_show()     only the changed rows go to the screen
```

### Step 1: the keyboard (DOS.C)

The BIOS (the PC's built-in firmware) keeps typed keys in a small buffer.
`plat_key` waits until a key is there, then asks the BIOS for it with
interrupt 16h, function 10h. An *interrupt* here is a numbered entry point
into the BIOS.

`src/DOS.C:871-885`
```c
int plat_key(void)
{
    for (;;) {
        __dpmi_regs r;
        if (key_waiting()) {
            int k;
            memset(&r, 0, sizeof r);
            r.h.ah = 0x10;             /* read it, extended keys too */
            bios(0x16, &r);
            k = translate(r.x.ax);
            if (k != DK_NONE) {
                ed_awake();            /* (a key: no recovery copy is written just after it) */
                return k;
            }
            continue;
```

The BIOS answers with a 16-bit number: the key's *scan code* (which physical
key) in the high byte, and its character in the low byte. `translate`
(`DOS.C:753`) turns that into one of DE's own key numbers. For a plain
letter, the character is the answer:

`src/DOS.C:810-812`
```c
    if (ch < 32) return KM_CTRL | ('@' + ch) | shift;     /* Ctrl-A is 1 */
    if (ch == ' ' && (f & 4)) return KM_CTRL | ' ';         /* Ctrl-Space */
    return ch;
```

So `a` becomes the number 97. Chapter 3 explains the key numbers.

### Step 2: the main loop (MAIN.C, EDITOR.C)

`main` ends in a loop that runs until the user leaves DE:

`src/MAIN.C:312-313`
```c
    while (running)
        ed_step();
```

`ed_step` is one turn of the loop:

`src/EDITOR.C:2533-2540`
```c
void ed_step(void)
{
    int k;
    if (!plat_pending())
        ed_draw();
    k = plat_key();
    ed_key(k);
}
```

(`plat_key` tells `ed_awake` when a key comes, in a dialog too: recovery
copies, chapter 8.6, are written only when no key has come for 3
seconds.) Notice the order.
DE draws first, and only if no key is already waiting;
then it waits for a key and acts on it. If you type faster than DE can draw
(possible under DOSBox-X on a slow host), every waiting key is handled
before the screen is drawn again. That is why holding a key down never "runs
on" after you let go.

### Step 3: what the key means (EDITOR.C)

`ed_key` (`EDITOR.C:2043`) tries the meanings of a key in order: Tab taking
a suggestion, the mouse, F10, Alt+digit, the shortcut table, Alt+letter for
a menu, the moving keys, and the editing keys. A plain character falls
through to the end:

`src/EDITOR.C:2094-2099`
```c
    default:
        if (k >= 32 && k <= 255)
            type_char(b, k);
        break;
    }
    follow(b);
```

`type_char` prepares the change and makes it:

`src/EDITOR.C:1082-1090`
```c
static void type_char(Buffer *b, int ch)
{
    char c = (char)ch;
    Line *L;
    edit_begin(b, 1);
    delete_sel(b);
    L = &b->ln[b->cy];
    if (ch == ' ' && b->cx > 0 && L->s[b->cx - 1] != ' ')
        buf_group(b);            /* a word at a time */
```

`edit_begin` decides whether this key starts a new undo step (chapter 5).
`delete_sel` removes any selected text first, because typing replaces a
selection. A space after a word starts a new undo group, so undo takes back
a word at a time. Then:

`src/EDITOR.C:1103-1109`
```c
    if (overwrite && b->cx < L->len)
        buf_delete(b, b->cy, b->cx, b->cy, b->cx + 1);
    buf_insert(b, b->cy, b->cx, &c, 1);
    edit_end(b);
    if (is_word_char(b->lang, ch))
        sug_want(b);
}
```

In overwrite mode the character under the cursor is deleted first. Then one
byte is inserted at the cursor. `sug_want` notes that a suggestion should be
worked out the next time the screen is drawn (section 8.3).

### Step 4: the buffer (BUFFER.C)

`buf_insert` (`BUFFER.C:338`) records the change for undo and makes it. If
the last change was typing that ended exactly here, the new letter joins it:

`src/BUFFER.C:345-358`
```c
    /* Typing joins the previous insert, so one undo takes back a word. */
    if (b->upos == b->nch && b->nch > 0 && b->saved != b->upos && !memchr(t, '\n', n)) {
        ch = &b->ch[b->nch - 1];
        if (ch->kind == 'i' && ch->group == b->group && ch->l2 == l && ch->c2 == c) {
            raw_insert(b, l, c, t, n, &el, &ec);
            ch->text = xrealloc(ch->text, ch->n + n);
            memcpy(ch->text + ch->n, t, n);
            ch->n += n;
            ch->c2 = ec;
            b->cy = el;
            b->cx = ec;
            return;
        }
    }
```

The real work is in `raw_insert` (`BUFFER.C:164`). For text with no line
break it is a `memmove`: the end of the line moves one byte to the right and
the letter goes into the gap.

`src/BUFFER.C:174-188`
```c
    touched(b, l, nl > 0);
    words_line(b, l, -1);
    restamp(L);
    if (!nl) {
        line_reserve(L, L->len + n);
        memmove(L->s + c + n, L->s + c, L->len - c + 1);
        memcpy(L->s + c, t, n);
        L->len += n;
        *el = l;
        *ec = c + n;
        words_line(b, l, 1);
        view_moved(b, 1, l, c, l, c + n);   /* the other view, if it shows this file, keeps its place */
        return;
    }
    taillen = L->len - c;
```

Five other parts of DE hear about the change here:

- `touched` marks the syntax states after this line as possibly stale
  (chapter 6).
- `words_line(b, l, -1)` takes the line's words out of the word index
  before the change, and `words_line(b, l, 1)` puts them back after
  (section 8.3).
- `restamp` gives the line a new stamp, so a cached drawing of it is known
  to be out of date (chapter 7).
- For changes with line breaks, `msgs_inserted` (`BUFFER.C:224`) moves
  compiler error marks with their lines (section 8.5).
- `view_moved` keeps the other view's cursor on its text, when two views
  show this file (section 8.9).

Back in `ed_key`, `follow` (`EDITOR.C:191`) scrolls the view if the cursor
left it (chapter 7).

### Step 5: drawing (EDITOR.C, SYNTAX.C, SCREEN.C)

The next `ed_step` finds no key waiting, so it calls `ed_draw`:

`src/EDITOR.C:2542-2548`
```c
void ed_draw(void)
{
    int row, col, visible;
    ed_paint();                 /* (first: it may end a split the screen is too narrow for) */
    visible = ed_cursor(&row, &col);
    show(row, col, visible ? (overwrite ? 2 : 1) : 0);
}
```

`ed_paint` (`EDITOR.C:2426`) draws the whole editor into an array in
memory: the menu bar, the frame, each visible line, the scroll bar and the
status line (the frame and lines through `ed_paint_view`, once for each
view: section 8.9). It first makes sure the syntax state at the start of every
visible line is known (`buf_state(b, b->top + th)`, `EDITOR.C:2472`). Each
line then goes through `cached_line` (`EDITOR.C:2286`). If nothing about the
line changed since it was last drawn, its cells are copied from a cache. The
line we typed in has a new stamp, so it is drawn again by `draw_line`
(`EDITOR.C:2212`).

`draw_line` asks `syn_line` for a colour role for every byte:

`src/SYNTAX.C:1119-1133`
```c
int syn_line(int lang, const char *s, int n, int state, unsigned char *role)
{
    paint(role, 0, n, A_TEXT);
    switch (lang) {
    case L_C: return syn_c(s, n, state, role, 0);
    case L_CPP: return syn_c(s, n, state, role, 1);
    case L_ASM: return syn_asm(s, n, role);
    case L_PASCAL: return syn_pascal(s, n, state, role);
    case L_BASIC: return syn_basic(s, n, role);
    case L_BATCH: return syn_batch(s, n, role);
    case L_MAKE: return syn_make(s, n, role);
    case L_INI: return syn_ini(s, n, role);
    default: return S_NORMAL;
    }
}
```

Then it turns each byte into a screen cell. A role (such as `A_KEYWORD`)
becomes an attribute through the table `attr[]`. A tab becomes several
spaces. A use of the word under the cursor takes the mark's background,
Options > Show tabs puts an arrow and dots in, and the selection and a
matching bracket override the colour:

`src/EDITOR.C:2243-2264`
```c
        ch = (unsigned char)L->s[i];
        a = attr[roles[i]];
        if (any && mark[i])
            a = (a & 0x0F) | (attr[A_USES] & 0xF0);   /* a use of the word: its colour, on the mark's background */
        if (ch == '\t') {
            w = next_x(x, '\t') - x;
            ch = ' ';
            if (opt_ws)
                first = 0x1A;            /* Options > Show tabs: an arrow in its first cell */
        } else if (ch == 0)
            ch = ' ';
        else if (ch == ' ' && i >= trail && opt_ws)
            first = ch = 0xFA;           /* ... and a dot for a space at the line's end */
        if (first != ' ' && (a & 0xF0) == (attr[A_TEXT] & 0xF0))
            a = (attr[A_GUIDE] & 0x0F) | (a & 0xF0);
        if (sel && (l > sl1 || (l == sl1 && i >= sc1)) && (l < sl2 || (l == sl2 && i < sc2)))
            a = attr[A_SELECT];
        if ((l == bl && i == bc) || (l == ml && i == mc))
            a = attr[A_MATCH];
        for (k = 0; k < w; k++, x++)
            if (x >= b->left && x < b->left + tw)
                rp[x - b->left] = (unsigned short)((k == 0 && first != ' ' ? first : ch) | a << 8);
```

`rp` points into `scr`, the screen array in `SCREEN.C`. Each cell is a
16-bit number: the character in the low byte, the attribute in the high
byte (`ch | a << 8`). Chapter 4 explains cells.

### Step 6: the screen (DOS.C)

`show` passes the array to `plat_show`, with DE's mouse pointer on its
cell (section 3, The mouse). `plat_show` keeps a
copy of what is on the screen now (`shown`) and writes only the rows that
differ:

`src/DOS.C:662-682`
```c
void plat_show(const unsigned short *cells, int row, int col, int cursor)
{
    int r, n = cols * 2;
    for (r = 0; r < rows; r++) {
        const unsigned short *line = cells + r * cols;
        if (shown && !memcmp(shown + r * cols, line, n))
            continue;
        ScreenUpdateLine(line, r);
        if (shown)
            memcpy(shown + r * cols, line, n);
    }
    if (cursor != shape) {
        cursor_shape(cursor == 0 ? 0x2000 : cursor == 2 ? 0x0007 : 0x0607);
        shape = cursor;
    }
    if (cursor && (row != crow || col != ccol)) {
        ScreenSetCursor(row, col);
        crow = row;
        ccol = col;
    }
}
```

After typing one letter, usually two rows differ: the line typed in and the
bottom frame row, where the column number shown changed. The status line
changes too if a suggestion appeared. `ScreenUpdateLine` is a DJGPP library
function (from `<pc.h>`) that copies one row of cells into the PC's text
screen memory. Finally the cursor is moved, and its shape set: a thin line
for insert, a block for overwrite.

That is the whole journey. The rest of this tour looks at each stop in
detail.

---

## 3. Only DOS.C knows about DOS

### The problem

DE runs on DOS, but most of what it does (holding text, colouring it,
deciding what a key means) has nothing to do with DOS. Code that talks to
the BIOS cannot run on Linux, so it cannot be tested there, with Linux's
debugging tools. Talking to the BIOS is also slow and full of details.

### How

`DE.H` declares a small set of platform functions. Everything DOS-specific
sits behind them:

`src/DE.H:41-52`
```c
int  plat_init(void);          /* 0: ready */
void plat_done(void);          /* puts the DOS screen back */
int  plat_rows(void);
int  plat_cols(void);
/* Show a screen of cells (character | attribute << 8), and the cursor:
 * 0 hidden, 1 a line (insert), 2 a block (overwrite). */
void plat_show(const unsigned short *cells, int row, int col, int cursor);
void plat_cell(int row, int col, unsigned short cell);   /* one cell, straight to the screen: the pointer */
int  plat_key(void);           /* waits for a key or a mouse event */
int  plat_pending(void);       /* is a key waiting already? */
int  plat_shift(void);         /* is Shift held down now? */
long plat_ms(void);            /* a clock, in milliseconds (DOS: 55 ms steps) */
```

There are more below these: `plat_repeat`, `plat_exec`, `plat_user_screen`,
`plat_fullpath`, `plat_palette`, `plat_mtime`, and `plat_sizes` and
`plat_set_size` for the screen's size (`DE.H:53-77`).

Two files define them:

- `src/DOS.C`, for the real program. It uses the BIOS video interrupt (10h),
  the BIOS keyboard interrupt (16h) and the mouse driver (33h).
- `test/HOSTPLAT.C`, for the tests on Linux. Keys come from an array the
  test fills; `plat_show` copies the cells into an array the test can read.

The rest of DE is plain C99 and uses only the standard C library and a few
POSIX calls (`opendir`, `stat`, `getcwd`, `chdir`) that DJGPP also has.

### Why: the cost of a BIOS call

DJGPP programs run in 32-bit *protected mode*, with access to all the
computer's memory. The BIOS is 16-bit *real mode* code from the original
PC. To call it, the *DPMI* server (CWSDPMI) switches the processor to real
mode and back. That trip costs far more than the call itself, especially
under DOSBox-X. The comment at the top of `DOS.C` says so, and the code
avoids the trip wherever it can:

- **Reading BIOS memory directly.** The BIOS keeps its state in the *BIOS
  data area*, at segment 40h (address 400h). DE reads it with `_farpeekb`
  and `_farpeekw` instead of calling the BIOS:

  `src/DOS.C:52-59`
  ```c
  /* The BIOS data area, at segment 40h. */
  #define BIOS_SHIFT    0x417            /* Shift, Ctrl, Alt ... */
  #define BIOS_KBD_HEAD 0x41A            /* the keyboard buffer: the next key */
  #define BIOS_KBD_TAIL 0x41C            /* ... and where the next one goes */
  #define BIOS_BREAK    0x471            /* bit 7: Ctrl+Break was pressed */
  #define BIOS_TICKS    0x46C            /* timer ticks, 18.2 a second */
  #define BIOS_MODE     0x449            /* the video mode */
  #define BIOS_POINTS   0x485            /* the character height, in rows of dots */
  ```

  "Is a key waiting?" is then just "is the buffer's head different from its
  tail?" (`key_waiting`, `DOS.C:702`). The clock is the tick count times
  54.9254 ms (`plat_ms`, `DOS.C:707`): 1000 / 18.2065 ticks a second.

- **Writing only what changed.** `plat_show` compares each row with what is
  already on the screen (step 6 above).

- **Resting when idle.** When no key or mouse event is waiting, `plat_key`
  calls `__dpmi_yield` (`DOS.C:930`), so DOSBox-X can give the time to the
  host.

### Keys as numbers

DE turns every key into one `int` (`DE.H:16-33`):

```
 bits:  15  14   13   12   11 ........ 0
        --  ALT  CTRL SHIFT  base key
```

- A character is its own code, 32 to 255 (`'a'` is 97).
- Special keys are numbers from `0x100` up: `DK_UP` is `0x100`, `DK_DOWN`
  is `0x101`, and so on through the function keys (`DK_F9` is `0x112`).
- A modifier is a bit added on top: `KM_SHIFT` is `0x1000`, `KM_CTRL`
  `0x2000`, `KM_ALT` `0x4000`.
- `KBASE(k)` is `k & 0x0FFF`: the key without its modifiers.

So Ctrl+Shift+Z is `0x2000 + 0x1000 + 'Z'` = `0x305A`, and `KBASE` of it is
`'Z'`. Because each modifier is a separate bit, `k & KM_CTRL` asks "is Ctrl
held?" and `k | KM_CTRL` adds Ctrl. This is the same idea as flags packed in
an integer anywhere in graphics code.

`translate` (`DOS.C:753`) does the mapping from BIOS scan codes. The BIOS
gives Ctrl+A as character 1, so `'@' + 1` is `'A'` and the key is
`KM_CTRL | 'A'`. Keys with no character (arrows, F-keys, Alt+letters) come
with character 0 and are told apart by scan code.

### The mouse

`plat_key` also polls the mouse driver (`mouse_poll`, `DOS.C:817`). In text mode the
driver reports positions in virtual pixels, eight to a character cell each
way, so `row = y / 8` and `col = x / 8`. A change of the left button
returns `DK_MOUSE` with the global `mouse` filled in (`M_PRESS` or
`M_RELEASE`); moving with the button held returns `M_DRAG`. With a driver
that has a wheel (CuteMouse answers function 11h with 574Dh), function 3
also gives the wheel's steps in BH, and they come as `M_WHEEL`, with
`mouse.wheel` the steps.

That works only if the driver's idea of the screen matches DE's. After
every change of mode, `take_screen` resets the driver (function 0) and
then tells it the screen's size outright: functions 7 and 8 set the
horizontal and vertical range to `cols * 8 - 1` and `rows * 8 - 1`
(`DOS.C:481`). A driver may not know a VESA text mode at all, and would
otherwise keep the pointer inside the first 80 by 25 cells.

**DE draws the pointer.** A mouse driver draws its text-mode pointer by
changing the cell under it in video memory, but only in the BIOS's own
text modes (0 to 3 and 7). In a VESA text mode it takes the screen for
graphics it does not know, and its pointer never shows, though presses
still arrive. So 0.8.1 never shows the driver's pointer (a reset leaves it
hidden) and draws its own, in every size, one path for all: it looks as
the driver's does, the cell's colours swapped (AND 77FFh, XOR 7700h, the
driver's default masks). The pointer is never in `scr`: `show` puts it on
the cell only for the time `plat_show` copies the screen, then puts
`scr` back. When the mouse moves with no key pressed, `plat_key` notices
the new cell and calls `scr_pointer`, which writes two cells straight to
the screen with `plat_cell`: the one left, from `scr`, and the one
reached, swapped:

`src/SCREEN.C:331-342`
```c
void scr_pointer(int row, int col)
{
    int at = pointer_at();
    if (row == ptr_r && col == ptr_c)
        return;
    if (at >= 0)
        plat_cell(ptr_r, ptr_c, scr[at]);  /* what was under it */
    ptr_r = row;
    ptr_c = col;
    if ((at = pointer_at()) >= 0)
        plat_cell(row, col, pointer_look(scr[at]));
}
```

So there are no trails: the cell left always gets what DE drew there, and
a cell that changes under a resting pointer is drawn with the pointer on
it at the next `show`. A new screen (`scr_init`, `take_screen`) forgets
where the pointer was until the mouse says again.

### Screen sizes: resolution, counted in characters

In a text mode the card draws the characters itself, from a font, so a
text screen's "resolution" is counted in cells, not pixels. The cells
come from two numbers: how many scan lines the card shows, and how tall
the font is. A VGA shows 400 scan lines (or 350, the EGA's number) and
has fonts of 8, 14 and 16 lines in its BIOS:

```
 400 lines / 16-line font = 25 rows      (the usual 80 by 25)
 350 lines /  8-line font = 43 rows      (EGA's 43-line mode)
 400 lines /  8-line font = 50 rows
```

The columns stay 80: the VGA's text modes are 720 pixels wide, 9 to a
character. `vga_text` (`DOS.C:205`) is the whole recipe: choose the scan
lines (INT 10h, AH=12h, BL=30h), set mode 3 (which takes them), then load
the font of that height (AX=1112h for 8 lines, 1111h for 14, 1114h for
16). The BIOS works out the rows itself and writes them in its data area,
where DJGPP's `ScreenRows()` reads them.

`src/DOS.C:205-219`
```c
static void vga_text(int vmode, int lines, int font)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.h.ah = 0x12;
    r.h.bl = 0x30;                     /* the scan lines the next mode set gives */
    r.h.al = (unsigned char)(lines <= 200 ? 0 : lines <= 350 ? 1 : 2);
    bios(0x10, &r);
    memset(&r, 0, sizeof r);
    r.h.al = (unsigned char)(vmode & 0x7F);   /* AH 0: set the mode */
    bios(0x10, &r);
    memset(&r, 0, sizeof r);
    r.x.ax = font == 8 ? 0x1112 : font == 14 ? 0x1111 : 0x1114;   /* the BIOS's font of that height */
    bios(0x10, &r);
}
```

More columns need a card with more: a *VESA BIOS* (the VBE, VESA BIOS
Extensions) numbers the modes a card has beyond the VGA's from 100h up.
Most are graphics; a few are text, and these numbers are the standard
ones:

```
 108h   80 by 60       10Ah  132 by 43       10Ch  132 by 60
 109h  132 by 25       10Bh  132 by 50
```

A card need not have them, so `find_sizes` (`DOS.C:252`) asks. INT 10h
AX=4F00h fills 512 bytes with "VESA" and a far pointer (segment and
offset) to the list of mode numbers the card has, ending in FFFFh; for
each of the five that is listed, AX=4F01h describes it, and DE keeps it
only if bit 0 of its attributes says the card can show it now and bit 4
says it is text. AX=4F02h sets one (`vesa_set`). These calls write to
memory, and the BIOS can only reach the first megabyte, so DE gives them
DJGPP's *transfer buffer* (`__tb`, a block below 1 MB) and copies the
answer out with `dosmemget`. On DOSBox-X's S3 card all eight sizes are
offered; on a plain VGA only the first three.

DOS must get its own screen back, whatever happens. `plat_init` writes
down what DOS had: the mode, the rows and columns, the font's height
(BIOS data at 485h) and the VESA mode, if any (AX=4F03h). `size_back`
(`DOS.C:326`) puts that back, and it is called from `give_screen`, so
every way the screen goes back to DOS does it: DE ending, a program run
from DE, Alt+F5. `take_screen` calls `size_own` (`DOS.C:343`), so DE's
size comes back after each of these. For the ways out that skip
`plat_done`, `plat_init` registers `back_to_dos` with `atexit`, and
`crashed` as the handler of SIGSEGV, SIGFPE, SIGILL and SIGABRT. Both call
`give_screen` if DE still has the screen (`have_screen`): the size and
font, the colours, blinking, the cursor and DOS's text all go back, and
then DJGPP's own handler prints its report on DOS's screen. (Ctrl+C and Ctrl+Break do not end DE: SIGINT is ignored.)

A mode set also resets the VGA's colours. The colours DOS had were read
before DE's first mode change (`pal_learn`), so `pal_show(0)` can still
put them back.

---

## 4. The screen: cells, colour roles and themes

### The problem

DE draws menus over text, dialogs over menus, shadows under dialogs. Drawing
straight onto the real screen would flicker and would need a BIOS trip per
character. DE also needs several colour themes, and needs to follow
DOSDev's.

### The screen is an array of cells

`SCREEN.C` keeps the whole screen as an array in memory, `scr`, with `SR`
rows and `SC` columns. Cell `(r, c)` is `scr[r * SC + c]`. This is
*row-major* order, the same layout as an image in memory: row 0 first, then
row 1, and so on.

Each cell is 16 bits, exactly as the PC's text-mode video memory stores it:

```
 15        12 11         8 7                 0
 +-----------+------------+-------------------+
 | background| foreground |  character (CP437)|
 +-----------+------------+-------------------+
   attribute byte (a)        character byte (ch)

 cell = ch | a << 8          a = foreground + 16 * background
```

For example, attribute `0x1E` is foreground 14 (yellow) on background 1
(blue): Borland's editor text, and DE's until 0.7. (0.8 draws plain text
in `0x17`, light grey, and keeps yellow for function names.) The
characters are code page 437, the PC's character set, which has the box-drawing characters DE uses for frames
(`CH_H`, `CH_V` and the corners, `DE.H:126-145`).

On the original PC, attribute bit 7 makes text blink. `take_screen` turns
that off (`blink(0)`, `DOS.C:465`), so bit 7 instead gives the 8 bright
background colours, and all 16 colours can be backgrounds.

Drawing is plain array writing. `put` is the smallest piece:

`src/SCREEN.C:209-213`
```c
void put(int r, int c, int ch, int a)
{
    if (r >= 0 && r < SR && c >= 0 && c < SC)
        scr[r * SC + c] = (unsigned short)((ch & 0xFF) | (a & 0xFF) << 8);
}
```

`text`, `fill`, `box`, `border` and `hot` build on it. `hot` draws a label
such as `"~F~ile"`, where the letter between tildes is the hot key, in a
second colour. `shadow` (`SCREEN.C:294`) keeps the characters under a
window's shadow and only changes their attribute to `0x08`, dark grey on
black.

Nothing reaches the real screen until `show` is called. This is *double
buffering*, as in graphics: draw the whole frame off screen, then present
it. Dialogs rely on it: each one first calls `ed_paint` to draw the whole
editor into `scr`, then draws itself on top, then calls `show`.

### Colour roles

No drawing code uses a colour number directly. It uses a *role*: what the
thing is (`DE.H:86-93`, shortened here):

```c
A_TEXT, A_KEYWORD, A_TYPE, A_COMMENT, ... A_FUNCTION, A_OPERATOR, A_CONSTANT,
A_ESCAPE, A_SELECT, ... A_MENU, A_STATUS, ... A_GHOST, A_MARKERR, A_MARKWARN,
A_COUNT
```

There are 39 roles: the first twelve are for code (`syn_line` gives them),
the rest for the editor's own parts; `A_COUNT` is how many. The table `attr[A_COUNT]` gives
the attribute for each role in the current theme. So `draw_line` writes
`attr[roles[i]]`, and a menu writes `attr[A_MENU]`. Changing the theme only
changes the table.

### Themes: two layers of lookup

A theme in DE is two tables:

```
 role (A_KEYWORD)  --attr[]-->  attribute 0x1F  (colour 15 on colour 1)
                                      |
 colour number (0..15)  --VGA DAC-->  red, green, blue
```

1. **Role to attribute** (`rows[3][A_COUNT]`, `SCREEN.C:34-51`). There are
   three rows: Borland blue, dark palettes and light palettes.
2. **Colour number to RGB**. The VGA card turns each of the 16 colour
   numbers into a real colour through its *DAC* registers. DE can load new
   RGB values into them. This is an *indexed colour palette*, the same idea
   as a colour lookup table (CLUT) in old graphics modes.

So "Midnight" does not repaint the text with different attribute numbers.
The text is still "colour 14 on colour 1", but colour 1 now looks like
`#2e3440` instead of blue. The palettes of DOSDev's themes are in
`palettes[3][16]` (`SCREEN.C:55-62`), as `0xRRGGBB` numbers.

`theme_set` chooses both layers:

`src/SCREEN.C:116-139`
```c
void theme_set(int t)
{
    unsigned char rgb[48];
    const unsigned char *pal = NULL;
    int i, row = ROW_BORLAND;
    if (t < 0 || t >= NTHEMES)
        t = 0;
    theme = t;
    if (t == 0) {
        if (dosdev_palette(rgb) && memcmp(rgb, cga, 48))
            pal = rgb;
    } else if (t >= 2) {
        for (i = 0; i < 16; i++) {
            rgb[3 * i] = (unsigned char)(palettes[t - 2][i] >> 16);
            rgb[3 * i + 1] = (unsigned char)(palettes[t - 2][i] >> 8);
            rgb[3 * i + 2] = (unsigned char)palettes[t - 2][i];
        }
        pal = rgb;
    }
    if (pal)
        row = light(pal) ? ROW_LIGHT : ROW_DARK;
    memcpy(attr, rows[row], A_COUNT);
    use_palette(pal);
}
```

The themes are numbered 0 Follow DOSDev, 1 Borland blue, 2 Midnight,
3 Paper, 4 Solar (`theme_name`, `SCREEN.C:15`). Borland blue uses the
PC's own colours, so it sets no palette (`pal` stays `NULL`).

### Following DOSDev: DOSDEV_PALETTE

DOSDev sets the environment variable `DOSDEV_PALETTE` in every DOSBox-X it
starts (`CONTRACT.md`). It is 96 hexadecimal digits: 16 colours, times 3
bytes (red, green, blue), times 2 digits per byte. `dosdev_palette`
(`SCREEN.C:82`) reads it. Anything that is not exactly 96 hex digits is not
used, and DE stays in Borland blue. If the palette is the PC's own (`cga`,
`SCREEN.C:65`), DE changes nothing, because nothing would change.

Which role row to use depends on whether the window background (colour 1)
is light or dark:

`src/SCREEN.C:99-103`
```c
static int light(const unsigned char rgb[48])
{
    long r = rgb[3], g = rgb[4], b = rgb[5];
    return 2126 * r * r + 7152 * g * g + 722 * b * b > 5000L * 255 * 255;
}
```

This is a brightness test. The weights 0.2126, 0.7152 and 0.0722 (here
times 10,000) are the Rec. 709 luminance coefficients: green looks
brightest to the eye, blue darkest. Squaring each 8-bit value roughly undoes
the screen's gamma, as the comment says. Dividing both sides by
10,000 × 255², the test is

```
 0.2126 (r/255)^2 + 0.7152 (g/255)^2 + 0.0722 (b/255)^2  >  0.5
```

that is, "is colour 1 more than half as bright as white?" Paper's colour 1
is `#f4f1e8`, so it is light; Midnight's `#2e3440` is dark.

### Putting colours on the VGA (DOS.C)

`plat_palette` (`DOS.C:170`) receives the 48 bytes. `pal_show`
(`DOS.C:154`) writes them into the DAC with INT 10h, function 1010h. The DAC
holds 6 bits per channel (0 to 63), so each 8-bit value is shifted right by
two: `pal_want[3 * i] >> 2` divides by 4.

Two details matter:

- A text colour number is not the DAC register number. It goes through the
  attribute controller first (on a standard VGA, colour 6 uses DAC register
  20, and colours 8 to 15 use registers 56 to 63). `pal_map`
  (`DOS.C:110`) asks the BIOS which register each colour uses (function
  1007h), and `pal_learn` (`DOS.C:123`) also what colour it holds
  (function 1015h). A mode change can change which register a colour
  uses, so `pal_map` is asked again after each one (see [Screen
  sizes](#screen-sizes-resolution-counted-in-characters)).
- What DE found is kept in `pal_found`. While another program has the
  screen, and after DE ends, those colours are put back (`give_screen`
  calls `pal_show(0)`, `DOS.C:637`). So DOS and your own programs never see
  DE's theme.

### Choosing the colours of code

A page of C is mostly names and punctuation. Until 0.7 those were all
drawn in the text colour, yellow, so a page was mostly yellow. 0.8 gives
names and punctuation roles of their own (chapter 6) and makes plain text
the quiet colour. Two things decide whether a colour works, and the test
"Syntax colours: contrast on every palette" measures both on each palette
(the PC's own, Midnight, Paper and Solar), each with its row of `rows`:

- **Contrast with the background.** The WCAG formula: each colour's
  *relative luminance* L is 0.2126 R + 0.7152 G + 0.0722 B, after undoing
  the screen's gamma on each channel, and the ratio is
  (L1 + 0.05) / (L2 + 0.05), from 1 (the same) to 21 (black on white).
  3:1 is WCAG's least for large text, which a text-mode character is
  (8 by 16 pixels, blown up to fill the screen); comments may go down to
  2.5:1, as they are read less closely. The lowest DE uses is 3.1:1, for
  comments on Midnight.
- **Difference from what stands next to it.** Two colours can both read
  well on blue and still look alike. The test turns each colour into CIE
  Lab, a space made so that distance follows what the eye sees, and asks
  for a distance (ΔE) of 15 or more between roles that stand side by
  side: a name and the `(` after it, a string and its escapes, a keyword
  and a type.

There are only sixteen colours, and on a dark palette fewer that differ
enough. So some roles share one where they are seldom side by side:
operators and keywords (white in Borland blue), numbers and constants,
and escapes with keywords (escapes are only ever inside strings).
Brackets, `;` and `,` are drawn in the plain text's colour, as most
editors draw them (on Paper, in comments' grey). They must reach 4.5:1,
WCAG's level for ordinary text, not 3:1: they are thin strokes, and a
learner matches `{` with `}` by eye.

### Why this way

- One array plus "write only changed rows" gives flicker-free drawing with
  few BIOS trips.
- Roles keep colour decisions in one table. Adding a theme is adding data,
  not code.
- Changing the DAC instead of the attributes lets one set of role rows serve
  four different palettes, and matches how DOSDev itself describes a theme:
  as 16 RGB colours.

---

## 5. How a file is stored and edited

### The problem

A file must be held in memory so that typing, deleting, undo, drawing and
colouring are all quick, and so that the file is written back exactly as it
was read (line endings, a missing last line break, a DOS end-of-file mark).

### The data structure: an array of lines

DE holds a file as an array of lines. Each line is its own growable string.
This is not a *gap buffer* (one big array with a movable hole at the
cursor) and not a *rope* (a tree of pieces). It is simpler than both.

`src/DE.H:149-156`
```c
typedef struct {
    char kind;                 /* 'i' inserted, 'd' deleted */
    int l1, c1, l2, c2;        /* the range: inserted, or deleted from */
    char *text; int n;         /* what was inserted or deleted */
    int group;                 /* undone and redone together */
    int cy, cx;                /* the cursor before */
    int *mk, nmk;              /* the marks this change took with the lines (marks_dropped), for undo and redo */
} Change;
```

A `Line` has a pointer to its bytes (`s`), how many bytes it holds (`len`),
how many it has room for (`cap`), and a stamp. The bytes never include the
line break, and are always followed by a 0 byte, so `s` is also a normal C
string. A `Buffer` (`DE.H:158-180`) holds the array `ln` of `n` lines, with
room for `cap`:

```
 Buffer b
 +--------------+
 | ln  ---------+--> [0] { s --> "int main(void)\0"   len 14, cap 16 }
 | n   = 4      |    [1] { s --> "{\0"                len  1, cap 16 }
 | cap = 64     |    [2] { s --> "    return 0;\0"    len 13, cap 16 }
 | cy, cx       |    [3] { s --> "}\0"                len  1, cap 16 }
 | ...          |    [4] ... [63]  room, not yet used
 +--------------+
```

There is always at least one line. An empty file is one empty line.

Both arrays grow by doubling. `line_reserve` (`BUFFER.C:59`) starts a line
at 16 bytes and doubles until the text plus its 0 fits; `lines_reserve`
(`BUFFER.C:90`) starts the line array at 64 entries. Doubling means a line
that grows to `m` bytes is moved at most about `log2(m)` times, and the
total copying is at most about `2m` bytes: the cost per added byte is
constant on average.

**What things cost.** Inserting a byte in a line of length `m` moves up to
`m` bytes. Inserting or deleting a whole line moves the `Line` structs after
it. A `Line` is 16 bytes on DJGPP (a 4-byte pointer and three 4-byte
numbers), so an Enter near the top of a 10,000-line file moves about
160 KB. `DE /SPEED` measures what these cost on a given computer.

**Why lines.** Everything else in DE works line by line: drawing (one screen
row per line), colouring (a state at the start of each line), the row cache
(a stamp per line), compiler messages (a line number). With an array of
lines, line `l` is simply `b->ln[l]`, with no searching. The price is the
`memmove` of `Line` structs when lines come and go, which is cheap for the
file sizes DE is for (it refuses files over 16 MB, `DE_MAX_FILE`,
`DE.H:14`).

### Positions, the cursor and the selection

A position in the text is a pair (line, byte): `cy` and `cx` for the
cursor. Both start at 0. `cx` counts bytes, not screen columns, because a
tab is one byte but several columns wide.

The screen column of byte `c` is worked out by `x_of` (`EDITOR.C:83`),
using `next_x`:

`src/EDITOR.C:78-81`
```c
static int next_x(int x, int ch)
{
    return ch == '\t' ? (x / opt_tab + 1) * opt_tab : x + 1;
}
```

With integer division, `(x / T + 1) * T` is the next multiple of `T` that is
greater than `x`. With `T = 8`: from column 0 a tab goes to 8, from 5 to 8,
from 8 to 16. `c_of` (`EDITOR.C:91`) goes the other way: the byte at a
screen column.

`want` remembers the screen column the cursor wants to be in. Moving up and
down keeps `want`, so passing through a short line does not lose your
column.

The selection is a flag and an *anchor*: `sel`, `sy`, `sx`. The other end of
the selection is always the cursor. `sel_range` (`EDITOR.C:118`) orders the
two ends so the start comes first. Shift plus a moving key sets the anchor
where the cursor was, then moves the cursor (`move`, `EDITOR.C:960-965`).

### Two changes make all the others

Every change to the text is one of two functions:

- `buf_insert(b, l, c, text, n)`: insert `n` bytes at (l, c). The text may
  hold `'\n'`, which splits lines. The cursor goes to the end of what was
  inserted.
- `buf_delete(b, l1, c1, l2, c2)`: delete from (l1, c1) up to (l2, c2). The
  cursor goes to the start.

Typing, Enter, Backspace, paste, indenting, commenting, moving lines,
replace: all of them, in `EDITOR.C`, are built from these two. That is what
makes undo simple: there are only two kinds of change to undo.

Each of the two records a `Change` and calls a "raw" function that does the
work: `raw_insert` (`BUFFER.C:164`) and `raw_delete` (`BUFFER.C:229`).
`raw_insert` with line breaks keeps the tail of the line (the part after the
cursor), opens a gap in the line array, fills the new lines, and puts the
tail on the end of the last one. `raw_delete` over several lines joins the
start of the first line to the end of the last, frees the lines between,
and closes the gap.

### Undo and redo

The buffer keeps every change since the file was opened in the array `ch`,
with `nch` entries. `upos` is how many of them are in effect now:

```
 ch:  [0] [1] [2] [3] [4]
                   ^       ^
                 upos=3   nch=5     undo moves upos left; redo moves it right
```

- **Undo** (`buf_undo`, `BUFFER.C:396`) steps back: an insert is undone by
  deleting its range, a delete by inserting its text again. It keeps going
  while the changes have the same `group` number, so a group is undone as
  one step. Then the cursor goes back to where it was before the change
  (`cy`, `cx` in the `Change`).
- **Redo** (`buf_redo`, `BUFFER.C:419`) plays them forward again.
- **A new change after an undo** throws away the changes that could have
  been redone (`push`, `BUFFER.C:314-315`).
- **Modified or not.** `saved` is the value `upos` had when the file was
  last saved. The file has unsaved changes exactly when
  `upos != saved` (`buf_modified`, `BUFFER.C:444`). If the saved state is
  thrown away by a new change, `saved` becomes -1, which `upos` can never
  equal again.

Groups come from `edit_begin` (`EDITOR.C:168`). Each editing key has a kind:
0 for most edits, 1 for typing, 2 for Backspace, 3 for Delete. A key of the
same kind as the last one, at the place where the last one left the cursor,
joins its group. Anything else starts a new group (`buf_group`). So
Backspace pressed five times is one undo step; Backspace, then a move, then
Backspace is two. Inside `buf_insert`, typing also joins the previous
`Change` record itself (step 4 of chapter 2), so a typed word is one record,
not one per letter.

### A worked example

Start with an empty file: one line, `""`. Type `a`, `b`, press Enter, then
Backspace.

1. **`a`**. `edit_begin(b, 1)` starts a new group, say group 1. `buf_insert`
   records `ch[0] = { 'i', (0,0)-(0,1), "a", group 1 }`. Line 0 is `"a"`.
2. **`b`**. Same kind, and the cursor is where `a` left it, so no new group.
   `buf_insert` sees that `ch[0]` is an insert in this group that ends at
   (0,1), and extends it: `ch[0] = { 'i', (0,0)-(0,2), "ab" }`.
3. **Enter**. `newline` (`EDITOR.C:1111`) uses kind 0, so a new group, 2.
   The text has a line break, so it is a new record:
   `ch[1] = { 'i', (0,2)-(1,0), "\n" }`. `raw_insert` keeps the tail of
   line 0 (empty here), opens a slot after line 0 in the line array, and
   makes the new line 1 `""` plus the tail.
4. **Backspace** at (1,0). A new group, 3. `backspace` (`EDITOR.C:1194`)
   calls `buf_delete(b, 0, 2, 1, 0)`. `buf_text` copies what is about to go
   (`"\n"`), and `ch[2] = { 'd', (0,2)-(1,0), "\n" }`. `raw_delete` joins
   line 0 and line 1 and removes line 1.

```
 ch[0]  i  (0,0)-(0,2)  "ab"   group 1
 ch[1]  i  (0,2)-(1,0)  "\n"   group 2
 ch[2]  d  (0,2)-(1,0)  "\n"   group 3        upos = nch = 3
```

Now Ctrl+Z three times. The first undoes `ch[2]`: insert `"\n"` at (0,2), so
there are two lines again. The second undoes `ch[1]`: delete (0,2)-(1,0),
back to `"ab"`. The third undoes `ch[0]`: delete (0,0)-(0,2), back to `""`.
`upos` is 0. Ctrl+Y three times plays them forward.

The random-edit test (`random_rounds`, `test/DETEST.C:1796`) checks exactly
this property: after 600 random keys, undoing everything gives back the
empty file, and redoing everything gives back the same text.

### Loading and saving

`buf_load` (`BUFFER.C:566`) reads the whole file with one `fread`, then cuts
it into lines. On the way it notes three things, so the file can be written
back the same way:

- **Line endings.** DOS ends lines with CR LF (`"\r\n"`), Linux with LF
  alone. DE counts both and keeps CRLF if at least half of the line breaks
  are CRLF (`crlfs * 2 >= lfs`, `BUFFER.C:613`). A file with no line breaks
  counts as CRLF.
- **The last line break.** `final_nl` says whether the last line ends with
  one.
- **Ctrl+Z.** Old DOS programs end text files with byte 1Ah. `ctrlz` keeps
  it, and it is not shown as text.

`save_file` first has the text put into the buffer's recovery copy for
that file (`rec_before_save` in `RECOVER.C`, its rule I7); then
`buf_save` (`BUFFER.C:712`) writes the file itself in place, by the name
it was read from (rule W1, in the comment above it), and only when that
returned 0, the file flushed and closed, does `rec_saved` delete the
copy. Until 0.10.1 a save wrote `NAME.$$$`, removed the old file and
renamed the new one onto its name; in DOSBox-X, whose listing of a
folder can be older than the folder, the remove and the rename reached
two different files that differ only in case, and one was lost. Written
in place, the only file touched is the one DOS gives for that name. If
the copy can't be written, the file is not touched; if the file can't
be, the copy stays, and the next open offers it.

**Changed on disk.** When it loads or saves, the buffer remembers the
file's time and size (`disk_time`, `disk_size`). `buf_changed_on_disk`
(`BUFFER.C:465`) compares both, because DOS file times move in 2-second
steps, so two saves close together can have the same time. Saving over a
file that another program changed asks first (`save_file`,
`EDITOR.C:824-835`), and coming back from a build or a run checks every
open file (`ed_check_disk`, `EDITOR.C:736`). Answering Keep mine there takes
the file's time and size as they are now (`buf_disk_seen`, `BUFFER.C:477`),
so the same change is not asked about again.

---

## 6. Syntax colouring: a small state machine

### The problem

To colour a line you must know whether it starts inside a comment that
began on an earlier line. Working that out by reading the file from the top
for every line drawn would be slow on a long file.

### One line at a time, with a state

`syn_line` (`SYNTAX.C:1119`) is the contract for every language:

```
 syn_line(language, line text, state at the start)
     -> a role for every byte of the line
     -> the state at the end of the line
```

The state is a small number (`SYNTAX.C:26`):

```c
enum { S_NORMAL, S_CCOMMENT, S_PBRACE, S_PPAREN, S_RAW };
```

C needs one extra state: inside `/* ... */`. Pascal needs two: inside
`{ ... }` and inside `(* ... *)`. C++ has C's comment, and also raw strings,
which take every state from `S_RAW` up (see [C++: a state that remembers a
delimiter](#c-a-state-that-remembers-a-delimiter) below). For every other
language, DE's colouring has no comment that can cross a line break, so
those lines always end in `S_NORMAL`. For C:

```
                  "/*" with no "*/" after it on the line
     +----------+ --------------------------------------> +------------+
     | S_NORMAL |                                         | S_CCOMMENT |
     +----------+ <-------------------------------------- +------------+
                         "*/" found on a later line
     (a whole line with no "*/" stays in S_CCOMMENT)
```

You can see both arrows in `syn_c`. Starting inside a comment, it looks for
the end (the second half is the same for a C++ raw string):

`src/SYNTAX.C:587-605`
```c
    if (state == S_CCOMMENT) {
        for (j = 0; j + 1 < n && !(s[j] == '*' && s[j + 1] == '/'); j++)
            ;
        if (j + 1 >= n) {
            paint(role, 0, n, A_COMMENT);
            return S_CCOMMENT;
        }
        paint(role, 0, j + 2, A_COMMENT);
        i = j + 2;
    } else if (state >= S_RAW) {
        if ((j = raw_end(s, n, 0, state)) < 0) {
            paint(role, 0, n, A_STRING);
            return state;
        }
        j = suffix(s, n, j);
        paint(role, 0, j, A_STRING);
        i = j;
        first = 0;
    }
```

The rest of `syn_c` is a scanner: it walks the line from left to right,
and at each position decides what starts there (a comment, a `#`
directive, a string, a number, a word, a bracket), paints that stretch with
`paint`, and jumps past it. Words get their colour from `word_role`, and
those in no list from `c_name` (see [More than keywords](#more-than-keywords-names-operators-and-escapes)).

### The states as a sequence

Call the state at the start of line `i` *s(i)*. The first line starts in
`S_NORMAL`, and each line's end state is the next line's start state:

```
 s(0) = S_NORMAL
 s(i+1) = f(line i, s(i))          where f is syn_line
```

This is a recurrence, like a sequence defined by a step function. DE keeps
the values it has worked out in the array `hs` of the buffer: `hs[i]` is
*s(i)*, known to be right for every `i < hvalid`. `buf_state(b, upto)`
(`BUFFER.C:505`) extends the known part up to the line asked for:

`src/BUFFER.C:524-539`
```c
    for (i = b->hvalid; i <= upto;) {
        const Line *L = &b->ln[i - 1];
        unsigned char v;
        if (rcap < L->len + 1) {
            rcap = L->len + 64;
            role = xrealloc(role, rcap);
        }
        v = (unsigned char)syn_line(b->lang, L->s, L->len, b->hs[i - 1], role);
        if (i >= b->hdirty && i < b->hknown && v == b->hs[i]) {
            i = b->hknown;              /* as it was: so are the rest */
            b->hknown = b->hdirty = 0;
            jumped = 1;
            continue;
        }
        b->hs[i++] = v;
    }
```

For drawing, `ed_paint` asks for the states up to the bottom of the
screen, so only the lines above and on the screen are worked out. Opening a long file at
its top costs nothing for the lines below.

### Stopping early after a change

When a line changes, `touched` (`BUFFER.C:106`) moves `hvalid` back to just
after it: the states after the changed line may now be wrong. But usually
they are not. Typing a letter in the middle of a function changes no
comment. So DE keeps the old states (up to `hknown`) and, while working them
out again, compares each new state with the old one. `hdirty` marks the end
of the changed lines.

The reason this is safe is a small induction. Suppose the lines changed are
all before line `d`, and for some `k >= d` the new state equals the old one,
*s'(k) = s(k)*. Every line from `k` on is the same as before, and *f* is the
same function, so *s'(k+1) = f(line k, s'(k)) = f(line k, s(k)) = s(k+1)*,
and so on for every line after. All the remaining old states are right, and
the loop jumps to `hknown`.

An example. A C file has 100 lines and all 100 states are known. You type
`/*` at the end of line 10. `touched` sets `hvalid` to 11, keeps the old
states up to 100 (`hknown`), and sets `hdirty` to 11. Now:

- *s'(11)* is `S_CCOMMENT`; the old *s(11)* was `S_NORMAL`. Different:
  store it.
- Lines 11, 12 ... are now inside the comment. Each new state is
  `S_CCOMMENT` and each old one `S_NORMAL`. Different: store them.
- Line 20 is `x = 1; /* note */`. Starting inside the new comment, the
  first `*/` on it ends that comment, so the new state after line 20 is
  `S_NORMAL`. The old *s(21)* was `S_NORMAL` too. Equal: everything after is
  as it was. The loop jumps to 100.

The work is proportional to how far the change really reaches, not to the
size of the file.

When lines are inserted or deleted, the old states belong to other lines
now (line 50 used to be line 49). `touched` is told so (`moved`) and keeps no
old states at all.

The three numbers `hvalid`, `hknown` and `hdirty` are the subtlest
bookkeeping in DE. The test `buf_state_check` (`BUFFER.C:549`) works every
kept state out again from the top and compares; the random test calls it
after every key, on a C file, a C++ file and a Pascal file.

The state of line 0 is always `S_NORMAL`, and `buf_state` writes it every
time (`BUFFER.C:521`). Before 0.7 it was written only when `hvalid` was 0,
but `buf_load` sets `hvalid` to 1 itself, so `hs[0]` held whatever the
memory held. In C only a stray 1 showed (the first line coloured as a
comment); C++'s many states made any stray value show.

### C++: a state that remembers a delimiter

C++ has one more thing that crosses lines: a raw string, `R"x( ... )x"`.
Nothing inside it is special (no `\` escapes, no comments), and only `)x"`,
with the same delimiter `x`, ends it. A delimiter can be up to 16
characters, so a line that ends inside a raw string must say *which*
delimiter it waits for, and the state is one byte.

DE gives each delimiter a number the first time it sees it (`raw_state`,
`SYNTAX.C:348`): the empty delimiter is 0, the next one seen is 1, and so
on, kept in a table for as long as DE runs. The state is `S_RAW` plus that
number:

```
 auto s = R"x(one          ends in S_RAW + 1    ("x" got number 1)
 two )" still              ends in S_RAW + 1    )" is not )x"
 )x"; int k;               ends in S_NORMAL
```

Starting a line in such a state, `syn_c` looks for the end with `raw_end`
(`SYNTAX.C:368`), as the code above shows. On the line where a raw string
starts, `raw_open` (`SYNTAX.C:392`) checks that `R"` is followed by a
delimiter and a `(`; if not, it is an ordinary string after a name `R`.

Why numbers given out once, and not, say, a hash of the delimiter? The
stop-early argument above needs *f*, the state after a line, to depend only
on the line and the state before it. A number that never changes its
meaning keeps that true: `S_RAW + 1` means "waiting for `)x"`" on every
line, in every file, and when `buf_state_check` works it all out again from
the top. A hash could give two delimiters the same state, and a line would
then end a raw string it should not. The price is a fixed table: 256 states
in a byte, less the four others, is 252 numbers. 251 are for delimiters
(`raw_delim`, `SYNTAX.C:345`), the empty one included. The last,
`RAW_WILD`, is for every delimiter that comes after the table is full: such
a string ends at the first `)` followed by up to 16 delimiter characters and
a `"` (`raw_end`, `SYNTAX.C:368`). That can be too early, never too late,
and it is one fixed rule, so the stop-early argument still holds.

The C++ scanner is `syn_c` itself, with `cpp` set: C++'s word lists, raw
strings, the prefixes of `u8"..."` and `L'x'`, suffixes such as `"x"s`
(`suffix`, `SYNTAX.C:323`), and digit separators and exponent signs in
numbers (`c_number`, `SYNTAX.C:302`). A `.C` file gets none of these.

### More than keywords: names, operators and escapes

A keyword is found by looking the word up (next section). Most words on
a line are not keywords, though, and 0.8 tells them apart by what is
around them. `c_name` is asked about every word that is in no list:

`src/SYNTAX.C:521-537`
```c
static int c_name(const char *s, int n, int i, int j, int lead, int tag, int go)
{
    int k = j;
    while (k < n && (s[k] == ' ' || s[k] == '\t'))
        k++;
    if (tag)
        return A_TYPE;
    if (go || (lead && k < n && s[k] == ':' && (k + 1 >= n || s[k + 1] != ':')))
        return A_PREPROC;
    if (all_caps(s + i, j - i))
        return A_CONSTANT;
    if (j - i > 2 && s[j - 2] == '_' && s[j - 1] == 't')
        return A_TYPE;
    if (k < n && s[k] == '(')
        return A_FUNCTION;
    return A_TEXT;
}
```

`j` is the end of the word and `k` the first thing after it that is not a
space, so `main (void)` is a function as well as `main(void)`. The order
matters: a name first on its line with one `:` after it is a label
(`again:`), but `std::cout` is not, because of the second `:`. `MAX(a, b)`
is a constant, not a function, because macros are written in capitals.

Two facts come from the word *before*: `tag` (it was `struct`, `union`,
`enum`, `class` or `typename`, so this name is a type) and `go` (it was
`goto`, so this is a label). `syn_c` keeps them in two variables, and
clears both at every token that is not a space:

`src/SYNTAX.C:687-696`
```c
                int r = word_role(lang, s + i, j - i);
                if (was_name)
                    r = j < n && s[j] == '(' ? A_FUNCTION : A_CONSTANT;   /* #define NAME, NAME( */
                else if (pp && j - i == 7 && !memcmp(s + i, "defined", 7))
                    r = A_PREPROC;
                else if (r == A_TEXT)
                    r = c_name(s, n, i, j, lead, was_tag, was_go);
                tag = r == A_KEYWORD && one_of(s + i, j - i, " struct union enum class typename ");
                go = r == A_KEYWORD && j - i == 4 && !memcmp(s + i, "goto", 4);
                paint(role, i, j, r);
```

These variables live only while one line is scanned. A `struct` at the
end of one line does not make the first word of the next a type. That is
on purpose: anything carried from line to line would have to go into the
state, and the state must stay one byte that means the same everywhere
(see the stop-early argument above).

Punctuation is one table lookup, `c_punct`: `( ) [ ] { } ; ,` are
symbols, the rest of C's punctuation operators. Inside a string,
`c_escapes` (`SYNTAX.C:478`) walks the bytes between the quotes and
paints what `c_escape` takes as an escape (`\n`, `\x1B`, `\033`) and
what `c_conversion` (`SYNTAX.C:447`) takes as one of printf's conversions.
That one is a small grammar, read left to right:

```
 %  [flags - + # 0]  [width: digits or *]  [. precision]  [length h hh l ll L z j t]  conversion d i o u x X f F e E g G a A c s p n
```

A space is a flag in real printf, but it is left out here: `"100% sure"`
would otherwise read as `% s`. All of this is extra work only for the
characters on the line, done once each, so a line costs what it cost
before, plus a little; and the row cache (chapter 7) keeps a line that has
not changed from being coloured again at all.

What is left out: a type the program makes itself, such as `typedef struct
{ ... } Object;`, is plain text where it is used. Knowing it would need the
project's other files. SYMBOLS.C reads files for Ctrl+L and F12, but only
when asked, and keeps no index to ask while drawing; making one, and
keeping the row cache right when it changes, is more than this change was
worth.

### Finding keywords quickly: hash tables

Every word on a line has to be looked up: is `while` a keyword, is `int` a
type? Each language's word lists are written as one string with spaces
around each word (`C_KEYWORDS`, `SYNTAX.C:550`; C++ has its own,
`CPP_KEYWORDS`, `SYNTAX.C:565`). The first time a language
is coloured, `word_role` (`SYNTAX.C:1090`) puts all its words into one *hash
table*.

The hash function is FNV-1a:

`src/SYNTAX.C:196-205`
```c
static unsigned word_hash(const char *s, int n, int nocase)
{
    unsigned h = 2166136261u;
    int i;
    for (i = 0; i < n; i++) {
        h ^= (unsigned char)(nocase ? up(s[i]) : s[i]);
        h *= 16777619u;
    }
    return h;
}
```

It mixes each byte into a 32-bit number with an exclusive-or and a multiply.
The multiply overflows on purpose: for `unsigned` numbers C defines that
arithmetic wraps around modulo 2³², so this is arithmetic in the ring of
integers modulo 2³². (For signed `int`, overflow is undefined behaviour,
which is why hash code uses `unsigned`.)

The table has a power-of-two size, at least twice the number of words. The
slot is `h & mask`, where `mask` is the size minus 1: for a power of two,
`h & (2^k - 1)` equals `h mod 2^k`, and is quicker. If a slot is taken, DE
tries the next one (`h++`): this is *linear probing*. The table is never
more than half full, and Knuth's analysis of linear probing gives about
(1 + 1/(1 - α)) / 2 = 1.5 slots looked at, on average, for a word that is
there, at load factor α = 1/2.

For languages where case does not matter (assembly, Pascal, BASIC, batch),
the hash and the comparison use upper case (`nocase`).

### Which language a file is

`lang_of` (`SYNTAX.C:71`) decides from the name: `Makefile` or `.MAK` is
Make, `.C` and `.H` are C, `.CPP .CXX .CC .HPP .HH .HXX` are C++, and so on.
The extension lists are strings like `" C H "`, and `ext_is`
(`SYNTAX.C:34`) looks for `" EXT "` in them, with the spaces, so `C` does
not match inside `CC`. A file with no extension in a folder called `c++` or
`cxx` is C++ too (`std_header`): that is where the C++ library's headers
are, and `<vector>` is a file called `vector`.

A `.H` file can be either. `lang_of_text` (`SYNTAX.C:134`) reads the first
4 KB of the text for a clear sign of C++: a line that starts with `class `,
`namespace `, `template` or `#include <name>` with no dot in the name, not
inside a `/* */` comment. `buf_load` asks it with the file's bytes, and
`buf_save` with the buffer's first lines (`lang_now`, `BUFFER.C:683`), so a
new header becomes C++ when it is first saved with C++ in it.

`lang_family` turns C++ into C where the two must work together: words from
the other open files, Go to definition (a C++ program has C headers), F12 on
`#include`, and Enter's indent after `{`.

### Why this way

- One state number per line is all the memory the cache needs (one byte a
  line, in `hs`).
- Only the start-of-line states are cached. The roles of the bytes of a
  line are worked out again each time the line is drawn, which is cheap,
  and the row cache (chapter 7) avoids even that for unchanged lines.
- Recognising languages by simple scanning, not by parsing, means a file
  with errors in it still colours sensibly.

The limits of this approach are in [Rough edges](#12-rough-edges).

---

## 7. Drawing the editor window

### The layout

On an 80 by 25 screen:

```
 row  0   menu bar                                          menu_bar()
 row  1   +--[#]------------ NAME.C ---------------- 1/2 -+  frame, title
 row  2   | 1 int main(void)                             ^|  TY = 2: first text row
  ...     | gutter | text ...                            #|  TH() = SR - 4 = 21 rows
 row 22   |                                              v|  last text row
 row 23   +- 12:5 ----------------------------------------+  frame, line:column
 row 24   status line                                       status_line()
          col 0, then gutter, then text from tx = 1 + g; scroll bar at col SC - 1
```

`TY` is 2 (`EDITOR.C:25`) and `TH()` is `SR - 4` (`EDITOR.C:28`): the rows
left after the menu bar, the two frame rows and the status line. The
columns are those of the view being drawn: from `view_x()`, `view_w()`
wide, which is the whole screen until the window is split (section 8.9).

### The gutter

With line numbers on, the gutter is wide enough for the largest line number,
at least 3 digits, plus a space (`gutter`, `EDITOR.C:30`):

```
 d = number of decimal digits of n  (the file's line count)
 g = max(d, 3) + 1
```

A 50-line file has `g = 4`; a 1,234-line file has `g = 5`. The text starts
at column `tx = 1 + g`, and is `tw = SC - 2 - g` columns wide (one column
for the left frame, one for the scroll bar). With 80 columns and `g = 4`,
`tw = 74`.

### Scrolling arithmetic

`top` is the first file line shown; `left` is the first screen column of the
text shown. A file position (line `cy`, screen column `x`) lands on the
screen at

```
 row = TY + cy - top
 col = tx + x - left        (tx = 1 + g)
```

`follow` (`EDITOR.C:191`) keeps the cursor in view:

`src/EDITOR.C:199-204`
```c
    if (b->cy < b->top) b->top = b->cy;
    if (b->cy >= b->top + th) b->top = b->cy - th + 1;
    if (b->top < 0) b->top = 0;
    x = x_of(&b->ln[b->cy], b->cx);
    if (x < b->left) b->left = x < 8 ? 0 : x - 8;
    if (x >= b->left + tw) b->left = x - tw + 8;
```

Vertically it keeps `top <= cy <= top + th - 1`, scrolling as little as it
must. With `th = 21`, moving the cursor to line 30 from the top of the file
gives `top = 30 - 21 + 1 = 10`, and the cursor is on row `2 + 30 - 10 = 22`,
the last text row.

Sideways it scrolls 8 columns more than it must, so typing at the right
edge does not scroll on every key. Pressing End on a 200-character line
with `left = 0`: `x = 200 >= 0 + 74`, so `left = 200 - 74 + 8 = 134`, and
the cursor is at screen column `5 + 200 - 134 = 71`. Home then gives
`x = 0 < 134`, so `left = 0`.

PgDn moves both the cursor and `top` by `th - 1` lines (`EDITOR.C:1018-1019`),
so one line of the old page stays on screen as a reference. `center`
(`EDITOR.C:212`) puts a line in the middle, for jumps.

### The scroll bar

The scroll bar (`scrollbar`, `EDITOR.C:2328`) has an arrow at each end and
`th - 2` track cells between. The thumb's position on the track is

```
 pos = floor( (th - 3) * cy / (n - 1) )        0 <= pos <= th - 3
```

a straight proportion: the first line gives 0, the last line gives `th - 3`.
A click on the track does the inverse (`mouse_key`, `EDITOR.C:1989`):

```
 cy = floor( (r - TY - 1) * (n - 1) / (th - 3) )
```

where `r - TY - 1` is the track cell clicked.

### The row cache

Most keys change one line or none. `cached_line` (`EDITOR.C:2286`) avoids
drawing a line again when nothing it depends on changed. It describes a line
drawing by a key:

`src/EDITOR.C:2279-2284`
```c
#define SLOTS 256
#define COLS 132
typedef struct { const Buffer *b; unsigned stamp; char uses[40]; int ok, hs, lang, left, tx, tw, tab, theme, s1, s2, nl, m1, m2, guide, ws; } LineKey;
static LineKey slot_key[SLOTS];
static unsigned short slot_cells[SLOTS][COLS];
static int no_cache;
```

The key holds the line's stamp, its start state, the language, the view,
the tab width, the theme, where the selection and bracket marks fall on
it, and since 0.9 the word whose uses are marked (`uses`, the word
itself: two words can share a hash, and the first 0.9 keyed it by one,
so a line could keep the marks of the word before), the guide's column
and whether tabs and spaces are shown. The word changes only when the
cursor moves onto another, so moving within a word draws nothing again. If the key in slot `(stamp + tx) % 256` is the same (compared with `memcmp`),
the cells saved there are copied into `scr`. Otherwise the line is drawn
and saved in that slot. Because the key includes the stamp and not the
screen row, a line that scrolled to another row is still found.

This is *memoisation*: a function's answer is kept, indexed by its inputs.
The stamp makes the key cheap: instead of comparing a line's text,
`restamp` (`BUFFER.C:74`) gives the line a new number from a counter at
every change, so "same stamp" means "same text". The `memset(&k, 0, ...)`
at `EDITOR.C:2292` matters for this. A struct can have unused padding
bytes between its parts, and `memcmp` compares those too; zeroing the whole
key first makes the padding the same every time.

Two kinds of line are never cached: the cursor's line while a suggestion
ghost shows on it, and every line on a screen so wide that the text
area reaches past column 132, that is when `SC - 1 > 132`
(`EDITOR.C:2315`). The test `ed_paint_check` (`EDITOR.C:2507`) draws the
screen with the cache and again without it, and checks that both are the
same.

### The status line

`status_line` (`EDITOR.C:2341`) shows the first of these that applies:

1. a message from `ed_message` (until the next key);
2. the suggestion Tab would take, with its signature from the reference;
3. a compiler error, warning or note on the cursor's line;
4. the signature of the function whose brackets the cursor is in;
5. the main keys, and on the right the language, CRLF or LF, and INS or
   OVR.

It records where each key hint is (`hints[]`), so a mouse click on the
status line can run that command.

---

## 8. The other parts

### 8.1 Starting and stopping: MAIN.C

`main` (`MAIN.C:268`) does things in this order:

1. `/?`, `/H` or `--help` prints the usage and stops. `/CHECK FILE` runs
   `de_check` and stops (`MAIN.C:280-286`).
2. `plat_init` takes the screen (it needs at least 80 by 25).
3. `scr_init` makes the screen array, `theme_set(0)` sets Follow DOSDev.
4. `find_config` puts `DE.CFG` next to `DE.EXE` (from `argv[0]`), and
   `config_load` reads it. Options are `key=value` lines.
5. `ed_init`, then each file named on the command line is opened. `+LINE`
   before a file opens it at that line; `+LINE` as the last argument moves
   to that line in the last file opened.
6. The main loop, then `theme_done` and `plat_done` to give the screen back.

`DE /CHECK FILE` (`MAIN.C:133`) does steps 2 and 3, puts everything back,
and writes `DE 0.7 ok` into FILE. It exists so that DOSDev's build can prove
the `DE.EXE` it made starts, without a keyboard (`CONTRACT.md`).

`DE /SPEED FILE` runs `ed_speed` (`EDITOR.C:2585`): it times drawing,
showing, moving and typing, each for about a second by the BIOS clock.

`#ifndef DE_NO_MAIN` (`MAIN.C:116`, `MAIN.C:218`) leaves `main` out when the
tests are compiled, because the test program has its own `main`.

### 8.2 Menus and dialogs

**The problem.** A dialog must take keys and draw itself over the editor
until the user answers.

**How.** Each menu and dialog in `DIALOG.C` runs its own loop until it has an
answer. The pattern is always the same:

```
 for (;;) {
     ed_paint();          draw the editor into scr
     ... draw the dialog on top ...
     show(...);           present it
     k = plat_key();      wait
     ... react; return when answered ...
 }
```

This is called a *modal* loop: while it runs, the main loop is paused inside
the call to it. It keeps the code simple. The caller writes
`if (input_box(...))` and gets the answer back as a return value, with no
callbacks or saved state.

**Menus** are tables. Each item has a label, a key to show, and a command
number:

`src/DIALOG.C:18-22`
```c
static const Item m_file[] = {
    { "~N~ew", "Ctrl-N", C_NEW }, { "~O~pen...", "Ctrl-O", C_OPEN }, { "~S~ave", "F2", C_SAVE },
    { "Save ~a~s...", "", C_SAVEAS }, { "Save a~l~l", "", C_SAVEALL }, SEP,
    { "~C~lose", "Ctrl-W", C_CLOSE }, SEP, { "", "Alt-X", C_EXIT }, { "Exit to ~D~OS", "", C_EXITDOS }, END
};
```

`SEP` is a separator line and `END` ends the table. The letter between
tildes is the hot key. `build` (`DIALOG.C:75`) copies a menu's items and
fills in the ones that change: Options items whose labels are empty get a
label that shows the setting, such as `[x] Line numbers`, and the Window
menu gets one item per open file. Exit's label is filled in too: "Exit to
DOSDev" when DOSDev started DE (`DOSDEV_BACK`, `ed_from_dosdev`), when
Exit to DOS is in the menu as well; otherwise plain "Exit", and Exit to
DOS is left out. `menu_run` (`DIALOG.C:179`) returns the
command number chosen, or `C_NONE`.

**Commands.** Every action has a number in the `C_` list (`DE.H:443-457`).
`ed_command` (`EDITOR.C:1728`) is one `switch` that carries them out. There
are three ways to reach a command: a shortcut key (the table `shortcuts[]`,
`EDITOR.C:1908`), a menu item, or a click on the status line. All three end
in `ed_command`, so a command behaves the same however it was chosen.
`C_FILE1` must stay last in the list: `C_FILE1 + i` means "go to file i".

**The dialogs.**

- `input_box` (`DIALOG.C:302`): one line of text. The text given is
  selected at first ("fresh"), so typing replaces it.
- `msg_box` (`DIALOG.C:419`): a message, wrapped by `wrap`, and buttons.
  Returns the button number, or -1 for Esc.
- `open_box` (`DIALOG.C:543`): a name field and a folder list, with Tab
  between them.
- `pick_run` (`DIALOG.C:710`): a list to pick from, used for the Messages
  window, Go to symbol and Go to definition.
- `busy_box` (`DIALOG.C:919`): "this takes a while", shown and not waited
  on.

`pick_run` is general because its caller passes in functions:

`src/DE.H:474-482`
```c
typedef struct {
    const char *title, *keys;
    int (*count)(const char *filter);
    void (*item)(int i, char *tag, char *text, int size, int *tagrole);
    const char *(*info)(int i);        /* the status line for the line picked; may be NULL */
    int filter;                        /* does typing filter it? */
    int (*del)(int i);                 /* Del on line i: 1 if it went; NULL: Del does nothing */
} Pick;
```

`count`, `item` and `info` are *function pointers*: variables that hold a
function. `pick_run` calls `p->count(filter)` to know how many lines there
are and `p->item(i, ...)` to get line `i`, without knowing whether they are
messages or symbols. `msgs_list` (`PROJECT.C:1325`) and `sym_list`
(`SYMBOLS.C:806`) each fill in a `Pick` with their own functions.

### 8.3 Suggestions and the built-in reference

**The problem.** While you type a word, DE should offer the likeliest
ending, quickly, without reading every open file on every key.

**The word index.** Each buffer has a `Words` index (`SUGGEST.C:82-89`):
every word in the file that starts with a letter or `_` and is at least two
characters long, and how many times it appears. It is a hash table (FNV-1a
again, with linear probing; it doubles when half full, `SUGGEST.C:163-170`)
plus 27 linked lists, one for each first letter `a` to `z` and one for the
rest, so "all words starting with `c`" is a walk down one list.

The index is kept up to date a line at a time. `BUFFER.C` calls
`words_line(b, l, -1)` before it changes line `l` and `words_line(b, l, +1)`
after. Subtracting the old line's words and adding the new line's words
keeps every count exact, whatever the change. `words_check`
(`SUGGEST.C:216`) builds a fresh index and compares, for the tests.

**Candidates and scores.** `sug_collect` (`SUGGEST.C:352`) gathers every
word that starts like the one being typed (ignoring case) and gives it a
score:

```
 score(w) = 4 x (times w is in this file, not counting the word being typed)
          + 2 x (times w is in the other open files of the same language;
                 C and C++ count as one, lang_family)
          + 3 for each reference entry named w
          + 1 for each keyword list w is in
```

Sorting (`cand_cmp`, `SUGGEST.C:288`) adds 1000 to a word that starts with
exactly what was typed, case included, then orders by score (highest
first), then by length (shortest first), then alphabetically. For example,
typing `pri` in a C file with no `pri...` words of your own: the reference
has `printf` and `printw` (PDCurses), each scoring 3 + 1000. They tie, and
are the same length, so the alphabet decides: `printf`. The ghost shows
`ntf`. (In a C++ file the keyword list adds `private`, 1 + 1000, which
comes after them.)

**After `std::`.** In a C++ file, `after_std` (`SUGGEST.C:323`) looks back
from the word being typed for `std::`, or `std::chrono::` and the like. Then
`sug_collect` takes only the reference's C++ entries: no words from the
files, no keywords, no C entries. Ctrl+Space works there with nothing typed
yet, so `std::` and Ctrl+Space lists every std name. After `name.` or
`name->` nothing of the kind is tried: DE does not know `name`'s type.

In languages where case does not matter, typing in capitals gives capitals:
`WRITEL` suggests `WRITELN` (`SUGGEST.C:402-428`).

**When it is worked out.** Typing calls `sug_want`, which only notes the
buffer. The work happens in `sug_refresh` when the screen is next drawn
(`ed_paint` calls it first, `EDITOR.C:2429`). So keys typed faster than the
screen is drawn do not each look for a suggestion. If Tab arrives before the
screen was drawn, `sug_take` works it out on the spot (`SUGGEST.C:491-492`).
No suggestion is offered inside a comment or a string (`in_text`,
`SUGGEST.C:439`, which colours the cursor's line to find out).

**The call the cursor is in.** HINT.C finds it, and finds the signature
in your own files as well as the reference: section 8.10.

**The reference.** `REF.C` is one array, `refs[]`, of 492 entries:
233 for C (with 53 for SDL3 and 51 for PDCurses among them), 119 for C++,
77 for assembly, 39 for Pascal and 24 for BASIC. Each entry is a language, a
name, where it comes from, how it is written, and what it does (`Ref`,
`DE.H:214-220`). A C++ class member is named with its class,
`vector::push_back`; the `:` keeps it out of the suggestions (they offer
words), and Ctrl+F1 on `push_back`, finding no entry by that name, lists the
entries that contain it. `ref_find` (`REF.C:611`) looks a name up by reading
the array through; with a few hundred entries that is quick enough, and it
keeps `REF.C` pure data. A C++ file uses C's entries too (`ref_in`,
`REF.C:603`): `ref_find` looks at C++'s first, then C's, so `sqrt` in a C++
file is `<cmath>`'s, with its float and long double forms. `help_lookup` (Ctrl+F1, `HELP.C:268`) shows the entry for
the word at the cursor, or the list searched for that word.

### 8.4 Symbols and Go to definition

**The problem.** Jump to a function or label by name, without a compiler.

**How.** `sym_scan` (`SYMBOLS.C:674`) reads a file line by line. It colours
each line first (`syn_line`, with the state carried along as in chapter 6),
so it can skip comments and strings. Then it applies the shape rules of the
language, which the comment at the top of `SYMBOLS.C` lists. For C,
`c_line` (`SYMBOLS.C:72`) takes:

- `#define NAME`;
- `struct`, `union` or `enum NAME` that is not a declaration ending in `;`;
- the name in `typedef ... NAME;`, or the `} NAME;` that closes a typedef;
- a name followed by `(` at the start of a line that does not end in `;`
  or `,`, and is not `if`, `while`, `for`, `switch`, `return` or `sizeof`.

C++ needs more, because its definitions are indented inside namespaces and
class bodies, and a method's name depends on the class it is in. For C++,
`sym_scan` keeps a `CppScope` (`SYMBOLS.C:169`) from line to line: how many
braces are open, and which of them opened a namespace, a class or an
`extern "C"` block. `cpp_braces` (`SYMBOLS.C:515`) counts the braces of
each line (only those coloured `A_SYMBOL`, so not in comments or strings,
and not on `#` lines). A line is looked at only where a declaration can be:
when the braces open are exactly those of the scopes, so never inside a
function body. There `cpp_decl` (`SYMBOLS.C:388`) takes classes, structs,
unions, enums, namespaces and `using NAME =`, and hands the rest to
`cpp_function` (`SYMBOLS.C:299`). That finds the name before the `(` (or an
`operator...`), walks back over `Foo<T>::` and `~`, and asks `has_body`
(`SYMBOLS.C:228`) whether the `)` is followed by `{` before any `;` or `=`,
looking up to eight lines on, so a parameter list may be split. The name
gets the class it is in in front (`add_scoped`, `SYMBOLS.C:203`): `bar`
in the body of `Foo` and `ns::Foo::bar` outside it are both `Foo::bar`.
Only the innermost class is written, and no namespace, in one bounded
`snprintf` into a buffer the size of `Sym`'s name. (The first 0.7 build
wrote every enclosing class, adding up `snprintf`'s results; long class
names inside each other then ran past the end of its buffer.)

Two things would otherwise give false symbols. A constructor's member
initialisers, `: x_(x), y_(2)`, look like calls on lines of their own, so
`after_params` (`SYMBOLS.C:268`) follows a definition's parameters to their
`)`, and from a `:` after it the scanner skips lines (`CppScope.init`)
until the body's `{` or a `;`; a declaration-level line that starts with
`:` or `,` does the same. In the list, a `{` right after a name or a `>`
is a member's own initialiser (`a_{1}`), not the body. And the
preprocessor: `#if`/`#else` branches that each open a brace would leave
one brace too many, so `cpp_braces` keeps the count and the scopes at each
`#if`, and starts each `#else` or `#elif` branch from them; what is
between `#if 0` and its `#endif` or `#else` is passed over whole
(`cpp_if0`, `SYMBOLS.C:484`), as it may be half a function. A `#` counts
as a directive only when it is coloured as one, so a `#ifdef` inside a
block comment is not.

Each symbol gets a kind letter: `f` function, `d` define, `t` type, `l`
label, `v` data, `s` section, `n` namespace.

**Ctrl+L** (`sym_list`, `SYMBOLS.C:806`) shows the symbols in a `Pick`
list. Typing filters it.

**F12** (`sym_definition`, `SYMBOLS.C:1113`):

1. On an `#include` line (or `%include`, or Pascal's `{$I ...}`), open that
   file. `find_include` (`SYMBOLS.C:1013`) looks in the file's folder, the
   project's folder, each `LIBS/NAME/INCLUDE`, the folders on `INCLUDE`,
   and `DJDIR/include`, in that order; for C++ also each folder in
   `DJDIR/include/cxx`, where DJGPP keeps `<vector>` and the rest.
2. Otherwise, look for definitions of the word at the cursor in this file,
   in the other open files of the same language (C and C++ count as one),
   then in the project's files on disk (`defs_walk`, `SYMBOLS.C:889`: up to
   3 folders deep, 1,000 files, files under 1 MB). A C++ name matches by
   its last part too (`last_part`, `SYMBOLS.C:790`): `bar` finds
   `Foo::bar`.
3. One found: go there. Several: a list. None: show the reference entry, if
   there is one.

Every jump first calls `ed_mark` (`EDITOR.C:274`), which keeps up to 32
places, so Alt+Left (`ed_back`) can come back.

### 8.5 Projects, building, running and compiler messages

**Finding the project.** `proj_find` (`PROJECT.C:161`) looks for
`project.ini` (DOSDev's project file) from the file's folder upwards. The
build command is chosen in this order:

1. a command set in Project > Commands, until DE ends (`over[]`);
2. `build =` from `project.ini`, if `build_on = dos`;
3. `BUILD.BAT` in the project's folder;
4. nothing: F9 then asks, offering a guess (`guess`, `PROJECT.C:202`), such
   as `gcc -Wall -g -o HELLO.EXE -x c HELLO.C`, or for C++
   `gpp -Wall -g -o HELLO.EXE -x c++ HELLO.CPP` (`gpp` is DJGPP's g++; GCC
   takes `.CC` and `.CXX` for C++ only in lower case, hence `-x c++`).

**Building.** `proj_build` (`PROJECT.C:581`, the work in `build_with`, `PROJECT.C:595`):

```
 save every changed file (ed_save_all)      -- stop if any can't be saved
 Ctrl+F9 and up to date?  -> just run       (up_to_date: output newer than every source)
 busy_box "Building"
 chdir to the project, run the build with its output into DEBUILD.TMP
 chdir back; ed_check_disk (the build may have rewritten an open file)
 msgs_set: read DEBUILD.TMP into the messages (and BUILD.LOG from Free Pascal)
 errors, or the output not made?  -> the Messages window
 otherwise "Built ...", then run or debug if asked
```

An incremental BUILD.BAT (DOSDev 0.21.2's, `REM dosdev-build: 2` in its
first 5 lines: `incremental`) is judged by its last line (`bb_said`):
`dosdev-build: ok, ` and what it did ("built MAIN.EXE, compiled 1 of 9
files", "MAIN.EXE is up to date, nothing to compile (9 files)") for the
status line, or `dosdev-build: failed`; make's `*** Error 1` line is then
made text (`msgs_make_lines`). Its exit code is not
trusted (COMMAND.COM gives 0 when make failed), nor the program's time
(nothing to do leaves it old). Rebuild all adds ` ALL` to the command.
The strings are the `BB_` macros, in one place.

`up_to_date` (`PROJECT.C:307`) compares the time of the program named by
`output =` with the newest source file (or `.BAT` or `.INI` file) in the
project (`newest`, up to 3 folders deep).

The build's output goes to a file: `plat_exec(cmd, log)`. In `DOS.C`,
with a log, `plat_exec` points the standard output and standard error (file
descriptors 1 and 2) at the log file with `dup2`, runs the command with
`system`, and points them back (`DOS.C:1043-1074`). The screen stays DE's, and
`busy_box` stays up.

**Reading compiler messages.** Every compiler says "error at line 12" in its
own way. `msg_parse` (`PROJECT.C:788`) knows three shapes:

`src/PROJECT.C:779-787`
```c
/* One line of a compiler's output: is it an error, a warning ..., and where?
 * Returns 1 with the file, line and column (0: none) when it says where.
 *   GCC, NASM:            MAIN.C:12:5: error: expected ';' before '}' token
 *   G++, on templates:    MAIN.CPP:7:24:   required from here       (a note)
 *   Open Watcom:          MAIN.C(12): Error! E1009: Expecting ';' but found '}'
 *   Free Pascal:          MAIN.PAS(12,5) Error: Identifier not found "X"
 *   Turbo Pascal:         MAIN.PAS(12): Error 3: Unknown identifier.
 *   JWasm, MASM:          MAIN.ASM(7) : Error A2008: syntax error
 *   Turbo C, Borland C++: Error MAIN.C 12: Undefined symbol 'x' in function main */
```

- the kind first (`Error FILE LINE:`), Turbo C's way;
- `FILE(LINE)` or `FILE(LINE,COL)`, then the kind;
- `FILE:LINE:` or `FILE:LINE:COL:`, then the kind and a colon; or, from
  g++ after an error in a template, `required from here` (or `required
  from ...`, `required by ...`), which is a note: the place where your code
  used the template.

Two more things come from GCC 9 and later. Under each message they show the
source line, as `   12 |     x = y;`, with a line of `^` under it. Those
lines are text, whatever they say: a C label `error:` in them would
otherwise count as an error (`PROJECT.C:798-805`). And g++ points into the
C++ library's headers, which have no extension (`.../cxx/9/vector`) or end
in `.tcc`.

The file must look like a source file (`is_source`, `PROJECT.C:92`), so that
a line such as `make: *** ...` is not taken for a place. A drive letter's
colon (`C:\`) is skipped first. A line that says where nothing is, but has
`error:` or `undefined reference` in it, still counts as an error. Every
message that says where is shown the same way, whichever compiler said it:
`FILE(LINE): text` (`PROJECT.C:1192`).

**The messages.** They are kept in a fixed array, `msgs[2000]`
(`PROJECT.C:913`). Each `Msg` (`DE.H:266-276`) points at the open buffer
it belongs to, if the file is open. The line number moves with the text:
when lines are inserted or deleted, `BUFFER.C` calls `msgs_inserted`
(`PROJECT.C:1055`) or `msgs_shift` (`PROJECT.C:1032`). A message whose line
is deleted waits on the line it joined, remembering how far below it was
(`gone`), so the undo that puts the line back puts the mark back too; on
an insert at column 0 a message goes where its line's text went. `msgs_marks` gives `ed_paint` the worst message on each
visible line, for the error and warning colours in the gutter.

F8 and Shift+F8 (`msgs_next`, `PROJECT.C:1271`) go round the messages that
say where, except notes about files outside the project
(`f8_stops_at`, `PROJECT.C:1266`): g++'s "candidate" notes in a library
header would open that header for editing. They stay in the F7 list. The
project is the folder with `project.ini` and the folders in it; with no
`project.ini`, the build ran in the file's own folder, which may be a
drive's root, so only the files directly in it count. The round goes with
modular arithmetic:

```
 i = (start + dir * k + 2 * nmsgs) % nmsgs        k = 1, 2, ... nmsgs
```

Adding `2 * nmsgs` keeps the number positive before `%`, because in C the
remainder of a negative number is negative.

**Find in files** (`find_in_files`, `PROJECT.C:1480`) walks the project's
folders (4 deep, leaving `LIBS` out), reads each text file, and adds each
match as a message of kind `M_FOUND`. For a file that is open, it searches
the buffer instead, so unsaved changes are found too. Lower case finds any
case; a capital makes case count.

### 8.6 Running other programs and coming back

**The problem.** A program you run needs the screen as DOS left it, in DOS's
colours. When it ends, DE must take the screen back, perhaps in another
size, and notice any files the program changed.

**How.** `plat_exec` without a log file gives the program the screen:

`src/DOS.C:1075-1100`
```c
    /* the program gets the screen, as DOS had it, cleared: one run's
     * output is not read as the last one's */
    tick_row = -1;
    leave_screen();
    ScreenClear();
    ScreenSetCursor(0, 0);
    if (say_next[0]) {
        printf("%s\n", say_next);
        fflush(stdout);
        say_next[0] = 0;
    }
    st = system(cmd);
    keep_user_screen();                /* for Alt+F5 */
    if (_farpeekb(_dos_ds, BIOS_MODE) != mode) {
        __dpmi_regs r;                 /* it changed the video mode: DOS's again, for the message */
        memset(&r, 0, sizeof r);
        r.h.al = (unsigned char)mode;
        bios(0x10, &r);
    }
    fputs("\r\nPress a key to go back to DE.", stdout);
    fflush(stdout);
    wait_key();
    come_back();
    if (fast)
        plat_repeat(1);                /* the program may have changed it */
    return st;
```

- `leave_screen` puts DOS's own critical-error handler back (`crit_remove`:
  see below), then `give_screen` (`DOS.C:630`) gives DOS back its own
  screen size and font if DE changed them (`size_back`), turns blinking
  back on, puts back the colours DE found, sets the normal cursor, and puts back the DOS
  screen: as DE found it at the start, or as the last program left it (both
  saved by `keep_user_screen`; one kept at another size is shown as far as
  it fits). The mouse driver's own pointer stays hidden, as its reset left
  it: hiding it again would make a program that shows it once see nothing.
- The DOS screen is cleared, so a run's output is never read as the last
  one's.
- `system` runs the command. DE stays in memory while it runs.
- `keep_user_screen` saves what the program left, so Alt+F5
  (`plat_user_screen`) can show it again later.
- If the program changed the video mode (a graphics program, for example),
  DE sets DOS's text mode back, so the message below can be read.
- "Press a key" waits, so you can read the program's output. `wait_key`
  first throws away keys you typed for the program.
- `come_back` sets DOS's mode and size again if the program left another
  (50 lines, say), then `take_screen` (`DOS.C:454`) takes the screen again,
  in DE's own size if one was chosen in Options (`size_own`). It fills
  `shown` with `0xFF`, which no real cell matches, so the next
  `plat_show` writes every row. Then DE's critical-error handler goes back
  in (`crit_install`).

**DOS's critical errors.** When a drive isn't ready (a floppy or CD drive
with nothing in it), DOS calls interrupt 24h, whose usual handler asks
"Abort, Retry, Fail?" over whatever is on the screen; Abort ends the
program there, without `plat_done`. While DE has the screen, INT 24h points
at sixteen bytes of real-mode code DE puts in DOS memory (`crit_code`):
it answers Fail (AL 3), or Ignore where DOS doesn't allow Fail, so the
`fopen` or `stat` that met the error just fails, and DE says it can't read
or save the file. `plat_init` puts it in, `plat_done` and a program run on
DOS's screen put DOS's own back. A build whose output goes to a log keeps
DE's: DE's screen stays, and nobody would see DOS's question.

**The way out.** `back_to_dos` puts back everything DE changed: the
handler, the screen (`give_screen`), DJGPP's Ctrl+C setting as DE found
it, and the BIOS's keyboard buffer and Ctrl+Break bit (`keys_clear`), so
DOS's prompt neither takes a key typed for DE nor says "^C" for a Copy.
`plat_done` calls it; so does `atexit`, for an `exit` from anywhere; and
so does `crashed`, the handler for SIGSEGV, SIGFPE, SIGILL and SIGABRT,
which sets the signal's default action first and then raises it again,
so DJGPP's own report comes out on DOS's screen, and a second crash
while putting the screen back ends DE instead of looping.

**A build's seconds.** A build runs into a log with DE's screen showing,
and DE waits in `system` until it ends. So `busy_seconds` (DIALOG.C)
draws "0 s" in the Building box and tells the platform where
(`plat_ticker`), and `plat_exec` puts a small real-mode handler on INT 1Ch
for the build (`tick_code`, from `src/TICKER.ASM`): the BIOS calls it 18.2
times a second, whatever program runs; every 18 calls it adds a second
and writes the digits straight into the text screen, then goes on to the
handler before it. It is taken out as soon as `system` returns.

**Recovery copies (RECOVER.C).** `ed_idle`, which `plat_key` calls while
it waits, writes each file with changes not saved to a copy beside it,
after 3 seconds without a key (`ed_awake`: any key, in a dialog too) and
at most every 30. A feature meant to save work must never lose any, so
the file keeps six rules, stated at its top and tested one by one:

- I1, one owner: a copy belongs to one file (its full path) or one
  nameless buffer of one run, named in its first line. DE writes or
  deletes a copy only when the buffer wrote or adopted it in this run
  (`rec_mine`) and the owner matches (`ours`). Names never clash:
  `choose_name` takes NAME.EX~, else NAME.E0~ to E9~, else, nameless,
  the first free UNTITLnn.~; a buffer keeps its name.
- I2, an unanswered copy is never touched: one found on disk is not
  `rec_mine`, so the buffer's own copy takes another name; only "Keep
  the file" deletes it.
- I3, an answer's buffer adopts the copy (`adopt`) until it is saved or
  its changes let go (`rec_saved`, `rec_closing`); with 16 files open,
  "Open it" says so and keeps the copy.
- I4, whole or not there: `write_copy` writes NAME.EX$ and renames it;
  its last line has the text's length and checksum, which `rec_check`
  checks before any offer. A damaged copy is said once and left. A
  kill between removing the old copy and the rename leaves the new one
  under the $ name, whole: `rescue` moves it to a free ~ name before
  the offers. `ours` reads only a copy's first line.
- I5, an emptied file is recovered empty; a text over 16 MB gets none.
- I6, undo deletes nothing; a copy older than its file is offered,
  saying so; `apply_text` changes only the lines that differ, so marks
  and the place asked for stay.

`rec_offer`, from `ed_open`, offers a file's copies; at DE's start, once
the session has opened its files and views (`recover_later`,
`ed_recover_start`). `test_recovery_fuzz` drives all of it at random:
edits, idle times, saves, closes, new files, offers answered each way,
and DE killed and started again, checking after every step that no file
of the user's holds text it was not saved with, and that every changed
buffer has a whole copy of its own.

In `PROJECT.C`, `run_cmd` (`PROJECT.C:452`) changes to the project's folder,
calls `plat_exec`, changes back, remakes the screen array if the size
changed (`scr_init`), says how the program ended, and calls `ed_check_disk`.

`ed_check_disk` (`EDITOR.C:736`) looks at every open file. A file with no
unsaved changes that changed on disk is simply read again. A file with
unsaved changes asks: Reload or Keep mine.

### 8.7 The help viewer, and how the manual gets inside

**The problem.** The manual (`DE.TXT`) must be readable inside DE, with no
extra file to install, and must never be a different version from the
program.

**How.** The `Makefile` turns `DE.TXT` into C source with `awk`:

`Makefile:42-44`
```make
$(OUT)/MANUAL.H: DE.TXT
> mkdir -p $(OUT)
> awk 'BEGIN { print "/* Made from DE.TXT by make: change DE.TXT, not this. */"; print "static const char *const MANUAL[] = {" } { gsub(/\r/, ""); gsub(/\\/, "\\\\"); gsub(/"/, "\\\""); print "    \"" $$0 "\"," } END { print "    0"; print "};" }' DE.TXT > $@
```

Each line of the manual becomes one C string, with carriage returns removed
and every `\` and `"` escaped. The array ends with `0`, a null pointer, so
code can find its end. (`.RECIPEPREFIX = >` at `Makefile:10` lets recipe
lines start with `>` instead of a tab.) The file is made in the output
folder and copied over `src/MANUAL.H` only if the content differs
(`Makefile:21`). `src/MANUAL.H` stays in the repository because `BUILD.BAT`,
the build in DOS, does not make it: it only compiles `src\*.C`.

`HELP.C` includes it (`HELP.C:8`). `index_manual` finds the topics: a topic
is a line followed by a line of three or more dashes.

`src/HELP.C:23-32`
```c
static void index_manual(void)
{
    int i;
    if (nlines)
        return;
    for (i = 0; MANUAL[i]; i++)
        if (MANUAL[i + 1] && is_rule(MANUAL[i + 1], '-') && ntopics < MAXTOPICS)
            topics[ntopics++] = i;
    nlines = i;
}
```

`DE.TXT` has 17 topics. `help_manual` (`HELP.C:59`) shows the contents (the
introduction's first paragraph, then the topics), then one topic at a time,
with Left and Right for the topic before and after.

**Why.** The manual is compiled into the program, so `DE.EXE` alone is
complete. Writing the manual as plain text with underlined headings keeps it
readable as a file too, and the same convention lets Ctrl+L list a text
file's headings (`sym_scan`, `SYMBOLS.C:729-731`).

### 8.8 When memory runs out

**The problem.** If memory runs out in the middle of an edit, the program
cannot go on safely, but your unsaved work must not be lost.

**How.** Almost every allocation goes through one function:

`src/BUFFER.C:31-41`
```c
void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
#ifdef DE_TEST
    if (de_fail_alloc && --de_fail_alloc == 0)
        q = NULL;
#endif
    if (!q)
        out_of_memory();
    return q;
}
```

Because `xrealloc` never returns `NULL`, the rest of DE does not check every
allocation. When `realloc` fails, `out_of_memory` (`BUFFER.C:13`) runs:

1. It frees `spare`, 32 KB kept back for this moment (allocated in
   `buf_new`), so that opening and writing files has memory to work with.
2. `plat_done` gives the screen back to DOS, so the messages can be read.
3. `ed_emergency_save` (`EDITOR.C:372`) writes each file with unsaved
   changes with `buf_emergency` (`BUFFER.C:752`): as `NAME.SAV` next to the
   original, or `UNTITLnn.SAV` for a file with no name. A name already there
   is never written over: `.SA0` to `.SA9` are tried next.
4. It prints where each file went, then `DE: out of memory`, and ends with
   exit code 3.

A `static int busy` flag makes sure the emergency save runs only once, even
if something inside it ran out of memory too.

Two allocations use plain `malloc`, and cope with failure themselves: `spare`
itself, and the `shown` copy of the screen in `take_screen`, without which
`plat_show` simply writes every row.

**Prevention.** `buf_load` refuses a file over 16 MB (`DE_MAX_FILE`) before
reading it, and leaves everything as it was.

**The test.** `test_big_and_memory` (`DETEST.C:2186`) runs the editor in a
child process (`fork`), sets `de_fail_alloc = 1` so the next `xrealloc`
fails, and then checks the exit code and every `.SAV` file.

### 8.9 Two views: a view is not a buffer

**The problem.** To read a header while writing the code that uses it, or
two places in one long file, you want two windows on the screen at once.
Until 0.8, "the file" and "the window onto it" were one thing: the cursor,
the scroll position and the selection were fields of `Buffer`. Two windows
onto one file need two cursors, but only one copy of the text: typing in
one window must show in the other.

**The idea: two structs, one pointing at the other.** A *buffer* is a
file in memory: its lines, its undo history, its syntax states. A *view*
is a window onto a buffer: *which* buffer, and *where* in it. In C that is
a pointer and a small struct of positions (`DE.H:329`):

```c
typedef struct { int cy, cx, want, top, left, sel, sy, sx; } Place;
```

The view that keys go to, the *active* view, needs no new code at all.
It always shows `files[cur]`, and its place is the one already in that
`Buffer`, so `ed_key`, `follow`, undo, Find, F12 and everything else work
on it exactly as they did. Only the *other* view is new: `VIEW.C` keeps a
`Buffer *other_b` and a `Place other`. Alt-F6 (`view_other`) swaps them:
the active view's place goes into `other`, and `other`'s into its buffer.

Drawing the other view borrows the same trick, for a moment:

`src/VIEW.C:196-214`
```c
void view_paint(void)
{
    Place keep;
    if (split && !fits()) {
        view_split();
        ed_message(1, "The screen is too narrow for two views now: one view.");
    }
    if (split && other_b) {
        get_place(other_b, &keep);         /* (the active view's, if it is the same file) */
        set_place(other_b, &other);
        drawing = !active;
        clamp_place(other_b);              /* the file may have changed under it */
        ed_paint_view(other_b, 0);
        get_place(other_b, &other);
        drawing = -1;
        set_place(other_b, &keep);
    }
    ed_paint_view(files[cur], 1);
}
```

`get_place` and `set_place` copy the eight fields out of a `Buffer` and
back. While `drawing` says which view is being drawn, `view_x()` and
`view_w()` give that view's columns, and `ed_paint_view` draws the frame,
gutter, lines and scroll bar there, as it draws the active one. The row
cache needs one change: a line's slot is chosen by its stamp *plus its
column*, so a line shown in both views keeps two slots instead of pushing
itself out of one (`cached_line`).

**One file in two views.** An edit in the active view moves the text under
the other view's cursor. `raw_insert` and `raw_delete` in BUFFER.C already
tell the word index and the messages about every change; they now tell
`view_moved` too, which moves the other view's cursor, selection anchor
and top line as the text moved:

`src/VIEW.C:137-157`
```c
static void shift(int ins, int l1, int c1, int l2, int c2, int *l, int *c)
{
    if (ins) {
        if (*l == l1 && *c >= c1) {
            *c = c2 + *c - c1;
            *l = l2;
        } else if (*l > l1)
            *l += l2 - l1;
        return;
    }
    if (*l < l1 || (*l == l1 && *c <= c1))
        return;                            /* before what went */
    if (*l < l2 || (*l == l2 && *c < c2)) {
        *l = l1;                           /* inside it */
        *c = c1;
    } else if (*l == l2) {
        *c = c1 + *c - c2;
        *l = l1;
    } else
        *l -= l2 - l1;
}
```

For an insert from (l1, c1) to (l2, c2): a position after the insert point
on the same line moves to the end of the inserted text, and a later line
moves down by the lines inserted. For a delete, a position inside what
went goes to where it started. Undo and redo are made of the same two
changes, so they need nothing more.

**The rules around it.** Each view needs 38 columns for its numbers and
text (`MIN_VIEW`), so a screen of 80 columns splits into two of 40, frames
included; `view_paint` ends the split if the screen is made narrower.
Closing the buffer the other view shows makes `view_forget` give it another
(it is called from `ed_forget`, which `buf_free` calls). The split is not
saved in `DE.CFG`.

**How the files divide now.** EDITOR.C still does everything to the active
view, and draws one view at a time (`ed_paint_view`); VIEW.C, 214 lines,
knows there may be two: where each is, which is active, and the other
one's place. BUFFER.C knows nothing of views except that it calls
`view_moved`.

### 8.10 Function hints: counting arguments

**The problem.** In `spawn(3, |` the status line should say `int
spawn(int kind, int lane)` and mark `int lane`. Two questions: which call
is the cursor in, and which argument; then, how is the function written.

**Which call, which argument.** Walk *back* from the cursor, one character
at a time, keeping a depth: a `)`, `]` or `}` going back opens a level, a
`(` closes one. The first `(` met at depth 0 is the call's; every `,` met
at depth 0 on the way is one argument further along. What is inside a
string, a character or a comment is skipped, and the syntax colours
already say which characters those are, so HINT.C colours each line it
looks at (`syn_line`) and skips by role rather than by parsing quotes
again:

`src/HINT.C:46-79`
```c
static int open_paren(Buffer *b, int *pl, int *pc, int *arg)
{
    int l, i, depth = 0;
    *arg = 0;
    buf_state(b, b->cy);                   /* each line's state, to colour it */
    for (l = b->cy; l >= 0 && l > b->cy - BACK; l--) {
        const char *s = b->ln[l].s;
        colour(b, l);
        if (b->ln[l].len > LONGEST)
            return 0;                      /* a line this long: no hint, no work */
        i = l == b->cy && b->cx < b->ln[l].len ? b->cx : b->ln[l].len;
        for (i--; i >= 0; i--) {
            int c = (unsigned char)s[i], r = role[i];
            if (r == A_COMMENT || r == A_STRING || r == A_ESCAPE)
                continue;
            if (c == ')' || c == ']' || c == '}')
                depth++;
            else if (c == '(' || c == '[' || c == '{') {
                if (depth == 0) {
                    if (c != '(')
                        return 0;      /* inside [ ] or a block, not a call */
                    *pl = l;
                    *pc = i;
                    return 1;
                }
                depth--;
            } else if (depth == 0 && c == ';')
                return 0;
            else if (depth == 0 && c == ',')
                (*arg)++;
        }
    }
    return 0;
}
```

Walked over `memcpy(d, f(a, b), |`: `,` (depth 0: argument 1), `)` (depth
1), `b`, `,` (depth 1: an inner call's, not counted), `a`, `(` (back to 0),
`f`, `,` (argument 2), `d`, `(` at depth 0: the call, cursor in argument
2. A `;`, `{` or `[` at depth 0 means the cursor is in no call. This is a
tiny *parser* that reads backwards: it needs no grammar, because brackets
nest the same way in both directions.

The word before that `(` is the function, unless its colour says keyword
or type: `if (`, `while (`, `sizeof(` and casts get no hint.

**How it is written.** `lookup` looks for a line where the name is
followed by `(` and what comes before it on the line could be a
declaration: words, `*`, `&`, `::`, but not `=`, `(`, or `return`. So
`static int total(int a, int b)` and `int spawn(int kind, int lane);`
match, and `x = total(1, 2);` and `total(1, 2);` do not. The signature
runs to the matching `)`, over up to 8 lines, spaces run together. The
search goes: the file, the other open files, the headers it includes with
quotes (read from disk), then `ref_find`.

**What it costs.** Reading files on every key would be slow on a 486. So
a name is looked up once and kept (`known[]`), per file it was looked
for from: a `static` function of one name in two files is each file's
own. A save forgets only what came from the saved file, was looked for
from it, or was not found (`hint_saved`); a build forgets everything
(`hint_reset`). A header read from disk is kept too (8 headers, 64 KB in
all), so a second name from it costs no reading. And `hint_now` remembers
the last answer with what it depended on: the buffer, the cursor, and the
stamps of the 20 lines it looks at (the cursor's and 19 above). A key
that changes none of those costs 20 additions; a line over 2,000
characters gets no hint at all. Measured on Linux, with a 3,000-line
file: the first lookup of a name 0.4 ms, a cursor move inside a call 0.5
microseconds, nothing moved 0.01 microseconds; a 486 is very roughly a
hundred times slower.

The status line shows the signature with the argument in `A_STATUSKEY`.
A signature wider than the screen is cut by `hint_fit`, which keeps the
marked argument in sight and puts `...` where it cut.

### 8.11 Sessions: a small text format, read with care

**The problem.** DE should open the files you had last time. Something
must be written when DE ends and read when it starts, and a file written
by one version and read by another, or edited by hand, or cut short by a
crash, must never make DE fail.

**The format.** `DE.SES`, in the project's folder, is lines of
`key = value`, like `DE.CFG`, so you can read it: a `file =` line starts a
file, and the `line`, `column` and `top` lines after it belong to that
file; then `current`, `split`, `active`, `other` and `other_line`. Numbers
are 1-based, as the status line shows them. Paths are from the project's
folder when the file is in it, so the project can move.

**Reading defensively.** `session_load` (SESSION.C) follows a few rules,
each a line or two:

- The first line must be `# DE session`; if not, the file is not one, and
  is left alone.
- A line is split at its `=`, and the spaces around the key and the value
  are cut off:

`src/SESSION.C:188-201`
```c
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='), *key = line, *val, *e;
        long v;
        if (!eq || line[0] == '#')
            continue;
        *eq = 0;
        val = eq + 1;
        while (*val == ' ' || *val == '\t')
            val++;
        val[strcspn(val, "\r\n")] = 0;
        for (e = eq; e > key && (e[-1] == ' ' || e[-1] == '\t'); e--)
            ;
        *e = 0;
        v = strtol(val, NULL, 10);
```

- A key DE doesn't know is skipped, so a newer DE can add keys.
- `strtol` gives 0 for "banana"; every number then goes through `clamp`,
  so a line past the end of the file becomes its last line.
- A file that is not there any more is left out, and the session's
  numbers for the others still point at the right ones, because each
  `file =` line keeps its place in `opened[]` even when it fails.
- Writing is the same in reverse, and quiet: a folder that can't be
  written means no session, not an error.

### 8.12 Breakpoints and bookmarks: marks that follow their lines

**The problem.** A breakpoint on line 40 must still be on the same
statement after you type three lines above it, after you close the file,
and tomorrow. And GDB, which DE cannot drive (DOS runs one program at a
time), must get them.

**How.** MARKS.C keeps one array of marks: a file (its absolute path), a
line, a kind, and the open buffer if there is one. The buffer pointer is
set when the file opens (`marks_attach`) and cleared when it closes
(`marks_detach`); the path is what lasts. BUFFER.C already tells three
listeners of every insert and delete (the word index, the messages, the
other view); `marks_moved` is a fourth:

`src/MARKS.C:130-162`
```c
void marks_moved(Buffer *b, int ins, int l1, int c1, int l2, int c2)
{
    int i, up, low;
    if (!ins)
        ndropped = 0;
    if (l1 == l2)
        return;                            /* within a line: no line moves */
    if (ins) {
        int moves = blank(b->ln[l1].s, 0, c1);
        for (i = 0; i < nmarks; i++)
            if (marks[i].b == b && (marks[i].line > l1 || (marks[i].line == l1 && moves)))
                marks[i].line += l2 - l1;
        return;
    }
    up = !blank(b->ln[l1].s, 0, c1);
    low = !blank(b->ln[l2].s, c2, b->ln[l2].len);
    for (i = nmarks - 1; i >= 0; i--) {
        Mark *m = &marks[i];
        if (m->b != b || m->line < l1)
            continue;
        if (m->line > l2)
            m->line -= l2 - l1;
        else if (m->line == l1 && up)
            ;                              /* its text is still there */
        else if (m->line == l2 && !up && low)
            m->line = l1;                  /* its text is line l1 now */
        else {
            if (ndropped < MAXMARKS)
                dropped[ndropped++] = (m->line - l1) * 4 + m->kind;
            drop(i);
        }
    }
}
```

The rule: a mark belongs to the text of its line. Text put in before a
line's statement (only spaces before the point) moves the mark down with
it. A deletion keeps the first line's marks if text is left before the
cut; if not, and the last line keeps text after the cut, that text is
now the first line, and its marks go there. Every other mark on the
lines taken out goes with them: into `dropped[]`, which `buf_delete`
copies into the change's undo record (`Change.mk`, `keep_marks`). When
undo or redo puts the text back, `give_marks` calls `marks_put_back`,
and the marks are on their lines again. So a breakpoint never jumps onto
the next statement, and Ctrl-Z brings back exactly what was there. Two
marks never meet on one line by this rule, so none is ever merged away.
Alt-Up and Alt-Down are a deletion and an insertion: `move_lines` takes
the marks the deletion kept and puts them on the lines' new places.

The gutter's last column, the space after the number, shows them: a red
square for a breakpoint, a yellow arrow for a bookmark, a red arrow for
both. Error marks colour the number, so the three can be seen together.

**GDB.** Project > Debug runs the `debug =` command of project.ini.
`marks_debug` looks at its first word: when it is GDB and there are
breakpoints in the project's files, it writes `DE.GDB` in the project's
folder:

```
# Written by DE for Project > Debug: its breakpoints. DE writes it again each time.
break MAIN.C:12
break SRC/UTIL.C:30
run
```

and the command becomes `GDB -x DE.GDB MAIN.EXE`: GDB reads the file as
if you had typed it, sets each breakpoint, and runs the program to the
first. A file is named by its path from the project's folder, with `/`:
GDB matches it against the end of the source paths it knows, in any case
on DOS, so `A/TWICE.C` and `B/TWICE.C` are two files. Checked with
DJGPP's GDB 8.0.1 in DOSBox-X: it stops at each. A `DE.GDB` that does not
start with DE's first line is the user's own: DE writes `DE-BP.GDB`
then. `x_place` finds where `-x` goes: after GDB's own options and the
files and commands they name, before `--args` or the program, because GDB
runs its command files in the order given and DE's `run` must come
last.

**DE.SES.** The marks are written as `breakpoint = MAIN.C:12` and
`bookmark = GAME.C:40`, and read back with `mark_add`, which attaches each
to its buffer when the file is open, or when it opens later.

### 8.13 The debugger: running someone else's program a line at a time

*New in DE 0.12. Files: `src/DEBUG.C`, `src/DWARF.C`, `src/DBGDOS.C`.*

**The problem.** 8.12 says DE cannot drive GDB, because DOS runs one
program at a time. That is true of GDB, a separate program. It is not
true of a program DE loads *itself*: a DPMI program (which DE is) can
load a second program into its own memory, give it its own registers and
stack, and switch to it and back. DJGPP ships a small library that does
exactly this, `libdbg`, the one its own debuggers are built on. So DE
0.12 is a debugger: the program being debugged (the *child*) lives
inside DE's own process.

Three questions have to be answered, and each has a file.

**1. How do you run it and get it back? (`DBGDOS.C`)** `libdbg` gives
five things: `v2loadimage` loads the EXE, `edi_init` sets its registers
up to start, `run_child` switches to it until something *stops* it,
`read_child`/`write_child` copy its memory, and `a_tss` is a struct
holding all its registers while it is stopped. `run_child` returns for
an *exception*: the CPU's word for "this instruction needs attention".
`a_tss.tss_irqn` says which: 3 is the breakpoint instruction, 0x21 is
the program asking DOS to end it (AL is its exit code), and anything
else is a crash (13 and 14: memory it may not touch). `DBGDOS.C` is the only
file that includes `libdbg`'s header; the rest of DE sees ten small
functions named `plat_dbg_...` (in `DE.H`), which is why the host tests
can still build the editor on Linux with a stub.

**2. How do you stop it where you want? (`DEBUG.C`)** With a
*breakpoint*: one byte, CCh, written over the first byte of the
instruction where the stop should be. CCh is `INT 3`, an instruction the
386 has for exactly this. When the child runs into it, `run_child`
comes back with exception 3. The byte that was there is kept in `bps[]`
(rule D1 at the top of the file), so the real instruction can be put
back and run (`run`, rule D2: the breakpoint under the place the program
stands is lifted for the next run, or it would stop on the spot for
ever).

Stepping is built from the same thing, and this is the part worth
reading: **`step`** and **`stops_on_lines`**. To run "one line", DE
asks DWARF.C for the start address of every *other* line in the current
function, puts a temporary breakpoint (a *stop*) on each, adds one where
the function will return to, and lets the program run. Wherever it goes
next (the next line, the top of a loop, out of the function) it hits
one. Then every stop is taken away again (rule D5) and the screen is
drawn. *Into* (F7) adds a stop at the entry of every function of yours
(`stops_on_entries`). *Out* (Shift-F8) is one stop at the return
address, which the 386 keeps at `[EBP+4]`.

Why not the simple way? The 386 has a *trap flag*: set it, and the CPU
stops after every single instruction. That is how debuggers classically
step, and the first version of `step` did. In DOSBox-X, stepping that
way onto an instruction that crashes kills the debugger too: the trap
fires inside the DPMI server, where `libdbg` cannot catch it. Stops on
lines have no such hole, and they are faster as well: a line that calls
`printf` runs at full speed instead of one instruction at a time.

A function that calls itself needs one more thought: a stop on "line
19" is hit by the *inner* call too. `step` compares the frame pointer
(EBP) with the one it started from, and when the program stopped in a
deeper call it just runs on.

Two more findings from real DOS that the code carries comments for:
after a stop the child's *interrupt flag* is off, so `DBGDOS.C` turns it
on before every run, or the child would run with no clock and no
keyboard; and Ctrl+C cannot interrupt a DJGPP program in a tight loop
under DOSBox-X at all, so DE hooks the BIOS's Ctrl+Break interrupt
(1Bh) and, from there, puts a stop on *every* line: the program arrives
at one within a line (`on_break`).

**3. What do the bytes mean? (`DWARF.C`)** The child is machine code:
addresses and bytes. That address 0x1D4A is "MAIN.C line 15", and that
the four bytes at EBP-12 are "an int called total", is written in the
EXE by GCC when you build with `-g`, in a format called DWARF. DE
reads three of its sections: `.debug_line` (a small bytecode program
that, run, prints a table of address/file/line rows: `read_lines`),
`.debug_info` (a tree of *DIEs*, "debugging information entries": a
compile unit holds functions, a function holds parameters and
variables, each points at its type) and `.debug_abbrev` (the shapes of
those entries, so the tree is compact). `die_read` reads one entry;
`value` walks a type (base type, pointer, array, struct, typedef) and
prints the bytes at an address as that type, which is how the panel can
show `{x = 3, y = 4}`.

Where a variable lives is itself a tiny program in DWARF, a *location
expression*: `fbreg -12` means "the frame base minus 12". `eval` runs
the few operations GCC uses at `-O0`. This is also why "built for
debugging" matters: with the optimiser on, a variable may live in a
register for six instructions and nowhere afterwards, and the line
table jumps about. `dw_optimised` reads the compiler's own record of
its flags (`DW_AT_producer`) so `dbg_start` can offer to rebuild.

**The panel and the keys.** `collect` builds the list shown (watches,
then the function's variables, then globals), keeping the last values
to colour what changed. `locate_expr` reads a watch such as
`pts[i].y`: a name, then any number of `.field`, `->field` and
`[index]` steps, each moving an address and a type along. `change_value`
uses the same walk and then writes bytes with `write_child`.
`dbg_refuses` is the list of editor commands that are refused while a
program is stopped: everything that changes text.

**What it doesn't do**, and why: no data breakpoints (the 386 has four
debug registers for them; `libdbg` can set them, DE doesn't yet), no
stepping by instruction, no call-stack list, and only DJGPP programs
(Watcom and Free Pascal write other formats).

**Try it.** In `stops_on_lines`, leave out the stop at the return
address, build DE, and step (F8) off the last line of a function. What
happens, and why does the program run to its end? Then look at how
`step_out` finds that address.

---

## 9. How the tests work, and how to add one

### What `make test` does

`test/run.sh` does four things:

1. It type-checks `DOS.C` with `-fsyntax-only` against the stand-in headers
   in `test/stubs/`. This proves `DOS.C` still matches `DE.H`.
2. It runs `DOS.C` against a pretend DOS, `test/DOSMOCK.C`: the BIOS calls,
   DOS memory, the interrupt vectors and DJGPP's Ctrl+C setting are
   answered there, and each change is written in a log. The tests check
   the order: DOS's critical-error handler back before a program runs and
   DE's after; everything put back at the end and on a crash; DOS's size
   and colours after a size change. It cannot tell whether a real BIOS
   does what DOS.C expects: only DOS can.
3. It compiles every other source file, plus `test/HOSTPLAT.C` and
   `test/DETEST.C`, with `-DDE_NO_MAIN -DDE_TEST`, and with the address and
   undefined-behaviour *sanitizers* (`-fsanitize=address,undefined`). These
   make the program stop with a report at the first out-of-bounds access,
   use of freed memory, or undefined arithmetic.
4. It runs the result in a temporary folder, and removes the folder. It
   gives the program the `test` folder too, for the files the tests read
   (`gpp93-real.txt`).

The program prints each group's name, any failures, and a count at the end
(841 checks in DE 0.10.3, all passing, and 40 in `DOSMOCK.C`; DE 0.9.1 had
563, DE 0.7 357, DE 0.6 253).

### How a test drives the editor

`HOSTPLAT.C` replaces the platform. Its `plat_key` reads from an array of
keys, `t_keys`, that the test fills; a mouse event is `DK_MOUSE` followed by
its event, row and column. Its `plat_show` copies the screen into
`t_screen`.

`test/HOSTPLAT.C:219-247`
```c
int plat_key(void)
{
    while (t_kpos < t_nkeys && t_keys[t_kpos] == T_MOVE) {
        scr_pointer(t_keys[t_kpos + 1], t_keys[t_kpos + 2]);
        t_kpos += 3;
    }
    if (t_kpos < t_nkeys) {
        int k = t_keys[t_kpos++];
        ed_awake();                    /* (a key, in a dialog too: no copy is written just after it) */
        if (k == DK_MOUSE) {
            mouse.event = t_keys[t_kpos++];
            mouse.wheel = mouse.event == M_WHEEL ? t_wheel : 0;
            mouse.row = t_keys[t_kpos++];
            mouse.col = t_keys[t_kpos++];
        }
        return k;
    }
    if (!t_extra) {
        /* What was on the screen when the script ran out (a menu or dialog
         * still open), for the tests to look at. */
        memcpy(t_snap, t_screen, sizeof t_snap);
        t_snapped = 1;
    }
    if (++t_extra > 2000) {
        fprintf(stderr, "test: a dialog kept asking for keys after the script ended\n");
        abort();
    }
    return DK_ESC;
}
```

When the script runs out while a menu or dialog is still waiting, the screen
at that moment is saved in `t_snap` (so the test can look at the dialog),
and Esc is returned until every dialog has closed.

`DETEST.C` then plays the keys through the real main loop:

`test/DETEST.C:48-55`
```c
static void run(void)
{
    t_snapped = 0;
    while (t_kpos < t_nkeys && running)
        ed_step();
    ed_draw();
    t_nkeys = t_kpos = t_extra = 0;
}
```

Because the tests call `ed_step`, exactly what `main` calls, they test the
same code path a real key takes.

### The helpers

| Helper | What it does |
|--------|--------------|
| `fresh()` | Closes everything, sets the options to their defaults, opens one empty file. |
| `key(k)`, `keys(n, ...)` | Adds keys to the script. |
| `type("text\n")` | Adds a string as keys; `\n` becomes Enter. |
| `mouse_ev(ev, row, col)` | Adds a mouse event. |
| `run()` | Plays the script. |
| `text_is("...")` | Is the current file's text exactly this? (lines joined with `\n`) |
| `row_text(r)`, `attr_at(r, c)`, `col_of(r, s)` | The characters of screen row `r`; the attribute at a cell; where a string is on a row. |
| `snap_row(r)`, `snap_has(s)` | The same, on the screen a dialog left when the script ran out. |
| `path(name)`, `write_file`, `file_is` | Files in the test's working folder. |
| `CHECK(what, cond)` | Counts a pass, or prints `FAIL what (line N)`. |

On the 80 by 25 test screen, row 1 is the title, row 2 the first text
line, and row 24 the status line. With line numbers on and a short file,
the text starts at column 5.

### The invariant checks

Some functions exist only for the tests. Each checks something DE keeps
against the text itself, most by working it out again from scratch:

- `buf_check` (`BUFFER.C:485`): every line is sound, the cursor is inside
  the text.
- `words_check` (`SUGGEST.C:216`): the word index matches the text.
- `buf_state_check` (`BUFFER.C:549`): every kept syntax state is right.
- `ed_paint_check` (`EDITOR.C:2507`): the screen drawn with the row cache is
  the same as without it.

`test_random` (`DETEST.C:1874`) plays 40 rounds of 600 random keys from a
pool on a C file, then 20 rounds on a C++ file with raw strings and comments
over lines, and 20 on a Pascal file with both of its comments; the C++ and
Pascal rounds add keys of their own to the pool (`R`, `"`, `(` and `)`;
`{`, `}`, `(*` and `*)`). `random_rounds` (`DETEST.C:1794`) does the work.
After each key it runs `buf_check`, `words_check` and `buf_state_check`
(and `ed_paint_check` after every third key); at the end of a round it
undoes everything and redoes everything. A fixed seed (`srand(1234)`) makes
it repeatable, and the C rounds are the same keys as before 0.7.

### Adding a test

1. Write a function in `DETEST.C`:

   ```c
   static void test_my_feature(void)
   {
       puts("My feature");
       fresh();
       type("hello");
       keys(1, KM_CTRL | 'A');
       run();
       CHECK("Ctrl-A selects everything", files[cur]->sel && files[cur]->cx == 5);
   }
   ```

2. Call it from `main` (`DETEST.C:3824`), before `test_random()`.
3. Run `make test`. Write the check first and see it fail, then change the
   code and see it pass: then you know the test really tests the change.

For a feature that uses a file of a given language, give it the right
extension: `ed_open(path("X.PAS"), 0)` opens a new Pascal file, because the
language comes from the name.

---

## 10. How to change it: exercises

Each exercise names the function to change and the test to add. They go from
easy to harder. Run `make test` after each.

### Exercise 1: add an entry to the reference

`hypot(x, y)`, the length of the vector (x, y), is not in the C reference.
(The C++ reference has `std::hypot`, `REF.C:429`; a C file does not see it.)

- **Change:** `refs[]` in `REF.C`. Add a line after the `fmod` entry
  (`REF.C:107`), in the same form as the others:
  `{ L_C, "hypot", "<math.h>", "double hypot(double x, double y);", "..." },`
- **Test:** in `test_libraries`, add
  `CHECK("the reference has hypot", ref_find(L_C, "hypot", 5) != NULL);`
- **Notice:** nothing else changes. Suggestions, Ctrl+F1 and Shift+F1 find it,
  because they all read `refs[]`.

### Exercise 2: a new keyword for a language

C11's `_Noreturn` is not coloured as a keyword.

- **Change:** add ` _Noreturn` to the string `C_KEYWORDS` (`SYNTAX.C:550`).
  Keep a space on each side of every word in the string; `keys_add` splits
  on spaces.
- **Test:** in `test_brackets_and_colours`, write a file and check the
  colour, as the existing checks do:

  ```c
  write_file("KW.C", "_Noreturn void stop(void);\n", -1);
  ed_open(path("KW.C"), 0);
  run();
  CHECK("_Noreturn is a keyword", attr_at(2, col_of(2, "_Noreturn")) == attr[A_KEYWORD]);
  ```

- **Notice:** suggestions offer the new keyword too, because `lang_lists`
  (`SYNTAX.C:1137`) hands the same strings to `SUGGEST.C`.

### Exercise 3: a new colour role

Labels, in assembly and in C (`again:`, and the name after `goto`), are
coloured like directives (`A_PREPROC`). Give them their own role.

- **Change, in three places:**
  1. `DE.H:86-93`: add `A_LABEL` just before `A_COUNT`.
  2. `SCREEN.C:34-51`: add an attribute at the end of each of the three rows
     of `rows`, for example `0x12` (green on blue). Update the column
     comments above them.
  3. `syn_asm` (`SYNTAX.C:751`) and `c_name` (`SYNTAX.C:521`): give labels
     `A_LABEL`.
- **Test:** the existing checks "asm: a label" (`DETEST.C:398`) and "labels,
  and goto's" now fail, which is right: change them to `A_LABEL`. The
  contrast test then measures the new colour too, if you add `A_LABEL` to
  its list `code`.
- **Notice:** if you forget step 2, the program still compiles. C fills
  missing initialisers of an array with 0, so labels would be attribute
  `0x00`: black on black, invisible. Tables that must match an `enum` are
  worth checking by eye.

### Exercise 4: a new menu item

Add Edit > Uppercase, which makes the selected text upper case.

- **Change:**
  1. `DE.H:443-457`: add `C_UPPER` before `C_FILE1` (which must stay last).
  2. `m_edit` (`DIALOG.C:23`): add `{ "Upperca~s~e", "", C_UPPER },`. The
     letter `S` is not yet a hot key in that menu.
  3. `EDITOR.C`: write the function, above `ed_command`, and add
     `case C_UPPER: upper_case(b); break;` to `ed_command`
     (`EDITOR.C:1728`).

  ```c
  static void upper_case(Buffer *b)
  {
      int l1, c1, l2, c2, n, i;
      char *t;
      if (!has_sel(b))
          return;
      sel_range(b, &l1, &c1, &l2, &c2);
      t = buf_text(b, l1, c1, l2, c2, &n);
      for (i = 0; i < n; i++)
          t[i] = (char)toupper((unsigned char)t[i]);
      edit_begin(b, 0);
      buf_delete(b, l1, c1, l2, c2);
      buf_insert(b, l1, c1, t, n);
      free(t);
      b->sel = 0;
      edit_end(b);
  }
  ```

- **Test:**

  ```c
  fresh();
  type("abc def");
  keys(3, KM_CTRL | 'A', KM_ALT | 'E', 's');
  run();
  CHECK("Edit > Uppercase", text_is("ABC DEF"));
  keys(1, KM_CTRL | 'Z');
  run();
  CHECK("...one Ctrl-Z takes it back", text_is("abc def"));
  ```

- **Notice:** `edit_begin(b, 0)` starts one undo group, so the delete and the
  insert are undone together. This is how every command in `EDITOR.C` makes
  "one step" out of several changes.

### Exercise 5: a new key

Make Ctrl+J join the next line onto this one, with one space between.

- **Check first** that the key is free: Ctrl+J is not in `shortcuts[]`
  (`EDITOR.C:1908`), and `translate` (`DOS.C:810`) does deliver it as
  `KM_CTRL | 'J'` (the BIOS gives character 10 with the J key's scan code,
  not Enter's).
- **Change:** write `join_lines` in `EDITOR.C`, and add
  `case KM_CTRL | 'J': join_lines(b); break;` to the `switch` in `ed_key`
  (`EDITOR.C:2084`).

  ```c
  static void join_lines(Buffer *b)
  {
      if (b->cy >= b->n - 1)
          return;
      edit_begin(b, 0);
      b->sel = 0;
      buf_delete(b, b->cy, b->ln[b->cy].len, b->cy + 1, indent_of(&b->ln[b->cy + 1]));
      buf_insert(b, b->cy, b->cx, " ", 1);
      edit_end(b);
  }
  ```

  `buf_delete` leaves the cursor at the start of what it deleted, the old
  end of the line, which is where the space goes.
- **Test:**

  ```c
  fresh();
  type("one\n    two");
  keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'J');
  run();
  CHECK("Ctrl-J joins the next line", text_is("one two"));
  ```

- **Also:** add it to the list of keys in `DE.TXT` (Editing, and Keys at a
  glance), and run `make` so `MANUAL.H` follows.

### Exercise 6: teach the colouring a new comment style

FreeBASIC has block comments, `/' ... '/`, which can cross lines. BASIC in DE
has no state yet (`syn_basic` takes none).

- **Change, in `SYNTAX.C`:**
  1. Add a state `S_BCOMMENT` to the `enum` at `SYNTAX.C:26`, before
     `S_RAW`, which must stay last: the raw-string states are the numbers
     from `S_RAW` up, and `RAW_ROOM` (`SYNTAX.C:343`) makes room for one
     delimiter less by itself.
  2. Give `syn_basic` (`SYNTAX.C:847`) a `state` parameter, as
     `syn_pascal` has, and pass it in `syn_line` (`SYNTAX.C:1127`).
  3. At the start of `syn_basic`: if `state == S_BCOMMENT`, look for `'/`.
     If it is not on the line, paint the whole line `A_COMMENT` and return
     `S_BCOMMENT`. If it is, paint up to and including it, and carry on
     from there.
  4. In the loop, check for `/'` *before* the existing check for `'`
     (`SYNTAX.C:852`), because `'` alone already starts a comment to the
     end of the line. On `/'`, look for `'/` the same way.
  `syn_pascal` (`SYNTAX.C:773`) is a good model for both steps.
- **Test:** in `test_brackets_and_colours`:

  ```c
  write_file("T.BAS", "/' a\nlong comment '/ PRINT 1\n", -1);
  ed_open(path("T.BAS"), 0);
  run();
  CHECK("basic: a /' comment '/ over two lines", attr_at(r + 1, col_of(r + 1, "long")) == attr[A_COMMENT]);
  CHECK("...and code after it", attr_at(r + 1, col_of(r + 1, "PRINT")) == attr[A_KEYWORD]);
  ```

- **Notice:** you change only `SYNTAX.C`. The per-line state cache
  (chapter 6), suggestions ("no suggestions in a comment") and symbols
  ("skip comment lines") all follow, because they all go through
  `syn_line`. The state is stored in one `unsigned char` per line, so there
  is room for 256 states, and C++'s raw strings use most of them.
- **Harder still:** the random test edits a C, a C++ and a Pascal file. Add
  a call to `random_rounds` in `test_random` (`DETEST.C:1874`) for a `.BAS`
  file that starts with a `/' ... '/` comment over two lines, with `/` and
  `'` among its extra keys, so `buf_state_check` covers the new state.

---

## 11. Glossary

**Array.** A row of values of the same type, one after another in memory.
`a[i]` is the value `i` places from the start, and the first is `a[0]`.

**Pointer.** A variable that holds the address of something in memory.
`*p` is the thing it points at, and `p + 1` is the next one along.

**String (C).** An array of `char` ending with a 0 byte, which marks its end.
Functions such as `strlen` and `strcmp` rely on that 0.

**struct.** A type made of named parts, such as `Line` with `s`, `len`,
`cap` and `stamp`. `L->len` reaches a part through a pointer `L`.

**typedef.** A new name for a type. `typedef struct {...} Line;` lets the
code write `Line` instead of the whole struct.

**enum.** A list of named integer constants, numbered 0, 1, 2 ... unless
given values. DE uses them for roles (`A_`), keys (`DK_`), commands (`C_`)
and states (`S_`).

**static.** Outside a function, `static` makes a name private to its file.
Inside a function, it makes a variable keep its value between calls, as
`busy` in `out_of_memory` does.

**Header file.** A `.H` file of declarations that `#include` copies into a
source file. `DE.H` is how the files of DE agree on names and types.

**Macro, `#define`, `#ifdef`.** The preprocessor replaces a macro's name
with its text before compiling. `#ifdef NAME` keeps a block of code only
when `NAME` is defined, as `DE_TEST` and `DE_NO_MAIN` are for the tests.

**malloc, realloc, free.** The C library's functions for memory taken while
the program runs. `realloc` makes a block bigger or smaller, possibly
moving it; `free` gives it back; either may fail and return `NULL`.

**memmove, memcpy, memcmp.** Copy or compare a number of bytes.
`memmove` is safe when the two areas overlap, which is why DE uses it to
shift a line's text.

**Function pointer.** A variable that holds a function, so code can call
"whatever function was given". `Pick` in `DE.H` uses them.

**Undefined behaviour.** Something the C standard gives no meaning to, such
as reading past an array or overflowing a signed `int`. The program may seem
to work, or fail anywhere; the sanitizers catch many cases.

**unsigned arithmetic.** For `unsigned` integers, C defines overflow to wrap
around modulo 2ⁿ. Hash functions rely on this.

**Bit operations.** `a | b` sets the bits of either, `a & b` keeps the bits
in both, `a << 8` shifts left by 8 bits (multiplies by 256). DE uses them
for key modifiers and screen cells.

**Hash table.** A table where an item's place is computed from the item
itself, by a hash function. Finding an item then takes about one look, not a
search through everything.

**Raw string (C++).** A string literal written `R"x( ... )x"`, in which
nothing is special, not even `\` or a line break, until `)x"`. Handy for
text with many quotes or backslashes in it.

**Recurrence.** A sequence where each value is computed from the one before.
The syntax states are one: the state after a line comes from the line and
the state before it.

**DOS.** The disk operating system of the IBM PC: one program at a time, a
text screen, and 640 KB of directly usable memory. DE runs on it, in
DOSBox-X under DOSDev or on a real PC.

**BIOS.** The firmware built into a PC, with routines for the screen,
keyboard and disks. Programs call it through interrupts.

**Interrupt (INT).** In DOS programming, a numbered entry point into the
BIOS or DOS, such as INT 10h (video), 16h (keyboard) and 33h (mouse). The
register `AH` or `AX` chooses the function.

**Real mode and protected mode.** Real mode is the 8086's original 16-bit
mode, where the BIOS runs, limited to 1 MB. Protected mode is the 386's
32-bit mode, which DJGPP programs use for all the memory they need.

**DPMI, CWSDPMI.** DPMI is the standard way for a DOS program to run in
protected mode and still call real-mode code. CWSDPMI is the free DPMI
server DJGPP programs use.

**DJGPP.** A port of GCC and its tools to DOS, producing 32-bit protected
mode programs. DE is compiled with it.

**BIOS data area.** Memory at segment 40h (address 400h) where the BIOS
keeps its state: the keyboard buffer, the shift keys, the clock tick count.
DE reads it directly to avoid slow BIOS calls.

**Segment.** In real mode, an address is a segment times 16 plus an offset.
Segment 40h, offset 17h is address 417h.

**Text mode.** A video mode where the screen is a grid of characters, not
pixels. Each cell has a character and an attribute.

**Attribute.** The byte that gives a text cell its colours: foreground plus
16 times background, each a number from 0 to 15.

**Code page 437.** The character set of the original PC. It includes the
line and box characters DE draws frames with.

**Scan code.** The number of the physical key pressed, as the keyboard
reports it. Keys with no character, such as F9, are told apart by it.

**VGA DAC.** The part of a VGA card that turns colour numbers into the red,
green and blue sent to the monitor. Its registers can be reloaded, which is
how DE changes what the 16 colours look like.

**Scan line, font height.** A text screen is drawn line by line of pixels,
the scan lines (400 or 350 on a VGA). A character is so many of them tall,
its font's height; the rows on the screen are the lines divided by that.

**VESA BIOS (VBE).** The VESA BIOS Extensions: a standard set of INT 10h
calls (AX=4F00h and up) through which a card lists and sets modes beyond
the VGA's, numbered from 100h, such as 132-column text modes.

**Transfer buffer.** A block of memory DJGPP keeps below 1 MB, where real
mode code such as the BIOS can read and write; `__tb` is its address.

**Contrast ratio.** How much lighter one colour is than another, by
WCAG's formula, from 1:1 (the same) to 21:1 (black on white). DE's test
asks at least 3:1 for code on its background.

**Buffer and view.** A buffer is a file in memory (its lines, its undo); a
view is a window onto one (which buffer, and where in it).
In DE the other view is the pointer
`other_b` and the `Place` beside it (VIEW.C).

**CRLF and LF.** The bytes that end a line: carriage return and line feed
(13, 10) on DOS, line feed alone on Linux. DE keeps whichever a file uses.

**Exit code.** The number a program returns when it ends; 0 usually means
success. DE ends with 3 when memory ran out.

**Standard output and standard error.** The two output streams a program
writes text to, file descriptors 1 and 2. `dup2` can point them at a file,
which is how DE captures a build's messages.

**DOSBox-X.** A program that emulates a PC running DOS. DOSDev runs DE and
your programs in it.

**Sanitizer.** A compiler option that adds checks to a program, such as
AddressSanitizer for bad memory use. DE's tests run with two of them.

---

## 12. Rough edges

These are places where the code is harder to follow than it needs to be,
where logic is repeated, or where there are limits a reader should know
about. They were found while writing this tour, and each was checked in the
code.

### What 0.7 put right

The first edition of this tour listed these, and DE 0.7 changed them:

- **Keep mine after a run** now takes the file's size as well as its time
  (`buf_disk_seen`, `BUFFER.C:477`, called at `EDITOR.C:751`), so DE does
  not ask again about a change that also changed the size. The test runs a
  program that writes a file of another size (`DETEST.C:2141`).
- **The first line's syntax state** is written every time (chapter 6).
- **Out-of-date comments** in `SCREEN.C`, `DIALOG.C` and above `newest` in
  `PROJECT.C` now say what is true.
- **`proj_run`**, which nothing called, is gone.
- **Things written twice that one can call:** the Open dialog uses
  `PROJECT.C`'s `path_join` and `is_dir` (`PROJECT.C:29`, `PROJECT.C:85`);
  `PROJECT.C` uses `SYNTAX.C`'s `ext_is` (`SYNTAX.C:34`); Find in files
  uses the editor's `has_upper` (`EDITOR.C:1476`); Go to symbol uses
  `HELP.C`'s `has_text` (`HELP.C:181`).
- **C's keywords** no longer include C++'s; C++ has a language of its own.
- **The random test** now edits C++ and Pascal files too.

### The same thing written twice

None of these is wrong, but a change to one must be made to the other by
hand. They are larger than the ones 0.7 joined, and are meant to move into
a toolkit DE shares with other programs:

- The source extensions in `lang_of` (`SYNTAX.C:71-95`) are repeated in
  `is_source` (`PROJECT.C:92-103`). A new language's extension must be added
  in both, or its compiler messages will not be recognised.
- The list window: `window` (`DIALOG.C:690`) and `page` (`HELP.C:43`) are
  almost the same.
- The FNV-1a hash: `word_hash` (`SYNTAX.C:196`) and `hash` (`SUGGEST.C:64`).
- `SYNTAX.C` has two hash tables of words: `WordSet` with `in_list`
  (`SYNTAX.C:190-268`), used only to recognise `rem`, and `KeyTable` with
  `word_role` (`SYNTAX.C:1018-1117`), used for everything else.
- The word at the cursor: `ed_word` (`EDITOR.C:336`) and the start of
  `help_lookup` (`HELP.C:268`).
- The cursor's place on the screen: `ed_cursor` (`EDITOR.C:2522`) and the
  first lines of `ed_draw` (`EDITOR.C:2542`).
- Keeping the cursor inside the text: `sane` (`EDITOR.C:153`), the start of
  `follow` (`EDITOR.C:194-197`) and `edit_end` (`EDITOR.C:178`).
- Two "save all"s: File > Save all (`C_SAVEALL`, `EDITOR.C:1750`) asks for a
  name for untitled files and stops at the first failure, while
  `ed_save_all` (`EDITOR.C:866`, used before a build) skips untitled files
  and goes on. `C_SAVEALL` also does not make the file being saved the
  current one, so its Save dialog can appear over a different file.

### Names that make searching harder

- Two different types are called `Entry`: the word index entry
  (`SUGGEST.C:82`) and the Open dialog's folder entry (`DIALOG.C:471`). Two
  `static` functions are called `add` (`SUGGEST.C:250`, `SYMBOLS.C:51`) and
  two `number` (`SYNTAX.C:279`, `PROJECT.C:747`). This is legal, because
  `static` keeps each private to its file, but a search finds both.
- The current buffer has two macro names: `B` (`EDITOR.C:26`) and `B_CUR`
  (`DE.H:374`). `TH()` (`EDITOR.C:28`) is a function, though its capitals
  make it look like a macro.

### Code that is clever where it could be plain

- **Home and End in a menu** (`DIALOG.C:227-234`): Home sets `sel` to the
  last item and then steps forward one (wrapping to the first); End sets it
  to the first and steps back one. It works, but it is not obvious.
- **The syntax state bookkeeping** (`touched` and `buf_state`,
  `BUFFER.C:106-117` and `BUFFER.C:505-546`) uses three numbers whose
  meanings interact. Chapter 6 explains them; the code's comments are
  short. The part that reuses old states after an edit is guarded only by
  the random test, through `buf_state_check`, and that test edits only a C
  file, so the two Pascal comment states are not exercised by it.
- **The manual's contents page** starts the introduction at `MANUAL[3]`
  (`HELP.C:71`): it assumes `DE.TXT` starts with a title, a line of `=`, and
  a blank line.

### Limits a reader should know

- **Fixed sizes.** 16 open files (`MAXFILES`), 2,000 messages (`MAXMSGS`),
  4,000 symbols (`MAXSYMS`), 64 definitions (`MAXDEFS`), 40 manual topics
  (`MAXTOPICS`), 32 places for Alt+Left (`MARKS`), 8 Project > Commands
  folders (`OVERRIDES`). Words longer than 39 bytes are not suggested
  (`WORD_MAX`), and keywords longer than 31 are not recognised. Find in files
  reads files up to 1 MB, 4,000 files, 4 folders deep; Go to definition
  reads up to 1,000 files, 3 folders deep. Build and run commands hold 159
  characters.
- **Wide screens.** The row cache holds 132 columns (`COLS`,
  `EDITOR.C:2280`). On a screen more than 133 columns wide every line is
  drawn every time, which is correct but slower. The saved DOS screen holds
  at most 132 by 60 cells (`MAXCELLS`, `DOS.C:39`); a bigger one is not
  saved, and DE clears the screen instead of putting it back
  (`put_user_screen`, `DOS.C:425`).
- **Memory that only grows.** The undo history keeps every change since the
  file was opened; there is no limit. The word index never removes a word: a
  word whose count falls to 0 stays as an unused entry (`SUGGEST.C:85`).
  Typing a word letter by letter adds each prefix of two letters or more
  (`pr`, `pri`, `prin` ...) as an entry along the way. Both are reset only
  when the file is read again (and the word index also when Save as changes
  the file's language).
- **The word's uses are marked on the screen only.** 0.9 marks the uses
  of the word under the cursor in the lines showing, not in the rest of
  the file or in other files, and only whole words in code.
- **Names the program makes are plain text.** A type made with `typedef`
  (`Object`, `Fixed`) is coloured as a type only where its name ends in
  `_t` or follows `struct`, `union` or `enum`; a type, function or
  constant named in lower case and used without a `(` after it is plain
  text. A member initialiser, `kind_(k)`, is coloured as a function.
- **Syntax colouring is by scanning, not parsing.** Only block comments and
  C++ raw strings carry a state from line to line. A C string or `//`
  comment continued with a backslash at the end of the line is not followed
  onto the next line. A Pascal `{$ ... }` directive that crosses a line
  break is not either. C++'s `override` and `final` are coloured as keywords
  everywhere, though they are keywords only in some places.
- **Raw-string delimiters are never forgotten.** `raw_delim`
  (`SYNTAX.C:345`) has room for 251 while DE runs; after that a new
  delimiter gets the wildcard state, and such a string may end too early
  on the screen. The table is shared by every file, which is what keeps a
  state's meaning fixed (chapter 6).
- **A `.H` file's language** is decided when it is read and when it is
  saved, from its first 4 KB, not as you type.
- **C++ symbols are a guess too.** `cpp_scan`'s brace count is put out for
  the rest of the file by a macro that opens or closes a brace (`#if`
  branches that each open one, and `#if 0` blocks, are handled). A macro in a declaration (`class EXPORT Foo`,
  `DECLARE(x)` with no `;` after it) is missed or taken for a function. A
  function's name must be on the line with its `(`. A specialisation,
  `class Foo<int> {`, is not listed, and names carry only their innermost
  class. The manual's C and C++ topic says the same for the user.
- **Messages and inserted lines.** A message follows its line by the
  text's hash (`msgs_inserted`, `PROJECT.C:1055`). Where two lines have the
  same text (two `}`), a message on the line where lines go in at column
  0 stays put: it may then mark the twin `}`.
- **Running out of memory inside a multi-line insert.** `raw_insert` opens
  the gap in the line array (`BUFFER.C:192-193`) before it fills the new
  lines. If memory runs out while it fills them, the gap's slots still hold
  copies of the `Line` structs that were moved, and the end of the split
  line (kept in `tail`) has not been put back. The emergency `.SAV` file is
  then written from that state, and may show a few lines twice or miss the
  end of one line. `write_lines` already copes with lines whose text is
  `NULL` (`BUFFER.C:661`), so this does not crash.
- **Comparing pointers that may be `NULL`.** Several places find the last
  `/` or `\` in a path and pick the later one with a test such as
  `if (sep2 > sep)` (`BUFFER.C:763`, `SYNTAX.C:40`, `PROJECT.C:43`,
  `SYMBOLS.C:1024`), where either may be `NULL`. Standard C only defines `<`
  and `>` between pointers into the same array, so this is technically
  undefined behaviour. It works with GCC on a flat address space, which is
  all DE runs on.
- **The clock.** `plat_ms` comes from the BIOS tick count, which goes back to
  0 at midnight. A `DE /SPEED` run across midnight would time wrongly.
- **What the tests do not cover.** `DOS.C` is only type-checked, so key
  translation, the mouse, the palette and running programs are tested only
  by using DE; so are the screen sizes, which were tried in DOSBox-X's S3
card, all eight, but not on a real VGA, and not with the mouse. The tests write their options file to a fixed path,
  `/tmp/DE-test.CFG` (`DETEST.C:3830`), and `run.sh` uses `set -e`, so a
  failing run leaves its temporary folder behind.
- **`MANUAL.H` must follow `DE.TXT`.** Building with `BUILD.BAT` uses the
  `src/MANUAL.H` that is in the folder. If `DE.TXT` was edited and `make` was
  not run, the manual inside that `DE.EXE` is the old one.
