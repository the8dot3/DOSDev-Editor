/* Part of DL, the DOSDev Learner. zlib licence: see LICENSE.
 *
 * DL, the DOSDev Learner: the part that reads. DL.H says what each call
 * does; this file is how.
 *
 * The plan of the file:
 *   1. small tools: memory, a string that grows, the DOS character set
 *   2. reading: the document's lines, its title, its steps
 *   3. words in a sentence: **strong**, *soft*, `code`, [links](...)
 *   4. wrapping a sentence to a width
 *   5. the blocks: paragraphs, lists, notes, tables, code panels
 *   6. laying out one step
 *   7. the reader's place
 *   8. the shelf
 *   9. the reader: the list, the document, and what each key does
 *
 * The document is kept as its lines of text, and a step is laid out
 * from them each time it is asked for. Nothing is worked out ahead and
 * stored, because the width can change at any moment (a panel dragged
 * wider, a flip to the full screen), and a step is a screen or two of
 * text: laying it out again takes no time worth saving.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>      /* getcwd */
#include <ctype.h>
#include "DL.H"

/* ---- 1. Small tools ------------------------------------------------- */

/* A run of characters with a style for each, that grows as it is
 * added to. `bad` is set when memory ran out, and stays set, so the
 * code that adds to it need not check after every character. */
typedef struct {
    unsigned char *ch, *st;
    int n, cap, bad;
} Str;

static void str_put(Str *s, int ch, int st)
{
    if (s->bad)
        return;
    if (s->n == s->cap) {
        int cap = s->cap ? s->cap * 2 : 128;
        unsigned char *a = realloc(s->ch, cap), *b;

        if (a)
            s->ch = a;
        b = a ? realloc(s->st, cap) : NULL;
        if (!b) {
            s->bad = 1;
            return;
        }
        s->st = b;
        s->cap = cap;
    }
    s->ch[s->n] = (unsigned char)ch;
    s->st[s->n] = (unsigned char)st;
    s->n++;
}

static void str_free(Str *s)
{
    free(s->ch);
    free(s->st);
    memset(s, 0, sizeof *s);
}

/* A document is written in UTF-8, the way text is kept today. DOS shows
 * code page 437, one byte for each character. This table is the
 * characters a lesson is likely to use that are not plain ASCII: the
 * signs of mathematics, the line-drawing characters of diagrams, and
 * the curly quotes and long dashes a writing program puts in. */
static const struct { unsigned short uni; unsigned char dos; } cp437[] = {
    {0x00A0, ' '}, {0x00B0, 0xF8}, {0x00B1, 0xF1}, {0x00B2, 0xFD},
    {0x00B5, 0xE6}, {0x00B7, 0xFA}, {0x00BC, 0xAC}, {0x00BD, 0xAB},
    {0x00D7, 'x'}, {0x00F7, 0xF6},
    {0x0393, 0xE2}, {0x0398, 0xE9}, {0x03A3, 0xE4}, {0x03A6, 0xE8},
    {0x03A9, 0xEA}, {0x03B1, 0xE0}, {0x03B2, 0xE1}, {0x03B4, 0xEB},
    {0x03B5, 0xEE}, {0x03B8, 0xE9}, {0x03C0, 0xE3}, {0x03C3, 0xE5},
    {0x03C4, 0xE7}, {0x03C6, 0xED},
    {0x2013, '-'}, {0x2014, '-'}, {0x2018, '\''}, {0x2019, '\''},
    {0x201C, '"'}, {0x201D, '"'}, {0x2022, 0xF9}, {0x2026, '.'},
    {0x2190, 0x1B}, {0x2191, 0x18}, {0x2192, 0x1A}, {0x2193, 0x19},
    {0x2219, 0xF9}, {0x221A, 0xFB}, {0x221E, 0xEC}, {0x2229, 0xEF},
    {0x2248, 0xF7}, {0x2261, 0xF0}, {0x2264, 0xF3}, {0x2265, 0xF2},
    {0x2500, 0xC4}, {0x2502, 0xB3}, {0x250C, 0xDA}, {0x2510, 0xBF},
    {0x2514, 0xC0}, {0x2518, 0xD9}, {0x251C, 0xC3}, {0x2524, 0xB4},
    {0x252C, 0xC2}, {0x2534, 0xC1}, {0x253C, 0xC5}, {0x2550, 0xCD},
    {0x2551, 0xBA}, {0x2554, 0xC9}, {0x2557, 0xBB}, {0x255A, 0xC8},
    {0x255D, 0xBC}, {0x2580, 0xDF}, {0x2584, 0xDC}, {0x2588, 0xDB},
    {0x2591, 0xB0}, {0x2592, 0xB1}, {0x2593, 0xB2}, {0x25A0, 0xFE},
    {0x25BA, 0x10}, {0x25C4, 0x11}, {0x25CF, 0x07}, {0x25CB, 0x09},
};

/* Reads one character of UTF-8 from s (n bytes are left) into *uni, and
 * returns how many bytes it took. A byte that is not good UTF-8 is
 * taken as itself, so a file already in the DOS character set shows as
 * it is. */
static int utf8_get(const unsigned char *s, long n, unsigned *uni)
{
    int more = 0, i;
    unsigned u = s[0];

    if (u >= 0xC2 && u < 0xE0) {
        more = 1;
        u &= 0x1F;
    } else if (u >= 0xE0 && u < 0xF0) {
        more = 2;
        u &= 0x0F;
    } else if (u >= 0xF0 && u < 0xF5) {
        more = 3;
        u &= 0x07;
    }
    if (more >= n)
        more = 0;
    for (i = 1; i <= more; i++)
        if ((s[i] & 0xC0) != 0x80)
            more = 0;
    if (!more) {
        *uni = s[0];
        return 1;
    }
    for (i = 1; i <= more; i++)
        u = (u << 6) | (s[i] & 0x3F);
    /* Above 127 a single byte means "already DOS": mark what was
     * decoded so that it can't be mistaken for one. */
    *uni = u | 0x80000000u;
    return more + 1;
}

static int to_dos(unsigned uni)
{
    unsigned i;

    if (!(uni & 0x80000000u))
        return (int)uni;        /* ASCII, or a DOS byte as it stands */
    uni &= 0x7FFFFFFFu;
    for (i = 0; i < sizeof cp437 / sizeof cp437[0]; i++)
        if (cp437[i].uni == uni)
            return cp437[i].dos;
    return '?';
}

/* ---- 2. Reading ----------------------------------------------------- */

typedef struct {
    int kind;
    char *title;
    int from, to;       /* its lines: from .. to - 1 */
} Step;

struct DL_Doc {
    char *text;         /* the whole document; each line ended by a 0 */
    char **line;        /* where each line starts */
    int lines;
    char *title;
    Step *step;
    int steps;
    int plain;          /* plain text, not Markdown */

    /* The last layout. All its characters are in two long arrays, and
     * each line says where its own begin, so a layout is freed (and its
     * memory used again) in one go. */
    Str out;
    struct Row { int at, len, row, more; } *row;
    int rows, row_cap;
    DL_Line cur;        /* the line handed out by dl_line */
    int bad;            /* the layout ran out of memory */
};

static const char *const kind_names[] = { "", "Idea", "Build", "Check", "Try" };

const char *dl_kind_name(int kind)
{
    return kind >= DL_IDEA && kind <= DL_TRY ? kind_names[kind] : "";
}

/* A heading's words, as a C string in the DOS character set: without
 * the marks of strong and soft, which a title bar could not show. */
static char *plain_copy(const char *s)
{
    long n = (long)strlen(s), i = 0;
    char *t = malloc(n + 1);
    int k = 0;

    if (!t)
        return NULL;
    while (i < n) {
        unsigned u;

        if (s[i] == '*' || s[i] == '`') {
            i++;
            continue;
        }
        i += utf8_get((const unsigned char *)s + i, n - i, &u);
        t[k++] = (char)to_dos(u);
    }
    while (k > 0 && t[k - 1] == ' ')
        k--;
    t[k] = 0;
    return t;
}

