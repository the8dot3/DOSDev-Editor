/* DWARF.C - reading a program's debugging information (see DWARF.H).
 *
 * A DJGPP program is a small DOS loader (the "stub") followed by a COFF
 * file: a header, a table of named sections, and the sections. GCC's
 * notes are five of those sections:
 *
 *   .debug_line    for every source line, the address its code starts at
 *   .debug_info    a tree of entries: units (one per .C file), functions,
 *                  variables, types. Each entry is a number, then values
 *   .debug_abbrev  what each such number means: the kind of entry, and
 *                  which values follow it, in what form
 *   .debug_str     names that several entries share
 *   .debug_loc     where a variable is, for code the compiler optimised:
 *                  a list of places, each good for a range of addresses
 *
 * Everything is read through a Cur, a place in memory with an end: a
 * read past the end gives 0 and stops there, so a damaged file can make
 * wrong answers but never a wild read. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DWARF.H"

typedef struct { const unsigned char *p, *end; } Cur;

static unsigned char *img;             /* the whole program file */
static long img_len;
static Cur s_info, s_abbrev, s_line, s_str, s_loc;

/* ---- small readers ---------------------------------------------------------- */

static unsigned long u8(Cur *c) { return c->p < c->end ? *c->p++ : 0; }
static unsigned long u16(Cur *c) { unsigned long a = u8(c); return a | u8(c) << 8; }
static unsigned long u32(Cur *c) { unsigned long a = u16(c); return a | u16(c) << 16; }

/* LEB128: a number in 7-bit pieces, low piece first; a piece's top bit
 * says another follows. Small numbers, which are most, take one byte. */
static unsigned long uleb(Cur *c)
{
    unsigned long v = 0, b;
    int shift = 0;
    do {
        b = u8(c);
        if (shift < 32) v |= (b & 0x7F) << shift;
        shift += 7;
    } while ((b & 0x80) && c->p < c->end);
    return v;
}

static long sleb(Cur *c)
{
    unsigned long v = 0, b;
    int shift = 0;
    do {
        b = u8(c);
        if (shift < 32) v |= (b & 0x7F) << shift;
        shift += 7;
    } while ((b & 0x80) && c->p < c->end);
    if (shift < 32 && (b & 0x40))
        v |= ~0UL << shift;            /* the sign, carried up */
    return (long)v;
}

static const char *cstr(Cur *c)
{
    const char *s = (const char *)c->p;
    while (c->p < c->end && *c->p) c->p++;
    if (c->p >= c->end) return "";
    c->p++;
    return s;
}

static Cur at(Cur s, unsigned long off)
{
    Cur c;
    c.end = s.end;
    c.p = off <= (unsigned long)(s.end - s.p) ? s.p + off : s.end;
    return c;
}

static void copy_name(char *out, const char *s)
{
    snprintf(out, DW_NAME, "%s", s ? s : "");
}

/* ---- the file and its sections ---------------------------------------------- */

static Cur section(long coff, const char *want)
{
    Cur none = { NULL, NULL }, h, c;
    long nscn, symptr, nsyms, opthdr, i;
    h.p = img + coff;
    h.end = img + img_len;
    if (u16(&h) != 0x14C) return none;     /* a COFF file for the 386 */
    nscn = (long)u16(&h);
    u32(&h);
    symptr = (long)u32(&h);
    nsyms = (long)u32(&h);
    opthdr = (long)u16(&h);
    u16(&h);
    h.p += opthdr;
    for (i = 0; i < nscn; i++) {
        char name[64];
        unsigned long size, ptr;
        c = h;
        memcpy(name, c.p + 40 <= c.end ? c.p : (const unsigned char *)"\0\0\0\0\0\0\0\0", 8);
        name[8] = 0;
        if (name[0] == '/') {              /* a name too long for 8 letters: "/123" is its place in the string table */
            long strtab = coff + symptr + nsyms * 18, so = atol(name + 1);
            if (strtab + so > 0 && strtab + so < img_len)
                snprintf(name, sizeof name, "%.60s", (const char *)img + strtab + so);
        }
        c.p += 16;
        size = u32(&c);
        ptr = u32(&c);
        if (!strcmp(name, want) && coff + (long)ptr + (long)size <= img_len && size) {
            Cur r;
            r.p = img + coff + ptr;
            r.end = r.p + size;
            return r;
        }
        h.p += 40;
        if (h.p > h.end) break;
    }
    return none;
}

/* ---- abbreviations and entries ------------------------------------------------ */

typedef struct { unsigned long off, end, abbrev, base; const char *producer; } Unit;
static Unit *units;
static int nunits, units_room;

static const unsigned char **ab;       /* this unit's abbreviations, by number */
static int nab, ab_room;
static unsigned long ab_for = ~0UL;

static void abbrevs(unsigned long off)
{
    Cur c = at(s_abbrev, off);
    if (ab_for == off) return;
    ab_for = off;
    nab = 0;
    for (;;) {
        unsigned long code = uleb(&c);
        if (!code || c.p >= c.end) break;
        if ((int)code >= ab_room) {
            int room = (int)code + 64;
            const unsigned char **more = realloc(ab, (size_t)room * sizeof *ab);
            if (!more) break;
            memset(more + ab_room, 0, (size_t)(room - ab_room) * sizeof *ab);
            ab = more;
            ab_room = room;
        }
        ab[code] = c.p;
        if ((int)code >= nab) nab = (int)code + 1;
        uleb(&c);
        u8(&c);
        while (c.p < c.end) {
            unsigned long a = uleb(&c), f = uleb(&c);
            if (!a && !f) break;
        }
    }
}

