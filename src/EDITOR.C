/* DE - the editor: the open files, what each key does, and drawing them. */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include "DE.H"

Buffer *files[MAXFILES];
int nfiles, cur, running = 1, overwrite, exit_code;
int opt_numbers = 1, opt_spaces = 1, opt_indent = 4, opt_tab = 8, opt_auto = 1, opt_fastkeys = 1, opt_trim;
int opt_uses = 1, opt_guide, opt_ws;   /* the word's other uses; the guide's column (0: none); tabs and spaces shown */

static char msg[160];
static int msg_err;
static char *clip;
static int clip_n, clip_lines;
static char find_text[128], repl_text[128];
static int find_whole;                             /* Whole words, in Find and Replace: kept for the session */
static int last_kind, prev_kind, last_l, last_c;   /* undo steps for typing */
static int cut_chain, prev_chain;                  /* Ctrl+K again adds to the cut */
static int dragging;

#define TY 2                    /* the first row of text */
#define B (files[cur])

static int TH(void) { return SR - 4 - dbg_rows(); }   /* (the debugger's panel takes rows under the text) */

static int gutter(const Buffer *b)
{
    int d = 1, n = b->n;
    if (!opt_numbers)
        return marks_any(b) ? 1 : 0;      /* just the mark cell, for breakpoints and bookmarks */
    while (n >= 10) {
        n /= 10;
        d++;
    }
    return (d < 3 ? 3 : d) + 1;
}

/* A line number, right-aligned in w columns, and a space: the gutter. (By
 * hand, as sprintf is slow for something drawn 23 times a key.) */
static void line_number(char *t, int w, int n)
{
    int i = w;
    t[w] = ' ';
    t[w + 1] = 0;
    do {
        t[--i] = (char)('0' + n % 10);
        n /= 10;
    } while (n && i > 0);
    while (i > 0)
        t[--i] = ' ';
}

const char *base_name(const char *path)
{
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\'), *c = strrchr(path, ':');
    const char *p = path;
    if (a && a + 1 > p) p = a + 1;
    if (b && b + 1 > p) p = b + 1;
    if (c && c + 1 > p) p = c + 1;
    return p;
}

void ed_message(int error, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_err = error;
}

/* ---- columns: bytes and screen positions (tabs take several) ---------------- */

static int next_x(int x, int ch)
{
    return ch == '\t' ? (x / opt_tab + 1) * opt_tab : x + 1;
}

static int x_of(const Line *L, int c)
{
    int i, x = 0;
    for (i = 0; i < c && i < L->len; i++)
        x = next_x(x, L->s[i]);
    return x;
}

static int c_of(const Line *L, int want)
{
    int i, x = 0;
    for (i = 0; i < L->len; i++) {
        int nx = next_x(x, L->s[i]);
        if (nx > want)
            break;
        x = nx;
    }
    return i;
}

static int indent_of(const Line *L)
{
    int i = 0;
    while (i < L->len && (L->s[i] == ' ' || L->s[i] == '\t'))
        i++;
    return i;
}

/* ---- selection ----------------------------------------------------------- */

static int has_sel(const Buffer *b)
{
    return b->sel && (b->sy != b->cy || b->sx != b->cx);
}

static void sel_range(const Buffer *b, int *l1, int *c1, int *l2, int *c2)
{
    if (b->sy < b->cy || (b->sy == b->cy && b->sx < b->cx)) {
        *l1 = b->sy; *c1 = b->sx; *l2 = b->cy; *c2 = b->cx;
    } else {
        *l1 = b->cy; *c1 = b->cx; *l2 = b->sy; *c2 = b->sx;
    }
}

/* The lines a command works on: the selected ones, or the cursor's. */
static void sel_lines(const Buffer *b, int *l1, int *l2)
{
    int c1, c2;
    if (has_sel(b)) {
        sel_range(b, l1, &c1, l2, &c2);
        if (c2 == 0 && *l2 > *l1)
            (*l2)--;
    } else
        *l1 = *l2 = b->cy;
}

static int delete_sel(Buffer *b)
{
    int l1, c1, l2, c2;
    if (!has_sel(b)) {
        b->sel = 0;
        return 0;
    }
    sel_range(b, &l1, &c1, &l2, &c2);
    buf_delete(b, l1, c1, l2, c2);
    b->sel = 0;
    return 1;
}

/* The cursor and the selection's anchor, kept within the text. */
static void sane(Buffer *b)
{
    if (b->cy >= b->n) b->cy = b->n - 1;
    if (b->cy < 0) b->cy = 0;
    if (b->cx > b->ln[b->cy].len) b->cx = b->ln[b->cy].len;
    if (b->cx < 0) b->cx = 0;
    if (b->sy >= b->n) b->sy = b->n - 1;
    if (b->sy < 0) b->sy = 0;
    if (b->sx > b->ln[b->sy].len) b->sx = b->ln[b->sy].len;
    if (b->sx < 0) b->sx = 0;
}

/* ---- undo steps ---------------------------------------------------------- */
/* kind: 0 any edit (a step of its own), 1 typing, 2 backspace, 3 delete.
 * The same kind again, where the last one left off, joins its step. */
static void edit_begin(Buffer *b, int kind)
{
    sane(b);
    if (!has_sel(b))
        b->sel = 0;            /* an empty selection's anchor goes stale */
    if (!(kind && kind == prev_kind && b->cy == last_l && b->cx == last_c))
        buf_group(b);
    last_kind = kind;
}

static void edit_end(Buffer *b)
{
    if (b->cy >= b->n)
        b->cy = b->n - 1;
    if (b->cx > b->ln[b->cy].len)
        b->cx = b->ln[b->cy].len;
    last_l = b->cy;
    last_c = b->cx;
    b->want = x_of(&b->ln[b->cy], b->cx);
}

/* ---- keeping the cursor in view ------------------------------------------ */

static void follow(Buffer *b)
{
    int th = TH(), tw = view_w() - 2 - gutter(b), x;
    if (b->cy >= b->n) b->cy = b->n - 1;
    if (b->cy < 0) b->cy = 0;
    if (b->cx > b->ln[b->cy].len) b->cx = b->ln[b->cy].len;
    if (b->cx < 0) b->cx = 0;
    if (b->top > b->n - 1) b->top = b->n - 1;
    if (b->cy < b->top) b->top = b->cy;
    if (b->cy >= b->top + th) b->top = b->cy - th + 1;
    if (b->top < 0) b->top = 0;
    x = x_of(&b->ln[b->cy], b->cx);
    if (x < b->left) b->left = x < 8 ? 0 : x - 8;
    if (x >= b->left + tw) b->left = x - tw + 8;
}

void ed_follow(Buffer *b)
{
    follow(b);
}

static void center(Buffer *b)
{
    b->top = b->cy - TH() / 2;
    if (b->top > b->n - TH()) b->top = b->n - TH();
    if (b->top < 0) b->top = 0;
}

void ed_goto_line(int line)
{
    Buffer *b = B;
    b->cy = line - 1;
    if (b->cy >= b->n) b->cy = b->n - 1;
    if (b->cy < 0) b->cy = 0;
    b->cx = indent_of(&b->ln[b->cy]);
    b->want = x_of(&b->ln[b->cy], b->cx);
    b->sel = 0;
    center(b);
    follow(b);
}

/* Line and column from 1; column 0: where the line's text starts. */
void ed_goto(int line, int col)
{
    Buffer *b = B;
    ed_goto_line(line);
    if (col > 0) {                 /* compilers count bytes: a tab is one */
        b->cx = col - 1 < b->ln[b->cy].len ? col - 1 : b->ln[b->cy].len;
        b->want = x_of(&b->ln[b->cy], b->cx);
        follow(b);
    }
}

/* Column col as GCC 11 and later count it (DOSDev's builds): characters
 * on the screen, a tab going to the next multiple of 8 (-ftabstop's 8,
 * whatever Options > Tab width says); DJGPP's GCC 9 in DOS counts bytes
 * (ed_goto). The cursor goes to the character at that place. */
void ed_goto_shown(int line, int col)
{
    Buffer *b = B;
    const Line *L;
    int i, x = 0;
    ed_goto_line(line);
    if (col <= 0)
        return;
    L = &b->ln[b->cy];
    for (i = 0; i < L->len; i++) {
        int nx = L->s[i] == '\t' ? (x / 8 + 1) * 8 : x + 1;
        if (nx > col - 1)
            break;
        x = nx;
    }
    b->cx = i;
    b->want = x_of(L, b->cx);
    follow(b);
}

/* ---- places to go back to (Alt+Left) -------------------------------------------- */

#define MARKS 32
static struct { Buffer *b; int cy, cx; } marks[MARKS];
static int nmarks;

void ed_mark(void)
{
    Buffer *b = B;
    if (nmarks && marks[nmarks - 1].b == b && marks[nmarks - 1].cy == b->cy)
        return;                 /* there already */
    if (nmarks == MARKS) {
        memmove(&marks[0], &marks[1], (MARKS - 1) * sizeof marks[0]);
        nmarks--;
    }
    marks[nmarks].b = b;
    marks[nmarks].cy = b->cy;
    marks[nmarks].cx = b->cx;
    nmarks++;
}

void ed_back(void)
{
    int i;
    while (nmarks > 0) {
        nmarks--;
        for (i = 0; i < nfiles; i++)
            if (files[i] == marks[nmarks].b) {
                Buffer *b = files[i];
                cur = i;
                b->sel = 0;
                b->cy = marks[nmarks].cy < b->n ? marks[nmarks].cy : b->n - 1;
                b->cx = marks[nmarks].cx;
                if (b->cx > b->ln[b->cy].len)
                    b->cx = b->ln[b->cy].len;
                b->want = x_of(&b->ln[b->cy], b->cx);
                center(b);
                follow(b);
                return;
            }
    }
    ed_message(0, "Nowhere to go back to.");
}

void ed_forget(Buffer *b)
{
    int i, k = 0;
    view_forget(b);
    hint_forget(b);
    marks_detach(b);
    for (i = 0; i < nmarks; i++)
        if (marks[i].b != b)
            marks[k++] = marks[i];
    nmarks = k;
}

/* Open a file at a line and column, remembering where the cursor was. */
int ed_jump(const char *path, int line, int col)
{
    if (nfiles)
        ed_mark();
    if (ed_open(path, 0))
        return -1;
    ed_goto(line, col);
    return 0;
}

/* The word at (or just before) the cursor. */
const char *ed_word(Buffer *b, char *out, int size)
{
    const Line *L = &b->ln[b->cy];
    int s = b->cx, e = b->cx;
    while (s > 0 && is_word_char(b->lang, (unsigned char)L->s[s - 1]))
        s--;
    while (e < L->len && is_word_char(b->lang, (unsigned char)L->s[e]))
        e++;
    if (e == s || e - s >= size)
        return NULL;
    memcpy(out, L->s + s, e - s);
    out[e - s] = 0;
    return out;
}

/* ---- files ------------------------------------------------------------------ */

void ed_init(void)
{
    nfiles = 0;
    cur = 0;
    running = 1;
    view_init();
}

void ed_new(void)
{
    if (nfiles == MAXFILES) {
        ed_message(1, "%d files are open; close one first (Ctrl-W).", MAXFILES);
        return;
    }
    files[nfiles] = buf_new();
    cur = nfiles++;
}

/* Out of memory, and DE ending: write every changed file out as NAME.SAV. */
void ed_emergency_save(void)
{
    int i;
    char name[DE_PATH];
    for (i = 0; i < nfiles && i < MAXFILES; i++)
        if (files[i] && buf_modified(files[i])) {
            if (buf_emergency(files[i], i, name) == 0)
                fprintf(stderr, "DE: your changes are saved in %s\n", name);
            else
                fprintf(stderr, "DE: couldn't save your changes to %s\n", name);
        }
}

/* DOSDev started DE itself (F4, or Enter on an error) and set DOSDEV_BACK:
 * Alt-X goes back to DOSDev, and File > Exit to DOS stays at the prompt. */
int ed_from_dosdev(void)
{
    const char *s = getenv("DOSDEV_BACK");
    return s && !strcmp(s, "1");       /* as TK reads it: exactly 1 */
}

/* In DOSDev, DOSBox-X's listing of a folder can be older than the folder
 * (a file made on Linux while DE is open: once, a twin DE didn't see).
 * Where a name is chosen, Open and Save as, and their twin checks, DE has
 * DOSBox-X read the drive again (RESCAN, quietly, as TK's tk_rescan), at
 * most once a second (a session's files). Not for a plain save: it writes
 * in place the file it read (W1), nothing to look up. It costs a program's
 * start: 20 ms at DOSDev's 486 speed, 0.2 to 0.5 s at cycles=max. A
 * DOSDev that mounts its drives -nocachedir (0.21.2 on) has no cache to
 * go stale, and from 0.28.1 says so with DOSDEV_FRESH=1: then DE doesn't
 * pay for the program, and File > Open comes up at once. Outside DOSDev
 * nothing: real DOS has no such cache. */
static void rescan_for(const char *path)
{
    static long last = -100000;
    char full[DE_PATH], cmd[32], log[DE_PATH];
    const char *tmp = getenv("TMP");
    long now = plat_ms();
    const char *fresh = getenv("DOSDEV_FRESH");
    if (!ed_from_dosdev() || (fresh && fresh[0] == '1') || (now >= last && now - last < 1000))
        return;
    last = now;
    plat_fullpath(path, full);
    snprintf(cmd, sizeof cmd, "RESCAN %c: /Q", isalpha((unsigned char)full[0]) && full[1] == ':' ? toupper((unsigned char)full[0]) : 'D');
    snprintf(log, sizeof log, "%s/DERESCAN.TMP", tmp && *tmp ? tmp : ".");
    plat_exec(cmd, log);               /* (as a build's: what it says into a log, the screen marked as written over) */
    proj_forget();
    remove(log);
}

