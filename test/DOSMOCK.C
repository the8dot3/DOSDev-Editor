/* DOS.C on Linux, against a pretend DOS. The calls DOS.C makes to DJGPP's
 * library and to the BIOS (through __dpmi_int) are answered here, and
 * each one that changes the machine is written down in a log, in order:
 * "crit+" (DE's critical-error handler in), "crit-" (DOS's back), "ctrlc0"
 * and "ctrlc1" (DJGPP's Ctrl+C off and on), "dac" (one colour register
 * written), "mode" (a video mode set), "font8" (the 8x8 font), "mouse-"
 * and "mouse+" (the driver's pointer hidden and shown), "mreset" (the
 * mouse driver reset, which hides its pointer), "vesa" (a VESA mode set),
 * "blink1", "screen" (DOS's screen put back), "clear", "kbdhead" (the
 * keyboard buffer emptied), "break" (the Ctrl+Break byte written), "run"
 * (a program run). The tests then check the order: that what DE changed
 * is put back before a program runs and when DE ends, and taken again
 * after. Made after TK's tests/DOSMOCK.C (the DOSDev Toolkit), as DE's
 * DOS.C now has TK's fixes.
 *
 * It cannot check that the BIOS, the VGA or a mouse driver do what DOS.C
 * expects of them: only a real DOS can. */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <sys/exceptn.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#include "DE.H"

static int passes, fails;
#define CHECK(cond, what) do { if (cond) passes++; else { fails++; printf("  FAIL  %s (line %d)\n", what, __LINE__); } } while (0)

/* ---- the log ------------------------------------------------------------------ */

static char logbuf[32768];
static int log_fd = -1;                /* a crash test's pipe: the log goes there too */

static void note(const char *s)
{
    if (strlen(logbuf) + strlen(s) + 2 < sizeof logbuf) {
        strcat(logbuf, s);
        strcat(logbuf, " ");
    }
    if (log_fd >= 0 && (write(log_fd, s, strlen(s)) < 0 || write(log_fd, " ", 1) < 0))
        log_fd = -1;
}

static void clear_log(void) { logbuf[0] = 0; }

/* Where word first appears in the log (from from), or -1. */
static int at(const char *word, int from)
{
    char w[40];
    const char *p;
    snprintf(w, sizeof w, "%s ", word);
    if (from < 0 || from > (int)strlen(logbuf))
        return -1;
    for (p = logbuf + from; (p = strstr(p, w)) != NULL; p++)
        if (p == logbuf || p[-1] == ' ')
            return (int)(p - logbuf);
    return -1;
}

static int count(const char *word)
{
    int n = 0, i = -1;
    while ((i = at(word, i + 1)) >= 0)
        n++;
    return n;
}

/* ---- the pretend machine --------------------------------------------------------- */

unsigned short _dos_ds;
unsigned long __tb = 0x10000;
unsigned long ScreenPrimary = 0xB8000;

static int m_pointer = -1;             /* the driver's count of hides: 0 shows it */
static int m_wheel;
static int m_mx, m_my, m_buttons, m_presses, m_px, m_py, m_releases, m_rx, m_ry;   /* the mouse, in the driver's pixels: now, and presses not yet asked for */
static int m_rows = 25, m_cols = 80, m_mode = 3, m_points = 16, m_vga = 1, m_mouse = 1, m_ctrl_c = 1;
static int m_scan = 2, m_vesa, m_vesa_bios = 1, m_vesa_fail;
static int m_break;                    /* the BIOS's byte at 0040:0071 */
static int m_crow;                     /* the cursor's row */
static unsigned char mem[0x30000];
static unsigned short keyq[32];
static int khead, ktail;
static void (*during_run)(void);       /* what a program "does" while it runs */
static void (*during_put_back)(void);  /* ... and what happens while DOS's screen is put back */
static unsigned short put_back[132 * 60];
static __dpmi_raddr m_vec24 = { 0x0000, 0x0070 };   /* INT 24h: DOS's own handler */
static unsigned char m_stub[16];       /* what DE put in DOS memory for its handler */

