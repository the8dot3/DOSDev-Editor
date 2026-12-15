/* DE - the Files panel: the project's folder as a list down the left
 * side of the screen, to see what is in it and open a file from it.
 *
 * Ctrl-E shows the panel and puts the keys in it; there, Up and Down
 * move, Enter opens a file or opens and closes a folder, Esc goes back to
 * the text (the panel stays), and Ctrl-E again takes the panel away.
 *
 * How it is made:
 *
 *   all[]    everything found under the project's folder, in the order
 *            it is listed: a folder, then what is in it, a step deeper.
 *            Read from disk by scan(), never kept longer than the next
 *            read (fp_changed asks for one).
 *   vis[]    the entries on show: all[] without what is inside a closed
 *            folder. The panel's lines are vis[top], vis[top + 1], ...
 *
 * The rules:
 *  F1 The panel only reads the disk. It never changes, renames or deletes
 *     a file: opening one is all it does.
 *  F2 The text's width is the screen less the panel (view_x and view_w in
 *     VIEW.C ask fp_width), so nothing of the text is ever under it.
 *  F3 A folder's open or closed state is kept through a new read of the
 *     disk, by its name; so is the line that is lit, when it still exists. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "DE.H"

#define MAXENT 600              /* files and folders listed: a project, not a disk */
#define MAXDEPTH 4

typedef struct {
    char rel[DE_PATH];          /* its path from the project's folder: SRC/UTIL.C */
    unsigned char depth;        /* 0: in the project's folder itself */
    unsigned char dir, open;    /* a folder; and whether what is in it shows */
    unsigned char text;         /* a file DE opens (not a program, a picture, an archive...) */
} Entry;

static Entry *all;
static int nall;
static int vis[MAXENT], nvis;
static int shown, focus;        /* the panel is on the screen; the keys go to it */
static int sel, top;            /* the lit line and the first one shown, in vis[] */
static int stale = 1;           /* the disk may have changed: read it at the next paint */
static char root[DE_PATH];      /* the folder listed */
static char title[64];

int opt_files;                  /* DE.CFG's files=: the panel was showing when DE last ended */

/* How wide: enough for an 8.3 name two folders deep. A wide screen gives
 * it more; a narrow one (under 80 columns of text left) none at all. */
int fp_width(void)
{
    return !shown ? 0 : SC >= 100 ? 28 : 22;
}

int fp_focused(void) { return shown && focus; }
void fp_changed(void) { stale = 1; proj_forget(); }

static const char *leaf(const char *rel)
{
    const char *s = strrchr(rel, '/');
    return s ? s + 1 : rel;
}

/* Folders first, then files, each by name without regard to case: as DS
 * and most file lists show a folder. */
static int by_kind_and_name(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    const char *p = x->rel, *q = y->rel;
    if (x->dir != y->dir)
        return y->dir - x->dir;
    for (; *p && *q; p++, q++) {
        int d = toupper((unsigned char)*p) - toupper((unsigned char)*q);
        if (d) return d;
    }
    return (unsigned char)*p - (unsigned char)*q;
}

/* Was this folder open before the disk was read again (F3)? A folder
 * seen for the first time is open, except the ones that hold what you
 * don't write yourself: a build's objects, the libraries a project
 * keeps, its screenshots. */
static int was_open(const Entry *old, int nold, const char *rel, int depth)
{
    int i;
    for (i = 0; i < nold; i++)
        if (old[i].dir && !strcmp(old[i].rel, rel))
            return old[i].open;
    if (depth > 0)
        return 0;
    return !eq_nocase(rel, "LIBS") && !eq_nocase(rel, "OBJ") && !eq_nocase(rel, "SHOTS");
}

/* One folder's entries into all[], sorted, each folder followed at once
 * by what is in it: so all[] is in the order the panel lists it. */