static int to_dos;                     /* File > Exit to DOS, from DOSDev */

const char *ed_goodbye(void)
{
    return to_dos ? "This is a DOS prompt: type EXIT to go back to DOSDev." : NULL;
}

/* Is it an 8.3 name, in characters DOS takes? */
static int is_83(const char *n)
{
    const char *dot = strchr(n, '.');
    size_t name = dot ? (size_t)(dot - n) : strlen(n), ext = dot ? strlen(dot + 1) : 0;
    if (!name || name > 8 || ext > 3 || (dot && strchr(dot + 1, '.')))
        return 0;
    for (; *n; n++)
        if (*n != '.' && !isalnum((unsigned char)*n) && !strchr("_-~!#$%&'()@^{}`", *n))
            return 0;
    return 1;
}

/* ---- file names and their case ---------------------------------------------
 * DOS has one name for STATS.C, stats.c and Stats.C; a long-name drive (and
 * Linux, where DOSDev builds) keeps the case typed and may hold two names
 * that differ only in case. A name typed (Open, Save as, the command line,
 * DE.SES) is resolved in its folder by these rules, each tested in
 * test_review_names:
 * N1 a name the folder has exactly as typed is that file;
 * N2 else, if the folder has exactly one name that differs from it only in
 *    case, that one: stats.c typed opens and saves STATS.C, which is never
 *    renamed;
 * N3 else, if it has two or more such names, the name as typed: DE does
 *    not guess which;
 * N4 else it is a new name: an 8.3 one in capitals, as DOS would make it
 *    (NOTES.C), unless its name part is "makefile" in any case, which GNU
 *    make looks for as written; any other as typed;
 * N5 a folder DE cannot read: the name as typed;
 * N6 DE may be wrong about a name; it is never wrong about asking. Save
 *    as (and the first save of a new file) asks "X exists. Replace it?"
 *    whenever the folder lists the name in any case OR DOS finds a file
 *    by the name typed, or the name chosen (a plain open, or a stat: DOS
 *    resolves short aliases, LONGFI~1.C, and names cut to 8.3 on a drive
 *    without long names): at least as often as DE 0.10 asked. It names the file as the
 *    folder spells it when known, else as typed. The rules above only
 *    choose a spelling; they never remove a question.
 * N7 where the folder holds names that differ only in case, DOS
 *    (DOSBox-X's long-name drive) reaches just one of them, its own
 *    choice: DE says so when such a file is opened, and asks before
 *    saving it, No first (seen in DOSBox-X: notes.txt opened NOTES.TXT's
 *    text).
 * N8 two names DOS takes as one are one open file: "open already" is any
 *    case, unless the folder really lists both spellings (twins).
 *
 * Every place DE writes a file, and what guards it:
 *  - save_file (F2, Ctrl-S, Save as, Save all, the save before a build or
 *    a run, Yes to "Save the changes" on Close and Exit): the buffer's own
 *    file, or the one N6's question named; N7's question for a twin; the
 *    "changed on disk" question for the buffer's own file. The buffer's
 *    recovery copy for that file is written first (rec_before_save); then
 *    buf_save writes the file in place by that name, never removing or
 *    renaming onto a name (W1, beside buf_save); the copy goes after.
 *  - buf_emergency (out of memory): NAME.SAV, NAME.SA0..9, never over a
 *    name that is there.
 *  - RECOVER.C: recovery copies, by its rules I1-I6 (never a user's file).
 *  - config_save: DE.CFG beside DE.EXE (Options > Save options).
 *  - session_save: DE.SES in the project's folder.
 *  - marks_debug: DE.GDB, or DE-BP.GDB when DE.GDB is the user's own
 *    (a file is removed only when its first line is "# Written by DE").
 *  - DE /CHECK FILE (DOSDev's check that DE starts): the file it names.
 *  - builds, crash places and RESCAN: DEBUILD.TMP, DESYMI.TMP, DESYMO.TMP, DERESCAN.TMP in TMP
 *    (or the project's folder), removed after. */
static void name_case(char *path, int new_rule)
{
    char *base = (char *)base_name(path), dir[DE_PATH], other[DE_PATH], *s, *dot;
    DIR *d;
    struct dirent *e;
    int exact = 0, others = 0;
    if (!base[0])
        return;
    snprintf(dir, sizeof dir, "%.*s", base > path ? (int)(base - path) : 1, base > path ? path : ".");
    if ((d = opendir(dir)) == NULL)
        return;                        /* N5 */
    while ((e = readdir(d)) != NULL)
        if (strlen(e->d_name) == strlen(base) && eq_nocase(e->d_name, base)) {
            if (!strcmp(e->d_name, base))
                exact = 1;
            else if (others++ == 0)
                snprintf(other, sizeof other, "%s", e->d_name);
        }
    closedir(d);
    if (exact || others > 1)
        return;                        /* N1, N3 */
    if (others == 1) {
        memcpy(base, other, strlen(base));   /* N2 (the same length: eq_nocase) */
        return;
    }
    if (!new_rule)
        return;                        /* (a lookup only: recovery copies) */
    dot = strchr(base, '.');
    snprintf(other, sizeof other, "%.*s", dot ? (int)(dot - base) : (int)strlen(base), base);   /* the name part */
    if (is_83(base) && !eq_nocase(other, "makefile"))
        for (s = base; *s; s++)         /* N4 */
            *s = (char)toupper((unsigned char)*s);
}

static int exists_exact(const char *path);

void ed_name_case(char *path) { name_case(path, 1); }
void ed_name_lookup(char *path) { name_case(path, 0); }   /* N1-N3 only: never capitals */

/* N7: are there other names in the folder that differ from this one only
 * in case? DOS (DOSBox-X's drive) reaches only one of such names, its own
 * choice, whatever DE asks for: so DE says so, and asks before a save. */
int ed_case_twins(const char *path)
{
    const char *base = base_name(path);
    char dir[DE_PATH];
    DIR *d;
    struct dirent *e;
    int n = 0;
    if (!base[0])
        return 0;
    snprintf(dir, sizeof dir, "%.*s", base > path ? (int)(base - path) : 1, base > path ? path : ".");
    if ((d = opendir(dir)) == NULL)
        return 0;
    while ((e = readdir(d)) != NULL)
        if (strlen(e->d_name) == strlen(base) && eq_nocase(e->d_name, base) && strcmp(e->d_name, base))
            n++;
    closedir(d);
    return n;
}

/* N6: is the name taken, as DOS would see it: listed in any case, or
 * opened as it is (a short alias, a name DOS cuts to 8.3)? */
static int name_taken(const char *path)
{
    long t;
    FILE *f = fopen(path, "rb");
    if (plat_mtime(path, &t) == 0) {
        if (f)
            fclose(f);
        return 1;
    }
    if (f) {
        fclose(f);
        return 1;
    }
    return exists_exact(path) || ed_case_twins(path);
}

/* Does the folder hold exactly this name (not only one in another case)? */
static int exists_exact(const char *path)
{
    const char *base = base_name(path);
    char dir[DE_PATH];
    DIR *d;
    struct dirent *e;
    int found = 0;
    snprintf(dir, sizeof dir, "%.*s", base > path ? (int)(base - path) : 1, base > path ? path : ".");
    if ((d = opendir(dir)) == NULL) {
        FILE *f = fopen(path, "rb");   /* (a folder that can't be listed: as DOS says) */
        if (f)
            fclose(f);
        return f != NULL;
    }
    while (!found && (e = readdir(d)) != NULL)
        found = !strcmp(e->d_name, base);
    closedir(d);
    return found;
}

/* The same file, its name spelt the same (N6): the folders as DOS
 * compares them, the name exactly. */
static int same_file_exact(const char *a, const char *b)
{
    char x[DE_PATH], y[DE_PATH];
    if (!a[0] || !b[0])
        return 0;
    plat_fullpath(a, x);
    plat_fullpath(b, y);
    return ed_same_path(x, y) && !strcmp(base_name(x), base_name(y));
}

int ed_same_path(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int x = *a == '\\' ? '/' : tolower((unsigned char)*a);
        int y = *b == '\\' ? '/' : tolower((unsigned char)*b);
        if (x != y)
            return 0;
    }
    return *a == *b;
}

/* A new file's line ends: those of the files beside it (open ones first,
 * then the first on disk of the same kind), else DOS's CR LF. */
static int folder_crlf(const Buffer *b)
{
    char dir[DE_PATH], other[DE_PATH], p[DE_PATH], t[4096];
    const char *base;
    int i;
    DIR *d;
    struct dirent *e;
    plat_fullpath(b->path, dir);
    base = base_name(dir);
    dir[base - dir] = 0;
    for (i = 0; i < nfiles; i++)
        if (files[i] != b && files[i]->path[0] && !files[i]->isnew) {
            plat_fullpath(files[i]->path, other);
            other[base_name(other) - other] = 0;
            if (ed_same_path(other, dir))
                return files[i]->crlf;
        }
    if (!(d = opendir(dir[0] ? dir : ".")))
        return 1;
    while ((e = readdir(d)) != NULL) {
        FILE *f;
        size_t n;
        char *nl;
        if (e->d_name[0] == '.' || lang_family(lang_of(e->d_name)) != lang_family(b->lang) || ed_same_path(e->d_name, base))
            continue;
        snprintf(p, sizeof p, "%.200s%.58s", dir, e->d_name);
        if (!(f = fopen(p, "rb")))
            continue;
        n = fread(t, 1, sizeof t - 1, f);
        fclose(f);
        t[n] = 0;
        if ((nl = memchr(t, '\n', n)) != NULL) {
            closedir(d);
            return nl > t && nl[-1] == '\r';
        }
    }
    closedir(d);
    return 1;
}

static void project_label(Buffer *b)
{
    Project p;
    proj_find(b, &p);
    snprintf(b->project, sizeof b->project, "%s", p.name[0] ? p.name :
             p.build[0] || p.run[0] ? base_name(p.dir) : "");
}

int ed_open(const char *named, int line)
{
    Buffer *b;
    char want[DE_PATH], have[DE_PATH], path[DE_PATH];
    int i, r;
    snprintf(path, sizeof path, "%s", named);
    rescan_for(path);                  /* (DOSBox-X's listing as the folder is now) */
    ed_name_case(path);                /* (the folder's own name for it, never another case) */
    plat_fullpath(path, want);
    for (i = 0; i < nfiles; i++) {
        if (!files[i]->path[0])
            continue;
        plat_fullpath(files[i]->path, have);
        if (same_file_exact(have, want) || (ed_same_path(have, want) && !ed_case_twins(want))) {
            /* open already (N8: by any case, unless the folder lists both spellings) */
            cur = i;
            if (line > 0)
                ed_goto_line(line);
            return 0;
        }
    }
    if (nfiles == MAXFILES) {
        ed_message(1, "%d files are open; close one first (Ctrl-W).", MAXFILES);
        return -1;
    }
    b = buf_new();
    r = buf_load(b, path);
    if (r == -2) {
        ed_message(1, "Can't open %s: it is larger than %ld MB.", base_name(path), DE_MAX_FILE / (1024 * 1024));
        buf_free(b);
        return -1;
    }
    if (r < 0) {
        ed_message(1, "Can't read %s", path);
        buf_free(b);
        return -1;
    }
    /* An empty, untouched untitled file makes way for it. */
    if (nfiles == 1 && !files[0]->path[0] && !buf_modified(files[0]) && files[0]->n == 1 && files[0]->ln[0].len == 0) {
        buf_free(files[0]);
        nfiles = 0;
    }
    files[nfiles] = b;
    cur = nfiles++;
    if (opt_suggest)
        words_build(b);          /* now, while a wait is expected, not at the first word typed */
    project_label(b);
    if (opt_suggest) sug_headers(b);
    msgs_attach(b);
    marks_attach(b);
    if (r == 1) {
        b->crlf = folder_crlf(b);
        ed_message(0, "%s is a new file; F2 saves it.", base_name(path));
    }
    if (ed_case_twins(path))          /* (after: this is the one to read) */
        ed_message(1, "%s has a twin in another case here: DOS reaches only one. Rename one.", base_name(path));
    rec_offer(b);
    if (line > 0)
        ed_goto_line(line);
    return 0;
}

/* Read the file again into its buffer, which loses what's in it. The
 * cursor stays near where it was. 0 if it was. */
static int reload_file(Buffer *b)
{
    int cy = b->cy, top = b->top, r = buf_load(b, b->path);
    if (r == -2) {
        ed_message(1, "Can't reload %s: it is larger than %ld MB.", base_name(b->path), DE_MAX_FILE / (1024 * 1024));
        return -1;
    }
    if (r != 0) {
        ed_message(1, "Can't read %s", b->path);
        return -1;
    }
    b->cy = cy < b->n ? cy : b->n - 1;
    b->top = top < b->n ? top : b->n - 1;
    if (opt_suggest)
        words_build(b);
    project_label(b);
    if (opt_suggest) sug_headers(b);
    msgs_attach(b);
    marks_fit(b);               /* shorter now: marks past its end go */
    return 0;
}

