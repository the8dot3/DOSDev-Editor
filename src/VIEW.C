/* DE - two views side by side. A Buffer is a file in memory; a view is a
 * window onto one: which buffer, and where in it the cursor, the scroll
 * and the selection are. Two views may show two files, or the same one.
 *
 * The view that keys go to, the active one, always shows files[cur], and
 * its place is the one in that Buffer (cy, cx, top ...), as when there is
 * only one view: so the whole editor works on it as before. The other
 * view keeps its own Place here, and is drawn by putting that place into
 * its buffer for the time it takes to draw it. */
#include <string.h>
#include "DE.H"

int split, active;
static Buffer *other_b;            /* what the other view shows */
static Place other;                /* ... and where in it */
static int drawing = -1;           /* the view being drawn now, -1: none (the active one is worked in) */

static void get_place(const Buffer *b, Place *p)
{
    p->cy = b->cy;
    p->cx = b->cx;
    p->want = b->want;
    p->top = b->top;
    p->left = b->left;
    p->sel = b->sel;
    p->sy = b->sy;
    p->sx = b->sx;
}

static void set_place(Buffer *b, const Place *p)
{
    b->cy = p->cy;
    b->cx = p->cx;
    b->want = p->want;
    b->top = p->top;
    b->left = p->left;
    b->sel = p->sel;
    b->sy = p->sy;
    b->sx = p->sx;
}

/* A place inside its file, after the file changed under it; the view
 * is not scrolled to the cursor (the wheel may have moved it away). */
static void clamp_place(Buffer *b)
{
    if (b->cy > b->n - 1) b->cy = b->n - 1;
    if (b->cy < 0) b->cy = 0;
    if (b->cx > b->ln[b->cy].len) b->cx = b->ln[b->cy].len;
    if (b->sy > b->n - 1) b->sy = b->n - 1;
    if (b->sy < 0) b->sy = 0;
    if (b->sx > b->ln[b->sy].len) b->sx = b->ln[b->sy].len;
    if (b->top > b->n - 1) b->top = b->n - 1;
    if (b->top < 0) b->top = 0;
}

void view_init(void)
{
    split = active = 0;
    other_b = NULL;
}

Buffer *view_other_buffer(void) { return split ? other_b : NULL; }
const Place *view_other_place(void) { return &other; }

/* Where a view is: the left one is the first half of the screen, the
 * right one the rest. Each has its own frame. */
static int which(void) { return drawing >= 0 ? drawing : active; }
/* The Files panel, when it shows, has the screen's first columns (FILES.C,
 * rule F2): the views share what is left. */
/* The lesson, when it shows beside the text, has the last columns (LEARN.C). */
static int room(void) { return SC - fp_width() - lp_width(); }
static int mid(void) { return fp_width() + room() / 2; }     /* the right view's first column */
int view_x(void) { return split && which() ? mid() : fp_width(); }
int view_w(void) { return !split ? room() : which() ? room() - room() / 2 : room() / 2; }

static int fits(void)
{
    return room() / 2 - 2 >= MIN_VIEW;
}

void view_split(void)
{
    if (split) {
        split = active = 0;
        other_b = NULL;
        return;
    }
    if (!fits()) {
        ed_message(1, "The screen is too narrow for two views (%d columns): Options > Screen size.", SC);
        return;
    }
    split = 1;
    active = 0;
    other_b = files[cur];              /* both show this file, at the same place */
    get_place(other_b, &other);
}

/* The other view becomes the active one: swap the two places. */
static void swap_views(void)
{
    Place now;
    Buffer *b = files[cur];
    int i;
    get_place(b, &now);
    for (i = 0; i < nfiles; i++)
        if (files[i] == other_b)
            cur = i;
    set_place(files[cur], &other);
    other_b = b;
    other = now;
    active = !active;
}

/* By a key: the view shows its cursor (the wheel may have scrolled it
 * away, and the file may have shrunk under it in a reload). */
void view_other(void)
{
    if (!split)
        return;
    swap_views();
    ed_follow(files[cur]);
}

/* By a press of the mouse in it: the view stays scrolled where it is, so
 * the press lands on the line under the pointer. */
int view_hit(int row, int col)
{
    if (!split || row < 1 || row > SR - 2 || (col >= mid()) == active)
        return 0;
    swap_views();
    clamp_place(files[cur]);
    return 1;
}

/* The wheel turned over the other view: it scrolls, its cursor where it
 * was; the active view stays the active one. */
int view_wheel(int col, int lines)
{
    if (!split || (col >= mid()) == active)
        return 0;
    other.top += lines;                /* only the view moves, as in the active one */
    if (other.top > other_b->n - 1)
        other.top = other_b->n - 1;
    if (other.top < 0)
        other.top = 0;
    return 1;
}

/* Text was inserted (from l1, c1 to l2, c2) or deleted (from l1, c1 to
 * l2, c2, as they were) in b. If the other view shows b, its cursor and
 * selection stay on the same text, and its top line on the same line. */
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

void view_moved(Buffer *b, int ins, int l1, int c1, int l2, int c2)
{
    int t = 0;
    if (!split || b != other_b || drawing >= 0)
        return;
    shift(ins, l1, c1, l2, c2, &other.cy, &other.cx);
    shift(ins, l1, c1, l2, c2, &other.sy, &other.sx);
    if (other.top > l1)
        shift(ins, l1, c1, l2, c2, &other.top, &t);
}

void view_forget(Buffer *b)
{
    int i;
    if (!split || other_b != b)
        return;
    for (i = 0; i < nfiles; i++)
        if (files[i] != b) {
            other_b = files[i];
            get_place(other_b, &other);
            return;
        }
    view_split();                          /* nothing else to show: one view */
}

/* A session read back: the other view shows b, there; act says which
 * view keys go to. Nothing if the screen is too narrow for two. */
void view_restore(Buffer *b, const Place *p, int act)
{
    if (!fits())
        return;
    split = 1;
    active = act != 0;
    other_b = b;
    other = *p;
}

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
