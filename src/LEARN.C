/* LEARN.C: the lesson beside the code.
 *
 * A project made from a lesson or a course has the lesson's text in its
 * folder, as LESSON.MD. F4 shows it down the right side of the screen,
 * a step at a time, so the page being read and the code being written
 * are on one screen. On a screen too narrow for both, or with
 * Shift-F4, the lesson takes the whole screen and Esc flips back.
 *
 * The reading itself is not done here. DL.C (the DOSDev Learner's core,
 * shared with the Toolkit) finds the steps and lays a step out as lines
 * of whatever width it is given; this file only decides where the
 * lines go and in which colours. That is why the same lesson fits the
 * side panel and the full screen: the two differ in one number.
 *
 * The rules:
 *   L1  The panel follows the Files panel's manners (FILES.C): F4 shows
 *       it with the keys in it, Esc or Tab gives the keys back to the
 *       text and leaves it showing, F4 from inside takes it away.
 *   L2  Alt-. and Alt-, go to the next step and the one before from
 *       anywhere, so the hands need not leave the code to turn a page.
 *   L3  The place (which step, and the furthest reached) is kept in
 *       the project's folder, in LESSON.PLC, each time it changes:
 *       DOSDev reads the same file to show how far the lesson is read.
 *   L4  It never changes a file of the project, and typing never
 *       reaches the text while the keys are in it.
 */
#include <stdio.h>
#include <string.h>
#include "DE.H"
#include "DL.H"

#define LESSON "LESSON.MD"
#define PLACES "LESSON.PLC"

static DL_Doc *doc;
static char dir[DE_PATH];       /* the project folder the lesson was read from */
static int shown, focus, full;  /* on the screen; the keys go to it; it has the whole screen */
static int step, furthest, top; /* the step, the furthest one reached, the first line shown */
static int laid_step = -1, laid_w;   /* what the last layout was for */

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

/* How it shows now: 0 not at all, 1 beside, 2 the whole screen. A
 * lesson that no longer fits beside (the Files panel opened, the text
 * was split) waits unseen until there is room again, unless the keys
 * are in it: then it is given the whole screen instead. */
static int how(void)
{
    if (!shown || !doc)
        return 0;
    if (full)
        return 2;
    return fits() ? 1 : focus ? 2 : 0;
}

int lp_width(void) { return how() == 1 ? beside_w() : 0; }
int lp_focused(void) { return how() && focus; }

static void keep_place(void)
{
    char path[DE_PATH];
    if (step > furthest)
        furthest = step;
    path_join(dir, PLACES, path);
    dl_place_set(path, LESSON, step, furthest);   /* (a disk that can't be written: the place is lost, no more) */
}

/* Reads the lesson of the project the current file is in. 1: there is
 * one. It is read again when the file being edited is in another
 * project. */
static int find_lesson(void)
{
    Project p;
    char path[DE_PATH];
    proj_find(B_CUR, &p);
    if (doc && !strcmp(p.dir, dir))
        return 1;
    dl_free(doc);
    doc = NULL;
    snprintf(dir, sizeof dir, "%s", p.dir);
    if (!dir[0])
        return 0;
    path_join(dir, LESSON, path);
    doc = dl_load(path);
    if (!doc)
        return 0;
    path_join(dir, PLACES, path);
    dl_place_get(path, LESSON, &step, &furthest);
    if (step >= dl_steps(doc))
        step = dl_steps(doc) - 1;
    top = 0;
    laid_step = -1;
    return 1;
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

static int no_lesson(void)
{
    if (find_lesson())
        return 0;
    ed_message(1, "This project has no lesson (%s). A project made from a lesson in DOSDev's Learn has one.", LESSON);
    return 1;
}

/* F4 (rule L1). */
void lp_toggle(void)
{
    if (how() && focus) {               /* from inside it: away */
        shown = focus = full = 0;
        return;
    }
    if (no_lesson())
        return;
    shown = focus = 1;
    full = 0;
    ed_message(0, "Lesson: arrows scroll, Left and Right turn the step, Esc goes back to the text, F4 again closes it.");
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
    if (no_lesson())
        return;
    shown = focus = full = 1;
}

/* Alt-. and Alt-, (rule L2): the step turns, the keys stay where they are. */
void lp_step(int by)
{
    if (no_lesson())
        return;
    if (!how()) {
        shown = 1;
        if (!fits())
            focus = 1;                  /* no room beside: it takes the screen, so the keys go with it */
    }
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

/* ---- keys and the mouse --------------------------------------------------------- */

/* A key while the lesson has the keys. 1: it was the lesson's. As in
 * the Files panel, keys with Ctrl or Alt and the function keys go on to
 * the editor, so Build and Run work from here; typing does not reach
 * the text (rule L4). */
int lp_key(int k)
{
    if (!lp_focused() || k == DK_MOUSE)
        return 0;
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
    case DK_ESC: case DK_TAB:
        focus = 0;
        if (how() != 1)                 /* it had the whole screen: flip back to the work */
            shown = full = 0;
        break;
    default:
        if (k & (KM_CTRL | KM_ALT) || (KBASE(k) >= DK_F1 && KBASE(k) <= DK_F12))
            return 0;
        break;
    }
    return 1;
}

/* The wheel over the lesson scrolls it; a press on its bottom edge
 * turns the step (the left half back, the right half on); a press
 * inside gives it the keys, and one outside gives them back. */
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
    if (mouse.event == M_WHEEL)
        scroll(3 * mouse.wheel);
    else if (mouse.event == M_PRESS) {
        focus = 1;
        if (mouse.row == y + h - 1)
            go_step(step + (mouse.col < x + w / 2 ? -1 : 1));
    }
    return 1;
}

int lp_cursor(int *row, int *col)
{
    int tx, tw;
    if (!lp_focused())
        return 0;
    text_area(&tx, &tw);
    *row = 2;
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
    case DL_STRONG: case DL_HEAD: return attr[A_HELPHEAD];
    case DL_CODE: return attr[A_TEXT];
    case DL_NOTE: return attr[A_HELPHEAD];
    case DL_RULE: return attr[A_HELP];
    default: return attr[A_HELP];
    }
}

/* Before anything is drawn: the lesson is the project's, so when the
 * file being edited is in another project, its lesson takes over, and
 * a project without one has no panel. This must be settled before the
 * views are drawn, since they are as wide as the panel leaves them. */
void lp_follow(void)
{
    if (shown && !find_lesson())
        shown = focus = full = 0;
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
    n = lay_out();
    scroll(0);                          /* (the screen's size may have changed) */
    steps = dl_steps(doc);

    border(y, x, h, w, attr[A_FRAME], focus);
    fill(y + 1, x + 1, h - 2, w - 2, ' ', attr[A_HELP]);
    snprintf(t, sizeof t, " %.*s ", w - 8, dl_title(doc)[0] ? dl_title(doc) : "Lesson");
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

    /* The bottom edge: back, where in the lesson, on. */
    snprintf(t, sizeof t, " %d/%d ", step + 1, steps);
    text(y + h - 1, x + (w - (int)strlen(t)) / 2, t, attr[A_FRAME], -1);
    if (step > 0)
        text(y + h - 1, x + 2, " \x11 Alt-, ", attr[A_FRAME], -1);
    if (step < steps - 1)
        text(y + h - 1, x + w - 11, " Alt-. \x10 ", attr[A_FRAME], -1);
}

/* For the tests, and for DE's end: forget the lesson. */
void lp_reset(void)
{
    dl_free(doc);
    doc = NULL;
    dir[0] = 0;
    shown = focus = full = 0;
    step = furthest = top = 0;
    laid_step = -1;
}
