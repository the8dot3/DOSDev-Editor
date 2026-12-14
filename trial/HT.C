/* host test of DWARF.C: T0.EXE (no optimisation) and T.EXE (-O1) */
#include <stdio.h>
#include <string.h>
#include "DWARF.H"
static unsigned char mem[64];
static unsigned long mem_at;
static int rd(unsigned long a, void *b, int n)
{
    if (a < mem_at || a + (unsigned long)n > mem_at + sizeof mem) { memset(b, 0, (size_t)n); return a >= 0x10000 && a < 0x20000; }
    memcpy(b, mem + (a - mem_at), (size_t)n);
    return 1;
}
int main(int argc, char **argv)
{
    const char *f; int line, i, n, real; DwFunc fn; DwVar v[16]; DwMachine m; char s[128], t[64]; unsigned long a;
    if (dw_open(argc > 1 ? argv[1] : "T0.EXE")) { puts("dw_open failed"); return 1; }
    for (i = 0; dw_files(i, &f); i++) printf("file %s\n", f);
    for (line = 7; line <= 22; line++) { a = dw_addr("t.c", line, &real); printf("line %d -> %lx (line %d)%s", line, a, real, line % 4 == 2 ? "\n" : "; "); }
    printf("\n");
    a = dw_addr("T.C", 17, &real);
    printf("pc %lx is %s:%d\n", a, dw_line(a, &f, &line) ? f : "?", line);
    memset(&m, 0, sizeof m); m.read = rd; m.pc = a; m.reg[5] = 0x9000; m.reg[4] = 0x8FD0;
    mem_at = 0x9000 - 32;
    { int iv = 2, tot = 6; memcpy(mem + 32 - 12, &iv, 4); memcpy(mem + 32 - 16, &tot, 4); memcpy(mem + 32 - 24, "abc", 4); }
    if (dw_func(a, &fn)) {
        printf("in %s (%lx..%lx)\n", fn.name, fn.low, fn.high);
        n = dw_locals(&fn, a, v, 16);
        for (i = 0; i < n; i++) { dw_type_name(v[i].type, t, sizeof t); dw_value(&v[i], &fn, &m, s, sizeof s); printf("  %s %s = %s\n", t, v[i].name, s); }
    }
    if (dw_func_named("twice", &fn)) {
        m.pc = dw_addr("T.C", 9, &real);
        printf("twice at line %d, pc %lx:\n", real, m.pc);
        n = dw_locals(&fn, m.pc, v, 16);
        for (i = 0; i < n; i++) { unsigned long w; int k = dw_where(&v[i], &fn, &m, &w); dw_type_name(v[i].type, t, sizeof t); printf("  %s %s%s: kind %d at %lx\n", t, v[i].name, v[i].is_param ? " (parameter)" : "", k, w); }
    }
    for (i = 0; dw_globals(i, &v[0]) && i < 5; i++) { unsigned long w; dw_where(&v[0], NULL, &m, &w); dw_type_name(v[0].type, t, sizeof t); printf("global %s %s at %lx\n", t, v[0].name, w); }
    dw_close();
    return 0;
}