/* A run or a build is over: look at every file for a change made while it
 * ran. A file with no unsaved changes is simply read again; one with
 * changes asks. */
void ed_check_disk(void)
{
    static const char *const rk[] = { "~R~eload", "~K~eep mine" };
    int i, was = cur, n = 0;
    char q[DE_PATH + 120];
    Buffer *last = NULL;
    for (i = 0; i < nfiles; i++) {
        Buffer *b = files[i];
        if (!buf_changed_on_disk(b))
            continue;
        if (buf_modified(b)) {
            cur = i;
            snprintf(q, sizeof q, "%s changed on disk, and you have changes in it that are not saved. "
                     "Reload it and lose your changes, or keep yours?", base_name(b->path));
            if (msg_box("Changed on disk", q, rk, 2, 0) != 0) {
                buf_disk_seen(b);            /* not asked again for this change */
                continue;
            }
        }
        if (reload_file(b) == 0) {
            n++;
            last = b;
        }
    }
    cur = was;
    if (n == 1)
        ed_message(0, "%s changed on disk; reloaded.", base_name(last->path));
    else if (n > 1)
        ed_message(0, "%d files changed on disk; reloaded.", n);
}

/* Options > Trim line ends on save: spaces and tabs at the ends of lines
 * go, as one step for Ctrl-Z. The cursor stays where it was. */
static void trim_ends(Buffer *b)
{
    int l, cy = b->cy, cx = b->cx, grouped = 0;
    for (l = 0; l < b->n; l++) {
        const Line *L = &b->ln[l];
        int e = L->len;
        while (e > 0 && (L->s[e - 1] == ' ' || L->s[e - 1] == '\t'))
            e--;
        if (e < L->len) {
            if (!grouped)
                buf_group(b);
            grouped = 1;
            b->cy = cy;              /* (each change keeps the cursor before it, for undo) */
            b->cx = cx;
            buf_delete(b, l, e, l, L->len);
        }
    }
    b->cy = cy;
    b->cx = cx;
    sane(b);
}

static int save_file(int i, int as)
{
    Buffer *b = files[i];
    char p[DE_PATH];
    int r, changed;
    char copy[DE_PATH];
    strcpy(p, b->path);
    if (as || !b->path[0]) {
        char typed[DE_PATH];
        if (!input_box(as ? "Save as" : "Save", "File name", p, sizeof p) || !p[0])
            return 0;
        rescan_for(p);
        snprintf(typed, sizeof typed, "%s", p);
        ed_name_case(p);               /* stats.c typed, STATS.C there: STATS.C (N2) */
        if (!same_file_exact(p, b->path) && (name_taken(p) || name_taken(typed))) {
            static const char *const ny[] = { "~N~o", "~Y~es" };   /* (No first: Enter replaces nothing) */
            char q[DE_PATH + 40];
            /* N6: the file, as the folder spells it when it lists it, else as typed */
            snprintf(q, sizeof q, "%s exists. Replace it?", base_name(exists_exact(p) ? p : typed));
            if (msg_box("Save as", q, ny, 2, 0) != 1)
                return 0;
        }
    }
    if (ed_case_twins(p)) {
        static const char *const ny[] = { "~N~o", "~Y~es" };
        char q[DE_PATH + 160];
        snprintf(q, sizeof q, "Another file here has the name %s in another case. DOS can't tell them apart: "
                 "one of the two may be replaced or lost. Save anyway?", base_name(p));
        if (msg_box("Save", q, ny, 2, 0) != 1) {
            ed_message(1, "Not saved: %s has a twin in another case here. Rename one, then save.", base_name(p));
            return 0;
        }
    }
    if (b->path[0] && same_file_exact(p, b->path) && buf_changed_on_disk(b)) {
        static const char *const rk[] = { "~R~eload", "~K~eep mine" };
        char q[DE_PATH + 120];
        int a;
        snprintf(q, sizeof q, "%s changed on disk since DE read it. Reload it and lose your changes, "
                 "or keep yours and replace it?", base_name(b->path));
        a = msg_box("Changed on disk", q, rk, 2, 0);
        if (a == 0 && reload_file(b) == 0)
            ed_message(0, "Reloaded %s.", base_name(b->path));
        if (a != 1)
            return 0;
    }
    if (opt_trim)
        trim_ends(b);
    changed = buf_modified(b);
    if ((r = rec_before_save(b, p, copy, sizeof copy)) != 0) {   /* (W1: the text safe before the file is touched) */
        if (r == -2)
            ed_message(1, "No free name for %s's recovery copy: answer or remove NAME.EX~ to .E9~. Not saved.", base_name(p));
        else
            ed_message(1, "Couldn't write %s's recovery copy first (disk full?): %s is not touched.", base_name(p), base_name(p));
        return 0;
    }
    r = buf_save(b, p);
    disk_changed();
    sym_saved(p);
    if (eq_nocase(base_name(p), "project.ini") || eq_nocase(base_name(p), "BUILD.BAT"))
        proj_forget();          /* (what proj_find read is out of date) */
    hint_saved(b);              /* a signature in it may have changed */
    if (r == 0) {
        rec_saved(b);               /* saved: its recovery copy goes */
        project_label(b);
        if (opt_suggest) sug_headers(b);
        proj_saved(b);              /* its project's next Ctrl-F9 builds first */
        if (changed)
            msgs_saved(b);          /* the build's marks of it fade */
        marks_attach(b);            /* (its marks follow a new name) */
        ed_message(0, "Saved %s (%d line%s).", base_name(p), b->n, b->n == 1 ? "" : "s");
        return 1;
    }
    rec_save_failed(b);         /* (the copy stays, whatever comes: it may be the only whole text) */
    if (opt_recover)
        ed_message(1, "Couldn't write %s: the text is in %s, offered when it is opened.", base_name(p), copy);
    else
        ed_message(1, "Couldn't write %s: the text is in %s: open it as a file.", base_name(p), copy);
    return 0;
}

/* Every changed file that has a name; returns how many couldn't be. */
int ed_save_all(void)
{
    int i, bad = 0, was = cur;
    for (i = 0; i < nfiles; i++)
        if (buf_modified(files[i]) && files[i]->path[0]) {
            cur = i;
            if (!save_file(i, 0))
                bad++;
        }
    cur = was;
    return bad;
}

/* Changes not saved: ask. Returns 0 to stop what was being done. */
static int ask_save(int i)
{
    static const char *const ync[] = { "~Y~es", "~N~o", "Cancel" };
    char q[DE_PATH + 40];
    int a;
    if (!buf_modified(files[i]))
        return 1;
    cur = i;
    sprintf(q, "Save the changes to %s?", files[i]->path[0] ? base_name(files[i]->path) : "this new file");
    a = msg_box("Save", q, ync, 3, 0);
    if (a == 0)
        return save_file(i, 0);
    return a == 1;
}

static void close_file(int i)
{
    if (!ask_save(i))
        return;
    rec_closing(files[i], buf_modified(files[i]));
    buf_free(files[i]);
    memmove(&files[i], &files[i + 1], (nfiles - i - 1) * sizeof files[0]);
    nfiles--;
    if (cur >= nfiles)
        cur = nfiles - 1;
    if (nfiles == 0)
        ed_new();
}

/* ---- moving ------------------------------------------------------------------ */

static int char_class(int c)
{
    if (c == ' ' || c == '\t')
        return 0;
    return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 128 ? 1 : 2;
}

static int word_left_of(const Line *L, int c)
{
    int k;
    while (c > 0 && char_class(L->s[c - 1]) == 0)
        c--;
    if (c > 0) {
        k = char_class(L->s[c - 1]);
        while (c > 0 && char_class(L->s[c - 1]) == k)
            c--;
    }
    return c;
}

static int word_right_of(const Line *L, int c)
{
    int k;
    if (c < L->len) {
        k = char_class(L->s[c]);
        while (c < L->len && char_class(L->s[c]) == k)
            c++;
    }
    while (c < L->len && char_class(L->s[c]) == 0)
        c++;
    return c;
}

static int move(Buffer *b, int k)
{
    int base = KBASE(k), ctrl = k & KM_CTRL, shift = k & KM_SHIFT, th = TH();
    Line *L;
    if (base < DK_UP || base > DK_PGDN)
        return 0;
    if (ctrl && !shift && (base == DK_UP || base == DK_DOWN)) {
        /* Ctrl+Up/Down scroll, leaving the cursor where it is if it can. */
        b->top += base == DK_UP ? -1 : 1;
        if (b->top > b->n - 1) b->top = b->n - 1;
        if (b->top < 0) b->top = 0;
        if (b->cy < b->top) b->cy = b->top;
        if (b->cy >= b->top + th) b->cy = b->top + th - 1;
        b->cx = c_of(&b->ln[b->cy], b->want);
        return 1;
    }
    if (shift) {
        if (!b->sel) {
            b->sel = 1;
            b->sy = b->cy;
            b->sx = b->cx;
        }
    } else if (b->sel) {
        int l1, c1, l2, c2;
        if (has_sel(b) && !ctrl && (base == DK_LEFT || base == DK_RIGHT)) {
            sel_range(b, &l1, &c1, &l2, &c2);
            b->cy = base == DK_LEFT ? l1 : l2;
            b->cx = base == DK_LEFT ? c1 : c2;
            b->sel = 0;
            b->want = x_of(&b->ln[b->cy], b->cx);
            return 1;
        }
        b->sel = 0;
    }
    L = &b->ln[b->cy];
    switch (base) {
    case DK_LEFT:
        if (ctrl && b->cx > 0)
            b->cx = word_left_of(L, b->cx);
        else if (b->cx > 0)
            b->cx--;
        else if (b->cy > 0) {
            b->cy--;
            b->cx = b->ln[b->cy].len;
        }
        b->want = x_of(&b->ln[b->cy], b->cx);
        break;
    case DK_RIGHT:
        if (ctrl && b->cx < L->len)
            b->cx = word_right_of(L, b->cx);
        else if (b->cx < L->len)
            b->cx++;
        else if (b->cy < b->n - 1) {
            b->cy++;
            b->cx = 0;
        }
        b->want = x_of(&b->ln[b->cy], b->cx);
        break;
    case DK_UP:
    case DK_DOWN:
        if (base == DK_UP && b->cy > 0)
            b->cy--;
        else if (base == DK_DOWN && b->cy < b->n - 1)
            b->cy++;
        b->cx = c_of(&b->ln[b->cy], b->want);
        break;
    case DK_PGUP:
    case DK_PGDN:
        if (ctrl) {
            b->cy = base == DK_PGUP ? 0 : b->n - 1;
            b->cx = base == DK_PGUP ? 0 : b->ln[b->cy].len;
            b->want = x_of(&b->ln[b->cy], b->cx);
            break;
        }
        b->cy += base == DK_PGUP ? -(th - 1) : th - 1;
        b->top += base == DK_PGUP ? -(th - 1) : th - 1;
        if (b->cy < 0) b->cy = 0;
        if (b->cy > b->n - 1) b->cy = b->n - 1;
        if (b->top > b->n - th) b->top = b->n - th;
        if (b->top < 0) b->top = 0;
        b->cx = c_of(&b->ln[b->cy], b->want);
        break;
    case DK_HOME:
        if (ctrl) {
            b->cy = 0;
            b->cx = 0;
        } else {
            int ind = indent_of(L);
            b->cx = b->cx == ind ? 0 : ind;     /* the text first, then column 1 */
        }
        b->want = x_of(&b->ln[b->cy], b->cx);
        break;
    case DK_END:
        if (ctrl)
            b->cy = b->n - 1;
        b->cx = b->ln[b->cy].len;
        b->want = x_of(&b->ln[b->cy], b->cx);
        break;
    }
    return 1;
}

/* ---- editing -------------------------------------------------------------- */

/* Make needs a tab to start a recipe line, whatever the option says. */
static int tabs_only(const Buffer *b)
{
    return !opt_spaces || b->lang == L_MAKE;
}

static int indent_unit(const Buffer *b, char *out)
{
    if (tabs_only(b)) {
        out[0] = '\t';
        return 1;
    }
    memset(out, ' ', opt_indent);
    return opt_indent;
}

static int ends_block(const Buffer *b, const Line *L, int upto)
{
    int j = upto - 1;
    while (j >= 0 && (L->s[j] == ' ' || L->s[j] == '\t'))
        j--;
    if (j < 0)
        return 0;
    if (L->s[j] == '{' && (lang_family(b->lang) == L_C || b->lang == L_MAKE))
        return 1;
    if (b->lang == L_PASCAL && j >= 4) {
        const char *w = L->s + j - 4;
        if (tolower((unsigned char)w[0]) == 'b' && tolower((unsigned char)w[1]) == 'e' && tolower((unsigned char)w[2]) == 'g'
            && tolower((unsigned char)w[3]) == 'i' && tolower((unsigned char)w[4]) == 'n' && (j == 4 || !isalnum((unsigned char)w[-1])))
            return 1;
    }
    return 0;
}

