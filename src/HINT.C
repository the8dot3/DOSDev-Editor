/* DE - function hints. With the cursor inside a call's brackets, the
 * status line shows how the function is written, with the argument the
 * cursor is in marked:
 *
 *     spawn(3, |            int spawn(int kind, [int lane])
 *
 * Two small jobs. Finding the call: walk back from the cursor, counting
 * brackets and commas, skipping what is coloured as a string or comment,
 * to the ( that is still open. Finding the signature: a definition or
 * prototype in the open files or in the headers the file includes ("...",
 * not <...>), then DE's reference. A name is looked for once, and kept
 * until a file is saved or a build runs (hint_reset). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "DE.H"

int opt_hints = 1;
int hint_lookups;                      /* names looked for: the tests see it stays put */

#define BACK 20                        /* lines looked at for the (: the cursor's and 19 above */
#define LONGEST 2000                   /* a line longer than this gets no hint */
#define SIG SIG_MAX

/* ---- the call the cursor is in ------------------------------------------------ */

static unsigned char *role;
static int rolecap;

static void colour(Buffer *b, int l)
{
    const Line *L = &b->ln[l];
    if (rolecap < L->len + 1) {
        rolecap = L->len + 256;
        role = xrealloc(role, rolecap);
    }
    syn_line(b->lang, L->s, L->len, b->hs[l], role);
}

static int is_id(int c) { return isalnum((unsigned char)c) || c == '_'; }

/* The open ( of the call the cursor is in: its line and column, and the
 * argument the cursor is in (the commas between, at the call's own level).
 * 0 if the cursor is in no call. */
static int open_paren(Buffer *b, int *pl, int *pc, int *arg)
{
    int l, i, depth = 0;
    *arg = 0;
    buf_state(b, b->cy);                   /* each line's state, to colour it */
    for (l = b->cy; l >= 0 && l > b->cy - BACK; l--) {
        const char *s = b->ln[l].s;
        colour(b, l);
        if (b->ln[l].len > LONGEST)
            return 0;                      /* a line this long: no hint, no work */
        i = l == b->cy && b->cx < b->ln[l].len ? b->cx : b->ln[l].len;
        for (i--; i >= 0; i--) {
            int c = (unsigned char)s[i], r = role[i];
            if (r == A_COMMENT || r == A_STRING || r == A_ESCAPE)
                continue;
            if (c == ')' || c == ']' || c == '}')
                depth++;
            else if (c == '(' || c == '[' || c == '{') {
                if (depth == 0) {
                    if (c != '(')
                        return 0;      /* inside [ ] or a block, not a call */
                    *pl = l;
                    *pc = i;
                    return 1;
                }
                depth--;
            } else if (depth == 0 && c == ';')
                return 0;
            else if (depth == 0 && c == ',')
                (*arg)++;
        }
    }
    return 0;
}

/* ---- where a function is written ---------------------------------------------- */

/* A name looked for: from which file (ctx: a static function in two
 * files is each file's own), and what was found, in which open file
 * (from; NULL: a header or the reference). */
typedef struct {
    char name[40];
    int family, found;
    const Buffer *ctx, *from;
    char sig[SIG], where[16];
} Known;
static Known known[48];
static int nknown, next_slot, gen = 1;   /* gen: new whenever what is known changes */

/* Headers read from disk, kept to be searched again: at most HEADERS of
 * them and HEADER_BYTES in all; a header that is not there is kept too
 * (b NULL), so it is not looked for on every name. */
#define HEADERS 8
#define HEADER_BYTES (64L * 1024)
static struct { char path[DE_PATH]; Buffer *b; long bytes; } headers[HEADERS];
static int nheaders;
int hint_disk_reads;                   /* headers read: the tests see they are read once */

static void header_drop(int i)
{
    if (headers[i].b)
        buf_free(headers[i].b);
    memmove(&headers[i], &headers[i + 1], (nheaders - i - 1) * sizeof headers[0]);
    nheaders--;
}

static void known_drop(int i)
{
    known[i] = known[--nknown];
    gen++;
}

/* A build: everything is looked for again, headers read again. */
void hint_reset(void)
{
    sug_invalidate();
    nknown = 0;
    while (nheaders)
        header_drop(0);
    gen++;
}

/* b was saved: what was found in it, or looked for from it, or not found
 * at all (it may be there now) goes; and b's copy as a header, if any. */
