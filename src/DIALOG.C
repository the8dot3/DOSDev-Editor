/* DE - menus, dialogs and the file browser. Each runs its own little loop
 * until it has an answer, drawing the editor beneath it. (The help viewer
 * is in HELP.C.) */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "DE.H"

/* ---- menus ----------------------------------------------------------------- */

typedef struct { const char *label; const char *keys; int cmd; } Item;
#define SEP { NULL, NULL, 0 }
#define END { NULL, NULL, -1 }

static const Item m_file[] = {
    { "~N~ew", "Ctrl-N", C_NEW }, { "~O~pen...", "Ctrl-O", C_OPEN }, { "~S~ave", "F2", C_SAVE },
    { "Open ~p~roject file...", "Ctrl-P", C_PROJECTFILE },
    { "Save ~a~s...", "", C_SAVEAS }, { "Save a~l~l", "", C_SAVEALL }, SEP,
    { "~C~lose", "Ctrl-W", C_CLOSE }, SEP, { "", "Alt-X", C_EXIT }, { "Exit to ~D~OS", "", C_EXITDOS }, END
};
static const Item m_edit[] = {
    { "~U~ndo", "Ctrl-Z", C_UNDO }, { "~R~edo", "Ctrl-Y", C_REDO }, SEP,
    { "Cu~t~", "Ctrl-X", C_CUT }, { "~C~opy", "Ctrl-C", C_COPY }, { "~P~aste", "Ctrl-V", C_PASTE },
    { "Select ~a~ll", "Ctrl-A", C_SELALL }, SEP,
    { "Cut ~l~ine", "Ctrl-K", C_CUTLINE }, { "~D~uplicate line", "Ctrl-D", C_DUPLINE },
    { "~M~ove line up", "Alt-Up", C_LINEUP }, { "Move line d~o~wn", "Alt-Down", C_LINEDOWN },
    { "Comm~e~nt/uncomment", "Alt-;", C_COMMENT }, { "~I~ndent", "Tab", C_INDENT },
    { "U~n~indent", "Shift-Tab", C_UNINDENT }, SEP, { "Suggest ~w~ords", "Ctrl-Space", C_COMPLETE },
    { "", "Ins", C_OVERTYPE }, END
};
static const Item m_search[] = {
    { "~F~ind...", "Ctrl-F", C_FIND }, { "Find ~n~ext", "F3", C_FINDNEXT },
    { "Find ~p~revious", "Shift-F3", C_FINDPREV }, { "~R~eplace...", "Ctrl-R", C_REPLACE },
    { "Find ~i~n files...", "Ctrl-Shift-F", C_FINDFILES }, SEP,
    { "~G~o to line...", "Ctrl-G", C_GOTO }, { "~M~atching bracket", "Ctrl-B", C_MATCH },
    { "Go to ~s~ymbol...", "Ctrl-L", C_SYMBOLS }, { "Go to ~d~efinition", "F12", C_DEFINITION },
    { "~B~ack", "Alt-Left", C_BACK }, SEP,
    { "~T~oggle bookmark", "Ctrl-F2", C_BOOKMARK }, { "Ne~x~t bookmark", "Shift-F2", C_NEXTBM },
    { "Pre~v~ious bookmark", "Alt-F2", C_PREVBM }, { "Bookmarks ~l~ist...", "", C_BOOKMARKS }, END
};
static const Item m_project[] = {
    { "~B~uild", "F9", C_BUILD }, { "Rebuild ~a~ll", "Shift-F9", C_REBUILD }, { "Build ~f~or...", "", C_BUILDFOR }, { "~R~un", "Ctrl-F9", C_RUN }, { "~D~ebug", "Alt-F9", C_DBG }, { "Debug in ~G~DB", "", C_DEBUG }, { "~U~ser screen", "Alt-F5", C_USERSCREEN }, SEP,
    { "~M~essages", "F7", C_MESSAGES }, { "~N~ext message", "F8", C_NEXTMSG },
    { "~P~revious message", "Shift-F8", C_PREVMSG }, SEP,
    { "Toggle br~e~akpoint", "F5", C_BREAK }, { "Breakpoin~t~s...", "", C_BREAKS },
    { "~W~atch a variable...", "Ctrl-F7", C_DBGWATCH }, { "Change a ~v~alue...", "Alt-F7", C_DBGSET }, SEP,
    { "~C~ommands...", "", C_COMMANDS }, END
};
static const Item m_window[] = {
    { "~N~ext", "F6", C_NEXT }, { "~P~revious", "Shift-F6", C_PREV }, { "~C~lose", "Ctrl-W", C_CLOSE }, SEP,
    { "", "Ctrl-\\", C_SPLIT }, { "~O~ther view", "Alt-F6", C_OTHERVIEW }, { "~F~iles panel", "Ctrl-E", C_FILES }, END
};
static const Item m_options[] = {
    { "", "", C_NUMBERS }, { "", "", C_SPACES }, { "", "", C_INDENTSIZE }, { "", "", C_TABSIZE },
    { "", "", C_AUTO }, { "", "", C_SUGGEST }, { "", "", C_HINTS }, { "", "", C_USES }, { "", "", C_GUIDE }, { "", "", C_WS }, { "", "", C_THEME }, { "", "", C_SCREENSIZE }, { "", "", C_FASTKEYS }, { "", "", C_SESSION }, { "", "", C_TRIM }, { "", "", C_RECOVER }, SEP,
    { "Sa~v~e options", "", C_SAVEOPTS }, END
};
static const Item m_help[] = {
    { "~M~anual", "F1", C_HELP }, { "~R~eference", "Shift-F1", C_REFERENCE },
    { "~L~ook up the word", "Ctrl-F1", C_LOOKUP }, SEP,
    { "L~e~sson beside the code", "F4", C_LESSON }, { "Lesson, ~w~hole screen", "Shift-F4", C_LESSONFULL },
    { "~N~ext step", "Alt-.", C_STEPNEXT }, { "~P~revious step", "Alt-,", C_STEPBACK }, SEP, { "~A~bout DE", "", C_ABOUT }, END
};
static const struct { const char *name; const Item *items; } menus[] = {
    { "~F~ile", m_file }, { "~E~dit", m_edit }, { "~S~earch", m_search }, { "~P~roject", m_project },
    { "~W~indow", m_window }, { "~O~ptions", m_options }, { "~H~elp", m_help },
};
#define NMENUS 7
#define MAXITEMS 32

