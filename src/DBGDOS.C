/* DE - the debugger's DOS side, for DJGPP: the program being debugged is
 * loaded and run by DJGPP's debugging library, libdbg (the one its own
 * debuggers are built on). The library keeps the child's registers in a
 * structure of its own, a_tss, and runs it until the processor reports
 * something: an INT 3, a single step, an error, or the call that ends
 * the program.
 *
 * (Tried in DOSBox-X: its hardware breakpoints, the debug registers, do
 * not stop a program, so DE never uses them; INT 3 and the trap flag
 * do.) */
#include <dpmi.h>
#include <setjmp.h>
#include <string.h>
#include <debug/dbgcom.h>
#include <debug/tss.h>
#include <debug/v2load.h>
#include "DE.H"

static jmp_buf start;
static int loaded;

/* Ctrl+Break while the program runs.
 *
 * A program stuck in a loop never comes back by itself, and nothing in
 * it is waiting for a key. The keyboard still works: the BIOS answers
 * every key, and on Ctrl+Break it calls interrupt 1Bh. DE puts a
 * function of its own there for the session. The BIOS runs in real
 * mode and DE in protected mode, so what goes in the interrupt table is
 * a "real mode callback": a small real mode address DPMI makes, which
 * switches the processor over and calls the function.
 *
 * The function can't stop the program then and there. It calls back
 * into DEBUG.C, which puts a stop on every line: the program meets one
 * within the line it is running. */
static void (*on_break)(void);
static volatile int child_runs;
static int hooked;
static _go32_dpmi_seginfo brk_old, brk_new;
static _go32_dpmi_registers brk_regs;

static void brk_handler(_go32_dpmi_registers *r)
{
    (void)r;
    if (child_runs && on_break) on_break();
}

static void brk_hook(void)
{
    if (hooked || !on_break) return;
    if (_go32_dpmi_get_real_mode_interrupt_vector(0x1B, &brk_old)) return;
    brk_new.pm_offset = (unsigned long)brk_handler;
    if (_go32_dpmi_allocate_real_mode_callback_iret(&brk_new, &brk_regs)) return;
    if (_go32_dpmi_set_real_mode_interrupt_vector(0x1B, &brk_new)) {
        _go32_dpmi_free_real_mode_callback(&brk_new);
        return;
    }
    hooked = 1;
}

static void brk_unhook(void)
{
    if (!hooked) return;
    _go32_dpmi_set_real_mode_interrupt_vector(0x1B, &brk_old);
    _go32_dpmi_free_real_mode_callback(&brk_new);
    hooked = 0;
}

void plat_dbg_on_break(void (*fn)(void)) { on_break = fn; }

int plat_dbg_start(const char *exe)
{
    char tail[4] = { 0, '\r', 0, 0 };              /* its command line: empty */
    if (loaded) return -1;
    if (v2loadimage(exe, tail, start)) return -1;
    edi_init(start);
    memset(edi.dr, 0, sizeof edi.dr);
    loaded = 1;
    brk_hook();
    return 0;
}

int plat_dbg_run(int one, int *code)
{
    int n;
    if (!loaded) return DBG_EXIT;
    if (one) a_tss.tss_eflags |= 0x100;            /* the trap flag: stop after one instruction */
    /* Interrupts on. A program stopped by a breakpoint comes back with
     * the interrupt flag shown as off (the stop itself is an interrupt);
     * run on like that, its clock would stand still and no key, not
     * even Ctrl+Break, would reach it. A program that had switched them
     * off itself (rare: disable()) gets them back at a stop. */
    a_tss.tss_eflags |= 0x200;
    child_runs = 1;
    run_child();
    child_runs = 0;
    a_tss.tss_eflags &= ~0x100;
    n = a_tss.tss_irqn;
    if (n == 0x21) {                               /* DOS's "end the program": its exit code is in AL */
        *code = (int)(a_tss.tss_eax & 0xFF);
        loaded = 0;
        brk_unhook();
        return DBG_EXIT;
    }
    if (n == 1) return DBG_STEP;
    if (n == 3) return DBG_BREAK;
    *code = n;
    return DBG_FAULT;
}

void plat_dbg_regs(unsigned long reg[8], unsigned long *pc)
{
    reg[0] = a_tss.tss_eax; reg[1] = a_tss.tss_ecx; reg[2] = a_tss.tss_edx; reg[3] = a_tss.tss_ebx;
    reg[4] = a_tss.tss_esp; reg[5] = a_tss.tss_ebp; reg[6] = a_tss.tss_esi; reg[7] = a_tss.tss_edi;
    *pc = a_tss.tss_eip;
}

void plat_dbg_set_pc(unsigned long pc) { a_tss.tss_eip = pc; }

int plat_dbg_read(unsigned long addr, void *buf, int n)
{
    return loaded && read_child(addr, buf, (unsigned)n) == 0;
}

int plat_dbg_write(unsigned long addr, const void *buf, int n)
{
    return loaded && write_child(addr, (void *)buf, (unsigned)n) == 0;
}

void plat_dbg_end(void)
{
    brk_unhook();
    if (loaded) cleanup_client();
    loaded = 0;
}