static const Unit *unit_of(unsigned long off)
{
    int i;
    for (i = 0; i < nunits; i++)
        if (off >= units[i].off && off < units[i].end)
            return &units[i];
    return NULL;
}

/* One entry of the tree, with the values this reader uses. */
typedef struct {
    unsigned long tag;
    int kids;
    const char *name, *producer;
    unsigned long low, high, type, size, enc, sibling;
    long upper, value, member;
    int has_low, has_high, has_upper, has_value, has_member;
    const unsigned char *loc, *frame;
    int loc_len, frame_len;
    long loc_list, frame_list;
} Die;

enum { T_ARRAY = 0x01, T_ENUM = 0x04, T_PARAM = 0x05, T_BLOCK = 0x0B, T_MEMBER = 0x0D, T_POINTER = 0x0F, T_UNIT = 0x11,
       T_STRUCT = 0x13, T_TYPEDEF = 0x16, T_UNION = 0x17, T_INLINED = 0x1D, T_SUBRANGE = 0x21, T_BASE = 0x24,
       T_CONST = 0x26, T_ENUMERATOR = 0x28, T_FUNC = 0x2E, T_VAR = 0x34, T_VOLATILE = 0x35 };
enum { A_SIBLING = 0x01, A_LOCATION = 0x02, A_NAME = 0x03, A_BYTE_SIZE = 0x0B, A_LOW = 0x11, A_HIGH = 0x12,
       A_CONST = 0x1C, A_PRODUCER = 0x25, A_UPPER = 0x2F, A_MEMBER = 0x38, A_ENCODING = 0x3E, A_FRAME = 0x40, A_TYPE = 0x49 };

/* Reads the entry at c (which moves past it). 0 at the mark that ends a
 * list of children. Every value is read, or stepped over, by its form. */
static int die_read(Cur *c, const Unit *u, Die *d)
{
    unsigned long code = uleb(c);
    Cur a;
    memset(d, 0, sizeof *d);
    d->loc_list = d->frame_list = -1;
    if (!code || (int)code >= nab || !ab[code])
        return 0;
    a.p = ab[code];
    a.end = s_abbrev.end;
    d->tag = uleb(&a);
    if (d->tag == 0x02) d->tag = T_STRUCT;          /* a C++ class is a struct to look at */
    if (d->tag == 0x10 || d->tag == 0x42) d->tag = T_POINTER;   /* a C++ reference: shown as where it points */
    d->kids = (int)u8(&a);
    for (;;) {
        unsigned long attr = uleb(&a), form = uleb(&a), v = 0;
        const unsigned char *blk = NULL;
        long blen = -1, sv = 0;
        const char *str = NULL;
        int is_addr = 0, is_ref = 0, is_sec = 0;
        if (!attr && !form) break;
        if (form == 0x16) form = uleb(c);          /* indirect: the form is said here */
        switch (form) {
        case 0x01: v = u32(c); is_addr = 1; break;                 /* an address */
        case 0x0B: v = u8(c); sv = (long)v; break;                 /* numbers of 1, 2, 4, 8 bytes */
        case 0x05: v = u16(c); sv = (long)v; break;
        case 0x06: v = u32(c); sv = (long)v; is_sec = 1; break;    /* (DWARF 2: also a place in .debug_loc) */
        case 0x07: v = u32(c); u32(c); sv = (long)v; break;
        case 0x0D: sv = sleb(c); v = (unsigned long)sv; break;
        case 0x0F: v = uleb(c); sv = (long)v; break;
        case 0x17: v = u32(c); is_sec = 1; break;
        case 0x0C: v = u8(c); break;                               /* yes or no */
        case 0x19: v = 1; break;
        case 0x08: str = cstr(c); break;                           /* a name, here... */
        case 0x0E: { Cur s = at(s_str, u32(c)); str = cstr(&s); break; }   /* ...or in .debug_str */
        case 0x0A: blen = (long)u8(c); break;                      /* a block of bytes, its length first */
        case 0x03: blen = (long)u16(c); break;
        case 0x04: blen = (long)u32(c); break;
        case 0x09: case 0x18: blen = (long)uleb(c); break;
        case 0x11: v = u->off + u8(c); is_ref = 1; break;          /* another entry, counted from this unit... */
        case 0x12: v = u->off + u16(c); is_ref = 1; break;
        case 0x13: v = u->off + u32(c); is_ref = 1; break;
        case 0x15: v = u->off + uleb(c); is_ref = 1; break;
        case 0x14: v = u->off + u32(c); u32(c); is_ref = 1; break;
        case 0x10: v = u32(c); is_ref = 1; break;                  /* ...or from the section's start */
        default: c->p = c->end; return 0;                          /* a form this reader doesn't know: stop here */
        }
        if (blen >= 0) {
            if (blen > c->end - c->p) blen = (long)(c->end - c->p);
            blk = c->p;
            c->p += blen;
        }
        switch (attr) {
        case A_NAME: d->name = str; break;
        case A_PRODUCER: d->producer = str; break;
        case A_LOW: d->low = v; d->has_low = 1; break;
        case A_HIGH: d->high = v; d->has_high = is_addr ? 1 : 2; break;   /* 2: counted from low */
        case A_TYPE: if (is_ref) d->type = v; break;
        case A_BYTE_SIZE: d->size = v; break;
        case A_ENCODING: d->enc = v; break;
        case A_SIBLING: if (is_ref) d->sibling = v; break;
        case A_UPPER: if (!blk) { d->upper = sv; d->has_upper = 1; } break;
        case A_CONST: if (!blk && !str) { d->value = sv; d->has_value = 1; } break;
        case A_LOCATION:
            if (blk) { d->loc = blk; d->loc_len = (int)blen; }
            else if (is_sec) d->loc_list = (long)v;
            break;
        case A_FRAME:
            if (blk) { d->frame = blk; d->frame_len = (int)blen; }
            else if (is_sec) d->frame_list = (long)v;
            break;
        case A_MEMBER:
            if (blk && blen > 0 && blk[0] == 0x23) {               /* "add this many": a field's offset */
                Cur m;
                m.p = blk + 1;
                m.end = blk + blen;
                d->member = (long)uleb(&m);
                d->has_member = 1;
            } else if (!blk) { d->member = sv; d->has_member = 1; }
            break;
        }
    }
    if (d->has_high == 2) d->high += d->low;
    return 1;
}

