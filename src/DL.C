/* Part of TK, the DOSDev Toolkit. zlib licence: see LICENSE.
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

DL_Doc *dl_parse(const char *text, long n)
{
    DL_Doc *d = calloc(1, sizeof *d);
    long i;
    int k, fenced = 0;

    if (!d || n < 0)
        goto fail;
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

        if (is_fence(s)) {
            fenced = !fenced;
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
    if (!ferror(f))
        d = dl_parse(buf, n);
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
        int st = DL_CODE, col = 0, more = 0;

        at = d->out.n;
        if (change) {
            int mark = s[0] == '+' || s[0] == '-' ? s[0] : ' ';

            st = mark == '+' ? DL_ADD : mark == '-' ? DL_DEL : DL_CODE;
            str_put(&d->out, mark, st);
            str_put(&d->out, ' ', st);
            col = 2;
            if (n > 0)
                i = 1;
            if (i < n && s[i] == ' ')
                i++;
        }
        while (i < n) {
            unsigned u;
            int ch, reps = 1;

            i += utf8_get((const unsigned char *)s + i, n - i, &u);
            ch = to_dos(u);
            if (ch == '\t') {       /* a tab goes to the next fourth column */
                ch = ' ';
                reps = 4 - (col - (change ? 2 : 0)) % 4;
            }
            while (reps-- > 0) {
                if (d->out.n - at == width) {
                    row_end(d, at, row, more);
                    at = d->out.n;
                    more = 1;
                }
                str_put(&d->out, ch, st);
                col++;
            }
        }
        row_end(d, at, row, more);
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
