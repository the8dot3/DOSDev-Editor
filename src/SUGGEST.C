/* DE - suggestions. While a word is typed, the likeliest ending shows after
 * the cursor, dimmed (the "ghost"); Tab takes it. Ctrl+Space (or Alt+/)
 * lists every candidate, with what the reference says about it. Inside a
 * call's brackets the status line shows how the function is written.
 *
 * Candidates come from the words in the open files (this one counts most),
 * the language's keywords, and the reference (REF.C). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DE.H"

int opt_suggest = 1;

static char ghost[40], offered[40];
static const Ref *ghost_ref;
static const Buffer *gb;
static Buffer *wanted;          /* typed into: the ghost is worked out when it's drawn */
static int gl = -1, gc;

void sug_clear(void)
{
    gl = -1;
    ghost_ref = NULL;
    wanted = NULL;
}

/* After typing, the ghost is wanted; it's worked out when the screen is
 * drawn, so keys typed faster than that don't each look for one. */
void sug_want(Buffer *b)
{
    sug_clear();
    wanted = b;
}

void sug_refresh(void)
{
    if (wanted)
        sug_update(wanted);
}

int word_prefix(const Buffer *b, int *start)
{
    const Line *L = &b->ln[b->cy];
    int s = b->cx;
    while (s > 0 && is_word_char(b->lang, (unsigned char)L->s[s - 1]))
        s--;
    *start = s;
    return b->cx - s;
}

static int starts_like(const char *w, int wn, const char *p, int pn)
{
    int i;
    if (wn <= pn)
        return 0;
    for (i = 0; i < pn; i++)
        if (tolower((unsigned char)w[i]) != tolower((unsigned char)p[i]))
            return 0;
    return 1;
}

static unsigned hash(const char *s, int n)
{
    unsigned h = 2166136261u;
    while (n--) {
        h ^= (unsigned char)*s++;
        h *= 16777619u;
    }
    return h;
}

/* ---- the word index ------------------------------------------------------------
 * Every word in a file (two letters or more, starting with a letter or _),
 * and how many times it's there. It's kept up to date a line at a time, as
 * the file changes, so a suggestion costs a look at the words that begin
 * like the one being typed, not a read of every file. */

#define WORD_MAX 40             /* longer words aren't suggested */

typedef struct { int off, count, next, declarations; unsigned char len; } Entry;
struct Words {
    Prototype *api;
    int napi;
    int lang;
    Entry *e; int n, cap;       /* every word ever seen; a count of 0 is unused */
    int *slot, mask;            /* hash table: entry + 1, 0 empty */
    char *text; int used, room; /* the words' letters */
    int head[27];               /* entries by first letter, any case (a-z, _): + 1 */
};

static int letter_of(int c)
{
    c = tolower((unsigned char)c);
    return c >= 'a' && c <= 'z' ? c - 'a' : 26;
}

static Words *words_new(int lang)
{
    Words *w = xrealloc(NULL, sizeof *w);
    memset(w, 0, sizeof *w);
    w->lang = lang;
    w->mask = 255;
    w->slot = xrealloc(NULL, (w->mask + 1) * sizeof *w->slot);
    memset(w->slot, 0, (w->mask + 1) * sizeof *w->slot);
    return w;
}

static void words_delete(Words *w)
{
    if (!w)
        return;
    free(w->api);
    free(w->e);
    free(w->slot);
    free(w->text);
    free(w);
}

static int *find_slot(Words *w, const char *s, int n)
{
    unsigned h = hash(s, n);
    for (;; h++) {
        int *slot = &w->slot[h & w->mask];
        const Entry *x;
        if (!*slot)
            return slot;
        x = &w->e[*slot - 1];
        if (x->len == n && !memcmp(w->text + x->off, s, n))
            return slot;
    }
}

