/* DE - starting and stopping, the command line, and the options file. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "DE.H"

char cfg_path[DE_PATH];

/* /NAME: or -NAME:, in any case: what follows the colon, or NULL. */
static const char *opt_value(const char *a, const char *name)
{
    if (a[0] != '/' && a[0] != '-')
        return NULL;
    for (a++; *name; a++, name++)
        if (toupper((unsigned char)*a) != toupper((unsigned char)*name))
            return NULL;
    return *a == ':' ? a + 1 : NULL;
}

/* A number from s, kept between 0 and 10,000,000 (no overflow). */
static int clamped(const char *s)
{
    long v = 0;
    int neg = *s == '-';
    if (*s == '-' || *s == '+')
        s++;
    for (; *s >= '0' && *s <= '9'; s++)
        if (v < 10000000L)
            v = v * 10 + (*s - '0');
    return neg ? 0 : v > 10000000L ? 10000000 : (int)v;
}

/* +LINE or +LINE:COL. A column that isn't a number is no column. */
static void line_col(const char *a, int *line, int *col)
{
    char *end;
    *line = clamped(a + 1);
    *col = 0;
    end = strchr(a, ':');
    if (end && end[1] >= '0' && end[1] <= '9')
        *col = clamped(end + 1);
}

/* Go to a +LINE:COL: the column as DOSDev's GCC counts it. */
static void go(int line, int col)
{
    if (col > 0)
        ed_goto_shown(line, col);
    else
        ed_goto(line, 0);
}

/* A log of DOSDev's build: the messages, its columns as its GCC counts. */
static void read_log(const char *log)
{
    char full[DE_PATH], dir[DE_PATH], *s;
    plat_fullpath(log, full);
    s = strrchr(full, '/');
    if (strrchr(full, '\\') > s)
        s = strrchr(full, '\\');
    snprintf(dir, sizeof dir, "%.*s", s ? (int)(s - full) : 1, s ? full : ".");
    msgs_set("Build", dir, full);       /* the paths in it are from its folder */
    msgs_shown_columns();
    if (nfiles)
        msgs_here(files[cur]);          /* started at an error: F8 goes on to the next */
}

/* /NAME or -NAME, in any case. */
static int is_opt(const char *a, const char *name)
{
    if (a[0] != '/' && a[0] != '-')
        return 0;
    for (a++; *a && *name; a++, name++)
        if (toupper((unsigned char)*a) != toupper((unsigned char)*name))
            return 0;
    return !*a && !*name;
}

void ed_open_args(int argc, char **argv)
{
    int i, line = 0, col = 0, opened = 0, last = 0;
    const char *log = NULL;
    Buffer *at = NULL;                  /* the file opened at a line */
    for (i = 1; i < argc; i++)
        if (opt_value(argv[i], "LOG"))
            log = opt_value(argv[i], "LOG");
        else if (!is_opt(argv[i], "DEBUG"))
            last = i;                      /* the last that is a file or a +LINE */
    for (i = 1; i < argc; i++) {
        if (opt_value(argv[i], "LOG") || is_opt(argv[i], "DEBUG"))
            continue;
        if (argv[i][0] == '+') {
            line_col(argv[i], &line, &col);
            if (opened && i == last) {      /* FILE +LINE */
                go(line, col);
                at = files[cur];
                line = col = 0;
            }
            continue;
        }
        if (ed_open(argv[i], 0) == 0) {
            opened = 1;
            if (line > 0) {
                go(line, col);              /* +LINE FILE */
                at = files[cur];
            }
        }
        line = col = 0;
    }
    if (log)
        read_log(log);
    else if (at && at->path[0]) {
        /* Started at a line (DOSDev, Enter on an error): the project's
         * BUILD.LOG, which DOSDev writes, if it is newer than the file. A
         * file changed since its build has a log that may point anywhere. */
        Project p;
        char bl[DE_PATH];
        long tl, tf;
        proj_find(at, &p);
        path_join(p.dir, "BUILD.LOG", bl);
        if (plat_mtime(bl, &tl) == 0 && plat_mtime(at->path, &tf) == 0 && tl >= tf)
            read_log(bl);
    }
}

