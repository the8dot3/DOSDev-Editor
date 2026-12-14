/* DE - the debugger: running the project's program a line at a time,
 * inside the editor.
 *
 * Three things work together:
 *
 *   DWARF.C     reads the notes GCC wrote into the program with -g: which
 *               address is which line, and where each variable lives
 *   the platform (plat_dbg_..., DBGDOS.C in DOS) loads the program as a
 *               child of DE, runs it, and reads its registers and memory
 *   this file   decides where it stops, and shows what it finds
 *
 * A breakpoint is one byte written into the program's own code: INT 3
 * (CCh), the instruction the 386 has for debuggers. When the program
 * runs into it, control comes back here, and the byte that was there is
 * put back before that instruction is run. To step a line, the program
 * is run one machine instruction at a time (the processor's trap flag)
 * until the notes say the address belongs to another line; a call is
 * run through to the place it returns to.
 *
 * While a program is stopped, DE is in debug mode: the text can be looked
 * at and breakpoints set, but not changed (the program was built from the
 * text as it is), and F7, F8, F9 and F4 drive the program (dbg_key).
 *
 * The rules:
 *  D1 Whenever the program is not running, every breakpoint's byte in
 *     memory is DE's INT 3, and DE has the program's own byte kept (bps).
 *  D2 The program's own instruction under a breakpoint is run with its
 *     own byte in place, and the INT 3 put back straight after (go).
 *  D3 DE's screen is on show only while the program is stopped; the
 *     program runs on its own screen, kept between runs (plat_dbg_screen).
 *  D4 A program that ended or crashed is never run again: ended, the
 *     session is over; crashed, it can be looked at until it is ended. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "DE.H"
#include "DWARF.H"

#define NBP 64
#define NWATCH 8
#define NVARS 40
#define STEPS 400000L              /* instructions a single step may take before DE gives up on it */

typedef struct { unsigned long addr; unsigned char old; } Bp;
typedef struct { char name[DW_NAME], value[96]; int changed; } Shown;

static const unsigned char INT3 = 0xCC;
static int on, dead;
static Bp bps[NBP];
static int nbps;
static unsigned long temp;             /* a breakpoint for one run (run_to), or 0 */
static DwMachine mach;                 /* the program's registers, as it stopped */
static DwMachine view;                 /* ...and those of the function shown (a caller's, when it stopped in code with no source) */
static DwFunc fn;
static int in_fn;
static char at_file[DE_PATH];
static int at_line = -1;
static char dir[DE_PATH], old_dir[DE_PATH], prog[64];
static char watch[NWATCH][DW_NAME];
static int nwatch;
static Shown shown[NVARS], before[NVARS];
static int nshown, nbefore;

int dbg_active(void) { return on; }
int dbg_rows(void) { return on ? DBG_PANEL : 0; }

static int rd(unsigned long addr, void *buf, int n) { return plat_dbg_read(addr, buf, n); }

static void regs(void)
{
    plat_dbg_regs(mach.reg, &mach.pc);
    mach.read = rd;
}

/* ---- breakpoints ---------------------------------------------------------------- */

static int bp_find(unsigned long addr)
{
    int i;
    for (i = 0; i < nbps; i++)
        if (bps[i].addr == addr) return i;
    return -1;
}

static void bp_put(unsigned long addr)
{
    if (!addr || bp_find(addr) >= 0 || nbps == NBP) return;
    if (!plat_dbg_read(addr, &bps[nbps].old, 1)) return;
    bps[nbps].addr = addr;
    plat_dbg_write(addr, &INT3, 1);                    /* D1 */
    nbps++;
}

static void bps_take(void)
{
    while (nbps > 0) {
        nbps--;
        plat_dbg_write(bps[nbps].addr, &bps[nbps].old, 1);
    }
}

/* The editor's breakpoints (MARKS.C), as addresses in the program. A
 * line that made no code gets the next line that did, as GDB does. */
void dbg_sync(void)
{
    const char *path;
    int i, line, kind, real;
    if (!on || dead) return;
    bps_take();
    for (i = 0; mark_get(i, &path, &line, &kind); i++)
        if (kind == MK_BREAK)
            bp_put(dw_addr(path, line + 1, &real));
}

/* ---- running ---------------------------------------------------------------------- */

