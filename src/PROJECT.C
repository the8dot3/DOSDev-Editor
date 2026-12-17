/* DE - building and running from inside DE, and the Messages window: what
 * the last build said, or what Find in files found.
 *
 * A project is DOSDev's: the folder with project.ini, looked for from the
 * file's folder up. F9 builds with the project's build command when it
 * builds in DOS (build_on = dos), or else with the project's BUILD.BAT,
 * which every DOSDev template has for building in the Workbench. With no
 * project, the file's own folder is used. Commands set in Project >
 * Commands come before all of these, until DE ends. */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "DE.H"

/* ---- paths -------------------------------------------------------------------- */

static int absolute(const char *p)
{
    return p[0] == '/' || p[0] == '\\' || (isalpha((unsigned char)p[0]) && p[1] == ':');
}

/* dir and name as one path, DE_PATH long. A name that is already absolute
 * is the path as it is. The Open dialog uses this too. */
void path_join(const char *dir, const char *name, char *out)
{
    size_t n;
    if (absolute(name) || !dir[0]) {
        snprintf(out, DE_PATH, "%s", name);
        return;
    }
    n = strlen(dir);
    snprintf(out, DE_PATH, "%s%s%s", dir, n && (dir[n - 1] == '/' || dir[n - 1] == '\\') ? "" : "/", name);
}

static void dir_of(const char *path, char *out)
{
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
    if (b > a)
        a = b;
    if (!a) {
        snprintf(out, DE_PATH, "%s", isalpha((unsigned char)path[0]) && path[1] == ':' ? "" : ".");
        if (!out[0])
            snprintf(out, DE_PATH, "%.2s", path);
        return;
    }
    if (a == path || (a == path + 2 && path[1] == ':'))
        a++;                            /* the root: keep its slash */
    snprintf(out, DE_PATH, "%.*s", (int)(a - path), path);
}

static long mtime_of(const char *path)
{
    struct stat st;
    return stat(path, &st) ? -1 : (long)st.st_mtime;
}

/* A file's first n bytes as a number (-1: it is shorter, or not there). */
static long head_sum(const char *path, long n)
{
    FILE *f = fopen(path, "rb");
    unsigned long h = 2166136261u;
    long i;
    int c = 0;
    if (!f)
        return -1;
    for (i = 0; i < n && (c = getc(f)) != EOF; i++)
        h = (h ^ (unsigned char)c) * 16777619u;
    fclose(f);
    return i < n ? -1 : (long)(h & 0x7FFFFFFFL);
}

static long size_of(const char *path)
{
    struct stat st;
    return stat(path, &st) ? 0 : (long)st.st_size;
}

static void msgs_read(const char *t, const char *dir, const char *log, long from);

int is_dir(const char *path)
{
    struct stat st;
    return !stat(path, &st) && S_ISDIR(st.st_mode);
}

/* Is the name readdir just gave a folder? The listing says so itself
 * (d_type, from DOS's own answer for the folder), so the disk isn't asked
 * again: under DOSBox-X each stat costs some 3 ms, and a list of forty
 * names took an eighth of a second to come up. path is for a system whose
 * listing doesn't say. */
int is_dir_entry(const struct dirent *e, const char *path)
{
#ifdef DT_DIR
    if (e->d_type == DT_DIR) return 1;
    if (e->d_type == DT_REG) return 0;
#else
    (void)e;
#endif
    return is_dir(path);
}

/* A source file's name, as compilers say them. */
static int is_source(const char *name)
{
    const char *base = base_name(name);
    if (!*name || strchr(name, ' '))
        return 0;
    if (eq_nocase(base, "MAKEFILE") || eq_nocase(base, "GNUMAKEFILE"))
        return 1;
    /* (TCC: the C++ library's template code; <vector> is a file called
     * vector, which lang_of knows by its folder) */
    return ext_is(name, " C H CPP CXX CC HPP HH HXX TCC ASM INC S NAS MAC PAS PP LPR DPR BAS BI MAK MK ")
        || (!strchr(base, '.') && lang_of(name) == L_CPP);
}

/* ---- the project --------------------------------------------------------------- */

#define OVERRIDES 8
static struct { char dir[DE_PATH], build[160], run[160]; int has_build, has_run; } over[OVERRIDES];
static int nover;

static void ini_read(const char *path, Project *p, char *build_on, int bsize, char *build, char *run)
{
    FILE *f = fopen(path, "r");
    char line[256];
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='), *k = line, *v, *e;
        if (!eq || line[0] == '#' || line[0] == ';' || line[0] == '[')
            continue;
        *eq = 0;
        v = eq + 1;
        while (*k == ' ' || *k == '\t') k++;
        for (e = eq; e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) ;
        *e = 0;
        while (*v == ' ' || *v == '\t') v++;
        for (e = v + strlen(v); e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'); e--) ;
        *e = 0;
        if (!strcmp(k, "name")) snprintf(p->name, sizeof p->name, "%s", v);
        else if (!strcmp(k, "build_on")) snprintf(build_on, bsize, "%s", v);
        else if (!strcmp(k, "build")) snprintf(build, 160, "%s", v);
        else if (!strcmp(k, "run")) snprintf(run, 160, "%s", v);
        else if (!strcmp(k, "output")) snprintf(p->output, sizeof p->output, "%s", v);
        else if (!strcmp(k, "debug")) snprintf(p->debug, sizeof p->debug, "%s", v);
    }
    fclose(f);
}

static int find_ini(const char *start, char *dir, char *ini)
{
    char d[DE_PATH], up[DE_PATH];
    snprintf(d, sizeof d, "%s", start);
    for (;;) {
        path_join(d, "project.ini", ini);
        if (mtime_of(ini) >= 0) {
            snprintf(dir, DE_PATH, "%s", d);
            return 1;
        }
        path_join(d, "PROJECT.INI", ini);
        if (mtime_of(ini) >= 0) {
            snprintf(dir, DE_PATH, "%s", d);
            return 1;
        }
        dir_of(d, up);
        if (!strcmp(up, d) || !up[0] || !strcmp(up, "."))
            return 0;
        snprintf(d, sizeof d, "%s", up);
    }
}

/* What proj_find last read from the disk, and for which folder. Finding a
 * project asks the disk for project.ini in the file's folder and each one
 * above it, reads it, then asks for BUILD.BAT: a few milliseconds, and the
 * Files panel asks at every key. So the answer is kept for three seconds,
 * and dropped at once (proj_forget) when DE saves a file or a program has
 * run: the only ways the answer changes while DE is running. */
static struct { char start[DE_PATH]; Project p; long at; int ok; } kept;

/* A count of the times DE itself changed the disk, or a program it ran
 * may have: what is remembered of other files (SYMBOLS.C's definitions)
 * is checked against the disk again once it has moved on. */
unsigned disk_gen;

void disk_changed(void) { disk_gen++; }

void proj_forget(void) { kept.ok = 0; disk_gen++; }

void proj_find(Buffer *b, Project *p)
{
    char start[DE_PATH], ini[DE_PATH], t[DE_PATH], build_on[16] = "", build[160] = "", run[160] = "";
    int i;
    long now = plat_ms();
    memset(p, 0, sizeof *p);
    if (b && b->path[0]) {
        plat_fullpath(b->path, t);
        dir_of(t, start);
    } else if (!getcwd(start, sizeof start))
        snprintf(start, sizeof start, ".");
    if (kept.ok && !strcmp(kept.start, start) && now >= kept.at && now - kept.at < 3000) {
        *p = kept.p;
        goto overrides;
    }
    snprintf(p->dir, sizeof p->dir, "%s", start);
    if (find_ini(start, p->dir, ini)) {
        ini_read(ini, p, build_on, sizeof build_on, build, run);
        if (eq_nocase(build_on, "dos") && build[0]) {
            snprintf(p->build, sizeof p->build, "%s", build);
            p->build_from = "project.ini";
        }
        if (run[0]) {
            snprintf(p->run, sizeof p->run, "%s", run);
            p->run_from = "project.ini";
        }
    }
    path_join(p->dir, "BUILD.BAT", t);
    if (!p->build[0] && mtime_of(t) >= 0) {
        snprintf(p->build, sizeof p->build, "BUILD.BAT");
        p->build_from = "BUILD.BAT";
    }
    snprintf(kept.start, sizeof kept.start, "%s", start);
    kept.p = *p;
    kept.at = now;
    kept.ok = 1;
overrides:
    for (i = 0; i < nover; i++)
        if (ed_same_path(over[i].dir, p->dir)) {
            if (over[i].has_build) {
                snprintf(p->build, sizeof p->build, "%s", over[i].build);
                p->build_from = "Commands";
            }
            if (over[i].has_run) {
                snprintf(p->run, sizeof p->run, "%s", over[i].run);
                p->run_from = "Commands";
            }
        }
}