static int bar_x[NMENUS], bar_w[NMENUS];
static char dyn[MAXITEMS][48];

/* The items of a menu as they are now: options say their setting, and the
 * Window menu lists the open files. */
static int build(int m, Item *out)
{
    int n = 0, i;
    const Item *it = menus[m].items;
    for (; it->cmd != -1; it++) {
        if (it->cmd == C_EXITDOS && !ed_from_dosdev())
            continue;                  /* one way out: Exit */
        out[n] = *it;
        if (it->label && !it->label[0]) {
            switch (it->cmd) {
            case C_NUMBERS: sprintf(dyn[n], "[%c] Line ~n~umbers", opt_numbers ? 'x' : ' '); break;
            case C_SPACES: sprintf(dyn[n], "[%c] Tab key inserts ~s~paces", opt_spaces ? 'x' : ' '); break;
            case C_INDENTSIZE: sprintf(dyn[n], "~I~ndent size: %d", opt_indent); break;
            case C_TABSIZE: sprintf(dyn[n], "~T~ab width: %d", opt_tab); break;
            case C_AUTO: sprintf(dyn[n], "[%c] ~A~uto-indent", opt_auto ? 'x' : ' '); break;
            case C_SUGGEST: sprintf(dyn[n], "[%c] Su~g~gestions as you type", opt_suggest ? 'x' : ' '); break;
            case C_THEME: sprintf(dyn[n], "~C~olours: %s", theme_name[theme]); break;
            case C_TRIM: sprintf(dyn[n], "[%c] Tri~m~ line ends on save", opt_trim ? 'x' : ' '); break;
            case C_RECOVER: sprintf(dyn[n], "[%c] Keep recovery c~o~pies", opt_recover ? 'x' : ' '); break;
            case C_OVERTYPE: sprintf(dyn[n], "[%c] Overt~y~pe (type over)", overwrite ? 'x' : ' '); break;
            case C_SESSION: sprintf(dyn[n], "[%c] ~R~eopen files", opt_session ? 'x' : ' '); break;
            case C_USES: sprintf(dyn[n], "[%c] Mark the ~w~ord's other uses", opt_uses ? 'x' : ' '); break;
            case C_GUIDE:
                if (opt_guide)
                    sprintf(dyn[n], "Guide at col~u~mn: %d", opt_guide);
                else
                    strcpy(dyn[n], "Guide at col~u~mn: off");
                break;
            case C_WS: sprintf(dyn[n], "[%c] Show tabs and lin~e~-end spaces", opt_ws ? 'x' : ' '); break;
            case C_HINTS: sprintf(dyn[n], "[%c] Function ~h~ints", opt_hints ? 'x' : ' '); break;
            case C_SPLIT: strcpy(dyn[n], split ? "Un~s~plit" : "~S~plit"); break;
            case C_SCREENSIZE: sprintf(dyn[n], "Screen si~z~e: %dx%d", SC, SR); break;
            case C_EXIT: strcpy(dyn[n], ed_from_dosdev() ? "E~x~it to DOSDev" : "E~x~it"); break;
            case C_FASTKEYS: sprintf(dyn[n], "[%c] Fast ~k~ey repeat", opt_fastkeys ? 'x' : ' '); break;
            }
            out[n].label = dyn[n];
        }
        n++;
    }
    if (menus[m].items == m_window) {
        out[n++] = (Item)SEP;
        for (i = 0; i < nfiles && n < MAXITEMS - 1; i++) {
            const Buffer *b = files[i];
            if (i < 9)
                sprintf(dyn[n], "~%d~ %s%.30s", i + 1, buf_modified(b) ? "*" : "", b->path[0] ? base_name(b->path) : "UNTITLED");
            else
                sprintf(dyn[n], "  %s%.30s", buf_modified(b) ? "*" : "", b->path[0] ? base_name(b->path) : "UNTITLED");
            out[n].label = dyn[n];
            out[n].keys = "";
            out[n].cmd = C_FILE1 + i;
            n++;
        }
    }
    return n;
}

