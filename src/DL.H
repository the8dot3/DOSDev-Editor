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

/* The reader: what the Learner does, with no screen.
 *
 * Every program that attaches DL should behave the same: the same
 * list, the same keys, the same idea of where you were. So the
 * behaviour is here, once, and a program's attachment is left with two
 * small jobs: turn its keys into the actions below, and draw what the
 * reader says is showing.
 *
 * A reader shows one of two things: the list of what there is to read,
 * or a document, a step at a time. What there is to read is the
 * documents of one folder (the project's: LESSON.MD, README.TXT,
 * README.MD, NOTES.TXT), then the shelf's. Each document's place is
 * kept as it changes: the folder's own in its LESSON.PLC, the shelf's
 * in the shelf's PLACES.DL. */
#define DL_PATH 260

typedef struct {
    char title[64];
    char path[DL_PATH];     /* the document's file */
    char places[DL_PATH];   /* the file its place is kept in */
    char key[96];           /* ... and the name it is kept under */
    int head;               /* a heading of the list, not a document */
    int own;                /* one of the folder's own documents */
} DL_Item;

/* What a key can ask for. */
enum {
    DL_UP, DL_DOWN,             /* a line: of the step, or of the list */
    DL_PAGE_UP, DL_PAGE_DOWN,   /* a screenful. At a step's end, DL_PAGE_DOWN
                                 * turns to the next step, so a document can
                                 * be read through with one key */
    DL_TOP, DL_END,
    DL_NEXT, DL_PREV,           /* the next step, the one before; in the list,
                                 * DL_NEXT reads what is lit */
    DL_ENTER,                   /* reads what is lit; reading: the next step */
    DL_LIST,                    /* shows the list */
    DL_BACK                     /* in the list: back to the document. Reading,
                                 * or with no document: the reader is left */
};

/* What dl_reader_do answers. */
enum {
    DL_STAY,        /* done; draw again */
    DL_LEAVE,       /* DL_BACK with nothing to go back to: close the reader */
    DL_CANT         /* the document lit could not be read (dl_reader_lit names it) */
};

typedef struct DL_Reader DL_Reader;

/* The project a folder belongs to: `start` itself, or the nearest
 * folder above it, that holds a project.ini (DOSDev's mark of a
 * project). `start` NULL, "" or "." is the current folder. Puts its
 * path in `out` (DL_PATH bytes) and returns 1; or returns 0, with
 * `start` as it was given in `out`, when there is none. So a program
 * started in a project's SRC folder still finds the project's lesson. */
int dl_project_dir(const char *start, char *out);

/* A reader for the documents of `folder` and of the shelf in
 * `shelf_dir`. Either may be NULL or "": then there are none of that
 * kind. NULL when memory runs out. */
DL_Reader *dl_reader_new(const char *folder, const char *shelf_dir);
void dl_reader_free(DL_Reader *r);

/* Something to show: what was showing; else the folder's lesson; else
 * the list. Returns 0 when there is nothing at all to read. */
int dl_reader_start(DL_Reader *r);

/* The work has moved to another folder (another project). A lesson is
 * its folder's: the new folder's lesson takes its place, or the list
 * when it has none. A document from the shelf stays. Returns as
 * dl_reader_start; a folder that is the same changes nothing. */
int dl_reader_folder(DL_Reader *r, const char *folder);

/* Does an action. `rows` is how many rows of text (or of the list) the
 * program shows, for the page keys. */
int dl_reader_do(DL_Reader *r, int action, int rows);
/* Scrolls by `by` lines without moving the lit line: the mouse wheel. */
void dl_reader_scroll(DL_Reader *r, int by, int rows);
/* Turns `by` steps while reading; nothing in the list. */
void dl_reader_step_by(DL_Reader *r, int by);
/* Reads item i of the list: a press on it. As dl_reader_do answers. */
int dl_reader_pick(DL_Reader *r, int i);

/* What is showing: 1 the list, 0 a document. */
int dl_reader_listing(const DL_Reader *r);

/* The list: how many lines, line i, which is lit, and the first to show
 * so that the lit one is among `rows`. */
int dl_reader_count(const DL_Reader *r);
const DL_Item *dl_reader_item(const DL_Reader *r, int i);
int dl_reader_lit(const DL_Reader *r);
int dl_reader_list_top(DL_Reader *r, int rows);

/* The document: where it came from (NULL when none is open), itself,
 * and the step. dl_reader_layout lays the step out `width` wide and
 * returns how many lines that is; then line i to show in row i is
 * dl_line(dl_reader_doc(r), dl_reader_top(r, rows) + i). */
const DL_Item *dl_reader_now(const DL_Reader *r);
DL_Doc *dl_reader_doc(const DL_Reader *r);
int dl_reader_step(const DL_Reader *r);
int dl_reader_layout(DL_Reader *r, int width);
int dl_reader_top(DL_Reader *r, int rows);

#endif