/* Is this line the start or end of a code panel (three backquotes)? */
static int is_fence(const char *s)
{
    while (*s == ' ')
        s++;
    return s[0] == '`' && s[1] == '`' && s[2] == '`';
}

/* "Idea: What a line is" gives DL_IDEA and moves *s past the colon. */
static int take_kind(const char **s)
{
    int k;

    for (k = DL_IDEA; k <= DL_TRY; k++) {
        size_t n = strlen(kind_names[k]), i;

        for (i = 0; i < n; i++)
            if (tolower((unsigned char)(*s)[i]) != tolower((unsigned char)kind_names[k][i]))
                break;
        if (i == n && (*s)[n] == ':') {
            *s += n + 1;
            while (**s == ' ')
                (*s)++;
            return k;
        }
    }
    return DL_PLAIN;
}

static int add_step(DL_Doc *d, int kind, const char *title, int from)
{
    Step *s = realloc(d->step, (d->steps + 1) * sizeof *s);

    if (!s)
        return -1;
    d->step = s;
    s += d->steps;
    s->kind = kind;
    s->title = plain_copy(title);
    s->from = s->to = from;
    if (!s->title)
        return -1;
    d->steps++;
    return 0;
}

/* Is s a line of only `ch`, three or more: the line under a heading? */
static int is_underline(const char *s, int ch)
{
    int n = 0;

    while (s[n] == ch)
        n++;
    return n >= 3 && s[n + strspn(s + n, " \t")] == 0;
}

/* Could s be a heading's words, with a line under it? Not a blank
 * line, and not one that already starts something else. */
static int is_heading_text(const char *s)
{
    return s[0] && !strchr(" \t#|>-=`", s[0]);
}

DL_Doc *dl_parse(const char *text, long n, int plain)
{
    DL_Doc *d = calloc(1, sizeof *d);
    long i;
    int k, fenced = 0;

    if (!d || n < 0)
        goto fail;
    d->plain = plain;
    d->text = malloc(n + 1);
    if (!d->text)
        goto fail;
    memcpy(d->text, text, n);
    d->text[n] = 0;

    /* Cut the text into lines where it stands: each line end becomes a
     * 0, and line[] points at the starts. DOS files end lines with two
     * characters (13, 10), others with one; both are taken. */
    d->lines = 1;
    for (i = 0; i < n; i++)
        if (d->text[i] == '\n')
            d->lines++;
    d->line = malloc(d->lines * sizeof *d->line);
    if (!d->line)
        goto fail;
    d->line[0] = d->text;
    for (i = 0, k = 1; i < n; i++) {
        if (d->text[i] == 0)
            d->text[i] = ' ';       /* a stray 0 would end a line early */
        if (d->text[i] == '\n') {
            d->text[i] = 0;
            if (i > 0 && d->text[i - 1] == '\r')
                d->text[i - 1] = 0;
            d->line[k++] = d->text + i + 1;
        }
    }

    /* The steps. What comes before the first "## " is a step of its own
     * when it says anything, so a manual's opening words are not lost.
     * A "## " inside a code panel is code, not a heading. */
    if (add_step(d, DL_PLAIN, "", 0))
        goto fail;
    for (k = 0; k < d->lines; k++) {
        const char *s = d->line[k];

        if (!plain && is_fence(s)) {
            fenced = !fenced;
        } else if (!fenced && k + 1 < d->lines && is_heading_text(s) && is_underline(d->line[k + 1], '=')
                   && !d->title && d->steps == 1) {
            /* Words with a line of = under them: the title. */
            d->title = plain_copy(s);
            if (!d->title)
                goto fail;
            d->step[0].from = ++k + 1;
        } else if (!fenced && k + 1 < d->lines && is_heading_text(s) && is_underline(d->line[k + 1], '-')) {
            /* ... of - under them: a step. */
            const char *t = s;
            int kind = take_kind(&t);

            d->step[d->steps - 1].to = k;
            if (add_step(d, kind, t, k + 2))
                goto fail;
            k++;
        } else if (plain) {
            /* (plain text has no other headings) */
        } else if (!fenced && s[0] == '#' && s[1] == ' ' && !d->title && d->steps == 1) {
            d->title = plain_copy(s + 2);
            if (!d->title)
                goto fail;
            d->step[0].from = k + 1;
        } else if (!fenced && s[0] == '#' && s[1] == '#' && s[2] == ' ') {
            int kind;

            s += 3;
            kind = take_kind(&s);
            d->step[d->steps - 1].to = k;
            if (add_step(d, kind, s, k + 1))
                goto fail;
        }
    }
    d->step[d->steps - 1].to = d->lines;

    /* An opening step with nothing but blank lines is dropped, unless
     * it is the only one. */
    if (d->steps > 1) {
        int blank = 1;

        for (k = d->step[0].from; k < d->step[0].to && blank; k++)
            blank = d->line[k][strspn(d->line[k], " \t")] == 0;
        if (blank) {
            free(d->step[0].title);
            memmove(d->step, d->step + 1, --d->steps * sizeof *d->step);
        }
    }
    if (!d->title && !(d->title = plain_copy("")))
        goto fail;
    return d;
fail:
    dl_free(d);
    return NULL;
}

DL_Doc *dl_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *buf = NULL;
    long n = 0, cap = 0;
    DL_Doc *d = NULL;

    if (!f)
        return NULL;
    /* Read to the end in pieces: the file's size is not asked for,
     * since DOS and Linux answer that in different ways. */
    for (;;) {
        size_t got;

        if (n == cap) {
            char *b = realloc(buf, cap = cap ? cap * 2 : 8192);

            if (!b)
                goto done;
            buf = b;
        }
        got = fread(buf + n, 1, cap - n, f);
        if (got == 0)
            break;
        n += (long)got;
    }
    if (!ferror(f)) {
        /* Markdown by its name: .MD, in either case. */
        size_t len = strlen(path);
        int md = len >= 3 && path[len - 3] == '.' && tolower((unsigned char)path[len - 2]) == 'm'
                 && tolower((unsigned char)path[len - 1]) == 'd';

        d = dl_parse(buf ? buf : "", n, !md);
    }
done:
    fclose(f);
    free(buf);
    return d;
}

void dl_free(DL_Doc *d)
{
    int i;

    if (!d)
        return;
    for (i = 0; i < d->steps; i++)
        free(d->step[i].title);
    free(d->step);
    free(d->title);
    free(d->line);
    free(d->text);
    str_free(&d->out);
    free(d->row);
    free(d);
}

const char *dl_title(const DL_Doc *d)
{
    return d->title;
}

int dl_steps(const DL_Doc *d)
{
    return d->steps;
}

int dl_step_kind(const DL_Doc *d, int step)
{
    return step >= 0 && step < d->steps ? d->step[step].kind : DL_PLAIN;
}

const char *dl_step_title(const DL_Doc *d, int step)
{
    return step >= 0 && step < d->steps ? d->step[step].title : "";
}

/* ---- 3. Words in a sentence ----------------------------------------- */

/* Adds the sentence s (n bytes) to out, turning its marks into styles.
 * `base` is the style of its ordinary words.
 *
 * The marks are found by walking along the sentence once with three
 * switches (code, strong, soft), each flipped by its mark. A star with
 * a space after it does not open anything, so "2 * 3" stays as it is. */