int ScreenRows(void) { return m_rows; }
int ScreenCols(void) { return m_cols; }
/* DOS's text, as kept: each cell of row r holds 'A' + r % 26. */
void ScreenRetrieve(void *v)
{
    unsigned short *c = v;
    int i;
    for (i = 0; i < m_rows * m_cols; i++)
        c[i] = (unsigned short)(0x0700 | ('A' + (i / m_cols) % 26));
}
void ScreenUpdate(const void *v)
{
    memcpy(put_back, v, (size_t)m_rows * m_cols * 2);
    note("screen");
    if (during_put_back)
        during_put_back();
}
void ScreenUpdateLine(const void *v, int r) { (void)v; (void)r; }
void ScreenSetCursor(int r, int c) { (void)r; (void)c; }
void ScreenGetCursor(int *r, int *c) { *r = m_crow; *c = 0; }
void ScreenClear(void) { note("clear"); }
void _fixpath(const char *in, char *out) { strcpy(out, in); }
void dosmemput(const void *b, unsigned long n, unsigned long off)
{
    if (off + n <= sizeof mem)
        memcpy(mem + off, b, n);
}
void dosmemget(unsigned long off, unsigned long n, void *b)
{
    if (off + n <= sizeof mem)
        memcpy(b, mem + off, n);
    else
        memset(b, 0, n);
}
void _farpokeb(unsigned short sel, unsigned long off, unsigned char v)
{
    (void)sel;
    if (off == 0x471) {
        m_break = v;
        note("break");
    }
}
void _farpokew(unsigned short sel, unsigned long off, unsigned short v)
{
    (void)sel;
    if (off == 0x41A) {
        khead = (v - 0x1E) / 2;
        note("kbdhead");
        return;
    }
    note("cell");
}
unsigned char _farpeekb(unsigned short sel, unsigned long off)
{
    (void)sel;
    return off == 0x449 ? (unsigned char)m_mode : off == 0x471 ? (unsigned char)m_break : 0;
}
unsigned short _farpeekw(unsigned short sel, unsigned long off)
{
    (void)sel;
    if (off == 0x485) return (unsigned short)m_points;
    if (off == 0x41A) return (unsigned short)(0x1E + 2 * khead);
    if (off == 0x41C) return (unsigned short)(0x1E + 2 * ktail);
    if (off >= 0x41E && off < 0x41E + 64) return keyq[(off - 0x41E) / 2];
    if (off >= 0x1000 && off + 1 < sizeof mem) return (unsigned short)(mem[off] | mem[off + 1] << 8);
    return 0;
}
unsigned long _farpeekl(unsigned short sel, unsigned long off) { (void)sel; (void)off; return 0; }
int __dpmi_get_and_disable_virtual_interrupt_state(void) { return 1; }
int __dpmi_get_and_set_virtual_interrupt_state(int s) { return s; }
void __dpmi_yield(void) {}
static int m_allocs;                   /* the first block DOS gives is at 2800h, the next 2900h */
int __dpmi_allocate_dos_memory(int paras, int *sel) { (void)paras; *sel = 1; return 0x2800 + 0x100 * m_allocs++; }
static __dpmi_raddr m_vec1c = { 0xFF53, 0xF000 };   /* INT 1Ch: the BIOS's */
int __dpmi_get_real_mode_interrupt_vector(int v, __dpmi_raddr *a)
{
    if (v == 0x24)
        *a = m_vec24;
    if (v == 0x1C)
        *a = m_vec1c;
    return 0;
}
int __dpmi_set_real_mode_interrupt_vector(int v, __dpmi_raddr *a)
{
    if (v == 0x24) {
        note(a->segment == 0x2800 ? "crit+" : "crit-");
        m_vec24 = *a;
        if (a->segment == 0x2800)
            memcpy(m_stub, mem + 0x28000, sizeof m_stub);
    }
    if (v == 0x1C) {
        note(a->segment == 0xF000 ? "tick-" : "tick+");
        m_vec1c = *a;
    }
    return 0;
}
int __djgpp_set_ctrl_c(int on) { int was = m_ctrl_c; m_ctrl_c = on; note(on ? "ctrlc1" : "ctrlc0"); return was; }