/* Runs the program on: one instruction, or until something stops it. */
static int go(int one, int *code)
{
    int r, i = bp_find(mach.pc);
    if (i >= 0) {                                      /* D2: standing on a breakpoint */
        plat_dbg_write(bps[i].addr, &bps[i].old, 1);
        r = plat_dbg_run(1, code);
        plat_dbg_write(bps[i].addr, &INT3, 1);
        regs();
        if (one || r != DBG_STEP) return r;
    } else if (one) {
        r = plat_dbg_run(1, code);
        regs();
        return r;
    }
    r = plat_dbg_run(0, code);
    regs();
    /* An INT 3 has been run when it stops: back onto the instruction
     * it stood for, if it is one of DE's. */
    if (r == DBG_BREAK && mach.pc && (bp_find(mach.pc - 1) >= 0 || mach.pc - 1 == temp)) {
        plat_dbg_set_pc(mach.pc - 1);
        regs();
    }
    return r;
}

/* Runs until addr is reached, or something else stops it first. */
static int run_to(unsigned long addr, int *code)
{
    unsigned char old;
    int r;
    if (bp_find(addr) >= 0 || !plat_dbg_read(addr, &old, 1))
        return go(0, code);
    plat_dbg_write(addr, &INT3, 1);
    temp = addr;
    r = go(0, code);
    temp = 0;
    if (r != DBG_EXIT)
        plat_dbg_write(addr, &old, 1);
    return r;
}

static int line_at(unsigned long pc)
{
    const char *f;
    int l = 0;
    return dw_line(pc, &f, &l) ? l : 0;
}

/* To the next line. A call is run through (F8), or gone into when the
 * function called has source (F7, into). */
static int step(int into, int *code)
{
    DwFunc f0, f;
    int have0 = dw_func(mach.pc, &f0), l0 = line_at(mach.pc), r;
    unsigned long sp_start = mach.reg[4];
    long n;
    for (n = 0; n < STEPS; n++) {
        unsigned long pc0 = mach.pc, sp0 = mach.reg[4], ret = 0;
        r = go(1, code);
        if (r != DBG_STEP) return r;
        /* A call was made if the stack is one word deeper and that word
         * is the address just after the instruction: where it returns. */
        if (mach.reg[4] == sp0 - 4 && plat_dbg_read(mach.reg[4], &ret, 4) && ret > pc0 && ret <= pc0 + 7) {
            if (into && dw_func(mach.pc, &f) && line_at(mach.pc)) {
                const char *file;
                int l, real;
                unsigned long a;
                dw_line(mach.pc, &file, &l);
                a = dw_addr(file, l, &real);           /* past its opening, where its variables can be read */
                if (a > mach.pc && a < f.high) {
                    r = run_to(a, code);
                    return r == DBG_BREAK ? DBG_STEP : r;
                }
                return DBG_STEP;
            }
            r = run_to(ret, code);
            if (r != DBG_BREAK || mach.pc != ret) return r;    /* a breakpoint inside it, its end, or a crash */
            continue;
        }
        if (have0 && mach.pc >= f0.low && mach.pc < f0.high) {
            int l = line_at(mach.pc);
            if (l && l != l0) return DBG_STEP;
        } else if (line_at(mach.pc)) {
            return DBG_STEP;                           /* back in the function that called this one */
        } else if (mach.reg[4] > sp_start) {
            return go(0, code);                        /* out of main, into the C library: run on to the end */
        }
    }
    return DBG_STEP;
}

/* Out of this function: to where it was called from. Its frame says
 * where: the return address is the word above the saved EBP. */
static int step_out(int *code)
{
    unsigned long ret = 0;
    if (!plat_dbg_read(mach.reg[5] + 4, &ret, 4) || !ret || !line_at(ret))
        return go(0, code);
    return run_to(ret, code);
}

/* ---- where it is, and what is there --------------------------------------------- */

static void full_path(const char *file, char *out)
{
    if (file[0] == '/' || file[0] == '\\' || (file[0] && file[1] == ':'))
        snprintf(out, DE_PATH, "%s", file);
    else
        path_join(dir, file, out);
}

/* Shows the line the program is at. In code with no source (the C
 * library: a crash in strcpy, say), the line that called it, found by
 * walking up the frames: each holds the caller's EBP, then the address
 * to return to. */
static int locate(void)
{
    const char *file = NULL;
    int line = 0, up;
    char path[DE_PATH];
    view = mach;
    for (up = 0; up < 24 && !dw_line(view.pc, &file, &line); up++) {
        unsigned long frame[2];
        if (!plat_dbg_read(view.reg[5], frame, 8) || !frame[1] || frame[0] <= view.reg[5]) break;
        view.reg[5] = frame[0];
        view.pc = frame[1] - 1;                        /* inside the call, not after it */
        file = NULL;
    }
    in_fn = dw_func(view.pc, &fn);
    at_file[0] = 0;
    at_line = -1;
    if (!file || !line) return 0;
    full_path(file, path);
    if (ed_jump(path, line, 0)) return 0;
    snprintf(at_file, sizeof at_file, "%s", B_CUR->path);      /* as the editor names the file it opened */
    at_line = line - 1;
    return up ? 2 : 1;
}