static void sentence(Str *out, const char *s, long n, int base)
{
    int code = 0, strong = 0, soft = 0;
    long i = 0;

    while (i < n) {
        int st = code ? DL_CODE : strong ? DL_STRONG : soft ? DL_SOFT : base;
        unsigned u;

        if (s[i] == '`') {
            code = !code;
            i++;
        } else if (code) {
            i += utf8_get((const unsigned char *)s + i, n - i, &u);
            str_put(out, to_dos(u), DL_CODE);
        } else if (s[i] == '\\' && i + 1 < n && ispunct((unsigned char)s[i + 1])) {
            str_put(out, s[i + 1], st);
            i += 2;
        } else if (s[i] == '*' && i + 1 < n && s[i + 1] == '*') {
            strong = !strong;
            i += 2;
        } else if (s[i] == '*' && (soft || (i + 1 < n && s[i + 1] != ' '))) {
            soft = !soft;
            i++;
        } else if (s[i] == '[') {
            /* [words](where): only the words are shown. There is no
             * web inside DOS to follow a link into. */
            long close = i + 1, end;

            while (close < n && s[close] != ']')
                close++;
            end = close + 1;
            if (end < n && s[end] == '(') {
                while (end < n && s[end] != ')')
                    end++;
            } else {
                end = n;
            }
            if (end < n) {
                sentence(out, s + i + 1, close - i - 1, st);
                i = end + 1;
            } else {
                str_put(out, '[', st);
                i++;
            }
        } else {
            i += utf8_get((const unsigned char *)s + i, n - i, &u);
            u = (unsigned)to_dos(u);
            str_put(out, u == '\t' ? ' ' : (int)u, st);
        }
    }
}

/* ---- 4. Wrapping ---------------------------------------------------- */

/* Ends the line being built: everything in d->out from `at` on. */
static void row_end(DL_Doc *d, int at, int row, int more)
{
    if (d->rows == d->row_cap) {
        int cap = d->row_cap ? d->row_cap * 2 : 64;
        struct Row *r = realloc(d->row, cap * sizeof *r);

        if (!r) {
            d->bad = 1;
            return;
        }
        d->row = r;
        d->row_cap = cap;
    }
    d->row[d->rows].at = at;
    d->row[d->rows].len = d->out.n - at;
    d->row[d->rows].row = row;
    d->row[d->rows].more = more;
    d->rows++;
}

static void blank_row(DL_Doc *d)
{
    /* Never two blank rows together, and none at the very top. */
    if (d->rows > 0 && d->row[d->rows - 1].len > 0)
        row_end(d, d->out.n, DL_ROW_TEXT, 0);
}

static void pad(DL_Doc *d, int n, int st)
{
    while (n-- > 0)
        str_put(&d->out, ' ', st);
}

/* Wraps the sentence in s to `width`, as rows of d. The first row
 * starts with `lead` (a list's "- ", say, n_lead characters), and the
 * rows after it are indented by as much, so the words line up:
 *
 *     - a list item that is
 *       long enough to wrap
 *
 * It goes word by word: a word that still fits is added to the row, one
 * that doesn't starts the next row. A single word longer than a whole
 * row is cut where the row ends, as nothing better can be done. */
static void wrap(DL_Doc *d, const Str *s, int width, const char *lead, int n_lead, int lead_st)
{
    int room = width - n_lead, i = 0, at, used = 0, first = 1;

    if (room < 8) {             /* no room to indent: don't */
        n_lead = 0;
        room = width;
    }
    at = d->out.n;
    for (;;) {
        int w, k;

        while (i < s->n && s->ch[i] == ' ')
            i++;
        if (i >= s->n)
            break;
        for (w = i; w < s->n && s->ch[w] != ' '; w++)
            ;
        w -= i;                 /* the word's length */
        if (used > 0 && used + 1 + w > room) {
            row_end(d, at, DL_ROW_TEXT, 0);
            at = d->out.n;
            used = 0;
        }
        if (used == 0) {
            if (first && n_lead)
                for (k = 0; k < n_lead; k++)
                    str_put(&d->out, lead[k], lead_st);
            else
                pad(d, n_lead, DL_TEXT);
            first = 0;
        } else {
            /* The space between two words takes the style of the word
             * before it when both are alike, so `two words` of code
             * show as one piece. */
            str_put(&d->out, ' ', s->st[i - 1] == s->st[i] ? s->st[i] : DL_TEXT);
            used++;
        }
        for (k = 0; k < w; k++) {
            if (used == room) {
                row_end(d, at, DL_ROW_TEXT, 0);
                at = d->out.n;
                pad(d, n_lead, DL_TEXT);
                used = 0;
            }
            str_put(&d->out, s->ch[i + k], s->st[i + k]);
            used++;
        }
        i += w;
    }
    if (used > 0 || first) {
        if (first && n_lead)
            for (i = 0; i < n_lead; i++)
                str_put(&d->out, lead[i], lead_st);
        row_end(d, at, DL_ROW_TEXT, 0);
    }
}

/* ---- 5. The blocks -------------------------------------------------- */

/* What a line starts: found by its first characters. */
enum { B_BLANK, B_TEXT, B_FENCE, B_HEAD, B_ITEM, B_NOTE, B_TABLE, B_RULE };

/* For a list item, *skip is set to where its words start and *lead
 * to how many characters its mark takes ("- " is 2, "12. " is 4). */
static int block_kind(const char *s, int *skip, int *lead)
{
    int i = 0, j;

    while (s[i] == ' ' || s[i] == '\t')
        i++;
    *skip = i;
    *lead = 0;
    if (!s[i])
        return B_BLANK;
    if (is_fence(s))
        return B_FENCE;
    if (s[i] == '#') {
        for (j = i; s[j] == '#'; j++)
            ;
        if (s[j] == ' ') {
            *skip = j + 1;
            return B_HEAD;
        }
    }
    if (s[i] == '|')
        return B_TABLE;
    if (s[i] == '>') {
        *skip = i + (s[i + 1] == ' ' ? 2 : 1);
        return B_NOTE;
    }
    if (s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '-' && s[i + 3 + strspn(s + i + 3, "- ")] == 0)
        return B_RULE;
    if ((s[i] == '-' || s[i] == '*') && s[i + 1] == ' ') {
        *skip = i + 2;
        *lead = 2;
        return B_ITEM;
    }
    for (j = i; isdigit((unsigned char)s[j]); j++)
        ;
    if (j > i && j - i < 4 && s[j] == '.' && s[j + 1] == ' ') {
        *skip = j + 2;
        *lead = j + 2 - i;
        return B_ITEM;
    }
    return B_TEXT;
}

/* A paragraph, a list item or a note may run over several lines of the
 * file. This gathers them into one sentence, from line k on, and
 * returns the line after the last one taken. A line is part of it
 * until a blank line or the start of another block. */
/* (`skip` is where the first line's words start, past its mark.) */
static int gather(DL_Doc *d, int k, int to, int skip, Str *s, int base)
{
    int first = 1;

    while (k < to) {
        int sk, lead, kind = block_kind(d->line[k], &sk, &lead);

        /* A note's every line starts with its mark; other blocks
         * carry on only with plain lines. */
        if (!first && kind != B_TEXT && !(kind == B_NOTE && base == DL_NOTE))
            break;
        if (!first)
            str_put(s, ' ', base);
        sentence(s, d->line[k] + (first ? skip : sk), (long)strlen(d->line[k] + (first ? skip : sk)), base);
        first = 0;
        k++;
    }
    return k;
}

/* The words of a code panel's first line: "c file=DRAW.C change".
 * Fills name with the file's name (or "") and says whether it is a
 * change, and whether it is what a program prints. */
