/* DE tests: scripted keys against the real editor code, on Linux.
 *   detest [WORKDIR]          the scenarios and the random-edit test
 *   detest --shot FILE OUT    open FILE, write the screen to OUT (for pictures)
 */
#include <dirent.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utime.h>
#include <time.h>
#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/lsan_interface.h>
#endif
#include "DE.H"

extern int t_keys[], t_nkeys, t_kpos, t_shift, t_rows, t_cols, t_crow, t_ccol, t_cursor, t_extra;
extern unsigned short t_screen[], t_snap[];
extern int t_snapped, t_batch, t_shows, t_repeat, t_execs, t_user_screens;
extern char t_last_exec[], t_exec_said[], t_exec_back[];
extern int t_rescans, save_test_cut;
extern int t_pal_calls, t_pal_set, t_pal_restores;
extern unsigned char t_pal[48];
extern int de_fail_alloc;

static int passes, fails;
static char dir[512], srcdir[512];   /* srcdir: test/, for the files the tests read */

#define CHECK(what, cond) do { if (cond) passes++; else { fails++; printf("  FAIL  %s (line %d)\n", what, __LINE__); } } while (0)

static void key(int k) { t_keys[t_nkeys++] = k; }
static void keys(int n, ...);
static void type(const char *s)
{
    for (; *s; s++)
        key(*s == '\n' ? DK_ENTER : (unsigned char)*s);
}
static void mouse_ev(int ev, int row, int col)
{
    key(DK_MOUSE);
    key(ev);
    key(row);
    key(col);
}
static void run(void)
{
    t_snapped = 0;
    while (t_kpos < t_nkeys && running)
        ed_step();
    ed_draw();
    t_nkeys = t_kpos = t_extra = 0;
}

/* A row of what was showing when the keys ran out inside a menu or dialog. */
static char *snap_row(int r)
{
    static char s[200];
    int i;
    for (i = 0; i < t_cols; i++)
        s[i] = (char)(t_snap[r * t_cols + i] & 0xFF);
    s[t_cols] = 0;
    return s;
}

static int snap_has(const char *s)
{
    int r;
    for (r = 0; r < t_rows; r++)
        if (strstr(snap_row(r), s))
            return 1;
    return 0;
}

static char *text_of(Buffer *b)
{
    return buf_text(b, 0, 0, b->n - 1, b->ln[b->n - 1].len, NULL);
}

static int text_is(const char *want)
{
    char *t = text_of(files[cur]);
    int ok = !strcmp(t, want);
    if (!ok)
        printf("        text is: [%s]\n        wanted:  [%s]\n", t, want);
    free(t);
    return ok;
}

static char *row_text(int r)
{
    static char s[200];
    int i;
    for (i = 0; i < t_cols; i++)
        s[i] = (char)(t_screen[r * t_cols + i] & 0xFF);
    s[t_cols] = 0;
    return s;
}

static int attr_at(int r, int c) { return t_screen[r * t_cols + c] >> 8; }

/* Where a string is on a row of the screen, or -1. */
static int col_of(int r, const char *s)
{
    char *p = strstr(row_text(r), s);
    return p ? (int)(p - row_text(r)) : -1;
}

static char *path(const char *name)
{
    static char p[4][600];
    static int i;
    i = (i + 1) % 4;
    snprintf(p[i], sizeof p[i], "%s/%s", dir, name);
    return p[i];
}

static void write_file(const char *name, const char *content, int n)
{
    FILE *f = fopen(path(name), "wb");
    if (n < 0)
        n = (int)strlen(content);
    fwrite(content, 1, n, f);
    fclose(f);
    proj_forget();      /* (the tests write project.ini behind DE's back, and ask at once) */
}

static int file_is(const char *name, const char *want, int n)
{
    FILE *f = fopen(path(name), "rb");
    char buf[8192];
    int got;
    if (!f)
        return 0;
    if (n < 0)
        n = (int)strlen(want);
    got = (int)fread(buf, 1, sizeof buf, f);
    fclose(f);
    if (got != n || memcmp(buf, want, n)) {
        printf("        file has %d bytes: [%.*s]\n", got, got, buf);
        return 0;
    }
    return 1;
}

static void fresh(void)
{
    int i;
    msgs_clear(NULL);
    view_init();                 /* (one view: the files go one by one, the others already freed) */
    for (i = 0; i < nfiles; i++)
        buf_free(files[i]);
    nfiles = 0;
    ed_init();
    theme_set(0);
    opt_numbers = 1;
    opt_spaces = 1;
    opt_indent = 4;
    opt_tab = 8;
    opt_auto = 1;
    opt_suggest = 1;
    opt_uses = 0;                /* (colour checks look at the colours alone; its own tests turn it on) */
    overwrite = 0;
    t_shift = 0;
    ed_new();
    run();
}

static void keys(int n, ...)
{
    va_list ap;
    int i;
    va_start(ap, n);
    for (i = 0; i < n; i++)
        key(va_arg(ap, int));
    va_end(ap);
}

static void test_typing_and_files(void)
{
    puts("Typing, saving and loading");
    fresh();
    ed_open(path("NEW.C"), 0);
    type("int main(void)\n{\nreturn 0;\n}");
    run();
    CHECK("Enter keeps indentation and indents after {, } steps back", text_is("int main(void)\n{\n    return 0;\n}"));
    CHECK("the title shows it changed", strstr(row_text(1), "*NEW.C") != NULL);
    key(DK_F2);
    run();
    CHECK("F2 saves with DOS line ends", file_is("NEW.C", "int main(void)\r\n{\r\n    return 0;\r\n}\r\n", -1));
    CHECK("...and says so", strstr(row_text(24), "Saved NEW.C") != NULL);
    CHECK("...and the title doesn't say changed", strstr(row_text(1), "*NEW.C") == NULL);

    write_file("UNIX.TXT", "one\ntwo\n", 8);
    ed_open(path("UNIX.TXT"), 2);
    CHECK("opening at a line", files[cur]->cy == 1);
    keys(1, DK_END);
    type("!");
    run();
    CHECK("the status line says LF", strstr(row_text(24), "LF") != NULL);
    keys(1, KM_CTRL | 'S');
    run();
    CHECK("a file with Linux line ends keeps them", file_is("UNIX.TXT", "one\ntwo!\n", -1));

    write_file("NOEOL.TXT", "a\r\nb", 4);
    ed_open(path("NOEOL.TXT"), 0);
    keys(1, KM_CTRL | 'S');
    run();
    CHECK("no line break at the end stays so", file_is("NOEOL.TXT", "a\r\nb", 4));
    write_file("CTRLZ.TXT", "x\r\n\x1a", 4);
    ed_open(path("CTRLZ.TXT"), 0);
    CHECK("a DOS end-of-file mark isn't shown", files[cur]->n == 1 && files[cur]->ln[0].len == 1);
    keys(1, KM_CTRL | 'S');
    run();
    CHECK("...and is kept", file_is("CTRLZ.TXT", "x\r\n\x1a", 4));
    CHECK("each file has a window of its own", nfiles == 4);
}

static void test_undo(void)
{
    puts("Undo and redo");
    fresh();
    type("hello world");
    run();
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("undo takes back the last word", text_is("hello"));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...then the one before", text_is(""));
    keys(2, KM_CTRL | 'Y', KM_CTRL | 'Y');
    run();
    CHECK("redo puts them back", text_is("hello world"));
    keys(3, DK_BACKSPACE, DK_BACKSPACE, DK_BACKSPACE);
    run();
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("backspaces in a row undo together", text_is("hello world"));
    keys(1, KM_CTRL | KM_SHIFT | 'Z');
    run();
    CHECK("Ctrl-Shift-Z redoes too", text_is("hello wo"));
}

static void test_selection_and_clipboard(void)
{
    puts("Selecting, the clipboard and lines");
    fresh();
    type("alpha\nbeta\ngamma");
    keys(2, KM_CTRL | DK_HOME, KM_SHIFT | DK_RIGHT);
    keys(2, KM_SHIFT | DK_RIGHT, KM_SHIFT | DK_RIGHT);
    run();
    CHECK("Shift-Right selects", files[cur]->sel && files[cur]->cx == 3);
    CHECK("...shown in the selection colour", attr_at(2, 5) == attr[A_SELECT]);
    keys(1, DK_DEL);
    run();
    CHECK("Del removes the selection", text_is("ha\nbeta\ngamma"));
    type("XY");
    run();
    CHECK("typing goes where it was", text_is("XYha\nbeta\ngamma"));
    keys(2, DK_DOWN, KM_CTRL | 'C');
    keys(2, DK_DOWN, KM_CTRL | 'V');
    run();
    CHECK("Ctrl-C with nothing selected copies the line; Ctrl-V puts it above", text_is("XYha\nbeta\nbeta\ngamma"));
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'K');
    keys(1, KM_CTRL | 'K');
    run();
    CHECK("Ctrl-K twice cuts two lines", text_is("beta\ngamma"));
    keys(2, KM_CTRL | DK_END, KM_CTRL | 'V');
    run();
    CHECK("...and pastes them both", text_is("beta\nXYha\nbeta\ngamma"));
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'D');
    run();
    CHECK("Ctrl-D duplicates the line", text_is("beta\nbeta\nXYha\nbeta\ngamma"));
    keys(2, KM_CTRL | DK_END, KM_ALT | DK_UP);
    run();
    CHECK("Alt-Up moves the line up", text_is("beta\nbeta\nXYha\ngamma\nbeta") && files[cur]->cy == 3);
    keys(1, KM_ALT | DK_DOWN);
    run();
    CHECK("Alt-Down moves it back", text_is("beta\nbeta\nXYha\nbeta\ngamma"));
    keys(1, KM_CTRL | 'A');
    keys(1, KM_CTRL | 'X');
    run();
    CHECK("Ctrl-A, Ctrl-X cuts everything", text_is(""));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...and Ctrl-Z brings it back", text_is("beta\nbeta\nXYha\nbeta\ngamma"));
}

static void test_indent_and_comments(void)
{
    puts("Indenting and comments");
    fresh();
    ed_open(path("IND.C"), 0);
    type("a();\nb();\nc();");
    keys(3, KM_CTRL | DK_HOME, KM_SHIFT | DK_DOWN, KM_SHIFT | DK_DOWN);
    keys(1, DK_TAB);
    run();
    CHECK("Tab indents the selected lines", text_is("    a();\n    b();\nc();"));
    keys(1, KM_SHIFT | DK_TAB);
    run();
    CHECK("Shift-Tab takes it back", text_is("a();\nb();\nc();"));
    keys(1, KM_ALT | ';');
    run();
    CHECK("Alt-; comments the lines", text_is("// a();\n// b();\nc();"));
    keys(1, KM_ALT | ';');
    run();
    CHECK("...and uncomments them", text_is("a();\nb();\nc();"));
    keys(3, DK_ESC, KM_CTRL | DK_END, DK_END);
    keys(2, DK_HOME, DK_TAB);
    run();
    CHECK("Tab inserts spaces to the next stop", text_is("a();\nb();\n    c();"));
    keys(1, DK_BACKSPACE);
    run();
    CHECK("Backspace in the indentation goes back one stop", text_is("a();\nb();\nc();"));
    fresh();
    ed_open(path("X.ASM"), 0);
    type("mov ax, 1");
    keys(1, KM_ALT | ';');
    run();
    CHECK("assembly comments with ;", text_is("; mov ax, 1"));
}

static void test_find_and_replace(void)
{
    puts("Finding and replacing");
    fresh();
    type("Foo foo\nbar FOO\nfoo");
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'F');
    type("foo\n");
    run();
    CHECK("Ctrl-F finds lower case in any case", files[cur]->sel && files[cur]->cy == 0 && files[cur]->sx == 0);
    keys(1, DK_F3);
    run();
    CHECK("F3 finds the next", files[cur]->cy == 0 && files[cur]->sx == 4);
    keys(2, DK_F3, DK_F3);
    run();
    CHECK("...and the next two", files[cur]->cy == 2 && files[cur]->sx == 0);
    keys(1, DK_F3);
    run();
    CHECK("...then goes round to the top, and says so", files[cur]->cy == 0 && strstr(row_text(24), "top") != NULL);
    keys(1, KM_SHIFT | DK_F3);
    run();
    CHECK("Shift-F3 goes back", files[cur]->cy == 2);
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'F');
    type("FOO\n");
    run();
    CHECK("a capital makes case count", files[cur]->cy == 1 && files[cur]->sx == 4);
    keys(3, DK_ESC, KM_CTRL | DK_HOME, KM_CTRL | 'R');
    type("foo\nbaz\nA");
    run();
    CHECK("Replace All", text_is("baz baz\nbar baz\nbaz"));
    CHECK("...says how many", strstr(row_text(24), "4 replaced") != NULL);
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("one Ctrl-Z takes them all back", text_is("Foo foo\nbar FOO\nfoo"));
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'R');
    type("foo\nqq\nnys");
    run();
    CHECK("Replace one at a time: No, Yes, Stop", text_is("Foo qq\nbar FOO\nfoo"));
    keys(2, KM_CTRL | 'F', DK_BACKSPACE);
    type("zzz\n");
    run();
    CHECK("not found says so", strstr(row_text(24), "Not found") != NULL);
    keys(1, KM_CTRL | 'G');
    type("3\n");
    run();
    CHECK("Ctrl-G goes to a line", files[cur]->cy == 2);
}

static void test_brackets_and_colours(void)
{
    int r = 2;
    puts("Brackets and colours");
    fresh();
    write_file("COL.C", "#include <stdio.h>\n/* a\n   comment */\nint x = 42; // note\nchar *s = \"hi\";\nif (x) { return; }\n", -1);
    ed_open(path("COL.C"), 0);
    run();
    CHECK("#include is a directive", attr_at(r, col_of(r, "#include")) == attr[A_PREPROC]);
    CHECK("<stdio.h> is a string", attr_at(r, col_of(r, "<stdio.h>")) == attr[A_STRING]);
    CHECK("a comment over two lines", attr_at(r + 2, col_of(r + 2, "comment")) == attr[A_COMMENT]);
    CHECK("int is a type", attr_at(r + 3, col_of(r + 3, "int")) == attr[A_TYPE]);
    CHECK("42 is a number", attr_at(r + 3, col_of(r + 3, "42")) == attr[A_NUMBER]);
    CHECK("// starts a comment", attr_at(r + 3, col_of(r + 3, "note")) == attr[A_COMMENT]);
    CHECK("\"hi\" is a string", attr_at(r + 4, col_of(r + 4, "\"hi\"")) == attr[A_STRING]);
    CHECK("return is a keyword", attr_at(r + 5, col_of(r + 5, "return")) == attr[A_KEYWORD]);
    CHECK("line numbers", strncmp(row_text(r) + 1, "  1 ", 4) == 0);
    keys(2, KM_CTRL | DK_END, DK_HOME);
    keys(3, DK_RIGHT, DK_RIGHT, DK_RIGHT);
    run();
    CHECK("the bracket at the cursor and its pair light up", attr_at(r + 5, col_of(r + 5, "(x)")) == attr[A_MATCH]
          && attr_at(r + 5, col_of(r + 5, "(x)") + 2) == attr[A_MATCH]);
    keys(4, DK_RIGHT, DK_RIGHT, DK_RIGHT, DK_RIGHT);
    keys(1, KM_CTRL | 'B');
    run();
    CHECK("Ctrl-B jumps to the matching bracket", files[cur]->ln[files[cur]->cy].s[files[cur]->cx] == '}');
    write_file("T.ASM", "start:  mov ax, 0x10 ; go\n        int 21h\n", -1);
    ed_open(path("T.ASM"), 0);
    run();
    CHECK("asm: a label", attr_at(r, col_of(r, "start:")) == attr[A_PREPROC]);
    CHECK("asm: an instruction", attr_at(r, col_of(r, "mov")) == attr[A_KEYWORD]);
    CHECK("asm: a register", attr_at(r, col_of(r, "ax")) == attr[A_TYPE]);
    CHECK("asm: a comment", attr_at(r, col_of(r, "; go")) == attr[A_COMMENT]);
    CHECK("asm: 21h is a number", attr_at(r + 1, col_of(r + 1, "21h")) == attr[A_NUMBER]);
    write_file("T.PAS", "program Hi; { a\ncomment }\nbegin WriteLn('x') end.\n", -1);
    ed_open(path("T.PAS"), 0);
    run();
    CHECK("pascal: keywords in any case", attr_at(r, col_of(r, "program")) == attr[A_KEYWORD]);
    CHECK("pascal: a { comment } over two lines", attr_at(r + 1, col_of(r + 1, "comment")) == attr[A_COMMENT]);
    CHECK("pascal: a string", attr_at(r + 2, col_of(r + 2, "'x'")) == attr[A_STRING]);
    write_file("MAKEFILE", "# build\nall: x.o\n\t$(CC) -o x\n", -1);
    ed_open(path("MAKEFILE"), 0);
    run();
    CHECK("make: a target", attr_at(r + 1, col_of(r + 1, "all")) == attr[A_KEYWORD]);
    CHECK("make: a variable", attr_at(r + 2, col_of(r + 2, "$(CC)")) == attr[A_TYPE]);
}

static void test_menus_dialogs_files(void)
{
    puts("Menus, dialogs and several files");
    fresh();
    keys(1, KM_ALT | 'O');
    keys(1, DK_ENTER);
    run();
    CHECK("Alt-O, Enter: the first option (line numbers) turns off", opt_numbers == 0);
    keys(2, DK_F10, DK_RIGHT);
    keys(4, DK_RIGHT, DK_RIGHT, DK_RIGHT, DK_RIGHT);
    keys(10, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN);
    keys(1, DK_ENTER);
    run();
    CHECK("F10, arrows, Enter: the colours change", theme == 1);
    keys(2, KM_ALT | 'O', 'c');
    keys(2, KM_ALT | 'O', 'c');
    keys(2, KM_ALT | 'O', 'c');
    run();
    CHECK("a menu's letter picks its item, through the five themes", theme == 4);
    keys(2, KM_ALT | 'O', 'c');
    run();
    CHECK("...and round to Follow DOSDev", theme == 0);
    keys(1, KM_ALT | 'O');
    key('n');
    run();
    write_file("ONE.TXT", "one\n", -1);
    write_file("TWO.TXT", "two\n", -1);
    {
        char cwd[600];
        if (getcwd(cwd, sizeof cwd) && chdir(dir) == 0) {
            keys(1, KM_CTRL | 'O');
            type("ONE.TXT\n");
            keys(1, KM_CTRL | 'O');
            type("TWO.TXT\n");
            run();
            CHECK("Ctrl-O opens a file by name", nfiles == 2 && strstr(files[0]->path, "ONE.TXT") && strstr(files[1]->path, "TWO.TXT"));
            CHECK("...and an untouched new file makes way", nfiles == 2);
            keys(1, DK_F6);
            run();
            CHECK("F6 goes to the next file", cur == 0);
            keys(1, KM_ALT | '2');
            run();
            CHECK("Alt-2 to the second", cur == 1);
            keys(2, KM_ALT | 'W', DK_END);
            run();
            CHECK("the Window menu lists them", t_snapped && strstr(snap_row(10), "1 ONE.TXT") && strstr(snap_row(11), "2 TWO.TXT"));
            keys(1, KM_CTRL | 'O');
            keys(3, DK_TAB, DK_HOME, DK_DOWN);
            run();
            type("x");
            keys(1, KM_CTRL | 'W');
            key('n');
            run();
            CHECK("closing a changed file asks; No drops the change", nfiles == 1);
            if (chdir(cwd)) {}
        }
    }
    fresh();
    type("hi");
    keys(1, DK_F2);
    type(path("SAVED.TXT"));
    key(DK_ENTER);
    run();
    CHECK("F2 on a new file asks for its name", file_is("SAVED.TXT", "hi\r\n", -1));
    type("!");
    keys(1, KM_ALT | 'X');
    key('y');
    run();
    CHECK("Alt-X with changes asks; Yes saves, then exits", !running && file_is("SAVED.TXT", "hi!\r\n", -1));
    running = 1;
    fresh();
    keys(1, DK_F1);
    run();
    CHECK("F1 opens the manual's contents", t_snapped && strstr(snap_row(1), "DE manual") != NULL);
    keys(2, DK_F1, DK_ENTER);
    run();
    CHECK("Enter opens the first topic", t_snapped && strstr(snap_row(1), "Getting started  (1 of") != NULL);
    keys(3, DK_F1, DK_ENTER, DK_RIGHT);
    run();
    CHECK("Right goes to the next topic", t_snapped && strstr(snap_row(1), "The screen  (2 of") != NULL);
}

static void test_mouse_and_view(void)
{
    char line[300];
    int i;
    puts("The mouse, tabs and long lines");
    fresh();
    type("first line\nsecond line\nthird");
    run();
    mouse_ev(M_PRESS, 3, 1 + 4 + 2);
    mouse_ev(M_RELEASE, 3, 1 + 4 + 2);
    run();
    CHECK("a click puts the cursor there", files[cur]->cy == 1 && files[cur]->cx == 2);
    mouse_ev(M_PRESS, 2, 5);
    mouse_ev(M_DRAG, 3, 9);
    mouse_ev(M_RELEASE, 3, 9);
    run();
    CHECK("dragging selects", files[cur]->sel && files[cur]->sy == 0 && files[cur]->sx == 0 && files[cur]->cy == 1 && files[cur]->cx == 4);
    fresh();
    type("\tx");
    run();
    CHECK("Tab inserts spaces by default", text_is("    x"));
    keys(1, KM_ALT | 'O');
    key('s');
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("\tx");
    run();
    CHECK("...or a tab, when chosen", text_is("\tx"));
    CHECK("a tab shows as spaces to the next 8", (t_screen[2 * 80 + 5 + 8] & 0xFF) == 'x');
    opt_spaces = 1;
    fresh();
    for (i = 0; i < 200; i++)
        line[i] = (char)('a' + i % 26);
    line[200] = 0;
    type(line);
    run();
    CHECK("a long line scrolls sideways to the cursor", files[cur]->left > 100 && t_ccol < 79);
    keys(1, DK_HOME);
    run();
    CHECK("...and back", files[cur]->left == 0);
    keys(1, DK_INS);
    type("XY");
    run();
    CHECK("Ins: overwrite", files[cur]->ln[0].len == 200 && files[cur]->ln[0].s[0] == 'X' && t_cursor == 2);
    keys(1, DK_INS);
    run();
}

static void test_suggestions(void)
{
    puts("Suggestions and the reference");
    fresh();
    ed_open(path("SUG.C"), 0);
    type("int counter_value = 0;\ncou");
    run();
    CHECK("a word from the file is suggested, dimmed", strstr(row_text(3), "counter_value") && attr_at(3, col_of(3, "nter_value")) == attr[A_GHOST]);
    CHECK("the status line says what Tab types", strstr(row_text(24), "Tab counter_value") != NULL);
    keys(1, DK_TAB);
    run();
    CHECK("Tab takes it", text_is("int counter_value = 0;\ncounter_value"));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("one Ctrl-Z takes it back", text_is("int counter_value = 0;\ncou"));
    keys(2, DK_END, DK_ENTER);
    type("pri");
    run();
    CHECK("a library function is suggested", strstr(row_text(4), "printf") != NULL);
    CHECK("...with how it's written", strstr(row_text(24), "int printf(const char *format") != NULL);
    keys(1, DK_TAB);
    type("(\"%d\", ");
    run();
    CHECK("inside its brackets, the status line shows it", strstr(row_text(24), "int printf(const char *format, ...)") != NULL);
    keys(2, DK_END, DK_ENTER);
    type("// cou");
    run();
    CHECK("no suggestions in a comment", sug_ghost(files[cur], NULL) == NULL);
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("str");
    keys(1, KM_CTRL | ' ');
    run();
    CHECK("Ctrl-Space lists the candidates", t_snapped && strstr(snap_row(4), "strcat") && strstr(snap_row(5), "strchr"));
    keys(3, KM_CTRL | ' ', DK_DOWN, DK_ENTER);
    run();
    CHECK("...Down, Enter takes the second", text_is("strchr"));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("strl");
    keys(2, KM_CTRL | ' ', 'e');
    keys(1, DK_ENTER);
    run();
    CHECK("...typing narrows the list", text_is("strlen"));
    keys(1, KM_CTRL | DK_F1);
    run();
    CHECK("Ctrl-F1 shows the word's entry", t_snapped && strstr(snap_row(1), " strlen ") && col_of(5, "size_t strlen") < 0 && strstr(snap_row(5), "size_t strlen(const char *s);"));
    keys(1, KM_ALT | 'O');
    key('g');
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("int counter;\ncou");
    run();
    CHECK("Options: suggestions as you type, off", !opt_suggest && sug_ghost(files[cur], NULL) == NULL);
    opt_suggest = 1;
    fresh();
    ed_open(path("SUG.PAS"), 0);
    type("WRITEL");
    run();
    CHECK("Pascal: capitals give capitals", strstr(row_text(2), "WRITELN") != NULL);
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("writel");
    keys(1, DK_TAB);
    run();
    CHECK("...and lower case gives the usual spelling", text_is("WriteLn"));
    fresh();
    ed_open(path("SUG.ASM"), 0);
    type("mo");
    keys(1, DK_TAB);
    run();
    CHECK("assembly: mo gives mov", text_is("mov"));
    keys(1, KM_SHIFT | DK_F1);
    type("21h");
    run();
    CHECK("Shift-F1: the reference, searched", t_snapped && strstr(snap_row(5), "INT 21h/") != NULL);
    keys(2, DK_END, ' ');
    type("21h");
    keys(1, KM_CTRL | DK_F1);
    run();
    CHECK("Ctrl-F1 on a word with no entry searches for it", t_snapped && strstr(snap_row(3), "21h") && strstr(snap_row(5), "INT 21h/"));
}


/* ---- the IDE: building, messages, finding, symbols, definitions ------------------ */

static int parsed(const char *line, int kind, const char *file, int lno, int col, const char *text)
{
    char f[260];
    const char *t;
    int k, l, c, at = msg_parse(line, &k, f, sizeof f, &l, &c, &t);
    if (!file)
        return !at && k == kind;
    if (at && k == kind && !strcmp(f, file) && l == lno && c == col && !strcmp(t, text))
        return 1;
    printf("        [%s] gave %d kind %d [%s] %d:%d [%s]\n", line, at, k, at ? f : "", l, c, t);
    return 0;
}

static void test_parse(void)
{
    puts("What compilers say");
    CHECK("GCC: file, line, column, error", parsed("MAIN.C:12:5: error: expected ';' before '}' token", M_ERROR, "MAIN.C", 12, 5, "expected ';' before '}' token"));
    CHECK("GCC: a warning with no column", parsed("src/UTIL.C:7: warning: unused variable 'x'", M_WARNING, "src/UTIL.C", 7, 0, "unused variable 'x'"));
    CHECK("GCC: a fatal error", parsed("MAIN.C:1:10: fatal error: NOPE.H: No such file or directory", M_ERROR, "MAIN.C", 1, 10, "NOPE.H: No such file or directory"));
    CHECK("GCC: a note, with a drive", parsed("c:/djgpp/include/stdio.h:40:5: note: expected 'int'", M_NOTE, "c:/djgpp/include/stdio.h", 40, 5, "expected 'int'"));
    CHECK("NASM", parsed("MAIN.ASM:7: error: parser: instruction expected", M_ERROR, "MAIN.ASM", 7, 0, "parser: instruction expected"));
    CHECK("Open Watcom", parsed("MAIN.C(12): Error! E1009: Expecting ';' but found '}'", M_ERROR, "MAIN.C", 12, 0, "Expecting ';' but found '}'"));
    CHECK("Open Watcom: a warning", parsed("MAIN.C(5): Warning! W202: Symbol 'x' has been defined, but not referenced", M_WARNING, "MAIN.C", 5, 0, "Symbol 'x' has been defined, but not referenced"));
    CHECK("Free Pascal", parsed("MAIN.PAS(12,5) Error: Identifier not found \"X\"", M_ERROR, "MAIN.PAS", 12, 5, "Identifier not found \"X\""));
    CHECK("Free Pascal: a hint is a note", parsed("MAIN.PAS(3,1) Hint: Unit \"Crt\" not used", M_NOTE, "MAIN.PAS", 3, 1, "Unit \"Crt\" not used"));
    CHECK("Turbo Pascal", parsed("MAIN.PAS(12): Error 3: Unknown identifier.", M_ERROR, "MAIN.PAS", 12, 0, "Unknown identifier."));
    CHECK("JWasm", parsed("MAIN.ASM(7) : Error A2008: syntax error : mov", M_ERROR, "MAIN.ASM", 7, 0, "syntax error : mov"));
    CHECK("Turbo C", parsed("Error MAIN.C 12: Undefined symbol 'x' in function main", M_ERROR, "MAIN.C", 12, 0, "Undefined symbol 'x' in function main"));
    CHECK("Turbo C: a warning, with a path", parsed("Warning D:\\HELLO\\MAIN.C 5: 'y' is assigned a value that is never used", M_WARNING, "D:\\HELLO\\MAIN.C", 5, 0, "'y' is assigned a value that is never used"));
    CHECK("the linker: an error that says nowhere", parsed("MAIN.O:MAIN.C:(.text+0x1c): undefined reference to `foo'", M_ERROR, NULL, 0, 0, NULL));
    CHECK("make stopping is an error", parsed("make: *** [Makefile:8: MAIN.EXE] Error 1", M_ERROR, NULL, 0, 0, NULL));
    CHECK("GCC's 'In function' is just text", parsed("MAIN.C: In function 'main':", M_TEXT, NULL, 0, 0, NULL));
    CHECK("...and so is a summary", parsed("Errors: 0  Warnings: 0", M_TEXT, NULL, 0, 0, NULL));
}

static void test_build(void)
{
    Project pr;
    Buffer *b;
    struct stat st;
    puts("Building, running and messages");
    mkdir(path("PROJ"), 0777);
    mkdir(path("PROJ/SUB"), 0777);
    write_file("PROJ/project.ini", "# A DOSDev project\n[project]\nname = Demo\nbuild_on = dos\n"
               "build = printf 'MAIN.C:3:10: error: expected semicolon\\nMAIN.C: In function x:\\nMAIN.C:4: warning: unused x\\nSUB/UTIL.C(4): Error! E1009: bad\\n'\n"
               "output = MAIN.EXE\nrun = echo ran > RAN.TXT\n", -1);
    write_file("PROJ/MAIN.C", "int main(void)\n{\n    int x\n    return util_fn();\n}\n", -1);
    write_file("PROJ/SUB/UTIL.C", "/* util */\n#include \"UTIL.H\"\n\nint util_fn(void)\n{\n    return 1;\n}\n", -1);
    write_file("PROJ/SUB/UTIL.H", "int util_fn(void);\n", -1);
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    b = files[cur];
    proj_find(b, &pr);
    CHECK("the project is the folder with project.ini", strstr(pr.dir, "/PROJ") && !strcmp(pr.name, "Demo") && !strcmp(pr.output, "MAIN.EXE"));
    CHECK("...it builds in DOS, so its build command is used", !strncmp(pr.build, "printf", 6) && !strcmp(pr.build_from, "project.ini"));
    keys(1, DK_F9);
    run();
    CHECK("F9 builds, and a failed build opens the messages", t_snapped && strstr(snap_row(1), "Build: 2 errors, 1 warning"));
    CHECK("...each line, errors marked", strstr(snap_row(2), "error") && strstr(snap_row(2), "MAIN.C(3): expected semicolon") && strstr(snap_row(5), "UTIL.C(4): bad"));
    CHECK("...counted", msgs_count(M_ERROR) == 2 && msgs_count(M_WARNING) == 1 && msgs_count(M_TEXT) == 1);
    CHECK("the line with the error is marked in the margin", attr_at(4, 1) == attr[A_MARKERR] && attr_at(5, 1) == attr[A_MARKWARN] && attr_at(3, 1) == attr[A_GUTTER]);
    keys(1, DK_F8);
    run();
    CHECK("F8 goes to the first error, at its column", b->cy == 2 && b->cx == 9);
    CHECK("...and the status line says what's wrong", strstr(row_text(24), "error") && strstr(row_text(24), "expected semicolon"));
    keys(1, KM_CTRL | KM_SHIFT | 'F');
    type("util_fn\n");
    run();
    CHECK("search keeps the build and its markers", msgs_count(M_FOUND) == 3 && msgs_count(M_ERROR) == 2
          && attr_at(4, 1) == attr[A_MARKERR] && snap_has("Tab Build"));
    keys(1, DK_F8);
    run();
    CHECK("search navigation starts with its own first match", b->cy == 3 && b->cx == 11);
    keys(2, DK_F7, DK_TAB);
    run();
    CHECK("Tab returns to Build", snap_has("Build: 2 errors") && snap_has("Tab Search"));
    keys(1, DK_F8);
    run();
    CHECK("F8 again: the warning", b->cy == 3);
    keys(1, DK_F8);
    run();
    CHECK("...and the error in a file that wasn't open: it's opened", files[cur] != b && strstr(files[cur]->path, "UTIL.C") && files[cur]->cy == 3);
    keys(1, KM_SHIFT | DK_F8);
    run();
    CHECK("Shift-F8 goes back", files[cur] == b && b->cy == 3);
    keys(1, KM_ALT | DK_LEFT);
    run();
    CHECK("Alt-Left goes back to where the cursor was", files[cur] != b && files[cur]->cy == 3);
    keys(1, KM_ALT | DK_LEFT);
    run();
    CHECK("...and again", files[cur] == b && b->cy == 3);
    keys(3, KM_CTRL | DK_HOME, DK_ENTER, DK_ENTER);
    run();
    CHECK("messages move with their lines as lines come and go", msgs_at(b, 4) && msgs_at(b, 4)->kind == M_ERROR && !msgs_at(b, 2));
    keys(2, KM_CTRL | 'Z', KM_CTRL | 'Z');
    run();
    CHECK("...and back with undo", msgs_at(b, 2) && msgs_at(b, 2)->kind == M_ERROR);
    keys(1, DK_F7);
    run();
    CHECK("F7 lists the messages again", t_snapped && strstr(snap_row(1), "Build: 2 errors"));
    keys(3, DK_F7, DK_END, DK_ENTER);
    run();
    CHECK("...and Enter on one goes to it", strstr(files[cur]->path, "UTIL.C") && files[cur]->cy == 3);

    keys(3, DK_F7, DK_TAB, DK_ESC);
    key(DK_F8);
    run();
    CHECK("back on Search, F8 continues at the second match", strstr(files[cur]->path, "UTIL.C") && files[cur]->cy == 3);
    keys(1, KM_CTRL | 'P');
    type("sub/util.h\n");
    run();
    CHECK("Ctrl-P opens a project-relative path, any case", strstr(files[cur]->path, "SUB/UTIL.H") != NULL);
    CHECK("project frame and build shortcuts", strstr(row_text(1), "Demo / UTIL.H") && strstr(row_text(24), "Ctrl-F9 Run"));
    keys(1, KM_ALT | DK_LEFT);
    run();
    CHECK("back from Ctrl-P keeps the cursor", strstr(files[cur]->path, "UTIL.C") && files[cur]->cy == 3);

    write_file("PROJ/project.ini", "[project]\nbuild_on = dos\nbuild = printf 'MAIN.C:3: warning: unused x\\n'; touch MAIN.EXE\n"
               "output = MAIN.EXE\nrun = echo ran > RAN.TXT\n", -1);
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    keys(1, DK_F9);
    run();
    CHECK("a build that works: said on the status line", t_execs > 0 && strstr(row_text(24), "Built MAIN.EXE, with 1 warning"));
    CHECK("...its warnings marked all the same", attr_at(4, 1) == attr[A_MARKWARN]);
    t_last_exec[0] = 0;
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("Ctrl-F9 with nothing changed: no build, it just runs", !strcmp(t_last_exec, "echo ran > RAN.TXT") && stat(path("PROJ/RAN.TXT"), &st) == 0);
    CHECK("...and says it ended", strstr(row_text(24), "echo ended"));
    keys(1, KM_ALT | DK_F5);
    run();
    CHECK("Alt-F5 shows the program's screen", t_user_screens == 1);
    keys(3, KM_ALT | 'P', 'c', 'x');
    keys(2, DK_ENTER, DK_ENTER);
    run();
    proj_find(files[cur], &pr);
    CHECK("Project > Commands sets the build command, for now", !strcmp(pr.build, "x") && !strcmp(pr.build_from, "Commands"));

    mkdir(path("BAT"), 0777);
    write_file("BAT/BUILD.BAT", "@ECHO OFF\r\ngcc -o HI.EXE HI.C\r\n", -1);
    write_file("BAT/HI.C", "int main(void) { return 0; }\n", -1);
    fresh();
    ed_open(path("BAT/HI.C"), 0);
    proj_find(files[cur], &pr);
    CHECK("no project.ini: BUILD.BAT builds", !strcmp(pr.build, "BUILD.BAT") && !strcmp(pr.build_from, "BUILD.BAT") && !pr.run[0]);
    mkdir(path("LOOSE"), 0777);
    write_file("LOOSE/HELLO.C", "int main(void) { return 0; }\n", -1);
    fresh();
    ed_open(path("LOOSE/HELLO.C"), 0);
    keys(1, DK_F9);
    run();
    CHECK("nothing to build with: F9 asks, with a guess", t_snapped && snap_has("gcc -Wall -g -o HELLO.EXE -x c HELLO.C"));
    /* 0.14.6: Open Watcom says its error on the screen, and BUILD.BAT adds
     * its .ERR file to BUILD.LOG: one error, not two. */
    mkdir(path("OW"), 0777);
    write_file("OW/project.ini", "[project]\nname = Ow\nbuild_on = dos\n"
               "build = printf 'MAIN.C(3): Error! E1009: bad\\n'; printf 'MAIN.C(3): Error! E1009: bad\\n' > BUILD.LOG\n"
               "output = MAIN.EXE\n", -1);
    write_file("OW/MAIN.C", "int main(void)\n{\n    int x\n}\n", -1);
    fresh();
    ed_open(path("OW/MAIN.C"), 0);
    keys(1, DK_F9);
    run();
    CHECK("the same error from the screen and from BUILD.LOG is one error", t_snapped && snap_has("Build: 1 error") && msgs_count(M_ERROR) == 1);
}

static void test_find_files(void)
{
    puts("Find in files");
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    keys(2, KM_CTRL | DK_END, DK_ENTER);
    type("/* util_fn, not saved */");
    keys(1, KM_CTRL | KM_SHIFT | 'F');
    type("util_fn");
    keys(1, DK_ENTER);
    run();
    CHECK("Ctrl-Shift-F finds it in every file of the project", t_snapped && strstr(snap_row(1), "\"util_fn\": 4 found"));
    CHECK("...in what's open, saved or not", strstr(snap_row(2), "MAIN.C(4)") && strstr(snap_row(3), "MAIN.C(6): /* util_fn, not saved */"));
    CHECK("...and in the files on disk", strstr(snap_row(4), "SUB/UTIL.C(4): int util_fn(void)") || strstr(snap_row(5), "SUB/UTIL.C(4): int util_fn(void)"));
    keys(1, DK_F8);
    run();
    CHECK("F8 goes to each", files[cur]->cy == 3 && files[cur]->cx == 11);
    keys(1, KM_CTRL | KM_SHIFT | 'F');
    type("nothing_like_this");
    keys(1, DK_ENTER);
    run();
    CHECK("nothing found: said so", strstr(row_text(24), "isn't in any file"));
}

static int has_sym(const Sym *s, int n, const char *name, int line, char kind)
{
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(s[i].name, name) && s[i].line == line && s[i].kind == kind)
            return 1;
    return 0;
}

static int scan(int lang, const char *text, Sym *s)
{
    Buffer *b = buf_new();
    int n;
    b->lang = lang;
    buf_insert(b, 0, 0, text, (int)strlen(text));
    n = sym_scan(lang, b->ln, b->n, s, 64);
    buf_free(b);
    return n;
}

/* 0.13.2 keeps each file's definitions between one F12 and the next: what
 * is kept must never be older than the file. */
/* Is t anywhere on the screen? */
static int on_screen(const char *t)
{
    int r;
    for (r = 0; r < t_rows; r++)
        if (strstr(row_text(r), t))
            return 1;
    return 0;
}

static void test_lesson(void)
{
    FILE *f;
    char line[80] = "";
    puts("0.14: the Learner: a lesson beside the code, and what else there is to read (LEARN.C)");
    mkdir(path("LES"), 0777);
    write_file("LES/project.ini", "[project]\nname = LES\n", -1);
    write_file("LES/MAIN.C", "int main(void)\n{\n    return 0;\n}\n", -1);
    mkdir(path("NOLES"), 0777);
    write_file("NOLES/project.ini", "[project]\nname = NOLES\n", -1);
    write_file("NOLES/MAIN.C", "int x;\n", -1);
    write_file("LES/LESSON.MD",
        "# Lines\n\n## Idea: What a line is\nA line is the pixels **closest** to it.\n\n"
        "## Build: The simple way\n```c file=DRAW.C change\n+int dx = x1 - x0;\n```\n\n"
        "## Check\nYou should see a white diagonal.\n", -1);
    fresh();
    lp_reset();
    CHECK("the screen is wide enough for the test", scr_size(50, 132) == 0);
    ed_open(path("NOLES/MAIN.C"), 0);
    keys(1, DK_F4);
    run();
    CHECK("F4 in a project with no lesson says so", lp_width() == 0 && on_screen("has no lesson"));
    ed_open(path("LES/MAIN.C"), 0);
    keys(1, DK_F4);
    run();
    CHECK("F4 shows the lesson beside the text, which keeps the rest", lp_width() == 46 && lp_focused() && view_w() == SC - 46 && view_x() == 0);
    CHECK("...its title, the step's kind and title, and its words", on_screen(" Lines ") && on_screen("Idea  What a line is") && on_screen("A line is the pixels closest to it."));
    CHECK("...and where in the lesson it is", on_screen(" 1/3 ") && on_screen("Alt-.") && !on_screen("Alt-,"));
    type("zz");
    run();
    CHECK("typing does not reach the text while the keys are in it", B_CUR->ln[0].len == 14);
    keys(1, DK_RIGHT);
    run();
    CHECK("Right turns to the next step: a change, with its file", on_screen("Build  The simple way") && on_screen("DRAW.C") && on_screen("+ int dx = x1 - x0;") && on_screen(" 2/3 "));
    keys(1, DK_ESC);
    run();
    CHECK("Esc gives the keys back; the lesson stays", !lp_focused() && lp_width() == 46);
    type("/");
    run();
    CHECK("...and typing is the text's again", B_CUR->ln[0].len == 15);
    keys(1, KM_ALT | '.');
    run();
    CHECK("Alt-. turns the step from the text", on_screen("You should see a white diagonal.") && !lp_focused() && on_screen(" 3/3 "));
    keys(2, KM_ALT | '.', KM_ALT | ',');
    run();
    CHECK("the last step is the last; Alt-, goes back", on_screen(" 2/3 "));
    f = fopen(path("LES/LESSON.PLC"), "r");
    if (f) {
        if (!fgets(line, sizeof line, f)) line[0] = 0;
        fclose(f);
    }
    CHECK("the place is kept in the project: the step, and the furthest reached", !strcmp(line, "LESSON.MD 1 2\n"));
    keys(1, KM_CTRL | '\\');
    run();
    CHECK("the text can still be split beside it", split && lp_width() == 46 && view_w() == (SC - 46) / 2);
    keys(1, KM_CTRL | '\\');
    run();
    keys(1, KM_SHIFT | DK_F4);
    run();
    CHECK("Shift-F4 gives it the whole screen; the text keeps its width underneath", lp_width() == 0 && lp_focused() && view_w() == SC && (t_screen[t_cols] & 0xFF) == CH_TLL && on_screen("Build  The simple way"));
    keys(1, DK_ESC);
    run();
    CHECK("...and Esc flips back to the work", !lp_focused() && lp_width() == 0 && !on_screen("The simple way"));
    lp_reset();
    ed_command(C_LESSON);
    ed_draw();
    CHECK("opened again, it is at the step it was left on", on_screen(" 2/3 "));
    keys(1, KM_ALT | 'L');
    run();
    CHECK("Alt-L is the Learner's key too: from inside, it takes it away", lp_width() == 0 && !lp_focused());
    keys(1, KM_ALT | 'L');
    run();
    CHECK("...and from the text, it brings it back", lp_focused() && on_screen(" 2/3 "));
    keys(2, DK_F4, DK_F4);
    run();
    CHECK("F4 from inside takes it away; F4 again brings it back", lp_width() == 46);
    ed_open(path("NOLES/MAIN.C"), 0);
    ed_draw();
    CHECK("a file of another project: the lesson goes", lp_width() == 0 && !on_screen("Lines"));
    lp_reset();
    scr_size(25, 80);
    ed_open(path("LES/MAIN.C"), 0);
    keys(1, DK_F4);
    run();
    CHECK("on a narrow screen F4 gives it the whole screen", lp_width() == 0 && lp_focused() && on_screen("The simple way"));
    keys(1, DK_ESC);
    run();
    CHECK("...and Esc flips back", !lp_focused() && !on_screen("The simple way"));
    keys(1, KM_ALT | ',');
    run();
    CHECK("...Alt-, there flips to it, a step back", lp_focused() && on_screen("What a line is"));
    lp_reset();

    /* 0.14.4: a lesson not begun shows itself at DE's start. */
    CHECK("the screen is wide again", scr_size(50, 132) == 0);
    rename(path("LES/LESSON.PLC"), path("LES/LESSON.OLD"));   /* (the place the tests above left, put back below) */
    lp_begin();
    run();
    CHECK("a lesson not begun is beside the text at the start, the keys still in the text", lp_width() == 46 && !lp_focused() && on_screen("What a line is") && on_screen("Alt-L goes into it"));
    keys(1, KM_ALT | '.');
    run();
    CHECK("...Alt-. turns its step, which keeps its place", on_screen("The simple way") && !lp_focused());
    lp_reset();
    lp_begin();
    run();
    CHECK("...and one that was begun waits for Alt-L", lp_width() == 0);
    /* 0.14.5: ...unless DE was left in this project with it showing. */
    opt_lesson = 1;
    lp_begin();
    run();
    CHECK("...unless DE.SES says it was beside the text: then it is back, at its place", lp_width() == 46 && !lp_focused() && lp_lesson_shown() && on_screen("The simple way"));
    opt_lesson = 0;
    lp_reset();
    CHECK("...and hidden, it is not what the session would keep", !lp_lesson_shown());
    ed_open(path("NOLES/MAIN.C"), 0);
    lp_begin();
    run();
    CHECK("...as does a project with no lesson, without a word", lp_width() == 0 && !on_screen("has no lesson"));
    ed_open(path("LES/MAIN.C"), 0);
    lp_reset();
    remove(path("LES/LESSON.PLC"));
    rename(path("LES/LESSON.OLD"), path("LES/LESSON.PLC"));

    /* 0.14.1: the list of what there is to read, and the shelf. */
    mkdir(path("SHELF"), 0777);
    write_file("SHELF/INDEX.DL", "Lessons: 3D graphics\tPoints in space\tL001.MD\ttutorial:threed/points\n"
                                 "Manuals\tDE, the editor\tM001.TXT\tmanual:DE/DE.TXT\n", -1);
    write_file("SHELF/L001.MD", "# Points in space\n\n## One\nA point has three numbers.\n\n## Two\nMore.\n", -1);
    write_file("SHELF/M001.TXT", "DE, the DOSDev Editor\n=====================\n\nAn editor.\n\nMoving around\n-------------\n  Ctrl-G  Go to a line\n", -1);
    write_file("LES/README.TXT", "Notes on this project.\n", -1);
    setenv("DOSDEV_LEARN", path("SHELF"), 1);
    scr_size(50, 132);
    ed_open(path("NOLES/MAIN.C"), 0);
    keys(1, DK_F4);
    run();
    CHECK("no lesson in the project: F4 shows the list of what there is to read", lp_focused() && on_screen(" Learner ")
          && on_screen("Lessons: 3D graphics") && on_screen("Points in space") && on_screen("Manuals") && !on_screen("This project"));
    keys(2, DK_DOWN, DK_ENTER);
    run();
    CHECK("Down steps over a heading; Enter reads: a manual in plain text", on_screen(" DE, the DOSDev Editor ") && on_screen("An editor.") && on_screen(" 1/2 "));
    keys(1, DK_RIGHT);
    run();
    CHECK("...its table of keys as written", on_screen("Moving around") && on_screen("  Ctrl-G  Go to a line"));
    keys(1, 'c');
    run();
    CHECK("C goes back to the list, the one being read marked", on_screen(" Learner ") && on_screen("\x10 DE, the editor"));
    keys(1, DK_ESC);
    run();
    CHECK("Esc in the list goes back to the reading", on_screen("Moving around") && lp_focused());
    ed_open(path("LES/MAIN.C"), 0);
    ed_draw();
    CHECK("a manual stays when the file edited is in another project", on_screen("Moving around"));
    keys(1, 'c');
    run();
    CHECK("the list there starts with the project's own", on_screen("This project") && on_screen("Its lesson") && on_screen("README.TXT"));
    keys(2, DK_HOME, DK_ENTER);
    run();
    CHECK("its lesson, at the step it was left on", on_screen(" Lines ") && on_screen(" 1/3 "));
    f = fopen(path("SHELF/PLACES.DL"), "r");
    line[0] = 0;
    if (f) {
        if (!fgets(line, sizeof line, f)) line[0] = 0;
        fclose(f);
    }
    CHECK("the manual's place is kept with the shelf", !strcmp(line, "manual:DE/DE.TXT 1 1\n"));
    ed_open(path("NOLES/MAIN.C"), 0);
    ed_draw();
    CHECK("a lesson is its project's: in another project, the list", on_screen(" Learner ") && !on_screen("Its lesson"));
    unsetenv("DOSDEV_LEARN");
    lp_reset();
    scr_size(25, 80);                  /* as the tests after this one expect */
    ed_command(C_CLOSE);
    ed_command(C_CLOSE);
}

static void test_kept_definitions(void)
{
    puts("0.13.2: definitions kept between F12s follow the files");
    mkdir(path("KEEP"), 0777);
    write_file("KEEP/project.ini", "[project]\nname = KEEP\n", -1);
    write_file("KEEP/MAIN.C", "int far_fn(void);\nint main(void)\n{\n    return far_fn();\n}\n", -1);
    write_file("KEEP/FAR.C", "/* far */\n\nint far_fn(void)\n{\n    return 1;\n}\n", -1);
    fresh();
    ed_open(path("KEEP/MAIN.C"), 0);
    ed_goto(4, 13);
    keys(1, DK_F12);
    run();
    CHECK("F12 finds it in a file that isn't open", strstr(files[cur]->path, "FAR.C") && files[cur]->cy == 2);
    ed_command(C_CLOSE);
    ed_open(path("KEEP/MAIN.C"), 0);
    ed_goto(4, 13);
    keys(1, DK_F12);
    run();
    CHECK("...and again, from what was kept", strstr(files[cur]->path, "FAR.C") && files[cur]->cy == 2);
    ed_command(C_CLOSE);
    /* changed behind DE's back: three lines lower, and longer */
    write_file("KEEP/FAR.C", "/* far */\n\n/* moved */\n\n\nint far_fn(void)\n{\n    return 1;\n}\n", -1);
    ed_open(path("KEEP/MAIN.C"), 0);
    ed_goto(4, 13);
    keys(1, DK_F12);
    run();
    CHECK("the file changed on disk: its new line", strstr(files[cur]->path, "FAR.C") && files[cur]->cy == 5);
    /* changed in DE and not saved: the text as it is */
    ed_goto(1, 1);
    keys(2, DK_ENTER, DK_ENTER);
    run();
    ed_open(path("KEEP/MAIN.C"), 0);
    ed_goto(4, 13);
    keys(1, DK_F12);
    run();
    CHECK("the file open and changed: where it is now", strstr(files[cur]->path, "FAR.C") && files[cur]->cy == 7);
    /* saved by DE, closed: the disk's, not what was kept before the save */
    keys(1, DK_F2);
    run();
    ed_command(C_CLOSE);
    ed_open(path("KEEP/MAIN.C"), 0);
    ed_goto(4, 13);
    keys(1, DK_F12);
    run();
    CHECK("saved in DE and closed: the saved line", strstr(files[cur]->path, "FAR.C") && files[cur]->cy == 7);
    ed_command(C_CLOSE);
    remove(path("KEEP/FAR.C"));
    proj_forget();
    ed_open(path("KEEP/MAIN.C"), 0);
    ed_goto(4, 13);
    keys(1, DK_F12);
    run();
    CHECK("the file gone: no definition there, only the declaration here", strstr(files[cur]->path, "MAIN.C") != NULL);
}

static void test_symbols(void)
{
    static Sym s[64];
    int n;
    puts("Symbols and definitions");
    n = scan(L_C, "#include <stdio.h>\n#define MAX 10\nstruct point {\n    int x;\n};\ntypedef struct point Point;\n"
             "typedef int (*cmp_fn)(const void *, const void *);\nstatic int add(int a, int b)\n{\n    if (a) return a;\n}\n"
             "int proto(void);\n/* fake(void) */\nint\nmain(void)\n{\n    return 0;\n}\ntypedef struct {\n    int y;\n} Thing;\n", s);
    CHECK("C: defines, structs, typedefs, functions", n == 7 && has_sym(s, n, "MAX", 1, 'd') && has_sym(s, n, "point", 2, 't')
          && has_sym(s, n, "Point", 5, 't') && has_sym(s, n, "cmp_fn", 6, 't') && has_sym(s, n, "add", 7, 'f')
          && has_sym(s, n, "main", 14, 'f') && has_sym(s, n, "Thing", 20, 't'));
    n = scan(L_ASM, "org 100h\nstart:\n    mov ax, 1\n.loop:\n    jmp start\nmsg db 'Hi$'\n%define WIDTH 80\nPRINT proc\n", s);
    CHECK("assembly: labels, data, defines, procs (not .local)", n == 4 && has_sym(s, n, "start", 1, 'l') && has_sym(s, n, "msg", 5, 'v')
          && has_sym(s, n, "WIDTH", 6, 'd') && has_sym(s, n, "PRINT", 7, 'f'));
    n = scan(L_PASCAL, "program Demo;\ntype\n  TPoint = record\n    X: Integer;\n  end;\nprocedure Show(P: TPoint);\nbegin\nend;\n"
             "FUNCTION TObj.Area: Real;\n", s);
    CHECK("Pascal: program, types, procedures, methods", n == 4 && has_sym(s, n, "Demo", 0, 's') && has_sym(s, n, "TPoint", 2, 't')
          && has_sym(s, n, "Show", 5, 'f') && has_sym(s, n, "TObj.Area", 8, 'f'));
    n = scan(L_BASIC, "DECLARE SUB Hello ()\nSUB Hello\nEND SUB\nFUNCTION Name$ (x)\nEND FUNCTION\nTop:\nDEF FNsq (x) = x * x\n", s);
    CHECK("BASIC: SUB, FUNCTION, DEF FN, labels", n == 4 && has_sym(s, n, "Hello", 1, 'f') && has_sym(s, n, "Name$", 3, 'f')
          && has_sym(s, n, "Top", 5, 'l') && has_sym(s, n, "FNsq", 6, 'f'));
    n = scan(L_BATCH, "@ECHO OFF\n:: a comment\n:START\nGOTO END\n:END\n", s);
    CHECK("batch: labels", n == 2 && has_sym(s, n, "START", 2, 'l') && has_sym(s, n, "END", 4, 'l'));
    n = scan(L_MAKE, "CC = gcc\nall: DE.EXE\n\nDE.EXE: MAIN.C\n> $(CC) -o $@ $^\n.PHONY: all\nX := 1\n", s);
    CHECK("Makefile: targets", n == 2 && has_sym(s, n, "all", 1, 'l') && has_sym(s, n, "DE.EXE", 3, 'l'));
    n = scan(L_INI, "[project]\nname = x\n[more]\n", s);
    CHECK("INI: sections", n == 2 && has_sym(s, n, "project", 0, 's') && has_sym(s, n, "more", 2, 's'));
    n = scan(L_TEXT, "DE manual\n=========\n\nSpeed\n-----\ntext\n# Markdown heading\n", s);
    CHECK("text: underlined headings, and # headings", n == 3 && has_sym(s, n, "DE manual", 0, 's') && has_sym(s, n, "Speed", 3, 's')
          && has_sym(s, n, "Markdown heading", 6, 's'));

    fresh();
    ed_open(path("PROJ/SUB/UTIL.C"), 0);
    keys(1, KM_CTRL | 'L');
    run();
    CHECK("Ctrl-L lists the file's symbols", t_snapped && strstr(snap_row(1), "Symbols in UTIL.C") && strstr(snap_row(5), "util_fn"));
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    write_file("PROJ/MAIN.C", "int main(void)\n{\n    int x;\n    return util_fn();\n}\nstatic void helper(void)\n{\n}\n", -1);
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    keys(1, KM_CTRL | 'L');
    type("hel");
    keys(1, DK_ENTER);
    run();
    CHECK("...typing finds one, Enter goes to it, at its name", files[cur]->cy == 5 && files[cur]->cx == 12);
    ed_goto(4, 13);
    keys(1, DK_F12);
    run();
    CHECK("F12 goes to the definition, in a file that isn't open", strstr(files[cur]->path, "UTIL.C") && files[cur]->cy == 3 && files[cur]->cx == 4);
    keys(1, DK_F12);
    run();
    CHECK("...on the definition itself, it says so", strstr(row_text(24), "This is where util_fn is defined"));
    ed_goto(2, 12);
    keys(1, DK_F12);
    run();
    CHECK("F12 on #include \"UTIL.H\" opens it", strstr(files[cur]->path, "UTIL.H") != NULL);
    keys(1, KM_ALT | DK_LEFT);
    run();
    CHECK("Alt-Left comes back", strstr(files[cur]->path, "UTIL.C") && files[cur]->cy == 1);
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    keys(2, KM_CTRL | DK_END, DK_ENTER);
    type("strlen");
    keys(1, DK_F12);
    run();
    CHECK("F12 on a library function shows its reference entry", t_snapped && strstr(snap_row(1), " strlen "));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("nowhere_at_all");
    keys(1, DK_F12);
    run();
    CHECK("...and on a name defined nowhere, says so", strstr(row_text(24), "No definition of nowhere_at_all"));
}

/* A project made from DOSDev's SDL3 or PDCurses types: the reference knows
 * the library, F12 finds its headers in LIBS, Find in files leaves LIBS out,
 * and Project > Debug runs the project's debug command. */
static void test_libraries(void)
{
    const Ref *r;
    struct stat st;
    puts("Libraries, Debug and the manual");
    r = ref_find(L_C, "SDL_RenderGeometry", 18);
    CHECK("the reference has SDL3", r && !strcmp(r->where, "<SDL3/SDL.h>"));
    r = ref_find(L_C, "mvprintw", 8);
    CHECK("...and curses", r && !strcmp(r->where, "<curses.h>"));
    mkdir(path("SDLP"), 0777);
    mkdir(path("SDLP/LIBS"), 0777);
    mkdir(path("SDLP/LIBS/SDL3"), 0777);
    mkdir(path("SDLP/LIBS/SDL3/INCLUDE"), 0777);
    mkdir(path("SDLP/LIBS/SDL3/INCLUDE/SDL3"), 0777);
    write_file("SDLP/LIBS/SDL3/INCLUDE/SDL3/SDL.h", "/* SDL3 */\nbool SDL_Init(SDL_InitFlags flags);\n", -1);
    write_file("SDLP/project.ini", "[project]\nname = Cube\nbuild_on = linux\nbuild = make\noutput = MAIN.EXE\n"
               "run = MAIN.EXE\ndebug = echo debugging > DBG.TXT\n", -1);
    write_file("SDLP/MAIN.C", "#include <SDL3/SDL.h>\n\nint main(int argc, char *argv[])\n{\n    SDL_Init(0);\n    return 0;\n}\n", -1);
    fresh();
    ed_open(path("SDLP/MAIN.C"), 0);
    keys(2, KM_CTRL | DK_END, DK_ENTER);
    type("SDL_Cre");
    run();
    CHECK("typing SDL_Cre suggests from the reference", strstr(row_text(24), "Tab SDL_Create") != NULL);
    fresh();
    ed_open(path("SDLP/MAIN.C"), 0);
    ed_goto(1, 12);
    keys(1, DK_F12);
    run();
    CHECK("F12 on #include <SDL3/SDL.h> opens it from the project's LIBS", strstr(files[cur]->path, "LIBS/SDL3/INCLUDE/SDL3/SDL.h") != NULL);
    fresh();
    ed_open(path("SDLP/MAIN.C"), 0);
    keys(1, KM_CTRL | KM_SHIFT | 'F');
    type("SDL_Init");
    keys(1, DK_ENTER);
    run();
    CHECK("Find in files leaves the libraries in LIBS out", msgs_count(M_FOUND) == 1);
    t_last_exec[0] = 0;
    keys(2, KM_ALT | 'P', 'g');
    run();
    CHECK("Project > Debug in GDB runs the project's debug command", !strcmp(t_last_exec, "echo debugging > DBG.TXT") && stat(path("SDLP/DBG.TXT"), &st) == 0);
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    t_last_exec[0] = 0;
    keys(2, KM_ALT | 'P', 'g');
    run();
    CHECK("...and with none, says where to set it", !t_last_exec[0] && strstr(row_text(24), "debug =") != NULL);
    /* The Files panel (FILES.C): PROJ has the folder SUB and MAIN.C. */
    fresh();
    ed_open(path("PROJ/MAIN.C"), 0);
    keys(1, KM_CTRL | 'E');
    run();
    ed_paint();
    CHECK("Ctrl-E shows the Files panel, and the text moves over", fp_width() == 22 && fp_focused() && view_x() == 22 && view_w() == SC - 22);
    CHECK("...a folder first, open, with what is in it", strstr(row_text(2), "SUB") && strstr(row_text(3), "UTIL.C") && strstr(row_text(4), "UTIL.H"));
    keys(3, 'x', DK_DEL, ' ');
    run();
    CHECK("typing there doesn't reach the text", !buf_modified(B_CUR) && fp_focused());
    keys(2, DK_DOWN, DK_ENTER);
    run();
    CHECK("Enter opens the file lit, and the keys are the text's again", strstr(B_CUR->path, "UTIL.C") && !fp_focused() && fp_width() == 22);
    keys(2, KM_CTRL | 'E', DK_HOME);
    run();
    keys(1, DK_ENTER);
    run();
    ed_paint();
    CHECK("Enter on a folder closes it", strstr(row_text(2), "SUB") && !strstr(row_text(3), "UTIL.C") && fp_focused());
    keys(1, DK_ENTER);
    run();
    keys(1, DK_ESC);
    run();
    CHECK("Esc gives the keys back; the panel stays", !fp_focused() && fp_width() == 22);
    keys(2, KM_CTRL | 'E', KM_CTRL | 'E');
    run();
    CHECK("Ctrl-E from inside takes it away", fp_width() == 0 && view_x() == 0 && view_w() == SC);
    fresh();
    keys(1, DK_F1);
    run();
    CHECK("the manual's contents fit one screen", t_snapped && snap_has("Getting started") && snap_has("How DE works"));
    CHECK("...and it says it's 0.14.6", t_snapped && snap_has("Version 0.14.6."));
}

/* Keys that come faster than the screen can be drawn, the word index, the
 * key repeat option and DE /SPEED. */
static void test_speed(void)
{
    const char *what[8];
    double ms[8];
    int n, i, ok;
    puts("Speed: keys faster than drawing, the word index, DE /SPEED");
    fresh();
    ed_open(path("FAST.C"), 0);
    t_batch = 1;
    t_shows = 0;
    type("int counter_value = 0;\ncou");
    keys(1, DK_TAB);
    type(" = 1;");
    run();
    t_batch = 0;
    CHECK("keys waiting are all taken before the screen is drawn: drawn once", t_shows == 1);
    CHECK("Tab indents instead of taking an unseen completion", text_is("int counter_value = 0;\ncou  = 1;"));
    CHECK("the word index matches the text", files[cur]->words && words_check(files[cur]));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("alpha beta alpha\ngamma\n");
    keys(3, KM_CTRL | DK_HOME, DK_END, DK_BACKSPACE);
    keys(2, KM_CTRL | 'Z', KM_CTRL | 'Y');
    run();
    CHECK("...after deleting, undo and redo too", words_check(files[cur]));
    buf_save(files[cur], path("FAST.BAS"));
    CHECK("...and after Save As changes the language", files[cur]->lang == L_BASIC && words_check(files[cur]));
    fresh();
    t_repeat = -1;
    keys(1, KM_ALT | 'O');
    key('k');
    run();
    CHECK("Options: fast key repeat, off", !opt_fastkeys && t_repeat == 0);
    keys(1, KM_ALT | 'O');
    run();
    CHECK("...the menu says so", t_snapped && strstr(snap_row(14), "[ ] Fast key repeat"));
    keys(1, KM_ALT | 'O');
    key('k');
    run();
    CHECK("...and on again", opt_fastkeys && t_repeat == 1);
    fresh();
    ed_open(path("SPEED.C"), 0);
    for (i = 0; i < 300; i++)
        type("    total = count_lines(buffer) + i;\n");
    run();
    n = ed_speed(what, ms, 8);
    for (ok = n >= 7, i = 0; i < n; i++)
        if (!(ms[i] > 0) || !what[i][0])
            ok = 0;
    CHECK("DE /SPEED: its timings, the Files panel and another file among them", ok);
    for (ok = 1, n = 0; n < 4; n++) {
        if (n == 2) {
            fresh();
            ed_open(path("SHORT.C"), 0);
            type("int x;\n");
            run();
        }
        opt_numbers = n & 1;
        for (i = 0; i < SR * SC; i++)
            scr[i] = 0xABCD;
        ed_goto(1, 0);
        ed_paint();
        for (i = 0; i < SR * SC; i++)
            if (scr[i] == 0xABCD)
                ok = 0;
    }
    opt_numbers = 1;
    CHECK("drawing covers every cell of the screen, with line numbers or without, long file or short", ok);
    CHECK("...and the file is still sound", buf_check(files[cur]) && words_check(files[cur]) && opt_suggest == 1);
}

/* ---- C++ ------------------------------------------------------------------------ */

static int at_role(int r, const char *s, int off, int role)
{
    int c = col_of(r, s);
    if (c < 0) {
        printf("        [%s] is not on row %d: [%s]\n", s, r, row_text(r));
        return 0;
    }
    return attr_at(r, c + off) == attr[role];
}

static void test_cpp_language(void)
{
    static char big[5000];
    int i;
    puts("C++: which files, and their colours");
    CHECK("C++ by its extension, in any case", lang_of("A.CPP") == L_CPP && lang_of("a.cxx") == L_CPP && lang_of("B.Cc") == L_CPP
          && lang_of("C.HPP") == L_CPP && lang_of("d.hh") == L_CPP && lang_of("E.HXX") == L_CPP);
    CHECK("...C by its", lang_of("F.C") == L_C && lang_of("g.h") == L_C && lang_of("README") == L_TEXT);
    CHECK("...and the C++ library's headers, which have none", lang_of("c:/djgpp/include/cxx/9/vector") == L_CPP
          && lang_of("/usr/include/c++/12/map") == L_CPP && lang_of("C:\\DJGPP\\INCLUDE\\CXX\\9\\TUPLE") == L_CPP);
    CHECK(".H: C", lang_of_text("X.H", "#include <stdio.h>\nint f(void);\n", 32) == L_C);
    CHECK(".H: class makes it C++", lang_of_text("X.H", "#pragma once\n  class Foo {\n};\n", 28) == L_CPP);
    CHECK("...so do namespace and template", lang_of_text("X.H", "namespace a {\n", 14) == L_CPP
          && lang_of_text("X.H", "template<class T>\n", 18) == L_CPP && lang_of_text("X.H", "template <class T>\n", 19) == L_CPP);
    CHECK("...and #include <vector>, a name with no dot", lang_of_text("X.H", "#include <vector>\n", 18) == L_CPP);
    CHECK("...not template as a name at the start of a line, in C", lang_of_text("X.H", "template = 3;\ntemplate x;\n", 25) == L_C);
    CHECK("...#include<vector> with no space is C++ too", lang_of_text("X.H", "#include<vector>\n", 17) == L_CPP);
    CHECK("...not #include <sys/types.h>", lang_of_text("X.H", "#include <sys/types.h>\n", 23) == L_C);
    CHECK("...not class in a comment, or a word that starts with it", lang_of_text("X.H", "/* the\nclass Foo */\n// class X\nint classes;\n", 43) == L_C);
    for (i = 0; i < 4096; i += 8)
        memcpy(big + i, "int aa;\n", 8);
    memcpy(big + 4096, "class Foo {\n", 12);
    CHECK("...only the first 4 KB are looked at", lang_of_text("X.H", big, 4108) == L_C);
    CHECK("a .C file is C whatever it says", lang_of_text("X.C", "class Foo {\n", 12) == L_C);

    fresh();
    write_file("SIGN.H", "#include <string>\nstd::string name();\n", -1);
    ed_open(path("SIGN.H"), 0);
    run();
    CHECK("a .H with C++ in it says C++ on the status line", files[cur]->lang == L_CPP && strstr(row_text(24), " C++ LF"));
    write_file("PLAIN.H", "int plain(void);\n", -1);
    ed_open(path("PLAIN.H"), 0);
    run();
    CHECK("...one without says C", files[cur]->lang == L_C && strstr(row_text(24), " C LF"));
    remove(path("NEWH.H"));
    ed_open(path("NEWH.H"), 0);
    type("namespace geo {\n");
    run();
    CHECK("a new .H is C while it is typed", files[cur]->lang == L_C && attr_at(2, col_of(2, "namespace")) == attr[A_TEXT]);
    keys(1, DK_F2);
    run();
    CHECK("...and C++ once saved with C++ in it", files[cur]->lang == L_CPP && attr_at(2, col_of(2, "namespace")) == attr[A_KEYWORD]);

    fresh();
    write_file("COL.CPP",
        "#include <vector>\n"
        "class Point final : public Base { };\n"
        "auto s = R\"xy(one )\" still\n"
        "two )x\" more\n"
        ")xy\"s; int k = 1'000'000;\n"
        "auto t = R\"(a)\" + u8\"b\" + \"c\"s + L'd';\n"
        "double d = 1.5e-3 + 0x1Fu + 0b1010 + 10_km;\n"
        "p = nullptr; q = static_cast<int>(x) and not y;\n"
        "concept char8_t co_await import module override\n"
        "/* a\n"
        "   b */ int z; // done\n", -1);
    ed_open(path("COL.CPP"), 0);
    run();
    keys(1, DK_HOME);           /* (the line Saved NEWH.H goes) */
    run();
    CHECK("C++: the status line says so", strstr(row_text(24), " C++ LF"));
    CHECK("C++: #include <vector> as in C", at_role(2, "#include", 0, A_PREPROC) && at_role(2, "<vector>", 0, A_STRING));
    CHECK("C++: class, final and public are keywords; the class's name a type", at_role(3, "class", 0, A_KEYWORD) && at_role(3, "final", 0, A_KEYWORD)
          && at_role(3, "public", 0, A_KEYWORD) && at_role(3, "Point", 0, A_TYPE) && at_role(3, "Base", 0, A_TEXT));
    CHECK("C++: a raw string", at_role(4, "R\"xy", 0, A_STRING) && at_role(4, "still", 0, A_STRING));
    CHECK("...goes on over lines, past a )\" that does not end it", at_role(5, "two", 0, A_STRING) && at_role(5, "more", 0, A_STRING));
    CHECK("...to its own )delim\", with a suffix", at_role(6, ")xy\"s", 4, A_STRING) && at_role(6, "int", 0, A_TYPE));
    CHECK("C++: digit separators are part of the number", at_role(6, "1'000'000", 1, A_NUMBER) && at_role(6, "1'000'000", 8, A_NUMBER)
          && at_role(6, "1'000'000;", 9, A_SYMBOL));
    CHECK("C++: R\"( ... )\" on one line, u8\"..\", \"..\"s and L'.'", at_role(7, "R\"(a)\"", 5, A_STRING) && at_role(7, "R\"(a)\" +", 7, A_OPERATOR)
          && at_role(7, "u8\"b\"", 0, A_STRING) && at_role(7, "\"c\"s", 3, A_STRING) && at_role(7, "L'd'", 0, A_STRING));
    CHECK("C++: numbers with exponents, hex, binary and suffixes", at_role(8, "1.5e-3", 4, A_NUMBER) && at_role(8, "1.5e-3", 5, A_NUMBER)
          && at_role(8, "0x1Fu", 4, A_NUMBER) && at_role(8, "0b1010", 5, A_NUMBER) && at_role(8, "10_km", 4, A_NUMBER));
    CHECK("C++: nullptr, a cast, and and not", at_role(9, "nullptr", 0, A_CONSTANT) && at_role(9, "static_cast", 0, A_KEYWORD)
          && at_role(9, "and", 0, A_KEYWORD) && at_role(9, "not", 0, A_KEYWORD));
    CHECK("C++20: concept, char8_t, co_await; import and module are names", at_role(10, "concept", 0, A_KEYWORD)
          && at_role(10, "char8_t", 0, A_TYPE) && at_role(10, "co_await", 0, A_KEYWORD) && at_role(10, "import", 0, A_TEXT)
          && at_role(10, "module", 0, A_TEXT) && at_role(10, "override", 0, A_KEYWORD));
    CHECK("C++: comments as in C", at_role(12, "b */", 0, A_COMMENT) && at_role(12, "int", 0, A_TYPE) && at_role(12, "// done", 0, A_COMMENT));
    CHECK("...and the states kept for the lines are right", buf_state_check(files[cur]));
    {
        unsigned char role[16];
        syn_line(L_CPP, "x = .5e-3;", 10, 0, role);
        CHECK("C++: .5e-3 is one number", role[4] == A_NUMBER && role[7] == A_NUMBER && role[8] == A_NUMBER);
    }
    files[cur]->hs[0] = 1;                  /* a stray state for line 0, with hvalid 1 */
    files[cur]->hvalid = 1;
    run();
    CHECK("the first line's state is set again, whatever was there", files[cur]->hs[0] == 0 && at_role(2, "#include", 0, A_PREPROC));
    write_file("CW.C", "class Foo { public: new delete this; };\nint x = template + nullptr;\nchar *s = R\"x(;\nint y;\n", -1);
    ed_open(path("CW.C"), 0);
    run();
    CHECK("C: C++'s words are not keywords in a .C file", at_role(2, "class", 0, A_TEXT) && at_role(2, "public", 0, A_TEXT)
          && at_role(2, "new", 0, A_TEXT) && at_role(2, "this", 0, A_TEXT) && at_role(3, "template", 0, A_TEXT)
          && at_role(3, "nullptr", 0, A_TEXT) && at_role(3, "int", 0, A_TYPE));
    CHECK("...nor is there a raw string", at_role(5, "int", 0, A_TYPE));
}

/* ---- more colour rules, and their contrast ---------------------------------- */

/* Colour one line (from S_NORMAL) and look at len bytes of it, from off
 * bytes into the first place `what` is. */
static int role_of(int lang, const char *line, const char *what, int off, int len, int want)
{
    static unsigned char role[400];
    const char *p = strstr(line, what);
    int i, at;
    if (!p) {
        printf("        [%s] is not in [%s]\n", what, line);
        return 0;
    }
    syn_line(lang, line, (int)strlen(line), 0, role);
    at = (int)(p - line) + off;
    for (i = at; i < at + len; i++)
        if (role[i] != want) {
            printf("        [%s]: byte %d of [%s] is role %d, not %d\n", what, i, line, role[i], want);
            return 0;
        }
    return 1;
}

static void test_syntax_rules(void)
{
    const char *pf = "    printf(\"%d items\\n\", count);";
    const char *fmt = "x = \"%5.2f %s %% %lu %-08x %*d %hhd\";";
    puts("Syntax colours: names, operators, constants, escapes");
    CHECK("a call: the name is a function, ( and ; are symbols", role_of(L_C, pf, "printf", 0, 6, A_FUNCTION)
          && role_of(L_C, pf, "(", 0, 1, A_SYMBOL) && role_of(L_C, pf, ");", 0, 2, A_SYMBOL) && role_of(L_C, pf, ",", 0, 1, A_SYMBOL));
    CHECK("...the argument is plain text", role_of(L_C, pf, "count", 0, 5, A_TEXT));
    CHECK("...%d and \\n in the string are escapes, the rest is string", role_of(L_C, pf, "%d", 0, 2, A_ESCAPE)
          && role_of(L_C, pf, "\\n", 0, 2, A_ESCAPE) && role_of(L_C, pf, " items", 0, 6, A_STRING) && role_of(L_C, pf, "\"%d", 0, 1, A_STRING)
          && role_of(L_C, pf, "\",", 0, 1, A_STRING));
    CHECK("a definition, and spaces before the (", role_of(L_C, "int main (void)", "main", 0, 4, A_FUNCTION)
          && role_of(L_C, "static void draw_line(Buffer *b)", "draw_line", 0, 9, A_FUNCTION));
    CHECK("keywords and types followed by ( stay what they are", role_of(L_C, "if (x) while(y) return(0);", "if", 0, 2, A_KEYWORD)
          && role_of(L_C, "if (x) while(y) return(0);", "while", 0, 5, A_KEYWORD) && role_of(L_C, "n = sizeof(int);", "sizeof", 0, 6, A_KEYWORD)
          && role_of(L_C, "n = sizeof(int);", "int", 0, 3, A_TYPE));
    CHECK("capitals: a constant, MAX( too, but not one letter", role_of(L_C, "char buf[BUF_SIZE2];", "BUF_SIZE2", 0, 9, A_CONSTANT)
          && role_of(L_C, "m = MAX(a, b);", "MAX", 0, 3, A_CONSTANT) && role_of(L_C, "int X = 1;", "X", 0, 1, A_TEXT)
          && role_of(L_C, "_ = A1;", "A1", 0, 2, A_CONSTANT) && role_of(L_C, "_ = A1;", "_", 0, 1, A_TEXT)
          && role_of(L_C, "MyType x;", "MyType", 0, 6, A_TEXT));
    CHECK("library types in capitals are types, not constants: FILE, DIR, WINDOW", role_of(L_C, "FILE *f = fopen(n, \"r\");", "FILE", 0, 4, A_TYPE)
          && role_of(L_CPP, "static FILE *log;", "FILE", 0, 4, A_TYPE) && role_of(L_C, "DIR *d = opendir(\".\");", "DIR", 0, 3, A_TYPE)
          && role_of(L_C, "WINDOW *w = newwin(1, 2, 3, 4);", "WINDOW", 0, 6, A_TYPE) && role_of(L_C, "#define LOG(FILE) x", "LOG", 0, 3, A_FUNCTION));
    CHECK("...and va_list, jmp_buf, chtype, wchar_t", role_of(L_C, "va_list ap; jmp_buf j; chtype c; wchar_t w;", "va_list", 0, 7, A_TYPE)
          && role_of(L_C, "va_list ap; jmp_buf j; chtype c; wchar_t w;", "jmp_buf", 0, 7, A_TYPE)
          && role_of(L_C, "va_list ap; jmp_buf j; chtype c; wchar_t w;", "chtype", 0, 6, A_TYPE)
          && role_of(L_C, "va_list ap; jmp_buf j; chtype c; wchar_t w;", "wchar_t", 0, 7, A_TYPE)
          && role_of(L_CPP, "std::va_list ap; DIR *d;", "DIR", 0, 3, A_TYPE));
    CHECK("NULL, EOF and nullptr are constants", role_of(L_C, "p = NULL;", "NULL", 0, 4, A_CONSTANT)
          && role_of(L_C, "c != EOF", "EOF", 0, 3, A_CONSTANT) && role_of(L_CPP, "p = nullptr;", "nullptr", 0, 7, A_CONSTANT));
    CHECK("operators", role_of(L_C, "a = b + c * d / e % f - g;", "=", 0, 1, A_OPERATOR) && role_of(L_C, "a = b + c * d / e % f - g;", "+", 0, 1, A_OPERATOR)
          && role_of(L_C, "a = b + c * d / e % f - g;", "*", 0, 1, A_OPERATOR) && role_of(L_C, "a = b + c * d / e % f - g;", "/", 0, 1, A_OPERATOR)
          && role_of(L_C, "a = b + c * d / e % f - g;", "%", 0, 1, A_OPERATOR) && role_of(L_C, "a = b + c * d / e % f - g;", "-", 0, 1, A_OPERATOR));
    CHECK("...== && ! || ^ | ~ ? : <<= and the member ones", role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "==", 0, 2, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "&&", 0, 2, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "!", 0, 1, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "||", 0, 2, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "^", 0, 1, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "~", 0, 1, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "<<=", 0, 3, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", "?", 0, 1, A_OPERATOR)
          && role_of(L_C, "if (a == b && !c || d ^ e | ~f) x <<= q ? r : t;", ":", 0, 1, A_OPERATOR)
          && role_of(L_C, "p->x = s.y;", "->", 0, 2, A_OPERATOR) && role_of(L_C, "p->x = s.y;", ".", 0, 1, A_OPERATOR)
          && role_of(L_C, "p->x = s.y;", "x", 0, 1, A_TEXT));
    CHECK("brackets [] {} are symbols", role_of(L_C, "a[i] = { 1 };", "[", 0, 1, A_SYMBOL) && role_of(L_C, "a[i] = { 1 };", "]", 0, 1, A_SYMBOL)
          && role_of(L_C, "a[i] = { 1 };", "{", 0, 1, A_SYMBOL) && role_of(L_C, "a[i] = { 1 };", "}", 0, 1, A_SYMBOL));
    CHECK("printf's conversions", role_of(L_C, fmt, "%5.2f", 0, 5, A_ESCAPE) && role_of(L_C, fmt, "%s", 0, 2, A_ESCAPE)
          && role_of(L_C, fmt, "%%", 0, 2, A_ESCAPE) && role_of(L_C, fmt, "%lu", 0, 3, A_ESCAPE) && role_of(L_C, fmt, "%-08x", 0, 5, A_ESCAPE)
          && role_of(L_C, fmt, "%*d", 0, 3, A_ESCAPE) && role_of(L_C, fmt, "%hhd", 0, 4, A_ESCAPE) && role_of(L_C, fmt, " %%", 0, 1, A_STRING));
    CHECK("...but not 100% sure, 50% of, or a % at the end", role_of(L_C, "s = \"100% sure\";", "% sure", 0, 6, A_STRING)
          && role_of(L_C, "s = \"50% of it\";", "% of", 0, 4, A_STRING) && role_of(L_C, "s = \"all 100%\";", "%", 0, 1, A_STRING)
          && role_of(L_C, "s = \"5%y\";", "%y", 0, 2, A_STRING));
    CHECK("...nor in a character", role_of(L_C, "c = '%';", "'%'", 0, 3, A_STRING));
    CHECK("escapes: \\x1B, \\033, \\\\, \\\", \\' and \\0", role_of(L_C, "s = \"\\x1B[0m\\033\\\\\\\"\";", "\\x1B", 0, 4, A_ESCAPE)
          && role_of(L_C, "s = \"\\x1B[0m\\033\\\\\\\"\";", "[0m", 0, 3, A_STRING) && role_of(L_C, "s = \"\\x1B[0m\\033\\\\\\\"\";", "\\033", 0, 4, A_ESCAPE)
          && role_of(L_C, "s = \"\\x1B[0m\\033\\\\\\\"\";", "\\\\", 0, 2, A_ESCAPE) && role_of(L_C, "s = \"\\x1B[0m\\033\\\\\\\"\";", "\\\"", 0, 2, A_ESCAPE)
          && role_of(L_C, "c = '\\''; d = '\\0';", "\\'", 0, 2, A_ESCAPE) && role_of(L_C, "c = '\\''; d = '\\0';", "\\0", 0, 2, A_ESCAPE));
    CHECK("...not \\q, and nothing in a raw string", role_of(L_C, "s = \"a\\qb\";", "\\q", 0, 2, A_STRING)
          && role_of(L_CPP, "s = R\"(\\n %d)\";", "\\n %d", 0, 5, A_STRING));
    CHECK("...in u8\"..\" and L'..' too", role_of(L_CPP, "s = u8\"\\t\"; c = L'\\n';", "\\t", 0, 2, A_ESCAPE)
          && role_of(L_CPP, "s = u8\"\\t\"; c = L'\\n';", "\\n", 0, 2, A_ESCAPE));
    CHECK("types: _t names, and the name after struct, union, enum", role_of(L_C, "my_count_t n;", "my_count_t", 0, 10, A_TYPE)
          && role_of(L_C, "struct point *p;", "point", 0, 5, A_TYPE) && role_of(L_C, "union cell u;", "cell", 0, 4, A_TYPE)
          && role_of(L_C, "enum colour c;", "colour", 0, 6, A_TYPE) && role_of(L_C, "enum colour c;", " c;", 1, 1, A_TEXT)
          && role_of(L_C, "struct { int a; } s;", " s;", 1, 1, A_TEXT));
    CHECK("...and after class, typename and enum class in C++", role_of(L_CPP, "class Shape {", "Shape", 0, 5, A_TYPE)
          && role_of(L_CPP, "template <typename T, typename U>", "T", 0, 1, A_TYPE) && role_of(L_CPP, "template <typename T, typename U>", "U", 0, 1, A_TYPE)
          && role_of(L_CPP, "enum class Color { RED };", "Color", 0, 5, A_TYPE) && role_of(L_CPP, "enum class Color { RED };", "RED", 0, 3, A_CONSTANT));
    CHECK("#define NAME: the directive, then the name a constant", role_of(L_C, "#define MAX_LEN 80", "#define", 0, 7, A_PREPROC)
          && role_of(L_C, "#define MAX_LEN 80", "MAX_LEN", 0, 7, A_CONSTANT) && role_of(L_C, "#define MAX_LEN 80", "80", 0, 2, A_NUMBER)
          && role_of(L_C, "#define debug 1", "debug", 0, 5, A_CONSTANT));
    CHECK("...NAME( a function, and the body by the usual rules", role_of(L_C, "#define square(x) ((x) * (x))", "square", 0, 6, A_FUNCTION)
          && role_of(L_C, "#define square(x) ((x) * (x))", "*", 0, 1, A_OPERATOR) && role_of(L_C, "#define square(x) ((x) * (x))", "((", 0, 2, A_SYMBOL)
          && role_of(L_C, "#define f (x)", " f ", 1, 1, A_CONSTANT));
    CHECK("...# and ## in a macro, #ifdef NAME, defined()", role_of(L_C, "#define CAT(a, b) a ## b #a", "##", 0, 2, A_PREPROC)
          && role_of(L_C, "#define CAT(a, b) a ## b #a", "#a", 0, 1, A_PREPROC) && role_of(L_C, "#ifdef DEBUG", "DEBUG", 0, 5, A_CONSTANT)
          && role_of(L_C, "#if defined(DOS) && X > 2", "defined", 0, 7, A_PREPROC) && role_of(L_C, "#if defined(DOS) && X > 2", "&&", 0, 2, A_OPERATOR));
    CHECK("#include: <file> and \"file\" are strings, with no escapes", role_of(L_C, "#include <stdio.h>", "<stdio.h>", 0, 9, A_STRING)
          && role_of(L_C, "#include \"SRC\\DE.H\"", "\"SRC\\DE.H\"", 0, 10, A_STRING) && role_of(L_C, "#include \"x.h\" // y", "// y", 0, 4, A_COMMENT));
    CHECK("labels, and goto's", role_of(L_C, "again:", "again", 0, 5, A_PREPROC) && role_of(L_C, "  done: return;", "done", 0, 4, A_PREPROC)
          && role_of(L_C, "    goto again;", "again", 0, 5, A_PREPROC) && role_of(L_C, "default: break;", "default", 0, 7, A_KEYWORD)
          && role_of(L_C, "    case RED: x = a ? b : c;", "b", 0, 1, A_TEXT) && role_of(L_CPP, "std::cout << x;", "std", 0, 3, A_TEXT)
          && role_of(L_CPP, "public:", "public", 0, 6, A_KEYWORD));
    CHECK("Pascal: WriteLn( is a function; := and + are operators", role_of(L_PASCAL, "x := y + 1; WriteLn('x');", "WriteLn", 0, 7, A_FUNCTION)
          && role_of(L_PASCAL, "x := y + 1; WriteLn('x');", ":=", 0, 2, A_OPERATOR) && role_of(L_PASCAL, "x := y + 1; WriteLn('x');", "+", 0, 1, A_OPERATOR)
          && role_of(L_PASCAL, "x := y + 1; WriteLn('x');", ";", 0, 1, A_SYMBOL) && role_of(L_PASCAL, "Draw (*no*)", "Draw", 0, 4, A_TEXT)
          && role_of(L_PASCAL, "if p = nil then", "nil", 0, 3, A_CONSTANT));
    CHECK("assembly: + in [bx+2] is an operator", role_of(L_ASM, "mov ax, [bx+2]", "+", 0, 1, A_OPERATOR)
          && role_of(L_ASM, "mov ax, [bx+2]", "[", 0, 1, A_SYMBOL));
    CHECK("BASIC and make: = is an operator", role_of(L_BASIC, "X = Y * 2", "*", 0, 1, A_OPERATOR)
          && role_of(L_MAKE, "CC := gcc", ":=", 0, 2, A_OPERATOR));
}

/* WCAG 2's contrast ratio: (L1 + 0.05) / (L2 + 0.05), L each colour's
 * relative luminance, from 1 (the same) to 21 (black on white). And
 * CIE76's colour difference, in the Lab space: about 2.3 is the smallest
 * an eye can tell apart; under 15 two colours are easily taken for one. */
static double lin(int v)
{
    double c = v / 255.0;
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double lum(const unsigned char *c)
{
    return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2]);
}

static double contrast(const unsigned char *a, const unsigned char *b)
{
    double x = lum(a), y = lum(b);
    return x > y ? (x + 0.05) / (y + 0.05) : (y + 0.05) / (x + 0.05);
}

static void lab(const unsigned char *c, double *out)
{
    double r = lin(c[0]), g = lin(c[1]), b = lin(c[2]), v[3];
    int i;
    v[0] = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047;
    v[1] = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    v[2] = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883;
    for (i = 0; i < 3; i++)
        v[i] = v[i] > 0.008856 ? cbrt(v[i]) : 7.787 * v[i] + 16.0 / 116;
    out[0] = 116 * v[1] - 16;
    out[1] = 500 * (v[0] - v[1]);
    out[2] = 200 * (v[1] - v[2]);
}

static double delta_e(const unsigned char *a, const unsigned char *b)
{
    double x[3], y[3];
    lab(a, x);
    lab(b, y);
    return sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]));
}

static void test_syntax_contrast(void)
{
    /* The PC's own colours, as Borland blue shows them. */
    static const unsigned char cga[48] = {
        0, 0, 0, 0, 0, 170, 0, 170, 0, 0, 170, 170, 170, 0, 0, 170, 0, 170, 170, 85, 0, 170, 170, 170,
        85, 85, 85, 85, 85, 255, 85, 255, 85, 85, 255, 255, 255, 85, 85, 255, 85, 255, 255, 255, 85, 255, 255, 255 };
    static const int code[] = { A_TEXT, A_KEYWORD, A_TYPE, A_COMMENT, A_STRING, A_NUMBER, A_PREPROC, A_SYMBOL,
                                A_FUNCTION, A_OPERATOR, A_CONSTANT, A_ESCAPE, A_BREAK, A_BOOKMARK };
    static const char *const names[] = { "text", "keyword", "type", "comment", "string", "number", "preprocessor",
                                         "symbol", "function", "operator", "constant", "escape", "breakpoint", "bookmark" };
    /* Roles that stand side by side in code, and must look different. */
    static const int near[][2] = {
        { A_TEXT, A_KEYWORD }, { A_TEXT, A_TYPE }, { A_TEXT, A_COMMENT }, { A_TEXT, A_STRING }, { A_TEXT, A_NUMBER },
        { A_TEXT, A_PREPROC }, { A_TEXT, A_FUNCTION }, { A_TEXT, A_OPERATOR }, { A_TEXT, A_CONSTANT },
        { A_SYMBOL, A_FUNCTION }, { A_SYMBOL, A_KEYWORD }, { A_SYMBOL, A_STRING }, { A_SYMBOL, A_NUMBER }, { A_SYMBOL, A_TYPE },
        { A_SYMBOL, A_OPERATOR }, { A_OPERATOR, A_NUMBER }, { A_OPERATOR, A_STRING }, { A_OPERATOR, A_FUNCTION },
        { A_OPERATOR, A_TYPE }, { A_STRING, A_ESCAPE }, { A_KEYWORD, A_TYPE }, { A_KEYWORD, A_FUNCTION },
        { A_TYPE, A_FUNCTION }, { A_PREPROC, A_FUNCTION }, { A_FUNCTION, A_NUMBER }, { A_FUNCTION, A_CONSTANT }, { A_NUMBER, A_TYPE }, { A_CONSTANT, A_TYPE },
        { A_BREAK, A_BOOKMARK }, { A_BREAK, A_GUTTER }, { A_BOOKMARK, A_GUTTER },   /* the gutter's marks */
    };
    static const char *const pal_name[] = { "Borland blue", "Midnight", "Paper", "Solar" };
    int t, i, low = 0, near_low = 0;
    double worst = 99, worst_near = 999;
    puts("Syntax colours: contrast on every palette");
    unsetenv("DOSDEV_PALETTE");
    for (t = 1; t <= 4; t++) {
        const unsigned char *pal;
        theme_set(t);
        pal = t == 1 ? cga : t_pal;
        for (i = 0; i < (int)(sizeof code / sizeof code[0]); i++) {
            int a = attr[code[i]];
            /* 3:1 is WCAG's least for large text, which a text-mode cell
             * (an 8 by 16 character, blown up to fill the screen) is.
             * Comments are read less closely: 2.5 is enough for them. */
            double floor = code[i] == A_COMMENT ? 2.5 : 3.0, k = contrast(pal + 3 * (a & 15), pal + 3 * (a >> 4));
            if (k < worst)
                worst = k;
            if (k < floor) {
                low++;
                printf("        %s: %s is %.2f:1 on its background\n", pal_name[t - 1], names[i], k);
            }
        }
        for (i = 0; i < (int)(sizeof near / sizeof near[0]); i++) {
            int a = attr[near[i][0]] & 15, b = attr[near[i][1]] & 15;
            double d = delta_e(pal + 3 * a, pal + 3 * b);
            if (d < worst_near)
                worst_near = d;
            if (d < 15) {
                near_low++;
                printf("        %s: roles %d and %d look alike (%.1f)\n", pal_name[t - 1], near[i][0], near[i][1], d);
            }
        }
        if (t == 1)
            CHECK("Borland blue: plain text is light grey, no longer yellow", attr[A_TEXT] == 0x17 && attr[A_FUNCTION] == 0x1E);
        /* Brackets are thin strokes, and a learner matches { and } by eye:
         * they get WCAG's level for normal text, 4.5:1, not 3:1. */
        if (contrast(pal + 3 * (attr[A_SYMBOL] & 15), pal + 3 * (attr[A_SYMBOL] >> 4)) < 4.5) {
            printf("        %s: brackets are under 4.5:1\n", pal_name[t - 1]);
            low++;
        }
    }
    printf("        (lowest contrast %.2f:1, lowest difference between neighbours %.1f)\n", worst, worst_near);
    CHECK("every syntax colour is at least 3:1 on its background (comments 2.5:1, brackets 4.5:1), on all four palettes", low == 0);
    CHECK("...roles that stand side by side differ by 15 or more (CIE76)", near_low == 0);
    theme_set(1);
    CHECK("Borland blue: brackets are plain text's colour; types light cyan, comments cyan", attr[A_SYMBOL] == attr[A_TEXT]
          && attr[A_TYPE] == 0x1B && attr[A_COMMENT] == 0x13);
    theme_set(2);
    CHECK("...and so in the dark palettes, comments in colour 9", attr[A_SYMBOL] == attr[A_TEXT] && attr[A_TYPE] == 0x1B
          && attr[A_COMMENT] == 0x19);
    theme_set(0);
}

static void test_cpp_symbols(void)
{
    static Sym s[64];
    int n;
    puts("C++: symbols and definitions");
    n = scan(L_CPP,
        "#include <vector>\n"                                     /* 0 */
        "namespace geo {\n"
        "\n"
        "class Point : public Shape {\n"
        "public:\n"
        "    Point(double x, double y) : x_(x), y_(y) {}\n"           /* 5 */
        "    ~Point() {}\n"
        "    double len() const;\n"
        "    double x() const { return x_; }\n"
        "    Point operator+(const Point &o) const\n"
        "    {\n"                                                 /* 10 */
        "        return Point(x_ + o.x_, y_ + o.y_);\n"
        "    }\n"
        "    explicit operator bool() const { return x_ != 0; }\n"
        "private:\n"
        "    double x_, y_;\n"                                    /* 15 */
        "};\n"
        "\n"
        "double Point::len() const\n"
        "{\n"
        "    if (x_) return 1;\n"                                 /* 20 */
        "    return 0;\n"
        "}\n"
        "\n"
        "template <class T>\n"
        "T biggest(const std::vector<T> &v)\n"                    /* 25 */
        "{\n"
        "    return v[0];\n"
        "}\n"
        "\n"
        "template <class T> class Stack {\n"                      /* 30 */
        "    void push(T x) { items.push_back(x); }\n"
        "};\n"
        "\n"
        "template <class T>\n"
        "void Stack<T>::pop()\n"                                  /* 35 */
        "{\n"
        "}\n"
        "\n"
        "enum class Colour { Red, Green };\n"
        "struct Pair;\n"                                          /* 40 */
        "using Names = std::vector<std::string>;\n"
        "}  // namespace geo\n"
        "\n"
        "int main(int argc,\n"
        "         char **argv)\n"                                 /* 45 */
        "{\n"
        "    geo::Point p(1, 2);\n"
        "    return 0;\n"
        "}\n"
        "bool operator==(const geo::Point &a, const geo::Point &b) { return true; }\n"   /* 50 */
        "typedef struct {\n"
        "    int y;\n"
        "} Thing;\n"
        "#define TWICE(x) ((x) * 2)\n"
        "Widget::Widget(int x)\n"                                /* 55 */
        "    : x_(x),\n"
        "      y_(2),\n"
        "      name_(\"w\")\n"
        "{\n"
        "}\n"                                                    /* 60 */
        "Derived::Derived(const Derived &o)\n"
        "    : Base(o)\n"
        "    , z_(o.z_)\n"
        "{\n"
        "}\n"                                                    /* 65 */
        "class Gadget {\n"
        "    Gadget(int x)\n"
        "        : x_(x), y_(2)\n"
        "    {}\n"
        "};\n"                                                   /* 70 */
        "void outer::inner::Widget::decl() {}\n", s);
    CHECK("C++: a namespace, a class and its constructor and destructor", has_sym(s, n, "geo", 1, 'n') && has_sym(s, n, "Point", 3, 't')
          && has_sym(s, n, "Point::Point", 5, 'f') && has_sym(s, n, "Point::~Point", 6, 'f'));
    CHECK("...methods defined in the class body, operators among them", has_sym(s, n, "Point::x", 8, 'f')
          && has_sym(s, n, "Point::operator+", 9, 'f') && has_sym(s, n, "Point::operator bool", 13, 'f'));
    CHECK("...and one defined outside it, as Foo::bar", has_sym(s, n, "Point::len", 18, 'f'));
    CHECK("...templates, by their names alone", has_sym(s, n, "biggest", 25, 'f') && has_sym(s, n, "Stack", 30, 't')
          && has_sym(s, n, "Stack::push", 31, 'f') && has_sym(s, n, "Stack::pop", 35, 'f'));
    CHECK("...enum class, using, a function over two lines, a free operator, typedef and #define",
          has_sym(s, n, "Colour", 39, 't') && has_sym(s, n, "Names", 41, 't') && has_sym(s, n, "main", 44, 'f')
          && has_sym(s, n, "operator==", 50, 'f') && has_sym(s, n, "Thing", 53, 't') && has_sym(s, n, "TWICE", 54, 'd'));
    CHECK("constructors whose initialiser lists go over lines: no symbols from the list",
          has_sym(s, n, "Widget::Widget", 55, 'f') && has_sym(s, n, "Derived::Derived", 61, 'f')
          && has_sym(s, n, "Gadget", 66, 't') && has_sym(s, n, "Gadget::Gadget", 67, 'f'));
    CHECK("a definition written with its namespaces is Class::method", has_sym(s, n, "Widget::decl", 71, 'f'));
    CHECK("...and nothing else: not declarations, not what is inside a function or a list", n == 23);
    if (n != 23) {
        int i;
        for (i = 0; i < n; i++)
            printf("        %c %d %s\n", s[i].kind, s[i].line, s[i].name);
    }

    n = scan(L_CPP,
        "class AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA {\n"
        "class BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB {\n"
        "class Inner {\n"
        "    void method() {}\n"
        "};\n};\n};\n", s);
    CHECK("classes inside classes with long names: the innermost class and the name, within bounds",
          has_sym(s, n, "Inner::method", 3, 'f'));
    n = scan(L_CPP,
        "Foo::Foo() : a_{1},\n"
        "    b_(2)\n"
        "{\n"
        "}\n"
        "Bar::Bar()\n"
        "    : a_(1),\n"
        "      b_{2},\n"
        "      c_(3)\n"
        "{\n"
        "}\n"
        "class K {\n"
        "    K() : a_{}, b_(0),\n"
        "          c_(1)\n"
        "    {}\n"
        "};\n", s);
    CHECK("initialiser lists with members in braces, a_{1}: still no symbols from the list",
          has_sym(s, n, "Foo::Foo", 0, 'f') && has_sym(s, n, "Bar::Bar", 4, 'f') && has_sym(s, n, "K", 10, 't')
          && has_sym(s, n, "K::K", 11, 'f') && n == 4);
    if (n != 4) {
        int q;
        for (q = 0; q < n; q++)
            printf("        %c %d %s\n", s[q].kind, s[q].line, s[q].name);
    }
    n = scan(L_CPP,
        "#ifdef BIG\n"
        "long f(long a) {\n"
        "#else\n"
        "int f(int a) {\n"
        "#endif\n"
        "    return a;\n"
        "}\n"
        "void g() {}\n", s);
    CHECK("#if and #else branches that each open a brace: the symbols after them are still found",
          has_sym(s, n, "f", 1, 'f') && has_sym(s, n, "f", 3, 'f') && has_sym(s, n, "g", 7, 'f') && n == 3);
    n = scan(L_CPP,
        "#if 0\n"
        "void old(int a) {\n"
        "    if (a) {\n"
        "#endif\n"
        "void live() {}\n"
        "#if 0\n"
        "#ifdef X\n"
        "#endif\n"
        "int dead() {}\n"
        "#else\n"
        "int alive() {}\n"
        "#endif\n", s);
    CHECK("#if 0 blocks are passed over, even with half a function in them", has_sym(s, n, "live", 4, 'f')
          && has_sym(s, n, "alive", 10, 'f') && n == 2);
    n = scan(L_CPP,
        "#ifdef A\n"
        "int f() {\n"
        "/*\n"
        "#ifdef X\n"
        "*/\n"
        "#else\n"
        "int g() {\n"
        "#endif\n"
        "    return 0;\n"
        "}\n"
        "int h() {}\n", s);
    CHECK("a # line inside a comment is not a directive", has_sym(s, n, "f", 1, 'f') && has_sym(s, n, "g", 6, 'f')
          && has_sym(s, n, "h", 10, 'f') && n == 3);
    n = scan(L_CPP,
        "#ifdef A\n"
        "#if 0\n"
        "x\n"
        "#else\n"
        "#endif\n"
        "int f1() {\n"
        "#else\n"
        "int f2() {\n"
        "#endif\n"
        "    return 0;\n"
        "}\n"
        "int f3() {}\n", s);
    CHECK("...an #if 0 with an #else inside another #if keeps the count", has_sym(s, n, "f1", 5, 'f')
          && has_sym(s, n, "f2", 7, 'f') && has_sym(s, n, "f3", 11, 'f') && n == 3);
    mkdir(path("CPPP"), 0777);
    write_file("CPPP/project.ini", "[project]\nname = Geometry\n", -1);
    write_file("CPPP/GEO.HPP", "#pragma once\nnamespace geo {\nclass Point {\npublic:\n    double area() const { return 0; }\n"
               "    double len() const;\n};\n}\n", -1);
    write_file("CPPP/GEO.CPP", "#include \"GEO.HPP\"\n\nnamespace geo {\ndouble Point::len() const\n{\n    return 1;\n}\n}\n", -1);
    write_file("CPPP/UTIL.C", "int util_c(void)\n{\n    return 2;\n}\n", -1);
    write_file("CPPP/MAIN.CPP", "#include \"GEO.HPP\"\nextern \"C\" int util_c(void);\n\nint main()\n{\n"
               "    geo::Point p;\n    return p.len() + util_c();\n}\n", -1);
    fresh();
    ed_open(path("CPPP/GEO.HPP"), 0);
    keys(1, KM_CTRL | 'L');
    run();
    CHECK("Ctrl-L in a C++ header lists its classes and methods", t_snapped && snap_has("namespace") && snap_has("Point::area")
          && snap_has("Point  "));
    fresh();
    ed_open(path("CPPP/MAIN.CPP"), 0);
    ed_goto(7, 14);
    keys(1, DK_F12);
    run();
    CHECK("F12 on a method goes to Foo::bar, in a file that isn't open", strstr(files[cur]->path, "GEO.CPP") && files[cur]->cy == 3
          && files[cur]->cx == 7);
    fresh();
    ed_open(path("CPPP/MAIN.CPP"), 0);
    ed_goto(7, 23);
    keys(1, DK_F12);
    run();
    CHECK("...and from C++ to a function in a C file", strstr(files[cur]->path, "UTIL.C") && files[cur]->cy == 0);
    mkdir(path("DJ"), 0777);
    mkdir(path("DJ/include"), 0777);
    mkdir(path("DJ/include/cxx"), 0777);
    mkdir(path("DJ/include/cxx/9"), 0777);
    write_file("DJ/include/cxx/9/vector", "// <vector>\nnamespace std {\ntemplate<class T> class vector {\n};\n}\n", -1);
    setenv("DJDIR", path("DJ"), 1);
    fresh();
    ed_open(path("CPPP/VEC.CPP"), 0);
    type("#include <vector>");
    keys(1, DK_F12);
    run();
    unsetenv("DJDIR");
    CHECK("F12 on #include <vector> opens DJGPP's, as C++", strstr(files[cur]->path, "include/cxx/9/vector") && files[cur]->lang == L_CPP);
}

static void test_cpp_suggestions(void)
{
    const Ref *r;
    int i, ok;
    puts("C++: suggestions and the reference");
    r = ref_find(L_CPP, "make_unique", 11);
    CHECK("the reference has the C++ library, with each entry's header", r && !strcmp(r->where, "<memory>") && r->lang == L_CPP);
    r = ref_find(L_CPP, "sqrt", 4);
    CHECK("...C++'s own entry first: <cmath>'s sqrt, not <math.h>'s", r && !strcmp(r->where, "<cmath>"));
    CHECK("...and C's library too, in a C++ file", ref_find(L_CPP, "printf", 6) && ref_find(L_CPP, "printf", 6)->lang == L_C);
    CHECK("...but not C++'s in a C file", ref_find(L_C, "vector", 6) == NULL && ref_find(L_C, "sqrt", 4)->lang == L_C);
    CHECK("...and no threads, which DOS has not", ref_find(L_CPP, "thread", 6) == NULL);
    fresh();
    ed_open(path("SUG.CPP"), 0);
    type("nullp");
    run();
    CHECK("a C++ keyword is suggested in a C++ file", strstr(row_text(2), "nullptr") && attr_at(2, col_of(2, "tr")) == attr[A_GHOST]);
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("int vecky_word;\nvec");
    run();
    CHECK("...a word from the file, as in C", strstr(row_text(24), "Tab vecky_word"));
    keys(2, DK_END, DK_ENTER);
    type("std::vec");
    run();
    CHECK("after std::, the reference's std names: vector", strstr(row_text(24), "Tab vector") && strstr(row_text(24), "class vector"));
    keys(2, DK_END, DK_ENTER);
    type("std::");
    keys(1, KM_CTRL | ' ');
    run();
    CHECK("...Ctrl-Space right after std:: lists them all", t_snapped && strstr(snap_row(7), " abs ") && strstr(snap_row(8), " cin "));
    keys(1, 'v');
    keys(1, KM_CTRL | ' ');
    run();
    for (i = 6, ok = 1; i < 24; i++)
        if (strstr(snap_row(i), "vecky_word") || strstr(snap_row(i), "volatile"))
            ok = 0;
    CHECK("...std::v and Ctrl-Space: vector, not the file's words or keywords", t_snapped && strstr(snap_row(7), " vector ") && ok);
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("auto t0 = std::chrono::stea");
    run();
    CHECK("...after std::chrono:: too", strstr(row_text(24), "Tab steady_clock"));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("std::sort(v.begin(), ");
    run();
    CHECK("inside std::sort's brackets, the status line shows it", strstr(row_text(24), "void sort(RandomIt first, RandomIt last)"));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("s.find(");
    run();
    CHECK("after s. a member call gets no free function's signature", !strstr(row_text(24), "InputIt"));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("p->get(");
    run();
    CHECK("...nor after p->", !strstr(row_text(24), "tuple_element_t"));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("m.count");
    keys(1, KM_CTRL | DK_F1);
    run();
    CHECK("...and Ctrl-F1 on m.count searches, rather than showing std::count", t_snapped && snap_has("Reference: C++"));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("v.push_back");
    keys(1, KM_CTRL | DK_F1);
    run();
    CHECK("Ctrl-F1 on a member searches the reference: vector::push_back", t_snapped && snap_has("vector::push_back") && snap_has("<vector>"));
    keys(1, KM_SHIFT | DK_F1);
    run();
    CHECK("Shift-F1 in a C++ file: the C++ reference", t_snapped && snap_has("Reference: C++"));
    fresh();
    ed_open(path("SUG.C"), 0);
    type("nullp");
    run();
    CHECK("C++'s keywords are not suggested in a C file", sug_ghost(files[cur], NULL) == NULL);
}

static void test_cpp_build(void)
{
    puts("C++: building, and what g++ says");
    /* g++ 12.2 (the DJGPP cross compiler), as it printed these */
    CHECK("g++ 12: In member function is text", parsed("HELLO.CPP: In member function 'void Foo::bar()':", M_TEXT, NULL, 0, 0, NULL));
    CHECK("g++ 12: an error with a column", parsed("HELLO.CPP:15:13: error: 'y' was not declared in this scope", M_ERROR, "HELLO.CPP", 15, 13,
          "'y' was not declared in this scope"));
    CHECK("g++ 12: the line it shows, and the ^ under it, are text", parsed("   15 |     int x = y;", M_TEXT, NULL, 0, 0, NULL)
          && parsed("      |             ^", M_TEXT, NULL, 0, 0, NULL));
    CHECK("...even when the line says error:", parsed("   12 |     error: return -1;", M_TEXT, NULL, 0, 0, NULL));
    CHECK("g++ 12: a warning", parsed("HELLO.CPP:26:11: warning: comparison of integer expressions of different signedness: 'unsigned int' and 'int' [-Wsign-compare]",
          M_WARNING, "HELLO.CPP", 26, 11, "comparison of integer expressions of different signedness: 'unsigned int' and 'int' [-Wsign-compare]"));
    CHECK("g++ 12: In instantiation of is text", parsed("HELLO.CPP: In instantiation of 'T maxof(T, T) [with T = int]':", M_TEXT, NULL, 0, 0, NULL));
    CHECK("g++ 12: required from here is a note, at its place", parsed("HELLO.CPP:23:10:   required from here", M_NOTE, "HELLO.CPP", 23, 10, "required from here"));
    CHECK("g++ 12: In file included from is text", parsed("In file included from TUP.CPP:1:", M_TEXT, NULL, 0, 0, NULL)
          && parsed("                 from TUP.CPP:2:", M_TEXT, NULL, 0, 0, NULL));
    CHECK("g++ 12: an error in a library header with no extension",
          parsed("/opt/djgpp/lib/gcc/i586-pc-msdosdjgpp/12.2.0/include/c++/tuple:1357:25: error: static assertion failed: tuple index must be in range",
                 M_ERROR, "/opt/djgpp/lib/gcc/i586-pc-msdosdjgpp/12.2.0/include/c++/tuple", 1357, 25, "static assertion failed: tuple index must be in range"));
    CHECK("g++ 12: required by substitution of, in a .h", parsed("/opt/djgpp/lib/gcc/i586-pc-msdosdjgpp/12.2.0/include/c++/bits/utility.h:84:11:   "
          "required by substitution of 'template<long unsigned int __i, class _Tp> using __tuple_element_t = typename std::tuple_element::type'", M_NOTE,
          "/opt/djgpp/lib/gcc/i586-pc-msdosdjgpp/12.2.0/include/c++/bits/utility.h", 84, 11,
          "required by substitution of 'template<long unsigned int __i, class _Tp> using __tuple_element_t = typename std::tuple_element::type'"));
    CHECK("g++ 12: a note", parsed("TUP.CPP:8:33: note: declared here", M_NOTE, "TUP.CPP", 8, 33, "declared here"));
    CHECK("g++ 12: the linker", parsed("/tmp/ccAnPCIo.o:LNK.CPP:(.text+0x7): undefined reference to `foo()'", M_ERROR, NULL, 0, 0, NULL)
          && parsed("collect2: error: ld returned 1 exit status", M_TEXT, NULL, 0, 0, NULL));   /* (0.10.2: not the error) */
    /* g++ 9.3, DJGPP's own, as it printed these inside DOS (test/gpp93-real.txt) */
    CHECK("g++ 9 (real): required from here", parsed("BAD.CPP:8:20:   required from here", M_NOTE, "BAD.CPP", 8, 20, "required from here"));
    CHECK("g++ 9 (real): a note in DJGPP's <vector>", parsed("c:/djgpp/include/cxx/9/bits/stl_vector.h:1184:7: note:   conversion of argument 1 would be ill-formed:",
          M_NOTE, "c:/djgpp/include/cxx/9/bits/stl_vector.h", 1184, 7, "  conversion of argument 1 would be ill-formed:"));
    CHECK("g++ 9 (real): a note after a tab", parsed("BAD.CPP:4:28: note: \t'virtual int Shape::area() const'", M_NOTE, "BAD.CPP", 4, 28,
          "\t'virtual int Shape::area() const'"));
    CHECK("g++ 9 (real): the source lines and their marks are text", parsed("   12 | }", M_TEXT, NULL, 0, 0, NULL)
          && parsed("      |                 |", M_TEXT, NULL, 0, 0, NULL) && parsed("      | ~            ", M_TEXT, NULL, 0, 0, NULL));
    CHECK("g++ 9 (real): In file included from is text", parsed("In file included from c:/djgpp/include/cxx/9/vector:67,", M_TEXT, NULL, 0, 0, NULL));
    /* (constructed, in g++ 9's shapes) */
    CHECK("g++ 9: an error in <vector>, which is a file called vector", parsed("c:/djgpp/include/cxx/9/vector:12:3: error: x", M_ERROR,
          "c:/djgpp/include/cxx/9/vector", 12, 3, "x"));
    CHECK("g++ 9: an error in its template code (.tcc)", parsed("c:/djgpp/include/cxx/9/bits/vector.tcc:1:1: error: y", M_ERROR,
          "c:/djgpp/include/cxx/9/bits/vector.tcc", 1, 1, "y"));

    mkdir(path("GPPP"), 0777);
    write_file("GPPP/project.ini", "[project]\nbuild_on = dos\nbuild = cat GPP.OUT\n", -1);
    write_file("GPPP/GPP.OUT", "HELLO.CPP: In function 'int main()':\n"
               "HELLO.CPP:3:5: error: 'y' was not declared in this scope\n    3 |     y = 1;\n      |     ^\n    4 |     error: ;\n"
               "HELLO.CPP: In instantiation of 'T f(T) [with T = int]':\nHELLO.CPP:5:6:   required from here\n", -1);
    write_file("GPPP/HELLO.CPP", "int main()\n{\n    y = 1;\n    error: ;\n    return f(1);\n}\n", -1);
    fresh();
    ed_open(path("GPPP/HELLO.CPP"), 0);
    keys(1, DK_F9);
    run();
    CHECK("a g++ build: its error counted, not the lines it shows", t_snapped && snap_has("Build: 1 error") && msgs_count(M_ERROR) == 1
          && msgs_count(M_NOTE) == 1);
    keys(2, DK_ESC, DK_F8);
    keys(1, DK_F8);
    run();
    CHECK("...F8 goes to the error, then to where the template was used", files[cur]->cy == 4 && files[cur]->cx == 5);
    if (srcdir[0]) {
        static const int want[][2] = { { 7, 23 }, { 7, 17 }, { 7, 17 }, { 9, 11 }, { 4, 8 }, { 4, 28 }, { 10, 5 }, { 11, 13 }, { 8, 20 }, { 3, 47 } };
        char real[4096], t[700];
        FILE *f;
        size_t got;
        int k, ok = 1;
        snprintf(t, sizeof t, "%s/gpp93-real.txt", srcdir);
        f = fopen(t, "rb");
        got = f ? fread(real, 1, sizeof real - 1, f) : 0;
        if (f)
            fclose(f);
        real[got] = 0;
        mkdir(path("GPP9"), 0777);
        write_file("GPP9/project.ini", "[project]\nbuild_on = dos\nbuild = cat GPP.OUT\n", -1);
        write_file("GPP9/GPP.OUT", real, (int)got);
        write_file("GPP9/BAD.CPP", "#include <vector>\n\ntemplate <typename T> T twice(T x) { return x.nothere(); }\n"
                   "struct Shape { virtual int area() const = 0; };\nint main() {\n    std::vector<int> v;\n"
                   "    v.push_back(\"text\");\n    int y = twice(3);\n    Shape s;\n    undeclared_name = 4;\n    return 0\n}\n", -1);
        fresh();
        ed_open(path("GPP9/BAD.CPP"), 0);
        keys(1, DK_F9);
        run();
        CHECK("real g++ 9.3 output: 7 errors and 7 notes, the four in DJGPP's header among them",
              got > 0 && msgs_count(M_ERROR) == 7 && msgs_count(M_NOTE) == 7);
        for (k = 0; k < 11; k++) {
            int w = k % 10;
            keys(1, DK_F8);
            run();
            if (!strstr(files[cur]->path, "BAD.CPP") || files[cur]->cy != want[w][0] - 1 || files[cur]->cx != want[w][1] - 1) {
                printf("        F8 %d went to %s %d:%d\n", k + 1, base_name(files[cur]->path), files[cur]->cy + 1, files[cur]->cx + 1);
                ok = 0;
            }
        }
        CHECK("...F8 goes to the 10 places in BAD.CPP in order, then round; not into the library's header", ok && nfiles == 1);
        keys(1, KM_SHIFT | DK_F8);
        run();
        CHECK("...Shift-F8 goes back the same way", files[cur]->cy == 2 && files[cur]->cx == 46);
        keys(2, DK_F7, DK_HOME);          /* line 7 of the list: the first note in stl_vector.h */
        keys(4, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN);   /* (Down passes over the quoted line and its ^) */
        run();
        for (k = 0, ok = 0; k < t_rows; k++) {
            int c = (int)(strstr(snap_row(k), "stl_vector.h(1184)") ? strstr(snap_row(k), "stl_vector.h(1184)") - snap_row(k) : -1);
            if (c >= 0 && (t_snap[k * t_cols + c] >> 8) == attr[A_LISTSEL])
                ok = 1;
        }
        CHECK("...F7 still lists the header's notes", t_snapped && ok);
        /* (where the header would be depends on the folder the tests run in,
         * so what is checked is where F8 goes next: on from that note) */
        keys(2, DK_F7, DK_HOME);
            keys(5, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_ENTER);
        keys(1, DK_F8);
        run();
        CHECK("...and Enter still goes to one: F8 then goes on from it, to BAD.CPP 7:17", strstr(files[cur]->path, "BAD.CPP")
              && files[cur]->cy == 6 && files[cur]->cx == 16);
    }
    /* No project.ini: only notes about files in the file's own folder are
     * F8's, not those in the folders below it (which may be a drive's root
     * and everything on it). */
    mkdir(path("NOPRJ"), 0777);
    mkdir(path("NOPRJ/SUB"), 0777);
    write_file("NOPRJ/OUT.TXT", "MAIN.CPP:2:1: error: one\nSUB/LIB.H:1:1: note: in a header below\nMAIN.CPP:3:1: note: here\n", -1);
    write_file("NOPRJ/MAIN.CPP", "int a;\nint b;\nint c;\n", -1);
    write_file("NOPRJ/SUB/LIB.H", "int lib;\n", -1);
    fresh();
    ed_open(path("NOPRJ/MAIN.CPP"), 0);
    keys(2, KM_ALT | 'P', 'c');
    type("cat OUT.TXT\n\n");
    keys(3, DK_F9, DK_ESC, DK_F8);
    run();
    {
        int y1 = files[cur]->cy;
        keys(1, DK_F8);
        run();
        CHECK("no project.ini: F8 skips a note in a folder below the file's", y1 == 1 && files[cur]->cy == 2 && nfiles == 1
              && msgs_count(M_NOTE) == 2);
    }
    mkdir(path("LOOSE"), 0777);
    write_file("LOOSE/HELLO.CPP", "int main() { return 0; }\n", -1);
    fresh();
    ed_open(path("LOOSE/HELLO.CPP"), 0);
    keys(1, DK_F9);
    run();
    CHECK("a .CPP on its own: F9 offers gpp", t_snapped && snap_has("gpp -Wall -g -o HELLO.EXE -x c++ HELLO.CPP"));
}

/* Random editing, then undo all of it and redo all of it. A C file, then
 * a C++ one whose raw strings and comments cross lines, then a Pascal one
 * with both of its comments: each language's states, kept and worked out
 * again after every key, are checked against the text (buf_state_check). */
static int random_rounds(const char *name, const char *start, const int *more, int nmore, int rounds)
{
    static const int pool[] = {
        'a', 'b', ' ', '{', '}', '(', ')', ';', 'x', DK_ENTER, DK_TAB, KM_SHIFT | DK_TAB, DK_BACKSPACE, DK_DEL,
        DK_LEFT, DK_RIGHT, DK_UP, DK_DOWN, DK_HOME, DK_END, DK_PGUP, DK_PGDN, KM_SHIFT | DK_LEFT,
        KM_SHIFT | DK_RIGHT, KM_SHIFT | DK_UP, KM_SHIFT | DK_DOWN, KM_SHIFT | DK_END, KM_CTRL | DK_LEFT,
        KM_CTRL | DK_RIGHT, KM_CTRL | 'K', KM_CTRL | 'D', KM_ALT | DK_UP, KM_ALT | DK_DOWN, KM_ALT | ';',
        KM_CTRL | 'C', KM_CTRL | 'X', KM_CTRL | 'V', KM_CTRL | DK_BACKSPACE, KM_CTRL | DK_DEL,
        KM_CTRL | 'Z', KM_CTRL | 'Y', KM_CTRL | DK_HOME, KM_CTRL | DK_END, DK_INS, DK_ESC, KM_CTRL | 'B',
        'p', 'r', 'i', 'n', 't', 'f', 'z', 's', KM_CTRL | ' ', KM_CTRL | DK_F1, DK_F1, KM_SHIFT | DK_F1, DK_ESC, DK_ESC,
        '/', '*', '/', '*', '"', '\'', DK_ENTER,
    };
    int npool = (int)(sizeof pool / sizeof pool[0]);
    int round, i, bad = 0, stop;
    for (round = 0; round < rounds && !bad; round++) {
        char *before, *after, *now;
        fresh();
        ed_open(path(name), 0);
        type(start);
        run();
        before = text_of(files[cur]);
        for (i = 0; i < 600; i++) {
            int k = rand() % (npool + nmore);
            ed_key(k < npool ? pool[k] : more[k - npool]);
            if (i % 50 == 0)
                ed_draw();
            if (!buf_check(files[cur])) {
                bad = 1;
                printf("  FAIL  %s: the buffer broke in round %d, step %d\n", name, round, i);
                break;
            }
            if (!words_check(files[cur])) {
                bad = 1;
                printf("  FAIL  %s: the word index differs from the text in round %d, step %d\n", name, round, i);
                break;
            }
            if (i % 3 == 0 && !ed_paint_check()) {
                bad = 1;
                printf("  FAIL  %s: the screen drawn with its row cache differs, round %d, step %d\n", name, round, i);
                break;
            }
            if (!buf_state_check(files[cur])) {
                bad = 1;
                printf("  FAIL  %s: a kept syntax state is wrong, round %d, step %d\n", name, round, i);
                break;
            }
        }
        if (bad)
            break;
        ed_draw();
        overwrite = 0;
        after = text_of(files[cur]);
        stop = files[cur]->upos;          /* the random keys may have undone some */
        while (buf_undo(files[cur]))
            ;
        now = text_of(files[cur]);
        if (strcmp(now, "")) {
            /* everything since the file opened, typing included, is undone */
            bad = 1;
            printf("  FAIL  %s: undoing everything in round %d left: [%s]\n", name, round, now);
        }
        free(now);
        while (files[cur]->upos < stop && buf_redo(files[cur]))
            ;
        now = text_of(files[cur]);
        if (strcmp(now, after)) {
            bad = 1;
            printf("  FAIL  %s: redoing everything in round %d gave a different text\n", name, round);
        }
        if (!files[cur]->words || !words_check(files[cur])) {
            bad = 1;
            printf("  FAIL  %s: after undo and redo, the word index differs from the text (round %d)\n", name, round);
        }
        free(now);
        free(before);
        free(after);
    }
    return !bad;
}

static void test_random(void)
{
    /* R"x( ... )x" and the like: keys that open and close raw strings */
    static const int cpp_keys[] = { 'R', '"', '(', ')', 'x', 'R', '"', '(', ')', '"', ')', 'x', '"', '\'', '1' };
    static const int pas_keys[] = { '{', '}', '(', '*', ')', '*', ')', '{', '}', '$' };
    puts("Random editing (undo all of it, redo all of it)");
    srand(1234);
    CHECK("40 rounds of 600 random keys: the buffer, its word index, syntax states and screen stay sound; undo and redo are exact",
          random_rounds("RAND.C", "int f(void)\n{\n    return (1 + 2);\n}\n", NULL, 0, 40));
    CHECK("...in C++, with raw strings over lines, 20 rounds",
          random_rounds("RAND.CPP", "auto s = R\"x(one\ntwo )\" three\n)x\";\nint f() { return 1'0; } /* a\nb */\nauto t = R\"(\n)\";\n",
                        cpp_keys, (int)(sizeof cpp_keys / sizeof cpp_keys[0]), 20));
    CHECK("...in Pascal, with { } and (* *) comments over lines, 20 rounds",
          random_rounds("RAND.PAS", "program P; { a\nb } (* c\nd *)\nbegin WriteLn('x') end.\n",
                        pas_keys, (int)(sizeof pas_keys / sizeof pas_keys[0]), 20));
}

/* More raw-string delimiters than the table holds (run last: the table
 * lasts as long as the program). A new one is then a wildcard state that
 * ends at the first ) with up to 16 delimiter characters and a ". */
static void test_raw_table_full(void)
{
    unsigned char role[64];
    char line[32];
    int i, st = 0, first_full = -1, ok = 1;
    puts("C++: more raw-string delimiters than the table holds");
    for (i = 0; i < 300; i++) {
        int n = snprintf(line, sizeof line, "R\"d%03d(", i), e;
        st = syn_line(L_CPP, line, n, 0, role);
        n = snprintf(line, sizeof line, ")d%03d\" int x;", i);
        e = syn_line(L_CPP, line, n, st, role);
        if (e != 0 || role[n - 6] != A_TYPE)
            ok = 0;                         /* each one still ends at its own )delim" */
        if (st == 255 && first_full < 0)
            first_full = i;
    }
    CHECK("every raw string ends at its own delimiter, past the table's size too", ok);
    CHECK("...the table fills (a wildcard state after that)", first_full > 0 && st == 255);
    st = syn_line(L_CPP, "R\"new1(", 7, 0, role);
    i = syn_line(L_CPP, "a )\" b", 6, st, role);
    CHECK("...a wildcard string ends at the first ) with up to 16 delimiter characters and a \", )\" too", i == 0);
    i = syn_line(L_CPP, "a ) b )q(\" c", 12, st, role);
    CHECK("...nor at ) followed by a character no delimiter has", i == st);
}

/* Open a file, play a script, and write the screen (or the menu or dialog
 * open when the script ran out) as hex cells, for pictures. */
static void shot(const char *file, const char *out, const char *script)
{
    FILE *f;
    int i;
    const unsigned short *cells;
    fresh();
    if (file[0])
        ed_open(file, 0);
    for (; script && *script; script++) {
        switch (*script) {
        case 'D': key(DK_DOWN); break;
        case 'U': key(DK_UP); break;
        case 'R': key(DK_RIGHT); break;
        case 'S': key(KM_SHIFT | DK_DOWN); break;
        case 'M': key(DK_F10); break;
        case 'E': key(KM_ALT | 'E'); break;
        case 'H': key(DK_F1); break;
        case 'F': key(KM_CTRL | 'F'); break;
        case 'T': key(KM_ALT | 'O'); key('c'); break;
        case 'O': key(KM_CTRL | 'O'); break;
        case 'N': key(KM_ALT | 'O'); key('n'); break;
        case 'G': key(KM_CTRL | ' '); break;
        case 'Z': key(KM_CTRL | DK_END); break;
        case 'L': key(KM_CTRL | DK_F1); break;
        case 'K': key(KM_SHIFT | DK_F1); break;
        case 'B': key(DK_F9); break;
        case 'Y': key(KM_CTRL | 'L'); break;
        case 'W': key(DK_F7); break;
        case 'J': key(DK_F8); break;
        case 'X': key(KM_CTRL | KM_SHIFT | 'F'); break;
        case '\n': key(DK_ENTER); break;
        default: key((unsigned char)*script); break;
        }
    }
    t_snapped = 0;
    while (t_kpos < t_nkeys && running) {
        ed_draw();
        ed_key(plat_key());
    }
    ed_draw();
    cells = t_snapped ? t_snap : t_screen;
    f = fopen(out, "w");
    for (i = 0; i < t_rows * t_cols; i++)
        fprintf(f, "%02x%02x%c", cells[i] & 0xFF, cells[i] >> 8, (i + 1) % t_cols ? ' ' : '\n');
    fprintf(f, "cursor %d %d %d\n", t_crow, t_ccol, t_snapped ? 0 : t_cursor);
    fclose(f);
}

/* DOSDev's palettes, as DOSDEV_PALETTE gives them. */
#define PAL_MIDNIGHT "1013182e34408fb5737f9fc09a35408e6f8fa0704a98a3b64c566a5e81aca3be8c88c0d0d08770b48eadf3d58feceff4"
#define PAL_PAPER    "1a1a1af4f1e87fb069a9c3dcc0392b7a3e9dc98a2bb3b0a65f5c55b8c2cc2e7d321f6f8bb03a2e6a3d9a2020201f3b70"

static void test_theme(void)
{
    FILE *f;
    char line[200];
    int saved = 0;
    puts("Colours that follow DOSDev");
    CHECK("DE 0.14.6", !strcmp(DE_VERSION, "0.14.6"));
    CHECK("five themes", NTHEMES == 5 && !strcmp(theme_name[0], "Follow DOSDev") && !strcmp(theme_name[1], "Borland blue")
          && !strcmp(theme_name[2], "Midnight") && !strcmp(theme_name[3], "Paper") && !strcmp(theme_name[4], "Solar"));

    theme_set(1);
    unsetenv("DOSDEV_PALETTE");
    t_pal_calls = t_pal_restores = 0;
    theme_set(0);
    CHECK("outside DOSDev: no palette call", t_pal_calls == 0);
    CHECK("...and DE's own Borland blue", attr[A_TEXT] == 0x17 && attr[A_DIALOGHOT] == 0x7E);

    setenv("DOSDEV_PALETTE", PAL_MIDNIGHT, 1);
    theme_set(0);
    CHECK("in DOSDev: its 16 colours are loaded", t_pal_calls == 1 && t_pal_set && t_pal[3] == 0x2e && t_pal[4] == 0x34
          && t_pal[5] == 0x40 && t_pal[45] == 0xec && t_pal[47] == 0xf4);
    CHECK("...with the roles for a dark palette", attr[A_TEXT] == 0x17 && attr[A_DIALOGHOT] == 0x74);
    theme_done();
    CHECK("...and put back when DE ends", t_pal_set == 0 && t_pal_restores == 1);

    setenv("DOSDEV_PALETTE", PAL_PAPER, 1);
    theme_set(0);
    CHECK("a light palette gets the roles for light paper", t_pal_set && attr[A_COMMENT] == 0x18 && attr[A_ERROR] == 0x41);

    theme_set(1);
    CHECK("Borland blue puts the colours DE found back", t_pal_set == 0);
    t_pal_calls = 0;
    setenv("DOSDEV_PALETTE", "12345", 1);
    theme_set(0);
    setenv("DOSDEV_PALETTE", PAL_MIDNIGHT "0", 1);
    theme_set(0);
    strcpy(line, PAL_MIDNIGHT);
    line[0] = line[1] = 'z';
    setenv("DOSDEV_PALETTE", line, 1);
    theme_set(0);
    CHECK("a malformed DOSDEV_PALETTE: no palette call", t_pal_calls == 0);
    CHECK("...and DE's own Borland blue", attr[A_TEXT] == 0x17 && attr[A_DIALOGHOT] == 0x7E);

    unsetenv("DOSDEV_PALETTE");
    theme_set(2);
    CHECK("Midnight on its own, outside DOSDev", t_pal_set && t_pal[3] == 0x2e && attr[A_DIALOGHOT] == 0x74);
    theme_set(4);
    CHECK("Solar", t_pal_set && t_pal[3] == 0x00 && t_pal[4] == 0x2b && t_pal[5] == 0x36);
    theme_set(1);

    f = fopen(cfg_path, "w");
    fputs("numbers=1\ntheme=2\n", f);
    fclose(f);
    config_load();
    CHECK("DE 0.4's Green phosphor opens as Borland blue", theme == 1);
    f = fopen(cfg_path, "w");
    fputs("theme=3\n", f);
    fclose(f);
    config_load();
    CHECK("...and its Paper white as Paper", theme == 3);
    f = fopen(cfg_path, "w");
    fputs("theme=0\n", f);
    fclose(f);
    config_load();
    CHECK("...and its Borland blue as Follow DOSDev", theme == 0);
    theme_set(4);
    config_save();
    f = fopen(cfg_path, "r");
    while (f && fgets(line, sizeof line, f))
        if (!strcmp(line, "colours=solar\n"))
            saved = 1;
    if (f)
        fclose(f);
    CHECK("the theme is saved by name", saved);
    theme_set(1);
    config_load();
    CHECK("...and read back", theme == 4);

    fresh();
    theme_set(0);
    keys(1, KM_ALT | 'O');
    run();
    CHECK("the Options menu says Follow DOSDev", t_snapped && snap_has("Colours: Follow DOSDev"));
    theme_set(0);
    remove(cfg_path);
}

/* ---- work that must not be lost ------------------------------------------ */

static void set_mtime(const char *name, long t)
{
    struct utimbuf u;
    u.actime = u.modtime = (time_t)t;
    utime(path(name), &u);
}

static long mtime_now(const char *name)
{
    struct stat st;
    return stat(path(name), &st) ? -1 : (long)st.st_mtime;
}

/* Keys to open a file and run to the end of them: what's on the screen
 * is what a dialog left when they ran out. */
static void test_disk_changes(void)
{
    Buffer *b;
    Project pr;
    puts("A file that changed on disk");
    write_file("CH.TXT", "one\n", -1);
    set_mtime("CH.TXT", 1000000000L);
    fresh();
    ed_open(path("CH.TXT"), 0);
    b = files[cur];
    CHECK("a file read is not changed on disk", !buf_changed_on_disk(b) && b->disk_time == 1000000000L);
    keys(2, 'X', DK_F2);
    run();
    CHECK("an unchanged file: saving never asks", !t_snapped && file_is("CH.TXT", "Xone\n", -1) && strstr(row_text(24), "Saved CH.TXT"));
    CHECK("...and saving takes the new time as its own", !buf_changed_on_disk(b));

    write_file("CH.TXT", "XYone\nmore\n", -1);
    set_mtime("CH.TXT", mtime_now("CH.TXT") - 0);
    set_mtime("CH.TXT", b->disk_time);
    CHECK("a change in size alone, with the same time, is a change", buf_changed_on_disk(b));
    write_file("CH.TXT", "two\n", -1);
    set_mtime("CH.TXT", 1000000500L);
    CHECK("a file written by another program is changed on disk", buf_changed_on_disk(b));
    keys(2, 'Y', DK_F2);
    run();
    CHECK("saving asks", t_snapped && snap_has("changed on disk") && snap_has("Reload") && snap_has("Keep mine"));
    CHECK("...and writes nothing until it is answered", file_is("CH.TXT", "two\n", -1));
    keys(3, 'Z', DK_F2, 'K');
    run();
    CHECK("Keep mine writes the buffer", file_is("CH.TXT", "XYZone\n", -1) && !buf_modified(b));
    write_file("CH.TXT", "three\n", -1);
    set_mtime("CH.TXT", 1000000900L);
    keys(3, 'Q', DK_F2, DK_ESC);
    run();
    CHECK("Esc leaves the file as it is, and the buffer too", file_is("CH.TXT", "three\n", -1) && buf_modified(b));
    keys(2, DK_F2, 'R');
    run();
    CHECK("Reload replaces the buffer with the file", text_is("three") && !buf_modified(b) && !buf_changed_on_disk(b));
    CHECK("...and says so", strstr(row_text(24), "Reloaded CH.TXT"));
    keys(3, KM_CTRL | 'Z', KM_CTRL | 'Z', DK_F2);
    run();
    CHECK("...undo does not reach back past the reload", text_is("three") && !t_snapped);

    /* Returning from a run. The run writes the file, then gives it a time. */
    mkdir(path("RUNP"), 0777);
    write_file("RUNP/RUNF.TXT", "old\n", -1);
    set_mtime("RUNP/RUNF.TXT", 1000000000L);
    write_file("RUNP/project.ini", "[project]\nbuild_on = dos\nrun = printf 'fresh\\n' > RUNF.TXT; touch -d @1000000100 RUNF.TXT\n", -1);
    fresh();
    ed_open(path("RUNP/RUNF.TXT"), 0);
    b = files[cur];
    proj_find(b, &pr);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("returning from a run: an unchanged buffer is reloaded", !t_snapped && text_is("fresh") && !buf_modified(b));
    CHECK("...with a line to say so", strstr(row_text(24), "RUNF.TXT changed on disk"));
    keys(1, 'm');
    run();
    write_file("RUNP/project.ini", "[project]\nbuild_on = dos\nrun = printf 'again\\n' > RUNF.TXT; touch -d @1000000200 RUNF.TXT\n", -1);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("...a buffer with changes asks", t_snapped && snap_has("RUNF.TXT") && snap_has("Reload") && snap_has("Keep mine"));
    CHECK("...Esc keeps the buffer as it is", text_is("mfresh") && buf_modified(b));
    /* a size other than the one DE knows, so Keep mine must take both */
    write_file("RUNP/project.ini", "[project]\nbuild_on = dos\nrun = printf 'again, and longer\\n' > RUNF.TXT; touch -d @1000000250 RUNF.TXT\n", -1);
    keys(2, KM_CTRL | DK_F9, 'K');
    run();
    CHECK("...so does Keep mine", !t_snapped && text_is("mfresh") && buf_modified(b));
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("...and it is not asked again for the same change, though the size changed too", !t_snapped && text_is("mfresh"));
    write_file("RUNP/project.ini", "[project]\nbuild_on = dos\nrun = printf 'last\\n' > RUNF.TXT; touch -d @1000000300 RUNF.TXT\n", -1);
    keys(2, KM_CTRL | DK_F9, 'R');
    run();
    CHECK("...Reload takes the file", text_is("last") && !buf_modified(b));
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("a run that changes nothing asks nothing", !t_snapped && text_is("last") && !strstr(row_text(24), "changed on disk"));
    CHECK("a file that is not there is not changed on disk", mtime_now("RUNP/NOPE.TXT") < 0);
}

static void test_make_tabs(void)
{
    puts("Tab in a Makefile");
    opt_spaces = 1;
    mkdir(path("MKT"), 0777);
    fresh();
    ed_open(path("MKT/Makefile"), 0);
    CHECK("a new Makefile keeps its name (make looks for Makefile)", !strcmp(base_name(files[cur]->path), "Makefile"));
    keys(1, DK_TAB);
    run();
    CHECK("Makefile: Tab inserts a tab character, as Make needs", text_is("\t"));
    fresh();
    ed_open(path("PROG.MAK"), 0);
    keys(2, DK_TAB, 'x');
    run();
    CHECK("*.MAK too", text_is("\tx"));
    fresh();
    ed_open(path("MAIN.C"), 0);
    keys(1, DK_TAB);
    run();
    CHECK("MAIN.C: Tab follows the option (spaces)", text_is("    "));
    fresh();
    opt_spaces = 0;
    ed_open(path("MAIN.C"), 0);
    keys(1, DK_TAB);
    run();
    CHECK("...and (tabs)", text_is("\t"));
    opt_spaces = 1;
}

static void test_big_and_memory(void)
{
    FILE *f;
    int r, n;
    pid_t pid;
    int st;
    char *t;
    puts("Memory and big files");
    f = fopen(path("BIG.TXT"), "wb");
    fseek(f, DE_MAX_FILE, SEEK_SET);
    fputc('x', f);
    fclose(f);
    fresh();
    ed_open(path("CH.TXT"), 0);
    keys(1, 'k');
    run();
    n = nfiles;
    r = ed_open(path("BIG.TXT"), 0);
    CHECK("a file over the limit is refused", r == -1 && nfiles == n);
    ed_draw();
    CHECK("...with a message that says why", strstr(row_text(24), "larger than 16 MB"));
    CHECK("...and what was open is as it was", buf_modified(files[cur]) && strstr(files[cur]->path, "CH.TXT"));
    f = fopen(path("BIG.TXT"), "wb");
    fseek(f, DE_MAX_FILE - 1, SEEK_SET);
    fputc('\n', f);
    fclose(f);
    CHECK("a file at the limit is opened", ed_open(path("BIG.TXT"), 0) == 0);
    remove(path("BIG.TXT"));

    write_file("KEEP.TXT", "kept\n", -1);
    remove(path("WORK.SAV"));
    remove(path("KEEP.SAV"));
    remove(path("WORK.SA0"));
    remove(path("WORK.SA1"));
    write_file("WORK.SAV", "from an earlier crash\n", -1);
    remove(path("UNTITL04.SAV"));
    fflush(stdout);
    pid = fork();
    if (pid == 0) {
        int i;
#if defined(__SANITIZE_ADDRESS__)
        __lsan_disable();
#endif
        if (chdir(dir))              /* a file with no name is saved where DE is */
            _exit(78);
        fresh();
        ed_open(path("KEEP.TXT"), 0);
        ed_open(path("WORK.TXT"), 0);
        freopen(path("OOM.ERR"), "w", stderr);
        type("hello world");
        run();
        ed_open(path("WORK.H"), 0);      /* the same name, another extension */
        type("header text");
        run();
        ed_new();
        type("no name yet");
        run();
        de_fail_alloc = 1;
        for (i = 0; i < 100; i++)
            key('a');
        run();
        _exit(77);              /* DE should have ended itself */
    }
    waitpid(pid, &st, 0);
    CHECK("memory ran out: DE ends with exit code 3", WIFEXITED(st) && WEXITSTATUS(st) == 3);
    t = NULL;
    f = fopen(path("WORK.SA0"), "rb");
    if (f) {
        char buf[300];
        size_t k = fread(buf, 1, sizeof buf - 1, f);
        buf[k] = 0;
        t = strdup(buf);
        fclose(f);
    }
    CHECK("...having written each unsaved file as NAME.SAV (here NAME.SA0: a NAME.SAV was there)", t && !strncmp(t, "hello world", 11));
    free(t);
    CHECK("...a file already there is not written over", file_is("WORK.SAV", "from an earlier crash\n", -1));
    t = NULL;
    f = fopen(path("WORK.SA1"), "rb");
    if (f) {
        char buf[300];
        size_t k = fread(buf, 1, sizeof buf - 1, f);
        buf[k] = 0;
        t = strdup(buf);
        fclose(f);
    }
    CHECK("...nor one written a moment before: WORK.H goes to WORK.SA1", t && !strncmp(t, "header text", 11));
    free(t);
    CHECK("...the unsaved file with no name too", mtime_now("UNTITL04.SAV") >= 0);
    CHECK("...and only those", mtime_now("KEEP.SAV") < 0);
    t = NULL;
    f = fopen(path("OOM.ERR"), "rb");
    if (f) {
        char buf[600];
        size_t k = fread(buf, 1, sizeof buf - 1, f);
        buf[k] = 0;
        t = strdup(buf);
        fclose(f);
    }
    CHECK("...and said which, and why it ended", t && strstr(t, "saved in") && strstr(t, "WORK.SA0") && strstr(t, "WORK.SA1") && strstr(t, "out of memory"));
    free(t);
    CHECK("...the real file untouched", file_is("KEEP.TXT", "kept\n", -1) && mtime_now("WORK.TXT") < 0);
}

/* ---- screen sizes ----------------------------------------------------------- */

extern ScreenSize t_sizes[];
extern int t_nsizes, t_size_sets;

static int snap_ch(int r, int c) { return t_snap[r * t_cols + c] & 0xFF; }
static int scr_ch(int r, int c) { return t_screen[r * t_cols + c] & 0xFF; }

/* The window on top when the keys ran out: a double frame, not the
 * editor's own (which starts at column 0). Is it whole on the screen, and in the middle
 * from left to right? */
static int window_ok(const char *what)
{
    int r, c, c2, r2;
    for (r = 1; r < t_rows; r++)
        for (c = 1; c < t_cols; c++)
            if (snap_ch(r, c) == CH_TLL) {
                for (c2 = c + 1; c2 < t_cols && snap_ch(r, c2) != CH_TRR; c2++)
                    ;
                for (r2 = r + 1; r2 < t_rows && snap_ch(r2, c) != CH_BLL; r2++)
                    ;
                if (c2 >= t_cols || r2 >= t_rows || snap_ch(r2, c2) != CH_BRR) {
                    printf("        %s at %dx%d: a frame at %d,%d is not whole\n", what, t_cols, t_rows, r, c);
                    return 0;
                }
                if (c != (t_cols - (c2 - c + 1)) / 2) {
                    printf("        %s at %dx%d: columns %d to %d are not in the middle\n", what, t_cols, t_rows, c, c2);
                    return 0;
                }
                return 1;
            }
    printf("        %s at %dx%d: no window\n", what, t_cols, t_rows);
    return 0;
}

static void test_screen_sizes(void)
{
    FILE *f;
    char line[80], want[40];
    int k, ok = 1, saved = 0;
    puts("Screen sizes");
    write_file("SIZE.C", "#include <stdio.h>\n\nint main(void)\n{\n    printf(\"%d\\n\", 42);\n    return 0;\n}\n", -1);
    for (k = 0; k < t_nsizes; k++) {
        int rows = t_sizes[k].rows, cols = t_sizes[k].cols, r;
        char t[16];
        fresh();
        if (scr_size(rows, cols) || SR != rows || SC != cols || t_rows != rows || t_cols != cols) {
            printf("        %dx%d could not be set\n", cols, rows);
            ok = 0;
            continue;
        }
        ed_open(path("SIZE.C"), 0);
        for (r = 0; r < 70; r++)
            type("x\n");
        keys(1, KM_CTRL | DK_HOME);
        run();
        snprintf(t, sizeof t, "DE %s ", DE_VERSION);
        if (!ed_paint_check() || scr_ch(1, 0) != CH_TLL || scr_ch(1, cols - 1) != CH_TRR || scr_ch(rows - 2, 0) != CH_BLL
            || scr_ch(rows - 2, cols - 1) != CH_BRR || col_of(0, t) != cols - (int)strlen(t) || !strstr(row_text(rows - 1), "F1 Help")
            || !strstr(row_text(rows - 3), "x")) {
            printf("        the editor at %dx%d is not laid out on the whole screen\n", cols, rows);
            ok = 0;
        }
        keys(1, KM_CTRL | 'G');
        run();
        ok &= t_snapped && window_ok("Go to line");
        keys(1, KM_CTRL | 'O');
        run();
        ok &= t_snapped && window_ok("Open");
        keys(2, KM_ALT | 'H', 'a');
        run();
        ok &= t_snapped && window_ok("About") && snap_has("A colour text editor");
        keys(1, DK_F1);
        run();
        ok &= t_snapped && window_ok("The manual") && snap_has("DE manual");
        keys(2, DK_F1, DK_ENTER);
        run();
        ok &= t_snapped && window_ok("A topic of the manual");
        keys(1, KM_CTRL | 'L');
        run();
        ok &= t_snapped && window_ok("Go to symbol") && snap_has("main");
        keys(1, KM_SHIFT | DK_F1);
        run();
        ok &= t_snapped && window_ok("The reference");
        keys(2, KM_ALT | 'O', 'z');
        run();
        ok &= t_snapped && window_ok("Screen size") && snap_has("now");
        keys(1, KM_ALT | 'O');
        run();
        snprintf(want, sizeof want, "Screen size: %dx%d", cols, rows);
        if (!t_snapped || !snap_has(want) || !snap_has("Save options")) {
            printf("        the Options menu at %dx%d does not say %s\n", cols, rows, want);
            ok = 0;
        }
    }
    CHECK("at every size from 80x25 to 132x60: the editor, dialogs, the manual and lists fill the screen or sit in its middle", ok);

    fresh();
    scr_size(25, 80);
    t_size_sets = 0;
    keys(2, KM_ALT | 'O', 'z');
    run();
    CHECK("Options > Screen size lists what the display offers, the size now marked", t_snapped && snap_has("80 columns, 25 rows")
          && snap_has("132 columns, 60 rows") && snap_has("VESA 10Bh") && snap_has("now"));
    keys(2, KM_ALT | 'O', 'z');
    keys(8, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_DOWN, DK_ENTER);
    run();
    CHECK("...picking 132 x 50 makes the screen that size", SR == 50 && SC == 132 && t_rows == 50 && t_cols == 132 && t_size_sets == 1
          && opt_rows == 50 && opt_cols == 132);
    CHECK("...and the whole of it is drawn", scr_ch(48, 131) == CH_BRR && strstr(row_text(49), "Save options keeps it"));
    remove(cfg_path);
    keys(2, KM_ALT | 'O', 'v');
    run();
    f = fopen(cfg_path, "r");
    while (f && fgets(line, sizeof line, f))
        if (!strcmp(line, "screen=132x50\n"))
            saved = 1;
    if (f)
        fclose(f);
    CHECK("Save options keeps it in DE.CFG", saved);
    scr_size(25, 80);
    opt_rows = opt_cols = 0;
    config_load();
    CHECK("...and DE takes it again when it starts", SR == 50 && SC == 132 && opt_cols == 132);
    scr_size(25, 80);
    f = fopen(cfg_path, "w");
    fputs("screen=100x40\n", f);
    fclose(f);
    config_load();
    CHECK("a size the display does not offer: DOS's size stays", SR == 25 && SC == 80);
    t_nsizes = 3;                         /* a VGA with no VESA BIOS */
    f = fopen(cfg_path, "w");
    fputs("screen=132x43\n", f);
    fclose(f);
    config_load();
    CHECK("...as on a card with no VESA text modes", SR == 25 && SC == 80);
    keys(2, KM_ALT | 'O', 'z');
    run();
    CHECK("...whose list has only the VGA's sizes", t_snapped && snap_has("80 columns, 50 rows") && !snap_has("132 columns"));
    t_nsizes = 8;
    opt_rows = opt_cols = 0;
    remove(cfg_path);
    fresh();
}

/* ---- two views ---------------------------------------------------------------- */

static int views_at(int rows, int cols)
{
    char t[2000], line[40];
    int i, ok = 1, half;
    fresh();
    if (scr_size(rows, cols))
        return 0;
    half = SC / 2;
    t[0] = 0;
    for (i = 1; i <= 40; i++) {
        snprintf(line, sizeof line, "line%d = %d;\n", i, i);
        strcat(t, line);
    }
    write_file("VA.C", t, -1);
    write_file("VB.C", "int b;\n", -1);
    ed_open(path("VA.C"), 0);
    keys(1, KM_CTRL | '\\');
    run();
#define V_CHECK(what, cond) do { if (!(cond)) { printf("        %dx%d: %s\n", cols, rows, what); ok = 0; } } while (0)
    V_CHECK("Ctrl-\\ splits the window", split && active == 0 && view_other_buffer() == files[cur]);
    V_CHECK("two frames, the active one double", scr_ch(1, 0) == CH_TLL && scr_ch(1, half - 1) == CH_TRR && scr_ch(1, half) == CH_TL
            && scr_ch(1, SC - 1) == CH_TR && scr_ch(SR - 2, half) == CH_BL);
    V_CHECK("both show the file, each with numbers and a scroll bar", strstr(row_text(2), "1 line1") && strstr(row_text(2) + half, "1 line1")
            && scr_ch(2, half - 1) == CH_UP && scr_ch(2, SC - 1) == CH_UP);
    V_CHECK("the screen is drawn the same with no row cache", ed_paint_check());
    /* the right view at line 10, the left one types three lines above it */
    keys(1, KM_ALT | DK_F6);
    keys(1, KM_CTRL | 'G');
    type("10\n");
    keys(1, KM_ALT | DK_F6);
    run();
    V_CHECK("Alt-F6 goes to the other view and back", active == 0 && view_other_place()->cy == 9 && files[cur]->cy == 0);
    keys(1, DK_HOME);
    type("hello\n\n\n");
    run();
    V_CHECK("typing in one view shows in the other", strstr(row_text(2) + half, "hello"));
    V_CHECK("...and the other view's cursor stays on its line", view_other_place()->cy == 12
            && !strncmp(files[cur]->ln[view_other_place()->cy].s, "line10", 6));
    keys(1, KM_ALT | DK_F6);
    run();
    V_CHECK("...where the other view takes it up", active == 1 && files[cur]->cy == 12 && files[cur]->ln[12].s[4] == '1');
    keys(1, KM_ALT | DK_F6);
    for (i = 0; i < 6; i++)
        keys(1, KM_CTRL | 'Z');
    run();
    V_CHECK("undo in the left view moves the right view's cursor back with its line", active == 0 && files[cur]->n == 40
            && view_other_place()->cy == 9 && !strncmp(files[cur]->ln[9].s, "line10", 6));
    /* a press in the other view makes it active */
    mouse_ev(M_PRESS, 6, half + 8);
    mouse_ev(M_RELEASE, 6, half + 8);
    run();
    V_CHECK("a click in the other view makes it active", active == 1);
    V_CHECK("...and its frame the double one", scr_ch(1, half) == CH_TLL && scr_ch(1, 0) == CH_TL);
    mouse_ev(M_PRESS, 6, 3);
    mouse_ev(M_RELEASE, 6, 3);
    run();
    V_CHECK("...and back", active == 0 && scr_ch(1, 0) == CH_TLL);
    /* F6 and opening change only the active view */
    ed_open(path("VB.C"), 0);
    run();
    V_CHECK("opening a file shows it in the active view only", strstr(row_text(1), "VB.C") && strstr(row_text(1) + half, "VA.C"));
    keys(1, KM_CTRL | 'W');
    run();
    V_CHECK("closing it leaves both views on VA.C", split && files[cur] == view_other_buffer() && strstr(row_text(1), "VA.C"));
    keys(1, KM_ALT | DK_F6);
    run();
    ed_open(path("VB.C"), 0);
    run();
    V_CHECK("in the right view, VB.C; VA.C on the left", active == 1 && strstr(row_text(1) + half, "VB.C") && strstr(row_text(1), "VA.C"));
    V_CHECK("...drawn the same with no row cache", ed_paint_check());
    mouse_ev(M_PRESS, 2, half + 6);
    mouse_ev(M_DRAG, 2, SC - 2);
    mouse_ev(M_RELEASE, 2, SC - 2);
    run();
    V_CHECK("a drag in the right view selects there, and shows it", active == 1 && files[cur]->sel && files[cur]->cx > 0
            && attr_at(2, half + 6) == attr[A_SELECT]);
    keys(1, DK_ESC);
    keys(1, DK_F6);
    run();
    V_CHECK("F6 in the right view: VA.C there, the left as it was", active == 1 && files[cur] == view_other_buffer()
            && strstr(row_text(1) + half, "VA.C"));
    keys(3, DK_F6, KM_ALT | DK_F6, DK_F6);
    keys(1, KM_CTRL | 'W');
    run();
    V_CHECK("closing the file the other view shows: it shows another", split && nfiles == 1 && view_other_buffer() == files[cur]
            && strstr(row_text(1) + half, "VA.C"));
    keys(1, KM_CTRL | '\\');
    run();
    if (split) {
        keys(1, KM_CTRL | '\\');
        run();
    }
    V_CHECK("Ctrl-\\ again: one view", !split && scr_ch(1, SC - 1) == CH_TRR && strstr(row_text(2), "line1"));
    return ok;
#undef V_CHECK
}

static void test_views(void)
{
    puts("Two views");
    CHECK("80x25: split, type, the other cursor, a click, F6, close", views_at(25, 80));
    CHECK("132x43: the same", views_at(43, 132));
    CHECK("132x60: the same", views_at(60, 132));

    /* a build while split: F8 goes to the error in the active view */
    fresh();
    scr_size(25, 80);
    mkdir(path("VPROJ"), 0777);
    write_file("VPROJ/project.ini", "[project]\nname = Views\nbuild_on = dos\nbuild = printf 'MAIN.C:3:10: error: expected semicolon\\n'\n", -1);
    write_file("VPROJ/MAIN.C", "int main(void)\n{\n    int x\n    return 0;\n}\n", -1);
    write_file("VB.C", "int b;\n", -1);
    ed_open(path("VB.C"), 0);
    ed_open(path("VPROJ/MAIN.C"), 0);
    keys(1, KM_CTRL | '\\');
    keys(1, KM_ALT | DK_F6);
    keys(1, DK_F6);
    keys(1, KM_ALT | DK_F6);
    run();
    CHECK("split: the left view on MAIN.C, the right on VB.C", split && active == 0 && strstr(files[cur]->path, "MAIN.C")
          && strstr(view_other_buffer()->path, "VB.C"));
    keys(2, DK_F9, DK_ESC);
    keys(1, DK_F8);
    run();
    CHECK("F9, then F8: the error, in the active view; the other view as it was", split && strstr(files[cur]->path, "MAIN.C")
          && files[cur]->cy == 2 && strstr(view_other_buffer()->path, "VB.C"));
    CHECK("...and its mark in the left view's margin", attr_at(4, 1) == attr[A_MARKERR]);
    keys(2, KM_ALT | 'W', 'o');
    run();
    CHECK("Window > Other view", active == 1 && strstr(files[cur]->path, "VB.C"));
    keys(1, KM_ALT | 'W');
    run();
    CHECK("...the Window menu offers Unsplit", t_snapped && snap_has("Unsplit") && snap_has("Other view"));

    /* the screen made narrower than two views need */
    t_sizes[t_nsizes].rows = 30;
    t_sizes[t_nsizes].cols = 70;
    strcpy(t_sizes[t_nsizes].how, "a pretend size");
    t_nsizes++;
    scr_size(30, 70);
    run();
    CHECK("a screen too narrow for two views ends the split, and says so", !split && strstr(row_text(SR - 1), "narrow"));
    keys(1, KM_CTRL | '\\');
    run();
    CHECK("...and Ctrl-\\ will not split it", !split && strstr(row_text(SR - 1), "narrow"));
    t_nsizes--;
    scr_size(25, 80);
    fresh();
}

/* ---- function hints ------------------------------------------------------------ */

extern int hint_lookups, hint_disk_reads;

/* The hint for the cursor's place: its text, and the current argument in it. */
static const char *hint_of(char *arg, int size)
{
    int from, to;
    const char *where, *h = hint_now(files[cur], &from, &to, &where);
    arg[0] = 0;
    if (h && from >= 0)
        snprintf(arg, size, "%.*s", to - from, h + from);
    return h;
}

static void at_end_of(const char *text)
{
    Buffer *b = files[cur];
    int l;
    for (l = 0; l < b->n; l++) {
        char *p = strstr(b->ln[l].s, text);
        if (p) {
            b->cy = l;
            b->cx = (int)(p - b->ln[l].s) + (int)strlen(text);
            return;
        }
    }
    printf("        [%s] is not in the file\n", text);
}

static void test_hints(void)
{
    char arg[200], out[200];
    const char *h;
    int f, t, n;
    puts("Function hints");
    fresh();
    write_file("HOTHER.C", "/* drawing */\nvoid draw(int x, int y,\n          const char *s);\n", -1);
    write_file("HMAIN.C",
        "#include <stdio.h>\n"
        "int main(void)\n"
        "{\n"
        "    total(1, 2);\n"
        "    printf(\"a, b (c\", x);\n"
        "    memcpy(d, f(a, b), n);\n"
        "    memcpy(d, /* a, b */ s, n);\n"
        "    if (x > 2) y = 1;\n"
        "    while (y) n = sizeof(int);\n"
        "    UNKNOWN(1, 2);\n"
        "    printf(\"%d %d\",\n"
        "           first,\n"
        "           second);\n"
        "    draw(1, 2, \"s\");\n"
        "    fp = fopen(name, \"r\");\n"
        "}\n"
        "/* later */\n"
        "static int total(int a, int b)\n"
        "{\n"
        "    return a + b;\n"
        "}\n", -1);
    ed_open(path("HOTHER.C"), 0);
    ed_open(path("HMAIN.C"), 0);
    at_end_of("total(1, 2");
    keys(2, DK_RIGHT, DK_LEFT);        /* (a key: the last test's message goes) */
    run();
    h = hint_of(arg, sizeof arg);
    CHECK("a function defined later in the file: its signature, the argument marked", h && !strcmp(h, "static int total(int a, int b)")
          && !strcmp(arg, "int b"));
    run();
    CHECK("...on the status line, the argument in the keys' colour", strstr(row_text(24), "static int total(int a, int b)")
          && attr_at(24, col_of(24, "int b")) == attr[A_STATUSKEY] && attr_at(24, col_of(24, "int a")) == attr[A_STATUS]);
    n = hint_lookups;
    at_end_of("total(");
    h = hint_of(arg, sizeof arg);
    CHECK("...the first argument at the (; and the name is not looked for again", h && !strcmp(arg, "int a") && hint_lookups == n);
    at_end_of("draw(1, ");
    h = hint_of(arg, sizeof arg);
    CHECK("in another open file, over two lines", h && !strcmp(h, "void draw(int x, int y, const char *s)") && !strcmp(arg, "int y"));
    at_end_of("printf(\"a, b (c\", ");
    h = hint_of(arg, sizeof arg);
    CHECK("from the reference: printf; a string's commas and brackets don't count", h && strstr(h, "printf(") && !strcmp(arg, "..."));
    at_end_of("memcpy(d, f(a, b), ");
    h = hint_of(arg, sizeof arg);
    CHECK("memcpy: a call inside the call doesn't count", h && strstr(h, "memcpy(") && strstr(arg, "size_t"));
    at_end_of("memcpy(d, /* a, b */ ");
    h = hint_of(arg, sizeof arg);
    CHECK("...nor a comment", h && strstr(arg, "from"));
    at_end_of("fopen(name, ");
    h = hint_of(arg, sizeof arg);
    CHECK("fopen", h && strstr(h, "FILE *fopen(") && strstr(arg, "mode"));
    at_end_of("           first,");
    files[cur]->cx = 11;
    h = hint_of(arg, sizeof arg);
    CHECK("a call over several lines: its ( found lines above", h && strstr(h, "printf(") && !strcmp(arg, "..."));
    at_end_of("if (x");
    CHECK("nothing for if (", !hint_of(arg, sizeof arg));
    at_end_of("while (y");
    CHECK("...while (", !hint_of(arg, sizeof arg));
    at_end_of("sizeof(in");
    CHECK("...sizeof(", !hint_of(arg, sizeof arg));
    at_end_of("UNKNOWN(1, ");
    CHECK("...or a name nothing is known of", !hint_of(arg, sizeof arg));
    at_end_of("return a");
    CHECK("...or outside any call", !hint_of(arg, sizeof arg));

    {
        const char *lng = "long_function_name(int first_argument, const char *second_argument, double third_one)";
        int at = (int)(strstr(lng, "double") - lng);
        hint_fit(lng, at, at + 16, 30, out, &f, &t);
    }
    CHECK("a long signature is cut to the width, the current argument kept", (int)strlen(out) <= 30 && strstr(out, "double third_one")
          && t - f == 16 && !strncmp(out + f, "double third_one", 16) && strstr(out, "..."));
    hint_fit("f(int a, int b)", 2, 7, 30, out, &f, &t);
    CHECK("...and a short one is left as it is", !strcmp(out, "f(int a, int b)") && f == 2 && t == 7);

    /* a header the file includes, not open */
    mkdir(path("HPROJ"), 0777);
    write_file("HPROJ/project.ini", "[project]\nname = Hints\n", -1);
    write_file("HPROJ/GAME.H", "/* the game */\nint spawn(int kind, int lane);\n", -1);
    write_file("HPROJ/MAIN.C", "#include \"GAME.H\"\nvoid go(void)\n{\n    spawn(3, 4);\n}\n", -1);
    ed_open(path("HPROJ/MAIN.C"), 0);
    at_end_of("spawn(3, ");
    {
        int from, to;
        const char *where;
        h = hint_now(files[cur], &from, &to, &where);
        CHECK("in a header the file includes: the prototype, and where it is", h && !strcmp(h, "int spawn(int kind, int lane)")
              && where && strstr(where, "GAME.H"));
    }
    /* a second name from the same header: not read from disk again */
    write_file("HPROJ/GAME.H", "/* the game */\nint spawn(int kind, int lane);\nvoid score_add(long points);\n", -1);
    write_file("HPROJ/MAIN.C", "#include \"GAME.H\"\nvoid go(void)\n{\n    spawn(3, 4);\n    score_add(5);\n}\n", -1);
    fresh();
    hint_reset();
    n = hint_disk_reads;
    ed_open(path("HPROJ/MAIN.C"), 0);
    at_end_of("spawn(3, ");
    h = hint_of(arg, sizeof arg);
    at_end_of("score_add(");
    CHECK("two names from one header: it is read from disk once", h && hint_of(arg, sizeof arg) && !strcmp(arg, "long points")
          && hint_disk_reads == n + 1);
    keys(1, KM_CTRL | DK_END);
    type("\nsco");
    run();
    CHECK("quoted header completes without opening it", strstr(row_text(24), "Tab score_add") && nfiles == 1);
    keys(1, KM_CTRL | ' ');
    run();
    CHECK("the completion list names the header and shares the hint cache", snap_has("score_add  ") && snap_has("  GAME.H") && snap_has("void score_add(long points)") && hint_disk_reads == n + 1);
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("art.st");
    run();
    CHECK("no free words or static after a dot", !sug_ghost(files[cur], NULL));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("art->pri");
    run();
    CHECK("no printf after an arrow", !sug_ghost(files[cur], NULL));
    keys(2, KM_CTRL | 'A', DK_DEL);
    type("/* priority priority priority */\npri");
    run();
    CHECK("comment frequency cannot outrank printf", strstr(row_text(24), "Tab printf"));
    type("o");
    run();
    CHECK("prose is quiet while typing", !sug_ghost(files[cur], NULL));
    keys(1, KM_CTRL | ' ');
    run();
    CHECK("prose is still available manually", snap_has("priority"));
    fresh();
    /* saving another file keeps what was found; saving the file it was found in does not */
    write_file("HS1.C", "static int helper(int a)\n{\n    return a;\n}\nint one(void) { return helper(1); }\n", -1);
    write_file("HS2.C", "static double helper(double x, double y)\n{\n    return x;\n}\nint two(void) { return helper(2, 3); }\n", -1);
    ed_open(path("HS2.C"), 0);
    ed_open(path("HS1.C"), 0);
    at_end_of("return helper(");
    h = hint_of(arg, sizeof arg);
    CHECK("a static function in two files: each file's own (HS1)", h && !strcmp(h, "static int helper(int a)"));
    ed_open(path("HS2.C"), 0);
    at_end_of("return helper(2, ");
    h = hint_of(arg, sizeof arg);
    CHECK("...(HS2)", h && !strcmp(h, "static double helper(double x, double y)") && !strcmp(arg, "double y"));
    n = hint_lookups;
    ed_open(path("HPROJ/MAIN.C"), 0);
    keys(1, DK_F2);
    run();
    ed_open(path("HS2.C"), 0);
    at_end_of("return helper(2, ");
    h = hint_of(arg, sizeof arg);
    CHECK("saving another file keeps what was found: no new lookup", h && hint_lookups == n);
    keys(2, KM_CTRL | DK_HOME, DK_END);
    keys(1, DK_F2);
    run();
    at_end_of("return helper(2, ");
    h = hint_of(arg, sizeof arg);
    CHECK("...saving the file it was found in: looked up again", h && hint_lookups == n + 1);
    /* a line too long to look at */
    {
        static char longl[2600];
        memset(longl, ' ', 2500);
        strcpy(longl + 2500, "total(1, 2);\nstatic int total(int a, int b) { return 0; }\n");
        write_file("HLONG.C", longl, -1);
        ed_open(path("HLONG.C"), 0);
        at_end_of("total(1, ");
        CHECK("a line over 2,000 characters: no hint", !hint_of(arg, sizeof arg));
    }
    ed_open(path("HPROJ/MAIN.C"), 0);
    /* both views */
    keys(1, KM_CTRL | '\\');
    keys(1, KM_ALT | DK_F6);
    run();
    at_end_of("spawn(");
    run();
    CHECK("in the other view of a split too", split && active == 1 && strstr(row_text(24), "int spawn(int kind, int lane)"));
    opt_hints = 0;
    run();
    CHECK("Options: hints off, none shown", !strstr(row_text(24), "int spawn("));
    opt_hints = 1;
    fresh();
}

/* ---- sessions -------------------------------------------------------------------- */

static int ses_has(const char *want)
{
    FILE *f = fopen(path("SPROJ/DE.SES"), "r");
    char line[300];
    int found = 0;
    while (f && fgets(line, sizeof line, f))
        if (!strcmp(line, want))
            found = 1;
    if (f)
        fclose(f);
    return found;
}

static Buffer *open_named(const char *name)
{
    int i;
    for (i = 0; i < nfiles; i++)
        if (strstr(files[i]->path, name))
            return files[i];
    return NULL;
}

static void test_sessions(void)
{
    char t[3000], line[40];
    int i;
    Buffer *a, *c;
    puts("Sessions: DE.SES");
    mkdir(path("SPROJ"), 0777);
    mkdir(path("SPROJ/SRC"), 0777);
    write_file("SPROJ/project.ini", "[project]\nname = Session\n", -1);
    t[0] = 0;
    for (i = 1; i <= 60; i++) {
        snprintf(line, sizeof line, "row %d\n", i);
        strcat(t, line);
    }
    write_file("SPROJ/SRC/A.C", t, -1);
    write_file("SPROJ/SRC/B.C", t, -1);
    write_file("SPROJ/C.H", t, -1);
    fresh();
    scr_size(25, 80);
    session_find(path("SPROJ/SRC/A.C"));
    ed_open(path("SPROJ/SRC/A.C"), 10);
    ed_open(path("SPROJ/SRC/B.C"), 20);
    ed_open(path("SPROJ/C.H"), 30);
    keys(1, KM_CTRL | '\\');            /* split: both on C.H; the right one to A.C, line 45 */
    keys(2, KM_ALT | DK_F6, KM_ALT | '1');
    keys(1, KM_CTRL | 'G');
    type("45\n");
    keys(2, KM_ALT | DK_F6, KM_ALT | '2');   /* the left one to B.C */
    run();
    session_save();
    CHECK("DE.SES: each file from the project's folder, its place, the file in front, the split", ses_has("file = SRC/A.C\n")
          && ses_has("file = SRC/B.C\n") && ses_has("file = C.H\n") && ses_has("line = 20\n") && ses_has("current = 2\n")
          && ses_has("split = 1\n") && ses_has("active = 0\n") && ses_has("other = 1\n") && ses_has("other_line = 45\n"));
    fresh();
    session_find(NULL);                   /* (the test's folder has no project.ini: no session) */
    CHECK("no project, no session", session_load() == 0 && nfiles == 1);
    fresh();
    session_find(path("SPROJ/SRC/B.C"));
    CHECK("read back: three files, in order", session_load() == 3 && nfiles == 3 && strstr(files[0]->path, "A.C")
          && strstr(files[1]->path, "B.C") && strstr(files[2]->path, "C.H"));
    run();
    CHECK("...B.C in front at line 20, the others where they were", strstr(files[cur]->path, "B.C") && files[cur]->cy == 19
          && open_named("C.H")->cy == 29);
    CHECK("...and the split, the other view on A.C at line 45", split && active == 0 && view_other_buffer() == open_named("A.C")
          && view_other_place()->cy == 44 && strstr(row_text(1) + 40, "A.C") && strstr(row_text(1), "B.C"));

    /* a file gone, a place past the end */
    remove(path("SPROJ/SRC/A.C"));
    write_file("SPROJ/C.H", "short\n", -1);
    fresh();
    session_find(path("SPROJ/SRC/B.C"));
    i = session_load();
    run();
    CHECK("a file that is gone is left out, quietly; the split with it", i == 2 && nfiles == 2 && !split && !open_named("A.C"));
    c = open_named("C.H");
    CHECK("...a line past the end comes to the last line", c && c->cy == 0 && c->top == 0);
    write_file("SPROJ/SRC/A.C", t, -1);

    /* damaged */
    write_file("SPROJ/DE.SES", "file = SRC/A.C\nline = 3\n", -1);
    fresh();
    session_find(path("SPROJ/SRC/B.C"));
    CHECK("a DE.SES that does not start as one is ignored", session_load() == 0 && nfiles == 1);
    write_file("SPROJ/DE.SES", "# DE session\nfile = SRC/A.C\nline = banana\ncolumn = -7\ntop = 99999999999\nfile =\ncurrent = 9\n"
               "split = 1\nother = 7\n\x01\x02 = \x03\nfile = SRC/B.C\nline = 5\n", -1);
    fresh();
    session_find(path("SPROJ/SRC/B.C"));
    i = session_load();
    run();
    a = open_named("A.C");
    CHECK("...and nonsense inside one is brought into range or skipped", i == 2 && a && a->cy == 0 && a->cx == 0
          && a->top <= a->n - 1 && open_named("B.C")->cy == 4 && !split);

    /* the review's cases: a column for one line, then a shorter line; numbers at the ends of long */
    {
        static char big[3100];
        memset(big, 'x', 3000);
        strcpy(big + 3000, "\ny\n");
        write_file("SPROJ/LONG.C", big, -1);
        write_file("SPROJ/DE.SES", "# DE session\nfile = LONG.C\nline = 1\ncolumn = 2900\nline = 2\n"
                   "file = SRC/A.C\nline = -9223372036854775808\ncolumn = -2147483648\ntop = 9223372036854775807\n"
                   "split = 1\nother = 1\nother_line = 1\nother_column = 2999\nother_line = 2\n", -1);
        fresh();
        session_find(path("SPROJ/SRC/B.C"));
        i = session_load();
        c = open_named("LONG.C");
        a = open_named("A.C");
        CHECK("a column given for a long line, then a shorter line: the column fits the line it ends on",
              i == 2 && c && c->cy == 1 && c->cx <= c->ln[1].len && a && a->cy == 0 && a->cx == 0 && a->top >= 0 && a->top < a->n);
        CHECK("...and so for the other view", split && view_other_place()->cy == 1 && view_other_place()->cx <= 1);
        run();
        CHECK("...and it is drawn without reading past a line", ed_paint_check());
    }
    /* sixteen files in the session and one more named: it still opens */
    {
        char ses[4000], name[40];
        strcpy(ses, "# DE session\n");
        for (i = 0; i < MAXFILES; i++) {
            snprintf(name, sizeof name, "SPROJ/M%02d.C", i);
            write_file(name, "int m;\n", -1);
            snprintf(name, sizeof name, "file = M%02d.C\n", i);
            strcat(ses, name);
        }
        write_file("SPROJ/DE.SES", ses, -1);
        write_file("SPROJ/NAMED.C", "int named;\n", -1);
        fresh();
        session_start(path("SPROJ/NAMED.C"));
        CHECK("sixteen files in the session and a file named: one place kept for it", nfiles == MAXFILES - 1
              && ed_open(path("SPROJ/NAMED.C"), 0) == 0 && strstr(files[cur]->path, "NAMED.C"));
        fresh();
        session_start(NULL);
        session_find(path("SPROJ/SRC/B.C"));
        CHECK("...and with none named, all sixteen", session_load() == MAXFILES);
    }
    /* the case a file was opened with is the case it is saved with */
    write_file("SPROJ/Mixed.C", "int mixed;\n", -1);
    fresh();
    session_find(path("SPROJ/Mixed.C"));
    ed_open(path("SPROJ/Mixed.C"), 0);
    session_save();
    CHECK("a file's name is kept in the case it was opened with", ses_has("file = Mixed.C\n"));
    write_file("SPROJ/DE.SES", "# DE session\nfile = SRC/B.C\n", -1);

    /* started with a file named: the session's files too, then that one in front */
    ed_open(path("SPROJ/SRC/B.C"), 0);
    keys(1, DK_F6);
    run();
    session_save();
    fresh();
    session_start(path("SPROJ/C.H"));
    ed_open(path("SPROJ/C.H"), 1);
    CHECK("DE C.H in the project: the session's files, then C.H, in front", nfiles == 3 && strstr(files[cur]->path, "C.H"));
    opt_session = 0;
    fresh();
    session_start(path("SPROJ/SRC/B.C"));
    CHECK("Reopen files off: nothing reopened", nfiles == 1 && !files[0]->path[0]);
    opt_session = 1;
    fresh();
}

static void test_trim(void)
{
    puts("Trim line ends on save");
    fresh();
    write_file("TRIM.C", "a = 1;   \nb\t\t\n  \nkeep\n", -1);
    ed_open(path("TRIM.C"), 0);
    keys(1, DK_F2);
    run();
    CHECK("off (as it starts): spaces at line ends are kept", file_is("TRIM.C", "a = 1;   \nb\t\t\n  \nkeep\n", -1));
    opt_trim = 1;
    keys(1, KM_CTRL | DK_END);
    type("x");
    keys(1, DK_F2);
    run();
    CHECK("on: Save takes spaces and tabs off every line's end", file_is("TRIM.C", "a = 1;\nb\n\nkeepx\n", -1));
    CHECK("...and the cursor stays where it was", files[cur]->cy == 3 && files[cur]->cx == 5);
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...one Ctrl-Z puts them all back", text_is("a = 1;   \nb\t\t\n  \nkeepx"));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...and the next one takes back the typing", text_is("a = 1;   \nb\t\t\n  \nkeep"));
    keys(2, KM_ALT | 'O', DK_ESC);
    keys(1, KM_ALT | 'O');
    run();
    CHECK("Options says so", t_snapped && snap_has("[x] Trim line ends on save"));
    opt_trim = 0;
}

extern int t_wheel;
static int has_sel_t(void) { Buffer *b = files[cur]; return b->sel && (b->sy != b->cy || b->sx != b->cx); }

static void test_wheel(void)
{
    char t[2000], line[20];
    int i, top;
    puts("The mouse wheel");
    fresh();
    t[0] = 0;
    for (i = 1; i <= 100; i++) {
        snprintf(line, sizeof line, "w%d\n", i);
        strcat(t, line);
    }
    write_file("WHEEL.C", t, -1);
    ed_open(path("WHEEL.C"), 0);
    keys(1, KM_SHIFT | DK_DOWN);
    t_wheel = 1;
    for (i = 0; i < 10; i++)
        mouse_ev(M_WHEEL, 10, 20);
    run();
    CHECK("ten steps down: three lines a step; the cursor and the selection stay on their text, out of sight",
          files[cur]->top == 30 && files[cur]->cy == 1 && files[cur]->sel && strstr(row_text(2), "w31"));
    t_wheel = -1;
    mouse_ev(M_WHEEL, 10, 20);
    run();
    CHECK("...and up", files[cur]->top == 27 && files[cur]->cy == 1);
    keys(1, DK_DOWN);
    run();
    CHECK("...the next key that moves the cursor brings the view back to it", files[cur]->cy == 2 && files[cur]->top <= 2
          && !files[cur]->sel);
    keys(1, KM_CTRL | DK_HOME);
    run();
    keys(1, KM_CTRL | '\\');
    run();
    top = view_other_place()->top;
    t_wheel = 1;
    mouse_ev(M_WHEEL, 10, 60);
    run();
    CHECK("split: the wheel over the other view scrolls it, and it stays the other one", active == 0
          && view_other_place()->top == top + 3 && view_other_place()->cy == 0 && files[cur]->top == 0);
    for (i = 0; i < 9; i++)
        mouse_ev(M_WHEEL, 10, 60);
    run();
    mouse_ev(M_PRESS, 2 + 4, 60);        /* a press in the scrolled view: on its fifth row of text */
    mouse_ev(M_RELEASE, 2 + 4, 60);
    run();
    CHECK("...a press in it lands on the line under the pointer: the view isn't taken back to its old cursor first",
          active == 1 && files[cur]->top == 30 && files[cur]->cy == 34 && !has_sel_t());
    fresh();
    ed_open(path("WHEEL.C"), 0);
    run();
    {
        int th = SR - 3, c = SC - 1, r, at0 = -1, at1 = -1;
        for (r = 2; r < 2 + th - 1; r++)
            if ((scr[r * SC + c] & 0xFF) == CH_THUMB) at0 = r;
        t_wheel = 1;
        for (i = 0; i < 20; i++)
            mouse_ev(M_WHEEL, 10, 20);
        run();
        for (r = 2; r < 2 + th - 1; r++)
            if ((scr[r * SC + c] & 0xFF) == CH_THUMB) at1 = r;
        CHECK("the scroll bar's mark shows where the view is: the wheel moves it, with the cursor where it was",
              at0 >= 0 && at1 > at0 && files[cur]->cy == 0);
    }
    t_wheel = 1;
    fresh();
}

extern int t_size_fail, t_back_rows, t_back_cols;

static void test_size_failures(void)
{
    puts("A size change that fails, and a screen that comes back another size");
    fresh();
    scr_size(50, 132);
    write_file("SF.C", "int sf;\n", -1);
    ed_open(path("SF.C"), 0);
    keys(1, KM_CTRL | '\\');
    run();
    t_size_fail = 1;
    CHECK("a change that fails says so", scr_size(43, 132) != 0);
    CHECK("...and DE takes the size DOS is back at", SR == 25 && SC == 80 && t_rows == 25 && t_cols == 80);
    run();
    CHECK("...the two views laid out on it, drawn whole", split && scr_ch(1, 0) == CH_TLL && scr_ch(1, 79) == CH_TR
          && scr_ch(23, 79) == CH_BR && ed_paint_check());
    t_size_fail = 0;
    scr_size(50, 132);
    t_size_fail = 1;
    keys(2, KM_ALT | 'O', 'z');
    keys(2, DK_DOWN, DK_ENTER);
    run();
    CHECK("from the menu: the same, and a message", SR == 25 && SC == 80 && strstr(row_text(24), "can't be") && ed_paint_check());
    t_size_fail = 0;
    scr_size(25, 80);
    t_back_rows = 50;
    t_back_cols = 132;
    keys(1, KM_ALT | DK_F5);
    run();
    CHECK("Alt-F5, and the screen comes back 132 by 50: DE follows", SR == 50 && SC == 132 && scr_ch(48, 131) == CH_BR
          && ed_paint_check());
    t_back_rows = t_back_cols = 0;
    scr_size(25, 80);
    fresh();
}

/* ---- the mouse pointer, drawn by DE -------------------------------------------- */

#define T_MOVE 0x7FFF
extern int t_cells;

static void move_to(int row, int col)
{
    key(T_MOVE);
    key(row);
    key(col);
}

/* The pointer's look: the colours swapped, as the driver's text pointer. */
static unsigned short look(unsigned short cell) { return (unsigned short)((cell & 0x77FF) ^ 0x7700); }
static unsigned short scr_cell(int r, int c) { return scr[r * SC + c]; }
static unsigned short shown_cell(int r, int c) { return t_screen[r * t_cols + c]; }

static void test_pointer(void)
{
    int n;
    puts("The mouse pointer, drawn by DE");
    fresh();
    write_file("PTR.C", "int pointer;\nint here;\n", -1);
    ed_open(path("PTR.C"), 0);
    move_to(10, 20);
    keys(1, DK_RIGHT);
    run();
    CHECK("the pointer is drawn where the mouse is, in the driver's look", shown_cell(10, 20) == look(scr_cell(10, 20))
          && shown_cell(10, 20) != scr_cell(10, 20) && shown_cell(10, 21) == scr_cell(10, 21));
    n = t_cells;
    move_to(11, 25);
    run();
    CHECK("moving it writes two cells, not the screen: the old one is itself again", t_cells == n + 2
          && shown_cell(10, 20) == scr_cell(10, 20) && shown_cell(11, 25) == look(scr_cell(11, 25)));
    move_to(2, 6);
    type("xyz");
    run();
    CHECK("typing under the resting pointer: the cell is drawn new, with the pointer over it", shown_cell(2, 6) == look(scr_cell(2, 6))
          && (scr_cell(2, 6) & 0xFF) == 'x');
    CHECK("...and DE's own screen holds no pointer: no trail anywhere", shown_cell(11, 25) == scr_cell(11, 25));
    move_to(12, 40);
    keys(1, KM_CTRL | 'G');
    run();
    CHECK("over a dialog too", t_snapped && t_snap[12 * t_cols + 40] == look((unsigned short)(' ' | attr[A_DIALOG] << 8)));
    scr_size(60, 132);
    run();
    CHECK("a size change: no pointer until the mouse reports again", shown_cell(12, 40) == scr_cell(12, 40));
    move_to(59, 131);
    run();
    CHECK("...then on the last row and column", shown_cell(59, 131) == look(scr_cell(59, 131)));
    scr_size(25, 80);
    fresh();
}

/* ---- breakpoints and bookmarks ---------------------------------------------------- */

static char *read_all(const char *name)
{
    static char buf[4000];
    FILE *f = fopen(path(name), "rb");
    size_t n = 0;
    buf[0] = 0;
    if (f) {
        n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
    }
    buf[n] = 0;
    return buf;
}

static void test_marks(void)
{
    char t[2000], line[40];
    int i, g;
    Buffer *b;
    puts("Breakpoints and bookmarks");
    mkdir(path("MPROJ"), 0777);
    write_file("MPROJ/project.ini", "[project]\nname = Marks\nbuild_on = dos\nbuild = true\noutput = MAIN.EXE\ndebug = GDB MAIN.EXE\n", -1);
    t[0] = 0;
    for (i = 1; i <= 40; i++) {
        snprintf(line, sizeof line, "    step(%d);\n", i);
        strcat(t, line);
    }
    write_file("MPROJ/MAIN.C", t, -1);
    write_file("MPROJ/GAME.C", t, -1);
    write_file("MPROJ/MAIN.EXE", "MZ", -1);
    fresh();
    marks_clear(MK_BREAK);
    marks_clear(MK_BOOK);
    ed_open(path("MPROJ/MAIN.C"), 10);
    b = files[cur];
    keys(1, DK_F5);
    run();
    g = 4;                                   /* the gutter: three digits and the mark cell */
    CHECK("F5: a breakpoint on the line, a red square in the gutter's last column", marks_on(b, 9) == MK_BREAK
          && scr_ch(2 + 9 - b->top, g) == 0xFE && attr_at(2 + 9 - b->top, g) == attr[A_BREAK] && strstr(row_text(2 + 9 - b->top), "10"));
    keys(2, KM_CTRL | 'G', '1');
    type("5\n");
    keys(1, KM_CTRL | DK_F2);
    run();
    CHECK("Ctrl-F2: a bookmark, an arrow", marks_on(b, 14) == MK_BOOK && scr_ch(2 + 14 - b->top, g) == 0x10 && attr_at(2 + 14 - b->top, g) == attr[A_BOOKMARK]);
    keys(2, KM_CTRL | 'G', '1');
    type("0\n");
    keys(1, KM_CTRL | DK_F2);
    run();
    CHECK("both on one line: the arrow, in the breakpoint's colour", marks_on(b, 9) == (MK_BREAK | MK_BOOK)
          && scr_ch(2 + 9 - b->top, g) == 0x10 && attr_at(2 + 9 - b->top, g) == attr[A_BREAK]);
    keys(1, KM_CTRL | DK_HOME);
    type("// one\n// two\n");
    run();
    CHECK("two lines typed above: the marks go down with their lines", marks_on(b, 11) == (MK_BREAK | MK_BOOK)
          && marks_on(b, 16) == MK_BOOK && marks_on(b, 9) == 0 && !strcmp(b->ln[11].s, "    step(10);"));
    keys(3, KM_CTRL | DK_HOME, KM_SHIFT | DK_DOWN, KM_SHIFT | DK_DOWN);
    keys(1, DK_DEL);
    run();
    CHECK("...and back up when they are deleted", marks_on(b, 9) == (MK_BREAK | MK_BOOK) && marks_on(b, 14) == MK_BOOK);
    keys(1, KM_CTRL | DK_HOME);
    keys(1, KM_SHIFT | DK_F2);
    run();
    CHECK("Shift-F2: the next bookmark", b->cy == 9);
    keys(1, KM_SHIFT | DK_F2);
    keys(1, KM_SHIFT | DK_F2);
    run();
    CHECK("...and round to the first", b->cy == 9);
    keys(1, KM_ALT | DK_F2);
    run();
    CHECK("Alt-F2: the one before, round the end", b->cy == 14);
    /* a deleted line's mark lands on the line that is left */
    keys(2, KM_CTRL | 'G', '1');
    type("4\n");
    keys(2, KM_SHIFT | DK_DOWN, KM_SHIFT | DK_DOWN);
    keys(1, KM_CTRL | 'X');
    run();
    CHECK("cutting the line a bookmark is on takes the bookmark with it", marks_on(b, 13) == 0 && marks_count(MK_BOOK) == 1);
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...and undo brings it back, on its line", marks_on(b, 14) == MK_BOOK && marks_count(MK_BOOK) == 2);
    /* line numbers off: the gutter is just the mark cell */
    opt_numbers = 0;
    run();
    CHECK("line numbers off: the marks still show, in a one-column gutter", scr_ch(2 + 9 - b->top, 1) == 0x10);
    opt_numbers = 1;
    /* the lists */
    ed_open(path("MPROJ/GAME.C"), 30);
    keys(1, DK_F5);
    keys(2, KM_ALT | 'P', 't');
    run();
    CHECK("Project > Breakpoints lists them all, with Remove all first", t_snapped && snap_has("Remove all")
          && snap_has("MAIN.C") && snap_has("GAME.C") && snap_has("step(30)"));
    keys(2, KM_ALT | 'P', 't');
    keys(3, DK_DOWN, DK_DOWN, DK_ENTER);
    run();
    CHECK("...Enter goes to one", strstr(files[cur]->path, "GAME.C") && files[cur]->cy == 29);
    ed_open(path("MPROJ/MAIN.C"), 0);
    keys(2, KM_ALT | 'P', 't');
    keys(2, DK_DOWN, DK_DEL);
    run();
    CHECK("...Del takes one away", marks_count(MK_BREAK) == 1);
    keys(2, KM_ALT | 'S', 'l');
    run();
    CHECK("Search > Bookmarks lists them", t_snapped && snap_has("step(10)") && marks_count(MK_BOOK) == 2);
    /* the debugger */
    ed_open(path("MPROJ/MAIN.C"), 0);
    run();
    remove(path("MPROJ/DE.GDB"));
    t_last_exec[0] = 0;
    proj_debug();
    run();
    CHECK("Debug with breakpoints: GDB gets -x DE.GDB", !strcmp(t_last_exec, "GDB -x DE.GDB MAIN.EXE"));
    CHECK("...and DE.GDB says where to stop, then runs", strstr(read_all("MPROJ/DE.GDB"), "break GAME.C:30\n") && !strstr(read_all("MPROJ/DE.GDB"), "MAIN.C")
          && strstr(read_all("MPROJ/DE.GDB"), "\nrun\n") && read_all("MPROJ/DE.GDB")[0] == '#');
    keys(2, KM_ALT | 'P', 't');
    keys(1, DK_ENTER);                       /* Remove all */
    run();
    CHECK("Remove all", marks_count(MK_BREAK) == 0);
    proj_debug();
    run();
    CHECK("no breakpoints: Debug as before, and no DE.GDB left", !strcmp(t_last_exec, "GDB MAIN.EXE")
          && access(path("MPROJ/DE.GDB"), F_OK) != 0);
    CHECK("7 (0.10.2): GDB starts under a line saying its text is hard to read if the program stops in graphics",
          strstr(t_exec_said, "GDB") && strstr(t_exec_said, "graphics"));
    write_file("MPROJ/project.ini", "[project]\nname = Marks\nbuild_on = dos\nbuild = true\noutput = MAIN.EXE\ndebug = WD MAIN.EXE\n", -1);
    keys(1, DK_F5);
    run();
    proj_debug();
    run();
    CHECK("another debugger: the command as it is, and DE says breakpoints are GDB's", !strcmp(t_last_exec, "WD MAIN.EXE")
          && strstr(row_text(24), "GDB"));
    CHECK("...and no line about GDB above it", t_exec_said[0] == 0);
    /* the session keeps them, closed files too */
    session_find(path("MPROJ/MAIN.C"));
    keys(1, KM_CTRL | 'W');
    run();
    session_save();
    {
        char *ses = read_all("MPROJ/DE.SES");
        CHECK("DE.SES keeps breakpoints and bookmarks, a closed file's too", strstr(ses, "breakpoint = MAIN.C:16\n")
              && strstr(ses, "bookmark = MAIN.C:10\n") && strstr(ses, "bookmark = MAIN.C:15\n"));
    }
    fresh();
    marks_clear(MK_BREAK);
    marks_clear(MK_BOOK);
    session_find(path("MPROJ/MAIN.C"));
    session_load();
    ed_open(path("MPROJ/MAIN.C"), 0);
    CHECK("...and gives them back", marks_on(files[cur], 15) == MK_BREAK && marks_on(files[cur], 9) == MK_BOOK
          && marks_count(MK_BOOK) == 2 && marks_count(MK_BREAK) == 1);
    marks_clear(MK_BREAK);
    marks_clear(MK_BOOK);
    fresh();
}

/* ---- the word's other uses, the column guide, tabs and spaces ------------------- */


static int marked(int r, int c) { return (attr_at(r, c) & 0xF0) == (attr[A_USES] & 0xF0); }

static void test_uses_and_guide(void)
{
    static char longl[200];
    int r, c, i, tx;
    puts("The word's other uses; the column guide; tabs and spaces");
    fresh();
    opt_uses = 1;
    write_file("USES.C", "int count = 0;\nvoid add(int n)\n{\n    count += n;   /* count */\n    printf(\"count\");\n    recount(n);\n}\n", -1);
    ed_open(path("USES.C"), 4);
    files[cur]->cx = 6;                      /* in count, line 4 */
    run();
    r = 2;
    CHECK("the cursor on count: count's uses in code are marked, keeping their colours", marked(r, col_of(r, "count"))
          && marked(r, col_of(r, "count") + 4) && marked(r + 3, col_of(r + 3, "count"))
          && (attr_at(r, col_of(r, "count")) & 0x0F) == (attr[A_TEXT] & 0x0F));
    CHECK("...not in a comment or a string, nor inside another word", !marked(r + 3, col_of(r + 3, "count */"))
          && !marked(r + 4, col_of(r + 4, "count\"")) && !marked(r + 5, col_of(r + 5, "count")));
    CHECK("...and nothing else is", !marked(r, col_of(r, "int")) && !marked(r + 3, col_of(r + 3, "n;")));
    CHECK("...drawn the same with no row cache", ed_paint_check());
    files[cur]->cy = 1;
    files[cur]->cx = 1;                      /* on int: a type */
    run();
    CHECK("on a keyword or type: nothing marked", !marked(r, col_of(r, "count")) && ed_paint_check());
    files[cur]->cy = 3;
    files[cur]->cx = 13;                     /* on n: one letter */
    run();
    CHECK("on a one-letter name: nothing", !marked(r + 1, col_of(r + 1, "n)")));
    files[cur]->cy = 3;
    files[cur]->cx = 23;                     /* in the comment's count */
    run();
    CHECK("in a comment: nothing", !marked(r, col_of(r, "count")));
    files[cur]->cy = 3;
    files[cur]->cx = 6;
    opt_uses = 0;
    run();
    CHECK("Options: off, nothing", !marked(r, col_of(r, "count")) && ed_paint_check());
    opt_uses = 1;

    /* the guide */
    scr_size(43, 132);
    memset(longl, 'x', 100);
    strcpy(longl + 100, "\nshort\n\tb  \n");
    write_file("GUIDE.C", longl, -1);
    ed_open(path("GUIDE.C"), 0);
    opt_guide = 80;
    run();
    tx = 1 + 4;
    CHECK("guide at 80: a bar where the line is shorter", scr_ch(3, tx + 79) == 0xB3 && attr_at(3, tx + 79) == attr[A_GUIDE]);
    CHECK("...the mark's background where it is longer, the text kept", scr_ch(2, tx + 79) == 'x' && marked(2, tx + 79)
          && !marked(2, tx + 78));
    CHECK("...and past the end of the file", scr_ch(10, tx + 79) == 0xB3);
    files[cur]->left = 10;
    run();
    CHECK("scrolled 10 columns: the guide moves with the text", scr_ch(3, tx + 69) == 0xB3 && ed_paint_check());
    files[cur]->left = 0;
    keys(1, KM_CTRL | '\\');
    opt_guide = 40;
    run();
    c = 66 + 1 + 4;
    CHECK("in both views of a split (at 40, which they both reach)", scr_ch(3, c + 39) == 0xB3 && scr_ch(3, tx + 39) == 0xB3
          && ed_paint_check());
    opt_guide = 80;
    keys(1, KM_CTRL | '\\');
    run();
    opt_guide = 0;
    run();
    CHECK("off: no bar", scr_ch(3, tx + 79) != 0xB3);
    /* tabs and spaces */
    opt_ws = 1;
    run();
    CHECK("tabs and line-end spaces shown: an arrow, and dots", scr_ch(4, tx) == 0x1A && scr_ch(4, tx + 9) == 0xFA
          && scr_ch(4, tx + 10) == 0xFA && scr_ch(4, tx + 8) == 'b' && attr_at(4, tx) == ((attr[A_GUIDE] & 0x0F) | (attr[A_TEXT] & 0xF0)));
    CHECK("...the same with no row cache", ed_paint_check());
    opt_ws = 0;
    run();
    CHECK("...and gone when off", scr_ch(4, tx) == ' ' && scr_ch(4, tx + 9) == ' ');
    i = 0;
    (void)i;
    scr_size(25, 80);
    fresh();
}

/* ---- DOSDEV_SCREEN ------------------------------------------------------------------- */

static void test_dosdev_screen(void)
{
    static const char *const bad[] = { "132x43x", "abc", "99999x99999", "-5x10", "132x", "x43", " 132x43", "132x43 ", "0x0", "", 0 };
    FILE *f;
    int i, ok = 1;
    puts("DOSDEV_SCREEN: DOSDev's screen size");
    fresh();
    scr_size(25, 80);
    opt_rows = opt_cols = 0;
    setenv("DOSDEV_SCREEN", "132x43", 1);
    scr_default();
    CHECK("no size of DE's own: DOSDev's is used", SR == 43 && SC == 132 && opt_cols == 0);
    scr_size(25, 80);
    f = fopen(cfg_path, "w");
    fputs("screen=80x50\n", f);
    fclose(f);
    config_load();
    scr_default();
    CHECK("DE.CFG's own size wins", SR == 50 && SC == 80 && opt_cols == 80);
    remove(cfg_path);
    opt_rows = opt_cols = 0;
    scr_size(25, 80);
    setenv("DOSDEV_SCREEN", "100x40", 1);
    scr_default();
    CHECK("a size the display does not offer: DOS's stays", SR == 25 && SC == 80);
    for (i = 0; bad[i]; i++) {
        setenv("DOSDEV_SCREEN", bad[i], 1);
        scr_default();
        if (SR != 25 || SC != 80) {
            printf("        [%s] was taken\n", bad[i]);
            ok = 0;
            scr_size(25, 80);
        }
    }
    CHECK("values that are not COLSxROWS are passed over, silently", ok && !strstr(row_text(24), "can't"));
    setenv("DOSDEV_SCREEN", "132x50", 1);
    keys(2, KM_ALT | 'O', 'z');
    run();
    CHECK("Options > Screen size starts with DOSDev's setting", t_snapped && snap_has("DOSDev's setting (132x50)"));
    scr_size(43, 80);
    opt_rows = 43;
    opt_cols = 80;
    keys(2, KM_ALT | 'O', 'z');
    keys(2, KM_CTRL | DK_HOME, DK_ENTER);
    run();
    CHECK("...which forgets DE's own and takes DOSDev's", opt_cols == 0 && SR == 50 && SC == 132);
    unsetenv("DOSDEV_SCREEN");
    keys(2, KM_ALT | 'O', 'z');
    run();
    CHECK("with no DOSDEV_SCREEN it is DOS's own size", t_snapped && snap_has("DOS's own size (80x25)"));
    keys(2, KM_ALT | 'O', 'z');
    keys(2, KM_CTRL | DK_HOME, DK_ENTER);
    run();
    CHECK("...and goes back to it", opt_cols == 0 && SR == 25 && SC == 80);
    fresh();
}

/* ---- a mark stays with its line's text ------------------------------------------------ */

static Buffer *mark_setup(void)
{
    char t[2000], line[40];
    int i;
    t[0] = 0;
    for (i = 1; i <= 20; i++) {
        snprintf(line, sizeof line, "    step(%d);\n", i);
        strcat(t, line);
    }
    write_file("MF.C", t, -1);
    fresh();
    marks_clear(MK_BREAK);
    marks_clear(MK_BOOK);
    ed_open(path("MF.C"), 0);
    run();
    return files[cur];
}

static void go_line(int line)
{
    char s[12];
    key(KM_CTRL | 'G');
    snprintf(s, sizeof s, "%d\n", line);
    type(s);
}

/* The only marks of b are on these lines, with these kinds, and each such
 * line holds step(N) for the N given (0: any). */
static int marks_are(Buffer *b, int n, ...)
{
    va_list ap;
    int i, ok = 1, total = 0, l;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        int line = va_arg(ap, int), kind = va_arg(ap, int), step = va_arg(ap, int);
        char want[20];
        snprintf(want, sizeof want, "step(%d);", step);
        if (marks_on(b, line) != kind || (step && (line >= b->n || !strstr(b->ln[line].s, want))))
            ok = 0;
    }
    va_end(ap);
    for (l = 0; l < b->n + 5; l++)
        if (marks_on(b, l))
            total++;
    if (total != n)
        ok = 0;
    if (!ok) {
        printf("        marks now:");
        for (l = 0; l < b->n + 5; l++)
            if (marks_on(b, l))
                printf(" %d:%d[%s]", l, marks_on(b, l), l < b->n ? b->ln[l].s : "past the end");
        printf("\n");
    }
    return ok;
}

static void test_marks_follow(void)
{
    Buffer *b;
    puts("A mark stays with its line's text, through undo and redo");
    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    keys(1, KM_ALT | DK_UP);
    run();
    CHECK("Alt-Up: the breakpoint goes up with its line", marks_are(b, 1, 8, MK_BREAK, 10));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo: back down with it", marks_are(b, 1, 9, MK_BREAK, 10));
    keys(1, KM_CTRL | 'Y');
    run();
    CHECK("...redo: up again", marks_are(b, 1, 8, MK_BREAK, 10));

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    go_line(11);
    keys(1, KM_CTRL | DK_F2);
    go_line(10);
    keys(1, KM_ALT | DK_DOWN);
    run();
    CHECK("Alt-Down: the line and its neighbour change places, each with its own mark",
          marks_are(b, 2, 10, MK_BREAK, 10, 9, MK_BOOK, 11));

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    keys(1, KM_CTRL | 'K');
    run();
    CHECK("Ctrl-K: the breakpoint goes with its line, onto no other statement", marks_are(b, 0));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo: back on step(10)", marks_are(b, 1, 9, MK_BREAK, 10));
    keys(1, KM_CTRL | 'Y');
    run();
    CHECK("...redo: gone again", marks_are(b, 0));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo again: back again", marks_are(b, 1, 9, MK_BREAK, 10));

    b = mark_setup();
    go_line(20);
    keys(1, DK_F5);
    keys(1, KM_CTRL | 'K');
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("the last line cut and put back: its mark too", marks_are(b, 1, 19, MK_BREAK, 20));

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    go_line(9);
    keys(2, DK_END, DK_DEL);
    run();
    CHECK("Del at the end of line 9 joins 10 to it: 10's breakpoint is not on 9", marks_are(b, 0));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo: back on step(10)", marks_are(b, 1, 9, MK_BREAK, 10));

    b = mark_setup();
    go_line(9);
    keys(1, DK_F5);
    go_line(10);
    keys(1, DK_F5);
    go_line(9);
    keys(2, DK_END, DK_DEL);
    run();
    CHECK("joining two lines with breakpoints: the joined line keeps the upper one's", marks_are(b, 1, 8, MK_BREAK, 9));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo: both, each on its own line", marks_are(b, 2, 8, MK_BREAK, 9, 9, MK_BREAK, 10));

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    keys(2, DK_HOME, DK_BACKSPACE);          /* (the cursor was where the text starts: Home, column 0) */
    run();
    CHECK("Backspace at column 0 of line 10: its breakpoint does not move onto 9", marks_are(b, 0));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo", marks_are(b, 1, 9, MK_BREAK, 10));

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    keys(1, DK_ENTER);                       /* (the cursor is where the text starts, after the indent) */
    run();
    CHECK("Enter before the statement (after the indent): the mark goes down with the statement", marks_are(b, 1, 10, MK_BREAK, 10));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo", marks_are(b, 1, 9, MK_BREAK, 10));

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    keys(1, KM_CTRL | 'D');
    run();
    CHECK("Ctrl-D: the copy has no mark", marks_are(b, 1, 9, MK_BREAK, 10) && marks_on(b, 10) == 0);

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    go_line(9);
    keys(2, KM_SHIFT | DK_DOWN, KM_SHIFT | DK_DOWN);
    keys(1, KM_CTRL | 'X');
    run();
    CHECK("lines 9 and 10 cut: 10's breakpoint is not left on 11", marks_are(b, 0));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undo", marks_are(b, 1, 9, MK_BREAK, 10));

    b = mark_setup();
    go_line(12);
    keys(1, DK_F5);
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'R');
    type("    step(5);\n\n");
    key('A');
    run();
    CHECK("Replace All that takes a line apart above: the mark stays on step(12)", marks_are(b, 1, 11, MK_BREAK, 12));

    b = mark_setup();
    go_line(10);
    keys(1, DK_F5);
    keys(1, KM_CTRL | '\\');
    keys(1, KM_ALT | DK_F6);
    go_line(5);
    keys(1, KM_CTRL | 'K');
    keys(1, KM_ALT | DK_F6);
    run();
    CHECK("the same file in two views: a line cut in one moves the mark for both", marks_are(b, 1, 8, MK_BREAK, 10)
          && marks_on(files[cur], 8) == MK_BREAK);
    keys(1, KM_CTRL | '\\');
    run();

    /* reload, reopen, the session, save as */
    b = mark_setup();
    go_line(18);
    keys(1, KM_CTRL | DK_F2);
    run();
    write_file("MF.C", "a\nb\n", -1);
    set_mtime("MF.C", 1000);
    ed_check_disk();
    run();
    CHECK("a reload makes the file shorter: a mark past its end is dropped", marks_count(MK_BOOK) == 0);
    write_file("MF.C", "a\nb\nc\n", -1);
    mkdir(path("MFP"), 0777);
    write_file("MFP/project.ini", "[project]\nname = M\n", -1);
    write_file("MFP/A.C", "a\nb\n", -1);
    write_file("MFP/DE.SES", "# DE session\nfile = A.C\nbookmark = A.C:999999999\nbreakpoint = A.C\nbreakpoint = :5\n"
               "bookmark = A.C:-3\nbreakpoint = A.C:2x\nbreakpoint = A.C:2\n", -1);
    fresh();
    marks_clear(MK_BREAK);
    marks_clear(MK_BOOK);
    session_find(path("MFP/A.C"));
    session_load();
    CHECK("a session's marks: past the end, without a line, 2x: none of them; A.C:2 kept", marks_count(MK_BOOK) == 0
          && marks_count(MK_BREAK) == 1 && marks_on(files[cur], 1) == MK_BREAK);
    keys(2, KM_ALT | 'P', 't');
    run();
    CHECK("...and the list does not call the open file not open", t_snapped && !snap_has("not open") && snap_has("A.C"));
    /* save as onto a name that has marks stored */
    write_file("MFP/B.C", "x\ny\n", -1);
    ed_open(path("MFP/B.C"), 2);
    keys(1, DK_F5);
    keys(1, KM_CTRL | 'W');
    run();                                   /* B.C closed: its breakpoint kept, by name */
    keys(2, KM_ALT | 'F', 'a');
    type(path("MFP/B.C"));
    keys(2, DK_ENTER, 'y');
    run();
    CHECK("Save as onto a name with a breakpoint kept: one breakpoint per line, never two", marks_count(MK_BREAK) == 1
          && marks_on(files[cur], 1) == MK_BREAK);
    keys(2, KM_CTRL | 'G', '2');
    keys(1, DK_ENTER);
    keys(1, DK_F5);
    run();
    CHECK("...and F5 takes away what it shows", marks_on(files[cur], 1) == 0);
    marks_clear(MK_BREAK);
    marks_clear(MK_BOOK);
    fresh();
}

/* ---- DE.GDB: whose, which breakpoints, where -x goes -------------------------------------- */

static int count_of(const char *s, const char *w)
{
    int n = 0;
    while ((s = strstr(s, w)) != NULL) {
        n++;
        s++;
    }
    return n;
}

static void debug_with(const char *debug)
{
    char ini[400];
    snprintf(ini, sizeof ini, "[project]\nname = A\nbuild_on = dos\nbuild = true\noutput = MAIN.EXE\ndebug = %s\n", debug);
    write_file("GP1/project.ini", ini, -1);
    t_last_exec[0] = 0;
    proj_debug();
    run();
}

static void test_gdb_file(void)
{
    char *g;
    puts("DE.GDB: the project's breakpoints, and the user's own files");
    mkdir(path("GP1"), 0777);
    mkdir(path("GP1/SUB"), 0777);
    mkdir(path("GP1/A"), 0777);
    mkdir(path("GP1/B"), 0777);
    mkdir(path("GP2"), 0777);
    write_file("GP1/MAIN.C", "int main(void)\n{\n  return 0;\n}\n", -1);
    write_file("GP1/SUB/UTIL.C", "a\nb\nc\n", -1);
    write_file("GP1/A/TWICE.C", "a\nb\nc\n", -1);
    write_file("GP1/B/TWICE.C", "a\nb\nc\n", -1);
    write_file("GP2/MAIN.C", "x\ny\nz\n", -1);
    write_file("GP1/MAIN.EXE", "MZ", -1);
    remove(path("GP1/DE.GDB"));
    remove(path("GP1/DE-BP.GDB"));
    fresh();
    marks_clear(MK_BREAK);
    marks_clear(MK_BOOK);
    ed_new();
    keys(1, DK_F5);                          /* an untitled file's breakpoint */
    run();
    ed_open(path("GP1/MAIN.C"), 0);          /* (Debug works on the project of the file in front) */
    debug_with("GDB MAIN.EXE");
    CHECK("only an untitled file's breakpoint: GDB as it is, no DE.GDB holding just run", !strcmp(t_last_exec, "GDB MAIN.EXE")
          && access(path("GP1/DE.GDB"), F_OK) != 0);
    ed_open(path("GP2/MAIN.C"), 3);
    keys(1, DK_F5);
    run();
    ed_open(path("GP1/SUB/UTIL.C"), 2);
    keys(1, DK_F5);
    run();
    ed_open(path("GP1/A/TWICE.C"), 2);
    keys(1, DK_F5);
    run();
    ed_open(path("GP1/B/TWICE.C"), 3);
    keys(1, DK_F5);
    run();
    ed_open(path("GP1/MAIN.C"), 3);
    keys(1, DK_F5);
    run();
    debug_with("GDB MAIN.EXE");
    g = read_all("GP1/DE.GDB");
    CHECK("files in folders of the project: their paths from it, / between", strstr(g, "break SUB/UTIL.C:2\n")
          && strstr(g, "break MAIN.C:3\n") && strstr(g, "break A/TWICE.C:2\n") && strstr(g, "break B/TWICE.C:3\n"));
    CHECK("...another project's breakpoint is not in it", count_of(g, "MAIN.C:3") == 1 && !strstr(g, "GP2")
          && strstr(row_text(24), "1 breakpoint"));
    write_file("GP1/DE.GDB", "# my own gdb setup\nset args foo\n", -1);
    debug_with("GDB MAIN.EXE");
    CHECK("a DE.GDB of the user's own is left as it is: DE writes DE-BP.GDB", !strcmp(read_all("GP1/DE.GDB"), "# my own gdb setup\nset args foo\n")
          && strstr(read_all("GP1/DE-BP.GDB"), "break MAIN.C:3") && !strcmp(t_last_exec, "GDB -x DE-BP.GDB MAIN.EXE"));
    remove(path("GP1/DE.GDB"));
    debug_with("C:\\DJGPP\\BIN\\GDB.EXE --nx -x MINE.GDB --args MAIN.EXE one two");
    CHECK("the user's -x first, DE's before --args", !strcmp(t_last_exec, "C:\\DJGPP\\BIN\\GDB.EXE --nx -x MINE.GDB -x DE.GDB --args MAIN.EXE one two"));
    CHECK("...and the DE-BP.GDB of before is gone, DE's own", access(path("GP1/DE-BP.GDB"), F_OK) != 0);
    debug_with("\"GDB\" MAIN.EXE");
    CHECK("\"GDB\" in quotes is GDB", !strcmp(t_last_exec, "\"GDB\" -x DE.GDB MAIN.EXE"));
    debug_with("gdb -ex \"set listsize 5\" --command=MORE.GDB MAIN.EXE");
    CHECK("-ex and its words, --command=FILE: DE's -x after them, before the program",
          !strcmp(t_last_exec, "gdb -ex \"set listsize 5\" --command=MORE.GDB -x DE.GDB MAIN.EXE"));
    debug_with("WD MAIN.EXE");
    CHECK("not GDB: as it is (DE said once, earlier in this run, that breakpoints are GDB's)", !strcmp(t_last_exec, "WD MAIN.EXE"));
    /* DE.SES: this project's marks only, from its folder */
    session_find(path("GP1/MAIN.C"));
    session_save();
    g = read_all("GP1/DE.SES");
    CHECK("DE.SES keeps this project's breakpoints, from its folder, and not another's", strstr(g, "breakpoint = SUB/UTIL.C:2\n")
          && strstr(g, "breakpoint = MAIN.C:3\n") && !strstr(g, "GP2/MAIN.C:"));
    marks_clear(MK_BREAK);
    fresh();
}

static void test_review_touches(void)
{
    static char longl[200];
    int r = 2, tx = 5;
    puts("The word's uses: the cache, case; the guide over a selection; the size list");
    fresh();
    opt_uses = 1;
    write_file("H.C", "int ab;\nint bC;\nvoid f(void)\n{\n    ab = bC;\n}\n", -1);
    ed_open(path("H.C"), 5);
    files[cur]->cx = 4;
    run();
    CHECK("two words with one hash: on ab, ab marked and not bC", marked(r, col_of(r, "ab")) && !marked(r + 1, col_of(r + 1, "bC")));
    files[cur]->cx = 9;
    run();
    CHECK("...then on bC: bC and not ab, the cache drawing both right", !marked(r, col_of(r, "ab")) && marked(r + 1, col_of(r + 1, "bC"))
          && ed_paint_check());
    write_file("CASE.PAS", "var Count: integer;\nbegin\n  count := 1; COUNT := 2\nend.\n", -1);
    ed_open(path("CASE.PAS"), 1);
    files[cur]->cx = 5;
    run();
    CHECK("Pascal: Count, count and COUNT are one name", marked(r, col_of(r, "Count")) && marked(r + 2, col_of(r + 2, "count"))
          && marked(r + 2, col_of(r + 2, "COUNT")));
    opt_uses = 0;
    /* the guide over a selection and a bracket's match */
    memset(longl, 'x', 100);
    longl[79] = '(';
    longl[85] = ')';
    strcpy(longl + 100, "\n");
    write_file("GSEL.C", longl, -1);
    scr_size(43, 132);
    ed_open(path("GSEL.C"), 0);
    opt_guide = 80;
    keys(2, DK_HOME, KM_SHIFT | DK_END);
    run();
    CHECK("the guide does not change a selection's colour", attr_at(r, tx + 79) == attr[A_SELECT]);
    keys(1, DK_HOME);
    run();
    files[cur]->cx = 79;
    run();
    CHECK("...nor a matched bracket's", attr_at(r, tx + 79) == attr[A_MATCH] && scr_ch(r, tx + 79) == '(');
    opt_guide = 0;
    scr_size(25, 80);
    /* the size list's first line: what will really be used */
    setenv("DOSDEV_SCREEN", "100x40", 1);
    keys(2, KM_ALT | 'O', 'z');
    run();
    CHECK("DOSDev asks for a size this display lacks: the list's first line is DOS's own size", t_snapped
          && snap_has("DOS's own size (80x25)") && !snap_has("DOSDev's setting"));
    unsetenv("DOSDEV_SCREEN");
    fresh();
}

static void test_check_switch(void)
{
    FILE *f;
    char line[80];
    int r, quiet;
    puts("DE /CHECK");
    remove(path("CHECK.OUT"));
    CHECK("/CHECK FILE returns 0", de_check(path("CHECK.OUT")) == 0);
    line[0] = 0;
    f = fopen(path("CHECK.OUT"), "rb");
    if (f) {
        size_t k = fread(line, 1, sizeof line - 1, f);
        line[k] = 0;
        fclose(f);
    }
    CHECK("...and writes the line", !strcmp(line, "DE 0.14.6 ok\n"));
    fflush(stderr);
    quiet = dup(2);
    freopen("/dev/null", "w", stderr);
    r = de_check(path("NODIR/X.OUT"));
    fflush(stderr);
    dup2(quiet, 2);
    close(quiet);
    CHECK("...into a folder that is not there: 1, with no file", r == 1);
}

/* 0.10: two ways out. DOSDev sets DOSDEV_BACK=1 when it starts DE itself;
 * then Alt-X goes back to DOSDev (exit code 100) and File > Exit to DOS
 * leaves the DOS prompt (0). Without it, one Exit (0), as before. */
static void test_two_exits(void)
{
    puts("Two ways out: DOSDev's and DOS's");
    unsetenv("DOSDEV_BACK");
    fresh();
    keys(1, KM_ALT | 'F');
    run();
    CHECK("without DOSDEV_BACK: File has Exit", t_snapped && snap_has("Exit") && !snap_has("Exit to DOS") && !snap_has("DOSDev"));
    keys(1, KM_ALT | 'X');
    run();
    CHECK("...Alt-X ends DE with exit code 0", !running && exit_code == 0);
    running = 1;
    setenv("DOSDEV_BACK", "1", 1);
    fresh();
    keys(1, KM_ALT | 'F');
    run();
    CHECK("with DOSDEV_BACK=1: File has Exit to DOSDev and Exit to DOS", t_snapped && snap_has("Exit to DOSDev") && snap_has("Exit to DOS "));
    CHECK("...Alt-X is Exit to DOSDev's key", t_snapped && strstr(snap_row(11), "Exit to DOSDev") && strstr(snap_row(11), "Alt-X"));
    keys(1, KM_ALT | 'X');
    run();
    CHECK("...Alt-X ends DE with exit code 100: DOSDev's IF ERRORLEVEL 100 EXIT", !running && exit_code == 100);
    running = 1;
    exit_code = 0;
    fresh();
    keys(2, KM_ALT | 'F', 'd');
    run();
    CHECK("...File > Exit to DOS ends with 0: the DOS prompt stays", !running && exit_code == 0);
    running = 1;
    fresh();
    type("changed");
    keys(2, KM_ALT | 'X', DK_ESC);
    run();
    CHECK("...with changes not saved, Alt-X asks first; Esc stays in DE", running && nfiles == 1);
    keys(3, KM_ALT | 'F', 'd', 'n');
    run();
    CHECK("...and so does Exit to DOS; No leaves without saving", !running && exit_code == 0);
    running = 1;
    setenv("DOSDEV_BACK", "0", 1);
    fresh();
    keys(1, KM_ALT | 'F');
    run();
    CHECK("DOSDEV_BACK=0 is as if not set", t_snapped && !snap_has("DOSDev"));
    keys(1, KM_ALT | 'X');
    run();
    CHECK("...exit code 0", !running && exit_code == 0);
    running = 1;
    unsetenv("DOSDEV_BACK");
    CHECK("/CHECK still returns 0", de_check(path("CHECK2.OUT")) == 0);
}

/* 0.10: Replace goes round the end from the cursor, as Find does; Find and
 * Replace have Whole words (Alt-W in the box), kept for the session. */
static void test_replace_round_and_words(void)
{
    puts("Replace goes round; whole words");
    fresh();
    ed_open(path("RW.C"), 0);
    type("word = 1;\nwords = word;\nx = 2;\nword++;");
    run();
    keys(2, KM_CTRL | DK_HOME, DK_DOWN);
    keys(1, DK_DOWN);                  /* the cursor on line 3: one use after it, two before */
    keys(1, KM_CTRL | 'R');
    type("word\nw\nA");
    run();
    CHECK("Replace from line 3 goes round to the top: every one replaced", text_is("w = 1;\nws = w;\nx = 2;\nw++;"));
    CHECK("...and says how many, and that it went round", strstr(row_text(24), "4 replaced") && strstr(row_text(24), "top"));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...one Ctrl-Z takes them all back", text_is("word = 1;\nwords = word;\nx = 2;\nword++;"));
    keys(1, KM_CTRL | 'R');
    run();
    CHECK("the Replace box offers Whole words", t_snapped && snap_has("Whole words"));
    keys(1, KM_CTRL | 'R');
    type("word");
    keys(1, KM_ALT | 'W');
    type("\nw\nA");
    run();
    CHECK("Whole words (Alt-W): words stays words", text_is("w = 1;\nwords = w;\nx = 2;\nw++;"));
    CHECK("...3 replaced", strstr(row_text(24), "3 replaced") != NULL);
    keys(1, KM_CTRL | 'R');
    run();
    CHECK("...and it is still on, for the session", t_snapped && snap_has("[x] Whole words"));
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'F');
    type("w\n");
    run();
    CHECK("Find with whole words on: 'w' is not found inside 'words'", files[cur]->cy == 0 && files[cur]->sx == 0);
    keys(1, DK_F3);
    run();
    CHECK("...F3: the next whole w, on line 2 after words", files[cur]->cy == 1 && files[cur]->sx == 8);
    keys(1, KM_CTRL | 'F');
    keys(1, KM_ALT | 'W');
    type("\n");
    run();
    keys(2, KM_CTRL | DK_HOME, KM_CTRL | 'F');
    type("w\n");
    keys(1, DK_F3);
    run();
    CHECK("...then w is found inside words", files[cur]->cy == 1 && files[cur]->sx == 0);
    keys(2, KM_CTRL | DK_END, KM_CTRL | 'R');
    type("zz\nq\n");
    run();
    CHECK("nothing to replace: Not found", strstr(row_text(24), "Not found") != NULL);
    fresh();
    type("ab ab ab");
    keys(2, DK_HOME, DK_RIGHT);
    keys(2, DK_RIGHT, DK_RIGHT);       /* the cursor after the first "ab " */
    keys(1, KM_CTRL | 'R');
    type("ab\nabab\nA");
    run();
    CHECK("a replacement that holds the text: each once, round to the start, no loop", text_is("abab abab abab"));
}

/* 0.10: DOSDev opens an error at its line and column, and DE shows the
 * message: DE +LINE:COL FILE /LOG:BUILD.LOG. The old forms still work. */
static void test_command_line(void)
{
    char *a[6];
    int gut;
    puts("The command line: +LINE:COL and /LOG:");
    fresh();
    write_file("CL.C", "int main(void)\n{\n    int x = 1\n    return x;\n}\n", -1);
    write_file("BUILD.LOG", "make: Entering\nCL.C: In function 'main':\nCL.C:3:14: error: expected ',' or ';' before 'return'\n", -1);
    a[0] = "DE";
    a[1] = "+3:14";
    a[2] = path("CL.C");
    a[3] = "/LOG:";
    a[4] = NULL;
    {
        static char opt[700];
        snprintf(opt, sizeof opt, "/LOG:%s", path("BUILD.LOG"));
        a[3] = opt;
    }
    ed_message(0, "%s", "");           /* (as at DE's start: nothing said yet) */
    ed_open_args(4, a);
    run();
    CHECK("DE +3:14 FILE: line 3, column 14", nfiles == 1 && files[cur]->cy == 2 && files[cur]->cx == 13);
    CHECK("/LOG:BUILD.LOG: the build's message is shown on the status line", strstr(row_text(24), "expected ',' or ';'") != NULL);
    gut = 2 + files[cur]->cy - files[cur]->top;
    CHECK("...and the line is marked in the gutter as an error", gut >= 0 && attr_at(gut, 1) == attr[A_MARKERR]);
    CHECK("...and F7's messages are the log's", msgs_count(M_ERROR) == 1);
    fresh();
    a[1] = path("CL.C");
    a[2] = "+4";
    ed_open_args(3, a);
    CHECK("the old FILE +LINE still works", files[cur]->cy == 3);
    fresh();
    a[1] = "+2";
    a[2] = path("CL.C");
    ed_open_args(3, a);
    CHECK("...and +LINE FILE", files[cur]->cy == 1);
    fresh();
    a[1] = path("CL.C");
    a[2] = "+4:5";
    ed_open_args(3, a);
    CHECK("...and FILE +LINE:COL", files[cur]->cy == 3 && files[cur]->cx == 4);
    fresh();
    a[1] = "+3:x";
    a[2] = path("CL.C");
    ed_open_args(3, a);
    CHECK("a column that isn't a number: the line, where its text starts", files[cur]->cy == 2 && files[cur]->cx == 4);
    fresh();
    a[1] = "+3:99";
    a[2] = path("CL.C");
    a[3] = "/log:NOT-THERE.LOG";
    ed_open_args(4, a);
    CHECK("a column past the end: the line's end; a log that isn't there: no messages, no fuss",
          files[cur]->cy == 2 && files[cur]->cx == files[cur]->ln[2].len && msgs_count(M_ERROR) == 0 && nfiles == 1);
    /* DOSDev passes no /LOG: started at a line, DE reads the project's
     * BUILD.LOG itself, if it is newer than the file (not stale). */
    mkdir(path("AUTO"), 0777);
    write_file("AUTO/project.ini", "[project]\nbuild_on = linux\nbuild = make\n", -1);
    write_file("AUTO/T.C", "int main(void)\n{\n\tint x = 1\n\treturn x;\n}\n", -1);
    write_file("AUTO/BUILD.LOG", "T.C: In function 'main':\nT.C:4:9: error: expected ',' or ';' before 'return'\n", -1);
    set_mtime("AUTO/T.C", 1000000000L);
    set_mtime("AUTO/BUILD.LOG", 1000000100L);
    fresh();
    ed_message(0, "%s", "");
    a[1] = "+4:9";
    a[2] = path("AUTO/T.C");
    ed_open_args(3, a);
    run();
    CHECK("+4:9 with no /LOG: the project's BUILD.LOG, newer than the file, is read", msgs_count(M_ERROR) == 1
          && strstr(row_text(24), "expected ',' or ';'") != NULL);
    CHECK("...column 9 as GCC counts it (a tab to the next 8): the r of return, after the tab", files[cur]->cy == 3 && files[cur]->cx == 1);
    msgs_clear(NULL);
    set_mtime("AUTO/BUILD.LOG", 999999000L);
    fresh();
    ed_open_args(3, a);
    CHECK("...a BUILD.LOG older than the file is stale: not read", msgs_count(M_ERROR) == 0 && files[cur]->cy == 3);
    fresh();
    a[1] = path("AUTO/T.C");
    ed_open_args(2, a);
    CHECK("...nor when DE is not started at a line", msgs_count(M_ERROR) == 0);
    msgs_clear(NULL);
}

/* 0.10: F12 on <stdio.h> opens the project's compiler's header: DJGPP's
 * for a project debugged with GDB or built with gcc, Watcom's for WD or
 * wcl; and a C file's header opens as C. */
static void test_system_headers(void)
{
    char *dj = getenv("DJDIR") ? strdup(getenv("DJDIR")) : NULL, *inc = getenv("INCLUDE") ? strdup(getenv("INCLUDE")) : NULL;
    puts("F12 on a system header: the project's compiler's");
    mkdir(path("DJ"), 0777);
    mkdir(path("DJ/include"), 0777);
    mkdir(path("WAT"), 0777);
    mkdir(path("WAT/H"), 0777);
    write_file("DJ/include/stdio.h", "/* DJGPP's */\n#ifdef __cplusplus\nnamespace std {\n#endif\nint printf(const char *, ...);\n", -1);
    write_file("WAT/H/stdio.h", "/* Open Watcom's */\n#ifdef __cplusplus\nnamespace std {\n#endif\nint printf(const char *, ...);\n", -1);
    setenv("DJDIR", path("DJ"), 1);
    setenv("INCLUDE", path("WAT/H"), 1);               /* as DOSDev's Workbench sets it: Watcom's */
    mkdir(path("GP"), 0777);
    write_file("GP/project.ini", "[project]\nbuild_on = linux\nbuild = make\ndebug = GDB MAIN.EXE\n", -1);
    write_file("GP/MAIN.C", "#include <stdio.h>\nint main(void) { return 0; }\n", -1);
    fresh();
    ed_open(path("GP/MAIN.C"), 0);
    keys(2, DK_RIGHT, DK_F12);
    run();
    CHECK("a GDB project: DJGPP's stdio.h, not Watcom's from INCLUDE", strstr(files[cur]->path, "DJ/include/stdio.h") != NULL);
    CHECK("...opened from a C file, it is C", files[cur]->lang == L_C);
    mkdir(path("WP"), 0777);
    write_file("WP/project.ini", "[project]\nbuild_on = linux\nbuild = make\ndebug = WD /TR=RSI MAIN.EXE\n", -1);
    write_file("WP/MAIN.C", "#include <stdio.h>\n", -1);
    fresh();
    ed_open(path("WP/MAIN.C"), 0);
    keys(2, DK_RIGHT, DK_F12);
    run();
    CHECK("a WD project: Watcom's", strstr(files[cur]->path, "WAT/H/stdio.h") != NULL);
    mkdir(path("MP"), 0777);
    write_file("MP/Makefile", "SRC = MAIN.C\nall:\n\twcl386 -q -bt=dos -fe=MAIN.EXE $(SRC)\n", -1);
    write_file("MP/project.ini", "[project]\nbuild_on = linux\nbuild = make\n", -1);
    write_file("MP/MAIN.C", "#include <stdio.h>\n", -1);
    fresh();
    ed_open(path("MP/MAIN.C"), 0);
    keys(2, DK_RIGHT, DK_F12);
    run();
    CHECK("no debug command: the Makefile's wcl386 says Watcom", strstr(files[cur]->path, "WAT/H/stdio.h") != NULL);
    mkdir(path("BP"), 0777);
    write_file("BP/BUILD.BAT", "@ECHO OFF\r\ngcc -Wall -g -o MAIN.EXE *.C\r\n", -1);
    write_file("BP/MAIN.C", "#include <stdio.h>\n", -1);
    fresh();
    ed_open(path("BP/MAIN.C"), 0);
    keys(2, DK_RIGHT, DK_F12);
    run();
    CHECK("a BUILD.BAT with gcc: DJGPP's", strstr(files[cur]->path, "DJ/include/stdio.h") != NULL);
    write_file("BP/BUILD.BAT", "@ECHO OFF\r\nREM nothing\r\n", -1);
    fresh();
    ed_open(path("BP/MAIN.C"), 0);
    keys(2, DK_RIGHT, DK_F12);
    run();
    CHECK("nothing says which: DJGPP's, with DJDIR set", strstr(files[cur]->path, "DJ/include/stdio.h") != NULL);
    unsetenv("DJDIR");
    fresh();
    ed_open(path("GP/MAIN.C"), 0);
    keys(2, DK_RIGHT, DK_F12);
    run();
    CHECK("...and with no DJDIR, INCLUDE's after all", strstr(files[cur]->path, "WAT/H/stdio.h") != NULL);
    if (dj) setenv("DJDIR", dj, 1); else unsetenv("DJDIR");
    if (inc) setenv("INCLUDE", inc, 1); else unsetenv("INCLUDE");
    free(dj);
    free(inc);
}

/* 0.10: the Building box counts the build's seconds (the platform writes
 * them while it runs). */
static void test_build_seconds(void)
{
    extern char t_tick_seen[];
    puts("The Building box counts seconds");
    mkdir(path("SECS"), 0777);
    write_file("SECS/project.ini", "[project]\nname = Secs\nbuild_on = dos\nbuild = true\n", -1);
    write_file("SECS/MAIN.C", "int main(void) { return 0; }\n", -1);
    fresh();
    ed_open(path("SECS/MAIN.C"), 0);
    keys(1, DK_F9);
    run();
    CHECK("F9: the box shows 0 s where the seconds will count", !strcmp(t_tick_seen, "   0 s"));
}

/* 0.10: recovery copies. A file with changes not saved is written beside
 * itself as NAME.EX~ (the extension's first two letters and ~), after 3 s
 * without a key and at most every 30 s; a save, a close or leaving DE
 * removes it; the next DE offers it when the file is opened. */
extern long t_ms;
static int starts_rec(const char *name, const char *rest)
{
    FILE *f = fopen(path(name), "rb");
    char b[4096];
    size_t n;
    if (!f)
        return 0;
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return !strncmp(b, "DE recovery copy of ", 20) && (!rest || strstr(b, rest));
}

/* A recovery copy as DE writes one: its first line, the text, and the
 * line with the text's length and checksum (made here independently of
 * DE's own writer, so the format is tested too). */
static void make_copy(const char *name, const char *owner, const char *text)
{
    FILE *f = fopen(path(name), "wb");
    unsigned long sum = 0;
    size_t i, n = strlen(text);
    for (i = 0; i < n; i++)
        sum = (sum * 31 + (unsigned char)text[i]) & 0xFFFFFFFFUL;
    fprintf(f, "DE recovery copy of %s\n%s\nDE recovery end %lu %08lx\n", owner, text, (unsigned long)n, sum);
    fclose(f);
}

static void idle_after(long ms)
{
    t_ms += ms;
    ed_idle();
}

static void test_recovery(void)
{
    char full[DE_PATH], cwd[600];
    struct stat st;
    int asked;
    puts("Recovery copies");
    opt_recover = 1;
    write_file("REC.C", "one\n", -1);
    remove(path("REC.C~"));
    fresh();
    ed_open(path("REC.C"), 0);
    type("two");
    run();
    idle_after(1000);
    CHECK("1 s after a key: no copy yet (never while typing)", stat(path("REC.C~"), &st) != 0);
    idle_after(3000);
    CHECK("3 s without a key: REC.C~ beside it, DE's first line, then the text", starts_rec("REC.C~", "\ntwoone\n"));
    type("X");
    run();
    idle_after(4000);
    CHECK("...changed again within 30 s: not written again yet", starts_rec("REC.C~", "\ntwoone\n"));
    idle_after(30000);
    CHECK("...30 s on: written again", starts_rec("REC.C~", "\ntwoXone\n"));
    keys(1, DK_F2);
    run();
    CHECK("F2 saves, and the copy goes", stat(path("REC.C~"), &st) != 0 && file_is("REC.C", "twoXone\n", -1));
    type("y");
    run();
    idle_after(40000);
    keys(2, KM_CTRL | 'W', 'n');
    run();
    CHECK("closing it without saving: the copy goes too", stat(path("REC.C~"), &st) != 0);

    /* the next DE: offered, if newer than the file */
    write_file("REC.C", "orig\n", -1);
    plat_fullpath(path("REC.C"), full);
    make_copy("REC.C~", full, "recovered");
    set_mtime("REC.C", 1000000000L);
    set_mtime("REC.C~", 1000000100L);
    fresh();
    key('o');
    ed_open(path("REC.C"), 0);
    run();
    CHECK("opening a file with a newer copy asks; Open the recovered copy", text_is("recovered") && buf_modified(files[cur]));
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...as a change: Ctrl-Z gives the file as it was on disk", text_is("orig"));
    keys(2, KM_CTRL | 'Y', DK_F2);
    run();
    CHECK("...saved, the copy goes", stat(path("REC.C~"), &st) != 0 && file_is("REC.C", "recovered\n", -1));
    write_file("REC.C", "orig\n", -1);
    make_copy("REC.C~", full, "recovered");
    set_mtime("REC.C", 1000000000L);
    set_mtime("REC.C~", 1000000100L);
    fresh();
    key('k');
    ed_open(path("REC.C"), 0);
    run();
    CHECK("Keep the file as it is: the file's text, and the copy goes", text_is("orig") && stat(path("REC.C~"), &st) != 0);
    make_copy("REC.C~", full, "recovered");
    set_mtime("REC.C", 1000000000L);
    set_mtime("REC.C~", 1000000100L);
    fresh();
    key('s');
    ed_open(path("REC.C"), 0);
    run();
    CHECK("Show both side by side: the file, and the recovered copy in the other view",
          split && nfiles == 2 && view_other_buffer() && strstr(files[0]->path, "REC.C") && !files[1]->path[0]);
    CHECK("...the recovered text, as a new file not saved", buf_modified(files[1]) && files[1]->n >= 1 && !strncmp(files[1]->ln[0].s, "recovered", 9));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    CHECK("...closing the recovered one without saving: its copy goes", stat(path("REC.C~"), &st) != 0);
    /* at DE's start the question waits until the session has opened its
     * files and split: then Show both is the last word */
    make_copy("REC.C~", full, "recovered");
    set_mtime("REC.C", 1000000000L);
    set_mtime("REC.C~", 1000000100L);
    fresh();
    recover_later = 1;
    t_snapped = 0;
    ed_open(path("REC.C"), 0);
    asked = t_snapped;
    view_split();                      /* as a session puts its split back */
    key('s');
    ed_recover_start();
    run();
    CHECK("at the start, asked after the session: Show both still shows the file and the recovered text",
          !asked && split && !files[cur]->path[0] && view_other_buffer() && strstr(view_other_buffer()->path, "REC.C")
          && !strncmp(files[cur]->ln[0].s, "recovered", 9));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    make_copy("REC.C~", full, "recovered");
    write_file("REC2.C", "two\n", -1);
    set_mtime("REC.C", 1000000000L);
    set_mtime("REC.C~", 1000000100L);
    fresh();
    recover_later = 1;
    ed_open(path("REC.C"), 0);
    ed_open(path("REC2.C"), 0);
    {
        Place pl;
        memset(&pl, 0, sizeof pl);
        view_restore(files[0], &pl, 1);  /* the session: REC.C left, REC2.C right and active */
    }
    key('s');
    ed_recover_start();
    run();
    CHECK("...with the session's split of another file: the file left, the recovered text right, active",
          split && active == 1 && !files[cur]->path[0] && view_other_buffer() == files[0] && !strncmp(files[cur]->ln[0].s, "recovered", 9));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    make_copy("REC.C~", full, "recovered");
    set_mtime("REC.C", 1000000200L);
    set_mtime("REC.C~", 1000000100L);
    fresh();
    t_snapped = 0;
    ed_open(path("REC.C"), 0);
    asked = t_snapped && snap_has("changed after");
    run();
    CHECK("the file changed since the copy was made: still offered, saying so; Esc leaves both alone",
          asked && text_is("orig") && starts_rec("REC.C~", NULL));
    write_file("REC.C~", "my own backup\n", -1);
    fresh();
    ed_open(path("REC.C"), 0);
    type("z");
    run();
    idle_after(40000);
    CHECK("a REC.C~ of the user's own (no DE first line) is never written over", file_is("REC.C~", "my own backup\n", -1));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    CHECK("...nor removed", file_is("REC.C~", "my own backup\n", -1));
    remove(path("REC.C~"));
    fresh();
    ed_open(path("NOWHERE/NEW.C"), 0);
    type("lost");
    run();
    idle_after(40000);
    CHECK("a folder DE can't write in: no copy, and nothing said", stat(path("NOWHERE/NEW.~"), &st) != 0 && !strstr(row_text(24), "ecover"));
    write_file("ASM.ASM", "nop\n", -1);
    fresh();
    ed_open(path("ASM.ASM"), 0);
    type("x");
    run();
    idle_after(40000);
    CHECK("ASM.ASM's copy is ASM.AS~", starts_rec("ASM.AS~", "\nxnop\n"));
    opt_recover = 0;
    type("y");
    run();
    idle_after(40000);
    CHECK("Options > Keep recovery copies off: none written (the old one left)", starts_rec("ASM.AS~", "\nxnop\n"));
    opt_recover = 1;
    keys(2, KM_ALT | 'X', 'n');
    run();
    CHECK("leaving DE without saving: the copy goes", stat(path("ASM.AS~"), &st) != 0);
    running = 1;
    /* a new file without a name: UNTITL01.~ in DE's folder, offered at the next start */
    if (getcwd(cwd, sizeof cwd) && chdir(dir) == 0) {
        remove("UNTITL01.~");
        fresh();
        type("no name yet");
        run();
        idle_after(40000);
        CHECK("a new file with no name: UNTITL01.~ in DE's folder", starts_rec("UNTITL01.~", "\nno name yet"));
        fresh();
        key('o');
        ed_recover_untitled();
        run();
        CHECK("...the next DE offers it: Open makes a new file with its text", nfiles >= 1 && !files[cur]->path[0]
              && !strncmp(files[cur]->ln[0].s, "no name yet", 11) && buf_modified(files[cur]));
        CHECK("...its copy is kept meanwhile", starts_rec("UNTITL01.~", NULL));
        keys(2, KM_CTRL | 'W', 'n');
        run();
        CHECK("...closing it without saving removes it", stat("UNTITL01.~", &st) != 0);
        if (chdir(cwd)) {}
    }
    opt_recover = 1;
}

/* 0.10: a new file follows its project: Ctrl-N in a C file with LF line
 * ends is C with LF, a new NAME.C in a folder of LF files too; no
 * suggestions inside a string or a comment, even asked for. */
static void test_new_files_follow(void)
{
    puts("New files follow the project; no suggestions in strings");
    mkdir(path("LFP"), 0777);
    mkdir(path("CRP"), 0777);
    mkdir(path("EMP"), 0777);
    write_file("LFP/OLD.C", "int a;\nint b;\n", -1);
    write_file("CRP/OLD.C", "int a;\r\nint b;\r\n", -1);
    fresh();
    ed_open(path("LFP/OLD.C"), 0);
    keys(1, KM_CTRL | 'N');
    run();
    CHECK("Ctrl-N from a C file with LF: a new file that is C, with LF", nfiles == 2 && !files[cur]->path[0]
          && files[cur]->lang == L_C && files[cur]->crlf == 0);
    type("int main(void)\n{\nreturn 0;");
    run();
    CHECK("...so it is coloured and indented as C at once", text_is("int main(void)\n{\n    return 0;"));
    fresh();
    ed_open(path("LFP/NEW.C"), 0);
    CHECK("a new NAME.C among files with LF: LF", files[cur]->crlf == 0 && files[cur]->lang == L_C);
    fresh();
    ed_open(path("CRP/NEW.C"), 0);
    CHECK("...among files with CR LF: CR LF", files[cur]->crlf == 1);
    fresh();
    ed_open(path("EMP/NEW.C"), 0);
    CHECK("...in an empty folder: DOS's CR LF", files[cur]->crlf == 1);
    fresh();
    ed_open(path("LFP/OLD.C"), 0);
    keys(2, KM_CTRL | DK_END, DK_ENTER);
    type("x = abs(1); y = strlen(\"ab");
    run();
    CHECK("typing a word in a string: no suggestion", !sug_ghost(files[cur], NULL));
    keys(1, KM_CTRL | ' ');
    run();
    CHECK("...and Ctrl-Space says why, with no list", !t_snapped && strstr(row_text(24), "string") != NULL);
    keys(3, DK_END, DK_ENTER, '/');
    type("* ab");
    run();
    CHECK("...nor in a comment", !sug_ghost(files[cur], NULL));
}

/* 0.10: a fast drag, its moves not seen (press, then the release already
 * somewhere else), still selects up to where it was let go. */
static void test_fast_drag(void)
{
    puts("A fast drag selects");
    fresh();
    type("first line\nsecond line\nthird");
    run();
    mouse_ev(M_PRESS, 2, 5);
    mouse_ev(M_RELEASE, 3, 9);
    run();
    CHECK("press, then release on another line with no drag between: selected up to the release",
          files[cur]->sel && files[cur]->sy == 0 && files[cur]->sx == 0 && files[cur]->cy == 1 && files[cur]->cx == 4);
    mouse_ev(M_PRESS, 3, 7);
    mouse_ev(M_RELEASE, 3, 7);
    run();
    CHECK("...a click is still a click: nothing selected", !(files[cur]->sel && (files[cur]->sy != files[cur]->cy || files[cur]->sx != files[cur]->cx)) && files[cur]->cy == 1 && files[cur]->cx == 2);
}

/* 0.10: the focused button is marked as TK's are (DS, DX): an arrow each
 * side of it; OK and Cancel apart. */
static void test_focus_marks(void)
{
    puts("The focused button is marked");
    fresh();
    type("x");
    keys(1, KM_ALT | 'X');
    run();
    CHECK("Save? Yes, the default, between arrows", t_snapped && snap_has("\x10 Yes \x11") && snap_has(" No ") && !snap_has("\x10 No"));
    running = 1;
    fresh();
    type("x");
    keys(2, KM_ALT | 'X', DK_RIGHT);
    run();
    CHECK("...Right: the arrows go to No", t_snapped && snap_has("\x10 No \x11") && !snap_has("\x10 Yes"));
    running = 1;
    fresh();
    keys(1, KM_CTRL | 'G');
    run();
    CHECK("an input box: OK marked, OK and Cancel two cells apart", t_snapped && snap_has("\x10    OK    \x11") && snap_has("\x11    Cancel ") == 0
          && strstr(snap_row((t_rows - 8) / 2 + 5), "\x11  ") != NULL);
}

/* 0.10: every command a key gives is in a menu too, so a key DOSBox-X
 * keeps (Ctrl-F9, Ctrl-F2 there) never leaves it out of reach. */
static void test_keys_in_menus(void)
{
    int i, k, cmd, missing = 0;
    puts("Every key's command is in a menu");
    fresh();
    for (i = 0; (cmd = ed_shortcut(i, &k)) >= 0; i++)
        if (!menu_has(cmd)) {
            printf("        key %04X: command %d is in no menu\n", k, cmd);
            missing++;
        }
    CHECK("every key in DE's key table has its command in a menu", i > 40 && missing == 0);
    CHECK("...Ins (overtype) too: Edit > Overtype", menu_has(C_OVERTYPE));
    keys(2, KM_ALT | 'E', 'y');
    run();
    CHECK("...which turns overtype on", overwrite == 1);
    keys(2, KM_ALT | 'E', 'y');
    run();
    CHECK("...and off", overwrite == 0);
}

/* A press on the other view's scroll bar arrow scrolls it at once (it
 * becomes the active view as well). */
static void test_other_scrollbar(void)
{
    int i;
    puts("The other view's scroll bar");
    fresh();
    for (i = 0; i < 60; i++)
        type("line\n");
    keys(1, KM_CTRL | DK_HOME);
    keys(1, KM_CTRL | '\\');
    run();
    mouse_ev(M_PRESS, 2 + 20, 79);     /* the right view's down arrow (its last row of text) */
    mouse_ev(M_RELEASE, 2 + 20, 79);
    run();
    CHECK("one press: the right view is active and its cursor went down a line", active == 1 && files[cur]->cy == 1);
}

/* ---- the review of 0.10's recovery copies: its probes P1-P9, as tests --- */
static int exists_f(const char *n) { struct stat st; return stat(path(n), &st) == 0; }

static void test_recovery_review(void)
{
    char full[DE_PATH], cwd[600], nm[32];
    int i, asked;
    puts("Recovery copies: the review's probes");
    opt_recover = 1;
    /* P1 (I1): two files whose copies would share a name */
    write_file("A.CPP", "cpp\n", -1);
    write_file("A.CPX", "cpx\n", -1);
    remove(path("A.CP~"));
    remove(path("A.C0~"));
    fresh();
    ed_open(path("A.CPP"), 0);
    type("CPPWORK ");
    run();
    idle_after(4000);
    CHECK("P1 A.CPP's copy is A.CP~", starts_rec("A.CP~", "A.CPP\nCPPWORK"));
    ed_open(path("A.CPX"), 0);
    type("x");
    run();
    idle_after(40000);
    CHECK("P1 A.CPX, idle, takes another name: A.CP~ still holds A.CPP's work", starts_rec("A.CP~", "A.CPP\nCPPWORK")
          && files[cur]->rec_name[0] && !strstr(files[cur]->rec_name, "A.CP~"));
    keys(1, DK_F2);
    run();
    idle_after(40000);
    idle_after(40000);
    CHECK("P1 saving A.CPX leaves A.CPP's copy (A.CPP not saved)", starts_rec("A.CP~", "A.CPP\nCPPWORK") && buf_modified(files[0]));
    fresh();
    remove(path("A.CP~"));
    /* P2 (I1): two nameless files, one closed between */
    if (getcwd(cwd, sizeof cwd) && chdir(dir) == 0) {
        Buffer *first;
        char firstname[DE_PATH];
        for (i = 1; i < 6; i++) {
            snprintf(nm, sizeof nm, "UNTITL%02d.~", i);
            remove(nm);
        }
        write_file("Z.C", "z\n", -1);
        fresh();
        ed_open(path("Z.C"), 0);
        keys(1, KM_CTRL | 'N');
        type("FIRST");
        run();
        idle_after(40000);
        first = files[cur];
        snprintf(firstname, sizeof firstname, "%s", first->rec_name);
        cur = 0;
        keys(1, KM_CTRL | 'W');
        keys(1, KM_CTRL | 'N');
        type("SECOND");
        run();
        idle_after(40000);
        CHECK("P2 the first nameless file's copy still has FIRST", firstname[0] && starts_rec(base_name(firstname), "FIRST"));
        CHECK("...the second has its own name", files[cur]->rec_name[0] && strcmp(files[cur]->rec_name, firstname));
        keys(2, KM_CTRL | 'W', 'n');
        run();
        CHECK("P2 closing SECOND keeps FIRST's copy", starts_rec(base_name(firstname), "FIRST"));
        fresh();
        for (i = 1; i < 6; i++) {
            snprintf(nm, sizeof nm, "UNTITL%02d.~", i);
            remove(nm);
        }
        if (chdir(cwd)) {}
    }
    /* P3 (I2): Esc on the offer, then editing */
    write_file("E.C", "orig\n", -1);
    plat_fullpath(path("E.C"), full);
    make_copy("E.C~", full, "LOST WORK");
    set_mtime("E.C", 1000000000L);
    set_mtime("E.C~", 1000000100L);
    fresh();
    key(DK_ESC);
    ed_open(path("E.C"), 0);
    run();
    type("q");
    run();
    idle_after(40000);
    CHECK("P3 Esc, then editing the file: the unanswered copy keeps LOST WORK", starts_rec("E.C~", "LOST WORK"));
    CHECK("...this session's copy has another name", files[cur]->rec_name[0] && !strstr(files[cur]->rec_name, "E.C~"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    CHECK("...discarding this session's changes leaves the unanswered copy", starts_rec("E.C~", "LOST WORK"));
    fresh();
    key('k');
    ed_open(path("E.C"), 0);
    run();
    CHECK("...offered again next time; Keep the file deletes it", !exists_f("E.C~"));
    /* P4 (I3): Show both, then the file on the left edited and saved */
    write_file("S.C", "orig\n", -1);
    plat_fullpath(path("S.C"), full);
    make_copy("S.C~", full, "RECOVERED");
    set_mtime("S.C", 1000000000L);
    set_mtime("S.C~", 1000000100L);
    fresh();
    key('s');
    ed_open(path("S.C"), 0);
    run();
    idle_after(40000);
    view_other();
    type("k");
    run();
    idle_after(40000);
    keys(1, DK_F2);
    run();
    idle_after(40000);
    idle_after(40000);
    CHECK("P4 the recovered buffer's copy stays when the file beside it is edited and saved", starts_rec("S.C~", "RECOVERED"));
    view_split();
    fresh();
    remove(path("S.C~"));
    /* P5 (I5): a file emptied */
    write_file("M.C", "text\n", -1);
    remove(path("M.C~"));
    fresh();
    ed_open(path("M.C"), 0);
    keys(3, KM_CTRL | 'A', DK_DEL, DK_DEL);
    run();
    idle_after(40000);
    CHECK("P5 an emptied file has a copy", starts_rec("M.C~", NULL));
    set_mtime("M.C", 1000000000L);
    set_mtime("M.C~", 1000000100L);
    fresh();                           /* as if DOSBox-X was closed */
    key('o');
    ed_open(path("M.C"), 0);
    run();
    CHECK("P5 Open it gives the empty text", text_is("") && buf_modified(files[cur]));
    keys(1, DK_F2);
    run();
    CHECK("...saved: the file is empty and the copy gone, not offered forever", file_is("M.C", "", 0) && !exists_f("M.C~"));
    /* P6: the bytes as typed */
    write_file("B.C", "x\r\n", -1);
    remove(path("B.C~"));
    fresh();
    ed_open(path("B.C"), 0);
    keys(2, KM_CTRL | 'A', DK_DEL);
    run();
    buf_insert(files[cur], 0, 0, "a\tb\n\x80\xff\xe9\nlast", 12);
    run();
    idle_after(40000);
    set_mtime("B.C", 1000000000L);
    set_mtime("B.C~", 2000000000L);
    fresh();
    key('o');
    ed_open(path("B.C"), 0);
    run();
    keys(1, DK_F2);
    run();
    CHECK("P6 Open it + F2: the file's bytes as typed", file_is("B.C", "a\tb\r\n\x80\xff\xe9\r\nlast\r\n", -1));
    /* P7 (14): +LINE and :COL kept in range */
    write_file("L.C", "one\ntwo\nthree\n", -1);
    {
        char *av[4];
        fresh();
        av[0] = "de";
        av[1] = path("L.C");
        av[2] = "+-5:-3";
        ed_open_args(3, av);
        CHECK("P7 FILE +-5:-3: line 1, harmless", files[cur]->cy == 0 && files[cur]->cx == 0);
        fresh();
        av[1] = "+99999999999999:99999999999";
        av[2] = path("L.C");
        ed_open_args(3, av);
        CHECK("P7 +99999999999999:99999999999: the last line's end, no overflow", files[cur]->cy == files[cur]->n - 1
              && files[cur]->cx == files[cur]->ln[files[cur]->cy].len);
    }
    /* P8 (12): Whole words tests an edge only where the text is a word */
    fresh();
    buf_insert(files[cur], 0, 0, "p->q a->b", 9);
    files[cur]->cy = 0;
    files[cur]->cx = 0;
    keys(2, KM_CTRL | 'R', KM_ALT | 'W');
    type("->\n.\n");
    key('a');
    run();
    CHECK("P8 Whole words on: -> is found in p->q (its edges are not word characters)", text_is("p.q a.b"));
    keys(3, KM_CTRL | 'F', KM_ALT | 'W', DK_ESC);
    run();
    /* P9 (I3, the critical one): 16 files open, a nameless copy opened */
    if (getcwd(cwd, sizeof cwd) && chdir(dir) == 0) {
        fresh();
        for (i = 0; i < 16; i++) {
            snprintf(nm, sizeof nm, "F%02d.C", i);
            write_file(nm, "mine\n", -1);
            ed_open(path(nm), 0);
        }
        make_copy("UNTITL01.~", "UNTITLED 1.1", "RECOVERED");
        ed_recover_set_dir(dir);
        key('o');
        ed_recover_untitled();
        run();
        CHECK("P9 16 files open: Open it refuses, F15.C untouched", nfiles == 16 && !strcmp(base_name(files[cur]->path), "F15.C") && text_is("mine")
              && !buf_modified(files[cur]) && strstr(row_text(24), "16 files") != NULL);
        CHECK("...and the copy is kept", exists_f("UNTITL01.~"));
        fresh();
        remove("UNTITL01.~");
        if (chdir(cwd)) {}
    }
    (void)asked;
}

/* I4: a copy is whole or not offered; a damaged one is said, left alone;
 * a write never leaves half a copy in place of a good one. */
static void test_recovery_whole(void)
{
    char full[DE_PATH];
    int asked;
    puts("Recovery copies are whole, or not offered");
    opt_recover = 1;
    write_file("W.C", "orig\n", -1);
    plat_fullpath(path("W.C"), full);
    write_file("W.C~", "DE recovery copy of ", -1);
    {
        FILE *f = fopen(path("W.C~"), "ab");
        fprintf(f, "%s\nhalf of the te", full);      /* cut off: no last line */
        fclose(f);
    }
    set_mtime("W.C", 1000000000L);
    set_mtime("W.C~", 1000000100L);
    fresh();
    t_snapped = 0;
    ed_open(path("W.C"), 0);
    asked = t_snapped;
    run();
    CHECK("a copy cut short is not offered", !asked && text_is("orig"));
    CHECK("...it is said (damaged, left alone), and not deleted", strstr(row_text(24), "damaged") && exists_f("W.C~"));
    make_copy("W.C~", full, "good text");
    {
        FILE *f = fopen(path("W.C~"), "r+b");
        fseek(f, (long)strlen("DE recovery copy of ") + (long)strlen(full) + 3, SEEK_SET);
        fputc('X', f);                                /* one byte changed: the checksum fails */
        fclose(f);
    }
    fresh();
    t_snapped = 0;
    ed_open(path("W.C"), 0);
    asked = t_snapped;
    run();
    CHECK("a copy whose checksum fails is not offered, and left", !asked && exists_f("W.C~"));
    remove(path("W.C~"));
    fresh();
    ed_open(path("W.C"), 0);
    type("first ");
    run();
    idle_after(40000);
    CHECK("a good copy written", starts_rec("W.C~", "first orig"));
    mkdir(path("W.C$"), 0777);         /* the temporary name can't be written: a folder is there */
    type("second ");
    run();
    idle_after(40000);
    CHECK("a write that fails leaves the good copy as it was", starts_rec("W.C~", "first orig") && !starts_rec("W.C~", "second"));
    rmdir(path("W.C$"));
    idle_after(40000);
    CHECK("...the next one writes it whole", starts_rec("W.C~", "first second orig"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
}

/* I6: what an answer keeps. */
static void test_recovery_keeps(void)
{
    char full[DE_PATH];
    int asked;
    puts("Recovery: Open it keeps marks and place; undo keeps the copy; dialogs count as keys");
    opt_recover = 1;
    write_file("K.C", "a\nb\nc\nd\ne\n", -1);
    plat_fullpath(path("K.C"), full);
    make_copy("K.C~", full, "a\nb\nC2\nd\ne");
    set_mtime("K.C", 1000000000L);
    set_mtime("K.C~", 1000000100L);
    mark_add(full, 4, MK_BREAK);       /* a breakpoint on e, from the session */
    fresh();
    key('o');
    ed_open(path("K.C"), 4);
    run();
    CHECK("Open it: the recovered text", text_is("a\nb\nC2\nd\ne"));
    CHECK("...the breakpoint on e kept, and the line asked for", marks_on(files[cur], 4) & MK_BREAK && files[cur]->cy == 3);
    keys(1, KM_CTRL | 'Z');
    run();
    idle_after(40000);
    CHECK("undo back to the file: the copy (the only place of the recovered text) is kept", starts_rec("K.C~", "C2"));
    keys(2, KM_ALT | 'X', 'n');
    run();
    CHECK("...and when DE ends, unchanged, it is still there for next time", starts_rec("K.C~", "C2"));
    running = 1;
    marks_clear(MK_BREAK);
    remove(path("K.C~"));
    fresh();
    ed_open(path("K.C"), 0);
    type("x");
    run();
    t_ms += 10000;
    keys(1, KM_CTRL | 'G');            /* a dialog open, keys going to it */
    type("12");
    run();
    t_snapped = 0;
    ed_idle();
    asked = exists_f("K.C~");
    CHECK("keys in a dialog count: no copy written just after them", !asked);
    keys(2, KM_CTRL | 'W', 'n');
    run();
}

/* The recovery copies under random use: edits, idle times, saves, closes,
 * new files, opening (each offer answered at random), and DE killed and
 * started again with what is on disk. After every step: (a) no file of
 * the user's holds text it was not saved with; (b) after an idle time,
 * every buffer with changes not saved has a whole copy of its own, with
 * its text. Q.CPP and Q.CPX would share Q.CP~; nameless buffers too. */
static unsigned fz_seed;
static int fz_rand(int n) { fz_seed = fz_seed * 1103515245u + 12345u; return (int)((fz_seed >> 16) % (unsigned)n); }
static const char *const fz_names[4] = { "Q.CPP", "Q.CPX", "R.C", "S.H" };
static char *fz_want[4];
static long fz_wantn[4];

static char *fz_read(const char *name, long *n)
{
    FILE *f = fopen(path(name), "rb");
    char *b;
    long k;
    if (!f) { *n = -1; return NULL; }
    fseek(f, 0, SEEK_END);
    k = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc(k + 1);
    *n = (long)fread(b, 1, k, f);
    fclose(f);
    return b;
}

static int fz_check_disk(void)
{
    int i, ok = 1;
    for (i = 0; i < 4; i++) {
        long n;
        char *b = fz_read(fz_names[i], &n);
        if (n != fz_wantn[i] || (n > 0 && memcmp(b, fz_want[i], n)))
            ok = 0;
        free(b);
    }
    return ok;
}

static void fz_saved(int i)
{
    free(fz_want[i]);
    fz_want[i] = fz_read(fz_names[i], &fz_wantn[i]);
}

static int fz_index(const Buffer *b)
{
    int i;
    for (i = 0; i < 4; i++)
        if (b->path[0] && !strcmp(base_name(b->path), fz_names[i]))
            return i;
    return -1;
}

static int fz_check_copies(void)
{
    int i, ok = 1;
    for (i = 0; i < nfiles; i++) {
        Buffer *b = files[i];
        char owner[DE_PATH], *t = NULL, *mine;
        long n;
        if (!buf_modified(b))
            continue;
        if (!b->rec_mine || rec_check(b->rec_name, owner, sizeof owner, &t, &n) != 1 || strcmp(owner, b->rec_owner)) {
            ok = 0;
            printf("        buffer %d (%s) has no whole copy of its own\n", i, b->path[0] ? base_name(b->path) : "untitled");
        } else {
            mine = text_of(b);
            if (strlen(mine) != (size_t)n || memcmp(mine, t, n)) {
                ok = 0;
                printf("        buffer %d's copy is not its text\n", i);
            }
            free(mine);
        }
        free(t);
    }
    return ok;
}

/* One key for a question that may or may not come: what is left unused
 * is taken back. */
static void fz_answer(int k)
{
    t_nkeys = t_kpos = 0;
    key(k);
}
static void fz_unanswer(void) { t_nkeys = t_kpos = t_extra = 0; }

/* Is text, whole, in some recovery copy here (a file's, or a nameless one's)? */
static int fz_whole_copy(const char *text, int named)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    int found = 0;
    size_t n = strlen(text);
    if (!d)
        return 0;
    while (!found && (e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        char owner[DE_PATH], *t = NULL;
        long tn;
        if (!l || (e->d_name[l - 1] != '~' && e->d_name[l - 1] != '$'))
            continue;
        if (rec_check(path(e->d_name), owner, sizeof owner, &t, &tn) == 1 && (size_t)tn == n && !memcmp(t, text, n)
            && (named ? strncmp(owner, "UNTITLED", 8) != 0 : !strncmp(owner, "UNTITLED", 8)))
            found = 1;
        free(t);
    }
    closedir(d);
    return found;
}

static void test_recovery_fuzz(void)
{
    static const int answers[4] = { 'o', 'k', 's', DK_ESC };
    char cwd[600], fz[600];
    int seed, step, i, bad_disk = 0, bad_copy = 0, steps = 0, kills = 0, offers = 0, lost = 0;
    puts("Recovery copies: random use (the fuzz test)");
    if (!getcwd(cwd, sizeof cwd))
        return;
    opt_recover = 1;
    for (seed = 1; seed <= 4; seed++) {
        snprintf(fz, sizeof fz, "FZ%d", seed);
        mkdir(path(fz), 0777);
        if (chdir(path(fz)))
            return;
        for (i = 0; i < 4; i++) {
            write_file(fz_names[i], "", 0);
            remove(fz_names[i]);
        }
        {
            char saved_dir[600];
            snprintf(saved_dir, sizeof saved_dir, "%s", dir);
            snprintf(dir, sizeof dir, "%s/%s", saved_dir, fz);
            for (i = 0; i < 4; i++) {
                write_file(fz_names[i], "one\ntwo\nthree\n", -1);
                fz_saved(i);
            }
            ed_recover_set_dir(dir);
            fz_seed = (unsigned)seed * 7919u;
            fresh();
            for (step = 0; step < 300; step++) {
                int op = fz_rand(12), w = nfiles ? fz_rand(nfiles) : 0;
                steps++;
                if (op <= 2 && nfiles) {                     /* an edit */
                    Buffer *b = files[w];
                    char word[8];
                    snprintf(word, sizeof word, "w%d ", fz_rand(100));
                    cur = w;
                    if (fz_rand(4) == 0 && b->n > 1)
                        buf_delete(b, 0, 0, 1, 0);
                    else
                        buf_insert(b, fz_rand(b->n), 0, word, (int)strlen(word));
                    t_ms += 100;
                    ed_awake();
                } else if (op == 3) {                        /* idle */
                    t_ms += 40000;
                    ed_idle();
                    if (!fz_check_copies())
                        bad_copy++;
                } else if (op == 4 && nfiles && files[w]->path[0] && buf_modified(files[w])) {   /* save */
                    int k = fz_index(files[w]);
                    cur = w;
                    fz_unanswer();
                    key(DK_F2);
                    run();
                    if (k >= 0)
                        fz_saved(k);
                } else if (op == 5 && nfiles > 1) {          /* close, letting changes go */
                    cur = w;
                    fz_unanswer();
                    keys(2, KM_CTRL | 'W', 'n');
                    run();
                    fz_unanswer();
                } else if (op == 6 && nfiles < 12) {         /* a new file */
                    fz_unanswer();
                    keys(1, KM_CTRL | 'N');
                    type("nameless ");
                    run();
                } else if (op == 7 && nfiles < 14) {         /* open one, any offer answered */
                    fz_answer(answers[fz_rand(4)]);
                    t_snapped = 0;
                    ed_open(path(fz_names[fz_rand(4)]), 0);
                    if (t_kpos)
                        offers++;
                    fz_unanswer();
                } else if (op == 8 && nfiles) {              /* undo */
                    cur = w;
                    buf_undo(files[w]);
                } else if (op == 9) {                        /* killed: no clean end; started again */
                    int k, nkept = 0, hit = -1;
                    char *kept[MAXFILES], *alt = NULL;
                    int kept_named[MAXFILES];
                    kills++;
                    t_ms += 40000;                           /* an idle time: every copy as its text */
                    ed_idle();
                    for (k = 0; k < nfiles; k++)
                        if (buf_modified(files[k])) {
                            kept[nkept] = text_of(files[k]);
                            kept_named[nkept++] = files[k]->path[0] || files[k]->rec_of[0];   /* (Show both: a file's copy) */
                            if (hit < 0 && fz_rand(2))
                                hit = k;
                        }
                    if (hit >= 0) {                          /* one more change, and a kill in its copy's write: */
                        int j, m = 0;                        /* after the temporary copy, or the old one's removal */
                        buf_insert(files[hit], 0, 0, "late ", 5);
                        alt = text_of(files[hit]);
                        for (j = 0; j < hit; j++)
                            m += buf_modified(files[j]);
                        hit = m;                             /* (its place among the kept) */
                        t_ms += 40000;
                        rec_test_kill = 1 + fz_rand(2);
                        ed_idle();
                    }
                    rec_test_kill = 0;
                    fresh();                                 /* the process is gone: its buffers and */
                    rec_restart();                           /* RECOVER.C's state, as a new DE finds it */
                    recover_later = 1;
                    for (k = 0; k < 3; k++)
                        ed_open(path(fz_names[fz_rand(4)]), 0);
                    fz_unanswer();                           /* every offer: Esc */
                    ed_recover_start();
                    fz_unanswer();
                    for (k = 0; k < nkept; k++) {
                        if (!fz_whole_copy(kept[k], kept_named[k]) && !(k == hit && fz_whole_copy(alt, kept_named[k]))) {
                            lost++;
                            printf("        seed %d step %d: a changed buffer's text is in no whole copy after the kill\n", seed, step);
                            if (getenv("FZDBG")) {
                                DIR *dd = opendir(dir);
                                struct dirent *de;
                                printf("        k=%d hit=%d named=%d text=[%.60s]\n", k, hit, kept_named[k], kept[k]);
                                while (dd && (de = readdir(dd)) != NULL) {
                                    char ow[DE_PATH], *tx = NULL;
                                    long tn;
                                    int rr = rec_check(path(de->d_name), ow, sizeof ow, &tx, &tn);
                                    if (rr) printf("          %s %d owner=%.40s [%.50s]\n", de->d_name, rr, ow, tx ? tx : "");
                                    free(tx);
                                }
                                if (dd) closedir(dd);
                            }
                        }
                        free(kept[k]);
                    }
                    free(alt);
                    if (fz_rand(2)) {                        /* now and then: every old copy answered Keep / Delete */
                        fresh();
                        rec_restart();
                        for (k = 0; k < 40; k++)
                            keys(2, 'k', 'd');
                        recover_later = 1;
                        for (k = 0; k < 4; k++)
                            ed_open(path(fz_names[k]), 0);
                        ed_recover_start();
                        fz_unanswer();
                        fresh();
                        rec_restart();
                    }
                }
                if (split && !view_other_buffer())
                    view_split();
                if (!fz_check_disk()) {
                    bad_disk++;
                    printf("        seed %d step %d: a file on disk is not what was saved\n", seed, step);
                    for (i = 0; i < 4; i++)
                        fz_saved(i);
                }
            }
            fresh();
            snprintf(dir, sizeof dir, "%s", saved_dir);
        }
        if (chdir(cwd)) {}
    }
    for (i = 0; i < 4; i++) {
        free(fz_want[i]);
        fz_want[i] = NULL;
    }
    printf("        %d steps, %d kills, %d offers answered\n", steps, kills, offers);
    CHECK("random use: no file of the user's ever holds text it was not saved with", bad_disk == 0);
    CHECK("...and after each idle time, every changed buffer has a whole copy of its own, with its text", bad_copy == 0);
    CHECK("...killed (in the middle of writes too), every changed buffer's text is in a whole copy, kept through Esc", lost == 0);
    CHECK("...the run did kill DE and answer offers", kills > 10 && offers > 2);
}

/* The re-check: a kill between the old copy's removal and the rename
 * leaves only NAME.EX$: it is offered; no room for a copy is said. */
static void test_recovery_dollar(void)
{
    char full[DE_PATH], nm[32];
    int k;
    puts("Recovery: a copy left under its temporary name; no room");
    opt_recover = 1;
    write_file("D.C", "orig\n", -1);
    plat_fullpath(path("D.C"), full);
    remove(path("D.C~"));
    make_copy("D.C$", full, "only in the dollar one");
    set_mtime("D.C", 1000000000L);
    set_mtime("D.C$", 1000000100L);
    fresh();
    key('o');
    ed_open(path("D.C"), 0);
    run();
    CHECK("only D.C$ is there, whole: it is offered, and Open it gives its text", text_is("only in the dollar one"));
    CHECK("...it is D.C~ now", starts_rec("D.C~", "only in the dollar one") && !exists_f("D.C$"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    write_file("D.C~", "DE recovery copy of ", -1);   /* a damaged D.C~ */
    make_copy("D.C$", full, "whole dollar");
    set_mtime("D.C$", 1000000100L);
    fresh();
    key('o');
    ed_open(path("D.C"), 0);
    run();
    CHECK("a damaged D.C~ and a whole D.C$: the whole one is offered", text_is("whole dollar"));
    CHECK("...the damaged one left as it was", file_is("D.C~", "DE recovery copy of ", -1));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("D.C~"));
    /* every name taken: said once */
    write_file("N.C", "n\n", -1);
    write_file("N.C~", "mine\n", -1);
    for (k = 0; k < 10; k++) {
        snprintf(nm, sizeof nm, "N.C%d~", k);
        write_file(nm, "mine\n", -1);
    }
    fresh();
    ed_open(path("N.C"), 0);
    type("x");
    run();
    ed_message(0, "%s", "");
    idle_after(40000);
    run();
    CHECK("every copy name taken: said on the status line", strstr(row_text(24), "No room for a recovery copy of N.C") != NULL);
    ed_message(0, "%s", "");
    type("y");
    run();
    ed_message(0, "%s", "");
    idle_after(40000);
    run();
    CHECK("...once", strstr(row_text(24), "No room") == NULL);
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("N.C~"));
    for (k = 0; k < 10; k++) {
        snprintf(nm, sizeof nm, "N.C%d~", k);
        remove(path(nm));
    }
}

/* ---- 0.10.1: from two walk-throughs of DOSDev 0.21.0 ------------------------- */

/* 1: a name typed in another case is the folder's own; a new 8.3 name is
 * kept in capitals, a longer one as typed; DE.SES and recovery copies
 * follow. (On Linux names are case-sensitive, as on a long-name drive.) */
static void test_name_case(void)
{
    char cwd[600];
    struct stat st;
    puts("0.10.1: file names keep the folder's case");
    mkdir(path("NC"), 0777);
    write_file("NC/STATS.C", "int stats;\n", -1);
    if (!getcwd(cwd, sizeof cwd) || chdir(path("NC")))
        return;
    fresh();
    keys(1, KM_CTRL | 'O');
    type("stats.c\n");
    run();
    CHECK("Open, stats.c typed: STATS.C, as the folder has it", nfiles == 1 && !strcmp(base_name(files[cur]->path), "STATS.C"));
    type("x");
    keys(1, DK_F2);
    run();
    CHECK("...saved under STATS.C: no stats.c made", stat("stats.c", &st) != 0 && file_is("NC/STATS.C", "xint stats;\n", -1));
    fresh();
    type("notes");
    keys(1, DK_F2);
    type("notes.c\n");
    run();
    CHECK("Save as a new 8.3 name typed small: NOTES.C, as DOS would", stat("NOTES.C", &st) == 0 && stat("notes.c", &st) != 0
          && !strcmp(base_name(files[cur]->path), "NOTES.C"));
    fresh();
    type("long");
    keys(1, DK_F2);
    type("long_name_file.c\n");
    run();
    CHECK("...a name that is not 8.3: as typed", stat("long_name_file.c", &st) == 0);
    fresh();
    type("over");
    keys(2, KM_ALT | 'F', 'a');
    type("Stats.C\ny");
    run();
    CHECK("Save as onto Stats.C: STATS.C replaced, no second name", file_is("NC/STATS.C", "over\r\n", -1) && stat("Stats.C", &st) != 0);
    fresh();
    ed_open("stats.c", 0);
    CHECK("ed_open (the command line, DE.SES) of stats.c: STATS.C", !strcmp(base_name(files[cur]->path), "STATS.C"));
    type("r");
    run();
    t_ms += 40000;
    ed_idle();
    CHECK("...its recovery copy is STATS.C~", stat("STATS.C~", &st) == 0 && stat("stats.c~", &st) != 0);
    keys(2, KM_CTRL | 'W', 'n');
    run();
    if (chdir(cwd)) {}
    mkdir(path("NCP"), 0777);
    write_file("NCP/project.ini", "[project]\nname = nc\n", -1);
    write_file("NCP/STATS.C", "s\n", -1);
    write_file("NCP/DE.SES", "# DE session: the files that were open\nfile = stats.c\n", -1);
    fresh();
    session_find(path("NCP/STATS.C"));
    session_load();
    run();
    CHECK("DE.SES naming stats.c brings STATS.C back", nfiles >= 1 && !strcmp(base_name(files[cur]->path), "STATS.C"));
}

/* 2: Ctrl-F9 builds first when DE saved a file since the last build,
 * whatever the clocks say, and says what it did. */
static void test_run_builds_first(void)
{
    puts("0.10.1: Ctrl-F9 builds first after a save");
    mkdir(path("RB"), 0777);
    write_file("RB/project.ini", "[project]\nname = rb\nbuild_on = dos\nbuild = touch MAIN.EXE; echo b >> BUILDS.TXT\n"
               "output = MAIN.EXE\nrun = echo r >> RUNS.TXT\n", -1);
    write_file("RB/MAIN.C", "int main(void) { return 0; }\n", -1);
    write_file("RB/MAIN.EXE", "MZ", -1);
    set_mtime("RB/project.ini", 999999000L);
    remove(path("RB/BUILDS.TXT"));
    remove(path("RB/RUNS.TXT"));
    fresh();
    ed_open(path("RB/MAIN.C"), 0);
    keys(1, DK_F9);                    /* a build: nothing saved since */
    run();
    set_mtime("RB/MAIN.C", 1000000000L);
    set_mtime("RB/MAIN.EXE", 1000000100L);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("up to date, nothing saved: Ctrl-F9 just runs", file_is("RB/RUNS.TXT", "r\n", -1) && file_is("RB/BUILDS.TXT", "b\n", -1));
    type("x");
    keys(1, DK_F2);
    run();
    set_mtime("RB/MAIN.C", 1000000000L);   /* a clock that says the program is newer */
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("saved since the last build: Ctrl-F9 builds first, then runs", file_is("RB/BUILDS.TXT", "b\nb\n", -1) && file_is("RB/RUNS.TXT", "r\nr\n", -1));
    CHECK("...and says so", strstr(row_text(24), "uilt") != NULL);
}

/* 3, 4: a message's mark goes when its line is changed; a long message is
 * read whole in the list, and on the status line without its FILE(LINE). */
static void test_messages_fixed_and_long(void)
{
    char *a[4], opt[700];
    int r;
    puts("0.10.1: a fixed line loses its mark; long messages");
    mkdir(path("ML"), 0777);
    write_file("ML/MAIN.C", "int main(void)\n{\n    int x = powr(2);\n    return x;\n}\n", -1);
    write_file("ML/BUILD.LOG", "MAIN.C:3:13: error: implicit declaration of function 'powr'; did you mean 'power'? [-Wimplicit-function-declaration]\n"
               "MAIN.C:4:5: warning: something else\n", -1);
    fresh();
    ed_message(0, "%s", "");
    a[0] = "DE";
    a[1] = "+3:13";
    a[2] = path("ML/MAIN.C");
    snprintf(opt, sizeof opt, "/LOG:%s", path("ML/BUILD.LOG"));
    a[3] = opt;
    ed_open_args(4, a);
    run();
    CHECK("the status line has the message without MAIN.C(3):, so 'did you mean' fits", strstr(row_text(24), "did you mean 'power'?") != NULL
          && strstr(row_text(24), "MAIN.C(3)") == NULL);
    r = 2 + files[cur]->cy - files[cur]->top;
    CHECK("...the line is marked", attr_at(r, 1) == attr[A_MARKERR]);
    keys(1, DK_F7);
    run();
    CHECK("F7: the long message read whole, wrapped", t_snapped && snap_has("did you mean 'power'?") && snap_has("function-declaration]"));
    type("e");                         /* powr -> powre ... a change on the line */
    run();
    CHECK("a change on the line: its mark goes", attr_at(r, 1) != attr[A_MARKERR] && !strstr(row_text(24), "did you mean"));
    CHECK("...the other line's warning stays", msgs_at(files[cur], 3) != NULL);
    keys(2, DK_DOWN, DK_END);
    keys(1, DK_BACKSPACE);
    run();
    CHECK("a deletion on a line takes its mark too", msgs_at(files[cur], 3) == NULL);
    keys(1, KM_CTRL | 'Z');
    run();
    keys(1, DK_F8);
    run();
    CHECK("12: started at an error, the first F8 goes to the next message", files[cur]->cy == 3);
    msgs_clear(NULL);
}

/* 5, 13, 10, 7 */
static void test_small_ones(void)
{
    char *s;
    puts("0.10.1: small ones");
    fresh();
    type("abc");
    keys(1, KM_CTRL | 'R');
    type("zzz\nq\n");
    run();
    CHECK("Replace with nothing found: Not found", strstr(row_text(24), "Not found") != NULL && !strstr(row_text(24), "0 replaced"));
    setenv("DOSDEV_BACK", "yes", 1);
    CHECK("DOSDEV_BACK=yes is not DOSDev's 1", !ed_from_dosdev());
    setenv("DOSDEV_BACK", "1", 1);
    CHECK("...1 is", ed_from_dosdev());
    fresh();
    keys(3, KM_ALT | 'F', 'd', 'n');
    run();
    s = (char *)ed_goodbye();
    CHECK("Exit to DOS from DOSDev: a line for the prompt, as DOSDev's", s && !strcmp(s, "This is a DOS prompt: type EXIT to go back to DOSDev."));
    running = 1;
    fresh();
    keys(1, KM_ALT | 'X');
    run();
    CHECK("...Exit to DOSDev: nothing", ed_goodbye() == NULL);
    running = 1;
    unsetenv("DOSDEV_BACK");
    fresh();
    keys(3, KM_ALT | 'F', 'x', 'n');
    run();
    CHECK("...typed at a prompt: nothing", ed_goodbye() == NULL);
    running = 1;
    mkdir(path("DK"), 0777);
    write_file("DK/project.ini", "[project]\nname = dk\nbuild_on = dos\noutput = NONE.EXE\ndebug = echo dbg > DBG.TXT\n", -1);
    write_file("DK/MAIN.C", "x\n", -1);
    fresh();
    ed_open(path("DK/MAIN.C"), 0);
    t_last_exec[0] = 0;
    keys(1, KM_ALT | DK_F9);
    run();
    CHECK("Alt-F9 is DE's own debugger, not the debug command: a program that isn't built is refused in words",
          !t_last_exec[0] && strstr(row_text(24), "isn't there to debug") != NULL && !dbg_active());
    write_file("DK/NONE.EXE", "MZ not a program with notes", -1);
    keys(1, KM_ALT | DK_F9);
    run();
    CHECK("...one that is there, without -g notes, too", strstr(row_text(24), "no debugging notes") != NULL && !dbg_active());
    keys(2, KM_ALT | 'P', 'g');
    run();
    CHECK("...Project > Debug in GDB still runs the debug command", !strcmp(t_last_exec, "echo dbg > DBG.TXT"));
    keys(1, KM_ALT | 'P');
    run();
    CHECK("...the menu says so", t_snapped && snap_has("Alt-F9"));
}

/* 8: a crash under Ctrl-F9: the place, from DJGPP's traceback and SYMIFY. */
extern char t_user_text[];
static void test_crash_place(void)
{
    char pathv[1400], *old = getenv("PATH") ? strdup(getenv("PATH")) : NULL;
    puts("0.10.1: a crash's place");
    mkdir(path("CR"), 0777);
    mkdir(path("CR/BIN"), 0777);
    write_file("CR/project.ini", "[project]\nname = cr\nbuild_on = dos\nbuild = touch MAIN.EXE\noutput = MAIN.EXE\nrun = sh -c 'exit 255'\n", -1);
    write_file("CR/MAIN.C", "a\nb\nc\nd\ne\nf\n", -1);
    write_file("CR/MAIN.EXE", "MZ", -1);
    /* a stand-in SYMIFY: -i TRACE -o OUT PROGRAM */
    write_file("CR/BIN/symify", "#!/bin/sh\nwhile [ $# -gt 1 ]; do case $1 in -o) out=$2; shift;; -i) shift;; esac; shift; done\n"
               "[ -f \"$1\" ] || exit 1\n"   /* the program it reads, from the folder it is run in */
               "printf 'Exiting due to signal SIGSEGV\\nCall frame traceback EIPs:\\n  0x000034f3 main+51, file %s, line 5\\n  0x00003b9e ___crt1_startup+178\\n' \"$PWD/MAIN.C\" > \"$out\"\n", -1);
    chmod(path("CR/BIN/symify"), 0755);
    snprintf(pathv, sizeof pathv, "%s:%s", path("CR/BIN"), old ? old : "/bin:/usr/bin");
    setenv("PATH", pathv, 1);
    set_mtime("CR/MAIN.C", 1000000000L);
    set_mtime("CR/MAIN.EXE", 1000000100L);
    strcpy(t_user_text, "Exiting due to signal SIGSEGV\nPage fault at eip=000034f3\nCall frame traceback EIPs:\n  0x000034f3\n  0x00003b9e\n");
    fresh();
    ed_open(path("CR/MAIN.C"), 0);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("a crash with DJGPP's traceback: the status line names MAIN.C, line 5", strstr(row_text(24), "MAIN.C") && strstr(row_text(24), "line 5"));
    setenv("DOSDEV_BACK", "1", 1);
    fresh();
    ed_open(path("CR/MAIN.C"), 0);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("0.10.2: DE started by DOSDev: the program it runs sees DOSDEV_BACK empty (it comes back to DE, not DOSDev)",
          !strcmp(t_exec_back, "") && getenv("DOSDEV_BACK") && !strcmp(getenv("DOSDEV_BACK"), "1"));
    unsetenv("DOSDEV_BACK");
    CHECK("...and the cursor is there", files[cur]->cy == 4);
    t_user_text[0] = 0;
    fresh();
    ed_open(path("CR/MAIN.C"), 0);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("no traceback: exit code 255, and where to look", strstr(row_text(24), "255") && strstr(row_text(24), "Alt-F5"));
    if (old) setenv("PATH", old, 1);
    free(old);
}

/* 11: Find in files leaves out DE's and DOSDev's own files and copies;
 * a hit in the last file read is found. */
static void test_find_files_skips(void)
{
    int i;
    char nm[40];
    puts("0.10.1: Find in files: what it leaves out; the last file");
    mkdir(path("FF"), 0777);
    write_file("FF/project.ini", "[project]\nname = ff\n", -1);
    for (i = 0; i < 30; i++) {
        snprintf(nm, sizeof nm, "FF/F%02d.C", i);
        write_file(nm, "int nothing;\n", -1);
    }
    write_file("FF/ZLAST.H", "int needle_word;\n", -1);
    write_file("FF/F00.C", "int needle_word;\n", -1);
    write_file("FF/BUILD.LOG", "needle_word\n", -1);
    write_file("FF/DE.SES", "needle_word\n", -1);
    write_file("FF/DE.GDB", "needle_word\n", -1);
    write_file("FF/DE-BP.GDB", "needle_word\n", -1);
    write_file("FF/F00.C~", "needle_word\n", -1);
    write_file("FF/F00.C$", "needle_word\n", -1);
    write_file("FF/MAIN.O", "needle_word\n", -1);
    fresh();
    ed_open(path("FF/F01.C"), 0);
    keys(1, KM_CTRL | KM_SHIFT | 'F');
    type("needle_word\n");
    run();
    CHECK("found in the two sources only (not BUILD.LOG, DE.SES, DE.GDB, DE-BP.GDB, copies, objects)", msgs_count(M_FOUND) == 2);
    CHECK("...the header among 31 sources", t_snapped && snap_has("ZLAST.H"));
    msgs_clear(NULL);
}

/* ---- the review of 0.10.1 (its test_review and test_review2, as checks) ---- */

/* C1: ed_name_case's rules (EDITOR.C, beside it), one by one. */
static void test_review_names(void)
{
    static const char *const nm[][2] = {
        { "notes.c", "NOTES.C" }, { "abcdefgh.txt", "ABCDEFGH.TXT" }, { "abcdefghi.c", "abcdefghi.c" }, { "a.b.c", "a.b.c" },
        { "noext", "NOEXT" }, { ".gitignore", ".gitignore" }, { "makefile", "makefile" }, { "MAKEFILE", "MAKEFILE" },
        { "Makefile", "Makefile" }, { "GNUmakefile", "GNUmakefile" }, { "notes.", "NOTES." }, { "a+b.c", "a+b.c" },
        { "my file.c", "my file.c" }, { "x.html", "x.html" }, { "Makefile.am", "Makefile.am" }, { "readme.md", "README.MD" },
        { "a`b.c", "A`B.C" }, { "..", ".." }, { ".", "." }, { "sub/new.c", "sub/NEW.C" }, { "Sub/New.C", "Sub/New.C" },
        { "nodir/new.c", "nodir/new.c" }, { "", "" }, { "a/", "a/" }, { NULL, NULL } };
    char cwd[600], p[DE_PATH], q[200];
    int i, bad = 0;
    struct stat st;
    puts("0.10.1 review: names and their case");
    if (!getcwd(cwd, sizeof cwd))
        return;
    mkdir(path("RV"), 0777);
    mkdir(path("RV/sub"), 0777);
    if (chdir(path("RV")))
        return;
    for (i = 0; nm[i][0]; i++) {
        snprintf(p, sizeof p, "%s", nm[i][0]);
        ed_name_case(p);
        if (strcmp(p, nm[i][1])) {
            printf("        [%s] -> [%s], not [%s]\n", nm[i][0], p, nm[i][1]);
            bad++;
        }
    }
    CHECK("N4, N5: new names: 8.3 in capitals (Makefile... as typed), others as typed, an unreadable folder as typed", bad == 0);
    if (chdir(cwd)) {}
    mkdir(path("R2"), 0777);
    write_file("R2/notes.txt", "lower\n", -1);
    write_file("R2/NOTES.TXT", "UPPER\n", -1);
    write_file("R2/alpha.c", "la\n", -1);
    write_file("R2/ALPHA.C", "UA\n", -1);
    write_file("R2/Zeta.txt", "mixed\n", -1);
    write_file("R2/ZETA.TXT", "UPPERZ\n", -1);
    write_file("R2/ONLY.C", "only\n", -1);
    if (chdir(path("R2")))
        return;
    {
        static const char *const t2[][2] = { { "notes.txt", "lower" }, { "NOTES.TXT", "UPPER" }, { "alpha.c", "la" }, { "ALPHA.C", "UA" },
            { "Zeta.txt", "mixed" }, { "ZETA.TXT", "UPPERZ" }, { NULL, NULL } };
        bad = 0;
        for (i = 0; t2[i][0]; i++) {
            fresh();
            ed_open(t2[i][0], 0);
            if (strcmp(base_name(files[cur]->path), t2[i][0]) || strcmp(files[cur]->ln[0].s, t2[i][1]))
                bad++;
        }
        CHECK("N1: two names differing in case: the one typed exactly is opened", bad == 0);
    }
    fresh();
    ed_open("notes.txt", 0);
    run();
    CHECK("N7: notes.txt and NOTES.TXT both there: opening one says DOS reaches only one of them", strstr(row_text(24), "in another case") != NULL);
    type("z");
    keys(2, DK_F2, 'n');
    run();
    CHECK("...and F2 asks first (DOSBox-X may write the other); No writes nothing", file_is("R2/notes.txt", "lower\n", -1) && file_is("R2/NOTES.TXT", "UPPER\n", -1));
    fresh();
    ed_open("zeta.txt", 0);
    CHECK("N3: two or more in another case, none exact: as typed (a new file, nothing of theirs read)", !strcmp(base_name(files[cur]->path), "zeta.txt") && files[cur]->n == 1 && !files[cur]->ln[0].len);
    fresh();
    ed_open("only.c", 0);
    CHECK("N2: one in another case, none exact: that one", !strcmp(base_name(files[cur]->path), "ONLY.C") && !strcmp(files[cur]->ln[0].s, "only"));
    /* N6: Save as names the file it will replace, as the folder spells it; nothing else is written */
    fresh();
    type("NEW");
    keys(2, KM_ALT | 'F', 'a');
    type("ALPHA.C\n");
    run();
    CHECK("N6: Save as ALPHA.C (both cases there): the question names ALPHA.C", t_snapped && snap_has("ALPHA.C exists") && snap_has("Replace"));
    fresh();
    type("NEW");
    keys(2, KM_ALT | 'F', 'a');
    type("ALPHA.C\nyy");
    run();
    CHECK("...Yes, and Yes to N7's question: ALPHA.C written, alpha.c untouched", file_is("R2/ALPHA.C", "NEW\r\n", -1) && file_is("R2/alpha.c", "la\n", -1));
    write_file("R2/ALPHA.C", "UA\n", -1);
    fresh();
    type("NEW");
    keys(2, KM_ALT | 'F', 'a');
    type("only.c\n");
    run();
    CHECK("...Save as only.c (ONLY.C there): the question names ONLY.C", t_snapped && snap_has("ONLY.C exists"));
    fresh();
    ed_open("alpha.c", 0);
    type("E1");
    keys(2, KM_ALT | 'F', 'a');
    for (i = 0; i < 40; i++)
        key(DK_BACKSPACE);
    type("ALPHA.C\n");
    run();
    CHECK("alpha.c open, Save as ALPHA.C, which is another file here: asked, naming ALPHA.C", t_snapped && snap_has("ALPHA.C exists"));
    CHECK("...not answered Yes: neither written", file_is("R2/alpha.c", "la\n", -1) && file_is("R2/ALPHA.C", "UA\n", -1));
    remove("ALPHA.C");
    fresh();
    ed_open("alpha.c", 0);
    type("E2");
    keys(2, KM_ALT | 'F', 'a');
    for (i = 0; i < 40; i++)
        key(DK_BACKSPACE);
    type("ALPHA.C\n");
    run();
    CHECK("N2 with its own file: alpha.c open, ALPHA.C typed, only alpha.c there: it is alpha.c (one file to DOS), saved, nothing made",
          file_is("R2/alpha.c", "E2la\n", -1) && stat("ALPHA.C", &st) != 0);
    write_file("R2/ALPHA.C", "UA\n", -1);
    /* M5: a copy by an older DE under the lower-case name */
    mkdir("OLD", 0777);
    write_file("R2/OLD/STATS.C", "disk\n", -1);
    {
        char full[DE_PATH];
        plat_fullpath("OLD/STATS.C", full);
        snprintf(q, sizeof q, "R2/OLD/stats.c~");
        make_copy(q, full, "recovered");
        set_mtime("R2/OLD/STATS.C", 1000000000L);
        set_mtime(q, 1000000100L);
    }
    fresh();
    key('o');
    ed_open("OLD/stats.c", 0);
    run();
    CHECK("M5: an old copy stats.c~ beside STATS.C is found and offered", !strcmp(base_name(files[cur]->path), "STATS.C") && text_is("recovered"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    if (chdir(cwd)) {}
}

/* I1, M2: a failed build is no build; the flag is each project's. */
static void test_review_build_flag(void)
{
    puts("0.10.1 review: Ctrl-F9 after a failed build; one project's save");
    mkdir(path("FB"), 0777);
    write_file("FB/project.ini", "[project]\nname = fb\nbuild_on = dos\nbuild = echo b >> BUILDS.TXT; exit 1\noutput = MAIN.EXE\nrun = echo r >> RUNS.TXT\n", -1);
    write_file("FB/MAIN.C", "int main(void) { return 0; }\n", -1);
    write_file("FB/MAIN.EXE", "MZ", -1);
    remove(path("FB/BUILDS.TXT"));
    remove(path("FB/RUNS.TXT"));
    set_mtime("FB/project.ini", 999999000L);
    fresh();
    ed_open(path("FB/MAIN.C"), 0);
    type("x");
    keys(1, DK_F2);
    run();
    set_mtime("FB/MAIN.C", 1000000000L);
    set_mtime("FB/MAIN.EXE", 1000000100L);
    keys(2, KM_CTRL | DK_F9, DK_ESC);
    run();
    keys(2, KM_CTRL | DK_F9, DK_ESC);
    run();
    CHECK("I1: the build failed; Ctrl-F9 again builds again, and the old program never runs", file_is("FB/BUILDS.TXT", "b\nb\n", -1)
          && stat(path("FB/RUNS.TXT"), &(struct stat){0}) != 0);
    mkdir(path("PA"), 0777);
    mkdir(path("PB"), 0777);
    write_file("PA/project.ini", "[project]\nname = pa\n", -1);
    write_file("PA/A.C", "a\n", -1);
    write_file("PB/project.ini", "[project]\nname = pb\nbuild_on = dos\nbuild = echo b >> BUILDS.TXT\noutput = MAIN.EXE\nrun = echo r >> RUNS.TXT\n", -1);
    write_file("PB/MAIN.C", "m\n", -1);
    write_file("PB/MAIN.EXE", "MZ", -1);
    remove(path("PB/BUILDS.TXT"));
    remove(path("PB/RUNS.TXT"));
    set_mtime("PB/project.ini", 999999000L);
    set_mtime("PB/MAIN.C", 1000000000L);
    set_mtime("PB/MAIN.EXE", 1000000100L);
    fresh();
    ed_open(path("PB/MAIN.C"), 0);
    keys(1, KM_CTRL | DK_F9);              /* (PB: nothing saved; FB's flag is FB's) */
    run();
    ed_open(path("PA/A.C"), 0);
    type("y");
    keys(1, DK_F2);
    run();
    ed_open(path("PB/MAIN.C"), 0);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("M2: a save in another project does not make this one build", stat(path("PB/BUILDS.TXT"), &(struct stat){0}) != 0
          && file_is("PB/RUNS.TXT", "r\nr\n", -1));
}

/* I2, I3, I4, M1: the messages' list and marks */
static void test_review_messages(void)
{
    char *a[4], opt[700];
    int i, r, found;
    FILE *f;
    puts("0.10.1 review: the messages' list, long messages, marks");
    mkdir(path("LM"), 0777);
    write_file("LM/MAIN.C", "a\nb\nc\nd\ne\nf\ng\nh\n", -1);
    f = fopen(path("LM/BUILD.LOG"), "w");
    for (i = 1; i <= 30; i++)
        fprintf(f, "MAIN.C:%d:1: warning: short %d\n", i % 8 + 1, i);
    fprintf(f, "MAIN.C:2:1: error: ");
    for (i = 0; i < 60; i++)
        fprintf(f, "word%02d std::vector<int> ", i);
    fprintf(f, "THEEND\n");
    fclose(f);
    a[0] = "DE";
    a[1] = "+2:1";
    a[2] = path("LM/MAIN.C");
    snprintf(opt, sizeof opt, "/LOG:%s", path("LM/BUILD.LOG"));
    a[3] = opt;
    fresh();
    ed_open_args(4, a);
    run();
    CHECK("I4: a 1,500-character line is one message, not pieces", msgs_count(M_ERROR) == 1 && msgs_count(M_WARNING) == 30
          && msgs_count(M_TEXT) == 0);
    keys(2, DK_F7, DK_END);
    run();
    CHECK("I2, I4: the long one lit at the end of the list: shown from its start, all of it scrolled to with Right",
          t_snapped && snap_has("word00"));
    keys(2, DK_F7, DK_END);
    for (i = 0; i < 20; i++)
        key(DK_RIGHT);
    run();
    CHECK("...Right brings its end into the window", t_snapped && snap_has("THEEND"));
    f = fopen(path("LM/BUILD.LOG"), "w");
    fprintf(f, "MAIN.C:1:1: error: aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj kkkk llll mmmm nnnn oooo pppp qqqq rrrr ssss tttt uuuu vvvv wwww\n"
            "MAIN.C:3:1: error: three\nMAIN.C:5:1: error: five\nMAIN.C:7:1: error: seven\n");
    fclose(f);
    a[1] = "+1:1";
    fresh();
    ed_open_args(4, a);
    keys(1, DK_F7);
    run();
    for (r = 2, found = -1; r < 12; r++)
        if (strstr(snap_row(r), "five"))
            found = r;
    keys(1, DK_F7);
    mouse_ev(M_PRESS, found, 20);
    run();
    CHECK("I3: a click on 'five', below the wrapped lit message, goes to line 5", found > 0 && files[cur]->cy == 4);
    keys(2, DK_F7, DK_HOME);
    mouse_ev(M_PRESS, 3, 20);          /* the lit one's second row */
    run();
    CHECK("...a click on the lit message's second row goes to it (line 1)", files[cur]->cy == 0);
    write_file("LM/BUILD.LOG", "MAIN.C:2:1: error: two\nMAIN.C:4:1: error: four\nMAIN.C:6:1: error: six\n", -1);
    a[1] = "+2:1";
    fresh();
    ed_open_args(4, a);
    run();
    type("X");
    run();
    CHECK("M1: edited, line 2's mark goes", msgs_at(files[cur], 1) == NULL);
    keys(1, KM_CTRL | 'Z');
    run();
    CHECK("...undone: it is back", msgs_at(files[cur], 1) != NULL);
    type("X");
    keys(2, DK_F8, KM_SHIFT | DK_F8);
    run();
    CHECK("...F8 and Shift-F8 pass over a message seen to", files[cur]->cy == 5);
    a[1] = "+4:1";
    fresh();
    ed_open_args(4, a);
    run();
    keys(2, DK_HOME, DK_ENTER);
    run();
    CHECK("M1: Enter at the start of an error's line: the mark goes down with its text", msgs_at(files[cur], 4) != NULL && msgs_at(files[cur], 3) == NULL);
    write_file("LM/MAIN.C", "a\nb  \nc\n", -1);
    write_file("LM/BUILD.LOG", "MAIN.C:2:1: error: two\n", -1);
    a[1] = "+2:1";
    fresh();
    opt_trim = 1;
    ed_open_args(4, a);
    type("");
    keys(1, KM_CTRL | 'S');
    run();
    opt_trim = 0;
    CHECK("M1: trimming line ends on save keeps the mark", msgs_at(files[cur], 1) != NULL);
    msgs_clear(NULL);
}

/* ---- the second fix round of 0.10.1: the re-review's scenarios ------------ */

extern char t_alias[2][64];

/* NEW-1, N6: Save as asks whenever the name is taken as DOS sees it: listed
 * in any case, or opened as it is (t_alias stands for DOS taking a short
 * alias, or a name cut to 8.3, as another file's). */
static void save_as(const char *name, const char *answer)
{
    fresh();
    type("NEW");
    keys(2, KM_ALT | 'F', 'a');
    type(name);
    key(DK_ENTER);
    if (answer)
        type(answer);
    run();
}

static void test_fix2_save_as(void)
{
    puts("0.10.1 second round: Save as asks whenever DOS would replace a file (NEW-1)");
    mkdir(path("S1"), 0777);
    write_file("S1/longfilename.c", "long\n", -1);
    write_file("S1/NOTES", "notes\n", -1);
    write_file("S1/LONGFILE.C", "cut\n", -1);
    write_file("S1/STATS.C", "stats\n", -1);
    if (chdir(path("S1")))
        return;
    strcpy(t_alias[0], "LONGFI~1.C");
    strcpy(t_alias[1], "longfilename.c");
    save_as("LONGFI~1.C", NULL);
    CHECK("a short alias of a long name there: \"LONGFI~1.C exists. Replace it?\"", t_snapped && snap_has("LONGFI~1.C exists"));
    save_as("LONGFI~1.C", "n");
    CHECK("...No: nothing written", file_is("S1/longfilename.c", "long\n", -1) && access("LONGFI~1.C", F_OK) != 0);
    strcpy(t_alias[0], "NOTES.");
    strcpy(t_alias[1], "NOTES");
    save_as("notes.", NULL);
    CHECK("notes. typed, NOTES there: asked, the name as typed", t_snapped && snap_has("notes. exists"));
    strcpy(t_alias[0], "longfilename.c");   /* long names off: DOS cuts it to LONGFILE.C */
    strcpy(t_alias[1], "LONGFILE.C");
    save_as("longfilename.c", NULL);
    CHECK("long names off, longfilename.c typed beside LONGFILE.C: asked", t_snapped && snap_has("longfilename.c exists"));
    t_alias[0][0] = 0;
    save_as("longfilename.c", NULL);
    CHECK("the very name: asked, as listed", t_snapped && snap_has("longfilename.c exists"));
    save_as("stats.c", NULL);
    CHECK("another case of a listed name: asked, as the folder spells it", t_snapped && snap_has("STATS.C exists"));
    save_as("fresh.c", NULL);
    CHECK("a name nothing has: not asked, saved (as FRESH.C)", !(t_snapped && snap_has("exists")) && file_is("S1/FRESH.C", "NEW\r\n", -1));
    if (chdir(dir)) {}
}

/* NEW-2, NEW-3: a recovery copy is found by a look-up only (never put in
 * capitals), and is a file's only when its owner is that file for sure. */
static void test_fix2_copies(void)
{
    char lo[DE_PATH], up[DE_PATH], f[DE_PATH];
    puts("0.10.1 second round: recovery copies of twins, of lower-case names (NEW-2, NEW-3)");
    opt_recover = 1;
    mkdir(path("C2"), 0777);
    write_file("C2/notes.txt", "lower\n", -1);
    write_file("C2/NOTES.TXT", "UPPER\n", -1);
    plat_fullpath(path("C2/notes.txt"), lo);
    plat_fullpath(path("C2/NOTES.TXT"), up);
    make_copy("C2/notes.tx~", lo, "lower unsaved");
    fresh();
    key('k');
    ed_open(up, 0);
    run();
    CHECK("NEW-2: notes.tx~ (notes.txt's) is not offered to its twin NOTES.TXT", strstr(files[cur]->ln[0].s, "UPPER") != NULL);
    CHECK("...and not deleted: it stays on disk", exists_f("C2/notes.tx~"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    fresh();
    key('k');
    ed_open(lo, 0);
    run();
    CHECK("T-2: nor to notes.txt, its owner, while the twin is there (DOS may show the twin's text): no question",
          strstr(files[cur]->ln[0].s, "lower") == files[cur]->ln[0].s + 1 && starts_rec("C2/notes.tx~", "lower unsaved"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    fresh();
    ed_open(lo, 0);
    run();
    CHECK("...the twin warning says the copy was left alone", strstr(row_text(24), "twin") && strstr(row_text(24), "recovery copy notes.tx~ left alone"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("C2/notes.tx~"));
    /* the owner spelt otherwise: one candidate, it is that file's; two, nobody's */
    make_copy("C2/NOTES.TX~", lo, "spelt otherwise");
    fresh();
    key('k');
    ed_open(up, 0);
    run();
    CHECK("a copy naming notes.txt, as NOTES.TX~, twins there: not NOTES.TXT's, left alone",
          strstr(files[cur]->ln[0].s, "UPPER") != NULL && exists_f("C2/NOTES.TX~"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("C2/NOTES.TX~"));
    remove(path("C2/notes.txt"));
    make_copy("C2/NOTES.TX~", lo, "spelt otherwise");
    fresh();
    key('o');
    ed_open(up, 0);
    run();
    CHECK("...no twin: the copy naming notes.txt is NOTES.TXT's (DOS's one file)", text_is("spelt otherwise"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("C2/NOTES.TX~"));
    /* NEW-3: low.c with only low.c$; Readme.txt with Readme.tx$ */
    write_file("C2/low.c", "low\n", -1);
    plat_fullpath(path("C2/low.c"), f);
    make_copy("C2/low.c$", f, "low dollar");
    fresh();
    key('o');
    ed_open(f, 0);
    run();
    CHECK("NEW-3: low.c's low.c$ is rescued and offered (no capitals in a look-up)", text_is("low dollar") && exists_f("C2/low.c~") && !exists_f("C2/LOW.C~"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("C2/low.c~"));
    write_file("C2/Readme.txt", "r\n", -1);
    plat_fullpath(path("C2/Readme.txt"), f);
    make_copy("C2/Readme.tx$", f, "readme dollar");
    fresh();
    key('o');
    ed_open(f, 0);
    run();
    CHECK("...Readme.txt's Readme.tx$ too", text_is("readme dollar"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("C2/Readme.tx~"));
    write_file("C2/STATS.C", "s\n", -1);
    plat_fullpath(path("C2/STATS.C"), f);
    make_copy("C2/stats.c$", f, "older dollar");
    fresh();
    key('o');
    ed_open(f, 0);
    run();
    CHECK("...STATS.C with an older DE's stats.c$: found as the folder spells it, offered", text_is("older dollar"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("C2/STATS.C~"));
    remove(path("C2/stats.c$"));
    opt_recover = 0;
}

/* NEW-6, NEW-7 and N5: open already; the twin's warning; No to the twin. */
static void test_fix2_open(void)
{
    char p[DE_PATH];
    int n;
    puts("0.10.1 second round: one file, one buffer; twins said (NEW-6, NEW-7, N5)");
    mkdir(path("O2"), 0777);
    write_file("O2/notes.txt", "lower\n", -1);
    write_file("O2/NOTES.TXT", "UPPER\n", -1);
    write_file("O2/afile", "x\n", -1);
    if (chdir(path("O2")))
        return;
    fresh();
    ed_open("long_new_name.c", 0);
    n = nfiles;
    ed_open("Long_New_Name.c", 0);
    CHECK("NEW-6: long_new_name.c, then Long_New_Name.c (one file to DOS): one buffer", nfiles == n && !strcmp(base_name(files[cur]->path), "long_new_name.c"));
    fresh();
    ed_open("notes.txt", 0);
    n = nfiles;
    ed_open("NOTES.TXT", 0);
    CHECK("...twins the folder lists both of: two buffers, each its own", nfiles == n + 1 && !strcmp(files[cur]->ln[0].s, "UPPER"));
    fresh();
    ed_open("Notes.txt", 0);
    run();
    CHECK("NEW-7: a new name with twins there: the twin warning stays on the status line", strstr(row_text(24), "twin") != NULL);
    fresh();
    ed_open("notes.txt", 0);
    type("z");
    keys(2, DK_F2, 'n');
    run();
    CHECK("...No to the twin question: the status line says not saved, and why", strstr(row_text(24), "Not saved") && strstr(row_text(24), "twin"));
    CHECK("...nothing written", file_is("O2/notes.txt", "lower\n", -1) && file_is("O2/NOTES.TXT", "UPPER\n", -1));
    fresh();
    ed_open("notes.txt", 0);
    type("z");
    key(DK_F2);
    run();
    CHECK("T-1: the twin question says one of the two may be replaced or lost, No first", t_snapped && snap_has("replaced or lost"));
    snprintf(p, sizeof p, "afile/new.c");
    ed_name_case(p);
    CHECK("N5: a folder that can't be read (here: a file): the name as typed", !strcmp(p, "afile/new.c"));
    snprintf(p, sizeof p, "notes.txt/new.c");
    ed_name_case(p);
    CHECK("...notes.txt/new.c as typed too", !strcmp(p, "notes.txt/new.c"));
    if (chdir(dir)) {}
}

/* NEW-4, NEW-5: a message of 1,999 and of 2,001 characters, whole at 80
 * columns; a deleted marked line, then Ctrl-Z. */
static void long_log(int len, const char *end)
{
    FILE *f = fopen(path("L2/BUILD.LOG"), "w");
    char s[2100];
    int n = 0;
    len -= 11;                         /* "MAIN.C(2): " */
    while (n + 33 + (int)strlen(end) + 1 <= len)
        n += snprintf(s + n, sizeof s - n, "%s ", "abcdefghijklmnopqrstuvwxyz012345");   /* words of 32: one a row */
    while (n + (int)strlen(end) + 1 < len)
        s[n++] = 'x';
    n += snprintf(s + n, sizeof s - n, " %s", end);
    fprintf(f, "MAIN.C:2:1: error: %s\n", s);   /* listed as MAIN.C(2): s, len characters */
    fclose(f);
}

static void test_fix2_messages(void)
{
    char *a[4], opt[700], main_c[700];
    int i;
    puts("0.10.1 second round: 2,000 characters at 80 columns; a deleted line's mark (NEW-4, NEW-5)");
    mkdir(path("L2"), 0777);
    write_file("L2/MAIN.C", "a\nb\nc\nd\ne\nf\ng\nh\n", -1);
    a[0] = "DE";
    a[1] = "+2:1";
    snprintf(main_c, sizeof main_c, "%s", path("L2/MAIN.C"));   /* (path's buffers are reused) */
    a[2] = main_c;
    snprintf(opt, sizeof opt, "/LOG:%s", path("L2/BUILD.LOG"));
    a[3] = opt;
    long_log(1999, "THEEND");
    fresh();
    ed_open_args(4, a);
    run();
    CHECK("a 1,999-character message, words of 32: one message, all of it kept", msgs_count(M_ERROR) == 1 && msgs_at(files[cur], 1) && strstr(msgs_at(files[cur], 1)->text, "THEEND") != NULL);
    keys(1, DK_F7);
    for (i = 0; i < 400; i++)
        key(DK_RIGHT);
    run();
    CHECK("NEW-4: ...Right brings its end into the window at 80 columns", t_snapped && snap_has("THEEND"));
    long_log(2001, "ENDMARK123");
    fresh();
    ed_open_args(4, a);
    run();
    keys(1, DK_F7);
    for (i = 0; i < 400; i++)
        key(DK_RIGHT);
    run();
    CHECK("...a 2,001-character one: cut at 2,000 with ..., and that end is shown", t_snapped && snap_has("ENDMAR..."));
    write_file("L2/BUILD.LOG", "MAIN.C:2:1: error: two\nMAIN.C:4:1: error: four\nMAIN.C:6:1: error: six\n", -1);
    a[1] = "+4:1";
    fresh();
    ed_open_args(4, a);
    run();
    keys(2, KM_CTRL | 'K', KM_CTRL | 'Z');
    run();
    CHECK("NEW-5: line 4 (an error's) cut, then Ctrl-Z: its mark is back on it", msgs_at(files[cur], 3) != NULL && msgs_at(files[cur], 4) == NULL);
    {
        int at[3];
        for (i = 0; i < 3; i++) {
            key(DK_F8);
            run();
            at[i] = files[cur]->cy;
        }
        CHECK("...F8 from it stops at 6, 2, 4 (none passed over)", at[0] == 5 && at[1] == 1 && at[2] == 3);
    }
    keys(3, KM_CTRL | 'A', KM_CTRL | 'X', KM_CTRL | 'Z');
    run();
    CHECK("...everything cut, then Ctrl-Z: all three marks back", msgs_at(files[cur], 1) && msgs_at(files[cur], 3) && msgs_at(files[cur], 5));
    keys(2, KM_CTRL | DK_HOME, DK_ENTER);
    run();
    keys(3, DK_DOWN, DK_HOME, DK_ENTER);
    run();
    CHECK("...Enter at the start of line 2 still takes its mark down with it", msgs_at(files[cur], 3) != NULL && msgs_at(files[cur], 2) == NULL);
}

/* M7: a frame outside the project (a library's file) is not the place. */
static void test_fix2_outside_frame(void)
{
    char pathv[1400], *old = getenv("PATH") ? strdup(getenv("PATH")) : NULL, sh[1200];
    puts("0.10.1 second round: a crash's frame outside the project is passed over");
    mkdir(path("CR/BIN2"), 0777);
    write_file("LIBFILE.C", "1\n2\n3\n", -1);
    snprintf(sh, sizeof sh, "#!/bin/sh\nwhile [ $# -gt 1 ]; do case $1 in -o) out=$2; shift;; -i) shift;; esac; shift; done\n"
             "printf 'Call frame traceback EIPs:\\n  0x00001000 lib+1, file %s, line 3\\n  0x000034f3 main+51, file %%s, line 5\\n' \"$PWD/MAIN.C\" > \"$out\"\n",
             path("LIBFILE.C"));
    write_file("CR/BIN2/symify", sh, -1);
    chmod(path("CR/BIN2/symify"), 0755);
    snprintf(pathv, sizeof pathv, "%s:%s", path("CR/BIN2"), old ? old : "/bin:/usr/bin");
    setenv("PATH", pathv, 1);
    set_mtime("CR/MAIN.C", 1000000000L);
    set_mtime("CR/MAIN.EXE", 1000000100L);
    strcpy(t_user_text, "Exiting due to signal SIGSEGV\nCall frame traceback EIPs:\n  0x00001000\n  0x000034f3\n");
    fresh();
    ed_open(path("CR/MAIN.C"), 0);
    keys(1, KM_CTRL | DK_F9);
    run();
    CHECK("the first frame in LIBFILE.C (outside): the place is MAIN.C, line 5", strstr(row_text(24), "MAIN.C") && strstr(row_text(24), "line 5")
          && strstr(base_name(files[cur]->path), "MAIN.C") && files[cur]->cy == 4);
    t_user_text[0] = 0;
    if (old) setenv("PATH", old, 1);
    free(old);
}

/* ---- 0.10.2: from the second round of walk-throughs ------------------------ */

/* 1 (expert N1): a save writes into the file by the name it was read from;
 * it never removes a name and renames onto it. Here another name for the
 * same file (a hard link) stands for DOSBox-X giving, for one name, a file
 * other than the one its listing shows: the save must reach the file
 * itself, and leave every other directory entry alone. */
static void test_save_in_place(void)
{
    struct stat a, b;
    puts("0.10.2: a save writes in place, after a whole recovery copy");
    mkdir(path("SP"), 0777);
    write_file("SP/A.C", "old\n", -1);
    remove(path("SP/LINK.C"));
    if (link(path("SP/A.C"), path("SP/LINK.C")))
        return;
    stat(path("SP/A.C"), &a);
    fresh();
    ed_open(path("SP/A.C"), 0);
    type("new ");
    key(DK_F2);
    run();
    stat(path("SP/A.C"), &b);
    CHECK("the file itself is written (same file: its other name sees the new text)", file_is("SP/LINK.C", "new old\n", -1) && a.st_ino == b.st_ino);
    CHECK("...no .$$$, the safety copy (A.C~) gone after, and the status line says saved", !exists_f("SP/A.$$$") && !exists_f("SP/A.C~")
          && strstr(row_text(24), "Saved A.C"));
    /* a symbolic link stays a link: nothing removed, nothing renamed */
    write_file("SP/REAL.C", "r\n", -1);
    remove(path("SP/SYM.C"));
    if (symlink("REAL.C", path("SP/SYM.C")))
        return;
    fresh();
    ed_open(path("SP/SYM.C"), 0);
    type("x");
    key(DK_F2);
    run();
    CHECK("...a name that is a link stays a link, its file written", lstat(path("SP/SYM.C"), &b) == 0 && S_ISLNK(b.st_mode) && file_is("SP/REAL.C", "xr\n", -1));
    /* the file can't be written: the text is whole in its recovery copy,
     * which DE offers when the file is opened next */
    opt_recover = 1;
    write_file("SP/RO.C", "ro\n", -1);
    fresh();
    ed_open(path("SP/RO.C"), 0);
    type("y");
    remove(path("SP/RO.C"));
    mkdir(path("SP/RO.C"), 0777);      /* (a folder by its name: can't be opened for writing, even by root) */
    keys(2, DK_F2, 'k');               /* (changed on disk: Keep mine) */
    run();
    CHECK("...a file that can't be written: the text is whole in its recovery copy RO.C~, and the status line names it",
          starts_rec("SP/RO.C~", "yro") && strstr(row_text(24), "RO.C~") && !exists_f("SP/RO.$$$"));
    rmdir(path("SP/RO.C"));
    write_file("SP/RO.C", "ro\n", -1);
    fresh();
    key('o');
    ed_open(path("SP/RO.C"), 0);
    run();
    CHECK("...opened again: the copy is offered, and Open it gives the text", text_is("yro"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("SP/RO.C~"));
    /* MAIN.C and MAIN.H failing: each its own copy (no shared MAIN.$$$) */
    write_file("SP/M.C", "c\n", -1);
    write_file("SP/M.H", "h\n", -1);
    fresh();
    ed_open(path("SP/M.C"), 0);
    type("C");
    run();
    ed_open(path("SP/M.H"), 0);
    type("H");
    run();
    remove(path("SP/M.C"));
    mkdir(path("SP/M.C"), 0777);
    remove(path("SP/M.H"));
    mkdir(path("SP/M.H"), 0777);
    keys(2, 'k', 'k');                 /* (changed on disk, both: Keep mine) */
    ed_save_all();
    run();
    CHECK("M.C and M.H both fail in one Save all: M.C~ and M.H~ hold each its own text", starts_rec("SP/M.C~", "Cc") && starts_rec("SP/M.H~", "Hh"));
    rmdir(path("SP/M.H"));
    write_file("SP/M.H", "h\n", -1);
    keys(2, 'k', 'k');
    ed_save_all();
    run();
    CHECK("...Save all again, M.H writable now: M.H saved, its copy gone; M.C's copy untouched",
          file_is("SP/M.H", "Hh\n", -1) && !exists_f("SP/M.H~") && starts_rec("SP/M.C~", "Cc"));
    rmdir(path("SP/M.C"));
    fresh();
    remove(path("SP/M.C~"));
    /* the copy can't be written (a full disk): the file is not touched */
    write_file("SP/D.C", "disk\n", -1);
    fresh();
    ed_open(path("SP/D.C"), 0);
    type("x");
    rec_test_kill = 3;                 /* (write_copy fails) */
    key(DK_F2);
    run();
    rec_test_kill = 0;
    CHECK("the recovery copy can't be written: the file is not touched, and the status line says why",
          file_is("SP/D.C", "disk\n", -1) && strstr(row_text(24), "not touched") && buf_modified(files[cur]));
    /* a kill in the middle of the write: the file cut short, the copy whole */
    save_test_cut = 1;
    key(DK_F2);
    run();
    save_test_cut = 0;
    fresh();                           /* (as if DE had died there and started again) */
    key('o');
    ed_open(path("SP/D.C"), 0);
    run();
    CHECK("...a save cut short (the file emptied): the next open offers the copy, whole", text_is("xdisk"));
    keys(2, KM_CTRL | 'W', 'n');
    run();
    remove(path("SP/D.C~"));
    /* F-1: after a failed write the copy is the only whole text: No to
     * "Save the changes?" (Close, Exit) leaves it, offered next time */
    write_file("SP/E.C", "eee\n", -1);
    fresh();
    ed_open(path("SP/E.C"), 0);
    type("q");
    save_test_cut = 1;
    key(DK_F2);
    run();
    save_test_cut = 0;
    keys(2, KM_CTRL | 'W', 'n');
    run();
    CHECK("F-1: a failed write, then Close and No: the copy stays, and the status line says so",
          starts_rec("SP/E.C~", "qeee") && strstr(row_text(24), "E.C~"));
    fresh();
    key('o');
    ed_open(path("SP/E.C"), 0);
    run();
    CHECK("...offered at the next open", text_is("qeee"));
    save_test_cut = 1;
    key(DK_F2);
    run();
    save_test_cut = 0;
    keys(2, KM_ALT | 'X', 'n');
    run();
    running = 1;
    CHECK("...a failed write again, then Exit and No: the copy stays", starts_rec("SP/E.C~", "qeee"));
    fresh();
    key('o');
    ed_open(path("SP/E.C"), 0);
    run();
    CHECK("...offered at the next start", text_is("qeee"));
    keys(1, DK_F2);
    run();
    CHECK("...saved at last: the file has it, the copy goes", (file_is("SP/E.C", "qeee\n", -1) || file_is("SP/E.C", "qeee\r\n", -1)) && !exists_f("SP/E.C~"));
    /* F-3: Save as to a new name, no name free for the new copy: the old copy stays */
    write_file("SP/F.C", "f\n", -1);
    fresh();
    ed_open(path("SP/F.C"), 0);
    type("w");
    run();
    idle_after(40000);
    CHECK("F-3: F.C's periodic copy is there", starts_rec("SP/F.C~", "wf"));
    {
        char nm[40];
        int k;
        write_file("SP/G.C~", "mine\n", -1);
        for (k = 0; k < 10; k++) {
            snprintf(nm, sizeof nm, "SP/G.C%d~", k);
            write_file(nm, "mine\n", -1);
        }
        keys(2, KM_ALT | 'F', 'a');
        type(path("SP/G.C"));
        key(DK_ENTER);
        run();
        CHECK("...Save as G.C, every copy name of G.C taken: not saved, and F.C's copy still there",
              access(path("SP/G.C"), F_OK) != 0 && starts_rec("SP/F.C~", "wf"));
        remove(path("SP/G.C~"));
        for (k = 0; k < 10; k++) {
            snprintf(nm, sizeof nm, "SP/G.C%d~", k);
            remove(path(nm));
        }
    }
    keys(2, KM_CTRL | 'W', 'n');
    run();
    /* F-2: with Keep recovery copies off, the copy is not offered: the message says to open it */
    opt_recover = 0;
    write_file("SP/H.C", "h\n", -1);
    fresh();
    ed_open(path("SP/H.C"), 0);
    type("z");
    save_test_cut = 1;
    key(DK_F2);
    run();
    save_test_cut = 0;
    CHECK("F-2: copies off, a failed write: the status line says to open H.C~ as a file", strstr(row_text(24), "H.C~") && strstr(row_text(24), "open it"));
    remove(path("SP/H.C~"));
    opt_recover = 0;
    /* a buffer that is a .$$$ file is saved like any other */
    write_file("SP/OLD.$$$", "dollars\n", -1);
    fresh();
    ed_open(path("SP/OLD.$$$"), 0);
    type("z");
    key(DK_F2);
    run();
    CHECK("a .$$$ file of the user's: saved, there after (S-2)", file_is("SP/OLD.$$$", "zdollars\n", -1));
    /* In DOSDev, DOSBox-X's listing of a folder can be older than the
     * folder: DE has it read again (RESCAN) where a name is chosen. */
    t_rescans = 0;
    setenv("DOSDEV_BACK", "1", 1);
    fresh();
    t_ms += 5000;
    ed_open(path("SP/A.C"), 0);
    CHECK("from DOSDev: the drive read again before a file is opened", t_rescans == 1);
    type("z");
    t_ms += 5000;
    key(DK_F2);
    run();
    CHECK("...not for a plain F2 (in place, by the name it read: nothing to look up)", t_rescans == 1);
    t_ms += 5000;
    keys(2, KM_ALT | 'F', 'a');
    type(path("SP/A2.C"));
    key(DK_ENTER);
    run();
    CHECK("...but for Save as", t_rescans == 2);
    t_ms += 300;
    ed_open(path("SP/A.C"), 0);
    CHECK("...and not twice within a second", t_rescans == 2);
    unsetenv("DOSDEV_BACK");
    t_ms += 5000;
    ed_open(path("SP/REAL.C"), 0);
    CHECK("...not outside DOSDev (real DOS has no such cache)", t_rescans == 2);
}

/* 5 (expert 7): Save as onto a name there: No is lit; Enter writes nothing. */
static void test_replace_no_first(void)
{
    puts("0.10.2: Save as's Replace question has No first");
    write_file("SP/MAIN.C", "mine\n", -1);
    fresh();
    type("other");
    keys(2, KM_ALT | 'F', 'a');
    type(path("SP/MAIN.C"));
    keys(2, DK_ENTER, DK_ENTER);
    run();
    CHECK("Enter on \"MAIN.C exists. Replace it?\" writes nothing", file_is("SP/MAIN.C", "mine\n", -1));
    fresh();
    type("other");
    keys(2, KM_ALT | 'F', 'a');
    type(path("SP/MAIN.C"));
    keys(2, DK_ENTER, 'y');
    run();
    CHECK("...Y replaces it", file_is("SP/MAIN.C", "other\r\n", -1) || file_is("SP/MAIN.C", "other\n", -1));
}

/* 3 (beginner 1, 2; expert 5): the linker's lines carry FILE:LINE (with
 * DOS's drive, or after the object's name); collect2's line is not the
 * error; Up and Down in the list pass over quoted source lines. */
static void test_linker_lines(void)
{
    char *a[4], opt[700], main_c[700], log[1600], lines[400];
    int i;
    puts("0.10.2: the linker's messages go to their lines; the list's Down skips quoted lines");
    mkdir(path("LK"), 0777);
    lines[0] = 0;
    for (i = 1; i <= 40; i++)
        snprintf(lines + strlen(lines), sizeof lines - strlen(lines), "l%d\n", i);
    write_file("LK/MAIN.C", lines, -1);
    write_file("LK/STATS.C", lines, -1);
    snprintf(log, sizeof log, "ld: STATS.O: in function `mean':\n"
             "%s:30: multiple definition of `mean'; MAIN.O:%s:10: first defined here\n"
             "collect2.exe: error: ld returned 1 exit status\n", path("LK/STATS.C"), path("LK/MAIN.C"));
    write_file("LK/BUILD.LOG", log, -1);
    snprintf(main_c, sizeof main_c, "%s", path("LK/MAIN.C"));
    snprintf(opt, sizeof opt, "/LOG:%s", path("LK/BUILD.LOG"));
    a[0] = "DE";
    a[1] = main_c;
    a[2] = opt;
    fresh();
    ed_open_args(3, a);
    run();
    CHECK("multiple definition: one error (collect2's line is not one), and a note for where it was first defined",
          msgs_count(M_ERROR) == 1 && msgs_count(M_NOTE) == 1);
    keys(2, DK_F7, DK_ENTER);
    run();
    CHECK("...Enter in the list on it goes to STATS.C, line 30", !strcmp(base_name(files[cur]->path), "STATS.C") && files[cur]->cy == 29);
    write_file("LK/BUILD.LOG", "ld: MAIN.O: in function `main':\nMAIN.C:18: undefined reference to `show'\n"
               "collect2.exe: error: ld returned 1 exit status\n", -1);
    fresh();
    ed_open_args(3, a);
    run();
    keys(2, DK_F7, DK_ENTER);
    run();
    CHECK("undefined reference: the error, and Enter goes to MAIN.C, line 18", msgs_count(M_ERROR) == 1
          && !strcmp(base_name(files[cur]->path), "MAIN.C") && files[cur]->cy == 17);
    snprintf(log, sizeof log, "MAIN.O:%s:12: multiple definition of `x'\n", path("LK/MAIN.C"));
    write_file("LK/BUILD.LOG", log, -1);
    fresh();
    ed_open_args(3, a);
    run();
    keys(2, DK_F7, DK_ENTER);
    run();
    CHECK("...the object's name before the place is passed over", files[cur]->cy == 11);
    snprintf(log, sizeof log, "%s:30: multiple definition of `mean(int, int)'; D:/ccd3hWzV.o:%s:10: first defined here\n",
             path("LK/STATS.C"), path("LK/MAIN.C"));
    write_file("LK/BUILD.LOG", log, -1);   /* (as DJGPP's ld wrote it in DOS: the object in TMP, on a drive) */
    fresh();
    ed_open_args(3, a);
    run();
    CHECK("...an object named with its drive (D:/ccd3hWzV.o:): the note is there too", msgs_count(M_ERROR) == 1 && msgs_count(M_NOTE) == 1);
    write_file("LK/BUILD.LOG", "MAIN.C:2:1: error: two\n    2 | l2\n      | ^\nMAIN.C:4:1: error: four\n    4 | l4\n      | ^~\n"
               "MAIN.C:6:1: error: six\n", -1);
    fresh();
    ed_open_args(3, a);
    run();
    keys(4, DK_F7, DK_HOME, DK_DOWN, DK_ENTER);
    run();
    CHECK("Down from the first error goes to the next one, over its quoted line and caret", files[cur]->cy == 3);
    keys(5, DK_F7, DK_END, DK_UP, DK_UP, DK_ENTER);
    run();
    CHECK("...Up twice from the last goes to the first", files[cur]->cy == 1);
}

/* 6 (expert N3): a build that adds to BUILD.LOG (Free Pascal's -Fe): DE
 * lists this build's messages only. */
static void test_log_appended(void)
{
    puts("0.10.2: a BUILD.LOG the build adds to: only this build's messages");
    mkdir(path("PL"), 0777);
    write_file("PL/project.ini", "[project]\nname = pl\nbuild_on = dos\nbuild = sh -c 'echo \"MAIN.PAS(3,1) Error: new one\" >> BUILD.LOG; exit 1'\n", -1);
    write_file("PL/MAIN.PAS", "a\nb\nc\nd\n", -1);
    write_file("PL/BUILD.LOG", "MAIN.PAS(1,1) Error: old one\nMAIN.PAS(2,1) Error: old two\n", -1);
    set_mtime("PL/BUILD.LOG", 1000000000L);
    fresh();
    ed_open(path("PL/MAIN.PAS"), 0);
    keys(2, DK_F9, DK_ESC);
    run();
    CHECK("the build added one error to two old ones: one error listed, line 3's", msgs_count(M_ERROR) == 1 && msgs_at(files[cur], 2) && !msgs_at(files[cur], 0));
    write_file("PL/project.ini", "[project]\nname = pl\nbuild_on = dos\nbuild = sh -c 'echo \"MAIN.PAS(4,1) Error: anew\" > BUILD.LOG; exit 1'\n", -1);
    fresh();
    ed_open(path("PL/MAIN.PAS"), 0);
    keys(2, DK_F9, DK_ESC);
    run();
    CHECK("...a build that writes it afresh: its message", msgs_count(M_ERROR) == 1 && msgs_at(files[cur], 3));
    fresh();
    ed_open(path("PL/MAIN.PAS"), 0);
    keys(2, DK_F9, DK_ESC);
    run();
    CHECK("...the same again, the log made afresh just as it was: its message, not \"MAIN.EXE wasn't made\" alone (L-1)",
          msgs_count(M_ERROR) == 1 && msgs_at(files[cur], 3));
    write_file("PL/project.ini", "[project]\nname = pl\nbuild_on = dos\n"
               "build = sh -c 'printf \"MAIN.PAS(4,1) Error: anew\\nMAIN.PAS(2,1) Error: more\\n\" > BUILD.LOG; exit 1'\n", -1);
    fresh();
    ed_open(path("PL/MAIN.PAS"), 0);
    keys(2, DK_F9, DK_ESC);
    run();
    CHECK("...afresh with one more error after the same first line: the new one listed (the first can't be told from an old one)",
          msgs_at(files[cur], 1) != NULL);
}

/* 8 (beginner 5): the entries a beginner meets first each show a line of use. */
static void test_ref_examples(void)
{
    static const char *const first[] = { "printf", "scanf", "fgets", "getch", "kbhit", "rand", "strlen", "strcmp", NULL };
    int i, bad = 0;
    const Ref *r;
    puts("0.10.2: the reference's first entries have an example");
    for (i = 0; first[i]; i++) {
        r = ref_find(L_C, first[i], (int)strlen(first[i]));
        if (!r || !strstr(r->desc, "Example: ")) {
            printf("        %s: no example\n", first[i]);
            bad++;
        }
    }
    CHECK("printf, scanf, fgets, getch, kbhit, rand, strlen, strcmp: each with an example", bad == 0);
    r = ref_find(L_C, "scanf", 5);
    CHECK("...scanf's shows the & (scanf(\"%d\", &n))", r && strstr(r->desc, "scanf(\"%d\", &n);"));
}

/* 4 (beginner 12, 13): a build's marks fade once their file is saved with
 * changes (they may be about a line that was only wrong because of
 * another); the next build clears them. A message too long for the bottom
 * line says F7 shows it whole. */
static void test_marks_fade(void)
{
    char *a[4], opt[700], main_c[700], log[600];
    unsigned char k[8];
    int i;
    puts("0.10.2: marks fade when their file is saved after a change; the bottom line's long message");
    mkdir(path("MF"), 0777);
    write_file("MF/MAIN.C", "a\nb\nc\nd\ne\n", -1);
    write_file("MF/BUILD.LOG", "MAIN.C:2:1: error: expected ';' before 'c'\nMAIN.C:3:1: error: 'c' undeclared\n", -1);
    snprintf(main_c, sizeof main_c, "%s", path("MF/MAIN.C"));
    snprintf(opt, sizeof opt, "/LOG:%s", path("MF/BUILD.LOG"));
    a[0] = "DE";
    a[1] = "+2:1";
    a[2] = main_c;
    a[3] = opt;
    fresh();
    ed_open_args(4, a);
    run();
    msgs_marks(files[cur], 0, 5, k);
    CHECK("two errors marked as the build said", k[1] == M_ERROR && k[2] == M_ERROR);
    keys(2, DK_END, ';');
    run();
    msgs_marks(files[cur], 0, 5, k);
    CHECK("...line 2 fixed: its mark goes, line 3's stays", k[1] == M_TEXT && k[2] == M_ERROR);
    key(DK_F2);
    run();
    msgs_marks(files[cur], 0, 5, k);
    CHECK("...saved: line 3's mark fades (the build was before the change)", k[2] == (M_STALE | M_ERROR));
    keys(1, DK_DOWN);
    run();
    CHECK("...on its line the bottom line says it is from before the save", strstr(row_text(24), "before your last save") != NULL);
    {
        int c = 0;
        for (i = 0; i < 4; i++)
            if ((t_screen[4 * t_cols + i] >> 8) == attr[A_MARKERR])
                c++;
        CHECK("...and its number is no longer drawn in the error colour", c == 0);
    }
    keys(2, KM_CTRL | DK_HOME, DK_F8);
    run();
    CHECK("...F8 still goes to it", files[cur]->cy == 2);
    fresh();
    ed_open_args(4, a);
    run();
    msgs_marks(files[cur], 0, 5, k);
    CHECK("...the next build's messages are new marks", k[1] == M_ERROR && k[2] == M_ERROR);
    snprintf(log, sizeof log, "MAIN.C:4:1: warning: format '%%d' expects argument of type 'int *', but argument 2 has type 'int' and that is the part that matters here [-Wformat=]\n");
    write_file("MF/BUILD.LOG", log, -1);
    a[1] = "+4:1";
    fresh();
    ed_open_args(4, a);
    run();
    CHECK("a message longer than the bottom line: it says F7 shows it whole", strstr(row_text(24), "F7 shows it all") != NULL);
}

/* 2 (DOSDev 0.21.2's incremental BUILD.BAT): its objects, in OBJ, are not
 * the project's text: Find in files leaves them out. */
static void test_obj_left_out(void)
{
    puts("0.10.2: OBJ (the incremental build's objects) left out of Find in files");
    mkdir(path("OB"), 0777);
    mkdir(path("OB/OBJ"), 0777);
    write_file("OB/project.ini", "[project]\nname = ob\n", -1);
    write_file("OB/MAIN.C", "int needle_two;\n", -1);
    write_file("OB/OBJ/MAIN.D", "OBJ/MAIN.O: MAIN.C needle_two.h\n", -1);
    write_file("OB/OBJ/NOTES.TXT", "needle_two\n", -1);
    fresh();
    ed_open(path("OB/MAIN.C"), 0);
    keys(1, KM_CTRL | KM_SHIFT | 'F');
    type("needle_two\n");
    run();
    CHECK("found in MAIN.C only, nothing in OBJ", msgs_count(M_FOUND) == 1);
    msgs_clear(NULL);
}

/* 2: DOSDev 0.21.2's incremental BUILD.BAT. It says what it did on lines of
 * its own (its exit code is not to be trusted under COMMAND.COM): a build
 * with nothing to do is a good one; DE says which build ran; Project >
 * Rebuild all (Shift-F9) gives it ALL. A BUILD.BAT without its marker is
 * built as before. (Here a shell script stands in for it.) */
static void test_incremental_build(void)
{
    puts("0.10.2: the incremental BUILD.BAT: nothing to do, which build ran, Rebuild all");
    mkdir(path("IB"), 0777);
    write_file("IB/project.ini", "[project]\nname = ib\nbuild_on = dos\nbuild = sh BUILD.BAT\noutput = MAIN.EXE\nrun = true\n", -1);
    write_file("IB/BUILD.BAT", "# @ECHO OFF (as BUILD-CONTRACT's, its last lines)\nREM dosdev-build: 2\n"
               "if [ \"$1\" = ALL ]; then echo gcc -c MAIN.C; touch MAIN.EXE; echo 'dosdev-build: ok, built MAIN.EXE, compiled 9 of 9 files'; exit 0; fi\n"
               "if [ -f NOTHING ]; then echo 'dosdev-build: ok, MAIN.EXE is up to date, nothing to compile (9 files)'; exit 0; fi\n"
               "if [ -f FAIL ]; then echo 'make: *** [OBJ/MAIN.O] Error 1'; echo 'dosdev-build: failed'; exit 0; fi\n"
               "touch MAIN.EXE; echo 'dosdev-build: ok, built MAIN.EXE, compiled 1 of 9 files'; exit 0\n", -1);
    write_file("IB/MAIN.C", "int main(void) { return 0; }\n", -1);
    write_file("IB/MAIN.EXE", "MZ", -1);
    write_file("IB/NOTHING", "", -1);
    set_mtime("IB/MAIN.C", 1000000000L);
    set_mtime("IB/MAIN.EXE", 1000000100L);
    fresh();
    ed_open(path("IB/MAIN.C"), 0);
    keys(1, DK_F9);
    run();
    CHECK("nothing to do: a good build, said so (not \"MAIN.EXE wasn't made\")", msgs_count(M_ERROR) == 0
          && strstr(row_text(24), "MAIN.EXE is up to date, nothing to compile (9 files)"));
    remove(path("IB/NOTHING"));
    keys(1, DK_F9);
    run();
    CHECK("...one file built: \"Built MAIN.EXE, compiled 1 of 9 files\"", msgs_count(M_ERROR) == 0
          && strstr(row_text(24), "Built MAIN.EXE, compiled 1 of 9 files"));
    write_file("IB/FAIL", "", -1);
    set_mtime("IB/MAIN.EXE", time(NULL));   /* (a program there, even a new one: the build's own word counts) */
    keys(2, DK_F9, DK_ESC);
    run();
    CHECK("...it says it failed (exit code 0 all the same): a failed build; make's *** line is not counted as an error",
          msgs_count(M_ERROR) == 1 && strstr(row_text(24), "failed"));
    remove(path("IB/FAIL"));
    t_last_exec[0] = 0;
    keys(1, KM_SHIFT | DK_F9);
    run();
    CHECK("Shift-F9, Project > Rebuild all: BUILD ALL, and \"Rebuilt all\"", !strcmp(t_last_exec, "sh BUILD.BAT ALL")
          && strstr(row_text(24), "Rebuilt all: built MAIN.EXE, compiled 9 of 9 files"));
    keys(2, KM_ALT | 'P', 'a');
    run();
    CHECK("...in the Project menu", !strcmp(t_last_exec, "sh BUILD.BAT ALL"));
    write_file("IB/BUILD.BAT", "# 1\n# 2\n# 3\n# 4\n# 5\n# REM dosdev-build: 2\ntouch MAIN.EXE\n", -1);
    t_last_exec[0] = 0;
    keys(1, KM_SHIFT | DK_F9);
    run();
    CHECK("the marker only counts in the first 5 lines", !t_last_exec[0]);
    write_file("IB/BUILD.BAT", "touch MAIN.EXE\n", -1);   /* the one-line BUILD.BAT of before */
    t_last_exec[0] = 0;
    keys(1, KM_SHIFT | DK_F9);
    run();
    CHECK("a BUILD.BAT without the marker: Rebuild all runs nothing, and says F9 builds it all", !t_last_exec[0] && strstr(row_text(24), "F9"));
    keys(1, DK_F9);
    run();
    CHECK("...and F9 builds as before", msgs_count(M_ERROR) == 0 && strstr(row_text(24), "Built MAIN.EXE"));
}

int main(int argc, char **argv)
{
    t_rows = 25;
    t_cols = 80;
    scr_init();
    theme_set(0);
    strcpy(cfg_path, "/tmp/DE-test.CFG");
    if (argc >= 4 && !strcmp(argv[1], "--shot")) {
        snprintf(dir, sizeof dir, "/tmp");
        shot(argv[2], argv[3], argc > 4 ? argv[4] : NULL);
        return 0;
    }
    snprintf(dir, sizeof dir, "%s", argc > 1 ? argv[1] : "/tmp/detest");
    snprintf(srcdir, sizeof srcdir, "%s", argc > 2 ? argv[2] : "");
    mkdir(dir, 0755);
    test_typing_and_files();
    test_undo();
    test_selection_and_clipboard();
    test_indent_and_comments();
    test_find_and_replace();
    test_brackets_and_colours();
    test_menus_dialogs_files();
    test_theme();
    test_mouse_and_view();
    test_suggestions();
    test_speed();
    test_parse();
    test_build();
    test_find_files();
    test_symbols();
    test_kept_definitions();
    test_lesson();
    test_libraries();
    test_cpp_language();
    test_syntax_rules();
    test_syntax_contrast();
    test_cpp_symbols();
    test_cpp_suggestions();
    test_cpp_build();
    test_disk_changes();
    test_make_tabs();
    test_big_and_memory();
    test_screen_sizes();
    test_views();
    test_hints();
    test_sessions();
    test_trim();
    test_wheel();
    test_size_failures();
    test_pointer();
    test_marks();
    test_marks_follow();
    test_gdb_file();
    test_uses_and_guide();
    test_dosdev_screen();
    test_review_touches();
    test_check_switch();
    test_two_exits();
    test_replace_round_and_words();
    test_command_line();
    test_system_headers();
    test_build_seconds();
    test_recovery();
    test_recovery_review();
    test_recovery_whole();
    test_recovery_keeps();
    test_recovery_dollar();
    test_recovery_fuzz();
    test_name_case();
    test_run_builds_first();
    test_messages_fixed_and_long();
    test_small_ones();
    test_crash_place();
    test_find_files_skips();
    test_review_names();
    test_review_build_flag();
    test_review_messages();
    test_fix2_save_as();
    test_fix2_copies();
    test_fix2_open();
    test_fix2_messages();
    test_fix2_outside_frame();
    test_save_in_place();
    test_replace_no_first();
    test_linker_lines();
    test_log_appended();
    test_ref_examples();
    test_marks_fade();
    test_obj_left_out();
    test_incremental_build();
    test_new_files_follow();
    test_fast_drag();
    test_focus_marks();
    test_keys_in_menus();
    test_other_scrollbar();
    test_random();
    test_raw_table_full();
    printf("\n%d passed, %d failed\n", passes, fails);
    return fails != 0;
}