static void type_char(Buffer *b, int ch)
{
    char c = (char)ch;
    Line *L;
    edit_begin(b, 1);
    delete_sel(b);
    L = &b->ln[b->cy];
    if (ch == ' ' && b->cx > 0 && L->s[b->cx - 1] != ' ')
        buf_group(b);            /* a word at a time */
    /* A closing brace on a line of its own steps back one level. */
    if (ch == '}' && opt_auto && lang_family(b->lang) == L_C && b->cx > 0 && indent_of(L) >= b->cx) {
        int rm = 0;
        if (L->s[b->cx - 1] == '\t')
            rm = 1;
        else
            while (rm < opt_indent && b->cx - rm > 0 && L->s[b->cx - rm - 1] == ' ')
                rm++;
        if (rm)
            buf_delete(b, b->cy, b->cx - rm, b->cy, b->cx);
        L = &b->ln[b->cy];
    }
    if (overwrite && b->cx < L->len)
        buf_delete(b, b->cy, b->cx, b->cy, b->cx + 1);
    buf_insert(b, b->cy, b->cx, &c, 1);
    edit_end(b);
    if (is_word_char(b->lang, ch))
        sug_want(b);
}

static void newline(Buffer *b)
{
    char ind[300];
    int n = 0, i;
    Line *L;
    edit_begin(b, 0);
    delete_sel(b);
    L = &b->ln[b->cy];
    ind[n++] = '\n';
    if (opt_auto) {
        for (i = 0; i < L->len && i < b->cx && (L->s[i] == ' ' || L->s[i] == '\t') && n < 200; i++)
            ind[n++] = L->s[i];
        if (ends_block(b, L, b->cx))
            n += indent_unit(b, ind + n);
    }
    /* Spaces before the cursor on an empty line were only indentation. */
    if (opt_auto && b->cx > 0 && indent_of(L) >= L->len && b->cx == L->len)
        buf_delete(b, b->cy, 0, b->cy, b->cx);
    buf_insert(b, b->cy, b->cx, ind, n);
    edit_end(b);
}

static void indent_lines(Buffer *b, int back)
{
    int l1, l2, l, had = has_sel(b), delta = 0, keepx = b->cx;
    char unit[16];
    int un = indent_unit(b, unit);
    sel_lines(b, &l1, &l2);
    edit_begin(b, 0);
    for (l = l1; l <= l2; l++) {
        Line *L = &b->ln[l];
        if (!back) {
            if (L->len == 0)
                continue;
            buf_insert(b, l, 0, unit, un);
            delta = un;
        } else {
            int rm = 0;
            if (L->len && L->s[0] == '\t')
                rm = 1;
            else
                while (rm < opt_indent && rm < L->len && L->s[rm] == ' ')
                    rm++;
            if (rm)
                buf_delete(b, l, 0, l, rm);
            delta = -rm;
        }
    }
    if (had) {
        b->sel = 1;
        b->sy = l1;
        b->sx = 0;
        b->cy = l2;
        b->cx = b->ln[l2].len;
    } else {
        b->cy = l1;
        b->cx = keepx + delta;
        if (b->cx < 0) b->cx = 0;
    }
    edit_end(b);
}

static void tab(Buffer *b)
{
    char sp[16];
    int n;
    if (has_sel(b) && b->sy != b->cy) {
        indent_lines(b, 0);
        return;
    }
    edit_begin(b, 0);
    delete_sel(b);
    if (!tabs_only(b)) {
        n = opt_indent - x_of(&b->ln[b->cy], b->cx) % opt_indent;
        memset(sp, ' ', n);
    } else {
        sp[0] = '\t';
        n = 1;
    }
    buf_insert(b, b->cy, b->cx, sp, n);
    edit_end(b);
}

static void backspace(Buffer *b, int word)
{
    Line *L = &b->ln[b->cy];
    edit_begin(b, word ? 0 : 2);
    if (delete_sel(b)) {
        edit_end(b);
        return;
    }
    if (b->cx == 0) {
        if (b->cy > 0)
            buf_delete(b, b->cy - 1, b->ln[b->cy - 1].len, b->cy, 0);
    } else if (word) {
        buf_delete(b, b->cy, word_left_of(L, b->cx), b->cy, b->cx);
    } else if (opt_spaces && indent_of(L) >= b->cx && L->s[b->cx - 1] == ' ') {
        /* In the indentation: back to the previous indent stop. */
        int x = x_of(L, b->cx), target = (x - 1) / opt_indent * opt_indent, rm = 0;
        while (rm < x - target && b->cx - rm > 0 && L->s[b->cx - rm - 1] == ' ')
            rm++;
        buf_delete(b, b->cy, b->cx - rm, b->cy, b->cx);
    } else
        buf_delete(b, b->cy, b->cx - 1, b->cy, b->cx);
    edit_end(b);
    if (!word)
        sug_want(b);
}

static void delete_key(Buffer *b, int word)
{
    Line *L = &b->ln[b->cy];
    edit_begin(b, word ? 0 : 3);
    if (delete_sel(b)) {
        edit_end(b);
        return;
    }
    if (b->cx >= L->len) {
        if (b->cy < b->n - 1)
            buf_delete(b, b->cy, L->len, b->cy + 1, 0);
    } else if (word)
        buf_delete(b, b->cy, b->cx, b->cy, word_right_of(L, b->cx));
    else
        buf_delete(b, b->cy, b->cx, b->cy, b->cx + 1);
    edit_end(b);
}

/* A suggestion taken: the word before the cursor becomes w. */
void ed_put_word(int start, const char *w)
{
    Buffer *b = B;
    edit_begin(b, 0);
    b->sel = 0;
    buf_delete(b, b->cy, start, b->cy, b->cx);
    buf_insert(b, b->cy, start, w, (int)strlen(w));
    edit_end(b);
    follow(b);
}

/* ---- the clipboard and whole lines ------------------------------------------ */

static void set_clip(char *t, int n, int lines)
{
    free(clip);
    clip = t;
    clip_n = n;
    clip_lines = lines;
}

/* Lines l1..l2 as text, each with its line break. */
static char *lines_text(const Buffer *b, int l1, int l2, int *n)
{
    int m;
    char *t = buf_text(b, l1, 0, l2, b->ln[l2].len, &m);
    t = xrealloc(t, m + 2);
    t[m++] = '\n';
    t[m] = 0;
    *n = m;
    return t;
}

static void copy(Buffer *b)
{
    int l1, c1, l2, c2, n;
    char *t;
    if (has_sel(b)) {
        sel_range(b, &l1, &c1, &l2, &c2);
        t = buf_text(b, l1, c1, l2, c2, &n);
        set_clip(t, n, 0);
        ed_message(0, "Copied %d character%s.", n, n == 1 ? "" : "s");
    } else {
        t = lines_text(b, b->cy, b->cy, &n);
        set_clip(t, n, 1);
        ed_message(0, "Copied the line.");
    }
}

static void delete_lines(Buffer *b, int l1, int l2)
{
    if (l2 < b->n - 1)
        buf_delete(b, l1, 0, l2 + 1, 0);
    else if (l1 > 0)
        buf_delete(b, l1 - 1, b->ln[l1 - 1].len, l2, b->ln[l2].len);
    else
        buf_delete(b, l1, 0, l2, b->ln[l2].len);
    if (b->cy > b->n - 1)
        b->cy = b->n - 1;
    b->cx = indent_of(&b->ln[b->cy]);
}

static void cut_line(Buffer *b)
{
    int l1, l2, n;
    char *t;
    sel_lines(b, &l1, &l2);
    t = lines_text(b, l1, l2, &n);
    if (prev_chain && clip && clip_lines) {
        clip = xrealloc(clip, clip_n + n + 1);
        memcpy(clip + clip_n, t, n + 1);
        clip_n += n;
        free(t);
    } else
        set_clip(t, n, 1);
    edit_begin(b, 0);
    b->sel = 0;
    delete_lines(b, l1, l2);
    b->cy = l1 < b->n ? l1 : b->n - 1;
    b->cx = indent_of(&b->ln[b->cy]);
    edit_end(b);
    cut_chain = 1;
}

static void paste(Buffer *b)
{
    int keep = b->cx;
    if (!clip) {
        ed_message(1, "Nothing to paste: copy something first (Ctrl-C).");
        return;
    }
    edit_begin(b, 0);
    delete_sel(b);
    if (clip_lines) {
        /* Whole lines go in above the cursor's line. */
        buf_insert(b, b->cy, 0, clip, clip_n);
        b->cx = keep;
    } else
        buf_insert(b, b->cy, b->cx, clip, clip_n);
    edit_end(b);
}

static void duplicate(Buffer *b)
{
    int l1, l2, n, keep = b->cx;
    char *t;
    sel_lines(b, &l1, &l2);
    t = lines_text(b, l1, l2, &n);
    edit_begin(b, 0);
    if (l2 < b->n - 1)
        buf_insert(b, l2 + 1, 0, t, n);
    else {
        memmove(t + 1, t, n - 1);
        t[0] = '\n';
        buf_insert(b, l2, b->ln[l2].len, t, n);
    }
    free(t);
    b->sel = 0;
    b->cy = l2 + 1 + (b->cy - l1);
    b->cx = keep;
    edit_end(b);
}

static void move_lines(Buffer *b, int dir)
{
    int l1, l2, from, to, n1, n2;
    char *block, *other, *t;
    sel_lines(b, &l1, &l2);
    if ((dir < 0 && l1 == 0) || (dir > 0 && l2 >= b->n - 1))
        return;
    from = dir < 0 ? l1 - 1 : l1;
    to = dir < 0 ? l2 : l2 + 1;
    block = buf_text(b, l1, 0, l2, b->ln[l2].len, &n1);
    other = buf_text(b, dir < 0 ? l1 - 1 : l2 + 1, 0, dir < 0 ? l1 - 1 : l2 + 1, b->ln[dir < 0 ? l1 - 1 : l2 + 1].len, &n2);
    t = xrealloc(NULL, n1 + n2 + 2);
    memcpy(t, dir < 0 ? block : other, dir < 0 ? n1 : n2);
    t[dir < 0 ? n1 : n2] = '\n';
    memcpy(t + (dir < 0 ? n1 : n2) + 1, dir < 0 ? other : block, dir < 0 ? n2 : n1);
    {
        int sel = b->sel, sy = b->sy, sx = b->sx, cy = b->cy, cx = b->cx;
        int moved[64], nm = 0, i;
        const Change *dc;
        edit_begin(b, 0);
        buf_delete(b, from, 0, to, b->ln[to].len);
        buf_insert(b, from, 0, t, n1 + n2 + 1);
        /* The lines' marks went with the deletion (its record has them): they
         * come back on the lines' new places, the block's by dir, the
         * neighbour's to the other end. Undo and redo then do the rest. */
        dc = &b->ch[b->nch - 2];
        for (i = 0; i < dc->nmk && nm < 64; i++) {
            int o = dc->mk[i] / 4, k = dc->mk[i] % 4, last = to - from;
            if (dir < 0)
                o = o == 0 ? last : o - 1;
            else
                o = o == last ? 0 : o + 1;
            moved[nm++] = o * 4 + k;
        }
        marks_put_back(b, from, moved, nm);
        b->sel = sel;
        b->sy = sy + dir;
        b->sx = sx;
        b->cy = cy + dir;
        b->cx = cx;
        edit_end(b);
    }
    free(block);
    free(other);
    free(t);
}

static int starts_with(const char *s, int n, const char *p, int nocase)
{
    int i;
    for (i = 0; p[i]; i++) {
        if (i >= n)
            return 0;
        if (nocase ? tolower((unsigned char)s[i]) != tolower((unsigned char)p[i]) : s[i] != p[i])
            return 0;
    }
    return 1;
}

static void toggle_comment(Buffer *b)
{
    const char *p = lang_comment(b->lang);
    int l1, l2, l, plen, all = 1, any = 0, minind = 1 << 30, cx = b->cx, sel = has_sel(b);
    int nocase = b->lang == L_BATCH;
    if (!p) {
        ed_message(1, "DE doesn't know how comments look in this kind of file.");
        return;
    }
    plen = (int)strlen(p);
    sel_lines(b, &l1, &l2);
    for (l = l1; l <= l2; l++) {
        Line *L = &b->ln[l];
        int ind = indent_of(L);
        if (ind == L->len)
            continue;
        any = 1;
        if (!starts_with(L->s + ind, L->len - ind, p, nocase))
            all = 0;
        if (ind < minind)
            minind = ind;
    }
    if (!any)
        return;
    edit_begin(b, 0);
    for (l = l1; l <= l2; l++) {
        Line *L = &b->ln[l];
        int ind = indent_of(L);
        if (ind == L->len)
            continue;
        if (all) {
            int n = plen + (ind + plen < L->len && L->s[ind + plen] == ' ');
            buf_delete(b, l, ind, l, ind + n);
        } else {
            char t[8];
            sprintf(t, "%s ", p);
            buf_insert(b, l, minind, t, plen + 1);
        }
    }
    b->cy = l2;
    if (sel) {
        b->sel = 1;
        b->sy = l1;
        b->sx = 0;
        b->cx = b->ln[l2].len;
    } else {
        b->cy = l1;
        b->cx = cx;
    }
    edit_end(b);
}

/* ---- find and replace ------------------------------------------------------- */

/* Does it have a capital? Then a search's case counts. Find in files too. */
int has_upper(const char *s)
{
    for (; *s; s++)
        if (isupper((unsigned char)*s))
            return 1;
    return 0;
}

static int match_at(const Buffer *b, const Line *L, int i, const char *nd, int nn, int cs)
{
    int k;
    if (i + nn > L->len)
        return 0;
    /* Whole words: not inside a longer one. Only an edge of the text that
     * is a letter, digit or _ is tested: -> is found in p->q. */
    if (find_whole && ((i > 0 && is_word_char(b->lang, (unsigned char)nd[0]) && is_word_char(b->lang, (unsigned char)L->s[i - 1]))
                       || (i + nn < L->len && is_word_char(b->lang, (unsigned char)nd[nn - 1])
                           && is_word_char(b->lang, (unsigned char)L->s[i + nn]))))
        return 0;
    for (k = 0; k < nn; k++) {
        int a = (unsigned char)L->s[i + k], c = (unsigned char)nd[k];
        if (cs ? a != c : tolower(a) != tolower(c))
            return 0;
    }
    return 1;
}