static void fence_words(const char *s, char *name, int size, int *change, int *output)
{
    name[0] = 0;
    *change = *output = 0;
    while (*s == ' ' || *s == '`')
        s++;
    while (*s) {
        int n = (int)strcspn(s, " \t");

        if (n > 5 && !strncmp(s, "file=", 5)) {
            if (n - 5 < size) {
                memcpy(name, s + 5, n - 5);
                name[n - 5] = 0;
            }
        } else if (n == 6 && !strncmp(s, "change", 6)) {
            *change = 1;
        } else if ((n == 4 && !strncmp(s, "text", 4)) || (n == 6 && !strncmp(s, "output", 6))) {
            *output = 1;
        }
        s += n;
        while (*s == ' ' || *s == '\t')
            s++;
    }
}

/* A code panel, from its opening line k. Returns the line after its
 * closing one.
 *
 * Code is never wrapped at a word, since that would change what it
 * says to someone copying it. A line too long for the panel carries on
 * in the next row, and that row is marked (`more`), for the program to
 * show that it is the same line.
 *
 * In a change, the first character of each line says what to do with
 * it, and it is kept as the row's first character, with a space after:
 * "+ int dx;" reads the same in the document and on the screen. */
/* The longest line of code laid out; what is past it is not shown. */
#define CODE_MOST 400

static int code_panel(DL_Doc *d, int k, int to, int width)
{
    char name[64];
    int change, output, row, at;

    fence_words(d->line[k], name, sizeof name, &change, &output);
    row = output ? DL_ROW_OUTPUT : DL_ROW_CODE;
    blank_row(d);
    if (name[0]) {
        const char *p;

        at = d->out.n;
        for (p = name; *p && d->out.n - at < width; p++)
            str_put(&d->out, *p, DL_HEAD);
        row_end(d, at, DL_ROW_FILE, 0);
    }
    for (k++; k < to && !is_fence(d->line[k]); k++) {
        const char *s = d->line[k];
        long n = (long)strlen(s), i = 0;
        int st = DL_CODE, lead = 0, len = 0, from = 0, hang, room;
        unsigned char buf[CODE_MOST];

        if (change) {
            int mark = s[0] == '+' || s[0] == '-' ? s[0] : ' ';

            st = mark == '+' ? DL_ADD : mark == '-' ? DL_DEL : DL_CODE;
            buf[len++] = (unsigned char)mark;
            buf[len++] = ' ';
            lead = 2;
            if (n > 0)
                i = 1;
            if (i < n && s[i] == ' ')
                i++;
        }
        /* The line as it will show: DOS characters, tabs as spaces. */
        while (i < n && len < CODE_MOST) {
            unsigned u;
            int ch, reps = 1;

            i += utf8_get((const unsigned char *)s + i, n - i, &u);
            ch = to_dos(u);
            if (ch == '\t') {       /* a tab goes to the next fourth column */
                ch = ' ';
                reps = 4 - (len - lead) % 4;
            }
            while (reps-- > 0 && len < CODE_MOST)
                buf[len++] = (unsigned char)ch;
        }
        /* A line too long for the panel is carried on, and where it is
         * cut matters: code cut in the middle of a name reads as two
         * names. So it is cut after the last space that fits (after
         * the last comma or bracket if there is no space), and the
         * rows that carry it on start four columns further in than
         * the line itself does, so they can't be taken for lines of
         * their own. Only a single word longer than a row is cut
         * where the row ends. */
        for (hang = lead; hang < len && buf[hang] == ' '; hang++)
            ;
        hang += 4;
        if (hang > width / 2)
            hang = lead;
        room = width;
        from = 0;
        do {
            int take = len - from, j;

            at = d->out.n;
            if (from > 0) {
                for (j = 0; j < lead; j++)
                    str_put(&d->out, ' ', st);
                pad(d, hang - lead, st);
            }
            if (take > room) {
                int cut = 0, least = from == 0 ? hang : 0;

                for (j = room; j > least && !cut; j--)
                    if (buf[from + j - 1] == ' ')
                        cut = j;
                for (j = room; j > least && !cut; j--)
                    if (strchr(",(;", buf[from + j - 1]))
                        cut = j;
                take = cut ? cut : room;
            }
            for (j = 0; j < take; j++)
                str_put(&d->out, buf[from + j], st);
            row_end(d, at, row, from > 0);
            from += take;
            while (from < len && buf[from] == ' ')
                from++;
            room = width - hang;
        } while (from < len);
    }
    blank_row(d);
    return k < to ? k + 1 : k;
}

/* Cuts a table's line into its cells, each laid out as a sentence.
 * Returns how many; cell[] must have room for `most`. */
static int table_cells(const char *s, Str *cell, int most, int base)
{
    int n = 0;

    while (*s == ' ')
        s++;
    if (*s == '|')
        s++;
    for (;;) {
        const char *e;
        long len;

        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s || n == most)
            break;              /* the end, or only spaces after the last | */
        for (e = s; *e && *e != '|'; e++)
            if (*e == '\\' && e[1])
                e++;
        len = (long)(e - s);
        while (len > 0 && s[len - 1] == ' ')
            len--;
        sentence(&cell[n++], s, len, base);
        s = *e ? e + 1 : e;
    }
    return n;
}

/* Is this the line under a table's top row: only -, : and | ? */
static int is_table_rule(const char *s)
{
    return s[strspn(s, " |:-")] == 0 && strchr(s, '-') != NULL;
}

#define COLS 8

/* A table, from line k. Returns the line after it.
 *
 * A table is the one thing that can't simply be wrapped, so there are
 * three ways to show it, and the widest that fits is used:
 *
 *   1. every column at its natural width, when the whole table fits;
 *   2. the last column wrapped, the others at their natural width.
 *      Most tables in a manual are "a key | what it does", and the
 *      last column is the one with sentences in it;
 *   3. in a narrow panel, each row as a small list: its first cell,
 *      and the others under it, indented.
 */
static int table(DL_Doc *d, int k, int to, int width)
{
    int from = k, end, cols = 0, wide[COLS] = {0}, c, r, total = 0, mode, last_w = 0;
    int sk, lead;

    for (end = k; end < to && block_kind(d->line[end], &sk, &lead) == B_TABLE; end++)
        ;
    /* First pass: how wide is each column? */
    for (r = from; r < end; r++) {
        Str cell[COLS];
        int n;

        if (is_table_rule(d->line[r]))
            continue;
        memset(cell, 0, sizeof cell);
        n = table_cells(d->line[r], cell, COLS, DL_TEXT);
        if (n > cols)
            cols = n;
        for (c = 0; c < n; c++) {
            if (cell[c].n > wide[c])
                wide[c] = cell[c].n;
            if (cell[c].bad)
                d->bad = 1;
            str_free(&cell[c]);
        }
    }
    for (c = 0; c < cols; c++)
        total += wide[c] + (c ? 2 : 0);
    if (total <= width) {
        mode = 1;
    } else {
        last_w = width - (total - wide[cols - 1]);
        mode = cols > 1 && last_w >= 16 ? 2 : 3;
    }

    blank_row(d);
    for (r = from; r < end; r++) {
        Str cell[COLS];
        int n, top = r == from && r + 1 < end && is_table_rule(d->line[r + 1]);
        int base = top ? DL_HEAD : DL_TEXT, at;

        if (is_table_rule(d->line[r]))
            continue;
        memset(cell, 0, sizeof cell);
        n = table_cells(d->line[r], cell, COLS, base);
        if (mode == 3) {
            /* The top row names the columns; in a list there are no
             * columns to name, so it is left out. */
            if (!top) {
                for (c = 0; c < n; c++) {
                    int i;

                    if (c == 0)
                        for (i = 0; i < cell[c].n; i++)
                            if (cell[c].st[i] == DL_TEXT)
                                cell[c].st[i] = DL_STRONG;
                    if (cell[c].n)
                        wrap(d, &cell[c], width, "  ", c ? 2 : 0, DL_TEXT);
                }
                blank_row(d);
            }
        } else {
            int left = 0, row0 = d->rows;

            /* The columns before the last, each padded to its width. */
            at = d->out.n;
            for (c = 0; c < cols - 1; c++) {
                int i;

                for (i = 0; c < n && i < cell[c].n; i++)
                    str_put(&d->out, cell[c].ch[i], cell[c].st[i]);
                pad(d, wide[c] + 2 - (c < n ? cell[c].n : 0), DL_TEXT);
            }
            left = d->out.n - at;
            if (mode == 1 || cols - 1 >= n) {
                int i;

                for (i = 0; cols - 1 < n && i < cell[cols - 1].n; i++)
                    str_put(&d->out, cell[cols - 1].ch[i], cell[cols - 1].st[i]);
                row_end(d, at, DL_ROW_TEXT, 0);
            } else {
                /* Wrap the last cell with an indent as wide as the
                 * other columns, which leaves that much room, as
                 * spaces, at the start of every row. Then the other
                 * cells, already laid out, go into the first row's
                 * room. They are copied aside first, because wrap()
                 * writes where they are now. */
                unsigned char keep_ch[160], keep_st[160];
                char spaces[160];

                if (left > (int)sizeof spaces)
                    left = sizeof spaces;
                if (!d->out.bad) {
                    memcpy(keep_ch, d->out.ch + at, left);
                    memcpy(keep_st, d->out.st + at, left);
                }
                d->out.n = at;
                memset(spaces, ' ', left);
                wrap(d, &cell[cols - 1], width, spaces, left, DL_TEXT);
                if (!d->out.bad && d->rows > row0 && d->row[row0].len >= left) {
                    memcpy(d->out.ch + d->row[row0].at, keep_ch, left);
                    memcpy(d->out.st + d->row[row0].at, keep_st, left);
                }
            }
            if (top) {
                /* A line under the top row, as wide as the table. */
                int w = mode == 1 ? total : width, i;

                at = d->out.n;
                for (i = 0; i < w; i++)
                    str_put(&d->out, 0xC4, DL_RULE);
                row_end(d, at, DL_ROW_TEXT, 0);
            }
        }
        for (c = 0; c < n; c++) {
            if (cell[c].bad)
                d->bad = 1;
            str_free(&cell[c]);
        }
    }
    blank_row(d);
    return end;
}