/* Past an entry's children: by its note of where the next one is, or
 * one by one, counting how deep we are. */
static void skip_kids(Cur *c, const Unit *u, const Die *d)
{
    int depth = 1;
    if (!d->kids) return;
    if (d->sibling) { *c = at(s_info, d->sibling); return; }
    while (depth > 0 && c->p < c->end) {
        Die k;
        if (!die_read(c, u, &k)) depth--;
        else if (k.kids) {
            if (k.sibling) *c = at(s_info, k.sibling);
            else depth++;
        }
    }
}

static void var_from(DwVar *v, const Die *d, const Unit *u, int is_param)
{
    memset(v, 0, sizeof *v);
    copy_name(v->name, d->name);
    v->type = d->type;
    v->loc = d->loc;
    v->loc_len = d->loc_len;
    v->loc_list = d->loc_list;
    v->cu_base = u->base;
    v->is_param = is_param;
}

/* ---- what is read once, at the start ------------------------------------------ */

typedef struct { unsigned long addr; const char *file; int line; unsigned char stmt, end; } Row;
static Row *rows;
static int nrows, rows_room;
static DwFunc *funcs;
static int nfuncs, funcs_room;
static DwVar *globals;
static int nglobals, globals_room;
static const char **files;
static int nfiles, files_room;

static void *grow(void *p, int *room, int n, size_t size)
{
    void *more;
    if (n < *room) return p;
    more = realloc(p, (size_t)(*room + 256) * size);
    if (more) *room += 256;
    return more ? more : p;
}

static int same_file(const char *a, const char *b)
{
    const char *s;
    for (s = a; *s; s++) if (*s == '/' || *s == '\\') a = s + 1;     /* the name, without its folders */
    for (s = b; *s; s++) if (*s == '/' || *s == '\\') b = s + 1;
    while (*a && *b && toupper((unsigned char)*a) == toupper((unsigned char)*b)) a++, b++;
    return !*a && !*b;
}

static void row_add(unsigned long addr, const char *file, int line, int stmt, int end)
{
    int i;
    rows = grow(rows, &rows_room, nrows, sizeof *rows);
    if (nrows >= rows_room) return;
    rows[nrows].addr = addr;
    rows[nrows].file = file;
    rows[nrows].line = end ? 0 : line;
    rows[nrows].stmt = (unsigned char)stmt;
    rows[nrows].end = (unsigned char)end;
    nrows++;
    if (end || !file) return;
    for (i = 0; i < nfiles; i++)
        if (same_file(files[i], file)) return;
    files = grow(files, &files_room, nfiles, sizeof *files);
    if (nfiles < files_room) files[nfiles++] = file;
}

/* "folder/name", kept until dw_close. */
static char **joined;
static int njoined, joined_room;

static const char *join(const char *dir, const char *name)
{
    size_t n = strlen(dir) + strlen(name) + 2;
    char *s = malloc(n);
    if (!s) return name;
    snprintf(s, n, "%s/%s", dir, name);
    joined = grow(joined, &joined_room, njoined, sizeof *joined);
    if (njoined >= joined_room) { free(s); return name; }
    joined[njoined++] = s;
    return s;
}

/* .debug_line is itself a program, for a small machine that has an
 * address and a line number: most of its one-byte instructions say "add
 * this much to both, and note a row". Running it gives the table. */