/* Find nd from (l, c): forward, or backward from before it. Lower-case text
 * matches either case; any capital makes the case matter. */
static int find(const Buffer *b, const char *nd, int forward, int wrap, int l, int c, int *fl, int *fc, int *wrapped)
{
    int nn = (int)strlen(nd), cs = has_upper(nd), k, i;
    *wrapped = 0;
    if (!nn)
        return 0;
    for (k = 0; k <= b->n; k++) {
        int line = forward ? l + k : l - k;
        const Line *L;
        if (line >= b->n || line < 0) {
            if (!wrap)
                return 0;
            line = forward ? line - b->n : line + b->n;
            *wrapped = 1;
        }
        L = &b->ln[line];
        if (forward) {
            for (i = k == 0 ? c : 0; i + nn <= L->len; i++)
                if (match_at(b, L, i, nd, nn, cs)) {
                    *fl = line;
                    *fc = i;
                    return 1;
                }
        } else {
            for (i = (k == 0 ? c : L->len) - 1; i >= 0; i--)
                if (match_at(b, L, i, nd, nn, cs)) {
                    *fl = line;
                    *fc = i;
                    return 1;
                }
        }
    }
    return 0;
}

static void select_found(Buffer *b, int l, int c, int n)
{
    b->sel = 1;
    b->sy = l;
    b->sx = c;
    b->cy = l;
    b->cx = c + n;
    b->want = x_of(&b->ln[l], b->cx);
    if (b->cy < b->top || b->cy >= b->top + TH())
        center(b);
}

static void find_again(Buffer *b, int forward)
{
    int l1, c1, l2, c2, fl, fc, wrapped;
    if (!find_text[0]) {
        ed_command(C_FIND);
        return;
    }
    if (has_sel(b))
        sel_range(b, &l1, &c1, &l2, &c2);
    else {
        l1 = l2 = b->cy;
        c1 = c2 = b->cx;
    }
    if (find(b, find_text, forward, 1, forward ? l2 : l1, forward ? c2 : c1, &fl, &fc, &wrapped)) {
        select_found(b, fl, fc, (int)strlen(find_text));
        if (wrapped)
            ed_message(0, forward ? "Found it after going back to the top." : "Found it after going round from the end.");
    } else
        ed_message(1, "Not found: %s", find_text);
}

/* What's selected on one line, as a starting point for Find. */
static void selection_word(Buffer *b, char *out, int size)
{
    int l1, c1, l2, c2, n;
    if (has_sel(b)) {
        sel_range(b, &l1, &c1, &l2, &c2);
        if (l1 == l2 && c2 - c1 < size) {
            n = c2 - c1;
            memcpy(out, b->ln[l1].s + c1, n);
            out[n] = 0;
        }
    }
}

static void find_cmd(Buffer *b)
{
    char t[128];
    strcpy(t, find_text);
    selection_word(b, t, sizeof t);
    if (!input_check("Find", "Text to find (lower case finds any case)", t, sizeof t, "~W~hole words", &find_whole) || !t[0])
        return;
    strcpy(find_text, t);
    if (has_sel(b)) {               /* find from where the selection starts */
        int l1, c1, l2, c2;
        sel_range(b, &l1, &c1, &l2, &c2);
        b->sel = 0;
        b->cy = l1;
        b->cx = c1;
    }
    find_again(b, 1);
}

static void replace_cmd(Buffer *b)
{
    static const char *const ask[] = { "~Y~es", "~N~o", "~A~ll", "Stop" };
    char t[128];
    int l, c, fl, fc, wrapped, nn, rn, all = 0, count = 0, l0, c0, round = 0, after = 0, seen = 0;
    strcpy(t, find_text);
    selection_word(b, t, sizeof t);
    if (!input_check("Replace", "Text to find (lower case finds any case)", t, sizeof t, "~W~hole words", &find_whole) || !t[0])
        return;
    strcpy(find_text, t);
    if (!input_box("Replace", "Replace it with", repl_text, sizeof repl_text))
        return;
    nn = (int)strlen(find_text);
    rn = (int)strlen(repl_text);
    if (has_sel(b)) {
        int l2, c2;
        sel_range(b, &l, &c, &l2, &c2);
    } else {
        l = b->cy;
        c = b->cx;
    }
    /* From the cursor to the end, then round from the top to where it
     * started, as Find goes: (l0, c0) moves as replacements before it on
     * its line change the line's length. */
    l0 = l;
    c0 = c;
    edit_begin(b, 0);
    while (find(b, find_text, 1, 1, l, c, &fl, &fc, &wrapped)) {
        if (wrapped)
            round = 1;
        if (round && (fl > l0 || (fl == l0 && fc + nn > c0)))
            break;                     /* round to where it started */
        seen = 1;
        if (!all) {
            int a;
            select_found(b, fl, fc, nn);
            follow(b);
            a = msg_box("Replace", "Replace this one?", ask, 4, b->cy - b->top < TH() / 2 ? 2 : 1);
            if (a == 3 || a < 0)
                break;
            if (a == 1) {
                l = fl;
                c = fc + nn;
                continue;
            }
            if (a == 2)
                all = 1;
        }
        buf_delete(b, fl, fc, fl, fc + nn);
        buf_insert(b, fl, fc, repl_text, rn);
        count++;
        if (round) {
            after++;
            if (fl == l0)
                c0 += rn - nn;         /* (before the start, on its line) */
        }
        l = fl;
        c = fc + rn;
    }
    b->sel = 0;
    edit_end(b);
    if (!count && !seen)
        ed_message(1, "Not found: %s", find_text);
    else if (after)
        ed_message(0, "%d replaced, %d of them after going round to the top. Ctrl-Z takes them all back.", count, after);
    else
        ed_message(0, "%d replaced. Ctrl-Z takes %s back.", count, count == 1 ? "it" : "them all");
}

/* The bracket that pairs with the one at (l, c), up to `most` lines away. */
static int bracket_match(const Buffer *b, int l, int c, int most, int *ml, int *mc)
{
    static const char pairs[] = "()[]{}";
    const char *p;
    int depth = 0, dir, lines = 0;
    char open, close;
    if (c >= b->ln[l].len || !b->ln[l].s[c] || !(p = strchr(pairs, b->ln[l].s[c])))
        return 0;
    open = p[0];
    if ((p - pairs) % 2 == 0) {
        close = p[1];
        dir = 1;
    } else {
        close = p[-1];
        dir = -1;
    }
    for (;;) {
        const Line *L = &b->ln[l];
        for (; c >= 0 && c < L->len; c += dir) {
            if (L->s[c] == open)
                depth++;
            else if (L->s[c] == close && --depth == 0) {
                *ml = l;
                *mc = c;
                return 1;
            }
        }
        if (++lines > most)
            return 0;
        l += dir;
        if (l < 0 || l >= b->n)
            return 0;
        c = dir > 0 ? 0 : b->ln[l].len - 1;
    }
}

static int cursor_bracket(const Buffer *b, int most, int *bl, int *bc, int *ml, int *mc)
{
    if (bracket_match(b, b->cy, b->cx, most, ml, mc)) {
        *bl = b->cy;
        *bc = b->cx;
        return 1;
    }
    if (b->cx > 0 && bracket_match(b, b->cy, b->cx - 1, most, ml, mc)) {
        *bl = b->cy;
        *bc = b->cx - 1;
        return 1;
    }
    return 0;
}

/* ---- commands ---------------------------------------------------------------- */

void ed_command(int cmd)
{
    Buffer *b = B;
    int i;
    char t[DE_PATH];
    if (dbg_refuses(cmd)) return;
    if (cmd == C_SAVE || cmd == C_SAVEAS || cmd == C_BUILD || cmd == C_REBUILD || cmd == C_RUN || cmd == C_DBG)
        fp_changed();                   /* files may come of it: the Files panel reads the folder again */
    switch (cmd) {
    case C_NONE: return;
    case C_NEW: {
        Buffer *was = b;
        ed_new();
        if (was->path[0] && B != was) {
            B->lang = was->lang;            /* a new file in a C project is C, with its line ends */
            B->crlf = was->crlf;
        }
        break;
    }
    case C_OPEN:
        if (open_box(t))
            ed_open(t, 0);
        break;
    case C_SAVE: save_file(cur, 0); break;
    case C_SAVEAS: save_file(cur, 1); break;
    case C_SAVEALL:
        for (i = 0; i < nfiles; i++)
            if (buf_modified(files[i]) && !save_file(i, 0))
                break;
        session_save();         /* so a crash loses little */
        break;
    case C_CLOSE: close_file(cur); break;
    case C_EXIT:
    case C_EXITDOS:
        to_dos = 0;
        for (i = 0; i < nfiles; i++)
            if (!ask_save(i))
                return;
        for (i = 0; i < nfiles; i++)
            rec_closing(files[i], buf_modified(files[i]));   /* saved, or let go */
        running = 0;
        exit_code = cmd == C_EXIT && ed_from_dosdev() ? 100 : 0;
        to_dos = cmd == C_EXITDOS && ed_from_dosdev();
        return;
    case C_UNDO:
        if (!buf_undo(b))
            ed_message(1, "Nothing to undo.");
        break;
    case C_REDO:
        if (!buf_redo(b))
            ed_message(1, "Nothing to redo.");
        break;
    case C_CUT:
        if (has_sel(b)) {
            copy(b);
            edit_begin(b, 0);
            delete_sel(b);
            edit_end(b);
        } else
            cut_line(b);
        break;
    case C_COPY: copy(b); break;
    case C_PASTE: paste(b); break;
    case C_SELALL:
        b->sel = 1;
        b->sy = 0;
        b->sx = 0;
        b->cy = b->n - 1;
        b->cx = b->ln[b->cy].len;
        break;
    case C_CUTLINE: cut_line(b); break;
    case C_DUPLINE: duplicate(b); break;
    case C_LINEUP: move_lines(b, -1); break;
    case C_LINEDOWN: move_lines(b, 1); break;
    case C_COMMENT: toggle_comment(b); break;
    case C_INDENT: indent_lines(b, 0); break;
    case C_UNINDENT: indent_lines(b, 1); break;
    case C_FIND: find_cmd(b); break;
    case C_FINDNEXT: find_again(b, 1); break;
    case C_FINDPREV: find_again(b, 0); break;
    case C_REPLACE: replace_cmd(b); break;
    case C_GOTO:
        sprintf(t, "%d", b->cy + 1);
        if (input_box("Go to line", "Line number", t, 12) && atoi(t) > 0)
            ed_goto_line(atoi(t));
        break;
    case C_MATCH: {
        int bl, bc, ml, mc;
        if (cursor_bracket(b, 2000, &bl, &bc, &ml, &mc)) {
            b->sel = 0;
            b->cy = ml;
            b->cx = mc;
            b->want = x_of(&b->ln[ml], mc);
        } else
            ed_message(1, "The cursor isn't at a bracket that has a pair.");
        break;
    }
    case C_NEXT: cur = (cur + 1) % nfiles; break;
    case C_PREV: cur = (cur + nfiles - 1) % nfiles; break;
    case C_NUMBERS: opt_numbers = !opt_numbers; break;
    case C_SPACES: opt_spaces = !opt_spaces; break;
    case C_INDENTSIZE: opt_indent = opt_indent == 2 ? 4 : opt_indent == 4 ? 8 : 2; break;
    case C_TABSIZE: opt_tab = opt_tab == 8 ? 4 : 8; break;
    case C_AUTO: opt_auto = !opt_auto; break;
    case C_THEME: theme_set((theme + 1) % NTHEMES); break;
    case C_SCREENSIZE: size_box(); follow(b); break;
    case C_SPLIT: view_split(); break;
    case C_FILES: fp_toggle(); break;
    case C_LESSON: lp_toggle(); break;
    case C_LESSONFULL: lp_flip(); break;
    case C_STEPNEXT: lp_step(1); break;
    case C_STEPBACK: lp_step(-1); break;
    case C_BREAK:
        ed_message(0, mark_toggle(b, b->cy, MK_BREAK) ? "A breakpoint at line %d: Project > Debug stops there."
                   : "The breakpoint at line %d is gone.", b->cy + 1);
        dbg_sync();
        break;
    case C_BOOKMARK:
        ed_message(0, mark_toggle(b, b->cy, MK_BOOK) ? "A bookmark at line %d: Shift-F2 and Alt-F2 go from one to the next."
                   : "The bookmark at line %d is gone.", b->cy + 1);
        break;
    case C_NEXTBM: case C_PREVBM: {
        int l = mark_next(b, b->cy, cmd == C_NEXTBM ? 1 : -1);
        if (l < 0)
            ed_message(0, "No bookmarks in this file: Ctrl-F2 sets one.");
        else {
            b->sel = 0;
            b->cy = l;
            b->cx = 0;
            center(b);
        }
        break;
    }
    case C_BREAKS: marks_list(MK_BREAK); break;
    case C_BOOKMARKS: marks_list(MK_BOOK); break;
    case C_HINTS: opt_hints = !opt_hints; break;
    case C_SESSION: opt_session = !opt_session; break;
    case C_TRIM: opt_trim = !opt_trim; break;
    case C_RECOVER: opt_recover = !opt_recover; break;
    case C_OVERTYPE: overwrite = !overwrite; break;
    case C_USES: opt_uses = !opt_uses; break;
    case C_GUIDE: opt_guide = opt_guide == 0 ? 72 : opt_guide == 72 ? 80 : opt_guide == 80 ? 100 : opt_guide == 100 ? 120 : 0; break;
    case C_WS: opt_ws = !opt_ws; break;
    case C_OTHERVIEW:
        if (split)
            view_other();
        else
            ed_message(0, "There is one view: Window > Split (Ctrl-\\) makes two.");
        break;
    case C_SAVEOPTS:
        if (config_save() == 0)
            ed_message(0, "Options saved in %s.", cfg_path);
        else
            ed_message(1, "Couldn't save the options in %s.", cfg_path);
        break;
    case C_HELP: help_manual(); break;
    case C_REFERENCE: help_reference(""); break;
    case C_LOOKUP: help_lookup(b); break;
    case C_COMPLETE: sug_popup(b); break;
    case C_SUGGEST: opt_suggest = !opt_suggest; break;
    case C_FASTKEYS: opt_fastkeys = !opt_fastkeys; plat_repeat(opt_fastkeys); break;
    case C_BUILD: proj_build(0); break;
    case C_REBUILD: proj_rebuild(); break;
    case C_RUN: proj_build(1); break;
    case C_DEBUG: proj_debug(); break;
    case C_BUILDFOR: proj_build_for_ask(); break;
    case C_DBG: if (dbg_active()) dbg_command(C_DBGGO); else proj_build(3); break;
    case C_DBGGO: case C_DBGOVER: case C_DBGINTO: case C_DBGOUT: case C_DBGCURSOR: case C_DBGSTOP: case C_DBGWATCH: case C_DBGSET:
        dbg_command(cmd);
        break;
    case C_USERSCREEN: plat_user_screen(); scr_sync(); break;
    case C_PROJECTFILE: proj_open(); break;
    case C_MESSAGES: msgs_list(); break;
    case C_NEXTMSG: msgs_next(1); break;
    case C_PREVMSG: msgs_next(-1); break;
    case C_COMMANDS: proj_commands(); break;
    case C_FINDFILES: find_in_files(); break;
    case C_SYMBOLS: sym_list(); break;
    case C_DEFINITION: sym_definition(); break;
    case C_BACK: ed_back(); break;
    case C_ABOUT: {
        static const char *const ok[] = { "OK" };
        msg_box("About DE", DE_NAME " " DE_VERSION "\n\nA colour text editor for DOS programmers, written in C and built with DOSDev's DJGPP.\n\nF1 lists every key.", ok, 1, 0);
        break;
    }
    default:
        if (cmd >= C_FILE1 && cmd < C_FILE1 + nfiles)
            cur = cmd - C_FILE1;
        break;
    }
    follow(B);
}