/* ---- 6. Laying out one step ----------------------------------------- */

/* Adds s to out as it is: no marks are looked for. */
static void verbatim(Str *out, const char *s)
{
    long n = (long)strlen(s), i = 0;

    while (i < n) {
        unsigned u;

        i += utf8_get((const unsigned char *)s + i, n - i, &u);
        u = (unsigned)to_dos(u);
        str_put(out, u == '\t' ? ' ' : (int)u, DL_TEXT);
    }
}

/* Plain text, lines k .. to - 1.
 *
 * A manual in plain text was wrapped by its writer, at 72 columns or
 * so, and a reader narrower than that must wrap it again. Which lines
 * may be joined? Those that start at the left edge are sentences of a
 * paragraph: they are joined and wrapped. A line set in from the edge
 * is part of something laid out by hand, a table of keys or an
 * example: it stays a line of its own, and if it is too long, what
 * runs over is set in as far as the line itself, and two more. */
static void plain_text(DL_Doc *d, int k, int to, int width)
{
    while (k < to) {
        const char *s = d->line[k];
        int in = (int)strspn(s, " \t");
        Str str;

        memset(&str, 0, sizeof str);
        if (!s[in]) {
            blank_row(d);
            k++;
            continue;
        }
        if (in == 0) {
            int first = 1;

            /* A paragraph: up to a blank line, a line set in, or a
             * line that starts a list item. */
            while (k < to && d->line[k][0] && !strchr(" \t", d->line[k][0])
                   && (first || !((d->line[k][0] == '-' || d->line[k][0] == '*') && d->line[k][1] == ' '))) {
                if (!first)
                    str_put(&str, ' ', DL_TEXT);
                verbatim(&str, d->line[k++]);
                first = 0;
            }
            if (str.n >= 2 && (str.ch[0] == '-' || str.ch[0] == '*') && str.ch[1] == ' ') {
                Str item = str;

                item.ch += 2;
                item.st += 2;
                item.n -= 2;
                wrap(d, &item, width, "\xF9 ", 2, DL_TEXT);
            } else {
                wrap(d, &str, width, "", 0, DL_TEXT);
            }
        } else if (k + 1 < to && d->line[k + 1][0] && !strchr(" \t-*", d->line[k + 1][0]) && !strstr(s + in, "  ")) {
            /* A paragraph whose first line is set in, as in a book:
             * the lines after it start at the edge. One paragraph. */
            verbatim(&str, s + in);
            for (k++; k < to && d->line[k][0] && !strchr(" \t", d->line[k][0]); k++) {
                str_put(&str, ' ', DL_TEXT);
                verbatim(&str, d->line[k]);
            }
            wrap(d, &str, width, "  ", in < 2 ? in : 2, DL_TEXT);
        } else {
            /* A line laid out by hand. Most are a row of a table with
             * no lines drawn: a name, a gap of two spaces or more, and
             * what it is, which may carry on in the lines below, set
             * in as far as the gap's end:
             *
             *   Ctrl-B   To the bracket that pairs with the one at the
             *            cursor.
             *
             * `col` is where the second part starts, 0 when the line
             * has no gap. */
            const char *gap = strstr(s + in, "  ");
            int col = 0, at = d->out.n, row0 = d->rows, i;
            Str name;

            memset(&name, 0, sizeof name);
            if (gap && gap[strspn(gap, " ")])
                col = (int)(gap - s) + (int)strspn(gap, " ");
            if (col) {
                char *copy = malloc(gap - (s + in) + 1);

                if (copy) {
                    memcpy(copy, s + in, gap - (s + in));
                    copy[gap - (s + in)] = 0;
                    verbatim(&name, copy);
                    free(copy);
                } else {
                    name.bad = 1;
                }
                verbatim(&str, s + col);
            } else {
                verbatim(&str, s + in);
            }
            /* The lines below that carry it on: set in to the second
             * part, or (with no gap) as far as this line. */
            for (k++; k < to; k++) {
                const char *t = d->line[k];
                int tin = (int)strspn(t, " ");

                if (!t[tin] || tin != (col ? col : in) || (!col && strstr(t + tin, "  ")))
                    break;
                str_put(&str, ' ', DL_TEXT);
                verbatim(&str, t + tin);
            }
            if (col && col <= width - 16 && col < 60) {
                /* Room for both side by side: the second part is
                 * wrapped with `col` spaces before each row, and the
                 * name is then written over the first row's spaces. */
                char lead[60];

                memset(lead, ' ', sizeof lead);
                wrap(d, &str, width, lead, col, DL_TEXT);
                if (!d->out.bad && !name.bad && d->rows > row0 && d->row[row0].len >= col)
                    for (i = 0; i < name.n && in + i < col; i++)
                        d->out.ch[d->row[row0].at + in + i] = name.ch[i];
            } else {
                /* No room: the name on a row, what it is underneath. */
                char lead[24];
                int n = in + 2 > (int)sizeof lead ? (int)sizeof lead : in + 2;

                memset(lead, ' ', sizeof lead);
                if (col) {
                    pad(d, in, DL_TEXT);
                    for (i = 0; i < name.n && in + i < width; i++)
                        str_put(&d->out, name.ch[i], DL_STRONG);
                    row_end(d, at, DL_ROW_TEXT, 0);
                    wrap(d, &str, width, lead, n, DL_TEXT);
                } else {
                    wrap(d, &str, width, lead, in < n ? in : n, DL_TEXT);
                }
            }
            if (name.bad)
                d->bad = 1;
            str_free(&name);
        }
        if (str.bad)
            d->bad = 1;
        str_free(&str);
    }
}

