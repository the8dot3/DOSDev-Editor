/* DE tests: a platform for Linux that plays keys from a script and keeps
 * the last screen shown, in place of DOS.C. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "DE.H"
#define T_MOVE 0x7FFF

Mouse mouse;
int t_back_rows, t_back_cols;          /* Alt+F5 comes back at this size (0: as it was) */
int t_wheel = 1;                       /* the steps a wheel event turns: + down */
int t_keys[400000], t_nkeys, t_kpos, t_rows = 25, t_cols = 80, t_shift;
unsigned short t_screen[132 * 60], t_snap[132 * 60];
int t_crow, t_ccol, t_cursor, t_extra, t_snapped;
int t_batch, t_shows, t_repeat = -1;   /* keys come faster than drawing; screens shown; key repeat */
long t_ms;
char t_last_exec[512];
int t_execs, t_user_screens;

/* Where DE asked for the build's seconds, and what the screen showed
 * there when the build ran. */
int t_tick_row = -1, t_tick_col;
char t_tick_seen[16];

/* Commands run in the Linux shell here: the tests give shell commands. */
int t_rescans;                         /* DOSBox-X's RESCAN run (not here: counted) */

char t_exec_said[200];
char t_exec_back[32];                  /* DOSDEV_BACK as the last program run saw it */                 /* the line the last run without a log was shown under */
static char said_next[200];

void plat_exec_say(const char *line) { snprintf(said_next, sizeof said_next, "%s", line); }

int plat_exec(const char *cmd, const char *log)
{
    char c[1400];
    int st;
    snprintf(t_exec_back, sizeof t_exec_back, "%s", getenv("DOSDEV_BACK") ? getenv("DOSDEV_BACK") : "(unset)");
    if (!log) {
        snprintf(t_exec_said, sizeof t_exec_said, "%s", said_next);
        said_next[0] = 0;
    }
    if (!strncmp(cmd, "RESCAN ", 7)) {
        t_rescans++;
        return 0;
    }
    snprintf(t_last_exec, sizeof t_last_exec, "%s", cmd);
    t_execs++;
    t_tick_seen[0] = 0;
    if (log && t_tick_row >= 0) {
        int i;
        for (i = 0; i < 6; i++)
            t_tick_seen[i] = (char)(t_screen[t_tick_row * t_cols + t_tick_col + i] & 0xFF);
        t_tick_seen[6] = 0;
    }
    t_tick_row = -1;
    snprintf(c, sizeof c, "( %s ) > '%s' 2>&1 < /dev/null", cmd, log ? log : "/dev/null");
    st = system(c);
    return st == -1 ? -1 : WEXITSTATUS(st);
}

void plat_ticker(int row, int col)
{
    t_tick_row = row;
    t_tick_col = col;
}

/* The text of the screen the last program left (DJGPP's traceback ...). */
char t_user_text[4096];
int plat_user_text(char *out, int size)
{
    snprintf(out, size, "%s", t_user_text);
    return (int)strlen(out);
}

void plat_user_screen(void)
{
    t_user_screens++;
    if (t_back_rows) {
        t_rows = t_back_rows;
        t_cols = t_back_cols;
    }
}

/* The colours DE asked for: every call counted, the last set kept. */
int t_pal_calls, t_pal_set, t_pal_restores;
unsigned char t_pal[48];
void plat_palette(const unsigned char rgb[48])
{
    t_pal_calls++;
    if (rgb) {
        memcpy(t_pal, rgb, 48);
        t_pal_set = 1;
    } else {
        t_pal_set = 0;
        t_pal_restores++;
    }
}

void plat_fullpath(const char *in, char *out)
{
    char t[PATH_MAX], d[PATH_MAX];
    if (realpath(in, t))
        snprintf(out, DE_PATH, "%.250s", t);
    else if (in[0] == '/')
        snprintf(out, DE_PATH, "%s", in);
    else {
        if (!getcwd(d, sizeof d))
            d[0] = 0;
        snprintf(out, DE_PATH, "%.200s/%.50s", d, in);
    }
}

/* A name DOS would take as another file's without listing it so (a short
 * alias, LONGFI~1.C; a name cut to 8.3 where long names are off): t_alias[0]
 * stands for t_alias[1] in the same folder. */
char t_alias[2][64];

int plat_mtime(const char *path, long *out)
{
    struct stat st;
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    if (t_alias[0][0] && !strcmp(b, t_alias[0])) {
        char real[600];
        snprintf(real, sizeof real, "%.*s%s", (int)(b - path), path, t_alias[1]);
        if (stat(real, &st))
            return -1;
        *out = (long)st.st_mtime;
        return 0;
    }
    if (stat(path, &st))
        return -1;
    *out = (long)st.st_mtime;
    return 0;
}

/* The sizes an S3 card with a VESA BIOS offers (t_nsizes of them), and
 * how many times DE changed it. */