int dbg_line(const Buffer *b)
{
    return on && at_line >= 0 && ed_same_path(b->path, at_file) ? at_line : -1;
}

static int find_var(const char *name, DwVar *v)
{
    DwVar all[NVARS];
    int i, n = in_fn ? dw_locals(&fn, view.pc, all, NVARS) : 0;
    for (i = n - 1; i >= 0; i--)                       /* the innermost of that name */
        if (!strcmp(all[i].name, name)) { *v = all[i]; return 1; }
    return dw_global(name, v);
}

/* The panel's lines: the function's parameters and variables, then the
 * names being watched. One that changed since the last stop is marked. */
static void collect(void)
{
    DwVar all[NVARS], v;
    int i, j, n;
    memcpy(before, shown, sizeof before);
    nbefore = nshown;
    nshown = 0;
    n = in_fn ? dw_locals(&fn, view.pc, all, NVARS) : 0;
    for (i = 0; i < n + nwatch && nshown < NVARS; i++) {
        Shown *s = &shown[nshown];
        if (i < n) v = all[i];
        else if (!find_var(watch[i - n], &v)) {
            snprintf(s->name, sizeof s->name, "%s", watch[i - n]);
            snprintf(s->value, sizeof s->value, "(no such variable here)");
            s->changed = 0;
            nshown++;
            continue;
        }
        snprintf(s->name, sizeof s->name, "%s", v.name);
        dw_value(&v, in_fn ? &fn : NULL, &view, s->value, sizeof s->value);
        s->changed = 0;
        for (j = 0; j < nbefore; j++)
            if (!strcmp(before[j].name, s->name) && strcmp(before[j].value, s->value))
                s->changed = 1;
        nshown++;
    }
}

/* ---- a session ----------------------------------------------------------------------- */

static void finish(void)
{
    plat_dbg_end();
    dw_close();
    on = dead = nbps = nshown = nbefore = 0;
    temp = 0;
    at_line = -1;
    at_file[0] = 0;
    if (old_dir[0] && chdir(old_dir)) {
        /* the folder went away: carry on */
    }
    ed_check_disk();                                   /* the program may have written a file that is open */
}

static const char *fault_name(int n)
{
    switch (n) {
    case 0: return "a division by zero";
    case 6: return "an instruction the processor doesn't have";
    case 12: return "the stack ran out";
    case 13: case 14: return "it read or wrote memory that isn't its own";
    case 0x1B: case 0x79: return "stopped with Ctrl+Break";
    default: return "an error the processor caught";
    }
}

static void stopped(int r, int code)
{
    int where;
    if (r == DBG_EXIT) {
        finish();
        scr_sync();
        ed_message(0, "%s ended, exit code %d. Alt-F5 shows its screen.", prog, code);
        return;
    }
    scr_sync();                                        /* it may have left the screen another size */
    where = locate();
    collect();
    if (r == DBG_FAULT) {
        dead = (code != 0x1B && code != 0x79);         /* D4 */
        if (dead)
            ed_message(1, "%s crashed%s: %s. Its variables are as they were. Ctrl-F2 ends it.", prog,
                       where == 2 ? " in a library function called here" : where ? " here" : "", fault_name(code));
        else
            ed_message(0, "Stopped with Ctrl+Break%s.", where ? "" : ", in code with no source: F9 runs on");
    } else if (!where) {
        ed_message(0, "Stopped at address %lX, in code with no source. F9 runs on.", mach.pc);
    } else if (where == 2) {
        ed_message(0, "Stopped in a library function called from this line. Shift-F8 comes back here.");
    }
}

enum { GO, OVER, INTO, OUT, CURSOR };

static void resume(int how)
{
    int r, code = 0, real;
    unsigned long a = 0;
    if (!on) return;
    if (dead) {
        ed_message(1, "%s crashed and can't run on. Ctrl-F2 ends it.", prog);
        return;
    }
    if (how == CURSOR) {
        Buffer *b = B_CUR;
        a = dw_addr(b->path, b->cy + 1, &real);
        if (!a) {
            ed_message(1, "This line made no code in %s.", prog);
            return;
        }
    }
    plat_dbg_screen(1);                                /* D3 */
    switch (how) {
    case OVER: r = step(0, &code); break;
    case INTO: r = step(1, &code); break;
    case OUT: r = step_out(&code); break;
    case CURSOR: r = run_to(a, &code); break;
    default: r = go(0, &code); break;
    }
    if (r != DBG_EXIT)
        plat_dbg_screen(0);
    else
        plat_dbg_screen(2);                            /* its last screen kept, for Alt-F5 */
    stopped(r, code);
}