static void read_lines(void)
{
    Cur c = s_line;
    while (c.p + 10 < c.end) {
        const char *names[256];
        int nnames = 1, i;
        unsigned long len = u32(&c), hlen, min_inst, def_stmt, range, base_op, lens[256];
        long line_base;
        Cur u, prog;
        u.p = c.p;
        u.end = len <= (unsigned long)(c.end - c.p) ? c.p + len : c.end;
        c.p = u.end;
        if (u16(&u) > 4) continue;                 /* a version this reader doesn't know */
        hlen = u32(&u);
        prog = u;
        prog.p = hlen <= (unsigned long)(u.end - u.p) ? u.p + hlen : u.end;
        min_inst = u8(&u);
        def_stmt = u8(&u);
        line_base = (signed char)u8(&u);
        range = u8(&u);
        base_op = u8(&u);
        if (!range) continue;
        for (i = 1; i < (int)base_op; i++) lens[i] = u8(&u);
        {
            /* The folders, then the files: a file in a folder (SRC/PART.C,
             * compiled from the project's folder) is named with it. */
            const char *dirs[64];
            int ndirs = 1;
            dirs[0] = "";
            while (u.p < prog.p && *u.p) {
                const char *d = cstr(&u);
                if (ndirs < 64) dirs[ndirs++] = d;
            }
            u8(&u);
            names[0] = "";
            while (u.p < prog.p && *u.p) {
                const char *n = cstr(&u);
                unsigned long dir = uleb(&u);
                uleb(&u); uleb(&u);
                if (dir && dir < (unsigned long)ndirs && n[0] != '/' && n[0] != '\\' && n[1] != ':')
                    n = join(dirs[dir], n);
                if (nnames < 256) names[nnames++] = n;
            }
        }
        {
            unsigned long addr = 0, file = 1;
            long line = 1;
            int stmt = (int)def_stmt;
            /* (Code the linker left out keeps its rows, at addresses from 0:
             * a program's own code starts above its first page, so rows
             * below that are passed over.) */
#define ROW(e) do { if (addr >= 0x1000) row_add(addr, file < (unsigned long)nnames ? names[file] : "", (int)line, stmt, e); } while (0)
            while (prog.p < prog.end) {
                unsigned long op = u8(&prog);
                if (op >= base_op) {
                    unsigned long adj = op - base_op;
                    addr += adj / range * min_inst;
                    line += line_base + (long)(adj % range);
                    ROW(0);
                } else if (op == 0) {
                    unsigned long n = uleb(&prog), sub;
                    const unsigned char *next = n <= (unsigned long)(prog.end - prog.p) ? prog.p + n : prog.end;
                    sub = u8(&prog);
                    if (sub == 1) { ROW(1); addr = 0; file = 1; line = 1; stmt = (int)def_stmt; }
                    else if (sub == 2) addr = u32(&prog);
                    else if (sub == 3 && nnames < 256) names[nnames++] = cstr(&prog);
                    prog.p = next;
                } else switch (op) {
                    case 1: ROW(0); break;
                    case 2: addr += uleb(&prog) * min_inst; break;
                    case 3: line += sleb(&prog); break;
                    case 4: file = uleb(&prog); break;
                    case 5: uleb(&prog); break;
                    case 6: stmt = !stmt; break;
                    case 7: break;
                    case 8: addr += (255 - base_op) / range * min_inst; break;
                    case 9: addr += u16(&prog); break;
                    default: for (i = 0; i < (int)lens[op]; i++) uleb(&prog); break;
                }
            }
#undef ROW
        }
    }
}

static int by_addr(const void *a, const void *b)
{
    const Row *x = a, *y = b;
    if (x->addr != y->addr) return x->addr < y->addr ? -1 : 1;
    return (int)y->end - (int)x->end;              /* one range's end before the next one's start */
}

static void read_info(void)
{
    Cur c = s_info;
    while (c.p + 11 < c.end) {
        Unit u;
        Cur d;
        Die e;
        int depth = 0;
        unsigned long len;
        u.off = (unsigned long)(c.p - s_info.p);
        len = u32(&c);
        d.p = c.p;
        d.end = len <= (unsigned long)(c.end - c.p) ? c.p + len : c.end;
        c.p = d.end;
        u.end = (unsigned long)(d.end - s_info.p);
        if (u16(&d) > 4) continue;
        u.abbrev = u32(&d);
        u8(&d);                                    /* the size of an address: 4 */
        u.base = 0;
        u.producer = NULL;
        units = grow(units, &units_room, nunits, sizeof *units);
        if (nunits >= units_room) return;
        abbrevs(u.abbrev);
        while (d.p < d.end) {
            unsigned long here = (unsigned long)(d.p - s_info.p);
            if (!die_read(&d, &u, &e)) {
                if (--depth <= 0) break;
                continue;
            }
            if (e.tag == T_UNIT) {
                u.base = e.low;
                u.producer = e.producer;
            } else if (e.tag == T_FUNC && e.has_low && e.has_high && e.name) {
                funcs = grow(funcs, &funcs_room, nfuncs, sizeof *funcs);
                if (nfuncs < funcs_room) {
                    DwFunc *f = &funcs[nfuncs++];
                    memset(f, 0, sizeof *f);
                    copy_name(f->name, e.name);
                    f->low = e.low;
                    f->high = e.high;
                    f->die = here;
                    f->frame.loc = e.frame;
                    f->frame.loc_len = e.frame_len;
                    f->frame.loc_list = e.frame_list;
                    f->frame.cu_base = u.base;
                }
            } else if (e.tag == T_VAR && depth == 1 && e.name && e.loc && e.loc_len == 5 && e.loc[0] == 0x03) {
                globals = grow(globals, &globals_room, nglobals, sizeof *globals);
                if (nglobals < globals_room)
                    var_from(&globals[nglobals++], &e, &u, 0);
            }
            if (e.kids) {
                if (e.tag == T_UNIT || e.tag == T_FUNC || e.tag == T_BLOCK) depth++;
                else skip_kids(&d, &u, &e);        /* a type's fields: read when its value is shown */
            }
        }
        units[nunits++] = u;
    }
}

