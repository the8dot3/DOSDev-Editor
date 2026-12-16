/* LEARN.C: the Learner in DE: a lesson, or a manual, beside the code.
 *
 * F4 shows something to read down the right side of the screen, a step
 * at a time, so the page being read and the code being written are on
 * one screen. On a screen too narrow for both, or with Shift-F4, it
 * takes the whole screen and Esc flips back.
 *
 * What it shows first is the lesson of the project being worked on: a
 * project made from a lesson or a course has the lesson's text in its
 * folder, as LESSON.MD. C, in the Learner, lists everything else there
 * is to read: the project's own notes, and the shelf, the lessons and
 * manuals DOSDev has put where DOS can see them (the folder named by
 * the environment variable DOSDEV_LEARN). Each keeps its own place, so
 * going from a lesson to a manual and back loses neither.
 *
 * The reading itself is not done here. DL.C (the DOSDev Learner's
 * core) finds the steps, lays a step out as lines of whatever width it
 * is given, and reads the shelf; this file only decides where the
 * lines go and in which colours. That is why the same lesson fits the
 * side panel and the full screen: the two differ in one number.
 *
 * The rules:
 *   L1  The panel follows the Files panel's manners (FILES.C): F4 shows
 *       it with the keys in it, Esc or Tab gives the keys back to the
 *       text and leaves it showing, F4 from inside takes it away.
 *   L2  Alt-. and Alt-, go to the next step and the one before from
 *       anywhere, so the hands need not leave the code to turn a page.
 *   L3  A place (which step, and the furthest reached) is kept each
 *       time it changes: a project's own documents' in the project's
 *       folder (LESSON.PLC), the shelf's in the shelf's (PLACES.DL).
 *       DOSDev reads the same files to show how far each is read.
 *   L4  It never changes a file of the project, and typing never
 *       reaches the text while the keys are in it.
 *   L5  The lesson is the project's: when the file being edited is in
 *       another project, that project's lesson takes its place. A
 *       manual or a lesson from the shelf stays, whatever is edited.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "DE.H"
#include "DL.H"

#define LESSON "LESSON.MD"
#define PLACES "LESSON.PLC"         /* the places of a project's own documents */
#define SHELF_PLACES "PLACES.DL"    /* ... of the shelf's */
#define MAXITEMS 400

/* A line of the list of what there is to read: a heading, or a
 * document with where it is and where its place is kept. */
typedef struct {
    char title[64];
    char path[DE_PATH], places[DE_PATH], key[96];
    int head;           /* a heading, not a document */
    int project;        /* one of the project's own (rule L5) */
} Item;

static DL_Doc *doc;             /* what is being read; NULL: nothing yet */
static Item now;                /* ... and where it came from */
static char dir[DE_PATH];       /* the project folder last looked in */
static int shown, focus, full;  /* on the screen; the keys go to it; it has the whole screen */
static int step, furthest, top; /* the step, the furthest one reached, the first line shown */
static int laid_step = -1, laid_w;   /* what the last layout was for */
int opt_lesson;                 /* DE.SES's lesson=: the project's lesson was beside the text when DE was left */

static Item *items;             /* the list, when it is showing */
static int nitems, listing, sel, ltop;

/* How wide beside the code: about a third of a wide screen. */
static int beside_w(void) { return SC >= 132 ? 46 : 38; }

/* Is there room beside the code? The views must keep their least width
 * (two of them when the text is split), with the Files panel's columns
 * taken first. */
static int fits(void)
{
    int left = SC - fp_width() - beside_w();
    return SC >= 100 && left >= (split ? 2 * (MIN_VIEW + 2) : MIN_VIEW + 2);
}

/* How it shows now: 0 not at all, 1 beside, 2 the whole screen. One
 * that no longer fits beside (the Files panel opened, the text was
 * split) waits unseen until there is room again, unless the keys are
 * in it: then it is given the whole screen instead. */
static int how(void)
{
    if (!shown || (!doc && !listing))
        return 0;
    if (full)
        return 2;
    return fits() ? 1 : focus ? 2 : 0;
}

