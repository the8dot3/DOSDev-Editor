/* DE - the DOSDev Editor: a colour text editor for DOS programmers.
 * Shared declarations. DE is plain C; only DOS.C knows it runs on DOS
 * (DJGPP), so the rest builds and is tested anywhere.
 */
#ifndef DE_H
#define DE_H

#include <stddef.h>

#define DE_NAME    "DOSDev Editor"
#define DE_VERSION "0.14.5"
#define MAXFILES   16
#define DE_PATH    260
#define DE_MAX_FILE (16L * 1024 * 1024)   /* the largest file DE opens: see DE.TXT */

/* ---- keys -------------------------------------------------------------- */
/* A key is a character (32-255), one of the codes below, or either with
 * KM_SHIFT, KM_CTRL or KM_ALT added. Ctrl+A is KM_CTRL | 'A'; Alt+F is
 * KM_ALT | 'F'. */
#define DK_BACKSPACE 8
#define DK_TAB       9
#define DK_ENTER     13
#define DK_ESC       27
enum {
    DK_UP = 0x100, DK_DOWN, DK_LEFT, DK_RIGHT, DK_HOME, DK_END, DK_PGUP, DK_PGDN,
    DK_INS, DK_DEL, DK_F1, DK_F2, DK_F3, DK_F4, DK_F5, DK_F6, DK_F7, DK_F8, DK_F9,
    DK_F10, DK_F11, DK_F12, DK_MOUSE, DK_NONE
};
#define KM_SHIFT 0x1000
#define KM_CTRL  0x2000
#define KM_ALT   0x4000
#define KM_ALL   (KM_SHIFT | KM_CTRL | KM_ALT)
#define KBASE(k) ((k) & 0x0FFF)

/* ---- the mouse (filled in by the platform before it returns DK_MOUSE) --- */
enum { M_PRESS = 1, M_RELEASE, M_DRAG, M_WHEEL };
typedef struct { int row, col, event, wheel; } Mouse;   /* wheel: steps, + towards you (down) */
extern Mouse mouse;

/* ---- the platform: DOS.C on DOS ----------------------------------------- */
int  plat_init(void);          /* 0: ready */
void plat_done(void);          /* puts the DOS screen back */
int  plat_rows(void);
int  plat_cols(void);
/* Show a screen of cells (character | attribute << 8), and the cursor:
 * 0 hidden, 1 a line (insert), 2 a block (overwrite). */
void plat_show(const unsigned short *cells, int row, int col, int cursor);
void plat_cell(int row, int col, unsigned short cell);   /* one cell, straight to the screen: the pointer */
int  plat_key(void);           /* waits for a key or a mouse event */
int  plat_pending(void);       /* is a key waiting already? */
int  plat_shift(void);         /* is Shift held down now? */
long plat_ms(void);            /* a clock, in milliseconds (DOS: 55 ms steps) */
void plat_repeat(int fast);    /* how fast a key held down repeats */
/* Run a DOS command. With a log, what it says goes there and the screen is
 * left alone; without, it has the screen, and a key brings DE back. Returns
 * its exit status, or -1 if it couldn't be started. The screen may come back
 * another size: see plat_rows(). */
int  plat_exec(const char *cmd, const char *log);
void plat_exec_say(const char *line);  /* the next plat_exec without a log shows this line first, at the top */
/* The next plat_exec with a log (a build) shows its seconds as they pass,
 * in the four cells from (row, col), right-aligned, while it runs. */
void plat_ticker(int row, int col);
void plat_user_screen(void);   /* the screen the last program left, until a key */
int  plat_user_text(char *out, int size);   /* ... its text, a line each: how long */
void plat_fullpath(const char *in, char *out);  /* an absolute path, DE_PATH long */
/* Give the 16 text colours these R, G, B values (8-bit, colour 0 first);
 * NULL puts back the colours DE found. */
void plat_palette(const unsigned char rgb[48]);
/* When a file was last changed, as seconds (any fixed origin): 0 if it could
 * be read, -1 if not (it is not there). */
int  plat_mtime(const char *path, long *out);
/* The text screens this display can show (DOS's own among them), and
 * changing to one: 0 if the screen is now that size. Whatever DE changes,
 * DOS gets its own size back while a program runs and when DE ends. */
typedef struct { int rows, cols; char how[40]; } ScreenSize;
int  plat_sizes(ScreenSize *out, int max);
int  plat_set_size(int rows, int cols);
void plat_dos_size(int *rows, int *cols);   /* the size DOS had when DE started */

/* ---- memory ------------------------------------------------------------- */
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
int   eq_nocase(const char *a, const char *b);

