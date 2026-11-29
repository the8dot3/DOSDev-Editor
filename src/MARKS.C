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

/* Text went in (from l1, c1 to l2, c2) or out (from l1, c1 to l2, c2, as
 * it was). A mark keeps to its line's text: lines put in above it, or a
 * line broken at its very start, move it down; lines taken out above it
 * move it up, and one on a line taken out goes to the line that is left.
 * Two marks of a kind that meet on a line become one. */
void marks_moved(Buffer *b, int ins, int l1, int c1, int l2, int c2)
{
    int i, k;
    (void)c2;
    if (l1 == l2)
        return;                            /* within a line: no line moves */
    for (i = 0; i < nmarks; i++) {
        Mark *m = &marks[i];
        if (m->b != b)
            continue;
        if (ins) {
            if (m->line > l1 || (m->line == l1 && c1 == 0))
                m->line += l2 - l1;
        } else if (m->line > l2)
            m->line -= l2 - l1;
        else if (m->line > l1)
            m->line = l1;
    }
    for (i = nmarks - 1; i >= 0; i--)
        for (k = 0; k < i; k++)
            if (marks[k].b == marks[i].b && marks[k].line == marks[i].line && marks[k].kind == marks[i].kind) {
                drop(i);
                break;
            }
}

/* A file was opened, or saved under a name: its marks point at it. */
void marks_attach(Buffer *b)
{
    char full[DE_PATH];
    int i;
    full_of(b, full);
    for (i = 0; i < nmarks; i++)
        if (!marks[i].b && full[0] && ed_same_path(marks[i].path, full))
            marks[i].b = b;
        else if (marks[i].b == b)
            snprintf(marks[i].path, DE_PATH, "%s", full);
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
    nmarks++;
}

/* ---- Project > Debug ------------------------------------------------------------ */

/* Is the command's program GDB (GDB, gdb.exe, C:\DJGPP\BIN\GDB ...)? */
static int is_gdb(const char *cmd)
{
    char w[DE_PATH];
    const char *b;
    int n = 0;
    while (*cmd == ' ')
        cmd++;
    while (cmd[n] && cmd[n] != ' ' && n < DE_PATH - 1) {
        w[n] = (char)toupper((unsigned char)cmd[n]);
        n++;
    }
    w[n] = 0;
    b = base_name(w);
    return !strcmp(b, "GDB") || !strcmp(b, "GDB.EXE");
}

/* The debug command to run in dir: with breakpoints and GDB, DE.GDB is
 * written there (break NAME.C:LINE for each, then run) and -x DE.GDB put
 * after the program's name. Otherwise the command as it is, and no DE.GDB
 * left from an earlier time. */
static int note;

int marks_debug_note(void)
{
    int n = note;
    note = 0;
    return n;
}

const char *marks_debug(const char *dir, const char *cmd, char *out, int size)
{
    static int told;
    char gdb[DE_PATH];
    FILE *f;
    int i, n = marks_count(MK_BREAK), k;
    path_join(dir, "DE.GDB", gdb);
    if (!n || !is_gdb(cmd)) {
        if ((f = fopen(gdb, "r")) != NULL) {   /* one DE wrote: it would mislead */
            char first[40] = "";
            if (!fgets(first, sizeof first, f))
                first[0] = 0;
            fclose(f);
            if (!strncmp(first, "# Written by DE", 15))
                remove(gdb);
        }
        if (n && !told) {
            note = 1;                      /* said when it is over: run_cmd's own message would hide it */
            told = 1;
        }
        return cmd;
    }
    if (!(f = fopen(gdb, "w"))) {
        ed_message(1, "Couldn't write %s: GDB starts without the breakpoints.", gdb);
        return cmd;
    }
    fprintf(f, "# Written by DE for Project > Debug: its breakpoints. DE writes it again each time.\n");
    for (i = 0; i < nmarks; i++)
        if (marks[i].kind == MK_BREAK && marks[i].path[0])
            fprintf(f, "break %s:%d\n", base_name(marks[i].b && marks[i].b->path[0] ? marks[i].b->path : marks[i].path),
                    marks[i].line + 1);
    fprintf(f, "run\n");
    fclose(f);
    while (*cmd == ' ')
        cmd++;
    for (k = 0; cmd[k] && cmd[k] != ' '; k++)
        ;
    snprintf(out, size, "%.*s -x DE.GDB%s", k, cmd, cmd + k);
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
    static const Pick breaks = { "Breakpoints", " Enter Go there   Del Remove   Esc Close ", list_count, list_item, NULL, 0, list_del };
    static const Pick books = { "Bookmarks", " Enter Go there   Del Remove   Esc Close ", list_count, list_item, NULL, 0, list_del };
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