int __dpmi_int(int vec, __dpmi_regs *r)
{
    if (vec == 0x10) {
        int ax = r->x.ax;
        if (ax == 0x1A00 && m_vga) {
            r->h.al = 0x1A;
            r->h.bl = 8;
        } else if (r->h.ah == 0x12 && r->h.bl == 0x30) {
            m_scan = r->h.al;
        } else if (r->h.ah == 0) {
            m_mode = r->h.al;
            m_rows = 25;
            m_cols = 80;
            m_points = 16;
            m_vesa = 0;
            note("mode");
        } else if (ax == 0x1112) {
            m_rows = m_scan == 1 ? 43 : 50;
            m_points = 8;
            note("font8");
        } else if (ax == 0x1114) {
            m_rows = 25;
            m_points = 16;
        } else if (ax == 0x4F00 && m_vesa_bios) {
            static const unsigned short list[] = { 0x100, 0x108, 0x109, 0x10A, 0x10B, 0x10C, 0xFFFF };
            unsigned long a = (unsigned long)r->x.es * 16 + r->x.di;
            memcpy(mem + a, "VESA", 4);
            mem[a + 14] = 0;
            mem[a + 15] = 0;
            mem[a + 16] = 0x00;
            mem[a + 17] = 0x20;        /* the list at 2000h:0000h */
            memcpy(mem + 0x20000, list, sizeof list);
            r->x.ax = 0x004F;
        } else if (ax == 0x4F01) {
            unsigned long a = (unsigned long)r->x.es * 16 + r->x.di;
            mem[a] = r->x.cx == 0x100 ? 0x11 : 0x01;
            r->x.ax = 0x004F;
        } else if (ax == 0x4F02) {
            static const struct { int mode, rows, cols; } t[] = {
                { 0x108, 60, 80 }, { 0x109, 25, 132 }, { 0x10A, 43, 132 }, { 0x10B, 50, 132 }, { 0x10C, 60, 132 } };
            int i;
            r->x.ax = 0x014F;
            for (i = 0; i < 5 && !m_vesa_fail; i++)
                if (t[i].mode == r->x.bx) {
                    m_vesa = t[i].mode;
                    m_rows = t[i].rows;
                    m_cols = t[i].cols;
                    m_points = 8;
                    m_mode = 0x6A;
                    r->x.ax = 0x004F;
                    note("vesa");
                }
        } else if (ax == 0x4F03) {
            r->x.ax = m_vesa_bios ? 0x004F : 0x0100;
            r->x.bx = (unsigned short)m_vesa;
        } else if (ax == 0x1010)
            note("dac");
        else if (ax == 0x1007)
            r->h.bh = r->h.bl;
        else if (ax == 0x1003 && r->h.bl)
            note("blink1");
    } else if (vec == 0x33) {
        int ax = r->x.ax;
        if (ax == 0) {
            r->x.ax = m_mouse ? 0xFFFF : 0;
            m_pointer = -1;
            note("mreset");
        } else if (ax == 1) {
            note("mouse+");
            if (m_pointer < 0)
                m_pointer++;
        } else if (ax == 2) {
            note("mouse-");
            m_pointer--;
        } else if (ax == 3) {
            r->x.bx = (unsigned short)(m_buttons | (m_wheel << 8));
            m_wheel = 0;
            r->x.cx = (unsigned short)m_mx;
            r->x.dx = (unsigned short)m_my;
        } else if (ax == 5) {              /* presses of the left button since last asked, and where the last was */
            r->x.ax = (unsigned short)m_buttons;
            r->x.bx = (unsigned short)m_presses;
            r->x.cx = (unsigned short)m_px;
            r->x.dx = (unsigned short)m_py;
            m_presses = 0;
            note("presses");
        } else if (ax == 6) {              /* ...and releases, and where the last was */
            r->x.ax = (unsigned short)m_buttons;
            r->x.bx = (unsigned short)m_releases;
            r->x.cx = (unsigned short)m_rx;
            r->x.dx = (unsigned short)m_ry;
            m_releases = 0;
        }
        else if (ax == 0x11) {
            r->x.ax = 0x574D;
            r->x.cx = 1;
        }
    } else if (vec == 0x16 && r->h.ah == 0x10) {
        if (khead < ktail)
            r->x.ax = keyq[khead++];
        else
            r->x.ax = 0x011B;          /* the key someone presses */
    }
    return 0;
}