static void count_word(Words *w, const char *s, int n, int delta, int declared)
{
    int *slot = find_slot(w, s, n);
    Entry *x;
    if (*slot) {
        x = &w->e[*slot - 1];
        x->count += delta;
        x->declarations += declared * delta;
        if (x->count < 0)
            x->count = 0;       /* can't happen; words_check would say */
        return;
    }
    if (delta <= 0)
        return;
    if (w->n == w->cap) {
        w->cap = w->cap ? w->cap * 2 : 256;
        w->e = xrealloc(w->e, w->cap * sizeof *w->e);
    }
    if (w->used + n > w->room) {
        while (w->used + n > w->room)
            w->room = w->room ? w->room * 2 : 4096;
        w->text = xrealloc(w->text, w->room);
    }
    x = &w->e[w->n];
    x->off = w->used;
    x->len = (unsigned char)n;
    x->count = delta;
    x->declarations = declared * delta;
    memcpy(w->text + w->used, s, n);
    w->used += n;
    x->next = w->head[letter_of(*s)];
    w->head[letter_of(*s)] = w->n + 1;
    *slot = ++w->n;
    if (w->n * 2 > w->mask) {   /* half full: twice the size */
        int i;
        w->mask = w->mask * 2 + 1;
        w->slot = xrealloc(w->slot, (w->mask + 1) * sizeof *w->slot);
        memset(w->slot, 0, (w->mask + 1) * sizeof *w->slot);
        for (i = 0; i < w->n; i++)
            *find_slot(w, w->text + w->e[i].off, w->e[i].len) = i + 1;
    }
}

/* A conservative line-local test for common C declarations. Avoid
 * treating prose and calls as declarations. Indexing must give the same
 * result when a line is removed as when it was added. */
static int declared_here(const char *line, int at)
{
    static const char types[] = " int long short unsigned signed char double float void bool size_t FILE auto struct enum union ";
    char token[32];
    int end = at, i;
    while (end && strchr(" \t*&", line[end - 1])) end--;
    if (!end || end == at) return 0;
    i = end;
    while (i && (isalnum((unsigned char)line[i - 1]) || line[i - 1] == '_')) i--;
    if (end == i || end - i > 28) return 0;
    snprintf(token, sizeof token, " %.*s ", end - i, line + i);
    if (!strstr(types, token) && strcmp(token, " define ")) return 0;
    while (i && (line[i-1] == ' ' || line[i-1] == '\t')) i--;
    if (!strcmp(token, " define ")) return i > 0 && line[i-1] == '#';
    return !i || strchr("(,{;", line[i-1]) || (i >= 6 && !memcmp(line+i-6, "static", 6))
           || (i >= 5 && !memcmp(line+i-5, "const", 5));
}

static void count_line(Words *w, const Line *L, int delta)
{
    int i;
    for (i = 0; i < L->len; i++) {
        int s = i, ch = (unsigned char)L->s[i];
        if (!is_word_char(w->lang, ch))
            continue;
        while (i < L->len && is_word_char(w->lang, (unsigned char)L->s[i]))
            i++;
        if ((isalpha(ch) || ch == '_') && i - s >= 2 && i - s < WORD_MAX)
            count_word(w, L->s + s, i - s, delta, (w->lang == L_C || w->lang == L_CPP) && declared_here(L->s, s));
    }
}

void words_free(Buffer *b)
{
    words_delete(b->words);
    b->words = NULL;
}

void words_build(Buffer *b)
{
    int l;
    if (b->words && b->words->lang == b->lang)
        return;
    words_free(b);
    b->words = words_new(b->lang);
    for (l = 0; l < b->n; l++)
        count_line(b->words, &b->ln[l], 1);
}

void sug_invalidate(void)
{
    int i;
    for (i = 0; i < nfiles; i++)
        if (files[i]->words)
            files[i]->words->napi = 0;
}

void sug_headers(Buffer *b)
{
    static Prototype api[256];
    int n;
    if (!b->path[0] || (b->lang != L_C && b->lang != L_CPP)) return;
    words_build(b);
    n = hint_prototypes(b, api, 256);
    b->words->napi = n;
    if (n) {
        b->words->api = xrealloc(b->words->api, n * sizeof *api);
        memcpy(b->words->api, api, n * sizeof *api);
    }
}

void words_line(Buffer *b, int l, int delta)
{
    if (!b->words)
        return;                 /* none yet: made when first wanted */
    if (b->words->lang != b->lang) {
        words_free(b);          /* renamed to another language: made again */
        return;
    }
    if (b->words->napi && b->ln[l].len && strchr(b->ln[l].s, '#'))
        b->words->napi = 0;
    count_line(b->words, &b->ln[l], delta);
}