/* What a file on its own might be built and run with, in the Workbench. */
static void guess(Buffer *b, char *build, char *run)
{
    char name[16], *dot;
    const char *base = b->path[0] ? base_name(b->path) : "";
    build[0] = run[0] = 0;
    snprintf(name, sizeof name, "%s", base);
    if ((dot = strrchr(name, '.')) != NULL)
        *dot = 0;
    if (!base[0])
        return;
    switch (b->lang) {
    case L_C:
        snprintf(build, 160, "gcc -Wall -g -o %s.EXE -x c %s", name, base);
        snprintf(run, 160, "%s.EXE", name);
        break;
    /* gpp is DJGPP's g++. -x c++, as GCC takes .CC and .CXX for C++ only
     * when they are in lower case. */
    case L_CPP:
        snprintf(build, 160, "gpp -Wall -g -o %s.EXE -x c++ %s", name, base);
        snprintf(run, 160, "%s.EXE", name);
        break;
    case L_ASM:
        snprintf(build, 160, "nasm -f bin -o %s.COM %s", name, base);
        snprintf(run, 160, "%s.COM", name);
        break;
    case L_PASCAL:
        snprintf(build, 160, "fpc -g %s", base);
        snprintf(run, 160, "%s.EXE", name);
        break;
    case L_BATCH:
        snprintf(run, 160, "%s", base);
        break;
    }
}

void proj_commands(void)
{
    Project p;
    char build[160], run[160], label[80], gb[160], gr[160];
    int i;
    proj_find(B_CUR, &p);
    guess(B_CUR, gb, gr);
    snprintf(build, sizeof build, "%s", p.build[0] ? p.build : gb);
    snprintf(label, sizeof label, "Build with%s%s", p.build_from ? " (now from " : "", p.build_from ? p.build_from : "");
    if (p.build_from)
        strcat(label, ")");
    if (!input_box("Project commands", label, build, sizeof build))
        return;
    snprintf(run, sizeof run, "%s", p.run[0] ? p.run : gr);
    snprintf(label, sizeof label, "Run with%s%s", p.run_from ? " (now from " : "", p.run_from ? p.run_from : "");
    if (p.run_from)
        strcat(label, ")");
    if (!input_box("Project commands", label, run, sizeof run))
        return;
    for (i = 0; i < nover && !ed_same_path(over[i].dir, p.dir); i++)
        ;
    if (i == nover) {
        if (nover == OVERRIDES)
            memmove(&over[0], &over[1], (OVERRIDES - 1) * sizeof over[0]);
        else
            nover++;
        i = nover - 1;
        memset(&over[i], 0, sizeof over[i]);
        snprintf(over[i].dir, sizeof over[i].dir, "%s", p.dir);
    }
    if (strcmp(build, p.build)) {
        snprintf(over[i].build, sizeof over[i].build, "%s", build);
        over[i].has_build = 1;
    }
    if (strcmp(run, p.run)) {
        snprintf(over[i].run, sizeof over[i].run, "%s", run);
        over[i].has_run = 1;
    }
    ed_message(0, "F9 builds with: %s", build[0] ? build : "(nothing)");
}

/* The time of the newest source (or .BAT or .INI) file in a folder and the
 * folders under it, 3 deep; best if none is newer. */
static long newest(const char *dir, int depth, long best)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    char p[DE_PATH];
    if (!d)
        return best;
    while ((e = readdir(d)) != NULL) {
        long t;
        if (e->d_name[0] == '.')
            continue;
        path_join(dir, e->d_name, p);
        if (is_dir_entry(e, p)) {
            if (depth < 3 && !eq_nocase(e->d_name, "OBJ"))   /* (a build's objects: not sources) */
                best = newest(p, depth + 1, best);
            continue;
        }
        if (!is_source(e->d_name) && !ext_is(e->d_name, " BAT INI "))
            continue;
        if ((t = mtime_of(p)) > best)
            best = t;
    }
    closedir(d);
    return best;
}

/* Is the output newer than every source in the project? */
static int up_to_date(const Project *p)
{
    char out[DE_PATH];
    long t;
    if (!p->output[0])
        return 0;
    path_join(p->dir, p->output, out);
    if ((t = mtime_of(out)) < 0)
        return 0;
    return newest(p->dir, 0, -1) <= t;
}

/* The file to catch a build's output in: in TMP (T:\ in DOSDev). */
static void log_path(const Project *p, char *out)
{
    const char *tmp = getenv("TMP");
    if (!tmp || !*tmp)
        tmp = getenv("TEMP");
    path_join(tmp && *tmp ? tmp : p->dir, "DEBUILD.TMP", out);
}

static void first_word(const char *cmd, char *out, int size)
{
    int n = 0;
    while (*cmd == ' ')
        cmd++;
    while (cmd[n] && cmd[n] != ' ' && n < size - 1)
        n++;
    snprintf(out, size, "%.*s", n, cmd);
}

/* The projects with a file saved since DE last built them well: their
 * Ctrl-F9 builds first, whatever the clocks say. */
static char saved_in[16][DE_PATH];
static int nsaved;
static const char *ran_after = "";     /* "Built, then ran: " when Ctrl-F9 built first */

static int saved_since(const char *dir)
{
    int i;
    for (i = 0; i < nsaved; i++)
        if (ed_same_path(saved_in[i], dir))
            return i;
    return -1;
}

void proj_saved(Buffer *b)
{
    Project p;
    proj_find(b, &p);
    if (saved_since(p.dir) < 0) {
        if (nsaved == 16)
            memmove(saved_in[0], saved_in[1], sizeof saved_in - sizeof saved_in[0]), nsaved--;
        snprintf(saved_in[nsaved++], DE_PATH, "%s", p.dir);
    }
}

/* A build known good: the project's saves are in it. */
static void built_well(const char *dir)
{
    int i = saved_since(dir);
    if (i >= 0) {
        memmove(saved_in[i], saved_in[i + 1], (size_t)(nsaved - i - 1) * sizeof saved_in[0]);
        nsaved--;
    }
}

/* A program ended with an error: if the screen it left has DJGPP's
 * traceback ("Call frame traceback EIPs:"), SYMIFY turns it into places,
 * and the first in the project is shown and gone to. 1 if so. */
static int in_folder(const char *path, const char *dir, int deep);

static int crash_place(const Project *p, const char *program, char *file, int *at)
{
    static char screen[132 * 61];
    char in[DE_PATH], out[DE_PATH], cmd[DE_PATH * 3], line[300], full[DE_PATH];
    const char *tmp = getenv("TMP");
    FILE *f;
    int found = 0, lno = 0;
    if (plat_user_text(screen, sizeof screen) <= 0 || !strstr(screen, "Call frame traceback EIPs:"))
        return 0;
    if (!tmp || !*tmp)
        tmp = getenv("TEMP");
    path_join(tmp && *tmp ? tmp : p->dir, "DESYMI.TMP", in);
    path_join(tmp && *tmp ? tmp : p->dir, "DESYMO.TMP", out);
    if (!(f = fopen(in, "w")))
        return 0;
    fputs(screen, f);
    fclose(f);
    remove(out);
    snprintf(cmd, sizeof cmd, "symify -i \"%s\" -o \"%s\" %s", in, out, program);
    log_path(p, line);
    plat_exec(cmd, line);               /* (into a log: DE's screen stays) */
    proj_forget();
    remove(line);
    remove(in);
    if (!(f = fopen(out, "r")))
        return 0;
    while (!found && fgets(line, sizeof line, f)) {
        /* SYMIFY's line, as DJGPP's writes it (seen in DOS):
         *   0x00001714 main+43, file d:/crash/MAIN.C, line 7 */
        char *s = strstr(line, ", file "), *e2, name[DE_PATH];
        if (s && (e2 = strstr(s + 7, ", line ")) != NULL && e2 - (s + 7) < (int)sizeof name
            && sscanf(e2, ", line %d", &lno) == 1) {
            snprintf(name, sizeof name, "%.*s", (int)(e2 - (s + 7)), s + 7);
            path_join(p->dir, name, full);
            if (mtime_of(full) >= 0 && in_folder(full, p->dir, 1)) {   /* (a library's file outside: not the place) */
                snprintf(file, DE_PATH, "%s", full);
                *at = lno;
                found = 1;
            }
        }
    }
    fclose(f);
    remove(out);
    return found;
}

