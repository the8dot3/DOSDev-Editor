/* DE - the DOS side, for DJGPP: the text screen, the keyboard and the mouse,
 * through the PC BIOS (interrupts 10h and 16h) and the mouse driver (33h).
 * Everything else in DE is plain C. Also DOS's critical errors, and
 * running another program.
 *
 * Much of this file is shared with TKDOS.C of TK, the DOSDev Toolkit,
 * which began from it: the same code under TK's names. TK has fixed
 * things since, and DE 0.9.1 took the fixes back; test/tkcheck.sh
 * compares the two (make test TK=<TK's folder>). See README.md.
 *
 * Each BIOS or mouse call from protected mode is a trip to real mode and
 * back, which costs far more than the call itself, under DOSBox-X most of
 * all. So what can be read from the BIOS's own memory is read there (is a
 * key waiting, the Shift keys, the clock), and the screen is written only
 * where it changed. */
#include <crt0.h>
#include <dpmi.h>
#include <fcntl.h>
#include <go32.h>
#include <pc.h>
#include <sys/farptr.h>
#include <sys/movedata.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/exceptn.h>
#include <sys/stat.h>
#include <unistd.h>
#include "DE.H"

Mouse mouse;

/* File names as they are on the disk (MAIN.C), not in small letters as
 * DJGPP gives an 8.3 name otherwise: the Open box, the window titles and
 * the paths DE writes then agree. */
int _crt0_startup_flags = _CRT0_FLAG_PRESERVE_FILENAME_CASE;

#define MAXCELLS (132 * 60)
static unsigned short user[MAXCELLS];  /* the DOS screen: as DE found it, or as the last program left it */
static int user_rows, user_cols, user_ok;
static unsigned short *shown;          /* what's on the screen now */
static int rows, cols, srow, scol, shape = -1, has_mouse, buttons, mrow = -1, mcol = -1;
static int crow = -1, ccol = -1, repeat_set;
static int mode;                       /* the BIOS video mode DE found, and keeps */
static int vga;                        /* 8 a colour VGA, 7 a mono one (INT 10h AX=1A00h), else 0 */
static int dac_reset;                  /* DE set a mode, which put the BIOS's colours in the DAC */
static int prow = -1, pcol = -1;       /* where the mouse was last said to be, for DE's pointer */
static int has_wheel, wheel_left;      /* a wheel the driver reports, and steps not yet given */
static int have_screen;                /* DE has the screen (take_screen), not DOS */

/* The BIOS data area, at segment 40h. */
#define BIOS_SHIFT    0x417            /* Shift, Ctrl, Alt ... */
#define BIOS_KBD_HEAD 0x41A            /* the keyboard buffer: the next key */
#define BIOS_KBD_TAIL 0x41C            /* ... and where the next one goes */
#define BIOS_BREAK    0x471            /* bit 7: Ctrl+Break was pressed */
#define BIOS_TICKS    0x46C            /* timer ticks, 18.2 a second */
#define BIOS_MODE     0x449            /* the video mode */
#define BIOS_POINTS   0x485            /* the character height, in rows of dots */

static void bios(int vec, __dpmi_regs *r)
{
    r->x.ss = r->x.sp = 0;             /* the DPMI host gives the stack */
    __dpmi_int(vec, r);
}

static int mouse_call(int ax, int *bx, int *cx, int *dx)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.ax = (unsigned short)ax;
    if (bx) r.x.bx = (unsigned short)*bx;
    if (cx) r.x.cx = (unsigned short)*cx;
    if (dx) r.x.dx = (unsigned short)*dx;
    bios(0x33, &r);
    if (bx) *bx = r.x.bx;
    if (cx) *cx = r.x.cx;
    if (dx) *dx = r.x.dx;
    return r.x.ax;
}

static void cursor_shape(int cx)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.h.ah = 0x01;
    r.x.cx = (unsigned short)cx;
    bios(0x10, &r);
}

static void blink(int on)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x1003;                   /* attribute bit 7: blink, or bright background */
    r.h.bl = (unsigned char)on;
    bios(0x10, &r);
}

/* ---- colours ------------------------------------------------------------------- */
/* The VGA's colour registers (its DAC) behind the 16 text colours: DE's
 * theme while DE has the screen, and what DE found while a program runs
 * and after DE ends. */
static unsigned char pal_dac[16];      /* the DAC register each text colour shows */
static unsigned char pal_found[48];    /* their colours when DE first changed them (6-bit) */
static unsigned char pal_want[48];     /* DE's colours (8-bit), while it has some */
static int pal_known, pal_wanted, pal_shown;

/* Which DAC register each text colour uses: a mode change may change it. */
static void pal_map(void)
{
    __dpmi_regs r;
    int i;
    for (i = 0; i < 16; i++) {
        memset(&r, 0, sizeof r);
        r.x.ax = 0x1007;
        r.h.bl = (unsigned char)i;
        bios(0x10, &r);
        pal_dac[i] = r.h.bh;
    }
}

static void pal_learn(void)
{
    __dpmi_regs r;
    int i;
    pal_map();
    for (i = 0; i < 16; i++) {
        memset(&r, 0, sizeof r);
        r.x.ax = 0x1015;               /* what colour it holds */
        r.x.bx = pal_dac[i];
        bios(0x10, &r);
        pal_found[3 * i] = r.h.dh;
        pal_found[3 * i + 1] = r.h.ch;
        pal_found[3 * i + 2] = r.h.cl;
    }
    pal_known = 1;
}

static void dac_set(int reg, int red, int green, int blue)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x1010;
    r.x.bx = (unsigned short)reg;
    r.h.dh = (unsigned char)red;
    r.h.ch = (unsigned char)green;
    r.h.cl = (unsigned char)blue;
    bios(0x10, &r);
}

/* DE's colours on the screen (on), or the ones it found (off): also after
 * DE set a mode, which gives the DAC the BIOS's colours. */
