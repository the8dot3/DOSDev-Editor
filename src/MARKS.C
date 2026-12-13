/* DE - breakpoints and bookmarks. Both are marks: a file, a line and a
 * kind. They are kept for as long as DE runs, for files that are closed
 * too (a breakpoint must not vanish because its file was closed), and in
 * DE.SES between runs. While the file is open the mark points at its
 * buffer, and moves with its line as text is put in or taken out above
 * it (BUFFER.C tells marks_moved of every change).
 *
 * Breakpoints are for GDB: Project > Debug writes them into DE.GDB, a
 * file of GDB commands, and starts GDB with -x DE.GDB. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "DE.H"

typedef struct {
    char path[DE_PATH];        /* the file, absolute; empty: an untitled buffer */
    Buffer *b;                 /* the open file, or NULL */
    int line;                  /* 0-based */
    int kind;                  /* MK_BREAK or MK_BOOK */
} Mark;

#define MAXMARKS 500
static Mark marks[MAXMARKS];
static int nmarks;

static void full_of(const Buffer *b, char *out)
{
    if (b->path[0])
        plat_fullpath(b->path, out);
    else
        out[0] = 0;
}

static int find(const Buffer *b, int line, int kind)
{
    int i;
    for (i = 0; i < nmarks; i++)
        if (marks[i].b == b && marks[i].line == line && marks[i].kind == kind)
            return i;
    return -1;
}

static void drop(int i)
{
    marks[i] = marks[--nmarks];
}

int mark_toggle(Buffer *b, int line, int kind)
{
    int i = find(b, line, kind);
    if (i >= 0) {
        drop(i);
        return 0;
    }
    if (nmarks == MAXMARKS) {
        ed_message(1, "%d marks are set already: remove some first.", MAXMARKS);
        return 0;
    }
    full_of(b, marks[nmarks].path);
    marks[nmarks].b = b;
    marks[nmarks].line = line;
    marks[nmarks].kind = kind;
    nmarks++;
    return 1;
}

int marks_on(const Buffer *b, int line)
{
    int i, k = 0;
    for (i = 0; i < nmarks; i++)
        if (marks[i].b == b && marks[i].line == line)
            k |= marks[i].kind;
    return k;
}

int marks_any(const Buffer *b)
{
    int i;
    for (i = 0; i < nmarks; i++)
        if (marks[i].b == b)
            return 1;
    return 0;
}

int marks_count(int kind)
{
    int i, n = 0;
    for (i = 0; i < nmarks; i++)
        if (marks[i].kind == kind)
            n++;
    return n;
}

void marks_clear(int kind)
{
    int i;
    for (i = nmarks - 1; i >= 0; i--)
        if (marks[i].kind == kind)
            drop(i);
}

/* Is s[from..to) only spaces and tabs? */
static int blank(const char *s, int from, int to)
{
    for (; from < to; from++)
        if (s[from] != ' ' && s[from] != '\t')
            return 0;
    return 1;
}

/* The marks the last deletion took with it, for its undo record: each is
 * its line from the deletion's first line, times 4, plus its kind. */
static int dropped[MAXMARKS], ndropped;

int marks_dropped(const int **list)
{
    *list = dropped;
    return ndropped;
}

/* Text went in (from l1, c1 to l2, c2, called after) or out (from l1, c1
 * to l2, c2, called before). A mark belongs to the text of its line:
 *  - in: if only spaces come before c1, line l1's text moves to l2 and its
 *    marks with it; later lines move down.
 *  - out: line l1 keeps its marks if text is left before c1. If not, and
 *    text is left after c2 on line l2, that line's text is now line l1
 *    and its marks go there. Every other mark on lines l1 to l2 goes with
 *    its line, into dropped[], so the undo record can bring it back.
 * Two marks never meet on one line this way. */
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

/* An undo or redo put the text back in from line l1: the marks its record
 * kept go back on their lines. */
void marks_put_back(Buffer *b, int l1, const int *list, int n)
{
    char full[DE_PATH];
    int i;
    full_of(b, full);
    for (i = 0; i < n && nmarks < MAXMARKS; i++) {
        int line = l1 + list[i] / 4, kind = list[i] % 4;
        if (line >= b->n || find(b, line, kind) >= 0)
            continue;
        snprintf(marks[nmarks].path, DE_PATH, "%s", full);
        marks[nmarks].b = b;
        marks[nmarks].line = line;
        marks[nmarks].kind = kind;
        nmarks++;
    }
}