int menu_has(int cmd)
{
    Item items[MAXITEMS];
    int m, i, n;
    for (m = 0; m < NMENUS; m++)
        for (i = 0, n = build(m, items); i < n; i++)
            if (items[i].label && items[i].cmd == cmd)
                return 1;
    return 0;
}

void menu_bar(void)
{
    int i, c = 1;
    char t[32];
    fill(0, 0, 1, SC, ' ', attr[A_MENU]);
    for (i = 0; i < NMENUS; i++) {
        bar_x[i] = c;
        bar_w[i] = hotlen(menus[i].name) + 2;
        put(0, c, ' ', attr[A_MENU]);
        hot(0, c + 1, menus[i].name, attr[A_MENU], attr[A_MENUHOT]);
        c += bar_w[i];
    }
    sprintf(t, "DE %s ", DE_VERSION);
    text(0, SC - (int)strlen(t), t, attr[A_MENU], -1);
}

int menu_at(int col)
{
    int i;
    menu_bar();
    for (i = 0; i < NMENUS; i++)
        if (col >= bar_x[i] && col < bar_x[i] + bar_w[i])
            return i;
    return -1;
}

int menu_for_key(int k)
{
    int i, base = KBASE(k);
    if (base >= 'a' && base <= 'z')
        base -= 32;
    for (i = 0; i < NMENUS; i++)
        if (hotkey(menus[i].name) == base)
            return i;
    return -1;
}

int menu_run(int m)
{
    int sel = 0, k, i;
    Item items[MAXITEMS];
    for (;;) {
        int n = build(m, items), w = 20, r = 1, c, h;
        for (i = 0; i < n; i++)
            if (items[i].label) {
                int iw = hotlen(items[i].label) + (int)strlen(items[i].keys) + 7;
                if (iw > w)
                    w = iw;
            }
        if (sel >= n)
            sel = 0;
        while (!items[sel].label)
            sel = (sel + 1) % n;
        h = n + 2;
        ed_paint();
        c = bar_x[m];
        if (c + w + 2 > SC)
            c = SC - w - 2;
        fill(0, bar_x[m], 1, bar_w[m], ' ', attr[A_MENUSEL]);
        hot(0, bar_x[m] + 1, menus[m].name, attr[A_MENUSEL], attr[A_MENUSELHOT]);
        box(r, c, h, w, attr[A_MENU], 0);
        for (i = 0; i < n; i++) {
            int row = r + 1 + i, on = i == sel;
            if (!items[i].label) {
                put(row, c, CH_LT, attr[A_MENU]);
                fill(row, c + 1, 1, w - 2, CH_H, attr[A_MENU]);
                put(row, c + w - 1, CH_RT, attr[A_MENU]);
                continue;
            }
            fill(row, c + 1, 1, w - 2, ' ', attr[on ? A_MENUSEL : A_MENU]);
            hot(row, c + 2, items[i].label, attr[on ? A_MENUSEL : A_MENU], attr[on ? A_MENUSELHOT : A_MENUHOT]);
            text(row, c + w - 2 - (int)strlen(items[i].keys), items[i].keys, attr[on ? A_MENUSEL : A_MENU], -1);
        }
        shadow(r, c, h, w);
        show(0, 0, 0);
        k = plat_key();
        if (k == DK_ESC || k == DK_F10)
            return C_NONE;
        if (k == DK_ENTER)
            return items[sel].cmd;
        if (k == DK_LEFT || k == DK_RIGHT) {
            m = (m + (k == DK_LEFT ? NMENUS - 1 : 1)) % NMENUS;
            sel = 0;
            continue;
        }
        if (k == DK_UP || k == DK_DOWN || k == DK_HOME || k == DK_END) {
            int d = k == DK_UP || k == DK_END ? -1 : 1;
            if (k == DK_HOME) sel = n - 1;
            if (k == DK_END) sel = 0;
            do
                sel = (sel + d + n) % n;
            while (!items[sel].label);
            continue;
        }
        if (k == DK_MOUSE) {
            int row = mouse.row - r - 1;
            if (mouse.row == 0) {
                int mm = menu_at(mouse.col);
                if (mouse.event == M_PRESS && mm == m)
                    return C_NONE;
                if (mm >= 0 && mm != m) {
                    m = mm;
                    sel = 0;
                }
                continue;
            }
            if (mouse.col > c && mouse.col < c + w - 1 && row >= 0 && row < n && items[row].label) {
                sel = row;
                if (mouse.event == M_RELEASE)
                    return items[sel].cmd;      /* press, then let go on it */
                continue;
            }
            if (mouse.event == M_PRESS)
                return C_NONE;
            continue;
        }
        if ((k & KM_ALT) && menu_for_key(k) >= 0) {
            m = menu_for_key(k);
            sel = 0;
            continue;
        }
        if (k >= 32 && k < 127) {
            int ch = toupper(k);
            for (i = 0; i < n; i++)
                if (items[i].label && hotkey(items[i].label) == ch)
                    return items[i].cmd;
        }
    }
}

/* ---- dialog parts ---------------------------------------------------------------- */

void frame(int r, int c, int h, int w, const char *title)
{
    char t[80];
    box(r, c, h, w, attr[A_DIALOGFRAME], 1);
    fill(r + 1, c + 1, h - 2, w - 2, ' ', attr[A_DIALOG]);
    sprintf(t, " %.60s ", title);
    text(r, c + (w - (int)strlen(t)) / 2, t, attr[A_DIALOGFRAME], -1);
    shadow(r, c, h, w);
}