/* DOSDev's menu started DE (DOSDEV_BACK=1), not the program DE runs now:
 * that one comes back to DE, so it must show its one Exit, not DOSDev's
 * two. DOSDEV_BACK is empty while it runs, and as it was after (putenv
 * keeps the strings: they are static). As TK's tk_exec. */
static char back_was[48];
static int back_had;

static void back_off(void)
{
    static char none[] = "DOSDEV_BACK=";
    const char *b = getenv("DOSDEV_BACK");
    back_had = b && strlen(b) < sizeof back_was - 13;
    if (back_had) {
        char was[32];
        strcpy(was, b);                /* (b may be in back_was itself, from the last time) */
        snprintf(back_was, sizeof back_was, "DOSDEV_BACK=%s", was);
        putenv(none);
    }
}

static void back_on(void)
{
    if (back_had)
        putenv(back_was);
    back_had = 0;
}

/* Runs cmd in the project's folder: its run command, or its debug one. */
static void run_cmd(const Project *p, const char *cmd)
{
    char old[DE_PATH], what[64], file[DE_PATH];
    int st, crashed, lno = 0;
    if (!getcwd(old, sizeof old))
        old[0] = 0;
    if (chdir(p->dir)) {
        ed_message(1, "Can't go to %s.", p->dir);
        return;
    }
    back_off();
    st = plat_exec(cmd, NULL);
    proj_forget();
    first_word(cmd, what, sizeof what);
    /* a crash's place: SYMIFY reads the project's program, from its folder */
    crashed = st > 0 && crash_place(p, p->output[0] ? p->output : what, file, &lno);
    back_on();
    if (old[0] && chdir(old)) {
        /* the folder went away: carry on */
    }
    scr_sync();                 /* it may have left the screen another size */
    if (crashed && ed_jump(file, lno, 0) == 0)   /* (after: the file is shown at DE's size) */
        ed_message(1, "%.40s crashed (exit code %d) at %s, line %d.", p->output[0] ? p->output : what, st, base_name(file), lno);
    if (st < 0)
        ed_message(1, "Couldn't start %s.", what);
    else if (st > 0 && !crashed)
        ed_message(0, "%s%s ended, exit code %d. Alt-F5 shows its screen.", ran_after, what, st);
    else if (st > 0)
        ;                               /* (crash_place said where) */
    else
        ed_message(0, "%s%s ended. Alt-F5 shows its screen.", ran_after, what);
    ran_after = "";
    ed_check_disk();            /* it may have written a file that is open */
}

static void run_it(const Project *p) { run_cmd(p, p->run); }

/* What comes after a build: 1 runs the program, 2 debugs it. */
/* ---- what the build is for: BUILD.MK's FOR line ---------------------------------
 *
 * FOR = debugging: DOSDev's build adds -O0, so nothing is optimised and
 * a debugger finds every variable and every line. FOR = speed, or no
 * FOR line: the -O in the project's flags counts. The line is the
 * project's own, in a file of its own: DE only reads and rewrites it. */

/* 1: debugging. 0: speed, or not said. -1: the project has no BUILD.MK. */
int proj_build_for(const Project *p)
{
    char path[DE_PATH], line[200], key[8], val[32];
    FILE *f;
    int r = 0;
    path_join(p->dir, "BUILD.MK", path);
    if (!(f = fopen(path, "rb"))) return -1;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, " %7[A-Za-z] = %31s", key, val) == 2 && !strcmp(key, "FOR"))
            r = !strcmp(val, "debugging");
    fclose(f);
    return r;
}

/* Writes the FOR line: in place of the one there, or as a new last line.
 * 1 if BUILD.MK now says it. */
int proj_set_build_for(const Project *p, int debugging)
{
    char path[DE_PATH], line[200], key[8];
    char *all, *out;
    const char *nl = "\n";
    FILE *f;
    long size;
    int done = 0;
    path_join(p->dir, "BUILD.MK", path);
    if (!(f = fopen(path, "rb"))) return 0;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    rewind(f);
    all = malloc((size_t)size + 1);
    out = malloc((size_t)size + 80);
    if (!all || !out || size < 0) {
        free(all); free(out); fclose(f);
        return 0;
    }
    all[fread(all, 1, (size_t)size, f)] = 0;
    if (strstr(all, "\r\n")) nl = "\r\n";
    rewind(f);
    out[0] = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " %7[A-Za-z] =", key) == 1 && !strcmp(key, "FOR") && strchr(line, '=')) {
            if (!done) sprintf(out + strlen(out), "FOR    = %s%s", debugging ? "debugging" : "speed", nl);
            done = 1;
        } else {
            strcat(out, line);
        }
    }
    fclose(f);
    if (!done) {
        if (out[0] && out[strlen(out) - 1] != '\n') strcat(out, nl);
        sprintf(out + strlen(out), "FOR    = %s%s", debugging ? "debugging" : "speed", nl);
    }
    done = 0;
    if ((f = fopen(path, "wb")) != NULL) {
        done = fwrite(out, 1, strlen(out), f) == strlen(out);
        if (fclose(f)) done = 0;
    }
    free(all);
    free(out);
    return done;
}

/* Project > Build for...: the choice, by hand. */
void proj_build_for_ask(void)
{
    static const char *const b[] = { "~D~ebugging", "~S~peed", "Cancel" };
    Project p;
    char q[300];
    int now, k;
    proj_find(B_CUR, &p);
    now = p.dir[0] ? proj_build_for(&p) : -1;
    if (now < 0) {
        ed_message(1, "This project has no BUILD.MK: its own build command and flags decide how it is built.");
        return;
    }
    snprintf(q, sizeof q, "This project is built for %s.\n\nDebugging: nothing optimised, so the debugger (Alt-F9) shows every "
             "variable and line. Speed: the compiler's optimiser on, for the program you hand on.",
             now ? "debugging" : "speed");
    k = msg_box("Build for", q, b, 3, 0);
    if ((k != 0 && k != 1) || (k == 0) == now) return;
    if (!proj_set_build_for(&p, k == 0)) {
        ed_message(1, "BUILD.MK couldn't be written.");
        return;
    }
    ed_message(0, "Built for %s from now on: F9 builds it.", k == 0 ? "debugging" : "speed");
}

static int no_ask, force_build;
static void build_with(int then_run, int all);

static void after(const Project *p, int then)
{
    char cmd[200], what[64];
    if (then == 3) {                    /* DE's own debugger; the program is DE's child, not DOSDev's */
        int again;
        back_off();
        again = dbg_start(p, !no_ask);
        back_on();
        if (again && proj_set_build_for(p, 1)) {       /* built for speed: once more, for debugging */
            no_ask = force_build = 1;
            build_with(3, 0);
            no_ask = force_build = 0;
        }
        return;
    }
    first_word(p->debug, what, sizeof what);
    if (then == 2 && (strstr(what, "gdb") || strstr(what, "GDB")))
        plat_exec_say("DE: if the program stops in a graphics mode, GDB's text is hard to read there.");
    run_cmd(p, then == 2 ? marks_debug(p->dir, p->debug, cmd, sizeof cmd) : p->run);   /* GDB: with the breakpoints */
    if (then == 2 && marks_debug_note())
        ed_message(0, "%s", marks_debug_note());
}

void proj_debug(void)
{
    Project p;
    proj_find(B_CUR, &p);
    if (!p.debug[0]) {
        ed_message(1, "Nothing to debug with: add a debug = line to project.ini.");
        return;
    }
    proj_build(2);
}

