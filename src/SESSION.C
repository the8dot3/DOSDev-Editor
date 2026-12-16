/* DE - picking up where you left off. In a project (a folder with
 * project.ini), DE writes DE.SES when it ends, when you save all and when
 * you build: the open files, where each one's cursor was, which was in
 * front, and the two views. Started in that project again with no file
 * named, DE opens them again; with a file named, it opens them too, then
 * the one named. DE.SES is text, one "key = value" a line:
 *
 *     # DE session: the files that were open, read when DE starts
 *     file = SRC/MAIN.C
 *     line = 12
 *     column = 5
 *     top = 3
 *     file = SRC/GAME.H
 *     ...
 *     current = 1                the file in front: 1 is the first
 *     split = 1                  two views
 *     active = 0                 the one keys go to: 0 left, 1 right
 *     other = 2                  the file the other view shows
 *     other_line = 40            ... and where in it
 *     files = 1                  the Files panel is showing
 *
 * Read defensively: a file that does not start with that first line is
 * not a session and is ignored; a line DE doesn't know is skipped; a
 * file that is not there any more is left out; a number out of range is
 * brought into it. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DE.H"

int opt_session = 1;
static char ses_dir[DE_PATH];          /* the project's folder; empty: no session */

#define HEAD "# DE session"
#define MAXSES MAXFILES

/* The project a file (or, with NULL, the current folder) is in, if it has
 * a project.ini: that is where the session is kept. */
void session_find(const char *file)
{
    Buffer *b = buf_new();
    Project p;
    char ini[DE_PATH];
    FILE *f;
    if (file)
        snprintf(b->path, sizeof b->path, "%s", file);
    proj_find(b, &p);
    buf_free(b);
    ses_dir[0] = 0;
    path_join(p.dir, "project.ini", ini);
    if ((f = fopen(ini, "r")) != NULL) {
        fclose(f);
        snprintf(ses_dir, sizeof ses_dir, "%s", p.dir);
    }
}

static int exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

static int clamp(long v, long lo, long hi)
{
    return v < lo ? lo : v > hi ? hi : (int)v;
}

static void put_place(FILE *f, const char *pre, int line, int col, int top)
{
    fprintf(f, "%sline = %d\n%scolumn = %d\n%stop = %d\n", pre, line + 1, pre, col + 1, pre, top + 1);
}

/* A path as the session keeps it: from the project's folder if it is in
 * it, else whole. */
static int same_char(int a, int b)
{
    if (a == '\\')
        a = '/';
    if (b == '\\')
        b = '/';
    return tolower(a) == tolower(b);       /* DOS: C:/GAME/MAIN.C is c:/game/main.c */
}

static const char *short_path(const char *full)
{
    size_t n = strlen(ses_dir), i;
    for (i = 0; i < n; i++)
        if (!full[i] || !same_char((unsigned char)full[i], (unsigned char)ses_dir[i]))
            return full;
    if (n && (ses_dir[n - 1] == '/' || ses_dir[n - 1] == '\\'))
        return full + n;                   /* a drive's root: C:/ */
    return full[n] == '/' || full[n] == '\\' ? full + n + 1 : full;
}

void session_save(void)
{
    char name[DE_PATH], full[DE_PATH];
    FILE *f;
    int i, k = 0, cur_k = 0, other_k = 0;
    const Buffer *ob = view_other_buffer();
    if (!ses_dir[0] || !opt_session)
        return;
    path_join(ses_dir, "DE.SES", name);
    if (!(f = fopen(name, "w")))
        return;                            /* a folder that can't be written: no session, quietly */
    fprintf(f, "%s: the files that were open, read when DE starts\n", HEAD);
    for (i = 0; i < nfiles; i++) {
        const Buffer *b = files[i];
        if (!b->path[0])
            continue;                      /* untitled: nothing to open again */
        plat_fullpath(b->path, full);
        {
            /* the name as the file was opened (DOS gives the full path in
             * lower case), so its title comes back the same */
            char *sp = (char *)short_path(full), *bn = (char *)base_name(sp);
            const char *was = base_name(b->path);
            size_t k;
            if (strlen(bn) == strlen(was)) {
                for (k = 0; bn[k] && same_char((unsigned char)bn[k], (unsigned char)was[k]); k++)
                    ;
                if (!bn[k])
                    memcpy(bn, was, k);
            }
            fprintf(f, "file = %s\n", sp);
        }
        put_place(f, "", b->cy, b->cx, b->top);
        k++;
        if (i == cur)
            cur_k = k;
        if (b == ob)
            other_k = k;
    }
    if (cur_k)
        fprintf(f, "current = %d\n", cur_k);
    {
        const char *mp;
        int ml, mk;
        for (i = 0; mark_get(i, &mp, &ml, &mk); i++)
            if (mp[0] && short_path(mp) != mp)     /* this project's files only: another's are not this session's */
                fprintf(f, "%s = %s:%d\n", mk == MK_BREAK ? "breakpoint" : "bookmark", short_path(mp), ml + 1);
    }
    if (opt_files)
        fprintf(f, "files = 1\n");
    if (lp_lesson_shown())
        fprintf(f, "lesson = 1\n");
    if (ob && other_k) {
        const Place *p = view_other_place();
        fprintf(f, "split = 1\nactive = %d\nother = %d\n", active, other_k);
        put_place(f, "other_", p->cy, p->cx, p->top);
    }
    fclose(f);
}