/* Project > Debug (Alt-F9), after a build that worked: loads the
 * project's program and runs it to its first breakpoint, or to main's
 * first line when there is none. */
void dbg_start(const Project *p)
{
    char exe[DE_PATH];
    DwFunc m;
    const char *file;
    int line, real;
    unsigned long first = 0;
    if (on) {
        resume(GO);
        return;
    }
    if (!p->output[0]) {
        ed_message(1, "The project doesn't say what it makes: add an output = line to project.ini.");
        return;
    }
    snprintf(dir, sizeof dir, "%s", p->dir);
    snprintf(prog, sizeof prog, "%s", p->output);
    path_join(p->dir, p->output, exe);
    if (dw_open(exe)) {
        long t;
        if (plat_mtime(exe, &t))
            ed_message(1, "%s isn't there to debug: F9 builds it.", prog);
        else
            ed_message(1, "%s has no debugging notes: build it with -g (CFLAGS in BUILD.MK).", prog);
        return;
    }
    if (!getcwd(old_dir, sizeof old_dir)) old_dir[0] = 0;
    if (chdir(p->dir)) {
        dw_close();
        ed_message(1, "Can't go to %s.", p->dir);
        return;
    }
    if (plat_dbg_start(exe)) {
        dw_close();
        if (old_dir[0] && chdir(old_dir)) { }
        ed_message(1, "Couldn't load %s to debug it.", prog);
        return;
    }
    on = 1;
    dead = 0;
    nbps = nshown = nbefore = 0;
    regs();
    dbg_sync();
    if (dw_func_named("main", &m) && dw_line(m.low, &file, &line))
        first = dw_addr(file, line, &real);
    {
        int r, code = 0;
        plat_dbg_screen(1);
        r = nbps || !first ? go(0, &code) : run_to(first, &code);
        plat_dbg_screen(r == DBG_EXIT ? 2 : 0);
        stopped(r, code);
    }
}

void dbg_stop(void)
{
    if (!on) return;
    finish();
    scr_sync();
    ed_message(0, "%s was ended.", prog);
}

/* ---- watching and changing ----------------------------------------------------------- */

static void add_watch(void)
{
    char name[DW_NAME] = "";
    DwVar v;
    int i;
    if (!input_box("Watch", "A variable's name:", name, sizeof name) || !name[0]) return;
    if (!find_var(name, &v)) {
        ed_message(1, "No variable called %s here, and no global of that name.", name);
        return;
    }
    for (i = 0; i < nwatch; i++)
        if (!strcmp(watch[i], name)) return;
    if (nwatch == NWATCH) {
        memmove(watch[0], watch[1], sizeof watch[0] * (NWATCH - 1));
        nwatch--;
    }
    snprintf(watch[nwatch++], DW_NAME, "%s", name);
    collect();
}

/* "name = 12": a number (or 'c') into a variable of 1, 2 or 4 bytes
 * held in memory. Others are refused, in words. */
static void change_value(void)
{
    char line[80] = "", name[DW_NAME], type[64];
    char *eq, *val;
    DwVar v;
    unsigned long addr;
    long n;
    int size = 4, k;
    if (dead) {
        ed_message(1, "%s crashed: its variables can be read, not changed.", prog);
        return;
    }
    if (!input_box("Change a value", "name = value:", line, sizeof line) || !(eq = strchr(line, '='))) return;
    *eq = 0;
    val = eq + 1;
    while (*val == ' ') val++;
    k = (int)strlen(line);
    while (k > 0 && line[k - 1] == ' ') line[--k] = 0;
    snprintf(name, sizeof name, "%s", line + strspn(line, " "));
    if (!find_var(name, &v)) {
        ed_message(1, "No variable called %s here.", name);
        return;
    }
    dw_type_name(v.type, type, sizeof type);
    if (strchr(type, '[') || strchr(type, '*') || !strncmp(type, "struct", 6) || !strncmp(type, "union", 5)
        || strstr(type, "float") || strstr(type, "double")) {
        ed_message(1, "%s is %s: only whole numbers and characters can be changed here.", name, type);
        return;
    }
    if (strstr(type, "char")) size = 1;
    else if (strstr(type, "short")) size = 2;
    n = val[0] == '\'' && val[1] ? (unsigned char)val[1] : strtol(val, NULL, 0);
    k = dw_where(&v, in_fn ? &fn : NULL, &view, &addr);
    if (k != 1 || !plat_dbg_write(addr, &n, size)) {
        ed_message(1, "%s isn't kept in memory at this line, so it can't be changed here.", name);
        return;
    }
    collect();
    ed_message(0, "%s is now %ld.", name, n);
}