int system(const char *cmd)
{
    (void)cmd;
    note("run");
    if (during_run)
        during_run();
    return 0;
}

/* SCREEN.C's, which DOS.C calls for DE's own mouse pointer. */
void scr_pointer(int row, int col) { (void)row; (void)col; }
void scr_pointer_lost(void) {}
void ed_idle(void) {}
void ed_awake(void) {}

static void key_in(unsigned short k) { if (ktail < 32) keyq[ktail++] = k; }

/* ---- the tests ------------------------------------------------------------------------- */

static unsigned char rgb[48];

static void fresh(void)
{
    m_rows = 25;
    m_cols = 80;
    m_mode = 3;
    m_points = 16;
    m_vesa = m_vesa_fail = 0;
    m_vesa_bios = 1;
    m_scan = 2;
    m_crow = 0;
    m_break = 0;
    khead = ktail = 0;
    during_run = NULL;
    during_put_back = NULL;
    clear_log();
}

/* A program: DOS's handler, the screen's say, and "Press a key". */
static int run_quietly(const char *cmd, const char *log)
{
    int out = dup(1), null = open("/dev/null", O_WRONLY), st;
    fflush(stdout);
    dup2(null, 1);
    st = plat_exec(cmd, log);
    fflush(stdout);
    dup2(out, 1);
    close(null);
    close(out);
    return st;
}

static int pointer_in_child;
static void child_sees_pointer(void) { pointer_in_child = m_pointer; }
static void child_50(void) { m_rows = 50; m_points = 8; }
static void child_50_cursor_40(void) { m_rows = 50; m_points = 8; m_crow = 40; }
static void child_graphics(void) { m_mode = 0x13; }

static void test_handler(void)
{
    static const unsigned char stub[16] = {
        0xF6, 0xC4, 0x08, 0x75, 0x05, 0xF6, 0xC4, 0x20, 0x75, 0x03, 0xB0, 0x03, 0xCF, 0xB0, 0x00, 0xCF };
    int run;
    puts("DOS.C: DOS's critical errors, Ctrl+C, the keyboard");
    fresh();
    m_cols = 40;
    CHECK(plat_init() != 0 && logbuf[0] == 0, "a screen under 80 columns: refused, and nothing changed");
    fresh();
    m_ctrl_c = 0;                      /* as DE finds it: someone turned it off */
    CHECK(plat_init() == 0 && at("crit+", 0) >= 0 && at("ctrlc0", 0) >= 0, "plat_init: DE's critical-error handler in, Ctrl+C off");
    CHECK(!memcmp(m_stub, stub, 16) && m_vec24.segment == 0x2800 && m_vec24.offset16 == 0,
          "...INT 24h points at the handler: Fail (AL 3) if DOS allows it, else Ignore (AL 0)");
    clear_log();
    run_quietly("PROG.EXE", NULL);
    run = at("run", 0);
    CHECK(at("clear", 0) > at("screen", 0) && at("clear", 0) < run, "a program run: DOS's screen back, then cleared before it runs");
    CHECK(run > 0 && at("crit-", 0) >= 0 && at("crit-", 0) < run && m_vec24.segment == 0x2800,
          "a program run on DOS's screen: DOS's handler back first, DE's again after");
    CHECK(at("crit+", run) > run, "...DE's put in again after it");
    clear_log();
    run_quietly("BUILD.BAT", "dosmock.log");
    remove("dosmock.log");
    CHECK(at("run", 0) >= 0 && at("crit-", 0) < 0 && at("crit+", 0) < 0,
          "a build into a log, on DE's screen: DE's handler stays (nobody would see DOS's question)");
    key_in(0x2E03);                    /* Ctrl+C, left in the buffer */
    key_in(0x1E61);
    m_break = 0x80 | 0x01;
    clear_log();
    plat_done();
    CHECK(at("crit-", 0) >= 0 && m_vec24.segment == 0x0070, "plat_done: DOS's own handler back");
    CHECK(at("ctrlc0", 0) >= 0 && at("ctrlc1", 0) < 0 && m_ctrl_c == 0, "...and Ctrl+C as DE found it (off, here)");
    CHECK(khead == ktail && !(m_break & 0x80) && (m_break & 1) && at("kbdhead", 0) > at("ctrlc0", 0),
          "...the BIOS's keyboard buffer emptied and its Ctrl+Break bit cleared (the others kept), last");
    clear_log();
    plat_done();
    CHECK(at("crit-", 0) < 0 && at("screen", 0) < 0, "plat_done twice: nothing the second time");
    m_ctrl_c = 1;
    fresh();
    plat_init();
    clear_log();
    plat_done();
    CHECK(at("ctrlc1", 0) >= 0 && m_ctrl_c == 1, "Ctrl+C found on: on again at the end");
}