static void pal_show(int on)
{
    int i;
    if (on && pal_wanted) {
        if (!pal_known)
            pal_learn();
        for (i = 0; i < 16; i++)
            dac_set(pal_dac[i], pal_want[3 * i] >> 2, pal_want[3 * i + 1] >> 2, pal_want[3 * i + 2] >> 2);
        pal_shown = 1;
    } else if (!on && (pal_shown || dac_reset) && pal_known) {
        for (i = 0; i < 16; i++)
            dac_set(pal_dac[i], pal_found[3 * i], pal_found[3 * i + 1], pal_found[3 * i + 2]);
        pal_shown = dac_reset = 0;
    }
}

void plat_palette(const unsigned char rgb[48])
{
    if (rgb) {
        memcpy(pal_want, rgb, 48);
        pal_wanted = 1;
        pal_show(1);
    } else {
        pal_wanted = 0;
        pal_show(0);
    }
}

/* ---- the screen's size -----------------------------------------------------------
 * A text screen's "resolution" is counted in characters. A VGA shows 80
 * columns in 400 scan lines (or 350): with its 8 by 16 font that is 25
 * rows, with the 8 by 8 font 50 rows (43 in 350 lines). A card with a
 * VESA BIOS may have text modes of its own (108h is 80 by 60, 109h to 10Ch
 * are 132 columns by 25, 43, 50 and 60): it lists the ones it has. */
static int dos_rows, dos_cols, dos_font, dos_vesa;   /* the screen DOS had */
static int own_rows, own_cols;         /* DE's own size; 0: DOS's */
static int changed;                    /* the card is in DE's mode, not DOS's */
static ScreenSize found[12];
static int found_mode[12], nfound = -1;   /* 3: VGA's, 100h and up: VESA's, -1: DOS's own */

/* A VGA? INT 10h AX=1A00h answers AL=1Ah, and the display in BL. */
static int find_vga(void)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x1A00;
    bios(0x10, &r);
    return r.h.al == 0x1A && (r.h.bl == 7 || r.h.bl == 8) ? r.h.bl : 0;
}

/* A VGA text mode: so many scan lines, then a font of 8, 14 or 16 lines. */
static void vga_text(int vmode, int lines, int font)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.h.ah = 0x12;
    r.h.bl = 0x30;                     /* the scan lines the next mode set gives */
    r.h.al = (unsigned char)(lines <= 200 ? 0 : lines <= 350 ? 1 : 2);
    bios(0x10, &r);
    memset(&r, 0, sizeof r);
    r.h.al = (unsigned char)(vmode & 0x7F);   /* AH 0: set the mode */
    bios(0x10, &r);
    memset(&r, 0, sizeof r);
    r.x.ax = font == 8 ? 0x1112 : font == 14 ? 0x1111 : 0x1114;   /* the BIOS's font of that height */
    bios(0x10, &r);
}

static int vesa_set(int vmode)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4F02;
    r.x.bx = (unsigned short)vmode;
    bios(0x10, &r);
    return r.x.ax == 0x004F;
}

static int vesa_now(void)             /* the VESA mode now, or 0 */
{
    __dpmi_regs r;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4F03;
    bios(0x10, &r);
    return r.x.ax == 0x004F && (r.x.bx & 0x3FFF) >= 0x100 ? r.x.bx & 0x3FFF : 0;
}

static void add_size(int r, int c, int vmode, const char *how)
{
    if (nfound < (int)(sizeof found / sizeof found[0]) && r * c <= MAXCELLS) {
        found[nfound].rows = r;
        found[nfound].cols = c;
        snprintf(found[nfound].how, sizeof found[0].how, "%s", how);
        found_mode[nfound++] = vmode;
    }
}

/* What this display offers: the VGA's three sizes, and the VESA text modes
 * the card lists (INT 10h 4F00h) and says it can show (4F01h). */
static void find_sizes(void)
{
    static const struct { int vmode, rows, cols; } vesa[] = {
        { 0x108, 60, 80 }, { 0x109, 25, 132 }, { 0x10A, 43, 132 }, { 0x10B, 50, 132 }, { 0x10C, 60, 132 } };
    unsigned short list[256];
    unsigned char info[20];
    __dpmi_regs r;
    unsigned long at;
    int n = 0, i, k, dos_listed = 0;
    nfound = 0;
    if (vga && (mode & 0x7F) == 3) {
        add_size(25, 80, 3, "VGA, the 8 by 16 font");
        add_size(43, 80, 3, "VGA, 8 by 8 font, 350 lines");
        add_size(50, 80, 3, "VGA, 8 by 8 font, 400 lines");
    }
    memset(info, 0, sizeof info);
    dosmemput(info, 4, __tb);
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4F00;                   /* the VESA BIOS: is there one, and its modes */
    r.x.es = (unsigned short)(__tb >> 4);
    r.x.di = (unsigned short)(__tb & 15);
    bios(0x10, &r);
    if (r.x.ax == 0x004F) {
        dosmemget(__tb, 18, info);
        if (!memcmp(info, "VESA", 4)) {
            /* the list is a far pointer, segment:offset; read it before
             * 4F01h writes over the transfer buffer, where it may be */
            at = (unsigned long)(info[16] | info[17] << 8) * 16 + (info[14] | info[15] << 8);
            while (n < 255 && (list[n] = _farpeekw(_dos_ds, at + 2 * n)) != 0xFFFF)
                n++;
        }
    }
    for (i = 0; i < (int)(sizeof vesa / sizeof vesa[0]); i++)
        for (k = 0; k < n; k++)
            if (list[k] == vesa[i].vmode) {
                memset(&r, 0, sizeof r);
                r.x.ax = 0x4F01;       /* about this mode */
                r.x.cx = (unsigned short)vesa[i].vmode;
                r.x.es = (unsigned short)(__tb >> 4);
                r.x.di = (unsigned short)(__tb & 15);
                bios(0x10, &r);
                dosmemget(__tb, 2, info);
                /* bit 0: the card can show it now; bit 4 clear: text */
                if (r.x.ax == 0x004F && (info[0] & 1) && !(info[0] & 0x10)) {
                    char how[40];
                    snprintf(how, sizeof how, "VESA text mode %Xh", vesa[i].vmode);
                    add_size(vesa[i].rows, vesa[i].cols, vesa[i].vmode, how);
                }
                break;
            }
    for (i = 0; i < nfound; i++)
        if (found[i].rows == dos_rows && found[i].cols == dos_cols)
            dos_listed = 1;
    if (!dos_listed && nfound < (int)(sizeof found / sizeof found[0])) {
        memmove(found + 1, found, nfound * sizeof found[0]);
        memmove(found_mode + 1, found_mode, nfound * sizeof found_mode[0]);
        found[0].rows = dos_rows;
        found[0].cols = dos_cols;
        snprintf(found[0].how, sizeof found[0].how, "as DOS had it");
        found_mode[0] = -1;
        nfound++;
    }
}