/* ---- keys and the screen ---------------------------------------------------------------- */

void dbg_command(int cmd)
{
    switch (cmd) {
    case C_DBGGO: resume(GO); break;
    case C_DBGOVER: resume(OVER); break;
    case C_DBGINTO: resume(INTO); break;
    case C_DBGOUT: resume(OUT); break;
    case C_DBGCURSOR: resume(CURSOR); break;
    case C_DBGSTOP: dbg_stop(); break;
    case C_DBGWATCH: if (on) add_watch(); break;
    case C_DBGSET: if (on) change_value(); break;
    }
}

/* A key while a program is stopped: 1 if it was the debugger's. Keys
 * that would change the text are refused; the rest are the editor's. */
int dbg_key(int k)
{
    int base = k & ~(KM_SHIFT | KM_CTRL | KM_ALT), mods = k & (KM_SHIFT | KM_CTRL | KM_ALT);
    if (!on) return 0;
    switch (k) {
    case DK_F8: resume(OVER); return 1;
    case DK_F7: resume(INTO); return 1;
    case KM_SHIFT | DK_F8: resume(OUT); return 1;
    case DK_F4: resume(CURSOR); return 1;
    case DK_F9: case KM_ALT | DK_F9: resume(GO); return 1;
    case KM_CTRL | DK_F2: dbg_stop(); return 1;
    case KM_ALT | DK_F5: plat_dbg_show(); scr_sync(); return 1;
    case KM_CTRL | DK_F7: add_watch(); return 1;
    case KM_ALT | DK_F7: change_value(); return 1;
    case KM_SHIFT | DK_F9: case KM_CTRL | DK_F9:
        ed_message(1, "%s is being debugged: Ctrl-F2 ends it first.", prog);
        return 1;
    }
    if ((!mods && base >= 32 && base <= 255) || k == DK_ENTER || k == DK_BACKSPACE || k == DK_DEL || k == DK_TAB
        || k == (KM_CTRL | 'V') || k == (KM_CTRL | 'X') || k == (KM_CTRL | 'Z') || k == (KM_CTRL | 'Y')) {
        ed_message(1, "%s is stopped here: the text can't be changed until it ends (Ctrl-F2).", prog);
        return 1;
    }
    return 0;
}

/* The panel under the text: a title row, then a variable a row. */
void dbg_paint(int row, int h)
{
    char t[160], where[80] = "";
    int i, w = SC - 2, more;
    if (!on || h < 2) return;
    fill(row, 0, h, SC, ' ', attr[A_TEXT]);
    for (i = 0; i < SC; i++) put(row, i, 0xC4, attr[A_FRAME]);
    for (i = 1; i < h; i++) {
        put(row + i, 0, 0xBA, attr[A_FRAME]);
        put(row + i, SC - 1, 0xBA, attr[A_FRAME]);
    }
    put(row, 0, 0xC7, attr[A_FRAME]);
    put(row, SC - 1, 0xB6, attr[A_FRAME]);
    if (at_line >= 0) snprintf(where, sizeof where, ", %s line %d", base_name(at_file), at_line + 1);
    snprintf(t, sizeof t, " Variables%s%s%s%s ", in_fn ? ": " : "", in_fn ? fn.name : "", in_fn ? "()" : "", where);
    text(row, 2, t, attr[A_TITLE], w - 2);
    more = nshown - (h - 1);
    for (i = 0; i < nshown && i < h - 1; i++) {
        int c = 2 + text(row + 1 + i, 2, shown[i].name, attr[A_KEYWORD], 24);
        if (i == h - 2 && more > 0) {
            snprintf(t, sizeof t, "... and %d more (Ctrl-F7 watches one by name)", more + 1);
            fill(row + 1 + i, 1, 1, w, ' ', attr[A_TEXT]);
            text(row + 1 + i, 2, t, attr[A_COMMENT], w - 2);
            break;
        }
        c += text(row + 1 + i, c, " = ", attr[A_TEXT], 3);
        text(row + 1 + i, c, shown[i].value, attr[shown[i].changed ? A_NUMBER : A_TEXT], SC - 2 - c);
    }
    if (!nshown)
        text(row + 1, 2, in_fn ? "(no variables in this function)" : "(no source here: no variables to show)", attr[A_COMMENT], w - 2);
}