/* A button; returns its width. The focused one has an arrow each side,
 * as TK's buttons have (DS, DX): one look for the family. */
static int button(int r, int c, const char *label, int focus)
{
    char t[40];
    int n;
    sprintf(t, " %.30s ", label);
    hot(r, c, t, attr[focus ? A_BUTTONSEL : A_BUTTON], attr[focus ? A_BUTTONSEL : A_BUTTON]);
    n = hotlen(t);
    if (focus && n > 2) {
        put(r, c, 0x10, attr[A_BUTTONSEL]);
        put(r, c + n - 1, 0x11, attr[A_BUTTONSEL]);
    }
    return n;
}

/* ---- a line of text to type ------------------------------------------------------ */

int input_box(const char *title, const char *label, char *buf, int size)
{
    return input_check(title, label, buf, size, NULL, NULL);
}

int input_check(const char *title, const char *label, char *buf, int size, const char *check, int *on)
{
    int w = SC - 16 > 64 ? 64 : SC - 16, h = check ? 9 : 8, r = (SR - h) / 2, c = (SC - w) / 2;
    int len = (int)strlen(buf), pos = len, fresh = 1, off = 0, fw = w - 6, k, i, by = r + h - 3;
    int okx = c + w / 2 - 13, cax = c + w / 2 + 1;
    for (;;) {
        if (pos < off) off = pos;
        if (pos >= off + fw) off = pos - fw + 1;
        ed_paint();
        frame(r, c, h, w, title);
        text(r + 2, c + 3, label, attr[A_DIALOG], w - 6);
        fill(r + 3, c + 3, 1, fw, ' ', attr[A_INPUT]);
        for (i = 0; i < fw && off + i < len; i++)
            put(r + 3, c + 3 + i, (unsigned char)buf[off + i], attr[fresh && len ? A_SELECT : A_INPUT]);
        if (check) {
            text(r + 4, c + 3, *on ? "[x] " : "[ ] ", attr[A_DIALOG], -1);
            hot(r + 4, c + 7, check, attr[A_DIALOG], attr[A_DIALOGHOT]);
            text(r + 4, c + 8 + hotlen(check), "(Alt and its letter)", attr[A_DIALOG], -1);
        }
        button(by, okx, "    OK    ", 1);
        button(by, cax, "  Cancel  ", 0);
        show(r + 3, c + 3 + pos - off, 1);
        k = plat_key();
        if (k == DK_ENTER)
            return 1;
        if (k == DK_ESC)
            return 0;
        if (check && (k & KM_ALT) && toupper(KBASE(k)) == hotkey(check)) {
            *on = !*on;
            continue;
        }
        if (k == DK_MOUSE) {
            if (mouse.event == M_PRESS && mouse.row == by) {
                if (mouse.col >= okx && mouse.col < okx + 12) return 1;
                if (mouse.col >= cax && mouse.col < cax + 12) return 0;
            }
            if (check && mouse.event == M_PRESS && mouse.row == r + 4 && mouse.col >= c + 3 && mouse.col < c + 8 + hotlen(check))
                *on = !*on;
            if (mouse.event == M_PRESS && mouse.row == r + 3 && mouse.col >= c + 3 && mouse.col < c + 3 + fw) {
                pos = off + mouse.col - c - 3;
                if (pos > len) pos = len;
                fresh = 0;
            }
            continue;
        }
        switch (k) {
        case DK_LEFT: if (pos > 0) pos--; break;
        case DK_RIGHT: if (pos < len) pos++; break;
        case DK_HOME: pos = 0; break;
        case DK_END: pos = len; break;
        case DK_BACKSPACE:
            if (fresh) {
                len = pos = 0;
                buf[0] = 0;
            } else if (pos > 0) {
                memmove(buf + pos - 1, buf + pos, len - pos + 1);
                pos--;
                len--;
            }
            break;
        case DK_DEL:
            if (fresh) {
                len = pos = 0;
                buf[0] = 0;
            } else if (pos < len) {
                memmove(buf + pos, buf + pos + 1, len - pos);
                len--;
            }
            break;
        default:
            if (k >= 32 && k <= 255) {
                if (fresh) {
                    len = pos = 0;
                    buf[0] = 0;
                }
                if (len < size - 1) {
                    memmove(buf + pos + 1, buf + pos, len - pos + 1);
                    buf[pos++] = (char)k;
                    len++;
                }
            }
            break;
        }
        fresh = 0;
    }
}

/* ---- a message and buttons ---------------------------------------------------------- */

/* Words wrapped into lines of at most w characters; '\n' starts a line. */
int wrap(const char *s, int w, char lines[][72], int max)
{
    int n = 0;
    while (*s && n < max) {
        int len = 0, last = -1;
        while (s[len] && s[len] != '\n' && len < w) {
            if (s[len] == ' ')
                last = len;
            len++;
        }
        if (s[len] && s[len] != '\n' && last > 0)
            len = last;
        memcpy(lines[n], s, len);
        lines[n][len] = 0;
        n++;
        s += len;
        if (*s == ' ' || *s == '\n')
            s++;
    }
    return n;
}