static void test_screen(void)
{
    int i, run;
    ScreenSize v[16];
    puts("DOS.C: the screen, its size and colours");
    fresh();
    plat_init();
    CHECK(m_pointer == -1, "the driver's pointer: hidden once, by the reset");
    during_run = child_sees_pointer;
    run_quietly("PROG.EXE", NULL);
    CHECK(pointer_in_child == -1 && m_pointer == -1, "...not hidden twice while a program runs (it may show it), nor after");
    during_run = child_50;
    clear_log();
    run_quietly("TOOL.EXE", NULL);
    run = at("run", 0);
    CHECK(at("mode", run) > run && plat_rows() == 25 && m_rows == 25, "a program that leaves 50 lines: DOS's 25 again after it");
    during_run = NULL;
    plat_done();
    CHECK(m_pointer == -1, "...and after plat_done");

    fresh();
    plat_init();
    during_run = child_50_cursor_40;
    run_quietly("PROG.EXE", NULL);
    during_run = NULL;
    clear_log();
    plat_done();
    CHECK(at("screen", 0) >= 0 && at("clear", 0) < 0 && (put_back[0] & 0xFF) == 'A' + 16 && (put_back[24 * 80] & 0xFF) == 'A' + 40 % 26,
          "a program that left 50 lines: its last 25, down to its cursor's row, shown at DOS's 25");
    fresh();
    plat_init();
    during_run = child_graphics;
    run_quietly("GAME.EXE", NULL);
    during_run = NULL;
    clear_log();
    plat_done();
    CHECK(at("clear", 0) >= 0 && at("screen", 0) < 0, "...one that left a graphics mode: a clean screen");

    fresh();
    m_vesa = 0x109;
    m_mode = 0x6A;
    m_cols = 132;
    plat_init();
    clear_log();
    plat_done();
    CHECK(at("screen", 0) >= 0 && at("clear", 0) < 0, "DOS in a VESA text mode (132 x 25): its text is put back, not cleared");
    fresh();
    m_vesa = 0x109;
    m_mode = 0x6A;
    m_cols = 132;
    plat_init();
    m_vesa_fail = 1;
    clear_log();
    CHECK(plat_set_size(60, 80) == -1 && m_mode == 3 && plat_rows() == 25 && plat_cols() == 80,
          "a change refused, and DOS's own VESA mode refused too: text mode 3, never the mode byte's 6Ah");
    m_vesa_fail = 0;
    plat_done();

    fresh();
    m_mode = 7;                        /* a monochrome text mode */
    plat_init();
    CHECK(plat_sizes(v, 16) == 6 && v[0].rows == 25 && !strcmp(v[0].how, "as DOS had it"),
          "the VGA's sizes are offered only in mode 3: in mode 7, DOS's own and the VESA modes");
    plat_done();

    fresh();
    plat_init();                       /* no theme: DOS's colours stay */
    CHECK(plat_set_size(50, 80) == 0 && plat_rows() == 50, "80 x 50, with no colours of DE's");
    clear_log();
    plat_done();
    CHECK(at("mode", 0) >= 0 && at("dac", at("mode", 0)) > 0, "...at the end, DOS's own colours again after the mode set (it loads the BIOS's)");
    fresh();
    for (i = 0; i < 48; i++)
        rgb[i] = (unsigned char)(i * 5);
    plat_init();
    plat_palette(rgb);
    clear_log();
    plat_done();
    CHECK(count("dac") == 16 && at("blink1", 0) >= 0 && at("screen", 0) >= 0, "DE's colours: DOS's 16 put back, blinking, DOS's screen");
}