void dw_close(void)
{
    while (njoined > 0) free(joined[--njoined]);
    free(joined);
    joined = NULL;
    joined_room = 0;
    free(img); free(rows); free(funcs); free(globals); free(files); free(units); free(ab);
    img = NULL; rows = NULL; funcs = NULL; globals = NULL; files = NULL; units = NULL; ab = NULL;
    img_len = 0;
    nrows = rows_room = nfuncs = funcs_room = nglobals = globals_room = nfiles = files_room = nunits = units_room = nab = ab_room = 0;
    ab_for = ~0UL;
    memset(&s_info, 0, sizeof s_info);
    s_abbrev = s_line = s_str = s_loc = s_info;
}

static void entries(void);

int dw_open(const char *exe)
{
    FILE *f = fopen(exe, "rb");
    long coff = 0;
    dw_close();
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    img_len = ftell(f);
    fseek(f, 0, SEEK_SET);
    img = img_len > 64 ? malloc((size_t)img_len) : NULL;
    if (!img || fread(img, 1, (size_t)img_len, f) != (size_t)img_len) {
        fclose(f);
        dw_close();
        return -1;
    }
    fclose(f);
    if (img[0] == 'M' && img[1] == 'Z') {          /* past the DOS stub: its size is in its header, in 512-byte pages */
        long last = img[2] | img[3] << 8, pages = img[4] | img[5] << 8;
        coff = pages * 512 - (last ? 512 - last : 0);
        if (coff + 20 > img_len) { dw_close(); return -1; }
    }
    s_info = section(coff, ".debug_info");
    s_abbrev = section(coff, ".debug_abbrev");
    s_line = section(coff, ".debug_line");
    s_str = section(coff, ".debug_str");
    s_loc = section(coff, ".debug_loc");
    if (!s_info.p || !s_abbrev.p || !s_line.p) { dw_close(); return -1; }
    read_lines();
    qsort(rows, (size_t)nrows, sizeof *rows, by_addr);
    read_info();
    entries();
    return nrows ? 0 : -1;
}

/* ---- lines -------------------------------------------------------------------------- */