/* For the tests: an index made now from the text says the same. */
int words_check(Buffer *b)
{
    Words *w = b->words, *fresh;
    int i, ok = 1;
    if (!w)
        return 1;
    if (w->lang != b->lang)
        return 0;
    fresh = words_new(b->lang);
    for (i = 0; i < b->n; i++)
        count_line(fresh, &b->ln[i], 1);
    for (i = 0; ok && i < w->n; i++) {
        const Entry *x = &w->e[i];
        int *slot = find_slot(fresh, w->text + x->off, x->len);
        if (x->count != (*slot ? fresh->e[*slot - 1].count : 0))
            ok = 0;
    }
    for (i = 0; ok && i < fresh->n; i++) {
        const Entry *x = &fresh->e[i];
        int *slot = find_slot(w, fresh->text + x->off, x->len);
        if (!*slot || w->e[*slot - 1].count != x->count || w->e[*slot - 1].declarations != x->declarations)
            ok = 0;
    }
    words_delete(fresh);
    return ok;
}

/* ---- candidates -------------------------------------------------------------- */

/* For C and C++, ordinary words contribute at most 4 * (4 + 15 * 2)
 * points across all 16 buffers. They cannot trigger an inline suggestion. */
enum { KEYWORD = 180, LIBRARY = 250, HEADER = 400, DECLARED = 600 };
#define POOL 1024               /* candidates gathered, before the best are kept */

static Cand pool[POOL];
static int npool, pslot[POOL * 2];

static void add(const char *w, int wn, int score, const Ref *ref, const Prototype *origin)
{
    unsigned h;
    if (wn >= WORD_MAX)
        return;
    for (h = hash(w, wn);; h++) {
        int *slot = &pslot[h & (POOL * 2 - 1)];
        Cand *c;
        if (*slot) {
            c = &pool[*slot - 1];
            if ((int)strlen(c->word) == wn && !memcmp(c->word, w, wn)) {
                if (origin && score > c->score) c->origin = origin;
                c->score += score;
                if (ref && !c->ref)
                    c->ref = ref;
                return;
            }
            continue;
        }
        if (npool == POOL)
            return;
        c = &pool[npool];
        memcpy(c->word, w, wn);
        c->word[wn] = 0;
        c->origin = origin;
        c->score = score;
        c->ref = ref;
        *slot = ++npool;
        return;
    }
}

static const char *sort_prefix;
static int sort_plen;

static int word_cmp(const void *a, const void *b)
{
    return strcmp(((const Cand *)a)->word, ((const Cand *)b)->word);
}

static int cand_cmp(const void *a, const void *b)
{
    const Cand *x = a, *y = b;
    int sx = x->score + (strncmp(x->word, sort_prefix, sort_plen) ? 0 : 1000);
    int sy = y->score + (strncmp(y->word, sort_prefix, sort_plen) ? 0 : 1000);
    if (sx != sy)
        return sy - sx;
    if (strlen(x->word) != strlen(y->word))
        return (int)strlen(x->word) - (int)strlen(y->word);
    return strcmp(x->word, y->word);
}

/* The words in a file that begin like p, each scored by how often it's
 * used. `self` is the word being typed, which doesn't count itself. */
static void from_file(Buffer *f, const char *p, int plen, const char *self, int selfn, int score)
{
    const Words *w;
    int i;
    words_build(f);
    w = f->words;
    for (i = w->head[letter_of(*p)]; i; i = w->e[i - 1].next) {
        const Entry *x = &w->e[i - 1];
        const char *s = w->text + x->off;
        int n = x->count;
        if (n > 0 && starts_like(s, x->len, p, plen)) {
            if (self && x->len == selfn && !memcmp(s, self, selfn))
                n--;
            if (n > 0)
                add(s, x->len, (f->lang == L_C || f->lang == L_CPP)
                    ? (x->declarations && score == 4 ? DECLARED : 0) + (n > 4 ? 4 : n) * score
                    : n * score, NULL, NULL);
        }
    }
}