ScreenSize t_sizes[16] = {
    { 25, 80, "VGA" }, { 43, 80, "VGA" }, { 50, 80, "VGA" }, { 60, 80, "VESA 108h" },
    { 25, 132, "VESA 109h" }, { 43, 132, "VESA 10Ah" }, { 50, 132, "VESA 10Bh" }, { 60, 132, "VESA 10Ch" },
};
int t_nsizes = 8, t_size_sets;
int t_size_fail;                       /* the next changes fail, and leave DOS's 80 by 25, as DOS.C does */

int plat_sizes(ScreenSize *out, int max)
{
    int i;
    for (i = 0; i < t_nsizes && i < max; i++)
        out[i] = t_sizes[i];
    return i;
}

void plat_dos_size(int *rows, int *cols)
{
    *rows = 25;                        /* the stand-in's DOS: 80 by 25 */
    *cols = 80;
}

int plat_set_size(int rows, int cols)
{
    int i;
    if (t_size_fail) {
        t_rows = 25;
        t_cols = 80;
        return -1;
    }
    for (i = 0; i < t_nsizes; i++)
        if (t_sizes[i].rows == rows && t_sizes[i].cols == cols) {
            t_rows = rows;
            t_cols = cols;
            t_size_sets++;
            return 0;
        }
    return -1;
}

int plat_init(void) { return 0; }
void plat_done(void) {}
int plat_rows(void) { return t_rows; }
int plat_cols(void) { return t_cols; }
int plat_shift(void) { return t_shift; }
void plat_repeat(int fast) { t_repeat = fast; }

/* A clock that moves on 50 ms each time it's read, so timings end soon. */
long plat_ms(void) { return t_ms += 50; }

/* With t_batch, the script's keys are all already waiting, as when keys
 * come faster than the screen is drawn. */
int plat_pending(void) { return t_batch && t_kpos < t_nkeys; }

void plat_show(const unsigned short *cells, int row, int col, int cursor)
{
    memcpy(t_screen, cells, t_rows * t_cols * sizeof *cells);
    t_shows++;
    t_crow = row;
    t_ccol = col;
    t_cursor = cursor;
}

/* DE draws the mouse pointer itself (the driver's is never shown): one
 * cell, written straight to the screen when the mouse moves. */
int t_cells;
void plat_cell(int row, int col, unsigned short cell)
{
    if (row >= 0 && row < t_rows && col >= 0 && col < t_cols)
        t_screen[row * t_cols + col] = cell;
    t_cells++;
}

/* A mouse event is DK_MOUSE followed by its event, row and column.
 * T_MOVE, row, column: the mouse moves there, with no button (the script
 * goes on: it is no key). */
int plat_key(void)
{
    while (t_kpos < t_nkeys && t_keys[t_kpos] == T_MOVE) {
        scr_pointer(t_keys[t_kpos + 1], t_keys[t_kpos + 2]);
        t_kpos += 3;
    }
    if (t_kpos < t_nkeys) {
        int k = t_keys[t_kpos++];
        ed_awake();                    /* (a key, in a dialog too: no copy is written just after it) */
        if (k == DK_MOUSE) {
            mouse.event = t_keys[t_kpos++];
            mouse.wheel = mouse.event == M_WHEEL ? t_wheel : 0;
            mouse.row = t_keys[t_kpos++];
            mouse.col = t_keys[t_kpos++];
        }
        return k;
    }
    if (!t_extra) {
        /* What was on the screen when the script ran out (a menu or dialog
         * still open), for the tests to look at. */
        memcpy(t_snap, t_screen, sizeof t_snap);
        t_snapped = 1;
    }
    if (++t_extra > 2000) {
        fprintf(stderr, "test: a dialog kept asking for keys after the script ended\n");
        abort();
    }
    return DK_ESC;
}

/* The debugger's platform, on the host: no program can be loaded here
 * (DEBUG.C's stepping was tried in DOSBox-X; the tests cover what DE says
 * and refuses around it). */
int t_dbg_loads;                       /* a test may let a load "work": the program then ends at once */
int  plat_dbg_start(const char *exe) { (void)exe; return t_dbg_loads ? 0 : -1; }
int  plat_dbg_run(int one, int *code) { (void)one; *code = 7; return DBG_EXIT; }
void plat_dbg_regs(unsigned long reg[8], unsigned long *pc) { memset(reg, 0, 8 * sizeof reg[0]); *pc = 0; }
void plat_dbg_set_pc(unsigned long pc) { (void)pc; }
int  plat_dbg_read(unsigned long addr, void *buf, int n) { (void)addr; memset(buf, 0, (size_t)n); return 0; }
int  plat_dbg_write(unsigned long addr, const void *buf, int n) { (void)addr; (void)buf; (void)n; return 0; }
void plat_dbg_on_break(void (*fn)(void)) { (void)fn; }
void plat_dbg_end(void) { }
void plat_dbg_screen(int theirs) { (void)theirs; }
void plat_dbg_show(void) { }