/* ---- the screen and colours: SCREEN.C ----------------------------------- */
enum {
    A_TEXT, A_KEYWORD, A_TYPE, A_COMMENT, A_STRING, A_NUMBER, A_PREPROC,
    A_SYMBOL, A_FUNCTION, A_OPERATOR, A_CONSTANT, A_ESCAPE, A_SELECT, A_MATCH, A_GUTTER, A_GUTTERCUR, A_FRAME, A_TITLE,
    A_SCROLL, A_MENU, A_MENUHOT, A_MENUSEL, A_MENUSELHOT, A_STATUS,
    A_STATUSKEY, A_DIALOG, A_DIALOGFRAME, A_DIALOGHOT, A_INPUT, A_BUTTON,
    A_BUTTONSEL, A_LIST, A_LISTSEL, A_HELP, A_HELPHEAD, A_ERROR, A_GHOST,
    A_MARKERR, A_MARKWARN, A_BREAK, A_BOOKMARK, A_USES, A_GUIDE, A_COUNT
};
#define NTHEMES 5                  /* Follow DOSDev, then DOSDev's four */
extern unsigned char attr[A_COUNT];
extern int theme;
extern const char *const theme_name[NTHEMES];
extern const char *const theme_id[NTHEMES];   /* as DE.CFG saves them */
void theme_set(int t);
void theme_done(void);             /* before DE ends: the colours DE found */
extern int opt_rows, opt_cols;     /* the screen size chosen in Options; 0: DOS's */
int  scr_size(int rows, int cols); /* change to it, if the display can: 0 done */
int  dosdev_screen(int *rows, int *cols);   /* DOSDEV_SCREEN=COLSxROWS: 1 if DOSDev says a size */
void scr_default(void);            /* at the start: DOSDev's size, unless DE.CFG has one */

extern int SR, SC;                 /* screen rows and columns */
extern unsigned short *scr;        /* what's drawn, shown by show() */
void scr_init(void);
void scr_sync(void);               /* scr_init if the platform's size is not scr's */
void put(int r, int c, int ch, int a);
int  text(int r, int c, const char *s, int a, int w);   /* w < 0: no limit */
int  hot(int r, int c, const char *s, int a, int ha);   /* ~X~ is the hot key */
int  hotlen(const char *s);
int  hotkey(const char *s);
void fill(int r, int c, int h, int w, int ch, int a);
void box(int r, int c, int h, int w, int a, int dbl);
void border(int r, int c, int h, int w, int a, int dbl);   /* just the edges */
void shadow(int r, int c, int h, int w);
void show(int row, int col, int cursor);
/* The mouse pointer, drawn by DE (the driver's is never shown): the
 * platform says where the mouse is when it moves (-1: nowhere), and that
 * it has lost track (a new screen, another size). */
void scr_pointer(int row, int col);
void scr_pointer_lost(void);

/* Box-drawing characters (code page 437). */
#define CH_H   0xC4
#define CH_V   0xB3
#define CH_TL  0xDA
#define CH_TR  0xBF
#define CH_BL  0xC0
#define CH_BR  0xD9
#define CH_HH  0xCD
#define CH_VV  0xBA
#define CH_TLL 0xC9
#define CH_TRR 0xBB
#define CH_BLL 0xC8
#define CH_BRR 0xBC
#define CH_LT  0xC3
#define CH_RT  0xB4
#define CH_TRACK 0xB1
#define CH_THUMB 0xFE
#define CH_UP  0x18
#define CH_DOWN 0x19
#define CH_DOT 0xFA

/* ---- a file being edited: BUFFER.C -------------------------------------- */
typedef struct { char *s; int len, cap; unsigned stamp; } Line;   /* stamp: new for each change */
typedef struct {
    char kind;                 /* 'i' inserted, 'd' deleted */
    int l1, c1, l2, c2;        /* the range: inserted, or deleted from */
    char *text; int n;         /* what was inserted or deleted */
    int group;                 /* undone and redone together */
    int cy, cx;                /* the cursor before */
    int *mk, nmk;              /* the marks this change took with the lines (marks_dropped), for undo and redo */
} Change;
typedef struct Words Words;   /* a file's words and how often each is used: SUGGEST.C */
typedef struct {
    Line *ln; int n, cap;
    char path[DE_PATH];        /* empty: untitled */
    char project[64];          /* cached display name, no disk access during painting */
    int crlf, final_nl, ctrlz, lang, isnew;
    long disk_size;            /* ... and its size */
    long disk_time;            /* the file's time on disk when loaded or saved; 0: not there then */
    int cy, cx, want, top, left;   /* cursor (line, byte), view */
    int sel, sy, sx;               /* selection: on, and its anchor */
    Change *ch; int nch, capch, upos, saved, group;
    unsigned char *hs; int hcap, hvalid;   /* syntax state per line: right up to hvalid */
    int hknown, hdirty;            /* ... and may still be up to hknown, past the lines changed (to hdirty) */
    Words *words;                  /* for suggestions; made when first wanted */
    unsigned edits;                /* every change to the text adds one */
    unsigned rec_edits;            /* ... as it was when its recovery copy was written */
    long rec_ms;                   /* when that was (plat_ms) */
    char rec_name[DE_PATH];        /* its recovery copy's name (RECOVER.C); "" none yet */
    char rec_owner[DE_PATH];       /* ... the owner written in it */
    char rec_of[DE_PATH];          /* the owner it writes for, if not its own (an adopted copy) */
    int rec_mine, rec_kept;        /* written or adopted by it in this run; adopted: kept until saved or let go */
    int rec_last;                  /* a save failed part-way: its copy may be the only whole text, kept even if let go */
    int rec_noroom;                /* every copy name taken: said once */
    unsigned rec_id;               /* a nameless buffer's number in this run */
} Buffer;