int msg_box(const char *title, const char *msgtext, const char *const *buttons, int nb, int place)
{
    char lines[12][72];
    int n = wrap(msgtext, 52, lines, 12), w = 34, h, r, c, i, sel = 0, k, bw = 0, bx[8];
    for (i = 0; i < n; i++)
        if ((int)strlen(lines[i]) + 6 > w)
            w = (int)strlen(lines[i]) + 6;
    for (i = 0; i < nb; i++)
        bw += hotlen(buttons[i]) + 4;
    if (bw + 4 > w)
        w = bw + 4;
    h = n + 6;
    r = place == 1 ? 3 : place == 2 ? SR - h - 2 : (SR - h) / 2;
    c = (SC - w) / 2;
    for (;;) {
        int x = c + (w - bw) / 2 + 1;
        ed_paint();
        frame(r, c, h, w, title);
        for (i = 0; i < n; i++)
            text(r + 2 + i, c + 3, lines[i], attr[A_DIALOG], w - 6);
        for (i = 0; i < nb && i < 8; i++) {
            char t[40];
            sprintf(t, " %s ", buttons[i]);
            bx[i] = x;
            x += button(r + h - 3, x, t, i == sel) + 2;
        }
        show(0, 0, 0);
        k = plat_key();
        if (k == DK_ENTER)
            return sel;
        if (k == DK_ESC)
            return -1;
        if (k == DK_LEFT || k == (KM_SHIFT | DK_TAB))
            sel = (sel + nb - 1) % nb;
        else if (k == DK_RIGHT || k == DK_TAB)
            sel = (sel + 1) % nb;
        else if (k == DK_MOUSE) {
            if (mouse.event == M_PRESS && mouse.row == r + h - 3)
                for (i = 0; i < nb; i++)
                    if (mouse.col >= bx[i] && mouse.col < bx[i] + hotlen(buttons[i]) + 4)
                        return i;
        } else {
            int ch = toupper(KBASE(k));
            for (i = 0; i < nb; i++)
                if (hotkey(buttons[i]) && hotkey(buttons[i]) == ch)
                    return i;
        }
    }
}

/* ---- opening a file ----------------------------------------------------------------- */

typedef struct { char name[64]; int dir; } Entry;

static int entry_cmp(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    const char *p = x->name, *q = y->name;
    if (x->dir != y->dir)
        return y->dir - x->dir;
    if (!strcmp(p, ".."))
        return -1;
    if (!strcmp(q, ".."))
        return 1;
    for (; *p && tolower((unsigned char)*p) == tolower((unsigned char)*q); p++, q++)
        ;
    return tolower((unsigned char)*p) - tolower((unsigned char)*q);
}

static int list_dir(const char *dir, Entry **out)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    Entry *v = NULL;
    int n = 0, cap = 0;
    char full[DE_PATH];
    size_t dl = strlen(dir);
    int root = (dl == 1 && dir[0] == '/') || (dl == 3 && dir[1] == ':');
    if (d) {
        while ((e = readdir(d)) != NULL) {
            if (!strcmp(e->d_name, ".") || (root && !strcmp(e->d_name, "..")) || strlen(e->d_name) >= 64)
                continue;
            if (n == cap) {
                cap = cap ? cap * 2 : 64;
                v = xrealloc(v, cap * sizeof *v);
            }
            strcpy(v[n].name, e->d_name);
            path_join(dir, e->d_name, full);
            v[n].dir = !strcmp(e->d_name, "..") || is_dir_entry(e, full);
            n++;
        }
        closedir(d);
    }
    if (!root && (!n || strcmp(v[0].name, ".."))) {
        int found = 0, i;
        for (i = 0; i < n; i++)
            if (!strcmp(v[i].name, ".."))
                found = 1;
        if (!found) {
            v = xrealloc(v, (n + 1) * sizeof *v);
            strcpy(v[n].name, "..");
            v[n].dir = 1;
            n++;
        }
    }
    if (n)
        qsort(v, n, sizeof *v, entry_cmp);
    *out = v;
    return n;
}

static void parent(char *dir)
{
    char *s = strrchr(dir, '/');
    if (!s)
        return;
    if (s == dir)
        dir[1] = 0;                     /* / */
    else if (s == dir + 2 && dir[1] == ':')
        dir[3] = 0;                     /* d:/ */
    else
        *s = 0;
}