/* A mode set loads the VGA's own colours. */
static void mode_was_set(void)
{
    dac_reset = 1;
    pal_map();
}

/* DOS's own size and font back, if DE changed them. If DOS's own VESA
 * mode is refused, the VGA's text mode 3 at 25 lines: never the mode
 * byte a VESA mode leaves, which may be a graphics mode's. */
static void size_back(void)
{
    if (!changed)
        return;
    changed = 0;
    if (!dos_vesa || !vesa_set(dos_vesa)) {
        int m = mode & 0x7F;
        if (!dos_vesa && (m <= 3 || m == 7))
            vga_text(mode, dos_rows * dos_font, dos_font);
        else
            vga_text(3, 400, 16);
    }
    mode_was_set();
}

/* DE's own size, if one was chosen: 0 if the screen is that now.
 * If the card won't, DOS's size is put back and the choice forgotten. */
static int size_own(void)
{
    int i;
    if (!own_rows || changed)
        return 0;
    for (i = 0; i < nfound; i++)
        if (found[i].rows == own_rows && found[i].cols == own_cols && found_mode[i] > 0) {
            if (!pal_known)
                pal_learn();           /* DOS's colours, before a mode set loses them */
            changed = 1;
            if (found_mode[i] >= 0x100) {
                if (!vesa_set(found_mode[i]))
                    break;
            } else
                vga_text(3, own_rows == 43 ? 350 : 400, own_rows == 25 ? 16 : 8);
            mode_was_set();
            if (ScreenRows() == own_rows && ScreenCols() == own_cols)
                return 0;
            break;
        }
    size_back();
    own_rows = own_cols = 0;
    return -1;
}

void plat_dos_size(int *r, int *c)
{
    *r = dos_rows;
    *c = dos_cols;
}

int plat_sizes(ScreenSize *out, int max)
{
    int i;
    if (nfound < 0)
        find_sizes();
    for (i = 0; i < nfound && i < max; i++)
        out[i] = found[i];
    return i;
}

static void take_screen(void);

int plat_set_size(int r, int c)
{
    int i, ok = -1;
    if (nfound < 0)
        find_sizes();
    for (i = 0; i < nfound; i++)
        if (found[i].rows == r && found[i].cols == c)
            ok = 0;
    if (ok)
        return -1;
    own_rows = own_cols = 0;
    size_back();
    if (r != dos_rows || c != dos_cols) {
        own_rows = r;
        own_cols = c;
        ok = size_own();
    }
    take_screen();                     /* whatever happened: the size the card has now */
    return ok;
}

/* Keep the DOS screen as it is now, to put back later: when DE starts,
 * and after a program ran (its last screen). Only a text mode's: the
 * BIOS's own (modes 0-3, 7) or a VESA text mode (108h-10Ch). */
static void keep_user_screen(void)
{
    int text_mode = _farpeekb(_dos_ds, BIOS_MODE) & 0x7F, v = vesa_now();
    user_rows = ScreenRows();
    user_cols = ScreenCols();
    user_ok = (text_mode <= 3 || text_mode == 7 || (v >= 0x108 && v <= 0x10C)) && user_rows * user_cols <= MAXCELLS;
    if (user_ok)
        ScreenRetrieve(user);
    ScreenGetCursor(&srow, &scol);
}

/* The kept screen back. If it was kept at another size (a program left
 * 50 lines, and DOS has 25), as much of it as fits: its rows down to the
 * cursor's, its columns from the left. A screen not kept (a graphics
 * mode): a clean one. */
static void put_user_screen(void)
{
    int r = ScreenRows(), c = ScreenCols(), top, i, w;
    static unsigned short fit[MAXCELLS];
    if (!user_ok || r * c > MAXCELLS) {
        ScreenClear();
        ScreenSetCursor(0, 0);
        return;
    }
    if (user_rows == r && user_cols == c) {
        ScreenUpdate(user);
        ScreenSetCursor(srow, scol);
        return;
    }
    top = srow - (r - 1);              /* the cursor's row on the last row */
    if (top < 0)
        top = 0;
    if (top > user_rows - 1)
        top = user_rows - 1;
    w = user_cols < c ? user_cols : c;
    for (i = 0; i < r * c; i++)
        fit[i] = 0x0720;               /* a blank, light grey on black */
    for (i = 0; i < r && top + i < user_rows; i++)
        memcpy(fit + i * c, user + (top + i) * user_cols, (size_t)w * 2);
    ScreenUpdate(fit);
    ScreenSetCursor(srow - top < r ? srow - top : r - 1, scol < c ? scol : c - 1);
}

/* DE's screen, from nothing: after DE starts, and after a program ran. */
static void take_screen(void)
{
    have_screen = 1;
    size_own();                        /* DE's own size again, after a program */
    rows = ScreenRows();
    cols = ScreenCols();
    free(shown);
    shown = malloc(rows * cols * 2);   /* what DE never draws: the first show writes it all */
    if (shown)
        memset(shown, 0xFF, rows * cols * 2);
    shape = crow = ccol = -1;
    blink(0);
    pal_show(1);
    has_mouse = (mouse_call(0, NULL, NULL, NULL) & 0xFFFF) == 0xFFFF;
    has_wheel = wheel_left = 0;
    if (has_mouse) {
        /* CuteMouse's wheel: function 11h answers 574Dh ("WM") when the
         * driver has it, and CX bit 0 when the mouse has a wheel; from
         * then on function 3 gives the wheel's steps in BH. Other drivers
         * don't answer, and the wheel is never reported. */
        int bx = 0, cx = 0, dx = 0;
        has_wheel = (mouse_call(0x11, &bx, &cx, &dx) & 0xFFFF) == 0x574D && (cx & 1);
        /* The whole screen, eight virtual pixels to a cell across and
         * down, whatever the driver takes the mode to be (it may not know
         * a VESA one). */
        cx = 0;
        dx = cols * 8 - 1;
        mouse_call(7, NULL, &cx, &dx);
        cx = 0;
        dx = rows * 8 - 1;
        mouse_call(8, NULL, &cx, &dx);
        /* The driver's own pointer stays hidden (a reset hides it): it
         * draws one only in the BIOS's text modes, not in VESA ones, so
         * DE draws its own in every size (scr_pointer, SCREEN.C). */
    }
    buttons = 0;
    prow = pcol = -1;
    scr_pointer_lost();
}