Buffer *buf_new(void);
void  buf_free(Buffer *b);
int   buf_load(Buffer *b, const char *path);   /* 0 read, 1 new file, -1 error, -2 too large (DE_MAX_FILE) */
int   buf_save(Buffer *b, const char *path);   /* 0 saved, -1 not, -2 left in .$$$ */
int   buf_modified(const Buffer *b);
int   buf_changed_on_disk(const Buffer *b);    /* has the file changed since it was loaded or saved? */
void  buf_disk_seen(Buffer *b);                /* ... take the file as it is now as known */
int   buf_emergency(const Buffer *b, int index, char *name);   /* write it as NAME.SAV (name: DE_PATH long); 0 written */
void  buf_insert(Buffer *b, int l, int c, const char *t, int n);  /* cursor to its end */
void  buf_delete(Buffer *b, int l1, int c1, int l2, int c2);      /* cursor to its start */
char *buf_text(const Buffer *b, int l1, int c1, int l2, int c2, int *n);
void  buf_group(Buffer *b);
int   buf_undo(Buffer *b);
int   buf_redo(Buffer *b);
int   buf_check(const Buffer *b);
void  buf_state(Buffer *b, int upto);           /* syntax states up to a line */
int   buf_state_check(Buffer *b);               /* for the tests: are they what they'd be made again? */

/* ---- syntax colours: SYNTAX.C ------------------------------------------- */
enum { L_TEXT, L_C, L_ASM, L_PASCAL, L_BASIC, L_BATCH, L_MAKE, L_INI, L_CPP, L_COUNT };
extern const char *const lang_name[L_COUNT];
int  lang_of(const char *path);
int  lang_of_text(const char *path, const char *text, long n);   /* ... and a .H's first 4 KB: C or C++ */
int  lang_family(int lang);                      /* C for C++: languages whose files share names */
int  ext_is(const char *path, const char *list);   /* list: " C H CPP " */
int  syn_line(int lang, const char *s, int n, int state, unsigned char *role);
const char *lang_comment(int lang);
int  lang_lists(int lang, const char *out[4]);   /* its keyword lists, for suggestions */
int  lang_nocase(int lang);                      /* are its words any case? */
int  is_word_char(int lang, int c);

/* ---- the reference: REF.C ------------------------------------------------- */
typedef struct {
    unsigned char lang;        /* L_C, L_CPP, L_ASM, L_PASCAL or L_BASIC */
    const char *name;          /* what's looked up and suggested */
    const char *where;         /* its header, unit or interrupt */
    const char *sig;           /* how it's written */
    const char *desc;          /* what it does */
} Ref;
extern const Ref refs[];
extern const int nrefs;
int  ref_lang(int lang);                         /* the reference a file uses, or -1 */
int  ref_in(int lang, const Ref *r);             /* ... is this entry in it? (C++ has C's too) */
const Ref *ref_find(int lang, const char *name, int n);

/* ---- suggestions: SUGGEST.C ------------------------------------------------ */
typedef struct { char name[40], file[16], signature[80]; } Prototype;
typedef struct { char word[40]; int score; const Ref *ref; const Prototype *origin; } Cand;
extern int opt_suggest;
int  sug_collect(Buffer *b, const char *p, int plen, Cand *v, int max);
void sug_update(Buffer *b);                      /* the ghost for what's typed */
void sug_want(Buffer *b);                        /* after typing: the ghost, when next drawn */
void sug_refresh(void);                          /* ... which is now */
void sug_clear(void);
const char *sug_ghost(const Buffer *b, const Ref **ref);   /* the ghost at the cursor */
int  sug_take(Buffer *b);                        /* Tab: take the ghost */
void sug_popup(Buffer *b);                       /* Ctrl+Space: the list */
int  after_member(const Buffer *b, int start);   /* C++: the word at start follows . or -> */
int  word_prefix(const Buffer *b, int *start);   /* the word ending at the cursor */
/* The word index: BUFFER.C takes a line's words out (-1) before changing
 * it and puts them back (+1) after, so suggestions never read a whole file. */