static void scan(const char *dir, const char *rel, int depth, const Entry *old, int nold)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    Entry *mine;
    int n = 0, i;
    if (!d)
        return;
    mine = malloc(sizeof *mine * 200);
    if (!mine) {
        closedir(d);
        return;
    }
    while ((e = readdir(d)) != NULL && n < 200) {
        char p[DE_PATH];
        Entry *m = &mine[n];
        if (e->d_name[0] == '.' || strlen(dir) + strlen(e->d_name) + 2 > DE_PATH
            || strlen(rel) + strlen(e->d_name) + 2 > DE_PATH)
            continue;                              /* . and .., and names too long to open */
        path_join(dir, e->d_name, p);
        if (rel[0]) sprintf(m->rel, "%s/%s", rel, e->d_name);
        else strcpy(m->rel, e->d_name);
        m->depth = (unsigned char)depth;
        m->dir = (unsigned char)is_dir_entry(e, p);    /* (the listing says which: the disk isn't asked again) */
        m->open = 0;
        m->text = !m->dir && !ext_is(e->d_name, " EXE COM O OBJ LIB A ZIP 7Z GZ TGZ IMG IMA BIN DLL OVL PNG BMP GIF PCX JPG WAV MID ANI SPR $$$ ");
        n++;
    }
    closedir(d);
    qsort(mine, n, sizeof *mine, by_kind_and_name);
    for (i = 0; i < n && nall < MAXENT; i++) {
        all[nall] = mine[i];
        if (mine[i].dir) {
            char p[DE_PATH];
            Entry *me = &all[nall++];
            me->open = (unsigned char)was_open(old, nold, me->rel, depth);
            path_join(dir, leaf(me->rel), p);
            if (depth + 1 < MAXDEPTH)
                scan(p, mine[i].rel, depth + 1, old, nold);
        } else
            nall++;
    }
    free(mine);
}

/* vis[] from all[]: what is inside a closed folder is passed over. */
static void lay_out(void)
{
    int i, closed = -1;                 /* the depth of the closed folder we are inside; -1: none */
    nvis = 0;
    for (i = 0; i < nall; i++) {
        if (closed >= 0 && all[i].depth > closed)
            continue;
        closed = all[i].dir && !all[i].open ? all[i].depth : -1;
        vis[nvis++] = i;
    }
    if (sel >= nvis) sel = nvis - 1;
    if (sel < 0) sel = 0;
}

/* The line of the entry called rel, or -1 when it isn't on show. */
static int line_of(const char *rel)
{
    int i;
    for (i = 0; i < nvis; i++)
        if (eq_nocase(all[vis[i]].rel, rel))
            return i;
    return -1;
}

/* Reads the project's folder again: the project of the file being
 * edited, or that file's own folder when it has none. */
static void read_disk(void)
{
    Project p;
    Entry *old = all;
    int nold = nall, at;
    char lit[DE_PATH] = "";
    if (nvis > 0 && sel < nvis)
        strcpy(lit, all[vis[sel]].rel);
    proj_find(B_CUR, &p);
    if (strcmp(root, p.dir)) {          /* another project: nothing of the old one counts */
        nold = 0;
        lit[0] = 0;
        top = 0;
    }
    snprintf(root, sizeof root, "%s", p.dir);
    snprintf(title, sizeof title, "%s", p.name[0] ? p.name : "Files");
    all = malloc(sizeof *all * MAXENT);
    nall = 0;
    if (all)
        scan(root, "", 0, old, nold);
    free(old);
    lay_out();
    at = lit[0] ? line_of(lit) : -1;
    if (at >= 0) sel = at;
    stale = 0;
}

/* The file being edited, as the panel names it: its path from root, or
 * NULL when it isn't in the folder listed. */
static const char *current_rel(void)
{
    const char *path = B_CUR->path;
    size_t n = strlen(root);
    if (!path[0] || strlen(path) <= n + 1 || strncasecmp(path, root, n))
        return NULL;
    if (path[n] != '/' && path[n] != '\\')
        return NULL;
    return path + n + 1;
}

static int same_file(const char *rel, const char *other)
{
    for (; *rel && *other; rel++, other++) {
        int a = *rel == '\\' ? '/' : toupper((unsigned char)*rel);
        int b = *other == '\\' ? '/' : toupper((unsigned char)*other);
        if (a != b) return 0;
    }
    return !*rel && !*other;
}

