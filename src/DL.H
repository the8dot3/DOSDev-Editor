/* Part of DL, the DOSDev Learner. zlib licence: see LICENSE.
 *
 * DL, the DOSDev Learner: the part that reads.
 *
 * DL shows a course, a manual or a project's notes inside another
 * program, beside the work or in place of it. This file and DL.C are
 * its core, and they know nothing about a screen. They do three jobs:
 *
 *   1. read a document and find its steps;
 *   2. lay one step out as lines of a given width;
 *   3. remember which step the reader is on.
 *
 * The program that shows the lines (DE, a TK program, a TKG program)
 * draws them its own way. That is why the core can be tested on any
 * computer, and why one course fits a narrow panel and a full screen
 * alike: the width is only a number given to dl_layout.
 *
 * A document is plain text in a small part of Markdown, the same that
 * DOSDev's lessons are written in:
 *
 *   # The document's title
 *   ## Idea: What a line is        a step; the word before the colon
 *                                  is its kind (Idea, Build, Check,
 *                                  Try), and may be left out
 *   A paragraph, with **strong** and *soft* words and `code`.
 *   - a list            1. a numbered list         > a note
 *   | a | table |       ### a smaller heading      --- a rule
 *   ```c file=DRAW.C          code, shown on a panel with its file's
 *   ```c file=DRAW.C change   name; in a change, each line starts with
 *   ```text                   + (add), - (take out) or a space; text
 *                             is what a program prints
 *
 * A heading may also be written as a line with a line of = or - under
 * it, as plain-text manuals do: = is the title, - begins a step.
 *
 * A document with no step in it is one step.
 *
 * A file whose name does not end in .MD is taken as plain text, a
 * manual written before Markdown or without it. Its lines are kept as
 * they are: lines that start at the left edge are joined into
 * paragraphs and wrapped, lines set in from the edge (a table of keys,
 * an example) stay lines. Only its underlined headings are looked for.
 */
#ifndef DL_H
#define DL_H

/* What kind of step it is. The reader shows the kind's name, so a
 * glance says whether to read, to type, or to look at the result. */
enum { DL_PLAIN, DL_IDEA, DL_BUILD, DL_CHECK, DL_TRY };

/* How a character is to look. The program showing it picks the colours:
 * DL only says what each character is. */
enum {
    DL_TEXT,    /* ordinary words */
    DL_STRONG,  /* **strong** */
    DL_SOFT,    /* *soft* */
    DL_CODE,    /* `code` in a sentence, and the lines of a code panel */
    DL_ADD,     /* a line to add, in a change */
    DL_DEL,     /* a line to take out, in a change */
    DL_HEAD,    /* a heading inside a step, and a table's top row */
    DL_NOTE,    /* a note (a line starting with >) */
    DL_RULE     /* a line drawn across */
};

/* What kind of row it is, for its background: a code panel and a
 * program's output are drawn as panels, the full width of the reader. */
enum {
    DL_ROW_TEXT,
    DL_ROW_FILE,    /* the top of a code panel: the file's name */
    DL_ROW_CODE,
    DL_ROW_OUTPUT   /* what a program prints */
};

/* One laid-out line. text is in the DOS character set (code page 437)
 * and is not ended by a 0: len says how long it is, never more than the
 * width asked for. style has one entry for each character. */
typedef struct {
    const unsigned char *text;
    const unsigned char *style;
    int len;
    int row;        /* DL_ROW_... */
    int more;       /* 1: a long code line, carried on from the row above */
} DL_Line;

typedef struct DL_Doc DL_Doc;

/* Reads a document from memory (dl_parse keeps its own copy) or from a
 * file. NULL when the file can't be read or memory runs out. `plain`
 * is 1 for plain text, 0 for Markdown; dl_load goes by the file's name
 * (.MD is Markdown). */
DL_Doc *dl_parse(const char *text, long n, int plain);
DL_Doc *dl_load(const char *path);
void dl_free(DL_Doc *d);

/* The title ("" if it has none), and the steps: how many (1 or more),
 * each one's kind and title. */
const char *dl_title(const DL_Doc *d);
int dl_steps(const DL_Doc *d);
int dl_step_kind(const DL_Doc *d, int step);
const char *dl_step_title(const DL_Doc *d, int step);
/* "Idea", "Build", "Check", "Try", or "" for a plain step. */
const char *dl_kind_name(int kind);

/* Lays a step out for a reader `width` characters wide (20 at least),
 * and returns how many lines that makes; -1 when memory runs out. The
 * lines stay until the next dl_layout or dl_free. */
int dl_layout(DL_Doc *d, int step, int width);
int dl_lines(const DL_Doc *d);
/* Line i of the last layout; NULL outside 0 .. dl_lines - 1. */
const DL_Line *dl_line(const DL_Doc *d, int i);

/* The files a step's code panels name, in order and each once: n is
 * 0 for the first. Returns its name, or NULL when there are no more.
 * A program can open the file a step is about. */
const char *dl_step_file(const DL_Doc *d, int step, int n);

/* The reader's place. `file` is a small text file with a line for each
 * document: its name, the step the reader is on, and the furthest step
 * reached. dl_place_get returns 0 and fills both when the file has the
 * name, -1 (and sets both to 0) when it hasn't. dl_place_set writes
 * the line, keeping the other documents' lines; -1 if it can't. The
 * file is written whole under another name first, so a full disk can't
 * lose the places already kept. */
int dl_place_get(const char *file, const char *name, int *step, int *furthest);
int dl_place_set(const char *file, const char *name, int step, int furthest);

/* The shelf: what there is to read besides the document at hand.
 *
 * A program does not know what lessons and manuals a computer has;
 * whoever set the computer up does (inside DOSDev, DOSDev). So that
 * knowledge is a file, INDEX.DL, in a folder of documents, with a line
 * for each: its group, its title, its file in that folder, and the
 * name its place is kept under, with a tab between each two. Any
 * program that can read the file can offer the same shelf, which is
 * what makes it one Learner in every program.
 *
 * dl_shelf_load reads DIR's INDEX.DL: NULL when there is none. The
 * entries are in the file's order, which keeps a group's together. */
typedef struct {
    const char *group;      /* "Lessons: 3D graphics", "Manuals" ... */
    const char *title;
    const char *path;       /* the document's file, DIR in front */
    const char *key;        /* the name for dl_place_get and _set */
} DL_Entry;

typedef struct DL_Shelf DL_Shelf;
DL_Shelf *dl_shelf_load(const char *dir);
void dl_shelf_free(DL_Shelf *s);
int dl_shelf_count(const DL_Shelf *s);
const DL_Entry *dl_shelf_entry(const DL_Shelf *s, int i);   /* NULL outside 0 .. count - 1 */

#endif