void words_line(Buffer *b, int l, int delta);
void words_build(Buffer *b);
void words_free(Buffer *b);
int  words_check(Buffer *b);                     /* for the tests: the index matches the text */

/* ---- function hints: HINT.C ------------------------------------------------- */
extern int opt_hints;
/* How the function whose call the cursor is in is written, or NULL; from
 * and to: the argument the cursor is in, in it (-1: none); where: the
 * file or header it was found in. */
const char *hint_now(Buffer *b, int *from, int *to, const char **where);
void hint_fit(const char *sig, int from, int to, int w, char *out, int *ofrom, int *oto);   /* cut to w */
#define SIG_MAX 200
int hint_prototypes(Buffer *b, Prototype *out, int max);
void sug_headers(Buffer *b);
void sug_invalidate(void);
void hint_reset(void);                           /* a build: look every name up again */
void hint_saved(const Buffer *b);                /* b saved: what came from it is looked up again */
void hint_forget(const Buffer *b);               /* b closing */

/* ---- building, running and messages: PROJECT.C ----------------------------- */
/* A project is the folder with project.ini (DOSDev's) above the file, or
 * the file's own folder. Messages are what the last build said, or what
 * Find in files found: each line, and where it points, if it does. */
enum { M_TEXT, M_ERROR, M_WARNING, M_NOTE, M_FOUND };
#define M_STALE 16                     /* msgs_marks: or'ed in, the mark has faded (see msgs_saved) */
#define MSG_MAX 2000                   /* a message's characters, at most: F7 shows them all */
typedef struct {
    char *text;                /* as said */
    char *path;                /* the file it points at, absolute; NULL: nowhere */
    int line, col;             /* 0-based line (moved as lines come and go); col 1-based, 0: none */
    int kind;
    int shown;                 /* col counts as GCC 11 and later do (a tab to the next 8), not bytes */
    unsigned hash;             /* its line's text when it was attached (spaces at the end left out) */
    int gone;                  /* its line deleted: how far below `line` it was (an undo puts it back); 0: not */
    int stale;                 /* its file was saved with changes after the build: may no longer be so */
    Buffer *b;                 /* the open file it's in, if it is */
} Msg;
typedef struct {
    char dir[DE_PATH];         /* the project's folder */
    char name[64];
    char build[160], run[160], output[64];
    char debug[160];           /* project.ini's debug =: Project > Debug */
    const char *build_from, *run_from;  /* where each came from, said in Commands */
} Project;
void proj_find(Buffer *b, Project *p);
void proj_forget(void);     /* the disk may say otherwise now: proj_find reads it again */
extern unsigned disk_gen;   /* goes up whenever DE saves a file or has run a program */
void disk_changed(void);
void path_join(const char *dir, const char *name, char *out);   /* dir/name; an absolute name as it is */
int  is_dir(const char *path);
struct dirent;
int  is_dir_entry(const struct dirent *e, const char *path);   /* the same, of a name readdir just gave: the disk is not asked */
void proj_build(int then_run);         /* F9; Ctrl+F9 builds if needed, then runs (2: debugs) */
void proj_debug(void);                 /* Project > Debug in GDB: builds if needed, then runs the debug command */

/* ---- the debugger: DEBUG.C, DWARF.C, and the platform's part (DBGDOS.C) ----
 * See DEBUG.C. The platform loads the program as DE's child and runs it;
 * what stopped it is one of these, with the exit code or the processor's
 * exception number in *code. */