/* ---- DOS's critical errors -------------------------------------------------------- */
/* When a drive isn't ready (a floppy drive with no disk in it), DOS calls
 * interrupt 24h, whose usual handler asks "Abort, Retry, Fail?" over DE's
 * screen, and Abort ends DE without putting the screen back. While DE has
 * the screen, a handler of its own answers instead: Fail, so the call that
 * met the error just fails, and DE says it can't read or save the file
 * (Ignore if DOS doesn't allow Fail for that call). It is real-mode code,
 * in DOS memory:
 *     test ah, 08h ; jnz fail ; test ah, 20h ; jnz ignore
 *     fail: mov al, 3 ; iret
 *     ignore: mov al, 0 ; iret
 * plat_done puts DOS's own back; and DOS itself puts back the vector it
 * found when the program ends, in any way. TK's, unchanged but for names. */
static const unsigned char crit_code[16] = {
    0xF6, 0xC4, 0x08, 0x75, 0x05, 0xF6, 0xC4, 0x20, 0x75, 0x03, 0xB0, 0x03, 0xCF, 0xB0, 0x00, 0xCF,
};
static __dpmi_raddr crit_old;
static int crit_seg = -1, crit_on;

static void crit_install(void)
{
    __dpmi_raddr a;
    int sel;
    if (crit_on)
        return;
    if (crit_seg < 0) {
        int seg = __dpmi_allocate_dos_memory(1, &sel);
        if (seg == -1)
            return;
        crit_seg = seg;
        dosmemput(crit_code, sizeof crit_code, (unsigned long)seg * 16);
    }
    if (__dpmi_get_real_mode_interrupt_vector(0x24, &crit_old))
        return;
    a.segment = (unsigned short)crit_seg;
    a.offset16 = 0;
    if (!__dpmi_set_real_mode_interrupt_vector(0x24, &a))
        crit_on = 1;
}

/* DOS's own handler back: when DE gives up the screen, and while a
 * program DE starts on DOS's screen runs, which should see DOS's usual
 * question. (A build whose output goes to a log runs with DE's: DE's
 * screen stays, and nobody would see DOS's question there.) */
static void crit_remove(void)
{
    if (crit_on) {
        __dpmi_set_real_mode_interrupt_vector(0x24, &crit_old);
        crit_on = 0;
    }
}

/* Keys left in the BIOS's buffer, and the BIOS's note of a Ctrl+Break,
 * are DE's, not DOS's: let go, so the prompt after DE neither takes a key
 * typed for DE nor answers "^C" to a Ctrl+C (Copy) DE had. */
static void keys_clear(void)
{
    int ints = __dpmi_get_and_disable_virtual_interrupt_state();
    _farpokew(_dos_ds, BIOS_KBD_HEAD, _farpeekw(_dos_ds, BIOS_KBD_TAIL));
    _farpokeb(_dos_ds, BIOS_BREAK, (unsigned char)(_farpeekb(_dos_ds, BIOS_BREAK) & 0x7F));
    __dpmi_get_and_set_virtual_interrupt_state(ints);
}

/* ---- starting and ending ------------------------------------------------------------ */
/* Ctrl+C and Ctrl+Break are keys while DE has the screen: DJGPP is told
 * not to turn them into SIGINT, and SIGINT is ignored. Both are put back
 * as DE found them. */
static int ctrl_c_was = 1;
static void (*int_was)(int);
static const int crash_signals[] = { SIGSEGV, SIGFPE, SIGILL, SIGABRT };
#define NCRASH ((int)(sizeof crash_signals / sizeof crash_signals[0]))
static void (*crash_was[NCRASH])(int);
static void give_screen(void);

/* Everything DE changed, back as DOS had it: on the way out however DE
 * ends (plat_done, an exit from anywhere, a crash). Nothing is freed: on
 * a crash the heap may be damaged. */
static void back_to_dos(void)
{
    if (!have_screen)
        return;
    crit_remove();
    give_screen();                     /* the size and font, the colours, blinking, the cursor, DOS's text */
    __djgpp_set_ctrl_c(ctrl_c_was);
    keys_clear();
}

/* A crash (a bad pointer, a division by zero, abort, an instruction the
 * processor doesn't have): the screen is put back, then the signal does
 * what it would have done, so DJGPP still says what happened, on DOS's
 * screen. The default action is set first, and busy stops a second try,
 * so a crash while putting the screen back ends DE rather than looping. */
static void crashed(int sig)
{
    static volatile sig_atomic_t busy;
    signal(sig, SIG_DFL);
    if (!busy) {
        busy = 1;
        back_to_dos();
    }
    raise(sig);
}

int plat_init(void)
{
    static int at_exit;
    int i;
    if (ScreenRows() < 25 || ScreenCols() < 80)
        return 1;
#ifdef _STAT_EXEC_MAGIC
    /* DE asks stat only whether a name is a file or a folder, how long it
     * is and when it changed. Left alone, DJGPP's stat also opens each file
     * to see if it is a program, and counts what is in each folder: many
     * times the work, for every name in a list. */
    _djstat_flags = _STAT_INODE | _STAT_EXEC_EXT | _STAT_EXEC_MAGIC | _STAT_DIRSIZE | _STAT_ROOT_TIME | _STAT_WRITEBIT;
#endif
    mode = _farpeekb(_dos_ds, BIOS_MODE);
    vga = find_vga();
    dos_rows = ScreenRows();
    dos_cols = ScreenCols();
    dos_font = _farpeekw(_dos_ds, BIOS_POINTS);
    dos_vesa = vesa_now();
    own_rows = own_cols = changed = 0;
    nfound = -1;
    if (vga && !pal_known)
        pal_learn();                   /* DOS's colours, before any mode set loses them */
    keep_user_screen();
    crit_install();
    ctrl_c_was = __djgpp_set_ctrl_c(0);    /* Ctrl-C is Copy, not Stop */
    int_was = signal(SIGINT, SIG_IGN);
    if (!at_exit)                      /* exit() from anywhere, without plat_done */
        at_exit = !atexit(back_to_dos);
    for (i = 0; i < NCRASH; i++)
        crash_was[i] = signal(crash_signals[i], crashed);
    take_screen();
    return 0;
}