/* ---- keys ---------------------------------------------------------------------- */

static const struct { int key, cmd; } shortcuts[] = {
    { KM_CTRL | 'N', C_NEW }, { KM_CTRL | 'O', C_OPEN }, { DK_F2, C_SAVE }, { KM_CTRL | 'S', C_SAVE },
    { KM_CTRL | 'P', C_PROJECTFILE }, { KM_CTRL | 'W', C_CLOSE }, { KM_ALT | 'X', C_EXIT }, { KM_CTRL | 'Q', C_EXIT },
    { KM_CTRL | 'Z', C_UNDO }, { KM_CTRL | KM_SHIFT | 'Z', C_REDO }, { KM_CTRL | 'Y', C_REDO },
    { KM_CTRL | 'X', C_CUT }, { KM_SHIFT | DK_DEL, C_CUT }, { KM_CTRL | 'C', C_COPY }, { KM_CTRL | DK_INS, C_COPY },
    { KM_CTRL | 'V', C_PASTE }, { KM_SHIFT | DK_INS, C_PASTE }, { KM_CTRL | 'A', C_SELALL },
    { KM_CTRL | 'K', C_CUTLINE }, { KM_CTRL | 'D', C_DUPLINE }, { KM_ALT | DK_UP, C_LINEUP },
    { KM_ALT | DK_DOWN, C_LINEDOWN }, { KM_ALT | ';', C_COMMENT }, { KM_CTRL | 'F', C_FIND },
    { DK_F3, C_FINDNEXT }, { KM_SHIFT | DK_F3, C_FINDPREV }, { KM_CTRL | 'R', C_REPLACE },
    { KM_CTRL | 'G', C_GOTO }, { KM_CTRL | 'B', C_MATCH }, { DK_F6, C_NEXT }, { KM_CTRL | DK_TAB, C_NEXT },
    { KM_SHIFT | DK_F6, C_PREV }, { DK_F1, C_HELP }, { KM_SHIFT | DK_F1, C_REFERENCE },
    { KM_CTRL | DK_F1, C_LOOKUP }, { KM_CTRL | ' ', C_COMPLETE }, { KM_ALT | '/', C_COMPLETE },
    { DK_F9, C_BUILD }, { KM_SHIFT | DK_F9, C_REBUILD }, { KM_CTRL | DK_F9, C_RUN }, { KM_ALT | DK_F5, C_USERSCREEN }, { DK_F7, C_MESSAGES },
    { DK_F8, C_NEXTMSG }, { KM_SHIFT | DK_F8, C_PREVMSG }, { KM_CTRL | KM_SHIFT | 'F', C_FINDFILES },
    { KM_CTRL | 'L', C_SYMBOLS }, { DK_F12, C_DEFINITION }, { KM_ALT | DK_LEFT, C_BACK },
    { KM_CTRL | '\\', C_SPLIT }, { KM_ALT | DK_F6, C_OTHERVIEW }, { DK_F5, C_BREAK }, { KM_CTRL | DK_F2, C_BOOKMARK },
    { KM_SHIFT | DK_F2, C_NEXTBM }, { KM_ALT | DK_F2, C_PREVBM }, { KM_ALT | DK_F9, C_DBG }, { KM_CTRL | 'E', C_FILES },
    { DK_F4, C_LESSON }, { KM_ALT | 'L', C_LESSON }, { KM_SHIFT | DK_F4, C_LESSONFULL }, { KM_ALT | '.', C_STEPNEXT }, { KM_ALT | ',', C_STEPBACK }, { 0, 0 }
};

int ed_shortcut(int i, int *key)
{
    if (i < 0 || !shortcuts[i].key)
        return -1;
    *key = shortcuts[i].key;
    return shortcuts[i].cmd;
}

static int shortcut(int k)
{
    int i;
    for (i = 0; shortcuts[i].key; i++)
        if (shortcuts[i].key == k)
            return shortcuts[i].cmd;
    return C_NONE;
}

/* The status line's keys, where they are, for the mouse. */
static struct { int from, to, cmd; } hints[8];
static int nhints;

static void mouse_key(Buffer *b)
{
    int r = mouse.row, c = mouse.col, th = TH(), vx, vw, tx, i;
    if (lp_mouse())
        return;                          /* in the lesson */
    if (fp_mouse())
        return;                          /* in the Files panel */
    if (mouse.event == M_WHEEL) {
        int lines = 3 * mouse.wheel;     /* three lines a step, as most programs scroll */
        if (view_wheel(c, lines))
            return;                      /* the other view's */
        /* Only the view moves: the cursor and the selection stay on their
         * text, out of sight if so, and the next key that moves the cursor
         * or types brings the view back to it (follow). */
        b->top += lines;
        if (b->top > b->n - 1) b->top = b->n - 1;
        if (b->top < 0) b->top = 0;
        return;
    }
    if (mouse.event == M_PRESS && view_hit(r, c))
        b = B;                           /* a press in the other view: it is the active one now */
    vx = view_x();
    vw = view_w();
    tx = vx + 1 + gutter(b);
    if (mouse.event == M_PRESS) {
        dragging = 0;
        if (r == 0) {
            int m = menu_at(c);
            if (m >= 0)
                ed_command(menu_run(m));
            return;
        }
        if (r == SR - 1) {
            for (i = 0; i < nhints; i++)
                if (c >= hints[i].from && c < hints[i].to)
                    ed_command(hints[i].cmd == C_NONE ? menu_run(0) : hints[i].cmd);
            return;
        }
        if (c == vx + vw - 1 && r >= TY && r < TY + th) {
            if (r == TY)
                move(b, DK_UP);
            else if (r == TY + th - 1)
                move(b, DK_DOWN);
            else {                       /* the view goes where the mark would be there */
                int last = b->n - th;
                b->sel = 0;
                b->top = last > 0 ? (r - TY - 1) * last / (th - 3 > 0 ? th - 3 : 1) : 0;
                if (b->top > last) b->top = last;
                if (b->top < 0) b->top = 0;
                b->cy = b->top + th / 2;
                if (b->cy > b->n - 1) b->cy = b->n - 1;
                b->cx = 0;
            }
            follow(b);
            return;
        }
        if (r >= TY && r < TY + th && c > vx && c < vx + vw - 1) {
            int l = b->top + r - TY, x = b->left + (c >= tx ? c - tx : 0);
            if (l >= b->n)
                l = b->n - 1;
            if (plat_shift()) {
                if (!b->sel) {
                    b->sel = 1;
                    b->sy = b->cy;
                    b->sx = b->cx;
                }
            } else {
                b->sel = 1;
                b->sy = l;
                b->sx = c_of(&b->ln[l], x);
            }
            b->cy = l;
            b->cx = c_of(&b->ln[l], x);
            b->want = x;
            dragging = 1;
        }
    } else if ((mouse.event == M_DRAG || mouse.event == M_RELEASE) && dragging) {
        /* (a release is where the drag ends: a drag too fast for its
         * moves to be seen still selects up to it) */
        int rr = r, l, x;
        if (rr < TY) {
            if (b->top > 0) b->top--;
            rr = TY;
        }
        if (rr >= TY + th) {
            if (b->top + th < b->n) b->top++;
            rr = TY + th - 1;
        }
        l = b->top + rr - TY;
        if (l >= b->n) l = b->n - 1;
        if (c > vx + vw - 2)
            c = vx + vw - 2;             /* a drag stays in its own view */
        x = b->left + (c >= tx ? c - tx : 0);
        b->cy = l;
        b->cx = c_of(&b->ln[l], x);
        b->want = x;
        if (mouse.event == M_RELEASE)
            dragging = 0;
    } else if (mouse.event == M_RELEASE)
        dragging = 0;
}

void ed_key(int k)
{
    Buffer *b = B;
    int base = KBASE(k), mods = k & KM_ALL, cmd;
    sane(b);
    prev_kind = last_kind;
    last_kind = 0;
    prev_chain = cut_chain;
    cut_chain = 0;
    if (k != DK_MOUSE)
        msg[0] = 0;
    if (dbg_key(k))                     /* a program is stopped in the debugger: its keys first */
        return;
    if (lp_key(k))                      /* the lesson has the keys */
        return;
    if (fp_key(k))                      /* the Files panel has the keys */
        return;
    if (k == DK_TAB && sug_take(b))
        return;
    sug_clear();
    if (k == DK_MOUSE) {
        mouse_key(b);
        return;
    }
    if (k == DK_F10) {
        ed_command(menu_run(0));
        return;
    }
    if (mods == KM_ALT && base >= '1' && base <= '9') {
        ed_command(C_FILE1 + base - '1');
        return;
    }
    cmd = shortcut(k);
    if (!cmd && mods == (KM_CTRL | KM_SHIFT) && base >= 'A' && base <= 'Z')
        cmd = shortcut(k & ~KM_SHIFT);       /* Ctrl+Shift+S is Ctrl+S */
    if (cmd) {
        ed_command(cmd);
        return;
    }
    if (mods == KM_ALT && menu_for_key(k) >= 0) {
        ed_command(menu_run(menu_for_key(k)));
        return;
    }
    if (!(mods & KM_ALT) && move(b, k)) {
        follow(b);
        return;
    }
    switch (k) {
    case DK_ENTER: newline(b); break;
    case DK_TAB: tab(b); break;
    case KM_SHIFT | DK_TAB: indent_lines(b, 1); break;
    case DK_BACKSPACE: backspace(b, 0); break;
    case KM_CTRL | DK_BACKSPACE: backspace(b, 1); break;
    case DK_DEL: delete_key(b, 0); break;
    case KM_CTRL | DK_DEL: delete_key(b, 1); break;
    case DK_INS: overwrite = !overwrite; break;
    case DK_ESC: b->sel = 0; break;
    default:
        if (k >= 32 && k <= 255)
            type_char(b, k);
        break;
    }
    follow(b);
}

/* ---- drawing ------------------------------------------------------------------- */

static unsigned char *roles;
static int rolecap;

/* ---- the word under the cursor, and its other uses ------------------------------
 * Found once a paint, from the active view's cursor, and only worked out
 * again when the cursor or its line changed. Not a keyword or one of the
 * language's own names, not in a comment or a string, two letters or
 * more. The word is in the row cache's key, so a line is drawn again only
 * when the word changes. */
static char use_word[40];
static int use_len;