/* Is the word that starts at s written after std:: (or std::chrono:: and
 * so on)? Then the names offered are the reference's C++ ones alone. */
static int after_std(const Buffer *b, int s)
{
    const char *t = b->ln[b->cy].s;
    int i = s, e;
    if (b->lang != L_CPP)
        return 0;
    while (i >= 2 && t[i - 1] == ':' && t[i - 2] == ':') {
        e = i -= 2;
        while (i > 0 && is_word_char(b->lang, (unsigned char)t[i - 1]))
            i--;
        if (e - i == 3 && !memcmp(t + i, "std", 3) && (i == 0 || t[i - 1] != ':'))
            return 1;
    }
    return 0;
}

/* In C or C++, is the word that starts at s written after . or ->? Then it is
 * a member, and the reference's other names (std::find for s.find) are
 * not it: they are neither suggested nor shown. */
int after_member(const Buffer *b, int s)
{
    const char *t = b->ln[b->cy].s;
    if (b->lang != L_CPP && b->lang != L_C)
        return 0;
    while (s > 0 && (t[s - 1] == ' ' || t[s - 1] == '\t'))
        s--;
    return (s > 0 && t[s - 1] == '.') || (s > 1 && t[s - 1] == '>' && t[s - 2] == '-');
}

int sug_collect(Buffer *b, const char *p, int plen, Cand *v, int max)
{
    const char *lists[4], *self;
    int i, k, nl, s, e, pass, rl = ref_lang(b->lang), in_std;
    char pre[WORD_MAX];
    const Line *L = &b->ln[b->cy];
    /* the word at the cursor: the one being typed */
    word_prefix(b, &s);
    if (after_member(b, s)) return 0;
    in_std = after_std(b, s);
    if ((plen < 1 && !in_std) || plen >= (int)sizeof pre)
        return 0;
    memcpy(pre, p, plen);
    pre[plen] = 0;
    npool = 0;
    memset(pslot, 0, sizeof pslot);
    for (e = s; e < L->len && is_word_char(b->lang, (unsigned char)L->s[e]); e++)
        ;
    self = e > s && (isalpha((unsigned char)L->s[s]) || L->s[s] == '_') ? L->s + s : NULL;
    if (!in_std) {
        words_build(b);
        for (i = 0; i < b->words->napi; i++) {
            const Prototype *api = &b->words->api[i];
            int len = (int)strlen(api->name);
            if (starts_like(api->name, len, pre, plen))
                add(api->name, len, HEADER, NULL, api);
        }
        from_file(b, pre, plen, self, e - s, 4);
        for (k = 0; k < nfiles; k++)
            if (files[k] != b && lang_family(files[k]->lang) == lang_family(b->lang))
                from_file(files[k], pre, plen, NULL, 0, 2);
    }
    /* the reference: in C++ its own entries first, then C's (add keeps the
     * first entry it is given for a word) */
    for (pass = 0; rl >= 0 && pass < (rl == L_CPP && !in_std ? 2 : 1); pass++)
        for (i = 0; i < nrefs; i++) {
            const Ref *r = &refs[i];
            int rn, ok = 1;
            /* (the cheap questions first: of some 1,400 names, few are of
             * this language and begin like the word. Asked last, the test
             * of every letter of every name was most of a key's work) */
            if (r->lang != (pass ? L_C : rl))
                continue;
            rn = (int)strlen(r->name);
            if (!starts_like(r->name, rn, pre, plen))
                continue;
            for (k = 0; k < rn; k++)
                if (!is_word_char(b->lang, (unsigned char)r->name[k]))
                    ok = 0;              /* string::size: not a word to type */
            if (ok)
                add(r->name, rn, rl == L_C || rl == L_CPP ? LIBRARY : 3, r, NULL);
        }
    nl = in_std ? 0 : lang_lists(b->lang, lists);
    for (k = 0; k < nl; k++) {
        const char *t = lists[k];
        while (*t) {
            const char *z;
            while (*t == ' ')
                t++;
            for (z = t; *z && *z != ' '; z++)
                ;
            if (z > t && starts_like(t, (int)(z - t), pre, plen))
                add(t, (int)(z - t), rl == L_C || rl == L_CPP ? KEYWORD : 1, NULL, NULL);
            t = z;
        }
    }
    /* Words that are any case follow the case being typed: PRI gives PRINT. */
    if (lang_nocase(b->lang)) {
        int upper = 1, any = 0;
        for (i = 0; i < plen; i++)
            if (isalpha((unsigned char)pre[i])) {
                any = 1;
                if (!isupper((unsigned char)pre[i]))
                    upper = 0;
            }
        if (any && upper && plen > 1) {
            for (k = 0; k < npool; k++)
                for (i = 0; pool[k].word[i]; i++)
                    pool[k].word[i] = (char)toupper((unsigned char)pool[k].word[i]);
            /* upper-casing can make two the same: keep one */
            qsort(pool, npool, sizeof *pool, word_cmp);
            for (k = 0, i = 1; i < npool; i++)
                if (!strcmp(pool[k].word, pool[i].word)) {
                    pool[k].score += pool[i].score;
                    /* the reference's first entry for it, as add() keeps */
                    if (!pool[k].ref || (pool[i].ref && pool[i].ref < pool[k].ref))
                        pool[k].ref = pool[i].ref;
                } else
                    pool[++k] = pool[i];
            if (npool)
                npool = k + 1;
        }
    }
    sort_prefix = pre;
    sort_plen = plen;
    qsort(pool, npool, sizeof *pool, cand_cmp);
    if (npool < max)
        max = npool;
    memcpy(v, pool, max * sizeof *v);
    return max;
}