int dw_line(unsigned long pc, const char **file, int *line)
{
    int lo = 0, hi = nrows - 1, at_row = -1;
    while (lo <= hi) {                             /* the last row at or before pc */
        int mid = (lo + hi) / 2;
        if (rows[mid].addr <= pc) { at_row = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    if (at_row < 0 || rows[at_row].end || !rows[at_row].line || !pc)
        return 0;
    if (file) *file = rows[at_row].file;
    if (line) *line = rows[at_row].line;
    return 1;
}

unsigned long dw_addr(const char *file, int line, int *real)
{
    int i, best = -1, j;
    for (i = 0; i < nrows; i++) {
        const Row *r = &rows[i];
        if (r->end || !r->stmt || !r->addr || r->line < line || !same_file(r->file, file)) continue;
        if (best < 0 || r->line < rows[best].line) best = i;      /* the line, or the next that made code; its lowest address */
    }
    if (best < 0) return 0;
    if (real) *real = rows[best].line;
    for (j = 0; j < nfuncs; j++)
        if (funcs[j].low == rows[best].addr)
            return funcs[j].entry;
    return rows[best].addr;
}

unsigned long dw_next(unsigned long after, unsigned long end)
{
    int lo = 0, hi = nrows - 1, first = nrows;
    while (lo <= hi) {                             /* the first row past `after` */
        int mid = (lo + hi) / 2;
        if (rows[mid].addr > after) { first = mid; hi = mid - 1; }
        else lo = mid + 1;
    }
    for (; first < nrows && rows[first].addr < end; first++)
        if (rows[first].stmt && !rows[first].end && rows[first].line)
            return rows[first].addr;
    return 0;
}

/* A function's first line is its opening, before its frame is set up:
 * its variables can't be read there yet. The place to stop is its next
 * line row. */
static void entries(void)
{
    int j;
    for (j = 0; j < nfuncs; j++) {
        unsigned long a = dw_next(funcs[j].low, funcs[j].high);
        funcs[j].entry = a ? a : funcs[j].low;
    }
}

int dw_files(int i, const char **name)
{
    if (i < 0 || i >= nfiles) return 0;
    *name = files[i];
    return 1;
}

/* ---- functions and variables ---------------------------------------------------------- */

int dw_func(unsigned long pc, DwFunc *f)
{
    int i;
    for (i = 0; i < nfuncs; i++)
        if (pc >= funcs[i].low && pc < funcs[i].high) { *f = funcs[i]; return 1; }
    return 0;
}

int dw_funcs(int i, DwFunc *f)
{
    if (i < 0 || i >= nfuncs) return 0;
    *f = funcs[i];
    return 1;
}

int dw_func_named(const char *name, DwFunc *f)
{
    int i;
    for (i = 0; i < nfuncs; i++)
        if (!strcmp(funcs[i].name, name)) { *f = funcs[i]; return 1; }
    return 0;
}

int dw_global(const char *name, DwVar *out)
{
    int i;
    for (i = 0; i < nglobals; i++)
        if (!strcmp(globals[i].name, name)) { *out = globals[i]; return 1; }
    return 0;
}

int dw_globals(int i, DwVar *out)
{
    if (i < 0 || i >= nglobals) return 0;
    *out = globals[i];
    return 1;
}

int dw_locals(const DwFunc *f, unsigned long pc, DwVar *out, int max)
{
    const Unit *u = unit_of(f->die);
    Cur c = at(s_info, f->die);
    Die d;
    int n = 0, depth = 1;
    if (!u) return 0;
    abbrevs(u->abbrev);
    if (!die_read(&c, u, &d) || !d.kids) return 0;
    while (depth > 0 && c.p < c.end) {
        if (!die_read(&c, u, &d)) { depth--; continue; }
        if ((d.tag == T_PARAM || d.tag == T_VAR) && d.name && (d.loc || d.loc_list >= 0) && n < max)
            var_from(&out[n++], &d, u, d.tag == T_PARAM);
        if (!d.kids) continue;
        /* An inner { } block: its variables count only while pc is in it. */
        if (d.tag == T_BLOCK && (!d.has_low || (pc >= d.low && pc < d.high))) depth++;
        else skip_kids(&c, u, &d);
    }
    return n;
}

/* ---- where a variable is ---------------------------------------------------------------- */

/* The entry of a location list that covers pc. */
static int from_list(long off, unsigned long base, unsigned long pc, const unsigned char **loc, int *len)
{
    Cur c = at(s_loc, (unsigned long)off);
    if (!s_loc.p || off < 0) return 0;
    while (c.p + 8 <= c.end) {
        unsigned long lo = u32(&c), hi = u32(&c), n;
        if (!lo && !hi) break;
        if (lo == 0xFFFFFFFFUL) { base = hi; continue; }
        n = u16(&c);
        if (n > (unsigned long)(c.end - c.p)) break;
        if (pc >= base + lo && pc < base + hi) { *loc = c.p; *len = (int)n; return 1; }
        c.p += n;
    }
    return 0;
}

/* Works out a location: DWARF writes it as a few steps for a small
 * stack machine. Nearly always one step says it all (EBP - 12; the
 * address 0x4F20; "in ESI"). The steps after it that GCC uses are read
 * too: main's frame, whose stack GCC lines up on 16 bytes, is "the word
 * at EBP - 4", which is one step more (deref). */
static int eval(const DwVar *v, const DwFunc *f, const DwMachine *m, unsigned long *addr, int depth)
{
    const unsigned char *loc = v->loc;
    int len = v->loc_len, kind;
    unsigned long op;
    Cur c;
    if (!loc && !from_list(v->loc_list, v->cu_base, m->pc, &loc, &len))
        return 0;
    if (len < 1) return 0;
    c.p = loc;
    c.end = loc + len;
    op = u8(&c);
    if (op == 0x03) { *addr = u32(&c); kind = 1; }                 /* a fixed address: a global or a static */
    else if (op >= 0x70 && op <= 0x77) {                           /* a register's value, plus so much: on the stack */
        *addr = m->reg[op - 0x70] + (unsigned long)sleb(&c);
        kind = 1;
    }
    else if (op >= 0x50 && op <= 0x57) { *addr = op - 0x50; kind = 2; }   /* in a register itself */
    else if (op == 0x9C) { *addr = m->reg[5] + 8; kind = 1; }      /* the frame as the caller left it: EBP + 8 */
    else if (op == 0x91 && f && depth == 0) {                      /* the function's frame, plus so much */
        unsigned long base;
        int k = eval(&f->frame, f, m, &base, 1);
        if (k == 2) base = m->reg[base];
        else if (k != 1) return 0;
        *addr = base + (unsigned long)sleb(&c);
        kind = 1;
    }
    else return 0;
    while (c.p < c.end) {                                          /* the steps after the first */
        unsigned char raw[4];
        op = u8(&c);
        if (kind != 1) return 0;
        if (op == 0x06) {                                          /* deref: the word there */
            if (!m->read(*addr, raw, 4)) return 0;
            *addr = raw[0] | (unsigned long)raw[1] << 8 | (unsigned long)raw[2] << 16 | (unsigned long)raw[3] << 24;
        } else if (op == 0x23) {                                   /* plus so much */
            *addr += uleb(&c);
        } else {
            return 0;                                              /* a step this reader doesn't know: not shown */
        }
    }
    return kind;
}

int dw_where(const DwVar *v, const DwFunc *f, const DwMachine *m, unsigned long *addr)
{
    return eval(v, f, m, addr, 0);
}

/* ---- types and values -------------------------------------------------------------------- */

static int type_die(unsigned long off, Die *d, Cur *after, const Unit **unit)
{
    const Unit *u = off ? unit_of(off) : NULL;
    Cur c = at(s_info, off);
    if (!u) return 0;
    abbrevs(u->abbrev);
    if (!die_read(&c, u, d)) return 0;
    if (after) *after = c;
    if (unit) *unit = u;
    return 1;
}

/* Through the names and the words that don't change how a value is
 * held (typedef, const, volatile) to the type itself. */
static int real_type(unsigned long off, Die *d, Cur *after, const Unit **unit)
{
    int n = 0;
    while (type_die(off, d, after, unit)) {
        if (d->tag != T_TYPEDEF && d->tag != T_CONST && d->tag != T_VOLATILE) return 1;
        off = d->type;
        if (++n > 16 || !off) break;
    }
    return 0;
}

static void add(char *out, int n, const char *fmt, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 3, 4)))
#endif
    ;
