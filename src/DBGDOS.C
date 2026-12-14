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
#include <setjmp.h>
#include <string.h>
#include <debug/dbgcom.h>
#include <debug/tss.h>
#include <debug/v2load.h>
#include "DE.H"

static jmp_buf start;
static int loaded;

int plat_dbg_start(const char *exe)
{
    char tail[4] = { 0, '\r', 0, 0 };              /* its command line: empty */
    if (loaded) return -1;
    if (v2loadimage(exe, tail, start)) return -1;
    edi_init(start);
    memset(edi.dr, 0, sizeof edi.dr);
    loaded = 1;
    return 0;
}

int plat_dbg_run(int one, int *code)
{
    int n;
    if (!loaded) return DBG_EXIT;
    if (one) a_tss.tss_eflags |= 0x100;            /* the trap flag: stop after one instruction */
    run_child();
    a_tss.tss_eflags &= ~0x100;
    n = a_tss.tss_irqn;
    if (n == 0x21) {                               /* DOS's "end the program": its exit code is in AL */
        *code = (int)(a_tss.tss_eax & 0xFF);
        loaded = 0;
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
    if (loaded) cleanup_client();
    loaded = 0;
}