#ifndef DE_NO_MAIN
/* DE.CFG lives next to DE.EXE. */
static void find_config(const char *argv0)
{
    const char *name = base_name(argv0);
    size_t n = (size_t)(name - argv0);
    if (n > DE_PATH - 8)
        n = 0;
    memcpy(cfg_path, argv0, n);
    strcpy(cfg_path + n, "DE.CFG");
}

#endif

/* DE /CHECK FILE: start as DE does (the screen set up, the colours loaded),
 * stop (all put back), and say so in FILE. It needs no keyboard: another
 * project's build runs it to see that the DE.EXE it made starts. */
int de_check(const char *file)
{
    FILE *f;
    if (plat_init()) {
        fputs("DE needs a text screen of at least 80 columns and 25 rows.\n", stderr);
        return 1;
    }
    scr_init();
    theme_set(0);
    theme_done();
    plat_done();
    f = fopen(file, "wb");           /* "\n" only, whatever the platform */
    if (!f || fprintf(f, "DE " DE_VERSION " ok\n") < 0 || fclose(f)) {
        fprintf(stderr, "DE: can't write %s\n", file);
        return 1;
    }
    return 0;
}

int config_load(void)
{
    FILE *f = fopen(cfg_path, "r");
    char line[128];
    int old_theme = -1, named = -1, i, rows, cols;
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        int v;
        if (!eq)
            continue;
        *eq = 0;
        eq[strcspn(eq + 1, "\r\n") + 1] = 0;
        v = atoi(eq + 1);
        if (!strcmp(line, "numbers")) opt_numbers = v != 0;
        else if (!strcmp(line, "spaces")) opt_spaces = v != 0;
        else if (!strcmp(line, "indent") && (v == 2 || v == 4 || v == 8)) opt_indent = v;
        else if (!strcmp(line, "tab") && (v == 4 || v == 8)) opt_tab = v;
        else if (!strcmp(line, "autoindent")) opt_auto = v != 0;
        else if (!strcmp(line, "colours")) {
            for (i = 0; i < NTHEMES; i++)
                if (!strcmp(eq + 1, theme_id[i]))
                    named = i;
        }
        else if (!strcmp(line, "theme")) old_theme = v;   /* DE 0.4 and before */
        else if (!strcmp(line, "suggest")) opt_suggest = v != 0;
        else if (!strcmp(line, "fastkeys")) opt_fastkeys = v != 0;
        else if (!strcmp(line, "hints")) opt_hints = v != 0;
        else if (!strcmp(line, "session")) opt_session = v != 0;
        else if (!strcmp(line, "trim")) opt_trim = v != 0;
        else if (!strcmp(line, "uses")) opt_uses = v != 0;
        else if (!strcmp(line, "guide") && (v == 0 || v == 72 || v == 80 || v == 100 || v == 120)) opt_guide = v;
        else if (!strcmp(line, "whitespace")) opt_ws = v != 0;
        else if (!strcmp(line, "recover")) opt_recover = v != 0;
        else if (!strcmp(line, "files")) opt_files = v != 0;
        else if (!strcmp(line, "screen") && sscanf(eq + 1, "%dx%d", &cols, &rows) == 2) {
            opt_cols = cols;                /* kept, and saved again, even when not offered here */
            opt_rows = rows;
            if (rows != SR || cols != SC)
                scr_size(rows, cols);       /* not offered: DOS's size stays */
        }
    }
    fclose(f);
    /* DE 0.4 numbered its themes: Borland blue (which now follows DOSDev,
     * as its Borland blue does), Amber, Green phosphor, Paper white. */
    if (named >= 0)
        theme_set(named);
    else if (old_theme >= 0)
        theme_set(old_theme == 3 ? 3 : old_theme == 0 ? 0 : 1);
    return 0;
}

int config_save(void)
{
    FILE *f = fopen(cfg_path, "w");
    if (!f)
        return -1;
    fprintf(f, "numbers=%d\nspaces=%d\nindent=%d\ntab=%d\nautoindent=%d\ncolours=%s\nsuggest=%d\nfastkeys=%d\n",
            opt_numbers, opt_spaces, opt_indent, opt_tab, opt_auto, theme_id[theme], opt_suggest, opt_fastkeys);
    fprintf(f, "hints=%d\nsession=%d\ntrim=%d\nuses=%d\nguide=%d\nwhitespace=%d\nrecover=%d\nfiles=%d\n", opt_hints, opt_session, opt_trim,
            opt_uses, opt_guide, opt_ws, opt_recover, opt_files);
    if (opt_cols)
        fprintf(f, "screen=%dx%d\n", opt_cols, opt_rows);
    return fclose(f) ? -1 : 0;
}