enum { DBG_STEP = 1, DBG_BREAK, DBG_EXIT, DBG_FAULT };
#define DBG_PANEL 8                /* rows of the variables panel, under the text */
int  plat_dbg_start(const char *exe);                  /* loaded, stopped before its first instruction: 0; or -1 */
int  plat_dbg_run(int one, int *code);                 /* run on, or one instruction: what stopped it */
void plat_dbg_regs(unsigned long reg[8], unsigned long *pc);   /* EAX ECX EDX EBX ESP EBP ESI EDI */
void plat_dbg_set_pc(unsigned long pc);
int  plat_dbg_read(unsigned long addr, void *buf, int n);      /* 1: read */
int  plat_dbg_write(unsigned long addr, const void *buf, int n);
void plat_dbg_on_break(void (*fn)(void));          /* what Ctrl+Break calls while the program runs (set before plat_dbg_start) */
void plat_dbg_end(void);                               /* the program let go, wherever it was */
void plat_dbg_screen(int theirs);  /* 1: the program's screen, before it runs. 0: DE's back, the program's kept. 2: it ended: its last screen kept for Alt-F5 */
void plat_dbg_show(void);          /* the program's screen until a key */
int  dbg_start(const Project *p, int may_ask);     /* Project > Debug, Alt-F9. 1: not started, it wants a build for debugging first */
void dbg_stop(void);
int  dbg_active(void);
int  dbg_refuses(int cmd);         /* a command that can't be done while a program is stopped: 1, and says so */
int  dbg_key(int k);               /* a key while a program is stopped: 1 if it was the debugger's */
void dbg_command(int cmd);
void dbg_sync(void);               /* the breakpoints changed: into the program */
int  dbg_rows(void);               /* the rows its panel takes */
void dbg_paint(int row, int h);
int  dbg_line(const Buffer *b);    /* the line the program is stopped at in b, or -1 */
void proj_open(void);
void proj_commands(void);              /* Project > Commands */
int  msg_parse(const char *line, int *kind, char *file, int fsize, int *lno, int *col, const char **text);
void msgs_set(const char *title, const char *dir, const char *log);   /* a build log; NULL title: add to them */
void msgs_shown_columns(void);         /* ... DOSDev's: its columns count tabs to the next 8 (GCC 11+) */
void msgs_add(const char *text, const char *path, int line, int col, int kind);
void msgs_clear(const char *title);
int  msgs_count(int kind);
const char *msgs_mode(void);
void msgs_list(void);                  /* the Messages window */
void msgs_next(int dir);               /* F8 and Shift+F8 */
void msgs_attach(Buffer *b);           /* a file was opened */
void msgs_forget(Buffer *b);           /* ... or closed */
void msgs_shift(Buffer *b, int line, int delta);   /* lines after `line` moved */
void msgs_inserted(Buffer *b, int l, int c, int nl);   /* nl lines inserted at (l, c) */
int  msgs_seen_to(const Msg *m);                   /* its line's text is not what it was: no mark, F8 passes it */
void msgs_here(const Buffer *b);                   /* the message at b's cursor is the current one (F8 goes on from it) */
int  proj_build_for(const Project *p);             /* BUILD.MK's FOR line: 1 debugging, 0 speed, -1 no BUILD.MK */
int  proj_set_build_for(const Project *p, int debugging);
void proj_build_for_ask(void);                     /* Project > Build for... */
void proj_rebuild(void);                           /* Project > Rebuild all */
void proj_saved(Buffer *b);                        /* b was saved: its project's next Ctrl-F9 builds first */
void msgs_saved(Buffer *b);                        /* ... with changes: its marks fade until the next build */
const Msg *msgs_at(const Buffer *b, int line);     /* the worst message on a line */
void msgs_marks(const Buffer *b, int top, int rows, unsigned char *kinds);
void find_in_files(void);              /* Ctrl+Shift+F */

/* ---- symbols and definitions: SYMBOLS.C ------------------------------------- */
typedef struct { char name[40]; int line; char kind; } Sym;  /* kind: f d t l s v n (namespace) */
void sym_saved(const char *path);      /* DE wrote this file: its remembered definitions go */
int  sym_scan(int lang, const Line *ln, int n, Sym *out, int max);
void sym_list(void);                   /* Ctrl+L */
void sym_definition(void);             /* F12 */

/* ---- the manual and the reference browser: HELP.C ------------------------- */
void help_manual(void);                          /* F1 */
void help_reference(const char *filter);         /* Shift+F1 */
void help_lookup(Buffer *b);                     /* Ctrl+F1 */
void help_entry(const Ref *r);                   /* one entry */
int  has_text(const char *s, const char *f);      /* f in s, any case */

/* ---- two views side by side: VIEW.C --------------------------------------- */
/* A view is a window onto a buffer: which buffer, and where in it (the
 * cursor, the scroll, the selection). The view keys go to is the active
 * one, and shows files[cur]; its place is kept in the buffer itself, as
 * when there is one view. The other view's place is kept in a Place. */