int dl_layout(DL_Doc *d, int step, int width)
{
    int k, to;

    d->out.n = 0;
    d->out.bad = 0;
    d->rows = 0;
    d->bad = 0;
    if (step < 0 || step >= d->steps)
        return 0;
    if (width < 20)
        width = 20;
    k = d->step[step].from;
    to = d->step[step].to;
    if (d->plain) {
        plain_text(d, k, to, width);
        k = to;
    }
    while (k < to) {
        int skip, lead, kind = block_kind(d->line[k], &skip, &lead);
        Str s;

        memset(&s, 0, sizeof s);
        switch (kind) {
        case B_BLANK:
            blank_row(d);
            k++;
            break;
        case B_FENCE:
            k = code_panel(d, k, to, width);
            break;
        case B_TABLE:
            k = table(d, k, to, width);
            break;
        case B_RULE: {
            int at, i;

            blank_row(d);
            at = d->out.n;
            for (i = 0; i < width; i++)
                str_put(&d->out, 0xC4, DL_RULE);
            row_end(d, at, DL_ROW_TEXT, 0);
            blank_row(d);
            k++;
            break;
        }
        case B_HEAD:
            blank_row(d);
            sentence(&s, d->line[k] + skip, (long)strlen(d->line[k] + skip), DL_HEAD);
            wrap(d, &s, width, "", 0, DL_HEAD);
            blank_row(d);
            k++;
            break;
        case B_ITEM: {
            /* The mark is kept as written ("- " or "2. "), after the
             * spaces that set an inner list in from its outer one. */
            char mark[16];
            int in = skip - lead, n = 0, i;

            if (in > 8)
                in = 8;
            for (i = 0; i < in; i++)
                mark[n++] = ' ';
            for (i = 0; i < lead && n < (int)sizeof mark; i++)
                mark[n++] = d->line[k][skip - lead + i];
            if (mark[in] == '-' || mark[in] == '*')
                mark[in] = (char)0xF9;      /* a small dot, as DOS draws it */
            k = gather(d, k, to, skip, &s, DL_TEXT);
            wrap(d, &s, width, mark, n, DL_TEXT);
            break;
        }
        case B_NOTE:
            k = gather(d, k, to, skip, &s, DL_NOTE);
            wrap(d, &s, width, "\xB3 ", 2, DL_NOTE);
            break;
        default:
            k = gather(d, k, to, skip, &s, DL_TEXT);
            wrap(d, &s, width, "", 0, DL_TEXT);
            break;
        }
        if (s.bad)
            d->bad = 1;
        str_free(&s);
    }
    /* The opening step of a document with several steps ends with a
     * list of them: a reader starting a lesson sees how long it is and
     * what it will do, and the opening is no longer a line or two on
     * an empty page. A step with a kind shows it before its title. */
    if (step == 0 && !d->plain && d->steps >= 3 && !d->step[0].title[0]) {
        int i, kinds = 0;
        Str s;

        for (i = 1; i < d->steps; i++)
            kinds |= d->step[i].kind != DL_PLAIN;
        blank_row(d);
        memset(&s, 0, sizeof s);
        sentence(&s, "What is in it", 13, DL_HEAD);
        wrap(d, &s, width, "", 0, DL_HEAD);
        str_free(&s);
        blank_row(d);
        for (i = 1; i < d->steps; i++) {
            char lead[24];
            const char *t = d->step[i].title;
            int n = kinds ? sprintf(lead, "%2d %-5s  ", i + 1, kind_names[d->step[i].kind])
                          : sprintf(lead, "%2d  ", i + 1);

            memset(&s, 0, sizeof s);
            for (; *t; t++)
                str_put(&s, (unsigned char)*t, DL_TEXT);
            wrap(d, &s, width, lead, n, DL_SOFT);
            if (s.bad)
                d->bad = 1;
            str_free(&s);
        }
    }
    /* No blank row at the end: the reader's frame is the end. */
    while (d->rows > 0 && d->row[d->rows - 1].len == 0)
        d->rows--;
    if (d->bad || d->out.bad) {
        d->rows = 0;
        return -1;
    }
    return d->rows;
}

int dl_lines(const DL_Doc *d)
{
    return d->rows;
}

const DL_Line *dl_line(const DL_Doc *d, int i)
{
    DL_Line *l = (DL_Line *)&d->cur;

    if (i < 0 || i >= d->rows)
        return NULL;
    l->text = d->out.ch + d->row[i].at;
    l->style = d->out.st + d->row[i].at;
    l->len = d->row[i].len;
    l->row = d->row[i].row;
    l->more = d->row[i].more;
    return l;
}

const char *dl_step_file(const DL_Doc *d, int step, int n)
{
    static char name[64];
    char seen[16][64];
    int k, fenced = 0, found = 0, i;

    if (step < 0 || step >= d->steps)
        return NULL;
    for (k = d->step[step].from; k < d->step[step].to; k++) {
        int change, output;

        if (!is_fence(d->line[k]))
            continue;
        fenced = !fenced;
        if (!fenced)
            continue;
        fence_words(d->line[k], name, sizeof name, &change, &output);
        if (!name[0])
            continue;
        for (i = 0; i < found; i++)
            if (!strcmp(seen[i], name))
                break;
        if (i < found)
            continue;
        if (found == n)
            return name;
        if (found < 16)
            strcpy(seen[found++], name);
    }
    return NULL;
}

/* ---- 7. The reader's place ------------------------------------------ */

/* The file is lines of "name step furthest". A name has no spaces in
 * it: it is a file's or a course's short name. */

int dl_place_get(const char *file, const char *name, int *step, int *furthest)
{
    FILE *f = fopen(file, "r");
    char line[256], nm[128];
    int a, b, found = -1;

    *step = *furthest = 0;
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "%127s %d %d", nm, &a, &b) == 3 && !strcmp(nm, name) && a >= 0 && b >= 0) {
            *step = a;
            *furthest = b;
            found = 0;
        }
    fclose(f);
    return found;
}

int dl_place_set(const char *file, const char *name, int step, int furthest)
{
    char tmp[300], line[256], nm[128];
    FILE *in, *out;
    size_t n = strlen(file);
    int ok;

    if (n + 5 > sizeof tmp || strchr(name, ' ') || !name[0] || strlen(name) > 127)
        return -1;
    /* The new file is written beside the old one, with its last
     * character changed to "$", and takes its place when it is whole. */
    strcpy(tmp, file);
    tmp[n - 1] = '$';
    out = fopen(tmp, "w");
    if (!out)
        return -1;
    in = fopen(file, "r");
    if (in) {
        while (fgets(line, sizeof line, in))
            if (sscanf(line, "%127s", nm) == 1 && strcmp(nm, name))
                fputs(line, out);
        fclose(in);
    }
    fprintf(out, "%s %d %d\n", name, step, furthest);
    ok = !ferror(out);
    if (fclose(out))
        ok = 0;
    if (!ok) {
        remove(tmp);
        return -1;
    }
    /* DOS will not rename onto a file that is there, so the old one
     * goes first. Between the two calls the places are in tmp only. */
    remove(file);
    if (rename(tmp, file))
        return -1;
    return 0;
}

/* ---- 8. The shelf --------------------------------------------------- */

struct DL_Shelf {
    char *text;         /* INDEX.DL, cut into its fields where it stands */
    char *paths;        /* each entry's path, DIR in front */
    DL_Entry *entry;
    int n;
};