static void test_keys(void)
{
    puts("DOS.C: keys");
    fresh();
    plat_init();
    key_in(0x0000);                    /* what the BIOS puts in its buffer for Ctrl+Break */
    CHECK(!plat_pending(), "Ctrl+Break (0000h): not a key DE acts on, so not pending");
    key_in(0x011B);
    CHECK(plat_pending(), "...with Esc behind it: pending");
    CHECK(plat_key() == DK_ESC && khead == 2, "...and plat_key passes over it to the Esc");
    khead = ktail = 0;
    key_in(0x2E03);
    CHECK(plat_pending() && plat_key() == (KM_CTRL | 'C'), "Ctrl+C is a key (Copy)");
    plat_done();
}

/* A crash: what was changed is put back, then the signal does what it would
 * have done. The default action is set first, so a second crash while the
 * screen is put back ends DE, not a loop. */
static void see_handler(void)
{
    void (*h)(int) = signal(SIGSEGV, SIG_DFL);
    signal(SIGSEGV, h);
    note(h == SIG_DFL ? "dfl" : "own");
}
static void crash_again(void) { raise(SIGSEGV); }

static int crash_child(void (*hook)(void), char *got, int size)
{
    int fd[2], n = 0, k, st = 0;
    pid_t pid;
    if (pipe(fd))
        return -1;
    fflush(stdout);
    pid = fork();
    if (pid == 0) {
        struct rlimit no = { 0, 0 };
        setrlimit(RLIMIT_CORE, &no);
        close(fd[0]);
        fresh();
        plat_init();
        plat_palette(rgb);
        log_fd = fd[1];
        during_put_back = hook;
        raise(SIGSEGV);
        _exit(8);
    }
    close(fd[1]);
    while ((k = (int)read(fd[0], got + n, size - 1 - n)) > 0)
        n += k;
    close(fd[0]);
    got[n] = 0;
    waitpid(pid, &st, 0);
    return WIFSIGNALED(st) ? WTERMSIG(st) : -1;
}

static void test_crash(void)
{
    char got[4096];
    puts("DOS.C: a crash");
    CHECK(crash_child(see_handler, got, sizeof got) == SIGSEGV && strstr(got, "crit-") && strstr(got, "dac")
          && strstr(got, "ctrlc1") && strstr(got, "screen") && strstr(got, "kbdhead"),
          "a crash: the handler, colours, Ctrl+C, DOS's screen and the keyboard put back; it ends by its signal");
    CHECK(strstr(got, "dfl") != NULL, "...the signal's default action set before the screen is put back");
    CHECK(crash_child(crash_again, got, sizeof got) == SIGSEGV && strstr(got, "screen"),
          "a second crash while putting the screen back: DE ends by it, no loop");
}

/* The build's seconds: DE's INT 1Ch handler counts them on the screen
 * while a build runs into a log, and is gone after. */
static int during_tick_seg;
static void build_sees_ticker(void) { during_tick_seg = m_vec1c.segment; }

static void test_ticker(void)
{
    unsigned long base;
    int run;
    puts("DOS.C: the build's seconds");
    fresh();
    plat_init();
    plat_ticker(10, 30);
    during_run = build_sees_ticker;
    clear_log();
    run_quietly("make", "dosmock.log");
    remove("dosmock.log");
    run = at("run", 0);
    CHECK(at("tick+", 0) >= 0 && at("tick+", 0) < run && at("tick-", run) > run && m_vec1c.segment == 0xF000,
          "a build into a log: DE's INT 1Ch handler in for it, the BIOS's back after");
    CHECK(during_tick_seg != 0xF000 && m_vec1c.offset16 == 0xFF53, "...while it ran, INT 1Ch was DE's");
    base = (unsigned long)during_tick_seg * 16;
    CHECK(mem[base + 12] == 0x50 && mem[base + 4] == 0x00 && mem[base + 5] == 0xB8 && mem[base + 8] == 0x53 && mem[base + 9] == 0xFF
          && mem[base + 10] == 0x00 && mem[base + 11] == 0xF0,
          "...its code, the text screen's segment, and the handler before it, to go on to");
    CHECK((mem[base + 6] | mem[base + 7] << 8) == (10 * 80 + 30 + 3) * 2 && mem[base] == 0 && mem[base + 2] == 0,
          "...the counter's last digit is the 4th cell from (10, 30); it starts at 0");
    clear_log();
    run_quietly("make", "dosmock.log");
    remove("dosmock.log");
    CHECK(at("tick+", 0) < 0, "the next build: no counter unless asked for again");
    during_run = NULL;
    clear_log();
    plat_ticker(10, 30);
    run_quietly("PROG.EXE", NULL);
    CHECK(at("tick+", 0) < 0, "a program on DOS's screen: no counter over it");
    plat_done();
}