/* DOSDev 0.21.2's incremental BUILD.BAT (DJGPP's make, objects in OBJ):
 * what DE reads of it, all here, as its contract (BUILD-CONTRACT) says.
 * Its exit code is not to be trusted under COMMAND.COM (system() gives 0
 * when make failed): the lines it prints say how it went. A BUILD.BAT
 * without the marker is built as before (the program's time says). */
#define BB_MARKER  "REM dosdev-build: 2"        /* a line of BUILD.BAT, in its first BB_LINES */
#define BB_LINES   5
#define BB_ALL     " ALL"                       /* added to the build command: build everything */
#define BB_PREFIX  "dosdev-build: "             /* its last line starts so, then: */
#define BB_OK      "ok, "                       /* ... what it did ("built MAIN.EXE, compiled 1 of 9
                                                 * files", "MAIN.EXE is up to date, nothing to
                                                 * compile (9 files)"), shown as it is */
#define BB_FAILED  "failed"                     /* ... or this */

/* Is the project's build an incremental BUILD.BAT (the marker in it)? */
static int incremental(const Project *p)
{
    char bat[DE_PATH], line[200];
    const char *s;
    FILE *f;
    int yes = 0, n;
    for (s = p->build; *s && !(toupper((unsigned char)s[0]) == 'B' && toupper((unsigned char)s[1]) == 'U'
                               && toupper((unsigned char)s[2]) == 'I' && toupper((unsigned char)s[3]) == 'L'
                               && toupper((unsigned char)s[4]) == 'D'); s++)
        ;                               /* (BUILD, BUILD.BAT, CALL BUILD ...) */
    if (!*s)
        return 0;
    path_join(p->dir, "BUILD.BAT", bat);
    if (!(f = fopen(bat, "r")))
        return 0;
    for (n = 0; !yes && n < BB_LINES && fgets(line, sizeof line, f); n++)
        yes = strstr(line, BB_MARKER) != NULL;
    fclose(f);
    return yes;
}

/* Its last line in a build's log: 1 ok, 2 failed, 0 none; what it did in
 * did, as it says it. */
static int bb_said(const char *log, char *did, int size)
{
    char line[300];
    FILE *f = fopen(log, "r");
    int how = 0;
    did[0] = 0;
    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *s = strstr(line, BB_PREFIX);
        if (!s)
            continue;
        s += strlen(BB_PREFIX);
        s[strcspn(s, "\r\n")] = 0;
        did[0] = 0;
        if (!strncmp(s, BB_OK, strlen(BB_OK))) {
            how = 1;
            snprintf(did, size, "%s", s + strlen(BB_OK));
        } else if (!strcmp(s, BB_FAILED))
            how = 2;
        else
            how = 0;
    }
    fclose(f);
    return how;
}

static void build_with(int then_run, int all);

static int msgs_make_lines(void);
static int msgs_total(void);

void proj_build(int then_run) { build_with(then_run, 0); }

/* Project > Rebuild all: an incremental BUILD.BAT builds everything. */
void proj_rebuild(void)
{
    Project p;
    proj_find(B_CUR, &p);
    if (!p.build[0] || !incremental(&p)) {
        ed_message(1, "This project's build makes everything each time: F9 is a full build.");
        return;
    }
    build_with(0, 1);
}

static void build_with(int then_run, int all)
{
    Project p;
    char log[DE_PATH], old[DE_PATH], other[DE_PATH], t[DE_PATH + 40], cmd[DE_PATH + 8], did[100];
    long start, was, sum, from;
    int st, errors, warnings, made, inc, bb, n0;
    session_save();             /* so a crash loses little */
    proj_find(B_CUR, &p);
    if (!p.build[0]) {
        if (then_run >= 2 || (then_run && p.run[0])) {
            after(&p, then_run);    /* nothing to build: just run it */
            return;
        }
        proj_commands();
        proj_find(B_CUR, &p);
        if (!p.build[0])
            return;
    }
    if (ed_save_all()) {
        ed_message(1, "Not every file could be saved, so nothing was built.");
        return;
    }
    if (!force_build && (then_run >= 2 || (then_run && p.run[0])) && up_to_date(&p) && saved_since(p.dir) < 0) {
        after(&p, then_run);
        return;
    }
    inc = incremental(&p);
    snprintf(cmd, sizeof cmd, "%s%s", p.build, all && inc ? BB_ALL : "");
    snprintf(t, sizeof t, "%.70s", cmd);
    busy_box("Building", t, p.name[0] ? p.name : base_name(p.dir));
    busy_seconds();
    log_path(&p, log);
    if (!getcwd(old, sizeof old))
        old[0] = 0;
    if (chdir(p.dir)) {
        ed_message(1, "Can't go to %s.", p.dir);
        return;
    }
    path_join(p.dir, "BUILD.LOG", other);
    was = size_of(other);              /* (Free Pascal's -Fe adds to it: only what comes after is this build's) */
    sum = head_sum(other, was);
    start = (long)time(NULL);
    st = plat_exec(cmd, log);
    proj_forget();
    if (old[0] && chdir(old)) {
        /* carry on */
    }
    hint_reset();               /* generated headers may have changed */
    ed_check_disk();            /* a build may rewrite a file that is open */
    if (opt_suggest) sug_headers(B_CUR);
    msgs_set("Build", p.dir, log);
    bb = inc ? bb_said(log, did, sizeof did) : 0;
    remove(log);
    /* Free Pascal writes its errors to BUILD.LOG itself (-Fe) */
    if (mtime_of(other) >= start - 2) {
        /* from where it was only when it grew with its start as it was (a
         * build adding to it), and something is found after or the build
         * went well; else whole */
        from = was > 0 && size_of(other) > was && head_sum(other, was) == sum ? was : 0;
        n0 = msgs_total();
        msgs_read(NULL, p.dir, other, from);
        path_join(p.dir, p.output, t);
        if (from && msgs_total() == n0 && (bb ? bb != 1 : p.output[0] ? mtime_of(t) < start - 2 : st != 0))
            msgs_read(NULL, p.dir, other, 0);   /* (nothing new, and it went wrong: the log was made afresh) */
    }
    errors = msgs_count(M_ERROR);
    warnings = msgs_count(M_WARNING);
    if (bb) {                           /* the incremental BUILD.BAT's own word */
        errors -= msgs_make_lines();    /* (make's "*** Error 1" after a compiler's error: not one more) */
        path_join(p.dir, p.output, t);
        made = bb == 1 && (!p.output[0] || mtime_of(t) >= 0);
        if (bb == 2 && !errors) {
            msgs_add("The build says it failed: F7's lines above say why, or BUILD.LOG.", NULL, 0, 0, M_ERROR);
            errors = 1;
        }
    } else if (p.output[0]) {
        path_join(p.dir, p.output, t);
        made = mtime_of(t) >= start - 2;
    } else
        made = st == 0;
    if (st < 0) {
        ed_message(1, "Couldn't start: %s", p.build);
        return;
    }
    if (errors || !made) {
        if (!errors) {
            snprintf(t, sizeof t, "%s wasn't made.", p.output[0] ? p.output : "Nothing");
            if (!p.output[0])
                snprintf(t, sizeof t, "The build ended with exit code %d.", st);
            msgs_add(t, NULL, 0, 0, M_ERROR);
            errors = 1;
        }
        ed_message(1, "The build failed: %d error%s, %d warning%s.", errors, errors == 1 ? "" : "s",
                   warnings, warnings == 1 ? "" : "s");
        msgs_list();
        return;
    }
    built_well(p.dir);                  /* (only now: a failed build leaves the next Ctrl-F9 building) */
    if (bb && did[0] && !all)
        did[0] = (char)toupper((unsigned char)did[0]);
    if (bb && did[0] && warnings)
        ed_message(0, "%s%s, with %d warning%s: F7 lists them, F8 goes to each.", all ? "Rebuilt all: " : "", did,
                   warnings, warnings == 1 ? "" : "s");
    else if (bb && did[0])
        ed_message(0, "%s%s.", all ? "Rebuilt all: " : "", did);
    else if (warnings)
        ed_message(0, "Built%s%s, with %d warning%s: F7 lists them, F8 goes to each.", p.output[0] ? " " : "",
                   p.output, warnings, warnings == 1 ? "" : "s");
    else
        ed_message(0, "Built%s%s: no errors, no warnings.", p.output[0] ? " " : "", p.output);
    ran_after = "Built, then ran: ";
    if (then_run >= 2)
        after(&p, then_run);            /* 2: the debug command; 3: DE's debugger */
    else if (then_run) {
        if (!p.run[0]) {
            proj_commands();
            proj_find(B_CUR, &p);
        }
        if (p.run[0])
            run_it(&p);
    }
    ran_after = "";
}