/* Is the file open in DE with changes not saved? (Its star in the list.) */
static int changed(const char *rel)
{
    char full[DE_PATH];
    int i;
    path_join(root, rel, full);
    for (i = 0; i < nfiles; i++)
        if (files[i]->path[0] && same_file(files[i]->path, full))
            return buf_modified(files[i]);
    return 0;
}

static int rows(void) { return SR - 4; }        /* lines of the list: the frame takes two */

static void keep_in_sight(void)
{
    if (sel < top) top = sel;
    if (sel >= top + rows()) top = sel - rows() + 1;
    if (top > nvis - rows()) top = nvis - rows();
    if (top < 0) top = 0;
}

/* ---- what the keys do ---------------------------------------------------------- */

static void open_selected(void)
{
    Entry *e;
    char full[DE_PATH];
    if (sel >= nvis)
        return;
    e = &all[vis[sel]];
    if (e->dir) {
        e->open = !e->open;
        lay_out();
        return;
    }
    if (!e->text) {
        ed_message(0, "%s isn't text: DE doesn't open it. (DS shows what it is: F3 there.)", leaf(e->rel));
        return;
    }
    path_join(root, e->rel, full);
    ed_mark();                          /* Alt-Left comes back to where you were */
    if (ed_open(full, 0) == 0)
        focus = 0;                      /* the keys go to the file just opened */
}

void fp_toggle(void)
{
    if (shown && focus) {               /* Ctrl-E in the panel: away with it */
        shown = focus = opt_files = 0;
        return;
    }
    if (!shown && SC < 80) {
        ed_message(1, "The screen is too narrow for the Files panel (%d columns).", SC);
        return;
    }
    shown = focus = opt_files = 1;
    stale = 1;
    ed_message(0, "Files: Enter opens, Esc goes back to the text, Ctrl-E again closes the panel.");
}

/* DE.CFG said the panel was showing: it is again, the keys in the text. */
void fp_restore(void)
{
    if (opt_files && SC >= 80) {
        shown = 1;
        focus = 0;
        stale = 1;
    }
}

/* A key while the panel has the keys. 1: it was the panel's. Keys with
 * Ctrl or Alt and the function keys go on to the editor, so the menus,
 * Build, Run and the rest work from here too; plain typing never
 * reaches the text. */
int fp_key(int k)
{
    if (!shown || !focus || k == DK_MOUSE)
        return 0;
    if (k == (KM_CTRL | 'E'))
        return 0;                       /* (C_FILES: fp_toggle) */
    switch (k) {
    case DK_UP: sel--; break;
    case DK_DOWN: sel++; break;
    case DK_PGUP: sel -= rows(); break;
    case DK_PGDN: sel += rows(); break;
    case DK_HOME: sel = 0; break;
    case DK_END: sel = nvis - 1; break;
    case DK_ENTER: open_selected(); break;
    case DK_RIGHT:                      /* into a folder: open it, or step to its first entry */
        if (sel < nvis && all[vis[sel]].dir) {
            if (!all[vis[sel]].open) open_selected();
            else sel++;
        }
        break;
    case DK_LEFT:                       /* out: close the folder, or go up to the one this is in */
        if (sel < nvis) {
            Entry *e = &all[vis[sel]];
            if (e->dir && e->open)
                open_selected();
            else if (e->depth > 0) {
                int i;
                for (i = sel - 1; i >= 0; i--)
                    if (all[vis[i]].depth < e->depth) { sel = i; break; }
            }
        }
        break;
    case DK_ESC: case DK_TAB:
        focus = 0;
        return 1;
    default:
        if (k >= 33 && k < 256) {       /* a letter: the next name that starts with it */
            int i;
            for (i = 1; i <= nvis; i++) {
                int at = (sel + i) % nvis;
                if (toupper((unsigned char)leaf(all[vis[at]].rel)[0]) == toupper(k)) { sel = at; break; }
            }
            return 1;
        }
        if (k == ' ' || k == DK_BACKSPACE || k == DK_DEL || k == DK_INS || (k & KM_SHIFT && (k & 0xFFF) < 0x100))
            return 1;                   /* would change the text: not from here */
        if (k & (KM_CTRL | KM_ALT) || ((k & 0xFFF) >= DK_F1 && (k & 0xFFF) <= DK_F12))
            return 0;
        return 1;
    }
    if (sel >= nvis) sel = nvis - 1;
    if (sel < 0) sel = 0;
    keep_in_sight();
    return 1;
}

