/* DBG3: the whole trial. DJGPP's libdbg runs the program; DWARF.C says
 * where lines and variables are. Usage: DBG3 PROGRAM FILE LINE */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <debug/dbgcom.h>
#include <debug/v2load.h>
#include <debug/tss.h>
#include "DWARF.H"

static jmp_buf start;
static unsigned long bp_at;
static unsigned char bp_old;
static const unsigned char INT3 = 0xCC;

static int rd(unsigned long a, void *b, int n) { return read_child(a, b, n) == 0; }
static void machine(DwMachine *m)
{
    m->reg[0] = a_tss.tss_eax; m->reg[1] = a_tss.tss_ecx; m->reg[2] = a_tss.tss_edx; m->reg[3] = a_tss.tss_ebx;
    m->reg[4] = a_tss.tss_esp; m->reg[5] = a_tss.tss_ebp; m->reg[6] = a_tss.tss_esi; m->reg[7] = a_tss.tss_edi;
    m->pc = a_tss.tss_eip;
    m->read = rd;
}
static int line_now(void) { const char *f; int l = 0; return dw_line(a_tss.tss_eip, &f, &l) ? l : 0; }
static void step_one(void) { a_tss.tss_eflags |= 0x100; run_child(); a_tss.tss_eflags &= ~0x100; }
static void go(void)
{
    if (bp_at && a_tss.tss_eip == bp_at) {
        write_child(bp_at, &bp_old, 1);
        step_one();
        write_child(bp_at, (void *)&INT3, 1);
        if (a_tss.tss_irqn != 1) return;
    }
    run_child();
    if (a_tss.tss_irqn == 3 && a_tss.tss_eip == bp_at + 1) a_tss.tss_eip = bp_at;
}
static void next_line(void)
{
    int l0 = line_now(), n = 0;
    DwFunc f0, f;
    unsigned char op = 0, keep;
    int in0 = dw_func(a_tss.tss_eip, &f0);
    if (bp_at && a_tss.tss_eip == bp_at) write_child(bp_at, &bp_old, 1);
    for (;;) {
        read_child(a_tss.tss_eip, &op, 1);
        if (op == 0xE8) {
            unsigned long after = a_tss.tss_eip + 5;
            read_child(after, &keep, 1);
            write_child(after, (void *)&INT3, 1);
            run_child();
            write_child(after, &keep, 1);
            if (a_tss.tss_irqn != 3) break;
            a_tss.tss_eip = after;
        } else {
            step_one();
            if (a_tss.tss_irqn != 1) break;
        }
        if (++n > 200000) break;
        if (line_now() && line_now() != l0 && (!in0 || (dw_func(a_tss.tss_eip, &f) && f.low == f0.low))) break;
        if (in0 && !dw_func(a_tss.tss_eip, &f) ) continue;   /* in code with no notes (the C library): keep going */
    }
    if (bp_at) write_child(bp_at, (void *)&INT3, 1);
}
static void show(const char *what)
{
    DwMachine m; DwFunc f; DwVar v[24]; char s[160], t[64]; const char *file = "?"; int line = 0, i, n;
    machine(&m);
    dw_line(m.pc, &file, &line);
    printf("%-9s irq %2x  %s:%d", what, (int)a_tss.tss_irqn, file, line);
    if (dw_func(m.pc, &f)) {
        printf("  in %s()\n", f.name);
        n = dw_locals(&f, m.pc, v, 24);
        for (i = 0; i < n; i++) { dw_type_name(v[i].type, t, sizeof t); dw_value(&v[i], &f, &m, s, sizeof s); printf("            %s %s = %s\n", t, v[i].name, s); }
    } else printf("\n");
    if (dw_global("counter", &v[0])) { dw_value(&v[0], NULL, &m, s, sizeof s); printf("            (global) counter = %s\n", s); }
}
int main(int argc, char **argv)
{
    char tail[4] = { 0, '\r', 0, 0 };
    int real = 0, k;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 4) { puts("DBG3 PROGRAM FILE LINE"); return 1; }
    if (dw_open(argv[1])) { printf("%s has no debugging notes\n", argv[1]); return 1; }
    if (v2loadimage(argv[1], tail, start)) { printf("can't load %s\n", argv[1]); return 1; }
    edi_init(start);
    bp_at = dw_addr(argv[2], atoi(argv[3]), &real);
    printf("breakpoint at %s:%d is address %lx (line %d)\n", argv[2], atoi(argv[3]), bp_at, real);
    read_child(bp_at, &bp_old, 1);
    write_child(bp_at, (void *)&INT3, 1);
    go();        show("stopped");
    next_line(); show("next");
    next_line(); show("next");
    go();        show("continue");
    write_child(bp_at, &bp_old, 1); bp_at = 0;
    for (k = 0; k < 4 && a_tss.tss_irqn != 0x21; k++) { next_line(); show("next"); }
    if (a_tss.tss_irqn != 0x21) run_child();
    printf("ended: irq %x, exit code %d\n", (int)a_tss.tss_irqn, (int)(a_tss.tss_eax & 0xff));
    cleanup_client();
    return 0;
}