static void find_use_word(Buffer *b)
{
    static const Buffer *seen_b;
    static int seen_cy = -1, seen_cx = -1, seen_lang;
    static unsigned seen_stamp;
    const Line *L = &b->ln[b->cy];
    const char *lists[4];
    int s = b->cx, e = b->cx, n, i, r;
    if (b == seen_b && b->cy == seen_cy && b->cx == seen_cx && L->stamp == seen_stamp && b->lang == seen_lang)
        return;                          /* nothing moved: the same word */
    seen_b = b;
    seen_cy = b->cy;
    seen_cx = b->cx;
    seen_stamp = L->stamp;
    seen_lang = b->lang;
    use_len = 0;
    if (b->lang == L_TEXT)
        return;
    while (s > 0 && is_word_char(b->lang, (unsigned char)L->s[s - 1]))
        s--;
    while (e < L->len && is_word_char(b->lang, (unsigned char)L->s[e]))
        e++;
    if (e - s < 2 || e - s >= (int)sizeof use_word || isdigit((unsigned char)L->s[s]))
        return;
    if (rolecap < L->len + 1) {
        rolecap = L->len + 256;
        roles = xrealloc(roles, rolecap);
    }
    buf_state(b, b->cy);
    syn_line(b->lang, L->s, L->len, b->hs[b->cy], roles);
    r = roles[s];
    if (r != A_TEXT && r != A_FUNCTION && r != A_CONSTANT && r != A_TYPE)
        return;                          /* a keyword, a comment, a string ... */
    memcpy(use_word, L->s + s, e - s);
    use_word[e - s] = 0;
    n = lang_lists(b->lang, lists);
    {
        char low[40];                    /* (the lists of languages where case doesn't matter are in small letters) */
        for (i = 0; i <= e - s; i++)
            low[i] = lang_nocase(b->lang) ? (char)tolower((unsigned char)use_word[i]) : use_word[i];
        for (i = 0; i < n; i++) {
            const char *p = lists[i];
            while ((p = strstr(p, low)) != NULL) {
                if (p[-1] == ' ' && p[e - s] == ' ')
                    return;              /* int, NULL ...: the language's own */
                p++;
            }
        }
    }
    use_len = e - s;
}

/* The bytes of line L that are a use of the word, in code: 1 in mark[].
 * In a language where case doesn't matter, in any case. */
static int uses_on(const Buffer *b, const Line *L, unsigned char *mark)
{
    int i, k, any = 0, nocase = lang_nocase(b->lang);
    if (!use_len)
        return 0;
    memset(mark, 0, L->len);
    for (i = 0; i + use_len <= L->len; i++) {
        if (i > 0 && is_word_char(b->lang, (unsigned char)L->s[i - 1]))
            continue;
        for (k = 0; k < use_len; k++)
            if (nocase ? toupper((unsigned char)L->s[i + k]) != toupper((unsigned char)use_word[k]) : L->s[i + k] != use_word[k])
                break;
        if (k < use_len || is_word_char(b->lang, (unsigned char)L->s[i + use_len]))
            continue;
        if (roles[i] != A_COMMENT && roles[i] != A_STRING && roles[i] != A_ESCAPE) {
            memset(mark + i, 1, use_len);
            any = 1;
        }
        i += use_len - 1;
    }
    return any;
}
static int painting_active = 1;          /* the view being drawn is the one typed in */

/* Options > Guide at column: the cell at that column of a line, from
 * text column `left` in tw cells at tx. Where the line (len columns
 * wide) is shorter, a dim bar; where it reaches it, the mark's background
 * under its text. */
static void guide(int row, int tx, int tw, int left, int len)
{
    int x = opt_guide - 1, at;
    unsigned short *p;
    if (!opt_guide || x < left || x >= left + tw)
        return;
    at = row * SC + tx + x - left;
    p = &scr[at];
    if (x >= len)
        *p = (unsigned short)(0xB3 | attr[A_GUIDE] << 8);
    else if ((*p >> 8) != attr[A_SELECT] && (*p >> 8) != attr[A_MATCH])   /* (a selection and a match keep theirs) */
        *p = (unsigned short)((*p & 0x0FFF) | (attr[A_USES] & 0xF0) << 8);
}

static void draw_line(Buffer *b, int l, int row, int tx, int tw, int sel, int sl1, int sc1, int sl2, int sc2,
                      int bl, int bc, int ml, int mc)
{
    const Line *L = &b->ln[l];
    const char *g = painting_active && l == b->cy ? sug_ghost(b, NULL) : NULL;
    unsigned short *rp = scr + row * SC + tx;   /* the cell of column x is rp[x - b->left] */
    int i, k, x = 0;
    if (rolecap < L->len + 1) {
        rolecap = L->len + 256;
        roles = xrealloc(roles, rolecap);
    }
    static unsigned char *mark;
    static int markcap;
    int any, trail = L->len;
    syn_line(b->lang, L->s, L->len, b->hs[l], roles);
    if (markcap < L->len + 1) {
        markcap = L->len + 256;
        mark = xrealloc(mark, markcap);
    }
    any = opt_uses && uses_on(b, L, mark);
    while (trail > 0 && (L->s[trail - 1] == ' ' || L->s[trail - 1] == '\t'))
        trail--;                         /* where the spaces at the end begin */
    fill(row, tx, 1, tw, ' ', attr[A_TEXT]);
    for (i = 0; i <= L->len && x < b->left + tw; i++) {
        int ch, w = 1, a, first = ' ';
        if (g && i == b->cx)
            for (k = 0; g[k]; k++, x++)          /* the suggestion, dimmed */
                if (x >= b->left && x < b->left + tw)
                    rp[x - b->left] = (unsigned short)((unsigned char)g[k] | attr[A_GHOST] << 8);
        if (i == L->len)
            break;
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
    }
    guide(row, tx, tw, b->left, x);
    /* The line break of a selected line shows as one selected cell. */
    if (sel && l >= sl1 && l < sl2 && x >= b->left && x < b->left + tw)
        put(row, tx + x - b->left, ' ', attr[A_SELECT]);
}

/* Is the word under the cursor in this line, as a whole word? (In any
 * case, in code or not: at least what uses_on would mark.) A line without
 * it is drawn the same whatever the word is, so the word is no part of
 * what that line was drawn from. Before 0.13.2 it was, for every line:
 * each letter typed made a new word, and so drew the whole screen again. */
static int has_use_word(const Buffer *b, const Line *L)
{
    int i, k, first = toupper((unsigned char)use_word[0]);
    for (i = 0; i + use_len <= L->len; i++) {
        if (toupper((unsigned char)L->s[i]) != first || (i > 0 && is_word_char(b->lang, (unsigned char)L->s[i - 1])))
            continue;
        for (k = 1; k < use_len && toupper((unsigned char)L->s[i + k]) == toupper((unsigned char)use_word[k]); k++)
            ;
        if (k == use_len && (i + use_len == L->len || !is_word_char(b->lang, (unsigned char)L->s[i + use_len])))
            return 1;
    }
    return 0;
}

/* Lines as drawn before, kept with what each was drawn from: the line's
 * stamp (new for each change to it), the syntax state it starts in, the
 * view, and the selection and bracket marks on it. A line drawn from the
 * same is copied, not drawn again, wherever on the screen it now is: moving
 * the cursor or scrolling draws only the lines that weren't showing, or
 * whose marks moved, and typing only the line typed in.
 *
 * A line may sit in either of two slots, chosen from its stamp and where
 * its view starts; a new drawing takes the one of the two used longer ago.
 * With one slot each (as before 0.13.1) two lines that wanted the same
 * slot pushed each other out at every drawing, and with two views on a
 * tall screen, 120 lines for 256 slots, that was most of them: a split
 * view drew five times slower than one view. 1024 slots, 160 columns:
 * 330 KB, for screens up to 160 wide. */
#define SLOTS 1024                     /* (a power of two, and even: pairs are i and i ^ 1) */
#define COLS 160
typedef struct { const Buffer *b; unsigned stamp; char uses[40]; int ok, hs, lang, left, tx, tw, tab, theme, s1, s2, nl, m1, m2, guide, ws; } LineKey;
static LineKey slot_key[SLOTS];
static unsigned short slot_cells[SLOTS][COLS];
static unsigned slot_used[SLOTS], slot_clock;   /* when each was last copied from or drawn into */
static int no_cache;

static void cached_line(Buffer *b, int l, int row, int tx, int tw, int sel, int sl1, int sc1, int sl2, int sc2,
                        int bl, int bc, int ml, int mc)
{
    LineKey k;
    const Line *L = &b->ln[l];
    /* (the stamp times a large odd number: lines one after another, whose
     * stamps are too, land far apart. + tx: the same line in two views
     * side by side is two drawings) */
    int i = (int)(((L->stamp + (unsigned)tx * 7919u) * 2654435761u >> 12) % SLOTS), j = i ^ 1;
    memset(&k, 0, sizeof k);
    k.b = b;
    k.stamp = L->stamp;
    k.ok = 1;
    k.hs = b->hs[l];
    k.lang = b->lang;
    k.left = b->left;
    k.tx = tx;
    k.tw = tw;
    k.tab = opt_tab;
    k.theme = theme;
    k.s1 = k.s2 = -1;
    if (sel && l >= sl1 && l <= sl2) {
        k.s1 = l == sl1 ? sc1 : 0;
        k.s2 = l == sl2 ? sc2 : L->len + 1;
        k.nl = l < sl2;
    }
    k.m1 = l == bl ? bc : -1;
    k.m2 = l == ml ? mc : -1;
    if (opt_uses && use_len && has_use_word(b, L))
        memcpy(k.uses, use_word, use_len);   /* the word itself: two words may share a hash */
    k.guide = opt_guide;
    k.ws = opt_ws;
    if (no_cache || tx + tw > COLS || (painting_active && l == b->cy && sug_ghost(b, NULL))) {
        draw_line(b, l, row, tx, tw, sel, sl1, sc1, sl2, sc2, bl, bc, ml, mc);
        return;                          /* (the ghost isn't kept) */
    }
    if (memcmp(&k, &slot_key[i], sizeof k) && !memcmp(&k, &slot_key[j], sizeof k))
        i = j;                           /* it is in the other of its two */
    if (!memcmp(&k, &slot_key[i], sizeof k)) {
        memcpy(scr + row * SC + tx, slot_cells[i] + tx, tw * sizeof *scr);
        slot_used[i] = ++slot_clock;
        return;
    }
    if (slot_clock - slot_used[j] > slot_clock - slot_used[i])
        i = j;                           /* in neither: over the one used longer ago */
    slot_used[i] = ++slot_clock;
    draw_line(b, l, row, tx, tw, sel, sl1, sc1, sl2, sc2, bl, bc, ml, mc);
    memcpy(slot_cells[i] + tx, scr + row * SC + tx, tw * sizeof *scr);
    memcpy(&slot_key[i], &k, sizeof k);
}

static void scrollbar(Buffer *b, int th)
{
    int i, pos, c = view_x() + view_w() - 1;
    put(TY, c, CH_UP, attr[A_SCROLL]);
    put(TY + th - 1, c, CH_DOWN, attr[A_SCROLL]);
    for (i = TY + 1; i < TY + th - 1; i++)
        put(i, c, CH_TRACK, attr[A_SCROLL]);
    if (th > 3) {
        /* Where the view is in the file (not the cursor: the wheel moves
         * the view alone, and the mark moves with it). */
        int last = b->n - th;              /* the top line of the last screenful */
        pos = last > 0 ? (th - 3) * b->top / last : 0;
        if (pos > th - 3) pos = th - 3;
        if (pos < 0) pos = 0;
        put(TY + 1 + pos, c, CH_THUMB, attr[A_SCROLL]);
    }
}