int lp_width(void) { return how() == 1 ? beside_w() : 0; }
int lp_focused(void) { return how() && focus; }

static void keep_place(void)
{
    if (step > furthest)
        furthest = step;
    dl_place_set(now.places, now.key, step, furthest);   /* (a disk that can't be written: the place is lost, no more) */
}

static int exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* Opens a document to read, at the place it was left. 0: it is open. */
static int open_item(const Item *it)
{
    DL_Doc *d = dl_load(it->path);
    if (!d) {
        ed_message(1, "Can't read %s.", it->path);
        return -1;
    }
    dl_free(doc);
    doc = d;
    now = *it;
    dl_place_get(now.places, now.key, &step, &furthest);
    if (step >= dl_steps(doc))
        step = dl_steps(doc) - 1;
    top = 0;
    laid_step = -1;
    listing = 0;
    return 0;
}

/* One of the project's own documents as an item. 1: the file is there. */
static int project_item(Item *it, const char *name, const char *title)
{
    memset(it, 0, sizeof *it);
    if (!dir[0])
        return 0;
    path_join(dir, name, it->path);
    if (!exists(it->path))
        return 0;
    path_join(dir, PLACES, it->places);
    snprintf(it->key, sizeof it->key, "%s", name);
    snprintf(it->title, sizeof it->title, "%s", title);
    it->project = 1;
    return 1;
}

static void add_head(const char *title)
{
    if (nitems < MAXITEMS) {
        memset(&items[nitems], 0, sizeof items[nitems]);
        snprintf(items[nitems].title, sizeof items[nitems].title, "%s", title);
        items[nitems++].head = 1;
    }
}

/* Makes the list: the project's own documents, then the shelf, each
 * group under its heading. It is made again each time it is shown,
 * since the project may have changed. */
static void build_list(void)
{
    const char *shelf_dir = getenv("DOSDEV_LEARN");
    DL_Shelf *shelf;
    Item it;
    int i, first;
    if (!items)
        items = malloc(MAXITEMS * sizeof *items);
    nitems = 0;
    if (!items)
        return;
    first = 1;
    {
        static const char *const own[][2] = {
            { LESSON, "Its lesson" }, { "README.TXT", "README.TXT" }, { "README.MD", "README.MD" }, { "NOTES.TXT", "NOTES.TXT" }
        };
        for (i = 0; i < (int)(sizeof own / sizeof own[0]); i++)
            if (project_item(&it, own[i][0], own[i][1]) && nitems < MAXITEMS - 1) {
                if (first)
                    add_head("This project");
                first = 0;
                items[nitems++] = it;
            }
    }
    shelf = shelf_dir && shelf_dir[0] ? dl_shelf_load(shelf_dir) : NULL;
    if (shelf) {
        const char *group = "";
        for (i = 0; i < dl_shelf_count(shelf) && nitems < MAXITEMS - 1; i++) {
            const DL_Entry *e = dl_shelf_entry(shelf, i);
            if (strcmp(e->group, group)) {
                group = e->group;
                add_head(group);
            }
            memset(&it, 0, sizeof it);
            snprintf(it.title, sizeof it.title, "%s", e->title);
            snprintf(it.path, sizeof it.path, "%s", e->path);
            path_join(shelf_dir, SHELF_PLACES, it.places);
            snprintf(it.key, sizeof it.key, "%s", e->key);
            items[nitems++] = it;
        }
        dl_shelf_free(shelf);
    }
    /* The lit line: what is being read, or the first document. */
    sel = -1;
    for (i = 0; i < nitems; i++)
        if (!items[i].head && (sel < 0 || (doc && !strcmp(items[i].path, now.path) && strcmp(items[sel].path, now.path))))
            sel = i;
    if (sel < 0)
        sel = 0;
    ltop = 0;
}

static void show_list(void)
{
    build_list();
    listing = 1;
}

/* The project the current file is in. 1: it is another than last time. */
static int project_changed(void)
{
    Project p;
    proj_find(B_CUR, &p);
    if (!strcmp(p.dir, dir))
        return 0;
    snprintf(dir, sizeof dir, "%s", p.dir);
    return 1;
}