int open_box(char *path)
{
    char dir[DE_PATH], name[DE_PATH] = "", t[DE_PATH + 8];
    Entry *e = NULL;
    int n, sel = 0, top = 0, focus = 0, k, i, pos = 0;
    int w = SC - 12 > 66 ? 66 : SC - 12, h = SR - 4, r = 2, c = (SC - w) / 2, lh = h - 8;
    if (!getcwd(dir, sizeof dir))
        strcpy(dir, ".");
    for (i = 0; dir[i]; i++)
        if (dir[i] == '\\')
            dir[i] = '/';
    if (dir[0] && dir[1] == ':')
        dir[0] = (char)toupper((unsigned char)dir[0]);   /* D:/HELLO, as the titles have it */
    n = list_dir(dir, &e);
    for (;;) {
        int bx = c + w / 2 - 11;
        if (sel >= n) sel = n - 1;
        if (sel < 0) sel = 0;
        if (sel < top) top = sel;
        if (sel >= top + lh) top = sel - lh + 1;
        ed_paint();
        frame(r, c, h, w, "Open a file");
        hot(r + 2, c + 3, "~N~ame", attr[A_DIALOG], attr[A_DIALOGHOT]);
        fill(r + 2, c + 9, 1, w - 12, ' ', attr[A_INPUT]);
        text(r + 2, c + 9, name, attr[A_INPUT], w - 12);
        snprintf(t, sizeof t, "In %s", dir);
        text(r + 4, c + 3, t, attr[A_DIALOG], w - 6);
        for (i = 0; i < lh; i++) {
            int at = top + i, on = at == sel;
            fill(r + 5 + i, c + 3, 1, w - 6, ' ', attr[on && focus ? A_LISTSEL : A_LIST]);
            if (at < n) {
                snprintf(t, sizeof t, " %s%s", e[at].name, e[at].dir ? "\\" : "");
                text(r + 5 + i, c + 3, t, attr[on && focus ? A_LISTSEL : on ? A_LISTSEL : A_LIST], w - 6);
            }
        }
        button(r + h - 2, bx, "   Open   ", 1);
        button(r + h - 2, bx + 12, "  Cancel  ", 0);
        if (focus == 0)
            show(r + 2, c + 9 + pos, 1);
        else
            show(0, 0, 0);
        k = plat_key();
        if (k == DK_ESC) {
            free(e);
            return 0;
        }
        if (k == DK_TAB || k == (KM_SHIFT | DK_TAB)) {
            focus = !focus;
            continue;
        }
        if (k == DK_MOUSE) {
            int row = mouse.row - r - 5;
            if (mouse.event != M_PRESS)
                continue;
            if (mouse.row == r + h - 2 && mouse.col >= bx + 12 && mouse.col < bx + 24) {
                free(e);
                return 0;
            }
            if (mouse.row == r + h - 2 && mouse.col >= bx && mouse.col < bx + 12)
                k = DK_ENTER;
            else if (row >= 0 && row < lh && top + row < n && mouse.col > c && mouse.col < c + w - 1) {
                if (focus && sel == top + row)
                    k = DK_ENTER;        /* a second click opens it */
                else {
                    sel = top + row;
                    focus = 1;
                    continue;
                }
            } else if (mouse.row == r + 2) {
                focus = 0;
                continue;
            } else
                continue;
        }
        if (k == DK_ENTER) {
            if (focus == 0 && name[0]) {
                int abs = name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':');
                if (abs)
                    strcpy(t, name);
                else
                    path_join(dir, name, t);
                if (is_dir(t)) {
                    strcpy(dir, t);
                    name[0] = 0;
                    pos = 0;
                    free(e);
                    n = list_dir(dir, &e);
                    sel = top = 0;
                    continue;
                }
                strcpy(path, t);
                free(e);
                return 1;
            }
            if (n == 0)
                continue;
            if (e[sel].dir) {
                if (!strcmp(e[sel].name, ".."))
                    parent(dir);
                else {
                    path_join(dir, e[sel].name, t);
                    strcpy(dir, t);
                }
                free(e);
                n = list_dir(dir, &e);
                sel = top = 0;
                continue;
            }
            path_join(dir, e[sel].name, path);
            free(e);
            return 1;
        }
        if (focus == 1) {
            if (k == DK_UP) sel--;
            else if (k == DK_DOWN) sel++;
            else if (k == DK_PGUP) sel -= lh;
            else if (k == DK_PGDN) sel += lh;
            else if (k == DK_HOME) sel = 0;
            else if (k == DK_END) sel = n - 1;
            else if (k >= 32 && k < 256) {
                focus = 0;              /* typing goes to the name */
                name[0] = 0;
                pos = 0;
            }
            if (focus == 1)
                continue;
        }
        if (k == DK_DOWN || k == DK_UP) {
            focus = 1;
            continue;
        }
        if (k == DK_BACKSPACE && pos > 0) {
            memmove(name + pos - 1, name + pos, strlen(name + pos) + 1);
            pos--;
        } else if (k == DK_LEFT && pos > 0)
            pos--;
        else if (k == DK_RIGHT && name[pos])
            pos++;
        else if (k >= 32 && k < 256 && (int)strlen(name) < w - 13) {
            memmove(name + pos + 1, name + pos, strlen(name + pos) + 1);
            name[pos++] = (char)k;
        }
    }
}

/* ---- a list to pick from ----------------------------------------------------------- */

static void window(const char *title, const char *keys, int *r, int *c, int *w, int *h)
{
    char t[100];
    *w = SC - 4 > 76 ? 76 : SC - 4;
    *h = SR - 2;
    *r = 1;
    *c = (SC - *w) / 2;
    ed_paint();
    box(*r, *c, *h, *w, attr[A_HELPHEAD], 1);
    fill(*r + 1, *c + 1, *h - 2, *w - 2, ' ', attr[A_HELP]);
    snprintf(t, sizeof t, " %.70s ", title);
    text(*r, *c + (*w - (int)strlen(t)) / 2, t, attr[A_HELPHEAD], *w - 4);
    hot(*r + *h - 1, *c + 2, keys, attr[A_HELPHEAD], attr[A_HELPHEAD]);
    shadow(*r, *c, *h, *w);
}