void hint_saved(const Buffer *b)
{
    char full[DE_PATH];
    int i;
    if (b->path[0] && ext_is(b->path, " H HH HPP HXX "))
        sug_invalidate();
    for (i = nknown - 1; i >= 0; i--)
        if (known[i].ctx == b || known[i].from == b || !known[i].found)
            known_drop(i);
    if (!b->path[0])
        return;
    plat_fullpath(b->path, full);
    for (i = nheaders - 1; i >= 0; i--)
        if (ed_same_path(headers[i].path, full))
            header_drop(i);
}

/* b is closing: nothing may point at it. */
void hint_forget(const Buffer *b)
{
    int i;
    for (i = nknown - 1; i >= 0; i--)
        if (known[i].ctx == b || known[i].from == b)
            known_drop(i);
}

/* The text from s[from] to the ) that closes the ( at or after it, over
 * up to 8 lines, spaces run together: the signature. */
static int take_sig(const Line *ln, int n, int l, int from, char *out)
{
    int k = 0, depth = 0, open = 0, end = l + 8 < n ? l + 8 : n, i;
    for (; l < end; l++, from = 0) {
        const char *s = ln[l].s;
        for (i = from; i < ln[l].len; i++) {
            int c = (unsigned char)s[i];
            if (c == '\t' || c == '\r')
                c = ' ';
            if (c == ' ' && (k == 0 || out[k - 1] == ' ' || out[k - 1] == '('))
                continue;
            if (c == ')' && k > 0 && out[k - 1] == ' ')
                k--;
            if (k < SIG - 1)
                out[k++] = (char)c;
            if (c == '(') {
                depth++;
                open = 1;
            } else if (c == ')' && --depth == 0 && open) {
                out[k] = 0;
                return 1;
            }
        }
        if (k > 0 && out[k - 1] != ' ' && out[k - 1] != '(' && k < SIG - 1)
            out[k++] = ' ';                /* the line break */
    }
    return 0;
}

/* Is line l a definition or prototype of name, or a #define of it with
 * arguments? Then its signature. What comes before the name on the line
 * must look like a declaration: words, *, &, ::, < > and spaces, not a
 * statement (return x(, a = f(, if (). */
static int decl(const Line *ln, int n, int l, const char *name, int nlen, char *sig)
{
    static const char *const not_decl[] = { "return", "else", "case", "new", "delete", "throw", "if", "while",
        "for", "switch", "do", "goto", "sizeof", 0 };
    const char *s = ln[l].s, *p = s, *w;
    int i, a;
    while ((p = strstr(p, name)) != NULL) {
        int at = (int)(p - s), e = at + nlen, words = 0;
        p += nlen;
        if ((at > 0 && is_id(s[at - 1])) || is_id(s[e]))
            continue;
        while (s[e] == ' ' || s[e] == '\t')
            e++;
        if (s[e] != '(')
            continue;
        for (i = 0; s[i] == ' ' || s[i] == '\t'; i++)
            ;
        if (s[i] == '#') {                 /* #define NAME(a, b) */
            for (i++; s[i] == ' '; i++)
                ;
            if (strncmp(s + i, "define", 6))
                continue;
            if (s[at + nlen] != '(')
                continue;                  /* #define NAME (x) has no arguments */
            return take_sig(ln, n, l, at, sig);
        }
        for (w = s + i; w < s + at; w++)
            if (!is_id(*w) && !strchr(" \t*&:<>~,", *w))
                break;
        if (w < s + at)
            continue;
        for (w = s + i; w < s + at;) {
            if (is_id(*w) && (w == s + i || !is_id(w[-1]))) {
                for (a = 0; not_decl[a]; a++)
                    if (!strncmp(w, not_decl[a], strlen(not_decl[a])) && !is_id(w[strlen(not_decl[a])]))
                        break;
                if (not_decl[a])
                    break;
                words++;
            }
            w++;
        }
        if (w < s + at || words == 0)
            continue;                      /* a statement, or a call on its own */
        return take_sig(ln, n, l, i, sig);
    }
    return 0;
}

static int search(const Line *ln, int n, const char *name, int nlen, char *sig)
{
    int l;
    for (l = 0; l < n; l++)
        if (ln[l].len > nlen && decl(ln, n, l, name, nlen, sig)) {
            int k = (int)strlen(sig);
            while (k > 0 && (sig[k - 1] == ' ' || sig[k - 1] == ';' || sig[k - 1] == '{'))
                sig[--k] = 0;
            return 1;
        }
    return 0;
}