#include <stdarg.h>
static void add(char *out, int n, const char *fmt, ...)
{
    int len = (int)strlen(out);
    va_list ap;
    if (len >= n - 1) return;
    va_start(ap, fmt);
    vsnprintf(out + len, (size_t)(n - len), fmt, ap);
    va_end(ap);
}

static long array_count(Cur kids, const Unit *u)
{
    Die k;
    while (kids.p < kids.end && die_read(&kids, u, &k))
        if (k.tag == T_SUBRANGE) return k.has_upper ? k.upper + 1 : 0;
    return 0;
}

static void type_name(unsigned long off, char *out, int n, int depth)
{
    Die d;
    Cur kids;
    const Unit *u;
    if (!off) { add(out, n, "void"); return; }
    if (depth > 8 || !type_die(off, &d, &kids, &u)) { add(out, n, "?"); return; }
    switch (d.tag) {
    case T_POINTER: type_name(d.type, out, n, depth + 1); add(out, n, " *"); break;
    case T_ARRAY: type_name(d.type, out, n, depth + 1); add(out, n, " [%ld]", array_count(kids, u)); break;
    case T_CONST: add(out, n, "const "); type_name(d.type, out, n, depth + 1); break;
    case T_VOLATILE: add(out, n, "volatile "); type_name(d.type, out, n, depth + 1); break;
    case T_STRUCT: add(out, n, "struct %s", d.name ? d.name : ""); break;
    case T_UNION: add(out, n, "union %s", d.name ? d.name : ""); break;
    case T_ENUM: add(out, n, "enum %s", d.name ? d.name : ""); break;
    default: add(out, n, "%s", d.name ? d.name : "?"); break;
    }
}

void dw_type_name(unsigned long type, char *out, int n)
{
    if (n > 0) out[0] = 0;
    type_name(type, out, n, 0);
}

static int is_char(unsigned long off)
{
    Die d;
    return real_type(off, &d, NULL, NULL) && d.tag == T_BASE && d.size == 1 && (d.enc == 6 || d.enc == 8);
}

static void text(const DwMachine *m, unsigned long addr, long max, char *out, int n)
{
    long i;
    add(out, n, "\"");
    for (i = 0; i < max && i < 40; i++) {
        unsigned char ch;
        if (!m->read(addr + (unsigned long)i, &ch, 1) || !ch) break;
        if (ch == '\n') add(out, n, "\\n");
        else if (ch < 32 || ch > 126) add(out, n, "\\x%02X", ch);
        else add(out, n, "%c", ch);
    }
    add(out, n, i >= 40 ? "\"..." : "\"");
}

/* The value of a thing of this type, in memory at addr (in_reg 0), or
 * being the register addr itself (in_reg 1). */
static void value(unsigned long type, const DwMachine *m, unsigned long addr, int in_reg, char *out, int n, int depth)
{
    Die d;
    Cur kids;
    const Unit *u;
    unsigned char raw[8];
    unsigned long v;
    long i;
    if (!real_type(type, &d, &kids, &u)) { add(out, n, "?"); return; }
    memset(raw, 0, sizeof raw);
    if (d.tag == T_ARRAY && !in_reg) {
        long count = array_count(kids, u);
        Die e;
        if (is_char(d.type)) { text(m, addr, count ? count : 40, out, n); return; }
        add(out, n, "{");
        for (i = 0; i < count && i < 8 && real_type(d.type, &e, NULL, NULL); i++) {
            if (i) add(out, n, ", ");
            value(d.type, m, addr + (unsigned long)i * (e.size ? e.size : 4), 0, out, n, depth + 1);
        }
        add(out, n, count > 8 ? ", ...}" : "}");
        return;
    }
    if ((d.tag == T_STRUCT || d.tag == T_UNION) && !in_reg) {
        Die k;
        int shown = 0;
        if (depth > 1) { add(out, n, "{...}"); return; }
        add(out, n, "{");
        while (kids.p < kids.end && die_read(&kids, u, &k)) {
            if (k.tag == T_MEMBER && k.name) {
                if (shown == 6) { add(out, n, ", ..."); break; }
                add(out, n, "%s%s = ", shown ? ", " : "", k.name);
                value(k.type, m, addr + (unsigned long)k.member, 0, out, n, depth + 1);
                shown++;
            }
            if (k.kids) skip_kids(&kids, u, &k);
        }
        add(out, n, "}");
        return;
    }
    {
        int size = d.tag == T_POINTER ? 4 : (int)(d.size > 8 ? 8 : d.size ? d.size : 4);
        if (in_reg) { v = m->reg[addr & 7]; memcpy(raw, &v, 4); }
        else if (!m->read(addr, raw, size)) { add(out, n, "(can't be read)"); return; }
        v = raw[0] | (unsigned long)raw[1] << 8 | (unsigned long)raw[2] << 16 | (unsigned long)raw[3] << 24;
        if (size == 1) v &= 0xFF;
        if (size == 2) v &= 0xFFFF;
        if (d.tag == T_POINTER) {
            if (!v) add(out, n, "NULL");
            else {
                add(out, n, "0x%lX", v);
                if (is_char(d.type)) { add(out, n, " "); text(m, v, 40, out, n); }
            }
        } else if (d.tag == T_ENUM) {
            Die k;
            while (kids.p < kids.end && die_read(&kids, u, &k))
                if (k.tag == T_ENUMERATOR && k.has_value && (unsigned long)k.value == v && k.name) {
                    add(out, n, "%s", k.name);
                    return;
                }
            add(out, n, "%ld", (long)v);
        } else if (d.tag == T_BASE && d.enc == 4) {                /* float, double */
            if (size == 4) { float fl; memcpy(&fl, raw, 4); add(out, n, "%g", (double)fl); }
            else if (size == 8) { double db; memcpy(&db, raw, 8); add(out, n, "%g", db); }
            else add(out, n, "(long double)");
        } else if (d.tag == T_BASE && (d.enc == 6 || d.enc == 8) && size == 1) {
            if (v >= 32 && v <= 126) add(out, n, "'%c' (%lu)", (int)v, v);
            else add(out, n, "%lu", v);
        } else if (d.tag == T_BASE && (d.enc == 7 || d.enc == 8 || d.enc == 2)) {
            add(out, n, "%lu", v);
        } else {                                                   /* signed: 1 and 2 bytes carry their sign up */
            long s = size == 1 ? (signed char)v : size == 2 ? (short)v : (long)(int)v;
            add(out, n, "%ld", s);
        }
    }
}