/* A file was opened, or saved under a name: its marks point at it. */
void marks_attach(Buffer *b)
{
    char full[DE_PATH];
    int i;
    full_of(b, full);
    for (i = 0; i < nmarks; i++)
        if (marks[i].b == b)
            snprintf(marks[i].path, DE_PATH, "%s", full);
    for (i = nmarks - 1; i >= 0; i--)
        if (!marks[i].b && full[0] && ed_same_path(marks[i].path, full)) {
            if (find(b, marks[i].line, marks[i].kind) >= 0)
                drop(i);                   /* (saved as a name that had it already: one is enough) */
            else
                marks[i].b = b;
        }
    marks_fit(b);
}

/* A file read again may be shorter: marks past its end go (there is no
 * telling which line they belonged to now). */
void marks_fit(Buffer *b)
{
    int i;
    for (i = nmarks - 1; i >= 0; i--)
        if (marks[i].b == b && marks[i].line >= b->n)
            drop(i);
}

/* A file is closing: its marks stay, with its name. An untitled file's
 * have nowhere to stay. */
void marks_detach(Buffer *b)
{
    int i;
    for (i = nmarks - 1; i >= 0; i--)
        if (marks[i].b == b) {
            marks[i].b = NULL;
            if (!marks[i].path[0])
                drop(i);
        }
}

/* The next bookmark after line (dir 1) or before it (-1) in b, round the
 * file's end; -1 if b has none. */
int mark_next(const Buffer *b, int line, int dir)
{
    int i, best = -1, wrap = -1;
    for (i = 0; i < nmarks; i++) {
        int l = marks[i].line;
        if (marks[i].b != b || marks[i].kind != MK_BOOK)
            continue;
        if (dir > 0) {
            if (l > line && (best < 0 || l < best)) best = l;
            if (wrap < 0 || l < wrap) wrap = l;
        } else {
            if (l < line && (best < 0 || l > best)) best = l;
            if (wrap < 0 || l > wrap) wrap = l;
        }
    }
    return best >= 0 ? best : wrap;
}

/* For DE.SES: mark i's file, line and kind; 0 past the last. */
int mark_get(int i, const char **path, int *line, int *kind)
{
    if (i < 0 || i >= nmarks)
        return 0;
    *path = marks[i].path;
    *line = marks[i].line;
    *kind = marks[i].kind;
    return 1;
}

/* ... and back: a mark on a file by its absolute path. */
void mark_add(const char *full, int line, int kind)
{
    int i;
    if (nmarks == MAXMARKS || line < 0 || !full[0])
        return;
    for (i = 0; i < nmarks; i++)
        if (marks[i].line == line && marks[i].kind == kind && ed_same_path(marks[i].path, full))
            return;
    snprintf(marks[nmarks].path, DE_PATH, "%s", full);
    marks[nmarks].b = NULL;
    marks[nmarks].line = line;
    marks[nmarks].kind = kind;
    for (i = 0; i < nfiles; i++) {
        char f[DE_PATH];
        full_of(files[i], f);
        if (f[0] && ed_same_path(f, full))
            marks[nmarks].b = files[i];
    }
    if (marks[nmarks].b && line >= marks[nmarks].b->n)
        return;                            /* past the end of the file as it is */
    nmarks++;
}

/* ---- Project > Debug ------------------------------------------------------------ */

/* The next word of a command from s (a "quoted" one whole): its start
 * and end, or 0 at the end. */
static int word_of(const char *s, const char **start, const char **end)
{
    while (*s == ' ')
        s++;
    if (!*s)
        return 0;
    *start = s;
    if (*s == '"') {
        for (s++; *s && *s != '"'; s++)
            ;
        if (*s)
            s++;
    } else
        while (*s && *s != ' ')
            s++;
    *end = s;
    return 1;
}