/* A header, from the ones kept or read now; NULL if it is not there. */
static Buffer *header(const char *full)
{
    Buffer *h;
    long bytes = 0, total = 0;
    int i;
    for (i = 0; i < nheaders; i++)
        if (!strcmp(headers[i].path, full))
            return headers[i].b;
    h = buf_new();
    if (buf_load(h, full) != 0) {
        buf_free(h);
        h = NULL;
    } else {
        hint_disk_reads++;
        for (i = 0; i < h->n; i++)
            bytes += h->ln[i].len + 1;
    }
    if (bytes > HEADER_BYTES) {
        static Buffer *big;            /* too big to keep: used once, let go the next time */
        if (big)
            buf_free(big);
        big = h;
        return h;
    }
    for (i = 0; i < nheaders; i++)
        total += headers[i].bytes;
    while (nheaders && (nheaders == HEADERS || total + bytes > HEADER_BYTES)) {
        total -= headers[0].bytes;
        header_drop(0);                /* the oldest goes */
    }
    snprintf(headers[nheaders].path, DE_PATH, "%s", full);
    headers[nheaders].b = h;
    headers[nheaders++].bytes = bytes;
    return h;
}

/* A header the file includes, "NAME.H": from the file's folder or the
 * project's, from those already read if it was. */
static int search_header(const Buffer *b, const char *inc, const char *name, int nlen, char *sig)
{
    char dir[DE_PATH], full[DE_PATH];
    Project p;
    Buffer *h;
    int i, found = 0;
    for (i = 0; i < 2 && !found; i++) {
        if (i == 0) {
            const char *base;
            plat_fullpath(b->path, dir);
            base = base_name(dir);
            dir[base - dir] = 0;
        } else {
            proj_find((Buffer *)b, &p);
            snprintf(dir, sizeof dir, "%.250s/", p.dir);
        }
        snprintf(full, sizeof full, "%.200s%.50s", dir, inc);
        if ((h = header(full)) != NULL)
            found = search(h->ln, h->n, name, nlen, sig);
    }
    return found;
}

/* Copy names, never pointers into the evictable header cache. This is
 * done on opening/saving a source or asking for the list, never on a key
 * typed into the editor. Prefer unsaved text in an open header. */
int hint_prototypes(Buffer *b, Prototype *out, int max)
{
    char dir[DE_PATH], full[DE_PATH], inc[DE_PATH], sig[SIG];
    Project project;
    int i, j, l, n = 0, tried = 0;
    plat_fullpath(b->path, dir);
    dir[base_name(dir) - dir] = 0;
    project.dir[0] = 0;
    for (i = 0; i < b->n && tried < HEADERS && n < max; i++) {
        const char *s = b->ln[i].s, *end;
        Buffer *h = NULL;
        s += strspn(s, " \t");
        if (*s != '#') continue;
        s++;
        s += strspn(s, " \t");
        if (strncmp(s, "include", 7)) continue;
        s += 7;
        s += strspn(s, " \t");
        if (*s != '"') continue;
        s++;
        end = strchr(s, '"');
        if (!end || end == s || end - s >= DE_PATH) continue;
        buf_state(b, i + 1);
        colour(b, i);
        if (role[s - b->ln[i].s - 1] == A_COMMENT) continue;
        memcpy(inc, s, end - s);
        inc[end - s] = 0;
        tried++;
        for (j = 0; j < 2 && !h; j++) {
            const char *root;
            int k;
            if (j && !project.dir[0]) proj_find(b, &project);
            root = j ? project.dir : dir;
            if (strlen(root) + strlen(inc) + 2 > DE_PATH) continue;
            path_join(root, inc, full);
            for (k = 0; k < nfiles; k++)
                if (ed_same_path(files[k]->path, full)) {
                    h = files[k];
                    break;
                }
            for (k = 0; !h && k < nheaders; k++)
                if (!strcmp(headers[k].path, full))
                    h = headers[k].b;   /* kept from before: the disk isn't asked (it was, at every save) */
            if (!h) {
                struct stat st;
                /* Opening a source must never pull in a large generated
                 * file just to offer completions. */
                if (!stat(full, &st) && S_ISREG(st.st_mode) && st.st_size <= HEADER_BYTES)
                    h = header(full);
            }
        }
        if (!h || h == b) continue;
        for (l = 0; l < h->n && n < max; l++) {
            const char *line = h->ln[l].s, *open = strchr(line, '('), *start;
            if (!open || h->ln[l].len > LONGEST) continue;
            while (open > line && (open[-1] == ' ' || open[-1] == '\t')) open--;
            for (start = open; start > line && is_id(start[-1]); start--) ;
            if (start == open || open - start >= (int)sizeof out[n].name) continue;
            buf_state(h, l + 1);
            colour(h, l);
            if (role[start - line] == A_COMMENT || role[start - line] == A_STRING) continue;
            memcpy(out[n].name, start, open - start);
            out[n].name[open - start] = 0;
            if (decl(h->ln, h->n, l, out[n].name, (int)(open - start), sig)) {
                snprintf(out[n].signature, sizeof out[n].signature, "%.79s", sig);
                if (strlen(sig) >= sizeof out[n].signature)
                    strcpy(out[n].signature + sizeof out[n].signature - 4, "...");
                snprintf(out[n].file, sizeof out[n].file, "%.15s", base_name(inc));
                n++;
            }
        }
    }
    return n;
}