void dw_value(const DwVar *v, const DwFunc *f, const DwMachine *m, char *out, int n)
{
    unsigned long addr = 0;
    int k = eval(v, f, m, &addr, 0);
    if (n > 0) out[0] = 0;
    if (!k) { add(out, n, "(not kept here)"); return; }
    value(v->type, m, addr, k == 2, out, n, 0);
}

/* ---- inside a value: fields and elements ----------------------------------------- */

static unsigned long size_of(unsigned long type)
{
    Die d;
    Cur kids;
    const Unit *u;
    if (!real_type(type, &d, &kids, &u)) return 0;
    if (d.tag == T_POINTER) return 4;
    if (d.tag == T_ARRAY) {
        return (unsigned long)array_count(kids, u) * size_of(d.type);
    }
    return d.size;
}

int dw_member(unsigned long type, const char *name, unsigned long *mtype, unsigned long *offset)
{
    Die d, k;
    Cur kids;
    const Unit *u;
    if (!real_type(type, &d, &kids, &u) || (d.tag != T_STRUCT && d.tag != T_UNION)) return 0;
    while (kids.p < kids.end && die_read(&kids, u, &k)) {
        if (k.tag == T_MEMBER && k.name && !strcmp(k.name, name)) {
            *mtype = k.type;
            *offset = (unsigned long)k.member;
            return 1;
        }
        if (k.kids) skip_kids(&kids, u, &k);
    }
    return 0;
}

int dw_element(unsigned long type, unsigned long *etype, unsigned long *esize, int *is_pointer)
{
    Die d, k;
    Cur kids;
    const Unit *u;
    int ranges = 0;
    if (!real_type(type, &d, &kids, &u) || !d.type) return 0;
    if (d.tag == T_ARRAY) {
        /* int a[3][4] is written as one array with two ranges: its
         * rows have no type of their own to hand back. One range only. */
        while (kids.p < kids.end && die_read(&kids, u, &k))
            if (k.tag == T_SUBRANGE) ranges++;
        if (ranges != 1) return 0;
    } else if (d.tag != T_POINTER) {
        return 0;
    }
    *is_pointer = d.tag == T_POINTER;
    *etype = d.type;
    *esize = size_of(d.type);
    return *esize != 0;
}

int dw_scalar(unsigned long type, int *size)
{
    Die d;
    if (!real_type(type, &d, NULL, NULL)) return 0;
    if (d.tag == T_POINTER) { *size = 4; return DW_POINTER; }
    if (d.tag == T_ENUM) { *size = d.size ? (int)d.size : 4; return DW_INT; }
    if (d.tag != T_BASE || !d.size || d.size > 8) return 0;
    *size = (int)d.size;
    if (d.enc == 4) return DW_FLOAT;
    return d.enc == 7 || d.enc == 8 || d.enc == 2 ? DW_UINT : DW_INT;
}

void dw_value_at(unsigned long type, const DwMachine *m, unsigned long addr, int in_reg, char *out, int n)
{
    if (n > 0) out[0] = 0;
    value(type, m, addr, in_reg, out, n, 0);
}

/* Was the program built with the optimiser on? The compiler writes its
 * own name and options into each file's notes ("GNU C17 12.2.0 -g -O1"):
 * any of your files built that way counts. (Not "the file main is in":
 * an optimised main may be described in pieces, with no single first
 * address, and then this reader has no main to ask about.) The C
 * library has no such notes, but GCC's own helper library, libgcc, has:
 * its files say -fbuilding-libgcc, and are passed over. */
int dw_optimised(void)
{
    int i;
    for (i = 0; i < nunits; i++) {
        const char *o, *p = units[i].producer;
        int on = 0;
        if (p && strstr(p, "-fbuilding-libgcc")) continue;
        for (o = p ? strstr(p, " -O") : NULL; o; o = strstr(o + 1, " -O"))
            on = o[3] != '0';                      /* the last -O is the one that counted */
        if (on) return 1;
    }
    return 0;
}