/* ---- what compilers say ----------------------------------------------------------- */

static int word_is(const char *s, const char *w)
{
    size_t n = strlen(w);
    size_t i;
    for (i = 0; i < n; i++)
        if (tolower((unsigned char)s[i]) != w[i])
            return 0;
    return !isalpha((unsigned char)s[n]);
}

/* The kind a word starts: error, warning ... and how long the word is. */
static int kind_at(const char *s, int *len)
{
    static const struct { const char *w; int kind; } words[] = {
        { "fatal error", M_ERROR }, { "error", M_ERROR }, { "fatal", M_ERROR }, { "warning", M_WARNING },
        { "note", M_NOTE }, { "hint", M_NOTE },
    };
    int i;
    for (i = 0; i < (int)(sizeof words / sizeof words[0]); i++)
        if (word_is(s, words[i].w)) {
            *len = (int)strlen(words[i].w);
            if (s[*len] == '!')
                (*len)++;               /* Watcom: Error! */
            return words[i].kind;
        }
    return -1;
}

static int number(const char **p)
{
    int n = 0;
    if (!isdigit((unsigned char)**p))
        return -1;
    while (isdigit((unsigned char)**p))
        n = n * 10 + *(*p)++ - '0';
    return n;
}

/* After the kind word: "E1009: text", "3: text", ": text" ... the text. */
static const char *text_after(const char *s)
{
    const char *c = strchr(s, ':');
    if (!c)
        return s;
    c++;
    while (*c == ' ')
        c++;
    return c;
}

static int file_at(const char *s, const char *end, char *file, int fsize)
{
    int n = (int)(end - s);
    if (n <= 0 || n >= fsize)
        return 0;
    memcpy(file, s, n);
    file[n] = 0;
    return is_source(file);
}

/* One line of a compiler's output: is it an error, a warning ..., and where?
 * Returns 1 with the file, line and column (0: none) when it says where.
 *   GCC, NASM:            MAIN.C:12:5: error: expected ';' before '}' token
 *   G++, on templates:    MAIN.CPP:7:24:   required from here       (a note)
 *   Open Watcom:          MAIN.C(12): Error! E1009: Expecting ';' but found '}'
 *   Free Pascal:          MAIN.PAS(12,5) Error: Identifier not found "X"
 *   Turbo Pascal:         MAIN.PAS(12): Error 3: Unknown identifier.
 *   JWasm, MASM:          MAIN.ASM(7) : Error A2008: syntax error
 *   Turbo C, Borland C++: Error MAIN.C 12: Undefined symbol 'x' in function main */
int msg_parse(const char *line, int *kind, char *file, int fsize, int *lno, int *col, const char **text)
{
    const char *s = line, *p, *e;
    int len, k;
    *kind = M_TEXT;
    *lno = *col = 0;
    *text = line;
    file[0] = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    /* GCC 9 and later show the line itself, as "  12 |     x = y;", and a
     * line of ^ under it: text, whatever the line says (it may say error:) */
    for (p = s; isdigit((unsigned char)*p); p++)
        ;
    while (*p == ' ')
        p++;
    if (*p == '|')
        return 0;
    /* ld names the object first: MAIN.O:d:/weather/MAIN.C:10: first defined here */
    p = s + (isalpha((unsigned char)s[0]) && s[1] == ':' ? 2 : 0);   /* (D:/ccd3hWzV.o: in DOS) */
    while (*p && *p != ':' && *p != ' ')
        p++;
    if (*p == ':' && p - s > 2 && (!strncmp(p - 2, ".o", 2) || !strncmp(p - 2, ".O", 2))
        && p[1] && p[1] != ' ' && !isdigit((unsigned char)p[1]))
        s = p + 1;
    /* Turbo C: the kind first */
    if ((k = kind_at(s, &len)) >= 0 && s[len] == ' ') {
        p = s + len + 1;
        e = strchr(p, ' ');
        if (e && file_at(p, e, file, fsize)) {
            const char *q = e + 1;
            int n = number(&q);
            if (n > 0 && *q == ':') {
                *kind = k;
                *lno = n;
                *text = q[1] == ' ' ? q + 2 : q + 1;
                return 1;
            }
        }
    }
    /* the file first: past a drive's colon, to ( or : */
    p = s;
    if (isalpha((unsigned char)p[0]) && p[1] == ':' && (p[2] == '\\' || p[2] == '/'))
        p += 2;
    while (*p && *p != '(' && *p != ':' && *p != ' ')
        p++;
    if (*p == '(' && file_at(s, p, file, fsize)) {
        const char *q = p + 1;
        int n = number(&q), c = 0;
        if (*q == ',') {
            q++;
            c = number(&q);
        }
        if (n > 0 && *q == ')') {
            q++;
            while (*q == ' ' || *q == ':')
                q++;
            if ((k = kind_at(q, &len)) >= 0) {
                *kind = k;
                *lno = n;
                *col = c > 0 ? c : 0;
                *text = text_after(q + len);
                if (!**text)
                    *text = q;
                return 1;
            }
        }
    }
    if (*p == ':' && file_at(s, p, file, fsize)) {
        const char *q = p + 1;
        int n = number(&q), c = 0;
        if (n > 0 && *q == ':') {
            q++;
            if (isdigit((unsigned char)*q)) {
                const char *r = q;
                c = number(&r);
                if (*r == ':')
                    q = r + 1;
                else
                    c = 0;
            }
            while (*q == ' ')
                q++;
            if ((k = kind_at(q, &len)) >= 0 && q[len] == ':') {
                *kind = k;
                *lno = n;
                *col = c;
                *text = q[len + 1] == ' ' ? q + len + 2 : q + len + 1;
                return 1;
            }
            /* the linker: no kind word, the place all the same */
            if (!strncmp(q, "multiple definition of", 22) || !strncmp(q, "undefined reference to", 22)
                || !strncmp(q, "first defined here", 18)) {
                *kind = q[0] == 'f' ? M_NOTE : M_ERROR;
                *lno = n;
                *col = c;
                *text = q;
                return 1;
            }
            /* G++ on a template: where it was used, after the error it caused */
            if (!strncmp(q, "required from", 13) || !strncmp(q, "required by", 11)) {
                *kind = M_NOTE;
                *lno = n;
                *col = c;
                *text = q;
                return 1;
            }
        }
    }
    /* No place, but it says what happened. collect2's "ld returned 1 exit
     * status" only says the link failed: the error is the line before. */
    file[0] = 0;
    if (strstr(s, "collect2") && strstr(s, "ld returned"))
        ;
    else if (strstr(s, "undefined reference") || strstr(s, "error:") || strstr(s, "Error:") || strstr(s, "Error!")
        || strstr(s, "fatal error") || (!strncmp(s, "make", 4) && strstr(s, "***")))
        *kind = M_ERROR;
    else if (strstr(s, "warning:") || strstr(s, "Warning:") || strstr(s, "Warning!"))
        *kind = M_WARNING;
    return 0;
}

/* ---- the messages ---------------------------------------------------------------- */

#define MAXMSGS 2000
/* F7 switches lists. Both sets stay attached to their buffers, even
 * while F8 is stepping through the other one. */
typedef struct {
    Msg items[MAXMSGS];
    int count, current, omitted;
    char label[100];
} Results;

static Results build_log, matches;
static Results *results = &build_log;
static char msgdir[DE_PATH];
static int msgdeep;

static int msgs_total(void) { return results->count; }

/* make's own "make: *** [OBJ/MAIN.O] Error 1" lines, made text: they
 * follow the compiler's error, they are not one more. How many. */
static int msgs_make_lines(void)
{
    int i, n = 0;
    for (i = 0; i < results->count; i++)
        if (results->items[i].kind == M_ERROR && !results->items[i].path && !strncmp(results->items[i].text, "make", 4) && strstr(results->items[i].text, "***")) {
            results->items[i].kind = M_TEXT;
            n++;
        }
    return n;
}