/* A file's line, column and top line, as read: put into the buffer, in
 * range, only when its block of lines has ended, so the order of the
 * lines in DE.SES doesn't matter. Numbers are 1-based, 0: not given. */
typedef struct { long line, column, top; } Spot;

static void apply(Buffer *b, const Spot *s)
{
    if (!b)
        return;
    b->cy = clamp(s->line - 1, 0, b->n - 1);
    b->cx = clamp(s->column - 1, 0, b->ln[b->cy].len);
    b->top = clamp(s->top - 1, 0, b->n - 1);
    b->want = b->cx;
}

/* room: how many files it may open (one is kept for a file named on
 * the command line). */
static int load(int room)
{
    char name[DE_PATH], line[DE_PATH + 32], full[DE_PATH];
    Buffer *opened[MAXSES + 1];        /* by its number in the session (from 1); NULL: not there */
    Spot spot, other;
    FILE *f;
    int n = 0, current = 0, want_split = 0, want_active = 0, other_n = 0, count = 0, i;
    if (!ses_dir[0] || !opt_session)
        return 0;
    path_join(ses_dir, "DE.SES", name);
    if (!(f = fopen(name, "r")))
        return 0;
    if (!fgets(line, sizeof line, f) || strncmp(line, HEAD, strlen(HEAD))) {
        fclose(f);
        return 0;                          /* not a session: left alone */
    }
    memset(&spot, 0, sizeof spot);
    memset(&other, 0, sizeof other);
    memset(opened, 0, sizeof opened);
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
        if (v < 0 || v > 1000000000L)
            v = 0;                         /* (before any arithmetic: LONG_MIN - 1 is no number) */
        if (!strcmp(key, "file")) {
            Buffer *b = NULL;
            apply(n ? opened[n] : NULL, &spot);   /* the file before is complete */
            memset(&spot, 0, sizeof spot);
            if (n == MAXSES)
                break;
            n++;
            if (val[0] && count < room) {
                int abs = val[0] == '/' || val[0] == '\\' || val[1] == ':';
                if (abs)
                    snprintf(full, sizeof full, "%s", val);
                else
                    path_join(ses_dir, val, full);
                ed_name_case(full);        /* stats.c in it, STATS.C on disk: STATS.C */
                if (exists(full) && ed_open(full, 0) == 0) {
                    b = files[cur];
                    count++;
                }
            }
            opened[n] = b;
        } else if (!strcmp(key, "line"))
            spot.line = v;
        else if (!strcmp(key, "column"))
            spot.column = v;
        else if (!strcmp(key, "top"))
            spot.top = v;
        else if (!strcmp(key, "current"))
            current = clamp(v, 0, MAXSES);
        else if (!strcmp(key, "split"))
            want_split = v == 1;
        else if (!strcmp(key, "files"))
            opt_files = v == 1;
        else if (!strcmp(key, "lesson"))
            opt_lesson = v == 1;
        else if (!strcmp(key, "active"))
            want_active = v == 1;
        else if (!strcmp(key, "other"))
            other_n = clamp(v, 0, MAXSES);
        else if (!strcmp(key, "other_line"))
            other.line = v;
        else if (!strcmp(key, "other_column"))
            other.column = v;
        else if (!strcmp(key, "other_top"))
            other.top = v;
        else if (!strcmp(key, "breakpoint") || !strcmp(key, "bookmark")) {
            char *colon = strrchr(val, ':');   /* FILE:LINE; C:/X.C:12 has its last : before the line */
            long ln;
            char *end = NULL;
            if (colon && colon > val && (ln = strtol(colon + 1, &end, 10)) > 0 && ln < 1000000000L && !*end) {
                *colon = 0;
                if (val[0] == '/' || val[0] == '\\' || val[1] == ':')
                    snprintf(full, sizeof full, "%s", val);
                else
                    path_join(ses_dir, val, full);
                mark_add(full, (int)ln - 1, key[0] == 'b' && key[1] == 'r' ? MK_BREAK : MK_BOOK);
            }
        }
    }
    fclose(f);
    apply(n ? opened[n] : NULL, &spot);
    for (i = 0; i < nfiles; i++)
        if (current && files[i] == opened[current])
            cur = i;
    if (want_split && other_n && opened[other_n]) {
        Buffer *ob = opened[other_n];
        Place p;
        memset(&p, 0, sizeof p);
        p.cy = clamp(other.line - 1, 0, ob->n - 1);
        p.cx = clamp(other.column - 1, 0, ob->ln[p.cy].len);
        p.top = clamp(other.top - 1, 0, ob->n - 1);
        p.want = p.cx;
        view_restore(ob, &p, want_active);
    }
    return count;
}

int session_load(void)
{
    return load(MAXSES);
}

/* At the start: the session of the project DE starts in, if any and if
 * the option is on. The file named on the command line, if one was,
 * says which project. */
void session_start(const char *named)
{
    session_find(named);
    load(named ? MAXSES - 1 : MAXSES);     /* a place kept for the file named */
}