/* A lit line's rows, at most: enough for all MSG_MAX characters however
 * they wrap (a row of w columns takes at least w/2 + 1 of them, and the
 * list is never narrower than 11), so Right reaches the end of any. */
#define LIT_ROWS (MSG_MAX / 6 + 2)
int pick_run(const Pick *p, int sel)
{
    static char t[2048], lines[LIT_ROWS][72];
    char f[32] = "", tag[16];
    int top = 0, n = p->count(f), k, i, tags = 0, lit_from = 0, lit_sel = -1, item_at[132];
    for (;;) {
        int r, c, w, h, lh, row, tw, nl = 1, shown;
        if (sel >= n) sel = n - 1;
        if (sel < 0) sel = 0;
        if (sel != lit_sel)
            lit_from = 0;              /* another line lit: its first row */
        lit_sel = sel;
        window(p->title, p->keys, &r, &c, &w, &h);
        row = r + 1;
        if (p->filter) {
            hot(r + 2, c + 3, "~Find~ ", attr[A_HELP], attr[A_HELPHEAD]);
            fill(r + 2, c + 8, 1, 30, ' ', attr[A_INPUT]);
            text(r + 2, c + 8, f, attr[A_INPUT], 30);
            snprintf(t, sizeof t, "%d of them", n);
            text(r + 2, c + 41, t, attr[A_HELP], -1);
            row = r + 4;
        }
        lh = r + h - 1 - row;
        if (lh > 132)
            lh = 132;
        if (sel < top) top = sel;
        if (sel >= top + lh) top = sel - lh + 1;
        if (top < 0) top = 0;
        /* a column for the tags, if any line has one */
        for (i = 0, tags = 0; i < lh && top + i < n; i++) {
            int role;
            p->item(top + i, tag, t, sizeof t, &role);
            if (tag[0] && (int)strlen(tag) + 2 > tags)
                tags = (int)strlen(tag) + 2;
        }
        tw = w - 4 - (tags ? tags + 1 : 0);
        /* The lit line, if it is longer than the list is wide, is wrapped
         * onto the rows below it, up to LIT_ROWS rows: a long message is read
         * whole. If it needs more rows than the window has, Right and Left
         * scroll it. The lines before it make room for it (top), and each row
         * remembers its line, for the mouse. */
        if (n) {
            int role;
            p->item(sel, tag, t, sizeof t, &role);
            if ((int)strlen(t) > tw && tw > 10)
                nl = wrap(t, tw < 71 ? tw : 71, lines, LIT_ROWS);
        }
        if (lit_from > nl - 1)
            lit_from = nl - 1;
        if (lit_from < 0)
            lit_from = 0;
        shown = nl - lit_from < lh ? nl - lit_from : lh;
        while (top < sel && (sel - top) + shown > lh)
            top++;
        for (k = 0; k < lh; k++)
            item_at[k] = -1;
        for (i = 0, k = 0; k < lh && top + i < n; i++) {
            int role, on = top + i == sel, x = c + 2, rows = on ? shown : 1, j;
            p->item(top + i, tag, t, sizeof t, &role);
            for (j = 0; j < rows && k < lh; j++, k++) {
                item_at[k] = top + i;
                fill(row + k, c + 1, 1, w - 2, ' ', attr[on ? A_LISTSEL : A_HELP]);
                if (tags && j == 0 && tag[0]) {
                    fill(row + k, x, 1, tags, ' ', attr[role]);
                    text(row + k, x + 1, tag, attr[role], tags - 1);
                }
                text(row + k, x + (tags ? tags + 1 : 0), on && nl > 1 ? lines[lit_from + j] : t, attr[on ? A_LISTSEL : A_HELP], tw);
            }
        }
        if (!n)
            text(row, c + 3, p->filter && f[0] ? "Nothing matches." : "There's nothing here.", attr[A_HELP], -1);
        fill(SR - 1, 0, 1, SC, ' ', attr[A_STATUS]);
        if (n && p->info) {
            const char *in = p->info(sel);
            text(SR - 1, 1, in ? in : "", attr[A_STATUS], SC - 2);
        }
        show(r + 2, c + 8 + (int)strlen(f), p->filter);
        k = plat_key();
        if (k == DK_ESC)
            return -1;
        if (p->tab && (k == DK_TAB || k == (KM_SHIFT | DK_TAB)))
            return PICK_TAB;
        if (k == DK_ENTER)
            return n ? sel : -1;
        if (k == DK_UP || k == DK_DOWN) {
            int d = k == DK_UP ? -1 : 1, to = sel + d;
            while (p->skip && to >= 0 && to < n && p->skip(to))
                to += d;
            if (to >= 0 && to < n)
                sel = to;                /* (none further that counts: it stays) */
        }
        else if (k == DK_RIGHT) lit_from++;          /* the lit line's further rows */
        else if (k == DK_LEFT) lit_from--;
        else if (k == DK_DEL && p->del && n) {
            if (p->del(sel))
                n = p->count(f);
        } else if (k == DK_PGUP) sel -= lh;
        else if (k == DK_PGDN) sel += lh;
        else if (k == (KM_CTRL | DK_HOME) || (!p->filter && k == DK_HOME)) sel = 0;
        else if (k == (KM_CTRL | DK_END) || (!p->filter && k == DK_END)) sel = n - 1;
        else if (p->filter && k == DK_BACKSPACE && f[0]) {
            f[strlen(f) - 1] = 0;
            n = p->count(f);
            sel = top = 0;
        } else if (p->filter && k >= 32 && k < 127 && strlen(f) < sizeof f - 1) {
            size_t l = strlen(f);
            f[l] = (char)k;
            f[l + 1] = 0;
            n = p->count(f);
            sel = top = 0;
        } else if (k == DK_MOUSE && mouse.event == M_PRESS) {
            int at = mouse.row - row;
            if (at >= 0 && at < lh && item_at[at] >= 0 && mouse.col > c && mouse.col < c + w - 1)
                return item_at[at];            /* the line drawn on that row */
            if (mouse.row < r || mouse.row >= r + h || mouse.col < c || mouse.col >= c + w)
                return -1;
        }
    }
}