/* A click shorter than one look at the mouse: the driver's count of
 * presses (function 5) still gives it, as a press and a release. */
static void test_quick_click(void)
{
    int k1, e1, r1, c1, k2, e2;
    puts("DOS.C: a click between two looks at the mouse");
    fresh();
    plat_init();
    m_buttons = 0;
    m_wheel = 2;
    m_mx = 20 * 8;                     /* the mouse has moved on since: the click isn't there */
    m_my = 7 * 8;
    m_presses = 1;
    m_px = 12 * 8;
    m_py = 5 * 8;
    m_releases = 1;
    m_rx = 12 * 8;
    m_ry = 5 * 8;
    k1 = plat_key();
    e1 = mouse.event;
    r1 = mouse.row;
    c1 = mouse.col;
    k2 = plat_key();
    e2 = mouse.event;
    CHECK(k1 == DK_MOUSE && e1 == M_PRESS && r1 == 5 && c1 == 12, "the press, where it was");
    CHECK(k2 == DK_MOUSE && e2 == M_RELEASE && mouse.row == 5 && mouse.col == 12, "...then the release, where the button came up: a click and a quick move away selects nothing");
    CHECK(plat_pending() && plat_key() == DK_MOUSE && mouse.event == M_WHEEL && mouse.wheel == 2 && !plat_pending(),
          "wheel steps behind a quick click are pending and delivered together");
    m_presses = 1;                     /* a fast drag: down at one place, up at another, between two looks */
    m_px = 3 * 8;
    m_py = 2 * 8;
    m_releases = 1;
    m_rx = 30 * 8;
    m_ry = 4 * 8;
    k1 = plat_key();
    r1 = mouse.row;
    c1 = mouse.col;
    k2 = plat_key();
    CHECK(k1 == DK_MOUSE && r1 == 2 && c1 == 3 && k2 == DK_MOUSE && mouse.event == M_RELEASE && mouse.row == 4 && mouse.col == 30, "a fast drag still selects: from where it went down to where it came up");
    m_buttons = 1;                     /* held at the last look... */
    m_mx = 9 * 8;
    m_my = 9 * 8;
    m_presses = 1;
    m_px = 9 * 8;
    m_py = 9 * 8;
    k1 = plat_key();
    e1 = mouse.event;
    m_buttons = 1;                     /* ...let go and pressed again elsewhere before the next */
    m_mx = 40 * 8;
    m_my = 15 * 8;
    m_presses = 1;
    m_px = 40 * 8;
    m_py = 15 * 8;
    m_releases = 1;
    m_rx = 9 * 8;
    m_ry = 9 * 8;
    k1 = plat_key();
    r1 = mouse.row;
    c1 = mouse.col;
    k2 = plat_key();
    CHECK(e1 == M_PRESS && mouse.event == M_PRESS && mouse.row == 15 && mouse.col == 40 && r1 == 9 && c1 == 9, "two clicks one look apart are a release and a press, not a drag from one to the other");
    m_buttons = 0;
    m_releases = 1;
    m_rx = 40 * 8;
    m_ry = 15 * 8;
    plat_key();
    m_presses = 2;                     /* clicks while a build ran into its log */
    run_quietly("make", "dosmock.log");
    remove("dosmock.log");
    CHECK(m_presses == 0, "a build with DE's screen: the presses made while it ran are let go, not taken as clicks after");
    plat_done();
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    test_handler();
    test_ticker();
    test_quick_click();
    test_screen();
    test_keys();
    test_crash();
    printf("\nDOS.C: %d passed, %d failed\n", passes, fails);
    return fails != 0;
}