DL_Shelf *dl_shelf_load(const char *dir)
{
    char index[300];
    DL_Doc *raw;
    DL_Shelf *s;
    size_t dlen = strlen(dir), room;
    char *p;
    int k;

    if (dlen + 12 > sizeof index)
        return NULL;
    /* "DIR/" first: every path starts with it. DIR may already end in
     * a \, a / or a drive's colon; if not, a / is put between. (DOS
     * takes / in a path as well as \, and so the same code can be
     * tested where only / will do.) */
    strcpy(index, dir);
    if (dlen && !strchr("\\/:", dir[dlen - 1]))
        index[dlen++] = '/';
    strcpy(index + dlen, "INDEX.DL");

    /* The file is read with the document reader's own code: it cuts a
     * text into lines, which is all that is needed here. */
    raw = dl_load(index);
    if (!raw)
        return NULL;
    s = calloc(1, sizeof *s);
    if (!s)
        goto fail;
    room = 0;
    for (k = 0; k < raw->lines; k++)
        room += strlen(raw->line[k]) + dlen + 2;
    s->entry = calloc(raw->lines ? raw->lines : 1, sizeof *s->entry);
    s->paths = malloc(room + 1);
    if (!s->entry || !s->paths)
        goto fail;
    /* The shelf takes the document's text over, so the fields can
     * point into it. */
    s->text = raw->text;
    p = s->paths;
    for (k = 0; k < raw->lines; k++) {
        char *f[4], *t = raw->line[k];
        int i;

        for (i = 0; i < 4; i++) {
            f[i] = t;
            t = strchr(t, '\t');
            if (t)
                *t++ = 0;
            else if (i < 3)
                break;
        }
        if (i < 4 || !f[1][0] || !f[2][0])
            continue;                   /* not a whole line: passed over */
        /* Titles are written in UTF-8; the screen wants DOS's set. */
        for (i = 0; i < 2; i++) {
            char *copy = plain_copy(f[i]);

            if (!copy)
                goto fail_text;
            strcpy(f[i], copy);         /* (never longer than it was) */
            free(copy);
        }
        s->entry[s->n].group = f[0];
        s->entry[s->n].title = f[1];
        s->entry[s->n].key = f[3];
        s->entry[s->n].path = p;
        memcpy(p, index, dlen);         /* "DIR/" */
        strcpy(p + dlen, f[2]);
        p += dlen + strlen(f[2]) + 1;
        s->n++;
    }
    raw->text = NULL;
    dl_free(raw);
    return s;
fail_text:
    s->text = NULL;
fail:
    dl_shelf_free(s);
    dl_free(raw);
    return NULL;
}

void dl_shelf_free(DL_Shelf *s)
{
    if (!s)
        return;
    free(s->text);
    free(s->paths);
    free(s->entry);
    free(s);
}

int dl_shelf_count(const DL_Shelf *s)
{
    return s->n;
}

const DL_Entry *dl_shelf_entry(const DL_Shelf *s, int i)
{
    return i >= 0 && i < s->n ? &s->entry[i] : NULL;
}

/* ---- 9. The reader -------------------------------------------------- */

#define ITEMS_MOST 400

struct DL_Reader {
    char folder[DL_PATH], shelf[DL_PATH];
    DL_Item *item;              /* the list */
    int n, lit, ltop, listing;
    DL_Doc *doc;                /* the document being read; NULL: none */
    DL_Item now;                /* ... as it was in the list */
    int step, furthest, top;
    int lines;                  /* of the last layout */
    int laid_step, laid_w;      /* what the last layout was for; -1: none */
};

/* DIR and NAME as one path, a / between them unless DIR ends in a
 * separator already. 0, or -1 when it does not fit. */
static int join(char *out, const char *dir, const char *name)
{
    size_t n = strlen(dir);

    if (n + strlen(name) + 2 > DL_PATH)
        return -1;
    strcpy(out, dir);
    if (n && !strchr("\\/:", dir[n - 1]))
        out[n++] = '/';
    strcpy(out + n, name);
    return 0;
}

static int exists(const char *path)
{
    FILE *f = fopen(path, "rb");

    if (f)
        fclose(f);
    return f != NULL;
}