static const Known *lookup(Buffer *b, const char *name, int nlen, int member)
{
    Known *k;
    const Ref *r;
    int i, l, family = lang_family(b->lang);
    for (i = 0; i < nknown; i++)
        if (known[i].ctx == b && known[i].family == family && (int)strlen(known[i].name) == nlen
            && !memcmp(known[i].name, name, nlen))
            return known[i].found ? &known[i] : NULL;
    hint_lookups++;
    if (nknown < (int)(sizeof known / sizeof known[0]))
        k = &known[nknown++];
    else
        k = &known[next_slot++ % nknown];  /* full: one goes */
    snprintf(k->name, sizeof k->name, "%.*s", nlen, name);
    k->family = family;
    k->found = 0;
    k->ctx = b;
    k->from = NULL;
    k->where[0] = 0;
    /* the file itself, then the other open files of its family */
    for (i = -1; i < nfiles && !k->found; i++) {
        Buffer *f = i < 0 ? b : files[i];
        if ((i >= 0 && f == b) || lang_family(f->lang) != family)
            continue;
        if (search(f->ln, f->n, k->name, nlen, k->sig)) {
            k->found = 1;
            k->from = f;
            snprintf(k->where, sizeof k->where, "%.15s", f->path[0] ? base_name(f->path) : "");
        }
    }
    /* the headers it includes with quotes */
    for (l = 0; l < b->n && !k->found && b->path[0]; l++) {
        const char *s = b->ln[l].s, *q, *e;
        if (s[0] != '#' || !(q = strstr(s, "include")) || !(q = strchr(q, '"')) || !(e = strchr(q + 1, '"')))
            continue;
        {
            char inc[64];
            snprintf(inc, sizeof inc, "%.*s", (int)(e - q - 1), q + 1);
            if (search_header(b, inc, k->name, nlen, k->sig)) {
                k->found = 1;
                snprintf(k->where, sizeof k->where, "%.15s", base_name(inc));
            }
        }
    }
    /* the reference, but not for a member: s.find( is not std::find */
    if (!k->found && !member && (r = ref_find(b->lang, name, nlen)) != NULL) {
        snprintf(k->sig, sizeof k->sig, "%s", r->sig);
        i = (int)strlen(k->sig);
        while (i > 0 && (k->sig[i - 1] == ';' || k->sig[i - 1] == ' '))
            k->sig[--i] = 0;
        snprintf(k->where, sizeof k->where, "%.15s", r->where);
        k->found = 1;
    }
    return k->found ? k : NULL;
}

/* ---- the argument in the signature --------------------------------------------- */

/* Where argument arg is in sig: from, to (spaces trimmed), or -1. A call
 * past the last argument of a function that ends in ... is in the ... */
