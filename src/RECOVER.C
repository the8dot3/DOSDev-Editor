/* DE - recovery copies: a file's changes not saved survive losing the DOS
 * session (the DOSBox-X window closed, the power gone).
 *
 * The rules this file keeps, and test/DETEST.C checks one by one:
 *
 * I1 A copy belongs to exactly one thing: one file (its full path), or one
 *    nameless buffer of one DE run ("UNTITLED run.n"). Its first line
 *    says which (REC_HEAD and the owner). DE writes, overwrites or deletes
 *    a copy only when that owner is the buffer's own, and the buffer
 *    wrote or adopted it in this run (rec_mine). Two files never share a
 *    name: NAME.EX~ is tried first (the extension's first two letters and
 *    ~), then NAME.E0~ to NAME.E9~; a nameless buffer takes the first
 *    UNTITLnn.~ not there. A buffer keeps the name it was given. A file
 *    with a twin in another case (DOS reaches only one of them, and the
 *    buffer may hold the other's text) is offered nothing: its copy is
 *    left on disk untouched, and the status line says so.
 * I2 A copy nobody has answered about (Esc, or found while this run has
 *    its own changes to the file) is never overwritten or deleted: this
 *    run's copy takes another name, and the old one is offered next time.
 *    Only "Keep the file" deletes it, and the question says so.
 * I3 "Open it" and "Show both" give a buffer the recovered text; that
 *    buffer adopts the copy, which stays as it is until the buffer is
 *    saved or its changes are let go. Nothing else touches it. With no
 *    room for a buffer (16 files open), DE says so and keeps the copy.
 * I4 A copy on disk is whole or not there: it is written under a
 *    temporary name (the last ~ made $) and then renamed over the old one;
 *    its last line gives the text's length and checksum, checked before
 *    it is offered. A copy that fails is said once ("damaged"), never
 *    offered, never deleted. A write that fails leaves the old copy. A
 *    kill between the old copy's removal and the rename leaves the new
 *    one whole under the $ name: it is moved to a free ~ name and
 *    offered (rescue); a name is free only if its $ name is too.
 * I5 An emptied file has a copy, and is recovered empty. A text larger
 *    than DE_MAX_FILE gets none (DE could not open it again).
 * I6 Undoing back to the file deletes nothing: a buffer that adopted a
 *    copy keeps it, unchanged, until it is saved or let go. A copy older
 *    than its file is still offered, saying so. "Open it" changes only
 *    the lines that differ, so marks and the place asked for stay. Keys
 *    in dialogs count as keys: nothing is written within REC_QUIET of one.
 * I7 A save's safety copy is the recovery copy (rec_before_save): b's
 *    text goes into its copy for the file being saved, by the rules
 *    above (its own name, or a free one), before the file is written in
 *    place; it goes after the file is written. A failed save leaves it,
 *    offered at the next open, and kept even if the buffer is then let
 *    go (No to "Save the changes?"): it may be the only whole text. The
 *    copy b had for another name goes only once the new one is written.
 *    If it can't be written, the file is not touched.
 *
 * The copy: REC_HEAD owner '\n', the text (lines joined by '\n'), then
 * '\n' REC_TAIL bytes checksum '\n', the checksum being s = s * 31 + byte
 * over the text, 32 bits. */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "DE.H"

#define REC_TAIL  "DE recovery end "
#define REC_QUIET 3000L                /* ms without a key before a copy is written */
#define REC_EVERY 30000L               /* ... and at most this often (four times less over 1 MB) */

int opt_recover = 1;
int recover_later;                     /* DE is starting: offers wait for the session */
static long last_key_ms;
static char rec_dir[DE_PATH];          /* where nameless buffers' copies go */
static unsigned run_id, next_id;
static char told[16][DE_PATH];         /* damaged copies said already */
static int ntold;
static Buffer *pending[MAXFILES];
static int npending, want = -1;        /* at the start: the file to bring forward when asking */

void ed_awake(void) { last_key_ms = plat_ms(); }

void rec_restart(void)
{
    run_id = next_id = 0;
    ntold = npending = 0;
    want = -1;
    rec_dir[0] = 0;
    last_key_ms = 0;
}

void ed_recover_set_dir(const char *dir) { plat_fullpath(dir, rec_dir); }