/* Something to show: what was being read; or the project's lesson; or
 * the list. 0: there is nothing at all to read. */
static int something(void)
{
    Item it;
    project_changed();
    if (doc || listing)
        return 1;
    if (project_item(&it, LESSON, "Its lesson") && open_item(&it) == 0)
        return 1;
    show_list();
    if (nitems)
        return 1;
    listing = 0;
    ed_message(1, "Nothing to read here: this project has no lesson (%s), and DOSDev's lessons and manuals are not on this computer.", LESSON);
    return 0;
}

static void go_step(int to)
{
    if (!doc)
        return;
    if (to >= dl_steps(doc))
        to = dl_steps(doc) - 1;
    if (to < 0)
        to = 0;
    if (to == step)
        return;
    step = to;
    top = 0;
    keep_place();
}

/* F4 (rule L1). */
void lp_toggle(void)
{
    if (how() && focus) {               /* from inside it: away */
        shown = focus = full = 0;
        return;
    }
    if (!something())
        return;
    shown = focus = 1;
    full = 0;
    ed_message(0, listing ? "Enter reads what is lit. Esc goes back to the text, F4 again closes this."
                          : "Arrows scroll, Left and Right turn the step, C lists what else there is to read, Esc goes back to the text.");
}

/* At DE's start (rule L6): a lesson not begun shows itself. A project
 * whose lesson has no place kept yet (no LESSON.PLC: no step of it was
 * ever turned) opens with the lesson beside the text, and the keys
 * still in the text. Once a step is turned, it waits for Alt-L like
 * anything else, unless it was beside the text when DE was last left
 * in this project (DE.SES says): then it is there again. Only where it fits beside the text: it never takes
 * the whole screen unasked. DOSDev counts on this: when it puts a new
 * lesson, or a course's next chapter, in a project, it takes the old
 * place file away, so the new one is there when DE opens. */
void lp_begin(void)
{
    Item it;
    project_changed();
    if (shown || !fits() || !project_item(&it, LESSON, "Its lesson") || (exists(it.places) && !opt_lesson) || open_item(&it))
        return;
    shown = 1;
    focus = full = 0;
    ed_message(0, "This project's lesson is beside the text: Alt-L goes into it (and closes it), Alt-. turns to its next step.");
}

/* For the session (rule L6): the project's own lesson is on the
 * screen now. DE.SES keeps it, and lp_begin brings it back. */
int lp_lesson_shown(void)
{
    Item it;
    return how() == 1 && !listing && doc && project_item(&it, LESSON, "Its lesson") && !strcmp(it.path, now.path);
}

/* Shift-F4: the whole screen, and back. */
void lp_flip(void)
{
    if (how() == 2 && full) {
        full = 0;
        focus = fits();                 /* back beside, the keys still in it; no room: back to the text */
        shown = focus;
        return;
    }
    if (!something())
        return;
    shown = focus = full = 1;
}

/* Alt-. and Alt-, (rule L2): the step turns, the keys stay where they are. */
void lp_step(int by)
{
    if (!something())
        return;
    if (!how()) {
        shown = 1;
        if (!fits())
            focus = 1;                  /* no room beside: it takes the screen, so the keys go with it */
    }
    if (!listing)
        go_step(step + by);
}

/* ---- where it is, and its lines ------------------------------------------------- */

/* Its frame: the first column and row, its width and height. */
static void place(int *x, int *y, int *w, int *h)
{
    *y = 1;
    if (how() == 2) {
        *x = 0;
        *w = SC;
        *h = SR - 2;
    } else {
        *w = beside_w();
        *x = SC - *w;
        *h = SR - 2 - dbg_rows();       /* the debugger's panel keeps its rows */
    }
}

/* The text's width and first column. On the whole screen the lines are
 * kept to a width that reads well, in the middle: a line of 130
 * characters is hard for the eye to follow back to its start. */