/* Give the screen back to DOS, as it was: DOS's own size and font, the
 * colours, the cursor, and what DOS showed. The driver's mouse pointer
 * stays hidden, as the reset left it; DE's own is gone with DE's screen.
 * If the screen is not in DOS's mode and size now (a program set one of
 * its own), DOS's mode is set again whatever DE thinks it left. */
static void give_screen(void)
{
    have_screen = 0;
    if (_farpeekb(_dos_ds, BIOS_MODE) != mode || ScreenRows() != dos_rows || ScreenCols() != dos_cols)
        changed = 1;
    size_back();
    blink(1);
    pal_show(0);
    cursor_shape(0x0607);
    put_user_screen();
}

void plat_done(void)
{
    int i;
    if (!have_screen)
        return;
    plat_repeat(0);
    back_to_dos();
    for (i = 0; i < NCRASH; i++)       /* DOS's screen is back: a crash now is an ordinary one */
        signal(crash_signals[i], crash_was[i] == SIG_ERR ? SIG_DFL : crash_was[i]);
    signal(SIGINT, int_was == SIG_ERR ? SIG_DFL : int_was);
    free(shown);
    shown = NULL;
}

int plat_rows(void) { return rows; }
int plat_cols(void) { return cols; }

/* Only the rows that changed are written. (The pointer DE draws is in
 * the cells it is given: the driver's is never shown, so there is no
 * hiding it while the screen is written.) */
void plat_show(const unsigned short *cells, int row, int col, int cursor)
{
    int r, n = cols * 2;
    for (r = 0; r < rows; r++) {
        const unsigned short *line = cells + r * cols;
        if (shown && !memcmp(shown + r * cols, line, n))
            continue;
        ScreenUpdateLine(line, r);
        if (shown)
            memcpy(shown + r * cols, line, n);
    }
    if (cursor != shape) {
        cursor_shape(cursor == 0 ? 0x2000 : cursor == 2 ? 0x0007 : 0x0607);
        shape = cursor;
    }
    if (cursor && (row != crow || col != ccol)) {
        ScreenSetCursor(row, col);
        crow = row;
        ccol = col;
    }
}

/* One cell, straight into the text screen's memory: the pointer as it
 * moves, and the cell it leaves. */
void plat_cell(int row, int col, unsigned short cell)
{
    if (row < 0 || row >= rows || col < 0 || col >= cols)
        return;
    _farpokew(_dos_ds, ScreenPrimary + 2 * (row * cols + col), cell);
    if (shown)
        shown[row * cols + col] = cell;
}

/* What INT 16h AH=12h would say about Shift and Ctrl, read straight from
 * the BIOS's memory. */
static int shift_flags(void)
{
    return _farpeekb(_dos_ds, BIOS_SHIFT);
}

static int key_waiting(void)
{
    return _farpeekw(_dos_ds, BIOS_KBD_HEAD) != _farpeekw(_dos_ds, BIOS_KBD_TAIL);
}

long plat_ms(void)
{
    return (long)(_farpeekl(_dos_ds, BIOS_TICKS) * 54.9254);
}

/* Fast: a key held down repeats after a quarter of a second, 30 times a
 * second. Off: half a second, as DOSBox-X starts. (INT 16h AX=0305h.) */
void plat_repeat(int fast)
{
    __dpmi_regs r;
    if (!fast && !repeat_set)
        return;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x0305;
    r.h.bh = fast ? 0 : 1;             /* delay: 0 = 250 ms, 1 = 500 ms */
    r.h.bl = 0;                        /* rate: 0 = 30 a second */
    bios(0x16, &r);
    repeat_set = fast;
}

int plat_shift(void)
{
    return (shift_flags() & 3) != 0;
}

/* The Alt key's letters, by scan code. */
static int alt_letter(int scan)
{
    static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM", digits[] = "1234567890";
    if (scan >= 0x10 && scan <= 0x19) return row1[scan - 0x10];
    if (scan >= 0x1E && scan <= 0x26) return row2[scan - 0x1E];
    if (scan >= 0x2C && scan <= 0x32) return row3[scan - 0x2C];
    if (scan >= 0x78 && scan <= 0x81) return digits[scan - 0x78];
    switch (scan) {
    case 0x27: return ';';
    case 0x28: return '\'';
    case 0x33: return ',';
    case 0x34: return '.';
    case 0x35: return '/';
    case 0x82: return '-';
    case 0x83: return '=';
    }
    return 0;
}