static void mark(const char *sig, const char *name, int arg, int *from, int *to)
{
    const char *p = strstr(sig, name);
    int i, depth = 0, a = 0, start = -1, last = -1, lastend = -1;
    char q = 0;
    *from = *to = -1;
    if (!p || !(p = strchr(p, '(')))
        return;
    for (i = (int)(p - sig) + 1; sig[i]; i++) {
        int c = (unsigned char)sig[i];
        if (start < 0 && c != ' ')
            start = i;
        if (q) {
            if (c == q)
                q = 0;
            continue;
        }
        if (c == '"' || c == '\'')
            q = (char)c;
        else if (c == '(' || c == '[' || c == '<')
            depth++;
        else if ((c == ')' || c == ']' || c == '>') && depth > 0)
            depth--;
        else if ((c == ',' || c == ')') && depth == 0) {
            int e = i;
            while (e > start && sig[e - 1] == ' ')
                e--;
            if (start >= 0 && e > start) {
                last = start;
                lastend = e;
                if (a == arg) {
                    *from = start;
                    *to = e;
                    return;
                }
            }
            a++;
            start = -1;
            if (c == ')')
                break;
        }
    }
    if (last >= 0 && lastend - last == 3 && !strncmp(sig + last, "...", 3)) {
        *from = last;
        *to = lastend;
    }
}

/* ---- the hint for the cursor ---------------------------------------------------- */

static struct {
    const Buffer *b;
    int cy, cx, n;
    unsigned stamps;
    int gen;
} seen;
static const char *seen_sig, *seen_where;
static int seen_from, seen_to;

const char *hint_now(Buffer *b, int *from, int *to, const char **where)
{
    unsigned stamps = 0;
    int l, pl, pc, arg, e, s, member;
    const Known *k;
    if (!opt_hints || ref_lang(b->lang) < 0)
        return NULL;
    for (l = b->cy; l >= 0 && l > b->cy - BACK; l--)
        stamps = stamps * 31 + b->ln[l].stamp;
    if (seen.b == b && seen.cy == b->cy && seen.cx == b->cx && seen.n == b->n && seen.stamps == stamps
        && seen.gen == gen) {
        *from = seen_from;                 /* nothing moved: the same hint, no work */
        *to = seen_to;
        *where = seen_where;
        return seen_sig;
    }
    seen.b = b;
    seen.cy = b->cy;
    seen.cx = b->cx;
    seen.n = b->n;
    seen.stamps = stamps;
    seen_sig = NULL;
    seen_from = seen_to = -1;
    seen_where = NULL;
    if (open_paren(b, &pl, &pc, &arg)) {
        const char *t = b->ln[pl].s;
        int r;
        e = pc;
        while (e > 0 && (t[e - 1] == ' ' || t[e - 1] == '\t'))
            e--;
        for (s = e; s > 0 && is_word_char(b->lang, (unsigned char)t[s - 1]); s--)
            ;
        colour(b, pl);
        r = e > s ? role[s] : A_TEXT;
        member = b->lang == L_CPP && s > 0 && (t[s - 1] == '.' || (s > 1 && t[s - 1] == '>' && t[s - 2] == '-'));
        if (e > s && e - s < 40 && r != A_KEYWORD && r != A_TYPE && !isdigit((unsigned char)t[s])
            && (k = lookup(b, t + s, e - s, member)) != NULL) {
            seen_sig = k->sig;
            seen_where = k->where;
            mark(k->sig, k->name, arg, &seen_from, &seen_to);
        }
    }
    seen.gen = gen;
    *from = seen_from;
    *to = seen_to;
    *where = seen_where;
    return seen_sig;
}

/* A signature in w columns at most, with the marked argument kept in
 * sight: the end cut with "...", or the start, or both. from and to are
 * moved to where the argument is in out. */
void hint_fit(const char *sig, int from, int to, int w, char *out, int *ofrom, int *oto)
{
    int n = (int)strlen(sig), start = 0, len;
    if (w < 8)
        w = 8;
    if (n <= w) {
        strcpy(out, sig);
        *ofrom = from;
        *oto = to;
        return;
    }
    if (from >= 0 && to > w - 3)
        start = to - (w - 6);              /* "..." both ends: the argument at the right */
    if (start > 0 && from >= 0 && from < start + 3)
        start = from - 3;
    if (start < 0)
        start = 0;
    len = n - start;
    if (start > 0) {
        strcpy(out, "...");
        if (len > w - 3)
            len = w - 3;
        memcpy(out + 3, sig + start, len);
        out[3 + len] = 0;
    } else {
        memcpy(out, sig, len > w ? w : len);
        out[len > w ? w : len] = 0;
    }
    if ((int)strlen(out) == w && start + w - (start > 0 ? 3 : 0) < n)
        strcpy(out + w - 3, "...");
    *ofrom = from < 0 ? -1 : from - start + (start > 0 ? 3 : 0);
    *oto = to < 0 ? -1 : to - start + (start > 0 ? 3 : 0);
    if (*oto > (int)strlen(out))
        *oto = (int)strlen(out);
}