#ifndef DE_NO_MAIN
static void usage(void)
{
    puts("DE " DE_VERSION ", the DOSDev Editor: a colour text editor for DOS programmers.\n"
         "\n"
         "  DE [FILE ...]        Open files; a name that doesn't exist yet starts a new file\n"
         "  DE +LINE FILE        Open FILE at a line (FILE +LINE works too)\n"
         "  DE +LINE:COL FILE    ... at a line and column\n"
         "  DE /LOG:NAME FILE    Read a build log as the build's messages (F7, F8)\n"
         "  DE /DEBUG [FILE]     Open, then build the project and start it in the debugger\n"
         "  DE /SPEED FILE       Time DE on FILE: how long each kind of key takes here\n"
         "  DE /CHECK FILE       Start and stop without a keyboard; write \"DE n ok\" in FILE\n"
         "\n"
         "Inside DE, F1 lists every key and F10 opens the menus.");
}

/* DE /SPEED FILE: the timings, printed once the screen is back. */
static int speed(const char *file)
{
    const char *what[8];
    double ms[8];
    int i, n, lines, cols = SC, rows = SR;
    if (ed_open(file, 0) || files[cur]->isnew) {
        theme_done();
        plat_done();
        fprintf(stderr, "DE: can't read %s\n", file);
        return 1;
    }
    lines = files[cur]->n;
    n = ed_speed(what, ms, 8);
    theme_done();
    plat_done();
    printf("DE %s speed test, on %s (%d lines), a screen of %dx%d\n\n", DE_VERSION, base_name(file), lines, cols, rows);
    for (i = 0; i < n; i++)
        printf("  %-40s %7.2f ms\n", what[i], ms[i]);
    puts("\nEach is an average over about a second (the BIOS clock moves in 55 ms steps).\n"
         "A key held down repeats every 33 ms: anything under that keeps up with it.");
    return 0;
}

int main(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++)
        if (is_opt(argv[i], "?") || is_opt(argv[i], "h") || !strcmp(argv[i], "--help")) {
            usage();
            return 0;
        }
    if (argc > 1 && is_opt(argv[1], "speed") && argc != 3) {
        usage();
        return 1;
    }
    if (argc > 1 && is_opt(argv[1], "check")) {
        if (argc != 3) {
            usage();
            return 1;
        }
        return de_check(argv[2]);
    }
    if (plat_init()) {
        fputs("DE needs a text screen of at least 80 columns and 25 rows.\n", stderr);
        return 1;
    }
    scr_init();
    theme_set(0);
    find_config(argc > 0 ? argv[0] : "DE.EXE");
    config_load();
    scr_default();                       /* DOSDEV_SCREEN, when DE.CFG chose no size */
    plat_repeat(opt_fastkeys);
    ed_init();
    if (argc == 3 && is_opt(argv[1], "speed"))
        return speed(argv[2]);
    {
        const char *named = NULL;          /* the first file named, if any: its project's session */
        for (i = 1; i < argc && !named; i++)
            if (argv[i][0] != '+' && !opt_value(argv[i], "LOG") && !is_opt(argv[i], "DEBUG"))
                named = argv[i];
        recover_later = 1;             /* recovery copies: asked once the session is back */
        session_start(named);
    }
    ed_open_args(argc, argv);
    if (nfiles == 0)
        ed_new();
    fp_restore();                      /* the Files panel, if it was showing */
    ed_recover_start();                /* changes a DE that went had not saved */
    lp_begin();                        /* a lesson not begun yet: beside the text */
    for (i = 1; i < argc; i++)
        if (is_opt(argv[i], "DEBUG")) {    /* DOSDev's Debug: straight into the debugger */
            ed_command(C_DBG);
            break;
        }
    while (running)
        ed_step();
    session_save();
    theme_done();
    plat_done();
    if (ed_goodbye())
        puts(ed_goodbye());        /* Exit to DOS from DOSDev: how to get back */
    return exit_code;              /* 100: Exit to DOSDev */
}
#endif