static void text_area(int *tx, int *tw)
{
    int x, y, w, h;
    place(&x, &y, &w, &h);
    *tw = w - 4;
    if (*tw > 76)
        *tw = 76;
    *tx = x + (w - *tw) / 2;
}

/* The rows of text: the frame takes two, the step's title two more. */
static int rows(void)
{
    int x, y, w, h;
    place(&x, &y, &w, &h);
    return h - 4 > 1 ? h - 4 : 1;
}

static int lay_out(void)
{
    int tx, tw;
    if (!doc)
        return 0;
    text_area(&tx, &tw);
    if (laid_step != step || laid_w != tw) {
        dl_layout(doc, step, tw);
        laid_step = step;
        laid_w = tw;
    }
    return dl_lines(doc);
}

static void scroll(int by)
{
    int n = lay_out();
    top += by;
    if (top > n - rows()) top = n - rows();
    if (top < 0) top = 0;
}

/* The list's rows: the frame takes two. */
static int list_rows(void)
{
    return rows() + 2;
}

/* Moves the lit line by `by` documents, stepping over the headings. */
static void list_move(int by)
{
    int dirn = by < 0 ? -1 : 1, left = by < 0 ? -by : by, at = sel;
    while (left > 0) {
        int next = at + dirn;
        while (next >= 0 && next < nitems && items[next].head)
            next += dirn;
        if (next < 0 || next >= nitems)
            break;
        at = next;
        left--;
    }
    sel = at;
    if (sel < ltop + 1) ltop = sel > 0 ? sel - 1 : 0;      /* (its heading stays in sight) */
    if (sel >= ltop + list_rows()) ltop = sel - list_rows() + 1;
}

/* ---- keys and the mouse --------------------------------------------------------- */

/* Esc and Tab: the keys go back to the text. On the whole screen that
 * means flipping back to the work. */
static void leave(void)
{
    focus = 0;
    if (how() != 1)
        shown = full = 0;
}

static int list_key(int k)
{
    switch (k) {
    case DK_UP: list_move(-1); break;
    case DK_DOWN: list_move(1); break;
    case DK_PGUP: list_move(-(list_rows() - 1)); break;
    case DK_PGDN: list_move(list_rows() - 1); break;
    case DK_HOME: list_move(-nitems); break;
    case DK_END: list_move(nitems); break;
    case DK_ENTER: case DK_RIGHT: case ' ':
        if (sel < nitems && !items[sel].head)
            open_item(&items[sel]);
        break;
    case DK_ESC:
        if (doc) listing = 0;           /* back to what was being read */
        else leave();
        break;
    case DK_TAB: leave(); break;
    default:
        if (k & (KM_CTRL | KM_ALT) || (KBASE(k) >= DK_F1 && KBASE(k) <= DK_F12))
            return 0;
        break;
    }
    return 1;
}

/* A key while the Learner has the keys. 1: it was the Learner's. As in
 * the Files panel, keys with Ctrl or Alt and the function keys go on to
 * the editor, so Build and Run work from here; typing does not reach
 * the text (rule L4). */
int lp_key(int k)
{
    if (!lp_focused() || k == DK_MOUSE)
        return 0;
    if (listing)
        return list_key(k);
    switch (k) {
    case DK_UP: scroll(-1); break;
    case DK_DOWN: scroll(1); break;
    case DK_PGUP: scroll(-(rows() - 1)); break;
    case DK_PGDN: case ' ':
        /* At the end of a step, the page key turns to the next one,
         * so a lesson can be read through with a single key. */
        if (top >= lay_out() - rows()) go_step(step + 1);
        else scroll(rows() - 1);
        break;
    case DK_HOME: top = 0; break;
    case DK_END: scroll(1 << 20); break;
    case DK_RIGHT: case DK_ENTER: go_step(step + 1); break;
    case DK_LEFT: case DK_BACKSPACE: go_step(step - 1); break;
    case 'c': case 'C': show_list(); break;
    case DK_ESC: case DK_TAB: leave(); break;
    default:
        if (k & (KM_CTRL | KM_ALT) || (KBASE(k) >= DK_F1 && KBASE(k) <= DK_F12))
            return 0;
        break;
    }
    return 1;
}