/* A BIOS keystroke (scan code << 8 | character) as one of DE's keys. */
static int translate(int ax)
{
    int scan = (ax >> 8) & 0xFF, ch = ax & 0xFF, f = shift_flags();
    int shift = (f & 3) ? KM_SHIFT : 0;
    if (ch == 0 || (ch == 0xE0 && scan != 0)) {
        int a;
        switch (scan) {
        case 0x48: return DK_UP | shift;
        case 0x50: return DK_DOWN | shift;
        case 0x4B: return DK_LEFT | shift;
        case 0x4D: return DK_RIGHT | shift;
        case 0x47: return DK_HOME | shift;
        case 0x4F: return DK_END | shift;
        case 0x49: return DK_PGUP | shift;
        case 0x51: return DK_PGDN | shift;
        case 0x52: return DK_INS | shift;
        case 0x53: return DK_DEL | shift;
        case 0x8D: return KM_CTRL | DK_UP | shift;
        case 0x91: return KM_CTRL | DK_DOWN | shift;
        case 0x73: return KM_CTRL | DK_LEFT | shift;
        case 0x74: return KM_CTRL | DK_RIGHT | shift;
        case 0x77: return KM_CTRL | DK_HOME | shift;
        case 0x75: return KM_CTRL | DK_END | shift;
        case 0x84: return KM_CTRL | DK_PGUP | shift;
        case 0x76: return KM_CTRL | DK_PGDN | shift;
        case 0x92: return KM_CTRL | DK_INS;
        case 0x93: return KM_CTRL | DK_DEL;
        case 0x98: return KM_ALT | DK_UP;
        case 0xA0: return KM_ALT | DK_DOWN;
        case 0x9B: return KM_ALT | DK_LEFT;
        case 0x9D: return KM_ALT | DK_RIGHT;
        case 0x0F: return KM_SHIFT | DK_TAB;
        case 0x94: return KM_CTRL | DK_TAB;
        case 0x0E: return KM_ALT | DK_BACKSPACE;
        case 0x1C: case 0xA6: return KM_ALT | DK_ENTER;
        case 0x85: return DK_F11;
        case 0x86: return DK_F12;
        case 0x87: return KM_SHIFT | DK_F11;
        case 0x88: return KM_SHIFT | DK_F12;
        case 0x89: return KM_CTRL | DK_F11;
        case 0x8A: return KM_CTRL | DK_F12;
        case 0x8B: return KM_ALT | DK_F11;
        case 0x8C: return KM_ALT | DK_F12;
        }
        if (scan >= 0x3B && scan <= 0x44) return DK_F1 + scan - 0x3B;
        if (scan >= 0x54 && scan <= 0x5D) return KM_SHIFT | (DK_F1 + scan - 0x54);
        if (scan >= 0x5E && scan <= 0x67) return KM_CTRL | (DK_F1 + scan - 0x5E);
        if (scan >= 0x68 && scan <= 0x71) return KM_ALT | (DK_F1 + scan - 0x68);
        a = alt_letter(scan);
        return a ? KM_ALT | a : DK_NONE;
    }
    if (ch == 8 && scan == 0x0E) return DK_BACKSPACE;
    if (ch == 0x7F && scan == 0x0E) return KM_CTRL | DK_BACKSPACE;
    if (ch == 9 && scan == 0x0F) return DK_TAB;
    if (ch == 13 && (scan == 0x1C || scan == 0xE0)) return DK_ENTER;
    if (ch == 10 && (scan == 0x1C || scan == 0xE0)) return KM_CTRL | DK_ENTER;
    if (ch == 27 && scan == 0x01) return DK_ESC;
    if (ch < 32) return KM_CTRL | ('@' + ch) | shift;     /* Ctrl-A is 1 */
    if (ch == ' ' && (f & 4)) return KM_CTRL | ' ';         /* Ctrl-Space */
    return ch;
}

/* The mouse's place, and the wheel's steps kept for plat_key; DE's
 * pointer follows if it moved. Returns the buttons (bit 0: the left). */
static int mouse_poll(int *row, int *col)
{
    int b = 0, x = 0, y = 0;
    mouse_call(3, &b, &x, &y);
    if (has_wheel)
        wheel_left += (signed char)(b >> 8);   /* down is positive */
    *row = y / 8;
    *col = x / 8;
    if (*row > rows - 1) *row = rows - 1;
    if (*col > cols - 1) *col = cols - 1;
    if (*row != prow || *col != pcol) {
        prow = *row;                   /* it moved: DE's pointer follows, two cells written */
        pcol = *col;
        scr_pointer(*row, *col);
    }
    return b & 0xFF;
}

/* Is a key waiting that DE will act on? The main loop draws only when
 * none is, so keys that come faster than the screen can be drawn are all
 * taken first, and holding a key down never runs on after it's let go.
 * Past any key DE doesn't act on (Ctrl+Break's 0000h): the buffer is a
 * ring of 16 words at 41Eh-43Dh. */
int plat_pending(void)
{
    unsigned head = _farpeekw(_dos_ds, BIOS_KBD_HEAD), tail = _farpeekw(_dos_ds, BIOS_KBD_TAIL), k;
    int n;
    if (wheel_left)             /* plat_key will return the buffered steps */
        return 1;
    for (n = 0; head != tail && n < 16; n++) {
        k = _farpeekw(_dos_ds, 0x400 + head);
        if ((k & 0xFF) == 0xF0 && (k >> 8))
            k &= 0xFF00;               /* as INT 16h AH=10h gives it */
        if (translate(k) != DK_NONE)
            return 1;
        head = head + 2 >= 0x3E ? 0x1E : head + 2;
    }
    return 0;
}

/* Left-button presses since the last time asked (INT 33h function 5),
 * and where the last one was: a click quicker than one look at the
 * mouse's state still counts, and is where the button went down. */
static int presses(int *row, int *col)
{
    int bx = 0, cx = 0, dx = 0;
    mouse_call(5, &bx, &cx, &dx);
    *row = dx / 8;
    *col = cx / 8;
    if (*row > rows - 1) *row = rows - 1;
    if (*col > cols - 1) *col = cols - 1;
    return bx;
}

/* ...and its releases (function 6), and where the last one was: a click
 * ends where the button came up, not where the mouse has got to since. */
static int releases(int *row, int *col)
{
    int bx = 0, cx = 0, dx = 0;
    mouse_call(6, &bx, &cx, &dx);
    *row = dx / 8;
    *col = cx / 8;
    if (*row > rows - 1) *row = rows - 1;
    if (*col > cols - 1) *col = cols - 1;
    return bx;
}

/* One look at the mouse can find more than one thing that happened since
 * the last (a press and its release; a release and the next press): they
 * wait here, oldest first, and plat_key gives them one at a time. */
static struct { int event, row, col; } mq[3];
static int mqn;

static void mq_add(int event, int row, int col)
{
    if (mqn < 3) {
        mq[mqn].event = event;
        mq[mqn].row = row;
        mq[mqn].col = col;
        mqn++;
    }
}