static void clear_list(Results *set, const char *t)
{
    int i;
    for (i = 0; i < set->count; i++) {
        free(set->items[i].text);
        free(set->items[i].path);
    }
    set->count = set->omitted = 0;
    set->current = -1;
    snprintf(set->label, sizeof set->label, "%.99s", t ? t : "Messages");
}

void msgs_clear(const char *t)
{
    results = &build_log;
    msgdir[0] = 0;
    clear_list(results, t);
    if (!t)
        clear_list(&matches, NULL);
}

void msgs_add(const char *text, const char *path, int line, int col, int kind)
{
    Msg *m;
    char *t;
    int i;
    if (results->count == MAXMSGS) {
        results->omitted++;
        return;
    }
    m = &results->items[results->count++];
    t = xstrdup(text);
    if (strlen(t) > MSG_MAX)
        strcpy(t + MSG_MAX - 3, "...");     /* (said whole up to MSG_MAX characters) */
    for (i = 0; t[i]; i++)
        if (t[i] == '\t' || (unsigned char)t[i] < 32)
            t[i] = ' ';
    m->text = t;
    m->path = path ? xstrdup(path) : NULL;
    m->line = line;
    m->col = col;
    m->kind = kind;
    m->shown = 0;
    m->hash = 0;
    m->gone = 0;
    m->stale = 0;
    m->b = NULL;
}

void msgs_shown_columns(void)
{
    int i;
    for (i = 0; i < results->count; i++)
        results->items[i].shown = 1;
}

static void goto_msg(const Msg *m)
{
    if (m->shown)
        ed_goto_shown(m->line + 1, m->col);
    else
        ed_goto(m->line + 1, m->col);
}

int msgs_count(int kind)
{
    const Results *set = kind == M_FOUND ? &matches : &build_log;
    int i, n = 0;
    for (i = 0; i < set->count; i++)
        if (set->items[i].kind == kind)
            n++;
    return n;
}

static unsigned line_hash(const Buffer *b, int l);

/* Point the messages at the files they're in that are open. */
static void attach_all(void)
{
    int i;
    for (i = 0; i < nfiles; i++)
        msgs_attach(files[i]);
}

static void msgs_attach_in(Results *set, Buffer *b)
{
    char full[DE_PATH];
    int i;
    if (!b->path[0] || !set->count)
        return;
    plat_fullpath(b->path, full);
    for (i = 0; i < set->count; i++)
        if (!set->items[i].b && set->items[i].path && ed_same_path(set->items[i].path, full)) {
            set->items[i].b = b;
            if (set->items[i].line < b->n)
                set->items[i].hash = line_hash(b, set->items[i].line);   /* the text it was about */
        }
}

void msgs_attach(Buffer *b)
{
    msgs_attach_in(&build_log, b);
    msgs_attach_in(&matches, b);
}

static void msgs_forget_in(Results *set, Buffer *b)
{
    int i;
    for (i = 0; i < set->count; i++)
        if (set->items[i].b == b)
            set->items[i].b = NULL;
}

void msgs_forget(Buffer *b)
{
    msgs_forget_in(&build_log, b);
    msgs_forget_in(&matches, b);
}

static void msgs_shift_in(Results *set, Buffer *b, int line, int delta)
{
    int i;
    if (!delta)
        return;
    for (i = 0; i < set->count; i++)
        if (set->items[i].b == b && set->items[i].line > line) {
            int was = set->items[i].line;
            set->items[i].line += delta;
            if (set->items[i].line < line) {
                set->items[i].line = line;     /* its line was deleted: the line it joined */
                set->items[i].gone = was - line;   /* (and where it was, for an undo) */
            }
        }
}

void msgs_shift(Buffer *b, int line, int delta)
{
    msgs_shift_in(&build_log, b, line, delta);
    msgs_shift_in(&matches, b, line, delta);
}

static unsigned line_hash(const Buffer *b, int l);

/* nl lines inserted at (l, c). Messages below move down with their lines.
 * One on line l itself: at column 0 its text may have gone down (Enter at
 * the start of the line) or stayed (an undo putting a deleted line back
 * above it, the message having waited on line l): it goes where its text
 * is, and down when its text is on neither (or on both: kept). */
static void msgs_inserted_in(Results *set, Buffer *b, int l, int c, int nl)
{
    int i;
    if (!nl)
        return;
    for (i = 0; i < set->count; i++) {
        Msg *m = &set->items[i];
        if (m->b != b || m->line < l)
            continue;
        if (m->line > l)
            m->line += nl;
        else if (m->gone > 0 && m->gone <= nl && m->hash == line_hash(b, l + m->gone))
            m->line = l + m->gone;    /* its deleted line put back (Ctrl-Z): there again */
        else if (c == 0 && l + nl < b->n) {
            int here = m->hash == line_hash(b, l), there = m->hash == line_hash(b, l + nl);
            if (there || !here)
                m->line += nl;
            if (here && there)
                m->line = l;          /* the same text on both: kept */
        }
        m->gone = 0;
    }
}

void msgs_inserted(Buffer *b, int l, int c, int nl)
{
    msgs_inserted_in(&build_log, b, l, c, nl);
    msgs_inserted_in(&matches, b, l, c, nl);
}

static int worse(int a, int b)
{
    static const int rank[] = { 0, 4, 3, 2, 1 };   /* text, error, warning, note, found */
    return rank[b] > rank[a] ? b : a;
}

/* A line's text as a number, the spaces and tabs at its end left out (so
 * trimming them on a save changes nothing). */
static unsigned line_hash(const Buffer *b, int l)
{
    const Line *L = &b->ln[l];
    unsigned h = 2166136261u;
    int i, n = L->len;
    while (n > 0 && (L->s[n - 1] == ' ' || L->s[n - 1] == '\t'))
        n--;
    for (i = 0; i < n; i++)
        h = (h ^ (unsigned char)L->s[i]) * 16777619u;
    return h;
}

/* A message is seen to when its line's text is not what it was when the
 * message came: typing on the line hides its mark, Ctrl-Z brings it back. */
int msgs_seen_to(const Msg *m)
{
    return m->kind != M_FOUND && m->b && m->line < m->b->n && line_hash(m->b, m->line) != m->hash;
}

void msgs_here(const Buffer *b)
{
    int i;
    for (i = 0; i < results->count; i++)
        if (results->items[i].b == b && results->items[i].line == b->cy && results->items[i].path) {
            results->current = i;
            return;
        }
}

const Msg *msgs_at(const Buffer *b, int line)
{
    const Msg *best = NULL;
    int i;
    for (i = 0; i < build_log.count; i++)
        if (build_log.items[i].b == b && build_log.items[i].line == line && build_log.items[i].path && !msgs_seen_to(&build_log.items[i])
            && (!best || worse(best->kind, build_log.items[i].kind) != best->kind))
            best = &build_log.items[i];
    return best;
}

/* A file saved with changes since the build: what the build said about
 * it may no longer be so (a missing ; marks the next line too, and that
 * mark stays when the ; is put back). Its marks fade: drawn in their
 * colour on the gutter's, not as a block; F7 and F8 still have them, and
 * the bottom line says they are from before the save. The next build's
 * messages are new. */
static void msgs_saved_in(Results *set, Buffer *b)
{
    int i;
    for (i = 0; i < set->count; i++)
        if (set->items[i].b == b)
            set->items[i].stale = 1;
}

void msgs_saved(Buffer *b)
{
    msgs_saved_in(&build_log, b);
    msgs_saved_in(&matches, b);
}

void msgs_marks(const Buffer *b, int top, int rows, unsigned char *kinds)
{
    int i;
    memset(kinds, M_TEXT, rows);
    for (i = 0; i < build_log.count; i++) {
        const Msg *m = &build_log.items[i];
        unsigned char *k;
        if (m->b != b || m->line < top || m->line >= top + rows || (m->kind != M_ERROR && m->kind != M_WARNING) || msgs_seen_to(m))
            continue;
        k = &kinds[m->line - top];
        if (!m->stale)               /* a fresh mark wins over a faded one */
            *k = (unsigned char)worse(*k & M_STALE ? M_TEXT : *k, m->kind);
        else if (*k == M_TEXT || *k & M_STALE)
            *k = (unsigned char)(M_STALE | worse(*k & ~M_STALE, m->kind));
    }
}