/* The mouse: a press on a line opens it (a folder: opens or closes); the
 * wheel over the panel scrolls it. A press anywhere else gives the keys
 * back to the text. 1: the panel took it. */
int fp_mouse(void)
{
    int w = fp_width();
    if (!shown)
        return 0;
    if (mouse.col >= w || mouse.row < 1 || mouse.row > SR - 2) {
        if (mouse.event == M_PRESS)
            focus = 0;
        return 0;
    }
    if (mouse.event == M_WHEEL) {
        top += 3 * mouse.wheel;
        if (top > nvis - rows()) top = nvis - rows();
        if (top < 0) top = 0;
        return 1;
    }
    if (mouse.event == M_PRESS) {
        int at = top + mouse.row - 2;
        focus = 1;
        if (mouse.row >= 2 && mouse.row < 2 + rows() && at < nvis) {
            sel = at;
            open_selected();
        }
    }
    return 1;
}

/* Where the cursor goes while the panel has the keys: its lit line. */
int fp_cursor(int *row, int *col)
{
    if (!shown || !focus || !nvis)
        return 0;
    *row = 2 + sel - top;
    *col = 1;
    return 1;
}

/* ---- drawing ------------------------------------------------------------------- */

void fp_paint(void)
{
    int w = fp_width(), r, n = rows();
    const char *now;
    char t[64];
    if (!shown)
        return;
    if (SC < 80) {                      /* the screen was made narrower */
        shown = focus = 0;
        return;
    }
    {
        Project p;
        proj_find(B_CUR, &p);
        if (stale || strcmp(p.dir, root))
            read_disk();
    }
    now = current_rel();
    if (!focus && now) {                /* the lit line follows the file being edited */
        int at = line_of(now);
        if (at >= 0) sel = at;
    }
    keep_in_sight();
    border(1, 0, SR - 2, w, attr[A_FRAME], focus);
    fill(2, 1, n, w - 2, ' ', attr[A_TEXT]);
    snprintf(t, sizeof t, " %.*s ", w - 6, title);
    text(1, (w - (int)strlen(t)) / 2, t, attr[focus ? A_TITLE : A_FRAME], w - 4);
    for (r = 0; r < n && top + r < nvis; r++) {
        const Entry *e = &all[vis[top + r]];
        int lit = top + r == sel, is_cur = now && !e->dir && same_file(e->rel, now);
        int a = lit && focus ? attr[A_LISTSEL] : is_cur ? attr[A_TITLE]
              : e->dir ? attr[A_KEYWORD] : e->text ? attr[A_TEXT] : attr[A_COMMENT];
        int x = 1 + e->depth * 2, room = w - 2 - e->depth * 2;
        char line[DE_PATH + 4];
        if (lit && focus)
            fill(2 + r, 1, 1, w - 2, ' ', a);
        if (e->dir)
            snprintf(line, sizeof line, "%c%s", e->open ? 0x1F : 0x10, leaf(e->rel));   /* a triangle: down, open */
        else
            snprintf(line, sizeof line, "%c%s", !lit && is_cur ? 0x10 : changed(e->rel) ? '*' : ' ', leaf(e->rel));
        if (room > 0)
            text(2 + r, x, line, a, room);
    }
    if (!nvis)
        text(2, 2, "(nothing here)", attr[A_COMMENT], w - 4);
    if (top > 0) put(2, w - 1, CH_UP, attr[A_FRAME]);
    if (top + n < nvis) put(1 + n, w - 1, CH_DOWN, attr[A_FRAME]);
}