/* Is the command's program GDB (GDB, "gdb", gdb.exe, C:\DJGPP\BIN\GDB.EXE)? */
static int is_gdb(const char *cmd)
{
    char w[DE_PATH];
    const char *a, *e, *b;
    int n = 0;
    if (!word_of(cmd, &a, &e))
        return 0;
    for (; a < e && n < DE_PATH - 1; a++)
        if (*a != '"')
            w[n++] = (char)toupper((unsigned char)*a);
    w[n] = 0;
    b = base_name(w);
    return !strcmp(b, "GDB") || !strcmp(b, "GDB.EXE");
}

/* Where DE's -x goes in a GDB command: after GDB's own options (and the
 * files and commands they name), before --args or the program, so GDB
 * reads the user's command files first and DE's run comes last. */
static const char *x_place(const char *cmd)
{
    static const char *const takes[] = { "-x", "-ex", "-ix", "-iex", "-cd", "-d", "-s", "-e", "-se", "-c", "-p", "-b",
        "-i", "-tty", "-l", "-D", "--command", "--eval-command", "--init-command", "--init-eval-command", "--directory",
        "--symbols", "--exec", "--core", "--pid", "--interpreter", "--cd", "--tty", "--data-directory", "-data-directory", 0 };
    const char *a, *e, *s = cmd;
    int k;
    word_of(s, &a, &e);                    /* GDB itself */
    s = e;
    while (word_of(s, &a, &e)) {
        if (*a != '-' || (e - a == 6 && !strncmp(a, "--args", 6)))
            return a;                      /* the program, or --args */
        s = e;
        for (k = 0; takes[k]; k++)
            if ((int)strlen(takes[k]) == e - a && !strncmp(a, takes[k], e - a)) {
                if (word_of(s, &a, &e))
                    s = e;                 /* its value */
                break;
            }
    }
    return s;                              /* the end */
}

/* A command file DE wrote (its first line says so), or none there. */
static int ours_or_none(const char *path)
{
    char first[40] = "";
    FILE *f = fopen(path, "r");
    if (!f)
        return 1;
    if (!fgets(first, sizeof first, f))
        first[0] = 0;
    fclose(f);
    return !strncmp(first, "# Written by DE", 15);
}

static void remove_ours(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f) {
        fclose(f);
        if (ours_or_none(path))
            remove(path);
    }
}

/* Is full (an absolute path) in dir or a folder in it? Then its path from
 * dir, with / between the folders, as GDB takes it; else NULL. */
static const char *in_project(const char *dir, const char *full, char *rel)
{
    size_t n = strlen(dir), i;
    for (i = 0; i < n; i++) {
        int a = full[i] == '\\' ? '/' : tolower((unsigned char)full[i]);
        int b = dir[i] == '\\' ? '/' : tolower((unsigned char)dir[i]);
        if (a != b)
            return NULL;
    }
    if (n && dir[n - 1] != '/' && dir[n - 1] != '\\') {
        if (full[n] != '/' && full[n] != '\\')
            return NULL;
        n++;
    }
    for (i = 0; full[n + i] && i < DE_PATH - 1; i++)
        rel[i] = full[n + i] == '\\' ? '/' : full[n + i];
    rel[i] = 0;
    return rel;
}

static char note[120];

const char *marks_debug_note(void)
{
    return note[0] ? note : NULL;
}

/* The debug command to run in dir. When its program is GDB and breakpoints
 * are set in the project's files (its folder and the folders in it), DE
 * writes them into DE.GDB (break PATH:LINE, then run), or into DE-BP.GDB
 * if DE.GDB is a file of the user's own, and puts -x NAME in the command
 * where GDB reads it last. Otherwise the command as it is, and no file of
 * DE's left from before. note says what was left out. */