static int exists(const char *name)
{
    FILE *f = fopen(name, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

/* A file's k-th copy name: NAME.EX~, then NAME.E0~ ... NAME.E9~ (NAME.~,
 * NAME.0~ ... with no extension). */
static void file_copy_name(const char *full, int k, char *out)
{
    const char *dot = strrchr(full, '.'), *sep = strrchr(full, '/'), *sep2 = strrchr(full, '\\');
    size_t n;
    if (sep2 > sep)
        sep = sep2;
    if (dot && sep && dot < sep)
        dot = NULL;
    n = dot ? (size_t)(dot - full) : strlen(full);
    if (n > DE_PATH - 6)
        n = DE_PATH - 6;
    memcpy(out, full, n);
    out[n++] = '.';
    if (k == 0) {
        if (dot && dot[1])
            out[n++] = dot[1];
        if (dot && dot[1] && dot[2])
            out[n++] = dot[2];
    } else {
        if (dot && dot[1])
            out[n++] = dot[1];
        out[n++] = (char)('0' + k - 1);
    }
    out[n++] = '~';
    out[n] = 0;
}

/* Could the folder hold a recovery copy? Every copy's name ends in ~, and
 * one being written in $ (NAME.EX~, UNTITL01.~, NAME.EX$): one listing of
 * the folder says whether any name there does. None, as nearly always:
 * nothing to look for. Before 0.13.2 DE asked the disk for each of the 22
 * names a copy could have at every file opened (a tenth of a second under
 * DOSBox-X), and for 200 at every start. A folder that can't be listed
 * counts as "it could". */
static int folder_may_hold_copies(const char *dir)
{
    DIR *d = opendir(dir[0] ? dir : ".");
    struct dirent *e;
    int found = 0;
    if (!d)
        return 1;
    while (!found && (e = readdir(d)) != NULL) {
        size_t n = strlen(e->d_name);
        found = n > 0 && (e->d_name[n - 1] == '~' || e->d_name[n - 1] == '$');
    }
    closedir(d);
    return found;
}

static void untitled_name(int nn, char *out)
{
    char d[DE_PATH];
    if (rec_dir[0])
        snprintf(d, sizeof d, "%s", rec_dir);
    else
        plat_fullpath(".", d);
    snprintf(out, DE_PATH, "%.240s/UNTITL%02d.~", d, nn);
}

static unsigned long sum_of(const char *p, long n, unsigned long s)
{
    long i;
    for (i = 0; i < n; i++)
        s = (s * 31 + (unsigned char)p[i]) & 0xFFFFFFFFUL;
    return s;
}

/* What is at name: 1 a whole copy (its owner; its text, malloc'd, if
 * text is given), -1 DE's first line but not whole, 0 not DE's or not
 * there. */
int rec_check(const char *name, char *owner, int osize, char **text, long *n)
{
    FILE *f = fopen(name, "rb");
    long size, hl, body, len;
    unsigned long sum;
    char *b, *nl, *tail = NULL, *p;
    size_t hn = strlen(REC_HEAD), tn = strlen(REC_TAIL);
    if (text)
        *text = NULL;
    if (!f)
        return 0;
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 0 || size > DE_MAX_FILE + DE_PATH + 64 || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return 0;
    }
    b = malloc(size + 1);
    if (!b || (long)fread(b, 1, size, f) != size) {
        free(b);
        fclose(f);
        return 0;
    }
    fclose(f);
    b[size] = 0;
    if ((size_t)size < hn || memcmp(b, REC_HEAD, hn)) {
        free(b);
        return 0;
    }
    if (!(nl = memchr(b, '\n', size))) {
        free(b);
        return -1;                             /* DE's first line, cut short */
    }
    if (owner)
        snprintf(owner, osize, "%.*s", (int)(nl - b - hn), b + hn);
    hl = nl + 1 - b;
    for (p = b + size - 1; p >= nl; p--)       /* the last "\n" REC_TAIL */
        if (*p == '\n' && (size_t)(b + size - p - 1) >= tn && !memcmp(p + 1, REC_TAIL, tn)) {
            tail = p;
            break;
        }
    if (!tail || tail < b + hl - 1 || sscanf(tail + 1 + tn, "%ld %lx", &len, &sum) != 2 || b[size - 1] != '\n'
        || strchr(tail + 1, '\n') != b + size - 1) {
        free(b);
        return -1;
    }
    body = tail - (b + hl);
    if (body < 0)
        body = 0;                              /* (an empty text: the tail's \n is the header's) */
    if (body != len || sum_of(b + hl, body, 0) != (sum & 0xFFFFFFFFUL)) {
        free(b);
        return -1;
    }
    if (text) {
        *text = malloc(body + 1);
        if (*text) {
            memcpy(*text, b + hl, body);
            (*text)[body] = 0;
        }
        *n = body;
    }
    free(b);
    return 1;
}

static long text_size(const Buffer *b)
{
    long n = 0;
    int i;
    for (i = 0; i < b->n; i++)
        n += b->ln[i].len + 1;
    return n;
}

/* Under the temporary name, then renamed over name. 0 if it is there. */
int rec_test_kill;

static int head_owner(const char *name, char *owner, int size);

static int write_copy(const Buffer *b, const char *name, const char *owner)
{
    char tmp[DE_PATH], q[DE_PATH];
    FILE *f;
    unsigned long sum = 0;
    long bytes = 0;
    int i, ok = 1;
    if (rec_test_kill == 3)
        return -1;                             /* (the tests: the process is dead) */
    snprintf(tmp, sizeof tmp, "%s", name);
    tmp[strlen(tmp) - 1] = '$';
    if (exists(tmp) && !head_owner(tmp, q, sizeof q))
        return -1;                             /* someone's own file by that name */
    if (!(f = fopen(tmp, "wb")))
        return -1;
    fprintf(f, "%s%s\n", REC_HEAD, owner);
    for (i = 0; i < b->n && ok; i++) {
        int len = b->ln[i].s ? b->ln[i].len : 0;
        if (i > 0) {
            ok = fputc('\n', f) != EOF;
            sum = sum_of("\n", 1, sum);
            bytes++;
        }
        if (len && fwrite(b->ln[i].s, 1, len, f) != (size_t)len)
            ok = 0;
        sum = sum_of(b->ln[i].s, len, sum);
        bytes += len;
    }
    if (fprintf(f, "\n%s%ld %08lx\n", REC_TAIL, bytes, sum) < 0)
        ok = 0;
    if (fflush(f) || ferror(f))
        ok = 0;
    if (fclose(f) || !ok) {
        remove(tmp);
        return -1;
    }
    if (rec_test_kill == 1) {
        rec_test_kill = 3;
        return -1;                             /* (the tests: killed here) */
    }
    remove(name);                              /* (DOS won't rename over a file; ours, checked by the caller) */
    if (rec_test_kill == 2) {
        rec_test_kill = 3;
        return -1;                             /* (... or here: only the $ copy left, which rescue finds) */
    }
    return rename(tmp, name) ? -1 : 0;
}

static void owner_of(Buffer *b, char *out)
{
    if (b->rec_of[0])
        snprintf(out, DE_PATH, "%s", b->rec_of);
    else if (b->path[0])
        plat_fullpath(b->path, out);
    else {
        if (!run_id)
            run_id = ((unsigned)time(NULL) ^ (unsigned)plat_ms()) | 1;
        if (!b->rec_id)
            b->rec_id = ++next_id;
        snprintf(out, DE_PATH, "UNTITLED %u.%u", run_id, (unsigned)b->rec_id);
    }
}

/* Is the copy at b's name b's own: written or adopted by it in this run,
 * and still saying the owner it was written for? (I1) */
static int head_owner(const char *name, char *owner, int size)
{
    FILE *f = fopen(name, "rb");
    char line[DE_PATH + 40];
    size_t hn = strlen(REC_HEAD);
    if (!f)
        return 0;
    if (!fgets(line, sizeof line, f))
        line[0] = 0;
    fclose(f);
    if (strncmp(line, REC_HEAD, hn))
        return 0;
    line[strcspn(line, "\r\n")] = 0;
    snprintf(owner, size, "%.*s", DE_PATH - 1, line + hn);
    return 1;
}

static int ours(const Buffer *b)
{
    char owner[DE_PATH];
    if (!b->rec_mine || !b->rec_name[0] || !head_owner(b->rec_name, owner, sizeof owner))
        return 0;                              /* (its first line only: no reading, no memory, for a check) */
    return !strcmp(owner, b->rec_owner);
}

/* Is name a copy some open buffer has made its own in this run? */
static int someones(const char *name)
{
    int i;
    for (i = 0; i < nfiles; i++)
        if (files[i]->rec_mine && ed_same_path(files[i]->rec_name, name))
            return 1;
    return 0;
}

/* Is name free for b: no file by it or by its temporary name (a dead
 * DE's half-done write may be the only copy there), and no other open
 * buffer has it, written or only chosen? */
static int free_for(const Buffer *b, const char *name)
{
    char tmp[DE_PATH];
    int i;
    snprintf(tmp, sizeof tmp, "%s", name);
    tmp[strlen(tmp) - 1] = '$';
    if (exists(name) || exists(tmp))
        return 0;
    for (i = 0; i < nfiles; i++)
        if (files[i] != b && files[i]->rec_name[0] && ed_same_path(files[i]->rec_name, name))
            return 0;
    return 1;
}

/* The name b writes its copy under: its own (written, or chosen before
 * and still free), else the first free one. */
static int choose_name(Buffer *b, char *out)
{
    char full[DE_PATH];
    int k;
    if (b->rec_name[0] && ((b->rec_mine && ours(b)) || (!b->rec_mine && free_for(b, b->rec_name)))) {
        snprintf(out, DE_PATH, "%s", b->rec_name);
        return 1;
    }
    if (!b->path[0] && !b->rec_of[0]) {
        for (k = 1; k < 100; k++) {
            untitled_name(k, out);
            if (free_for(b, out))
                return 1;
        }
        return 0;
    }
    plat_fullpath(b->rec_of[0] ? b->rec_of : b->path, full);
    for (k = 0; k <= 10; k++) {
        file_copy_name(full, k, out);
        if (free_for(b, out))
            return 1;
    }
    return 0;
}

void ed_idle(void)
{
    long now = plat_ms();
    int i;
    if (last_key_ms > now)
        last_key_ms = now;                     /* past midnight, the BIOS's clock starts again */
    if (!opt_recover || now - last_key_ms < REC_QUIET)
        return;
    for (i = 0; i < nfiles; i++) {
        Buffer *b = files[i];
        char name[DE_PATH], owner[DE_PATH];
        if (!buf_modified(b) || (b->rec_mine && b->edits == b->rec_edits))
            continue;                          /* nothing to keep, or kept as it is */
        if (b->rec_ms > now)
            b->rec_ms = 0;
        if (b->rec_ms && (now - b->rec_ms < REC_EVERY || (now - b->rec_ms < 4 * REC_EVERY && text_size(b) > 1024L * 1024)))
            continue;
        b->rec_ms = now;                       /* (tried: not again at once, if it fails) */
        if (text_size(b) > DE_MAX_FILE)
            continue;                          /* I5: too large to open again */
        owner_of(b, owner);
        if (!choose_name(b, name)) {
            if (!b->rec_noroom)
                ed_message(1, "No room for a recovery copy of %s: answer or remove the old ones (NAME.EX~ to NAME.E9~).",
                           b->path[0] ? base_name(b->path) : "the new file");
            b->rec_noroom = 1;
            continue;
        }
        snprintf(b->rec_name, sizeof b->rec_name, "%s", name);   /* (chosen: no other buffer takes it) */
        if (write_copy(b, name, owner))
            continue;
        snprintf(b->rec_name, sizeof b->rec_name, "%s", name);
        snprintf(b->rec_owner, sizeof b->rec_owner, "%s", owner);
        b->rec_mine = 1;
        b->rec_edits = b->edits;
    }
}

/* b's own copy goes (saved, or its changes let go). */
static void drop(Buffer *b)
{
    if (ours(b))
        remove(b->rec_name);
    if (b->path[0] || b->rec_of[0])
        b->rec_name[0] = 0;                    /* a nameless buffer keeps its name */
    b->rec_mine = b->rec_kept = b->rec_last = 0;
    b->rec_of[0] = 0;
}

void rec_saved(Buffer *b) { drop(b); }

/* A save's safety copy (BUFFER.C, W1): before the file is written in
 * place, b's text goes into its recovery copy for that file (the one it
 * has, if it is b's own and for that name; else the first free name: I1,
 * I2, never an unanswered copy), whatever Keep recovery copies says. The
 * caller drops it (rec_saved) when the file is written; if the write
 * fails, or DE dies in it, the copy is there, offered at the next open.
 * 0 when it is written (its name in copy); -1 when it can't be, -2 when
 * no name is free: then the file must not be touched. */
int rec_before_save(Buffer *b, const char *path, char *copy, int size)
{
    char full[DE_PATH], name[DE_PATH], old[DE_PATH];
    int k, found = 0;
    plat_fullpath(path, full);
    old[0] = 0;
    if (b->rec_mine && ours(b) && !strcmp(b->rec_owner, full)) {
        snprintf(name, sizeof name, "%s", b->rec_name);
        found = 1;
    } else {
        if (b->rec_mine && ours(b))
            snprintf(old, sizeof old, "%s", b->rec_name);   /* (its copy for another name, or nameless: goes once this one is written) */
        for (k = 0; k <= 10 && !found; k++) {
            file_copy_name(full, k, name);
            found = free_for(b, name);
        }
    }
    if (!found)
        return -2;                             /* (every name taken by copies not answered: I2) */
    if (write_copy(b, name, full))             /* (a text over DE_MAX_FILE too: kept, if not offered, I5) */
        return -1;
    if (old[0] && !ed_same_path(old, name))
        remove(old);
    b->rec_kept = 0;
    snprintf(b->rec_name, sizeof b->rec_name, "%s", name);
    snprintf(b->rec_owner, sizeof b->rec_owner, "%s", full);
    b->rec_mine = 1;
    b->rec_edits = b->edits;
    b->rec_of[0] = 0;
    snprintf(copy, size, "%s", base_name(name));
    return 0;
}

void rec_save_failed(Buffer *b) { b->rec_last = 1; }

void rec_closing(Buffer *b, int discarded)
{
    if (b->rec_last && b->rec_mine && ours(b)) {   /* I7: after a failed save, the only whole text */
        ed_message(1, "%s is kept: the text that couldn't be saved. DE offers it when %s is opened.", base_name(b->rec_name),
                   b->path[0] ? base_name(b->path) : "the file");
        b->rec_mine = b->rec_kept = b->rec_last = 0;
        return;
    }
    if (discarded || !b->rec_kept)
        drop(b);                               /* I6: an adopted copy, unchanged, stays */
}

/* b's text becomes t: only the lines that differ change, as one step for
 * Ctrl-Z, so marks and the place on the others stay. */
static void apply_text(Buffer *b, const char *t, long n)
{
    const char **nl;
    int *nlen, m = 1, p = 0, s = 0, i, e;
    long k;
    for (k = 0; k < n; k++)
        if (t[k] == '\n')
            m++;
    nl = xrealloc(NULL, m * sizeof *nl);
    nlen = xrealloc(NULL, m * sizeof *nlen);
    nl[0] = t;
    for (k = 0, i = 0; k <= n; k++)
        if (k == n || t[k] == '\n') {
            nlen[i] = (int)(t + k - nl[i]);
            if (++i < m)
                nl[i] = t + k + 1;
        }
    while (p < b->n && p < m && b->ln[p].len == nlen[p] && !memcmp(b->ln[p].s, nl[p], nlen[p]))
        p++;
    while (s < b->n - p && s < m - p && b->ln[b->n - 1 - s].len == nlen[m - 1 - s]
           && !memcmp(b->ln[b->n - 1 - s].s, nl[m - 1 - s], nlen[m - 1 - s]))
        s++;
    buf_group(b);
    b->sel = 0;
    e = b->n - s;                              /* the old lines p .. e-1 become the new p .. m-s-1 */
    if (p < e || p < m - s) {
        const char *from = nl[p < m - s ? p : 0];
        long len = p < m - s ? (long)(nl[m - s - 1] + nlen[m - s - 1] - nl[p]) : 0;
        if (p < e && p < m - s) {
            buf_delete(b, p, 0, e - 1, b->ln[e - 1].len);
            buf_insert(b, p, 0, from, (int)len);
        } else if (p < e) {                    /* lines go */
            if (e < b->n)
                buf_delete(b, p, 0, e, 0);
            else if (p > 0)
                buf_delete(b, p - 1, b->ln[p - 1].len, e - 1, b->ln[e - 1].len);
            else
                buf_delete(b, 0, 0, e - 1, b->ln[e - 1].len);
        } else {                               /* lines come */
            char *x = xrealloc(NULL, len + 2);
            if (p < b->n) {
                memcpy(x, from, len);
                x[len] = '\n';
                buf_insert(b, p, 0, x, (int)len + 1);
            } else {
                x[0] = '\n';
                memcpy(x + 1, from, len);
                buf_insert(b, b->n - 1, b->ln[b->n - 1].len, x, (int)len + 1);
            }
            free(x);
        }
    }
    free(nl);
    free(nlen);
    if (b->cy > b->n - 1)
        b->cy = b->n - 1;
    if (b->cx > b->ln[b->cy].len)
        b->cx = b->ln[b->cy].len;
}

static void adopt(Buffer *b, const char *name, const char *owner)
{
    snprintf(b->rec_name, sizeof b->rec_name, "%s", name);
    snprintf(b->rec_owner, sizeof b->rec_owner, "%s", owner);
    snprintf(b->rec_of, sizeof b->rec_of, "%s", owner);
    b->rec_mine = b->rec_kept = 1;
    b->rec_edits = b->edits;                   /* written as it is */
}

static void damaged(const char *name)
{
    int i;
    for (i = 0; i < ntold; i++)
        if (ed_same_path(told[i], name))
            return;
    if (ntold < 16)
        snprintf(told[ntold++], DE_PATH, "%s", name);
    ed_message(1, "A damaged recovery copy, %s, was found and left alone.", base_name(name));
}

/* A kill between the old copy's removal and the rename leaves the only
 * whole copy under its temporary name ($). If the ~ name is free, it
 * goes there; if a damaged copy holds it, to the first free name. Then
 * it is offered as any other. (want: its owner; NULL: a nameless one.) */
/* Is this copy, whose first line names owner, the copy of the file full?
 * Conservative (I1): the very spelling; or another case only while the
 * folder holds no twin of full (one candidate). In doubt the copy is not
 * this file's: not offered to it, not deleted; it stays on disk. */
static int owner_is(const char *owner, const char *full)
{
    if (!ed_same_path(owner, full))
        return 0;
    return strcmp(base_name(owner), base_name(full)) == 0 || !ed_case_twins(full);
}

static void rescue(const char *name, const char *want, const char *full)
{
    char tmp[DE_PATH], owner[DE_PATH], to[DE_PATH];
    int k, r;
    snprintf(tmp, sizeof tmp, "%s", name);
    tmp[strlen(tmp) - 1] = '$';
    ed_name_lookup(tmp);                       /* (as the folder spells it: never capitals, NEW-3) */
    if (!exists(tmp) || someones(tmp) || rec_check(tmp, owner, sizeof owner, NULL, NULL) != 1)
        return;
    if (want ? !owner_is(owner, want) : strncmp(owner, "UNTITLED", 8) != 0)
        return;
    r = rec_check(name, NULL, 0, NULL, NULL);
    if (!exists(name))
        rename(tmp, name);
    else if (r != 0) {                         /* a damaged copy there, left as it is; or a whole one,
                                                * older: the $ was written after it, and goes beside it */
        for (k = full ? 0 : 1; k < (full ? 11 : 100); k++) {
            if (full)
                file_copy_name(full, k, to);
            else
                untitled_name(k, to);
            if (!exists(to)) {
                rename(tmp, to);
                return;
            }
        }
    }
}

/* The copies of b's file this run has not made its own, offered in turn. */
static void offer_now(Buffer *b)
{
    static const char *const how[] = { "~O~pen it", "~K~eep the file", "~S~how both" };
    char full[DE_PATH], name[DE_PATH], owner[DE_PATH], q[DE_PATH + 300];
    char *t;
    long n, tf, tr;
    int k, a, r;
    plat_fullpath(b->path, full);
    snprintf(name, sizeof name, "%s", full);
    name[base_name(name) - name] = 0;          /* (the file's folder, its last slash kept) */
    if (!folder_may_hold_copies(name))
        return;
    if (ed_case_twins(full)) {                 /* I1: not sure whose text the buffer holds */
        for (k = 0; k <= 10; k++) {
            file_copy_name(full, k, name);
            ed_name_lookup(name);
            if (exists(name) && rec_check(name, owner, sizeof owner, NULL, NULL) != 0
                && ed_same_path(owner, full) && !strcmp(base_name(owner), base_name(full))) {
                ed_message(1, "%s has a twin in another case: recovery copy %s left alone.",
                           base_name(full), base_name(name));
                return;
            }
        }
        return;
    }
    for (k = 0; k <= 10; k++) {
        file_copy_name(full, k, name);
        ed_name_lookup(name);           /* (an older DE's stats.c~ beside STATS.C: found; never capitals) */
        rescue(name, full, full);
    }
    for (k = 0; k <= 10; k++) {
        file_copy_name(full, k, name);
        ed_name_lookup(name);
        if (!exists(name) || someones(name))
            continue;
        r = rec_check(name, owner, sizeof owner, &t, &n);
        if (r == 0 || !owner_is(owner, full)) {
            free(t);
            continue;
        }
        if (r < 0) {
            damaged(name);
            continue;
        }
        snprintf(q, sizeof q, "DE was closed with unsaved changes to %s. They are in %s.%s Open it, keep the file "
                 "as it is (the copy is deleted), or show both side by side?", base_name(full), base_name(name),
                 plat_mtime(full, &tf) == 0 && plat_mtime(name, &tr) == 0 && tf > tr
                 ? " The file was changed after this copy was made." : "");
        if (want >= 0) {                       /* (the file asked about in front) */
            if (split && view_other_buffer() == b)
                view_other();
            cur = want;
            want = -1;
        }
        a = msg_box("Unsaved changes", q, how, 3, 0);
        if (a == 1)
            remove(name);
        if (a == 0) {
            apply_text(b, t, n);
            adopt(b, name, full);
            ed_message(0, "The recovered text of %s: F2 saves it, Ctrl-Z gives back the file.", base_name(full));
        } else if (a == 2) {
            if (nfiles >= MAXFILES)
                ed_message(1, "%d files are open: close one, and DE offers the copy again next time.", MAXFILES);
            else {
                Buffer *rb;
                if (split)
                    view_split();
                view_split();
                view_other();                  /* the file on the left, the copy on the right */
                ed_new();
                rb = files[cur];
                apply_text(rb, t, n);
                rb->cy = rb->cx = 0;
                adopt(rb, name, full);
                ed_message(0, "Left, %s as it is; right, the recovered text, not saved yet.", base_name(full));
            }
        }
        free(t);
        if (a != 1)
            return;                            /* Esc, or one taken: the rest wait */
    }
}

void rec_offer(Buffer *b)
{
    if (!opt_recover || !b->path[0])
        return;
    if (recover_later) {
        if (npending < MAXFILES)
            pending[npending++] = b;
        return;
    }
    offer_now(b);
}

void ed_recover_untitled(void)
{
    static const char *const how[] = { "~O~pen it", "~D~elete it" };
    char name[DE_PATH], owner[DE_PATH], q[DE_PATH + 160], *t;
    long n;
    int k, a, r;
    if (!opt_recover)
        return;
    untitled_name(1, name);
    name[base_name(name) - name] = 0;
    if (!folder_may_hold_copies(name))
        return;
    for (k = 1; k < 100; k++) {
        untitled_name(k, name);
        rescue(name, NULL, NULL);
    }
    for (k = 1; k < 100; k++) {
        untitled_name(k, name);
        if (!exists(name) || someones(name))
            continue;
        r = rec_check(name, owner, sizeof owner, &t, &n);
        if (r == 0 || strncmp(owner, "UNTITLED", 8)) {
            free(t);
            continue;
        }
        if (r < 0) {
            damaged(name);
            continue;
        }
        snprintf(q, sizeof q, "DE was closed with a new file that has no name and was not saved. It is in %s. "
                 "Open it, or delete the copy?", base_name(name));
        a = msg_box("Unsaved changes", q, how, 2, 0);
        if (a == 1)
            remove(name);
        if (a == 0) {
            Buffer *rb = NULL;
            if (nfiles == 1 && !files[0]->path[0] && !buf_modified(files[0]) && files[0]->n == 1 && !files[0]->ln[0].len)
                rb = files[cur = 0];           /* the empty new file makes way */
            else if (nfiles < MAXFILES) {
                ed_new();
                rb = files[cur];
            }
            if (!rb)
                ed_message(1, "%d files are open: close one, and DE offers the copy again next time.", MAXFILES);
            else {
                apply_text(rb, t, n);
                rb->cy = rb->cx = 0;
                adopt(rb, name, owner);
            }
        }
        free(t);
    }
}

void ed_recover_start(void)
{
    int i, k;
    recover_later = 0;
    if (!rec_dir[0]) {
        Project p;
        proj_find(nfiles && files[cur]->path[0] ? files[cur] : NULL, &p);
        snprintf(rec_dir, sizeof rec_dir, "%s", p.dir);    /* the project's folder, or DE's own */
    }
    for (k = 0; k < npending; k++)
        for (i = 0; i < nfiles; i++)
            if (files[i] == pending[k]) {
                want = i;
                offer_now(files[i]);
                want = -1;
                break;
            }
    npending = 0;
    ed_recover_untitled();
}