/* ---- the screen's size ------------------------------------------------------------ */

static ScreenSize sizes[16];
static int nsizes;

/* Line 0 is "DOSDev's setting" (or DOS's own size): no size of DE's own.
 * The display's sizes follow. */
static int size_count(const char *filter)
{
    (void)filter;
    nsizes = plat_sizes(sizes, 16);
    return nsizes + 1;
}

/* What line 0 stands for: DOSDev's size if it says one the display
 * offers, else DOS's own. */
static void size_default(int *r, int *c)
{
    int i;
    if (dosdev_screen(r, c))
        for (i = 0; i < nsizes; i++)
            if (sizes[i].rows == *r && sizes[i].cols == *c)
                return;
    plat_dos_size(r, c);
}

static void size_item(int i, char *tag, char *t, int size, int *role)
{
    int r, c;
    *role = A_HELPHEAD;
    if (i == 0) {
        int dr, dc;
        strcpy(tag, opt_cols ? "" : "now");
        size_default(&r, &c);              /* the size it will really be */
        if (dosdev_screen(&dr, &dc) && dr == r && dc == c)
            snprintf(t, size, "DOSDev's setting (%dx%d)", c, r);
        else
            snprintf(t, size, "DOS's own size (%dx%d)", c, r);
        return;
    }
    i--;
    strcpy(tag, opt_cols && sizes[i].rows == SR && sizes[i].cols == SC ? "now" : "");
    snprintf(t, size, "%3d columns, %2d rows    %s", sizes[i].cols, sizes[i].rows, sizes[i].how);
}

static const char *size_info(int i)
{
    static char t[80];
    if (i == 0)
        return "No size of DE's own: the one DOSDev asks for, or DOS's";
    snprintf(t, sizeof t, "%d characters on the screen at once", sizes[i - 1].rows * sizes[i - 1].cols);
    return t;
}

/* Options > Screen size: DOSDev's (or DOS's) size, then the text screens
 * this display can show. The one picked is kept for Save options. */
void size_box(void)
{
    static const Pick p = { "Screen size", " Enter Use it   Esc Cancel ", size_count, size_item, size_info, 0, NULL, NULL, 0 };
    int i, now = 0, r, c;
    size_count("");
    for (i = 0; i < nsizes; i++)
        if (opt_cols && sizes[i].rows == SR && sizes[i].cols == SC)
            now = i + 1;
    i = pick_run(&p, now);
    if (i < 0 || i > nsizes)
        return;
    if (i == 0) {
        opt_rows = opt_cols = 0;           /* Save options writes no screen= now */
        size_default(&r, &c);
        if (r != SR || c != SC)
            scr_size(r, c);
        ed_message(0, "The screen is %d by %d: no size of DE's own.", SC, SR);
        return;
    }
    i--;
    if (sizes[i].rows == SR && sizes[i].cols == SC) {
        opt_rows = SR;
        opt_cols = SC;
        return;
    }
    if (scr_size(sizes[i].rows, sizes[i].cols) == 0) {
        opt_rows = SR;
        opt_cols = SC;
        ed_message(0, "The screen is now %d by %d. Options > Save options keeps it.", SC, SR);
    } else
        ed_message(1, "The screen can't be %d by %d here.", sizes[i].cols, sizes[i].rows);
}

/* Something is happening that takes a while: say so, and go on. */
static int busy_r, busy_c, busy_w;
void busy_box(const char *title, const char *line1, const char *line2)
{
    int w = SC - 16 > 64 ? 64 : SC - 16, h = 6, r = (SR - h) / 2, c = (SC - w) / 2;
    ed_paint();
    frame(r, c, h, w, title);
    text(r + 2, c + 3, line1, attr[A_DIALOG], w - 6);
    text(r + 3, c + 3, line2 ? line2 : "", attr[A_DIALOG], w - 6);
    busy_r = r;
    busy_c = c;
    busy_w = w;
    show(0, 0, 0);
}

/* ... and the seconds it has taken, counted by the platform while the
 * next command runs (a build): "   0 s", at the box's right. */
void busy_seconds(void)
{
    int col = busy_c + busy_w - 10;
    text(busy_r + 3, col, "   0 s", attr[A_DIALOG], -1);
    show(0, 0, 0);
    plat_ticker(busy_r + 3, col);
}