const char *marks_debug(const char *dir, const char *cmd, char *out, int size)
{
    static int told;
    char gdb[DE_PATH], bp[DE_PATH], rel[DE_PATH];
    const char *name, *at;
    FILE *f;
    int i, in = 0, outside = 0;
    note[0] = 0;
    path_join(dir, "DE.GDB", gdb);
    path_join(dir, "DE-BP.GDB", bp);
    for (i = 0; i < nmarks; i++)
        if (marks[i].kind == MK_BREAK && marks[i].path[0]) {
            if (in_project(dir, marks[i].path, rel))
                in++;
            else
                outside++;
        }
    if (!is_gdb(cmd) || !in) {
        remove_ours(gdb);
        remove_ours(bp);
        if (!is_gdb(cmd) && in + outside && !told) {
            snprintf(note, sizeof note, "The breakpoints are for GDB only: %.40s started without them.", cmd);
            told = 1;
        }
        return cmd;
    }
    name = ours_or_none(gdb) ? "DE.GDB" : ours_or_none(bp) ? "DE-BP.GDB" : NULL;
    if (!name) {
        snprintf(note, sizeof note, "DE.GDB and DE-BP.GDB are your own files: GDB started without the breakpoints.");
        return cmd;
    }
    if (!(f = fopen(name[2] == '.' ? gdb : bp, "w"))) {
        snprintf(note, sizeof note, "Couldn't write %s: GDB started without the breakpoints.", name);
        return cmd;
    }
    remove_ours(name[2] == '.' ? bp : gdb);   /* the other name, if DE wrote it before */
    fprintf(f, "# Written by DE for Project > Debug: its breakpoints. DE writes it again each time.\n");
    for (i = 0; i < nmarks; i++)
        if (marks[i].kind == MK_BREAK && marks[i].path[0] && in_project(dir, marks[i].path, rel))
            fprintf(f, "break %s:%d\n", rel, marks[i].line + 1);
    fprintf(f, "run\n");
    fclose(f);
    at = x_place(cmd);
    if (*at)
        snprintf(out, size, "%.*s-x %s %s", (int)(at - cmd), cmd, name, at);
    else
        snprintf(out, size, "%s -x %s", cmd, name);
    if (outside)
        snprintf(note, sizeof note, "%d breakpoint%s in files outside the project %s not given to GDB.", outside,
                 outside == 1 ? " is" : "s are", outside == 1 ? "was" : "were");
    else if (name[2] != '.')
        snprintf(note, sizeof note, "DE.GDB is your own file: the breakpoints went into DE-BP.GDB.");
    return out;
}

/* ---- the lists ------------------------------------------------------------------- */

static int list_kind, shown[MAXMARKS + 1], nshown;

static int list_count(const char *filter)
{
    int i;
    (void)filter;
    nshown = 0;
    if (list_kind == MK_BREAK && marks_count(MK_BREAK))
        shown[nshown++] = -1;              /* Remove all */
    for (i = 0; i < nmarks; i++)
        if (marks[i].kind == list_kind)
            shown[nshown++] = i;
    return nshown;
}

static void list_item(int i, char *tag, char *text, int size, int *role)
{
    const Mark *m;
    *role = list_kind == MK_BREAK ? A_BREAK : A_BOOKMARK;
    if (shown[i] < 0) {
        strcpy(tag, "");
        snprintf(text, size, "Remove all breakpoints");
        return;
    }
    m = &marks[shown[i]];
    strcpy(tag, list_kind == MK_BREAK ? "\xFE" : "\x10");
    if (m->b && m->line < m->b->n)                 /* (the name as it was opened: DOS's full paths are lower case) */
        snprintf(text, size, "%-12.12s %5d  %.50s", m->b->path[0] ? base_name(m->b->path) : "UNTITLED", m->line + 1,
                 m->b->ln[m->line].s);
    else
        snprintf(text, size, "%-12.12s %5d  (not open)", base_name(m->path), m->line + 1);
}

static int list_del(int i)
{
    if (i >= 0 && i < nshown && shown[i] >= 0) {
        drop(shown[i]);
        return 1;
    }
    return 0;
}

void marks_list(int kind)
{
    static const Pick breaks = { "Breakpoints", " Enter Go there   Del Remove   Esc Close ", list_count, list_item, NULL, 0, list_del, NULL, 0 };
    static const Pick books = { "Bookmarks", " Enter Go there   Del Remove   Esc Close ", list_count, list_item, NULL, 0, list_del, NULL, 0 };
    int i;
    list_kind = kind;
    i = pick_run(kind == MK_BREAK ? &breaks : &books, 0);
    if (i < 0 || i >= nshown)
        return;
    if (shown[i] < 0) {
        marks_clear(MK_BREAK);
        ed_message(0, "No breakpoints now.");
        return;
    }
    {
        Mark m = marks[shown[i]];
        if (m.path[0])
            ed_jump(m.path, m.line + 1, 0);    /* (Alt-Left comes back) */
        else
            ed_goto(m.line + 1, 0);
    }
}