int plat_key(void)
{
    for (;;) {
        __dpmi_regs r;
        if (key_waiting()) {
            int k;
            memset(&r, 0, sizeof r);
            r.h.ah = 0x10;             /* read it, extended keys too */
            bios(0x16, &r);
            k = translate(r.x.ax);
            if (k != DK_NONE) {
                ed_awake();            /* (a key: no recovery copy is written just after it) */
                return k;
            }
            continue;
        }
        if (has_mouse) {
            int row, col, b, pr, pc, np, rr, rc, nr;
            if (!mqn) {
                b = mouse_poll(&row, &col);
                np = presses(&pr, &pc);
                nr = releases(&rr, &rc);
                if (!nr) {             /* (a driver without function 6: where the mouse is) */
                    rr = row;
                    rc = col;
                }
                if (np) {              /* pressed since the last look, where the driver saw it go down */
                    if (buttons & 1)   /* (and let go before that: the earlier press ends first) */
                        mq_add(M_RELEASE, (b & 1) ? rr : mrow, (b & 1) ? rc : mcol);
                    mq_add(M_PRESS, pr, pc);
                    if (!(b & 1))
                        mq_add(M_RELEASE, rr, rc);     /* ...and let go already: a click */
                    buttons = b;
                } else if ((b & 1) != (buttons & 1)) {
                    buttons = b;
                    if (b & 1)
                        mq_add(M_PRESS, row, col);
                    else
                        mq_add(M_RELEASE, rr, rc);
                } else if ((b & 1) && (row != mrow || col != mcol))
                    mq_add(M_DRAG, row, col);
                else if (wheel_left) {
                    mouse.row = row;
                    mouse.col = col;
                    mouse.event = M_WHEEL;
                    mouse.wheel = wheel_left;      /* all the steps so far, at once */
                    wheel_left = 0;
                    return ed_awake(), DK_MOUSE;
                }
            }
            if (mqn) {
                mouse.event = mq[0].event;
                mrow = mouse.row = mq[0].row;
                mcol = mouse.col = mq[0].col;
                mqn--;
                memmove(mq, mq + 1, (size_t)mqn * sizeof *mq);
                return ed_awake(), DK_MOUSE;
            }
        }
        ed_idle();                     /* (it looks at the clock: recovery copies, at a calm moment) */
        __dpmi_yield();                /* let DOSBox-X rest while nothing happens */
    }
}

/* ---- running programs ----------------------------------------------------------- */

/* The build's seconds. A build runs with DE's screen showing, and DE does
 * nothing until it ends: so a small real-mode handler of INT 1Ch, which
 * the BIOS calls 18.2 times a second whatever runs (a DJGPP program's
 * timer interrupts reach it too), counts the seconds in the box. Every
 * 18 ticks it adds one and writes the number's digits straight into the
 * text screen, right to left, then goes on to the handler before it. Its
 * source is TICKER.ASM: data first (ticks, seconds, the screen's segment,
 * the last digit's offset, the old vector), the code from byte 12. */
static const unsigned char tick_code[83] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x50, 0x53, 0x52, 0x57,
    0x1E, 0x06, 0x0E, 0x1F, 0xFF, 0x06, 0x00, 0x00, 0x83, 0x3E, 0x00, 0x00, 0x12, 0x72, 0x29, 0xC7,
    0x06, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x06, 0x02, 0x00, 0xA1, 0x02, 0x00, 0x8E, 0x06, 0x04, 0x00,
    0x8B, 0x3E, 0x06, 0x00, 0xBB, 0x0A, 0x00, 0x31, 0xD2, 0xF7, 0xF3, 0x80, 0xC2, 0x30, 0x26, 0x88,
    0x15, 0x83, 0xEF, 0x02, 0x85, 0xC0, 0x75, 0xEF, 0x07, 0x1F, 0x5F, 0x5A, 0x5B, 0x58, 0x2E, 0xFF,
    0x2E, 0x08, 0x00,
};
static int tick_seg = -1, tick_row = -1, tick_col;
static __dpmi_raddr tick_old;

void plat_ticker(int row, int col)
{
    tick_row = row;
    tick_col = col;
}

/* In for one build: 1 if it is. */
static int tick_install(void)
{
    unsigned char t[sizeof tick_code];
    unsigned at;
    __dpmi_raddr a;
    int sel;
    if (tick_row < 0 || tick_row >= rows || tick_col < 0 || tick_col + 4 > cols)
        return 0;
    if (tick_seg < 0) {
        int seg = __dpmi_allocate_dos_memory((int)(sizeof tick_code + 15) / 16, &sel);
        if (seg == -1)
            return 0;
        tick_seg = seg;
    }
    if (__dpmi_get_real_mode_interrupt_vector(0x1C, &tick_old))
        return 0;
    memcpy(t, tick_code, sizeof t);
    at = (unsigned)(tick_row * cols + tick_col + 3) * 2;
    t[4] = (unsigned char)(ScreenPrimary >> 4);
    t[5] = (unsigned char)(ScreenPrimary >> 12);
    t[6] = (unsigned char)at;
    t[7] = (unsigned char)(at >> 8);
    t[8] = (unsigned char)tick_old.offset16;
    t[9] = (unsigned char)(tick_old.offset16 >> 8);
    t[10] = (unsigned char)tick_old.segment;
    t[11] = (unsigned char)(tick_old.segment >> 8);
    dosmemput(t, sizeof t, (unsigned long)tick_seg * 16);
    a.segment = (unsigned short)tick_seg;
    a.offset16 = 12;
    return !__dpmi_set_real_mode_interrupt_vector(0x1C, &a);
}

/* A key, after the ones typed while the program ran (they were for it). */
static void wait_key(void)
{
    __dpmi_regs r;
    while (key_waiting()) {
        memset(&r, 0, sizeof r);
        r.h.ah = 0x10;
        bios(0x16, &r);
    }
    memset(&r, 0, sizeof r);
    r.h.ah = 0x10;
    bios(0x16, &r);
}

/* Leave DE's screen to a program: the screen as DOS had it, with DOS's
 * size, colours, cursor and blinking, no mouse pointer, and DOS's own
 * critical-error handler. */
static void leave_screen(void)
{
    crit_remove();
    give_screen();
}

/* Back from a program: DOS's mode and size if the program changed them,
 * then DE's own size, the screen's size read again, DE's colours, mouse
 * and handler. take_screen forgets what was shown, so the next show
 * writes every cell. */