static void copy(char *out, size_t size, const char *s)
{
    size_t n = strlen(s);

    if (n >= size)
        n = size - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

/* One of the folder's own documents, as an item. 1: its file is there. */
static int own_item(const DL_Reader *r, DL_Item *it, const char *name, const char *title)
{
    memset(it, 0, sizeof *it);
    if (!r->folder[0] || join(it->path, r->folder, name) || !exists(it->path)
        || join(it->places, r->folder, "LESSON.PLC"))
        return 0;
    copy(it->key, sizeof it->key, name);
    copy(it->title, sizeof it->title, title);
    it->own = 1;
    return 1;
}

static void add_head(DL_Reader *r, const char *title)
{
    if (r->n < ITEMS_MOST) {
        memset(&r->item[r->n], 0, sizeof r->item[0]);
        copy(r->item[r->n].title, sizeof r->item[0].title, title);
        r->item[r->n++].head = 1;
    }
}

/* Makes the list: the folder's own documents under "This project",
 * then the shelf's, each group under its heading. It is made again
 * each time it is shown, since the folder and the shelf may have
 * changed. */
static void build_list(DL_Reader *r)
{
    static const char *const own[][2] = {
        { "LESSON.MD", "Its lesson" }, { "README.TXT", "README.TXT" },
        { "README.MD", "README.MD" }, { "NOTES.TXT", "NOTES.TXT" }
    };
    DL_Shelf *shelf = r->shelf[0] ? dl_shelf_load(r->shelf) : NULL;
    DL_Item it;
    int i, first = 1;

    r->n = 0;
    for (i = 0; i < (int)(sizeof own / sizeof own[0]); i++)
        if (own_item(r, &it, own[i][0], own[i][1]) && r->n < ITEMS_MOST - 1) {
            if (first)
                add_head(r, "This project");
            first = 0;
            r->item[r->n++] = it;
        }
    if (shelf) {
        const char *group = "";

        for (i = 0; i < dl_shelf_count(shelf) && r->n < ITEMS_MOST - 1; i++) {
            const DL_Entry *e = dl_shelf_entry(shelf, i);

            memset(&it, 0, sizeof it);
            if (strlen(e->path) >= DL_PATH || join(it.places, r->shelf, "PLACES.DL"))
                continue;
            if (strcmp(e->group, group)) {
                group = e->group;
                add_head(r, group);
            }
            copy(it.title, sizeof it.title, e->title);
            strcpy(it.path, e->path);
            copy(it.key, sizeof it.key, e->key);
            r->item[r->n++] = it;
        }
        dl_shelf_free(shelf);
    }
    /* A heading with nothing under it (the shelf's last, when the list
     * is full) is not left at the end. */
    while (r->n > 0 && r->item[r->n - 1].head)
        r->n--;
    /* The lit line: the document being read, or the first one. */
    r->lit = -1;
    for (i = 0; i < r->n; i++)
        if (!r->item[i].head && (r->lit < 0 || (r->doc && !strcmp(r->item[i].path, r->now.path)
                                               && strcmp(r->item[r->lit].path, r->now.path))))
            r->lit = i;
    if (r->lit < 0)
        r->lit = 0;
    r->ltop = 0;
    r->listing = 1;
}

/* Opens a document, at the place it was left. 0, or -1 if it can't be
 * read: what was open stays open. */
static int open_item(DL_Reader *r, const DL_Item *it)
{
    DL_Doc *d = dl_load(it->path);

    if (!d)
        return -1;
    dl_free(r->doc);
    r->doc = d;
    r->now = *it;
    dl_place_get(it->places, it->key, &r->step, &r->furthest);
    if (r->step >= dl_steps(d))
        r->step = dl_steps(d) - 1;
    r->top = 0;
    r->laid_step = -1;
    r->listing = 0;
    return 0;
}

static void go_step(DL_Reader *r, int to)
{
    if (!r->doc || r->listing)
        return;
    if (to >= dl_steps(r->doc))
        to = dl_steps(r->doc) - 1;
    if (to < 0)
        to = 0;
    if (to == r->step)
        return;
    r->step = to;
    r->top = 0;
    if (r->step > r->furthest)
        r->furthest = r->step;
    /* A disk that can't be written loses the place, and no more. */
    dl_place_set(r->now.places, r->now.key, r->step, r->furthest);
}

int dl_project_dir(const char *start, char *out)
{
    char dir[DL_PATH], ini[DL_PATH];
    size_t n;

    copy(out, DL_PATH, start ? start : "");
    if (!start || !start[0] || !strcmp(start, ".")) {
        if (!getcwd(dir, sizeof dir))
            return 0;
    } else {
        copy(dir, sizeof dir, start);
    }
    for (;;) {
        if (!join(ini, dir, "project.ini") && exists(ini)) {
            copy(out, DL_PATH, dir);
            return 1;
        }
        /* One folder up: cut the last name off. A path with no
         * separator left, or only a root ("C:\", "/"), has no parent. */
        n = strlen(dir);
        while (n > 0 && !strchr("\\/", dir[n - 1]))
            n--;
        while (n > 0 && strchr("\\/", dir[n - 1]))
            n--;
        if (n == 0 || (n == 2 && dir[1] == ':'))
            return 0;
        dir[n] = 0;
    }
}

DL_Reader *dl_reader_new(const char *folder, const char *shelf_dir)
{
    DL_Reader *r = calloc(1, sizeof *r);

    if (!r)
        return NULL;
    r->item = malloc(ITEMS_MOST * sizeof *r->item);
    if (!r->item) {
        free(r);
        return NULL;
    }
    copy(r->folder, sizeof r->folder, folder ? folder : "");
    copy(r->shelf, sizeof r->shelf, shelf_dir ? shelf_dir : "");
    r->laid_step = -1;
    return r;
}

void dl_reader_free(DL_Reader *r)
{
    if (!r)
        return;
    dl_free(r->doc);
    free(r->item);
    free(r);
}

int dl_reader_start(DL_Reader *r)
{
    DL_Item it;

    if (r->doc || (r->listing && r->n))
        return 1;
    if (own_item(r, &it, "LESSON.MD", "Its lesson") && open_item(r, &it) == 0)
        return 1;
    build_list(r);
    if (!r->n)
        r->listing = 0;
    return r->n > 0;
}

int dl_reader_folder(DL_Reader *r, const char *folder)
{
    DL_Item it;

    if (!folder)
        folder = "";
    if (!strcmp(folder, r->folder))
        return r->doc || (r->listing && r->n);
    copy(r->folder, sizeof r->folder, folder);
    if (r->listing) {
        build_list(r);
    } else if (r->doc && r->now.own) {
        if (!own_item(r, &it, "LESSON.MD", "Its lesson") || open_item(r, &it)) {
            dl_free(r->doc);
            r->doc = NULL;
            build_list(r);
        }
    }
    if (r->listing && !r->n)
        r->listing = 0;
    return r->doc || r->listing;
}

int dl_reader_listing(const DL_Reader *r)
{
    return r->listing;
}

int dl_reader_count(const DL_Reader *r)
{
    return r->n;
}

const DL_Item *dl_reader_item(const DL_Reader *r, int i)
{
    return i >= 0 && i < r->n ? &r->item[i] : NULL;
}

int dl_reader_lit(const DL_Reader *r)
{
    return r->lit;
}

int dl_reader_list_top(DL_Reader *r, int rows)
{
    if (rows < 1)
        rows = 1;
    if (r->ltop > r->n - rows)
        r->ltop = r->n - rows;
    if (r->ltop < 0)
        r->ltop = 0;
    return r->ltop;
}

/* Brings the lit line into sight, with the heading above it when the
 * lit line is the first under one. */
static void lit_in_sight(DL_Reader *r, int rows)
{
    if (rows < 1)
        rows = 1;
    if (r->lit <= r->ltop)
        r->ltop = r->lit > 0 ? r->lit - 1 : 0;
    if (r->lit >= r->ltop + rows)
        r->ltop = r->lit - rows + 1;
}

/* Moves the lit line by `by` documents, stepping over the headings. */
static void list_move(DL_Reader *r, int by, int rows)
{
    int dirn = by < 0 ? -1 : 1, left = by < 0 ? -by : by, at = r->lit;

    while (left-- > 0) {
        int next = at + dirn;

        while (next >= 0 && next < r->n && r->item[next].head)
            next += dirn;
        if (next < 0 || next >= r->n)
            break;
        at = next;
    }
    r->lit = at;
    lit_in_sight(r, rows);
}

const DL_Item *dl_reader_now(const DL_Reader *r)
{
    return r->doc ? &r->now : NULL;
}

DL_Doc *dl_reader_doc(const DL_Reader *r)
{
    return r->doc;
}

int dl_reader_step(const DL_Reader *r)
{
    return r->step;
}

int dl_reader_layout(DL_Reader *r, int width)
{
    if (!r->doc)
        return 0;
    if (r->laid_step != r->step || r->laid_w != width) {
        r->lines = dl_layout(r->doc, r->step, width);
        if (r->lines < 0)
            r->lines = 0;
        r->laid_step = r->step;
        r->laid_w = width;
    }
    return r->lines;
}

int dl_reader_top(DL_Reader *r, int rows)
{
    if (rows < 1)
        rows = 1;
    if (r->top > r->lines - rows)
        r->top = r->lines - rows;
    if (r->top < 0)
        r->top = 0;
    return r->top;
}

void dl_reader_scroll(DL_Reader *r, int by, int rows)
{
    if (r->listing) {
        r->ltop += by;
        dl_reader_list_top(r, rows);
    } else {
        r->top += by;
        dl_reader_top(r, rows);
    }
}

void dl_reader_step_by(DL_Reader *r, int by)
{
    go_step(r, r->step + by);
}

int dl_reader_pick(DL_Reader *r, int i)
{
    if (!r->listing || i < 0 || i >= r->n || r->item[i].head)
        return DL_STAY;
    r->lit = i;
    return open_item(r, &r->item[i]) ? DL_CANT : DL_STAY;
}

int dl_reader_do(DL_Reader *r, int action, int rows)
{
    if (rows < 1)
        rows = 1;
    if (r->listing) {
        switch (action) {
        case DL_UP: list_move(r, -1, rows); break;
        case DL_DOWN: list_move(r, 1, rows); break;
        case DL_PAGE_UP: list_move(r, -(rows - 1 > 0 ? rows - 1 : 1), rows); break;
        case DL_PAGE_DOWN: list_move(r, rows - 1 > 0 ? rows - 1 : 1, rows); break;
        case DL_TOP: list_move(r, -r->n, rows); break;
        case DL_END: list_move(r, r->n, rows); break;
        case DL_ENTER: case DL_NEXT: return dl_reader_pick(r, r->lit);
        case DL_BACK:
            if (!r->doc)
                return DL_LEAVE;
            r->listing = 0;
            break;
        }
        return DL_STAY;
    }
    if (!r->doc)
        return DL_LEAVE;
    switch (action) {
    case DL_UP: r->top--; break;
    case DL_DOWN: r->top++; break;
    case DL_PAGE_UP: r->top -= rows - 1 > 0 ? rows - 1 : 1; break;
    case DL_PAGE_DOWN:
        if (r->top >= r->lines - rows)
            go_step(r, r->step + 1);
        else
            r->top += rows - 1 > 0 ? rows - 1 : 1;
        break;
    case DL_TOP: r->top = 0; break;
    case DL_END: r->top = r->lines; break;
    case DL_NEXT: case DL_ENTER: go_step(r, r->step + 1); break;
    case DL_PREV: go_step(r, r->step - 1); break;
    case DL_LIST: build_list(r); break;
    case DL_BACK: return DL_LEAVE;
    }
    dl_reader_top(r, rows);
    return DL_STAY;
}