typedef struct { int cy, cx, want, top, left, sel, sy, sx; } Place;
#define MIN_VIEW 38                /* the narrowest a view's text may be, line numbers included */
extern int split, active;          /* split in two; the active view: 0 left, 1 right */
/* FILES.C: the Files panel, the project's folder down the left side. */
extern int opt_files;              /* it was showing when DE last ended (DE.CFG) */
int  fp_width(void);               /* the columns it takes; 0 when it isn't showing */
int  fp_focused(void);             /* the keys go to it */
void fp_toggle(void);              /* Ctrl-E: show it with the keys in it; from inside it, take it away */
void fp_restore(void);             /* at the start: showing again if it was */
void fp_changed(void);             /* files may have come or gone: read the folder again */
int  fp_key(int k);                /* 1: the key was the panel's */
int  fp_mouse(void);               /* 1: the mouse event was the panel's */
int  fp_cursor(int *row, int *col);/* 1: the cursor belongs on its lit line */
void fp_paint(void);
/* LEARN.C: the lesson beside the code, the project's LESSON.MD down the right side. */
int  lp_width(void);               /* the columns it takes beside the text; 0 when hidden or on the whole screen */
int  lp_focused(void);             /* the keys go to it */
void lp_toggle(void);              /* F4: show it with the keys in it; from inside it, take it away */
void lp_begin(void);               /* at DE's start: a lesson not begun shows itself, and one left showing comes back */
int  lp_lesson_shown(void);        /* the project's lesson is beside the text now */
extern int opt_lesson;             /* it was, when DE was last left in this project (DE.SES) */
void lp_flip(void);                /* Shift-F4: the whole screen, and back */
void lp_step(int by);              /* Alt-. and Alt-,: the next step, the one before */
int  lp_key(int k);                /* 1: the key was the lesson's */
int  lp_mouse(void);               /* 1: the mouse event was the lesson's */
int  lp_cursor(int *row, int *col);
void lp_follow(void);              /* before a paint: the lesson of the project now edited */
void lp_paint(void);
void lp_reset(void);               /* forget the lesson read */

void view_init(void);
void view_split(void);             /* Window > Split, and Unsplit */
void view_other(void);             /* Window > Other view: the other one is active */
Buffer *view_other_buffer(void);   /* what the other view shows; NULL: not split */
const Place *view_other_place(void);
int  view_x(void);                 /* the view being worked in or drawn: its first column */
int  view_w(void);                 /* ... and its width, frame included */
int  view_hit(int row, int col);   /* a mouse press: in the other view? It becomes active (1) */
int  view_wheel(int col, int lines);   /* the wheel over the other view: it scrolls (1) */
void view_moved(Buffer *b, int inserted, int l1, int c1, int l2, int c2);   /* text changed: the other view keeps its place */
void view_forget(Buffer *b);       /* b is closing: the other view shows another file, or the split ends */
void view_paint(void);             /* the other view, then the active one */
void view_restore(Buffer *b, const Place *p, int act);   /* a session's split, read back */

/* ---- breakpoints and bookmarks: MARKS.C ------------------------------------- */
enum { MK_BREAK = 1, MK_BOOK = 2 };
int  mark_toggle(Buffer *b, int line, int kind);   /* 1: it is set now */
int  marks_on(const Buffer *b, int line);          /* MK_BREAK | MK_BOOK on that line */
int  marks_any(const Buffer *b);
int  marks_count(int kind);
void marks_clear(int kind);
void marks_moved(Buffer *b, int inserted, int l1, int c1, int l2, int c2);
int  marks_dropped(const int **list);             /* what the last deletion took: line from its first * 4 + kind */
void marks_put_back(Buffer *b, int l1, const int *list, int n);   /* ... and an undo brings back */
void marks_fit(Buffer *b);                         /* read again: marks past the end go */
void marks_attach(Buffer *b);                      /* opened, or saved under a name */
void marks_detach(Buffer *b);                      /* closing */
int  mark_next(const Buffer *b, int line, int dir);   /* the next bookmark's line, round the end; -1 */
int  mark_get(int i, const char **path, int *line, int *kind);   /* for DE.SES */
void mark_add(const char *full, int line, int kind);             /* ... and back */
const char *marks_debug(const char *dir, const char *cmd, char *out, int size);   /* GDB with DE.GDB */
const char *marks_debug_note(void);               /* ... what it left out, said after the debugger ends; or NULL */
void marks_list(int kind);                         /* Project > Breakpoints, Search > Bookmarks */

/* ---- the session, DE.SES in the project's folder: SESSION.C ----------------- */
extern int opt_session;            /* Options > Reopen files */
void session_find(const char *file);   /* the project of this file (NULL: the current folder) */
int  session_load(void);           /* open its files again: how many */
void session_save(void);           /* write it: at the end, on Save all, on a build */
void session_start(const char *named);   /* find and load, at DE's start */