/* Comments and strings get no suggestions. */
static int in_text(Buffer *b, int c)
{
    static unsigned char *role;
    static int cap;
    const Line *L = &b->ln[b->cy];
    if (cap < L->len + 1) {
        cap = L->len + 256;
        role = xrealloc(role, cap);
    }
    buf_state(b, b->cy);
    syn_line(b->lang, L->s, L->len, b->hs[b->cy], role);
    return c < L->len && (role[c] == A_COMMENT || role[c] == A_STRING || role[c] == A_ESCAPE);
}

void sug_update(Buffer *b)
{
    static Cand v[64];
    const Line *L = &b->ln[b->cy];
    int s, plen = word_prefix(b, &s), n;
    sug_clear();
    if (!opt_suggest || plen < ((b->lang == L_C || b->lang == L_CPP) ? 3 : 2) || b->sel)
        return;
    if (!isalpha((unsigned char)L->s[s]) && L->s[s] != '_')
        return;
    if (b->cx < L->len && is_word_char(b->lang, (unsigned char)L->s[b->cx]))
        return;                              /* in the middle of a word */
    if (in_text(b, s))
        return;
    n = sug_collect(b, L->s + s, plen, v, 64);
    if (!n)
        return;
    if ((b->lang == L_C || b->lang == L_CPP) &&
        (v[0].score < KEYWORD || strncmp(v[0].word, L->s + s, plen)))
        return;                         /* ordinary words are for Ctrl-Space */
    strcpy(offered, v[0].word);
    strcpy(ghost, offered + plen);
    ghost_ref = v[0].ref;
    gb = b;
    gl = b->cy;
    gc = b->cx;
}

const char *sug_ghost(const Buffer *b, const Ref **ref)
{
    if (gl < 0 || b != gb || b->cy != gl || b->cx != gc || !ghost[0])
        return NULL;
    if (ref)
        *ref = ghost_ref;
    return ghost;
}

int sug_take(Buffer *b)
{
    int s;
    if (wanted == b || !sug_ghost(b, NULL))
        return 0;              /* never accept an ending that was not shown */
    word_prefix(b, &s);
    sug_clear();
    ed_put_word(s, offered);
    return 1;
}

/* ---- the list (Ctrl+Space) ---------------------------------------------- */