/* Read a log into the messages. A title starts them again; NULL adds. */
/* The log's messages from byte `from` on (a log a build adds to: what
 * this build said). */
/* A message read from BUILD.LOG, unless what the build said on the screen
 * (the first BEFORE messages) has it already, with the same words, file,
 * line and kind: a compiler that writes its errors to the screen and to a
 * file BUILD.BAT adds to BUILD.LOG (Open Watcom's .ERR files) is heard
 * twice. BEFORE is 0 for the first log read: what one log repeats (g++
 * says a note again for each error) stays. */
static void msgs_add_once(int before, const char *text, const char *path, int line, int col, int kind)
{
    int i;
    for (i = 0; i < before && i < results->count; i++) {
        Msg *m = &results->items[i];
        if (m->kind == kind && m->line == line && !strcmp(m->text, text)
            && (m->path ? path && !strcmp(m->path, path) : !path))
            return;
    }
    msgs_add(text, path, line, col, kind);
}

static void msgs_read(const char *t, const char *dir, const char *log, long from)
{
    FILE *f = fopen(log, "r");
    static char line[MSG_MAX + 64], shown[MSG_MAX + 80];
    char file[DE_PATH], full[DE_PATH];
    int before = t ? 0 : results->count;
    if (t) {
        char ini[DE_PATH];
        msgs_clear(t);
        plat_fullpath(dir, msgdir);
        path_join(msgdir, "project.ini", ini);
        msgdeep = mtime_of(ini) >= 0;
        path_join(msgdir, "PROJECT.INI", ini);
        msgdeep = msgdeep || mtime_of(ini) >= 0;
    }
    if (!f)
        return;
    if (from > 0 && fseek(f, from, SEEK_SET))
        rewind(f);
    while (fgets(line, sizeof line, f)) {
        const char *text, *s2;
        int kind, lno, col;
        if (!strchr(line, '\n')) {     /* longer than DE keeps: the rest of the line let go, not made a message */
            int ch;
            while ((ch = getc(f)) != EOF && ch != '\n')
                ;
        }
        line[strcspn(line, "\r\n")] = 0;
        if (!line[strspn(line, " \t")])
            continue;
        if (msg_parse(line, &kind, file, sizeof file, &lno, &col, &text)) {
            /* said the same way, whichever compiler said it: FILE(LINE): what */
            snprintf(shown, sizeof shown, "%s(%d): %s", base_name(file), lno, text);
            path_join(dir, file, full);
            plat_fullpath(full, file);
            msgs_add_once(before, shown, file, lno - 1, col, kind);
            /* "...: multiple definition of `mean'; MAIN.O:MAIN.C:10: first
             * defined here": the other place, as a note to go to */
            if (kind == M_ERROR && (s2 = strstr(text, "; ")) != NULL
                && msg_parse(s2 + 2, &kind, file, sizeof file, &lno, &col, &text) && kind == M_NOTE) {
                snprintf(shown, sizeof shown, "%s(%d): %s", base_name(file), lno, text);
                path_join(dir, file, full);
                plat_fullpath(full, file);
                msgs_add(shown, file, lno - 1, col, M_NOTE);
            }
        } else
            msgs_add_once(before, line, NULL, 0, 0, kind);
    }
    fclose(f);
    attach_all();
}

void msgs_set(const char *t, const char *dir, const char *log)
{
    msgs_read(t, dir, log, 0);
}

static void go_to(int i)
{
    Msg *m = &results->items[i];
    int k;
    results->current = i;
    if (m->b)
        for (k = 0; k < nfiles; k++)
            if (files[k] == m->b) {
                ed_mark();
                cur = k;
                goto_msg(m);
                return;
            }
    if (mtime_of(m->path) < 0) {
        ed_message(1, "%s isn't there now.", m->path);
        return;
    }
    if (ed_jump(m->path, m->line + 1, m->shown ? 0 : m->col) == 0) {
        msgs_attach(B_CUR);
        if (m->b || m->shown)
            goto_msg(m);                /* where it is now */
    }
}

/* Is the path in the folder dir (deep: or a folder in it)? Any case, / or \. */
static int in_folder(const char *path, const char *dir, int deep)
{
    size_t n = strlen(dir), i;
    while (n > 0 && (dir[n - 1] == '/' || dir[n - 1] == '\\'))
        n--;
    for (i = 0; i < n; i++) {
        int a = tolower((unsigned char)path[i]), b = tolower((unsigned char)dir[i]);
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (a != b)
            return 0;
    }
    if (path[n] != '/' && path[n] != '\\')
        return 0;
    return deep || (!strchr(path + n + 1, '/') && !strchr(path + n + 1, '\\'));
}

/* F8 and Shift+F8 go to the messages that say where, except notes about
 * files outside the project: a note in a library's header (g++'s
 * "candidate: ..." in stl_vector.h) would open that header for editing.
 * Those stay in the F7 list, where Enter still goes to them. The project
 * is its folder and the folders in it when it has a project.ini; with
 * none, the build ran in the file's own folder, which may be a drive's
 * root, so only the files directly in it count. */
static int f8_stops_at(const Msg *m)
{
    return m->path && !msgs_seen_to(m) && !(m->kind == M_NOTE && msgdir[0] && !in_folder(m->path, msgdir, msgdeep));
}

void msgs_next(int dir)
{
    int i, k;
    if (!results->count && matches.count) {
        ed_message(0, "No build messages. F7 opens the last search.");
        return;
    }
    if (!results->count) {
        ed_message(1, "No messages: F9 builds, Ctrl-Shift-F finds in files.");
        return;
    }
    for (k = 1; k <= results->count; k++) {
        i = ((results->current < 0 ? (dir > 0 ? -1 : 0) : results->current) + dir * k + results->count * 2) % results->count;
        if (f8_stops_at(&results->items[i])) {
            go_to(i);
            if (results->items[i].kind == M_FOUND)
                ed_message(0, "%d of %d: %s", i + 1, results->count, results->items[i].text);
            return;
        }
    }
    ed_message(1, "No message says where: F7 lists them.");
}

static int list_count(const char *f)
{
    (void)f;
    return results->count;
}

static void list_item(int i, char *tag, char *text, int size, int *role)
{
    const Msg *m = &results->items[i];
    snprintf(tag, 10, "%s", m->kind == M_ERROR ? "error" : m->kind == M_WARNING ? "warning" : m->kind == M_NOTE ? "note" : "");
    *role = m->kind == M_ERROR ? A_MARKERR : m->kind == M_WARNING ? A_MARKWARN : A_HELP;
    snprintf(text, size, "%s", m->text);
}

/* Up and Down pass over what only shows a line: GCC's quoted source line
 * and the ^ under it (they say nowhere; the message above them does). */
static int list_skip(int i)
{
    const char *s = results->items[i].text;
    if (results->items[i].path || results->items[i].kind != M_TEXT)
        return 0;
    while (*s == ' ')
        s++;
    while (isdigit((unsigned char)*s))
        s++;
    while (*s == ' ')
        s++;
    return *s == '|';
}

static const char *list_info(int i)
{
    return results->items[i].text;
}

static Results *other_list(void)
{
    return results == &matches ? &build_log : &matches;
}

const char *msgs_mode(void)
{
    if (!results->count) return NULL;
    return results == &matches ? " F8 Search " : " F8 Build ";
}

static int pick_message(void)
{
    char t[200];
    int sel = results->current, i, e = msgs_count(M_ERROR), w = msgs_count(M_WARNING);
    Pick p;
    memset(&p, 0, sizeof p);
    if (results == &matches)
        snprintf(t, sizeof t, "%s", results->label);
    else
        snprintf(t, sizeof t, "%s: %d error%s, %d warning%s%s", results->label, e, e == 1 ? "" : "s", w, w == 1 ? "" : "s",
                 results->omitted ? " (the rest left out)" : "");
    if (sel < 0)
        for (i = 0; i < results->count && sel < 0; i++)
            if (results->items[i].path && results->items[i].kind != M_NOTE)
                sel = i;
    p.title = t;
    if (other_list()->count) {
        p.tab = 1;
        p.keys = results == &matches ? " Tab Build   Enter Go to it   Esc Close   F8 Next "
                                    : " Tab Search   Enter Go to it   Esc Close   F8 Next ";
    } else
        p.keys = " Enter Go to it   Esc Close   Later: F8 the next, Shift-F8 the one before ";
    p.count = list_count;
    p.item = list_item;
    p.info = list_info;
    p.filter = 0;
    p.skip = list_skip;
    return pick_run(&p, sel < 0 ? 0 : sel);
}