/* ---- the editor: EDITOR.C ------------------------------------------------ */
#define B_CUR (files[cur])     /* the file being edited */
extern Buffer *files[MAXFILES];
extern int nfiles, cur, running, overwrite;
/* DE's exit code: 0, or 100 for Exit to DOSDev. DOSDev starts DE with
 * DOSDEV_BACK=1 and ends its DOS session after IF ERRORLEVEL 100 EXIT. */
extern int exit_code;
int  ed_from_dosdev(void);     /* DOSDEV_BACK=1: two ways out (to DOSDev, to DOS) */
const char *ed_goodbye(void);  /* a line for the DOS prompt after Exit to DOS from DOSDev, or NULL */
void ed_name_case(char *path); /* a name typed: the folder's own if it has it in another case; a new 8.3 one in capitals */
void ed_name_lookup(char *path);   /* ... the folder's own only (N1-N3): never capitals */
int  ed_case_twins(const char *path);   /* other names in its folder that differ from it only in case */
extern int opt_numbers, opt_spaces, opt_indent, opt_tab, opt_auto, opt_fastkeys, opt_trim;
extern int opt_uses, opt_guide, opt_ws;   /* the word's uses marked; the guide's column (0: off); tabs and spaces shown */
/* ---- recovery copies: RECOVER.C (its rules, I1 to I6, at its top) ---------- */
#define REC_HEAD "DE recovery copy of "
extern int opt_recover;                   /* Options > Keep recovery copies */
extern int recover_later;      /* DE is starting: a recovery copy is asked about after the session */
void ed_idle(void);            /* the platform, waiting for a key: writes copies at a calm moment */
void ed_awake(void);           /* the platform: a key or a press came (dialogs' too) */
void rec_offer(Buffer *b);     /* b just opened: its copies offered (or later, at the start) */
void rec_saved(Buffer *b);     /* b saved: its copy goes */
void rec_closing(Buffer *b, int discarded);   /* b closing, or DE ending; discarded: its changes let go */
void ed_recover_start(void);   /* the start's session is back: the offers, then ed_recover_untitled */
void ed_recover_untitled(void);   /* copies of nameless buffers (UNTITLnn.~) offered */
void ed_recover_set_dir(const char *dir);   /* where nameless buffers' copies go */
int  rec_check(const char *name, char *owner, int osize, char **text, long *n);   /* 1 whole, -1 damaged, 0 not DE's */
void rec_restart(void);        /* for the tests: RECOVER.C as a new DE finds it */
void rec_save_failed(Buffer *b);       /* buf_save failed after rec_before_save: the copy stays until a save works */
int  rec_before_save(Buffer *b, const char *path, char *copy, int size);   /* 0: b's text is in its recovery copy for path (named in copy); -1, -2 not */
extern int save_test_cut;      /* for the tests: buf_save's write is cut short */
extern int rec_test_kill;      /* for the tests: a write stops (1) after the temporary copy, (2) after the old one's removal */
extern char cfg_path[DE_PATH];
void ed_init(void);
int  ed_open(const char *path, int line);
void ed_new(void);
void ed_check_disk(void);      /* after a run: offer to reload each file that changed on disk */
void ed_emergency_save(void);  /* out of memory: every unsaved file is written as NAME.SAV */
void ed_paint(void);           /* draw everything into scr */
void ed_paint_view(Buffer *b, int is_active);   /* ... one view, at view_x() */
void ed_follow(Buffer *b);     /* scroll a view so its cursor shows */
int  ed_paint_check(void);     /* for the tests: does it draw the same without its row cache? */
void ed_draw(void);            /* ... and show it */
void ed_key(int k);
void ed_step(void);            /* the main loop, once: draw (unless keys wait), then a key */
int  ed_speed(const char *out[], double ms[], int max);   /* DE /SPEED: timings */
void ed_command(int cmd);
void ed_message(int error, const char *fmt, ...);
void ed_goto_line(int line);
void ed_put_word(int start, const char *w);    /* replace the word before the cursor */
void ed_goto(int line, int col);               /* 1-based; col 0: where the line's text starts */
void ed_goto_shown(int line, int col);         /* ... col as GCC 11+ counts: a tab to the next 8 */
int  ed_jump(const char *path, int line, int col);   /* open it there, and remember where we were */
void ed_mark(void);                            /* remember where the cursor is, for Back */
void ed_back(void);                            /* Alt+Left */
void ed_forget(Buffer *b);                     /* a file closing: forget places in it */
int  ed_save_all(void);                        /* save every changed file that has a name */
int  ed_same_path(const char *a, const char *b);
int  has_upper(const char *s);                  /* a capital in it? */
const char *ed_word(Buffer *b, char *out, int size);   /* the word at the cursor, or NULL */
int  ed_cursor(int *row, int *col);            /* where the cursor is on the screen */
const char *base_name(const char *path);
int  de_check(const char *file);               /* DE /CHECK FILE: start, stop, write "DE n ok" there */
/* The command line's files: FILE, +LINE FILE, FILE +LINE, with +LINE:COL
 * for a column too; /LOG:NAME reads a build log (DOSDev's BUILD.LOG) as
 * F9's messages, so the error at that place shows. */