/* The wheel scrolls; a press inside gives the Learner the keys, and
 * one outside gives them back. Reading: a press on the bottom edge
 * turns the step (the left half back, the right half on), and one on
 * the top edge, where the title is, shows the list. In the list, a
 * press on a document opens it. */
int lp_mouse(void)
{
    int x, y, w, h;
    if (!how())
        return 0;
    place(&x, &y, &w, &h);
    if (mouse.col < x || mouse.col >= x + w || mouse.row < y || mouse.row >= y + h) {
        if (mouse.event == M_PRESS)
            focus = 0;
        return 0;
    }
    if (mouse.event == M_WHEEL) {
        if (listing) {
            ltop += 3 * mouse.wheel;
            if (ltop > nitems - list_rows()) ltop = nitems - list_rows();
            if (ltop < 0) ltop = 0;
        } else {
            scroll(3 * mouse.wheel);
        }
    } else if (mouse.event == M_PRESS) {
        focus = 1;
        if (listing) {
            int at = ltop + mouse.row - (y + 1);
            if (mouse.row > y && mouse.row < y + h - 1 && at < nitems && !items[at].head) {
                sel = at;
                open_item(&items[at]);
            }
        } else if (mouse.row == y + h - 1) {
            go_step(step + (mouse.col < x + w / 2 ? -1 : 1));
        } else if (mouse.row == y) {
            show_list();
        }
    }
    return 1;
}

int lp_cursor(int *row, int *col)
{
    int tx, tw;
    if (!lp_focused())
        return 0;
    text_area(&tx, &tw);
    *row = listing ? 2 + sel - ltop : 2;
    *col = tx;
    return 1;
}

/* ---- drawing -------------------------------------------------------------------- */

/* DL says what each character is; these are DE's colours for them. A
 * code panel is drawn in the editor's own colours, so code in a lesson
 * looks like the code beside it. */
static int colour(int style, int row)
{
    if (row == DL_ROW_OUTPUT)
        return 0x07;                    /* what a program prints: grey on black, as DOS shows it */
    if (row == DL_ROW_FILE)
        return attr[A_GUTTERCUR];
    if (row == DL_ROW_CODE)
        return attr[style == DL_ADD ? A_STRING : style == DL_DEL ? A_COMMENT : A_TEXT];
    switch (style) {
    case DL_STRONG: case DL_SOFT: case DL_HEAD: return attr[A_HELPHEAD];
    case DL_CODE: {
        /* A name in a sentence: on the page's own background, in the
         * colour the code panels are filled with, so it reads as code
         * without being a block in the middle of the words. (A theme
         * where the two are one colour shows it as strong instead.) */
        int page = attr[A_HELP] >> 4 & 7, ink = attr[A_TEXT] >> 4 & 7;
        return ink == page ? attr[A_HELPHEAD] : (attr[A_HELP] & 0xF0) | ink;
    }
    case DL_NOTE: return attr[A_HELPHEAD];
    default: return attr[A_HELP];
    }
}

/* Before anything is drawn (rule L5): when the file being edited is in
 * another project, that project's lesson takes the place of the old
 * one's, and a project without one shows the list. This must be
 * settled before the views are drawn, since they are as wide as the
 * panel leaves them. */
void lp_follow(void)
{
    Item it;
    if (!shown || !project_changed())
        return;
    if (listing)
        build_list();
    else if (doc && now.project) {
        if (!project_item(&it, LESSON, "Its lesson") || open_item(&it)) {
            dl_free(doc);
            doc = NULL;
            show_list();
            if (!nitems)
                shown = focus = full = listing = 0;
        }
    }
}