void msgs_list(void)
{
    int i;
    if (!results->count && other_list()->count)
        results = other_list();
    if (!results->count) {
        ed_message(1, "No messages: F9 builds, Ctrl-Shift-F finds in files.");
        return;
    }
    while ((i = pick_message()) == PICK_TAB)
        results = other_list();
    if (i >= 0) {
        if (results->items[i].path)
            go_to(i);
        else
            ed_message(1, "That line doesn't say where.");
    }
}

/* ---- Find in files ------------------------------------------------------------------ */

static const char *needle;
static int needle_n, needle_cs, nfound, scanned;

static int find_in(const char *s, int n)
{
    int i, k;
    for (i = 0; i + needle_n <= n; i++) {
        for (k = 0; k < needle_n; k++) {
            int a = s[i + k], b = needle[k];
            if (!needle_cs) {
                a = tolower((unsigned char)a);
                b = tolower((unsigned char)b);
            }
            if (a != b)
                break;
        }
        if (k == needle_n)
            return i;
    }
    return -1;
}

static void found(const char *full, const char *shown, int line, const char *s, int n, int at)
{
    char t[200];
    while (n > 0 && (*s == ' ' || *s == '\t')) {
        s++;
        n--;
    }
    snprintf(t, sizeof t, "%s(%d): %.*s", shown, line + 1, n > 150 ? 150 : n, s);
    msgs_add(t, full, line, at + 1, M_FOUND);
    nfound++;
}

static void search_file(const char *path, const char *shown)
{
    char full[DE_PATH];
    int i, l;
    FILE *f;
    long size;
    char *data;
    plat_fullpath(path, full);
    scanned++;
    for (i = 0; i < nfiles; i++) {
        char t[DE_PATH];
        if (!files[i]->path[0])
            continue;
        plat_fullpath(files[i]->path, t);
        if (ed_same_path(t, full)) {             /* open: what's in DE, saved or not */
            Buffer *b = files[i];
            for (l = 0; l < b->n && nfound < MAXMSGS; l++) {
                int at = find_in(b->ln[l].s, b->ln[l].len);
                if (at >= 0)
                    found(full, shown, l, b->ln[l].s, b->ln[l].len, at);
            }
            return;
        }
    }
    if (!(f = fopen(path, "rb")))
        return;
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) <= 0 || size > 1024L * 1024 || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return;
    }
    data = xrealloc(NULL, size + 1);
    if (fread(data, 1, size, f) != (size_t)size) {
        fclose(f);
        free(data);
        return;
    }
    fclose(f);
    data[size] = 0;
    if (memchr(data, 0, size < 1024 ? size : 1024)) {
        free(data);                              /* a program, not text */
        return;
    }
    {
        char *s = data, *end = data + size;
        for (l = 0; s < end && nfound < MAXMSGS; l++) {
            char *nl = memchr(s, '\n', end - s);
            int n = (int)((nl ? nl : end) - s), at;
            if (n > 0 && s[n - 1] == '\r')
                n--;
            if ((at = find_in(s, n)) >= 0)
                found(full, shown, l, s, n, at);
            s = nl ? nl + 1 : end;
        }
    }
    free(data);
}

/* Both commands visit exactly the same project files. Quick open
 * collects relative names only, without reading the files. */
static void walk(const char *dir, const char *shown, int depth,
                 void (*visit)(const char *, const char *))
{
    DIR *d = opendir(dir);
    struct dirent *e;
    char p[DE_PATH], s[DE_PATH];
    if (!d)
        return;
    while ((e = readdir(d)) != NULL && nfound < MAXMSGS && scanned < 4000) {
        if (e->d_name[0] == '.')
            continue;
        if (strlen(dir) + strlen(e->d_name) + 2 > DE_PATH)
            continue;
        path_join(dir, e->d_name, p);
        if (shown[0])
            snprintf(s, sizeof s, "%s/%s", shown, e->d_name);
        else
            snprintf(s, sizeof s, "%s", e->d_name);
        if (is_dir_entry(e, p)) {
            if (depth < 4 && !(depth == 0 && eq_nocase(e->d_name, "LIBS")) && !eq_nocase(e->d_name, "OBJ"))
                walk(p, s, depth + 1, visit);      /* not the libraries a project keeps in LIBS, nor a build's objects (OBJ) */
        } else if (!ext_is(e->d_name, " EXE COM O OBJ LIB A ZIP 7Z GZ TGZ IMG IMA BIN DLL OVL PNG BMP GIF PCX JPG WAV MID ANI $$$ ")
                   && !eq_nocase(e->d_name, "BUILD.LOG") && !eq_nocase(e->d_name, "DE.SES") && !eq_nocase(e->d_name, "DE.GDB")
                   && !eq_nocase(e->d_name, "DE-BP.GDB") && e->d_name[strlen(e->d_name) - 1] != '~'
                   && e->d_name[strlen(e->d_name) - 1] != '$')
            visit(p, s);          /* (not DOSDev's and DE's own files, nor recovery copies) */
    }
    closedir(d);
}

/* F8 follows file names and then line numbers, independent of the order
 * the disk supplies. Only sort search hits, never compiler diagnostics. */
static int compare_hits(const void *a, const void *b)
{
    const Msg *x = a, *y = b;
    int by_path = strcmp(x->path ? x->path : "", y->path ? y->path : "");
    return by_path ? by_path : (x->line > y->line) - (x->line < y->line);
}

void find_in_files(void)
{
    static char what[80];
    Project p;
    char t[160], w[40];
    Buffer *b = B_CUR;
    if (b->sel == 0 && ed_word(b, w, sizeof w))
        snprintf(what, sizeof what, "%s", w);
    if (!input_box("Find in files", "Text to find (capitals: exactly)", what, sizeof what) || !what[0])
        return;
    proj_find(b, &p);
    needle = what;
    needle_n = (int)strlen(what);
    needle_cs = has_upper(what);
    nfound = scanned = 0;
    busy_box("Find in files", what, p.dir);
    snprintf(t, sizeof t, "Find in files: \"%.40s\"", what);
    results = &matches;
    clear_list(results, t);
    walk(p.dir, "", 0, search_file);
    qsort(results->items, results->count, sizeof results->items[0], compare_hits);
    attach_all();
    snprintf(results->label, sizeof results->label, "\"%.40s\": %d found in %d file%s%s", what, nfound, scanned, scanned == 1 ? "" : "s",
             nfound >= MAXMSGS ? " (stopped there)" : "");
    if (!nfound) {
        results = &build_log;
        ed_message(1, "\"%s\" isn't in any file in %s.", what, base_name(p.dir));
        return;
    }
    msgs_list();
}

static char *names[MAXMSGS];
static int filtered[MAXMSGS];

static void remember_file(const char *path, const char *shown)
{
    (void)path;
    names[nfound++] = xstrdup(shown);
}

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int file_count(const char *filter)
{
    int i, n = 0;
    for (i = 0; i < nfound; i++)
        if (has_text(names[i], filter))
            filtered[n++] = i;
    return n;
}

static void file_item(int i, char *tag, char *text, int size, int *role)
{
    tag[0] = 0;
    *role = A_HELP;
    snprintf(text, size, "%s", names[filtered[i]]);
}

void proj_open(void)
{
    Project project;
    char path[DE_PATH];
    Pick pick = { "Open project file", " Type part of a path   Enter Open   Esc Cancel ",
                  file_count, file_item, NULL, 1, NULL, NULL, 0 };
    int i;
    proj_find(B_CUR, &project);
    busy_box("Open project file", project.name, project.dir);
    nfound = scanned = 0;
    walk(project.dir, "", 0, remember_file);
    qsort(names, nfound, sizeof names[0], by_name);
    if (nfound == MAXMSGS)
        pick.title = "Open project file (first 2000)";
    i = pick_run(&pick, 0);
    if (i >= 0) {
        path_join(project.dir, names[filtered[i]], path);
        ed_mark();
        ed_open(path, 0);
    }
    while (nfound)
        free(names[--nfound]);
}