void ed_open_args(int argc, char **argv);
int  config_load(void);
int  config_save(void);

enum {
    C_NONE, C_NEW, C_OPEN, C_SAVE, C_SAVEAS, C_SAVEALL, C_CLOSE, C_EXIT,
    C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_SELALL, C_CUTLINE, C_DUPLINE,
    C_LINEUP, C_LINEDOWN, C_COMMENT, C_INDENT, C_UNINDENT,
    C_FIND, C_FINDNEXT, C_FINDPREV, C_REPLACE, C_GOTO, C_MATCH,
    C_NEXT, C_PREV, C_NUMBERS, C_SPACES, C_INDENTSIZE, C_TABSIZE, C_AUTO,
    C_THEME, C_SAVEOPTS, C_HELP, C_ABOUT, C_SUGGEST, C_COMPLETE, C_REFERENCE,
    C_LOOKUP, C_FASTKEYS, C_BUILD, C_REBUILD, C_RUN, C_USERSCREEN, C_PROJECTFILE, C_MESSAGES, C_NEXTMSG,
    C_PREVMSG, C_COMMANDS, C_FINDFILES, C_SYMBOLS, C_DEFINITION, C_BACK, C_DEBUG, C_SCREENSIZE, C_FILES,
    C_LESSON, C_LESSONFULL, C_STEPNEXT, C_STEPBACK,   /* the lesson beside the code (LEARN.C) */
    C_SPLIT, C_OTHERVIEW, C_HINTS, C_SESSION, C_TRIM,
    C_BREAK, C_BREAKS, C_BOOKMARK, C_NEXTBM, C_PREVBM, C_BOOKMARKS, C_USES, C_GUIDE, C_WS,
    C_EXITDOS,                 /* File > Exit to DOS, when DOSDev started DE */
    C_DBG, C_DBGGO, C_DBGOVER, C_DBGINTO, C_DBGOUT, C_DBGCURSOR, C_DBGSTOP, C_DBGWATCH, C_DBGSET, C_BUILDFOR,   /* the debugger (DEBUG.C) */
    C_RECOVER, C_OVERTYPE,
    C_FILE1                    /* ... and one for each open file: keep it last */
};

/* ---- menus and dialogs: DIALOG.C ----------------------------------------- */
void menu_bar(void);                      /* draws row 0 */
int  menu_run(int which);                 /* returns a command, or C_NONE */
int  menu_at(int col);                    /* which menu is at a column of row 0 */
int  menu_for_key(int k);                 /* Alt+letter: which menu, or -1 */
int  menu_has(int cmd);                   /* is the command in a menu (as the menus are now)? */
int  ed_shortcut(int i, int *key);        /* the i-th key of the key table, and its command; -1 past the end */
int  input_box(const char *title, const char *label, char *buf, int size);
/* ... with a choice under the line, "[x] ~W~hole words": Alt and its letter,
 * or a click, turn it on and off (*on). */
int  input_check(const char *title, const char *label, char *buf, int size, const char *check, int *on);
int  msg_box(const char *title, const char *text, const char *const *buttons, int nb, int place);
int  open_box(char *path);
/* A list to pick from: `count` makes it for what's typed (filter) and says
 * how long it is; `item` gives line i, and the colour role of its tag. */
typedef struct {
    const char *title, *keys;
    int (*count)(const char *filter);
    void (*item)(int i, char *tag, char *text, int size, int *tagrole);
    const char *(*info)(int i);        /* the status line for the line picked; may be NULL */
    int filter;                        /* does typing filter it? */
    int (*del)(int i);                 /* Del on line i: 1 if it went; NULL: Del does nothing */
    int (*skip)(int i);                /* Up and Down pass over line i; NULL: none */
    int tab;                           /* Tab switches result sets */
} Pick;
#define PICK_TAB (-2)
int  pick_run(const Pick *p, int sel);    /* the line picked, or -1 */
void busy_box(const char *title, const char *line1, const char *line2);   /* shown, not waited on */
void busy_seconds(void);                  /* ... with the next build's seconds counting in it */
void size_box(void);                      /* Options > Screen size */
void frame(int r, int c, int h, int w, const char *title);
int  wrap(const char *s, int w, char lines[][72], int max);

#endif