void sug_popup(Buffer *b)
{
    static Cand v[200];
    int sel = 0, top = 0;
    sug_headers(b);
    for (;;) {
        const Line *L = &b->ln[b->cy];
        int s, plen = word_prefix(b, &s), n, i, w = 24, h, r, c, row, col, k, lh;
        char t[120];
        if (after_member(b, s)) {
            ed_message(0, "Member type unknown. F12 goes to a definition.");
            return;
        }
        if (plen == 0 && !after_std(b, s)) {
            ed_message(1, "Type the start of a word, then Ctrl-Space lists the ways to finish it.");
            return;
        }
        if (plen && in_text(b, s)) {
            ed_message(1, "No suggestions in a string or a comment.");
            return;
        }
        n = sug_collect(b, L->s + s, plen, v, 200);
        if (n == 0) {
            ed_message(1, "No words begin with %.*s.", plen, L->s + s);
            return;
        }
        if (sel >= n) sel = n - 1;
        lh = n < 10 ? n : 10;
        if (sel < top) top = sel;
        if (sel >= top + lh) top = sel - lh + 1;
        for (i = 0; i < n; i++) {
            int tag = v[i].origin ? (int)strlen(v[i].origin->file) : v[i].ref ? 3 : 0;
            int iw = (int)strlen(v[i].word) + 4 + (tag ? tag + 2 : 0);
            if (iw > w)
                w = iw;
        }
        if (w > SC) w = SC;
        h = lh + 2;
        ed_paint();
        ed_cursor(&row, &col);
        c = col - plen - 1;
        if (c + w > SC)
            c = SC - w;
        if (c < 0)
            c = 0;
        r = row + 1 + h <= SR - 1 ? row + 1 : row - h;
        box(r, c, h, w, attr[A_LIST], 0);
        for (i = 0; i < lh; i++) {
            const Cand *x = &v[top + i];
            int on = top + i == sel;
            const char *tag = x->origin ? x->origin->file : !x->ref ? NULL :
                              x->ref->lang == L_ASM && strchr(x->ref->where, 'h') ? "int" : "ref";
            int colour = attr[on ? A_LISTSEL : A_LIST];
            fill(r + 1 + i, c + 1, 1, w - 2, ' ', colour);
            text(r + 1 + i, c + 2, x->word, colour, w - 4);
            if (tag)
                text(r + 1 + i, c + w - 2 - (int)strlen(tag), tag, colour, (int)strlen(tag));
        }
        if (n > lh) {
            snprintf(t, sizeof t, " %d/%d ", sel + 1, n);
            text(r + h - 1, c + w - 1 - (int)strlen(t), t, attr[A_LIST], -1);
        }
        shadow(r, c, h, w);
        /* the selected word's entry, on the status line */
        fill(SR - 1, 0, 1, SC, ' ', attr[A_STATUS]);
        if (v[sel].origin)
            snprintf(t, sizeof t, " %s", v[sel].origin->signature);
        else if (v[sel].ref)
            snprintf(t, sizeof t, " %s   %s", v[sel].ref->sig, v[sel].ref->where);
        else
            snprintf(t, sizeof t, " Enter or Tab: %s    Esc: none", v[sel].word);
        text(SR - 1, 0, t, attr[A_STATUS], SC);
        show(row, col, 1);
        k = plat_key();
        switch (k) {
        case DK_UP: if (sel > 0) sel--; break;
        case DK_DOWN: if (sel < n - 1) sel++; break;
        case DK_PGUP: sel -= lh; if (sel < 0) sel = 0; break;
        case DK_PGDN: sel += lh; if (sel > n - 1) sel = n - 1; break;
        case DK_HOME: sel = 0; break;
        case DK_END: sel = n - 1; break;
        case DK_ENTER: case DK_TAB:
            ed_put_word(s, v[sel].word);
            return;
        case DK_ESC:
            return;
        case KM_CTRL | DK_F1:
            if (v[sel].ref)
                help_entry(v[sel].ref);
            break;
        case DK_MOUSE:
            if (mouse.event == M_PRESS) {
                int at = mouse.row - r - 1;
                if (at >= 0 && at < lh && mouse.col > c && mouse.col < c + w - 1) {
                    ed_put_word(s, v[top + at].word);
                    return;
                }
                return;
            }
            break;
        default:
            /* typing goes on: the list follows it; anything else closes it */
            ed_key(k);
            if (!(k == DK_BACKSPACE || (k < 256 && is_word_char(b->lang, k))))
                return;
            sel = top = 0;
            break;
        }
    }
}