static void paint_list(int x, int y, int w, int h, int tx, int tw)
{
    int r;
    text(y, x + (w - 9) / 2, " Learner ", attr[focus ? A_TITLE : A_FRAME], -1);
    for (r = 0; r < h - 2 && ltop + r < nitems; r++) {
        const Item *it = &items[ltop + r];
        int lit = ltop + r == sel && !it->head;
        int reading = doc && !it->head && !strcmp(it->path, now.path);
        if (it->head) {
            text(y + 1 + r, tx, it->title, attr[A_HELPHEAD], tw);
            continue;
        }
        if (lit && focus)
            fill(y + 1 + r, tx, 1, tw, ' ', attr[A_LISTSEL]);
        if (reading)
            put(y + 1 + r, tx, 0x10, attr[lit && focus ? A_LISTSEL : A_HELPHEAD]);   /* an arrow: the one being read */
        text(y + 1 + r, tx + 2, it->title, attr[lit && focus ? A_LISTSEL : A_HELP], tw - 2);
    }
    if (ltop > 0) put(y + 1, x + w - 1, CH_UP, attr[A_FRAME]);
    if (ltop + h - 2 < nitems) put(y + h - 2, x + w - 1, CH_DOWN, attr[A_FRAME]);
    text(y + h - 1, x + 2, doc ? " Enter Read  Esc Back " : " Enter Read ", attr[A_FRAME], w - 4);
}

void lp_paint(void)
{
    int x, y, w, h, tx, tw, n, r, i, steps;
    char t[160];
    const char *kind;
    if (!how())
        return;
    place(&x, &y, &w, &h);
    text_area(&tx, &tw);
    border(y, x, h, w, attr[A_FRAME], focus);
    fill(y + 1, x + 1, h - 2, w - 2, ' ', attr[A_HELP]);
    if (listing) {
        paint_list(x, y, w, h, tx, tw);
        return;
    }
    n = lay_out();
    scroll(0);                          /* (the screen's size may have changed) */
    steps = dl_steps(doc);
    snprintf(t, sizeof t, " %.*s ", w - 8, dl_title(doc)[0] ? dl_title(doc) : now.title);
    text(y, x + (w - (int)strlen(t)) / 2, t, attr[focus ? A_TITLE : A_FRAME], w - 4);

    /* The step's own line: what kind it is, then its title. */
    kind = dl_kind_name(dl_step_kind(doc, step));
    i = 0;
    if (kind[0])
        i = text(y + 1, tx, kind, attr[A_HELPHEAD], tw) + 2;
    if (i < tw)
        text(y + 1, tx + i, dl_step_title(doc, step), attr[A_HELP], tw - i);

    for (r = 0; r < rows() && top + r < n; r++) {
        const DL_Line *l = dl_line(doc, top + r);
        /* A panel's rows are coloured across the whole width, and a
         * little past it each side, so the panel reads as one block. */
        if (l->row != DL_ROW_TEXT)
            fill(y + 3 + r, tx - 1, 1, tw + 2, ' ', colour(DL_TEXT, l->row));
        for (i = 0; i < l->len; i++)
            put(y + 3 + r, tx + i, l->text[i], colour(l->style[i], l->row));
        if (l->more)
            put(y + 3 + r, tx - 1, 0x1A, attr[A_COMMENT]);    /* an arrow: the same line of code, carried on */
    }
    if (top > 0) put(y + 3, x + w - 1, CH_UP, attr[A_FRAME]);
    if (top + rows() < n) put(y + 2 + rows(), x + w - 1, CH_DOWN, attr[A_FRAME]);

    /* The bottom edge: back, where in the document, on. */
    snprintf(t, sizeof t, " %d/%d ", step + 1, steps);
    text(y + h - 1, x + (w - (int)strlen(t)) / 2, t, attr[A_FRAME], -1);
    if (step > 0)
        text(y + h - 1, x + 2, " \x11 Alt-, ", attr[A_FRAME], -1);
    if (step < steps - 1)
        text(y + h - 1, x + w - 11, " Alt-. \x10 ", attr[A_FRAME], -1);
}

/* For the tests, and for DE's end: forget everything. */
void lp_reset(void)
{
    dl_free(doc);
    doc = NULL;
    free(items);
    items = NULL;
    nitems = 0;
    dir[0] = 0;
    shown = focus = full = listing = 0;
    step = furthest = top = sel = ltop = 0;
    laid_step = -1;
}