static void status_line(void)
{
    typedef struct { const char *label; int cmd; } HintKey;
    static const HintKey project[] = {
        { " ~F1~ Help ", C_HELP }, { " ~F2~ Save ", C_SAVE }, { " ~Ctrl-E~ Files ", C_FILES },
        { " ~F9~ Build ", C_BUILD }, { " ~Ctrl-F9~ Run ", C_RUN }, { " ~F7~ List ", C_MESSAGES },
        { NULL, 0 }
    };
    static const HintKey plain[] = {
        { " ~F1~ Help ", C_HELP }, { " ~F2~ Save ", C_SAVE }, { " ~Ctrl-O~ Open ", C_OPEN },
        { " ~Ctrl-F~ Find ", C_FIND }, { " ~F10~ Menu ", C_NONE }, { " ~Alt-X~ Exit ", C_EXIT }, { NULL, 0 },
    };
    static const HintKey debugging[] = {
        { " ~F8~ Step ", C_DBGOVER }, { " ~F7~ Into ", C_DBGINTO }, { " ~Shift-F8~ Out ", C_DBGOUT }, { " ~F4~ To cursor ", C_DBGCURSOR },
        { " ~F9~ Run on ", C_DBGGO }, { " ~Alt-F5~ Its screen ", C_USERSCREEN }, { " ~Ctrl-F2~ End ", C_DBGSTOP }, { NULL, 0 }
    };
    int c = 0, i, r = SR - 1;
    Buffer *b = B;
    const HintKey *keys = dbg_active() ? debugging : b->project[0] ? project : plain;
    char right[64];
    fill(r, 0, 1, SC, ' ', attr[msg[0] && msg_err ? A_ERROR : A_STATUS]);
    nhints = 0;
    if (msg[0]) {
        text(r, 1, msg, attr[msg_err ? A_ERROR : A_STATUS], SC - 2);
        return;
    }
    {
        const Ref *ref = NULL;
        const char *g = sug_ghost(b, &ref);
        char t[160];
        {
            const Msg *m = msgs_at(b, b->cy);
            if (m && m->kind != M_FOUND) {
                const char *w = m->kind == M_ERROR ? " error " : m->kind == M_WARNING ? " warning " : " note ";
                const char *said = strstr(m->text, "): ");
                char fit[200];
                int x = text(r, 0, w, attr[m->kind == M_ERROR ? A_MARKERR : A_MARKWARN], -1), room;
                /* (its FILE(LINE) is where the cursor is: left out, so more of what it says fits) */
                said = said && said - m->text < 70 ? said + 3 : m->text;
                snprintf(fit, sizeof fit, "%s%s", m->stale ? "(before your last save) " : "", said);
                room = SC - x - 2;
                if ((int)strlen(fit) > room) {   /* the option's name goes first: [-Wformat=] */
                    char *opt = strstr(fit, " [-W");
                    if (opt && fit[strlen(fit) - 1] == ']')
                        *opt = 0;
                }
                if ((int)strlen(fit) > room && room > 40 && room < (int)sizeof fit)
                    strcpy(fit + room - 20, " ... F7 shows it all");   /* (cut where it is cut, and said so) */
                text(r, x + 1, fit, attr[A_STATUS], room);
                return;
            }
        }
        {
            int from, to, f, k, x;
            const char *where, *h = hint_now(b, &from, &to, &where);
            if (h) {                     /* the call the cursor is in, its argument marked */
                char fit[SIG_MAX];
                hint_fit(h, from, to, SC - 4 - (where ? (int)strlen(where) + 3 : 0), fit, &f, &k);
                for (x = 0; fit[x]; x++)
                    put(r, 1 + x, (unsigned char)fit[x], attr[x >= f && x < k ? A_STATUSKEY : A_STATUS]);
                if (where && where[0]) {
                    snprintf(t, sizeof t, "   %s", where);
                    text(r, 1 + x, t, attr[A_STATUS], SC - 2 - x);
                }
                return;
            }
        }
        if (g) {
            int s, x;
            word_prefix(b, &s);
            x = hot(r, 0, " ~Tab~ ", attr[A_STATUS], attr[A_STATUSKEY]);
            snprintf(t, sizeof t, "%.*s%s", b->cx - s, b->ln[b->cy].s + s, g);
            x += text(r, x, t, attr[A_STATUS], SC - x);
            if (ref) {
                snprintf(t, sizeof t, "   %s", ref->sig);
                text(r, x, t, attr[A_STATUS], SC - x - 1);
            }
            return;
        }
    }
    sprintf(right, "%s %s %s ", lang_name[b->lang], b->crlf ? "CRLF" : "LF", overwrite ? "OVR" : "INS");
    for (i = 0; keys[i].label; i++) {
        int w = hotlen(keys[i].label);
        if (c + w > SC - (int)strlen(right) - 1)
            break;
        hot(r, c, keys[i].label, attr[A_STATUS], attr[A_STATUSKEY]);
        hints[nhints].from = c;
        hints[nhints].to = c + w;
        hints[nhints].cmd = keys[i].cmd;
        nhints++;
        c += w;
    }
    text(r, SC - (int)strlen(right), right, attr[A_STATUS], -1);
}

/* The whole screen: the menu bar, the view or views, the status line. */
void ed_paint(void)
{
    scr_sync();                 /* (a program, Alt-F5 or a failed size change may have changed it) */
    sug_refresh();
    menu_bar();
    if (opt_uses)
        find_use_word(B);
    lp_follow();                /* (is there still a lesson to show? The views' width depends on it) */
    fp_paint();                 /* first: the views take the columns it leaves */
    view_paint();               /* calls ed_paint_view for each view */
    dbg_paint(TY + TH(), dbg_rows());
    lp_paint();                 /* last: on the whole screen it covers the rest */
    status_line();
}

/* One view of b, in its frame, at view_x(): the active one with a double
 * frame and the title in its colour, the other with a single frame. */
void ed_paint_view(Buffer *b, int is_active)
{
    int vx = view_x(), vw = view_w();
    int th = TH(), g = gutter(b), tx = vx + 1 + g, tw = vw - 2 - g, r, sel = has_sel(b), i, n = 0;
    int sl1 = 0, sc1 = 0, sl2 = 0, sc2 = 0, bl = -1, bc = -1, ml = -1, mc = -1;
    char t[DE_PATH + 16];
    const char *name = b->path[0] ? base_name(b->path) : "UNTITLED";

    unsigned char kinds[132];

    painting_active = is_active;
    border(1, vx, SR - 2, vw, attr[A_FRAME], is_active);   /* everything inside is drawn below */
    if (is_active) {
        put(1, vx + 2, '[', attr[A_FRAME]);
        put(1, vx + 3, CH_THUMB, attr[A_FRAME]);
        put(1, vx + 4, ']', attr[A_FRAME]);
    }
    if (b->project[0] && (int)(strlen(b->project) + strlen(name)) + 7 <= vw - 20)
        snprintf(t, sizeof t, " %s / %s%s ", b->project, buf_modified(b) ? "*" : "", name);
    else
        sprintf(t, " %s%s ", buf_modified(b) ? "*" : "", name);
    text(1, vx + (vw - (int)strlen(t)) / 2, t, attr[is_active ? A_TITLE : A_FRAME], vw - 10);
    for (i = 0; i < nfiles; i++)
        if (files[i] == b)
            n = i + 1;
    if (nfiles > 1) {
        sprintf(t, " %d/%d ", n, nfiles);
        text(1, vx + vw - 3 - (int)strlen(t), t, attr[A_FRAME], -1);
    }
    sprintf(t, " %d:%d ", b->cy + 1, x_of(&b->ln[b->cy], b->cx) + 1);
    text(SR - 2, vx + 2, t, attr[A_FRAME], -1);

    if (is_active && vw >= 40 && msgs_mode()) {
        const char *mode = msgs_mode();
        text(SR - 2, vx + vw - 2 - (int)strlen(mode), mode, attr[A_FRAME], -1);
    }

    if (sel)
        sel_range(b, &sl1, &sc1, &sl2, &sc2);
    else
        cursor_bracket(b, 500, &bl, &bc, &ml, &mc);   /* drawn on every key: not too far */
    buf_state(b, b->top + th);
    msgs_marks(b, b->top, th < 132 ? th : 132, kinds);
    for (r = 0; r < th; r++) {
        int l = b->top + r, row = TY + r;
        if (g) {
            if (l < b->n) {
                int a = r >= 132 || kinds[r] == M_TEXT ? (l == b->cy ? A_GUTTERCUR : A_GUTTER)
                      : (kinds[r] & ~M_STALE) == M_ERROR ? A_MARKERR : A_MARKWARN;
                int mk = marks_on(b, l), at = attr[a];
                if (r < 132 && kinds[r] & M_STALE)   /* faded: the mark's colour on the gutter's */
                    at = (attr[A_GUTTER] & 0xF0) | ((attr[a] >> 4) & 0x07) | 0x08;
                if (opt_numbers) {
                    line_number(t, g - 1, l + 1);
                    text(row, vx + 1, t, at, g);
                } else
                    fill(row, vx + 1, 1, g, ' ', attr[A_GUTTER]);
                /* the mark cell, the gutter's last: a breakpoint's square, a
                 * bookmark's arrow; both, the arrow in the breakpoint's red */
                if (mk)
                    put(row, vx + g, mk & MK_BOOK ? 0x10 : 0xFE, attr[mk & MK_BREAK ? A_BREAK : A_BOOKMARK]);
            } else
                fill(row, vx + 1, 1, g, ' ', attr[A_GUTTER]);
        }
        if (l < b->n) {
            cached_line(b, l, row, tx, tw, sel, sl1, sc1, sl2, sc2, bl, bc, ml, mc);
            if (l == dbg_line(b)) {     /* the line the program is stopped at: lit, with an arrow */
                for (i = tx; i < tx + tw; i++)
                    scr[row * SC + i] = (unsigned short)((scr[row * SC + i] & 0xFF) | attr[A_MENUSEL] << 8);
                put(row, vx + g, 0x10, attr[A_MENUSEL]);
            }
        } else {
            fill(row, tx, 1, tw, ' ', attr[A_TEXT]);
            guide(row, tx, tw, b->left, 0);
        }
    }
    scrollbar(b, th);
    painting_active = 1;
}

/* For the tests: the same screen, drawn with no cache. */
int ed_paint_check(void)
{
    static unsigned short a[132 * 60];
    int n = SR * SC, same;
    if (n > (int)(sizeof a / sizeof a[0]))
        return 1;
    ed_paint();
    memcpy(a, scr, n * sizeof *scr);
    no_cache = 1;
    ed_paint();
    no_cache = 0;
    same = !memcmp(a, scr, n * sizeof *scr);
    return same;
}

int ed_cursor(int *row, int *col)
{
    Buffer *b = B;
    int g = gutter(b);
    if (lp_cursor(row, col))            /* the lesson has the keys */
        return 1;
    if (fp_cursor(row, col))            /* the Files panel has the keys: on its lit line */
        return 1;
    *row = TY + b->cy - b->top;
    *col = view_x() + 1 + g + x_of(&b->ln[b->cy], b->cx) - b->left;
    return *row >= TY && *row < TY + TH() && *col >= view_x() + 1 + g && *col < view_x() + view_w() - 1;
}

/* The main loop, once round. The screen is drawn only when no key is
 * waiting: keys that come faster than it can be drawn are all done first. */
void ed_step(void)
{
    int k;
    if (!plat_pending())
        ed_draw();
    k = plat_key();
    ed_key(k);
}

void ed_draw(void)
{
    int row, col, visible;
    ed_paint();                 /* (first: it may end a split the screen is too narrow for) */
    visible = ed_cursor(&row, &col);
    show(row, col, visible ? (overwrite ? 2 : 1) : 0);
}

/* ---- DE /SPEED FILE --------------------------------------------------------------
 * How long DE takes, on this computer, over each kind of key: drawing the
 * screen, putting it on the screen, moving the cursor and typing. Each is
 * done again and again for about a second, timed by the BIOS clock. The
 * file is changed only in memory, and never saved. */

static long tick(void)
{
    long t = plat_ms();
    while (plat_ms() == t)
        ;                       /* start as the clock moves */
    return plat_ms();
}

#define SPEED_FOR 1000          /* ms each measure runs for */
#define SPEED_MOST 20000        /* ... or this many times, on a fast computer */

static double per(long t0, int n)
{
    return n ? (double)(plat_ms() - t0) / n : 0;
}

static int speed_type(int n)
{
    static const char line[] = "value = buffer_count + line_length;";
    int i;
    for (i = 0; line[i] && n < SPEED_MOST; i++, n++) {
        ed_key((unsigned char)line[i]);
        ed_draw();
    }
    ed_key(DK_ENTER);
    ed_draw();
    return n + 1;
}

int ed_speed(const char *out[], double ms[], int max)
{
    Buffer *b = B;
    static unsigned short alt[132 * 60];
    long t0;
    int n, k = 0, suggest = opt_suggest, rows = SR * SC;

    ed_goto_line(b->n / 2 + 1);
    words_build(b);
    ed_draw();

    if (k < max) {
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST; n++)
            ed_paint();
        out[k] = "Drawing the screen (DE's own work)";
        ms[k++] = per(t0, n);
    }
    if (k < max && rows <= (int)(sizeof alt / sizeof alt[0])) {
        int i;
        /* every row different each time: the left edge changes */
        ed_paint();
        memcpy(alt, scr, rows * sizeof *scr);
        for (i = 0; i < SR; i++)
            alt[i * SC] ^= 0x0001;
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST; n++)
            plat_show(n & 1 ? alt : scr, 0, 0, 0);
        out[k] = "Showing a whole screen (DOS, DOSBox-X)";
        ms[k++] = per(t0, n);
    }
    if (k < max) {
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST; n++) {
            ed_key(n & 1 ? DK_UP : DK_DOWN);
            ed_draw();
        }
        out[k] = "Moving the cursor, per key";
        ms[k++] = per(t0, n);
    }
    ed_key(DK_END);
    ed_key(DK_ENTER);
    if (k < max) {
        opt_suggest = 1;
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST;)
            n = speed_type(n);
        out[k] = "Typing, with suggestions, per key";
        ms[k++] = per(t0, n);
    }
    if (k < max) {
        opt_suggest = 0;
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST;)
            n = speed_type(n);
        out[k] = "Typing, without suggestions, per key";
        ms[k++] = per(t0, n);
    }
    opt_suggest = suggest;
    /* The three that were slow before 0.13.1, so a slow one shows here. */
    ed_command(C_SPLIT);
    if (k < max && split) {
        ed_draw();
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST; n++) {
            ed_key(n & 1 ? DK_UP : DK_DOWN);
            ed_draw();
        }
        out[k] = "Moving the cursor, the view split in two";
        ms[k++] = per(t0, n);
    }
    if (split)
        ed_command(C_SPLIT);
    if (k < max && SC >= 80) {
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST; n++) {
            ed_command(C_FILES);         /* (up with the keys in it, then away) */
            ed_draw();
        }
        out[k] = "The Files panel, coming up or going";
        ms[k++] = per(t0, n);
        if (fp_focused())
            ed_command(C_FILES);
    }
    if (k < max && nfiles < MAXFILES) {
        ed_new();
        t0 = tick();
        for (n = 0; plat_ms() - t0 < SPEED_FOR && n < SPEED_MOST; n++) {
            ed_command(n & 1 ? C_NEXT : C_PREV);
            ed_draw();
        }
        out[k] = "Going to another open file";
        ms[k++] = per(t0, n);
    }
    return k;
}