static void come_back(void)
{
    if (_farpeekb(_dos_ds, BIOS_MODE) != mode || ScreenRows() != dos_rows || ScreenCols() != dos_cols) {
        if (!pal_known)
            pal_learn();
        changed = 1;                   /* the program left another mode or size: DOS's again, */
        size_back();                   /* then DE's own (take_screen) */
    }
    take_screen();
    crit_install();
}

static char say_next[200];

void plat_exec_say(const char *line)
{
    snprintf(say_next, sizeof say_next, "%s", line);
}

int plat_exec(const char *cmd, const char *log)
{
    int st, fast = repeat_set, ticking;
    if (log) {
        /* what it says, both ways it says it, into the log; the screen stays DE's */
        int fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR), o1, o2;
        if (fd < 0)
            return -1;
        fflush(stdout);
        fflush(stderr);
        o1 = dup(1);
        o2 = dup(2);
        dup2(fd, 1);
        dup2(fd, 2);
        close(fd);
        ticking = tick_install();
        st = system(cmd);
        if (ticking)
            __dpmi_set_real_mode_interrupt_vector(0x1C, &tick_old);
        tick_row = -1;
        if (has_mouse) {               /* presses while it ran were not for DE */
            int pr, pc;
            presses(&pr, &pc);
            releases(&pr, &pc);
            mqn = 0;
        }
        fflush(stdout);
        fflush(stderr);
        dup2(o1, 1);
        dup2(o2, 2);
        close(o1);
        close(o2);
        if (shown)
            memset(shown, 0xFF, rows * cols * 2);   /* it may have written on the screen itself */
        return st;
    }
    /* the program gets the screen, as DOS had it, cleared: one run's
     * output is not read as the last one's */
    tick_row = -1;
    leave_screen();
    ScreenClear();
    ScreenSetCursor(0, 0);
    if (say_next[0]) {
        printf("%s\n", say_next);
        fflush(stdout);
        say_next[0] = 0;
    }
    st = system(cmd);
    keep_user_screen();                /* for Alt+F5 */
    if (_farpeekb(_dos_ds, BIOS_MODE) != mode) {
        __dpmi_regs r;                 /* it changed the video mode: DOS's again, for the message */
        memset(&r, 0, sizeof r);
        r.h.al = (unsigned char)mode;
        bios(0x10, &r);
    }
    fputs("\r\nPress a key to go back to DE.", stdout);
    fflush(stdout);
    wait_key();
    come_back();
    if (fast)
        plat_repeat(1);                /* the program may have changed it */
    return st;
}

int plat_user_text(char *out, int size)
{
    int r, c, n = 0;
    out[0] = 0;
    if (!user_ok)
        return 0;
    for (r = 0; r < user_rows; r++) {
        int e = user_cols;
        while (e > 0 && (user[r * user_cols + e - 1] & 0xFF) == ' ')
            e--;
        for (c = 0; c < e && n < size - 2; c++)
            out[n++] = (char)(user[r * user_cols + c] & 0xFF);
        if (n < size - 1)
            out[n++] = '\n';
    }
    out[n] = 0;
    return n;
}

void plat_user_screen(void)
{
    give_screen();
    wait_key();
    take_screen();
}

/* ---- the debugger's two screens -------------------------------------------------
 * The program being debugged and DE share one screen. While the program
 * runs it has its own; when it stops, that is kept and DE's is put back.
 * A text screen is kept whole (keep_user_screen). Of a graphics screen,
 * the mode is kept, and for the VGA's 320x200 mode (13h) its picture and
 * colours too; another graphics mode is set again, blank. */
static int dbg_mode = -1;              /* the program's video mode while DE has the screen; -1: a text screen, kept in user */
static unsigned char *dbg_pic;         /* mode 13h: its 64000 pixels, then its 256 colours */
#define PIC_SIZE (64000 + 768)

static void dbg_keep(void)
{
    int m = _farpeekb(_dos_ds, BIOS_MODE) & 0x7F;
    keep_user_screen();
    dbg_mode = user_ok ? -1 : m;
    if (dbg_mode == 0x13) {
        int i;
        if (!dbg_pic) dbg_pic = malloc(PIC_SIZE);
        if (dbg_pic) {
            dosmemget(0xA0000, 64000, dbg_pic);
            for (i = 0; i < 256; i++) {        /* each colour, asked of the BIOS as pal_learn asks */
                __dpmi_regs r;
                memset(&r, 0, sizeof r);
                r.x.ax = 0x1015;
                r.x.bx = (unsigned short)i;
                bios(0x10, &r);
                dbg_pic[64000 + 3 * i] = r.h.dh;
                dbg_pic[64000 + 3 * i + 1] = r.h.ch;
                dbg_pic[64000 + 3 * i + 2] = r.h.cl;
            }
        }
    }
}

static void dbg_put(void)
{
    if (dbg_mode < 0) return;          /* a text screen: give_screen put it back */
    {
        __dpmi_regs r;
        memset(&r, 0, sizeof r);
        r.h.al = (unsigned char)dbg_mode;
        bios(0x10, &r);
    }
    if (dbg_mode == 0x13 && dbg_pic) {
        int i;
        for (i = 0; i < 256; i++)
            dac_set(i, dbg_pic[64000 + 3 * i], dbg_pic[64000 + 3 * i + 1], dbg_pic[64000 + 3 * i + 2]);
        dosmemput(dbg_pic, 64000, 0xA0000);
    }
}

void plat_dbg_screen(int theirs)
{
    if (theirs == 1) {
        leave_screen();                /* DOS's screen as the program left it (a new run: as DOS had it) */
        dbg_put();
    } else {
        dbg_keep();
        if (theirs == 2 && dbg_mode >= 0) {
            user_ok = 0;               /* it ended in a graphics mode: nothing to show for Alt-F5 */
            dbg_mode = -1;
        }
        come_back();
    }
}

void plat_dbg_show(void)
{
    leave_screen();
    dbg_put();
    wait_key();
    dbg_keep();
    come_back();
}

int plat_mtime(const char *path, long *out)
{
    struct stat st;
    if (stat(path, &st))
        return -1;
    *out = (long)st.st_mtime;
    return 0;
}

void plat_fullpath(const char *in, char *out)
{
    _fixpath(in, out);
}
