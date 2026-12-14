/* DWARF.H - reading a program's debugging information.
 *
 * GCC, asked with -g, writes notes into the program it makes: which
 * machine address each source line became, where each function starts
 * and ends, and for every variable its name, its type and where it lives
 * while the program runs. The notes are in a format called DWARF. A
 * debugger is, for the most part, a reader of these notes.
 *
 * This reader knows DWARF version 2, which DJGPP's GCC writes, and only
 * what a C program needs. It never runs the program: it answers
 * questions about addresses, and the caller supplies the memory and the
 * registers (see DwMachine). That keeps it plain C, tested on any
 * computer. */
#ifndef DWARF_H
#define DWARF_H

#define DW_NAME 48

/* A variable, as the notes describe it. */
typedef struct {
    char name[DW_NAME];
    unsigned long type;            /* where its type is described (0: not said) */
    const unsigned char *loc;      /* its location: a small program in DWARF's own code... */
    int loc_len;
    long loc_list;                 /* ...or, -1 if not, a list of them by address (optimised code) */
    unsigned long cu_base;         /* what such a list's addresses count from */
    int is_param;                  /* a function's parameter */
} DwVar;

/* A function. */
typedef struct {
    char name[DW_NAME];
    unsigned long low, high;       /* its first address, and the one after its last */
    unsigned long entry;           /* where to stop on entering it: past its opening, when its frame is set up */
    unsigned long die;             /* where it is described (for dw_locals) */
    DwVar frame;                   /* how to find its frame: what its locals are measured from */
} DwFunc;

/* The running program, as the caller sees it: the eight registers in
 * DWARF's order (EAX ECX EDX EBX ESP EBP ESI EDI), and a way to read its
 * memory (1 if n bytes at addr were read into buf). */
typedef struct {
    unsigned long reg[8];
    unsigned long pc;
    int (*read)(unsigned long addr, void *buf, int n);
} DwMachine;

int  dw_open(const char *exe);     /* 0: read; -1: no file, not a DJGPP program, or no -g notes */
void dw_close(void);
int  dw_optimised(void);           /* 1: built with -O1 or more: variables and lines will be missing */

/* Lines. dw_line: the file and line that address belongs to (0 if none).
 * dw_addr: the address to stop at for that line, 0 if the line made no
 * code; *real is the line the address is on (the next that did, if any). */
int  dw_line(unsigned long pc, const char **file, int *line);
unsigned long dw_addr(const char *file, int line, int *real);
int  dw_files(int i, const char **name);   /* the i-th source file with lines; 0 past the last */
/* The next address after `after`, and below `end`, where a line starts; 0 when there is none. */
unsigned long dw_next(unsigned long after, unsigned long end);

/* Functions and variables. */
int  dw_func(unsigned long pc, DwFunc *f);                        /* the function holding pc */
int  dw_func_named(const char *name, DwFunc *f);
int  dw_funcs(int i, DwFunc *f);                                  /* the i-th function; 0 past the last */
int  dw_locals(const DwFunc *f, unsigned long pc, DwVar *out, int max);   /* its parameters, then the locals in scope at pc */
int  dw_global(const char *name, DwVar *out);
int  dw_globals(int i, DwVar *out);                               /* the i-th global or static; 0 past the last */

/* Where a variable is now: 1 and *addr for memory; 2 and *addr holding a
 * register's number; 0 when the notes don't say for this address (the
 * compiler optimised it away here). */
int  dw_where(const DwVar *v, const DwFunc *f, const DwMachine *m, unsigned long *addr);

/* A variable's value as C would write it: 42, 'a', "text", 0x1F30,
 * {1, 2, 3}, {x = 1, y = 2}. And its type's name: int, char [8], struct point *. */
void dw_value(const DwVar *v, const DwFunc *f, const DwMachine *m, char *out, int n);
void dw_type_name(unsigned long type, char *out, int n);

/* Inside a value, for p.x, a[3] and q->next: the caller walks the
 * expression and asks one step at a time.
 * dw_member: the field of that name in a struct or union: its type and
 * how many bytes into the struct it starts.
 * dw_element: what an array holds or a pointer points to: its type and
 * size in bytes; *is_pointer says which of the two it was.
 * dw_scalar: 0 if the type is not one plain value; else its *size and
 * what it is: DW_INT, DW_UINT, DW_FLOAT or DW_POINTER.
 * dw_value_at: as dw_value, for a type at an address in memory. */
enum { DW_INT = 1, DW_UINT, DW_FLOAT, DW_POINTER };
int  dw_member(unsigned long type, const char *name, unsigned long *mtype, unsigned long *offset);
int  dw_element(unsigned long type, unsigned long *etype, unsigned long *esize, int *is_pointer);
int  dw_scalar(unsigned long type, int *size);
void dw_value_at(unsigned long type, const DwMachine *m, unsigned long addr, int in_reg, char *out, int n);

#endif
