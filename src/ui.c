/* ui.c - ArabicLib: full-screen GTK2 app for jailbroken Kindles.
 *
 * The screens copy the KOReader "Arabic Library" plugin:
 *   - a title bar (centred title, close button) over a flat list of rows,
 *     each row "text ........ source", a thin line between rows;
 *   - a page bar at the bottom:  <<  <  Page 1 of 12  >  >>  (tap the page
 *     number to jump to a page);
 *   - Home (plugin button dialog), Sources, book lists with "Filter this
 *     list...", search results with "New search..." and "Filter these
 *     results...", the book screen with one "Download PDF" row per format,
 *     "Download ALL book formats" and "Download EVERYTHING";
 *   - an input screen with the keyboard at the bottom (Arabic / English),
 *     used for search, filter, download folder and "go to page".
 *
 * There is ONE top-level window only.  The old version opened the keyboard
 * as a modal GTK dialog, i.e. a second X window that the Kindle window
 * manager does not manage; that is what made the app disappear on Search.
 *
 * Only long-standing GTK 2.x calls are used. */
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <libgen.h>
#include <limits.h>
#include "core.h"
#include "net.h"

#define MAXROWS 24              /* row widgets built; per_page <= MAXROWS */
#define MAX_FILES 24
#define MAX_RESULTS 300         /* same limit as the plugin */
#define MAXSRC 9
#define MAXKEYS 128

typedef enum { V_HOME, V_SOURCES, V_LIST, V_RESULTS, V_BOOK, V_INPUT, V_INFO } View;
typedef enum { IN_SEARCH, IN_FILTER, IN_FOLDER, IN_GOTO } InPurpose;
enum { RK_BACK = 1, RK_ACT, RK_SRC, RK_BOOK, RK_FILE, RK_NOTE };
enum { ACT_SOURCES = 1, ACT_SEARCH, ACT_FOLDER, ACT_TEST, ACT_RELOAD, ACT_EXIT,
       ACT_NEWSEARCH, ACT_FILTER, ACT_DL_BOOKS, ACT_DL_ALL };

typedef struct { int kind, a; } Row;
typedef struct { View view; int page; } Frame;

typedef struct {
    int mode;                       /* 0 search results, 1 browse a source */
    char keyword[256], filter[256];
    int src;                        /* browse: 0 = all, i = sources[i-1] */
    int *hits; int nhits;           /* ranked list (before the filter) */
    int *shown; int nshown; int shown_owned;
} Results;

typedef struct {
    GtkWidget *win, *title, *close_btn;
    GtkWidget *rows_box, *row[MAXROWS], *row_text[MAXROWS], *row_mand[MAXROWS], *row_sep[MAXROWS];
    GtkWidget *status_box, *status, *cancel_btn;
    GtkWidget *pager, *pg_first, *pg_prev, *pg_page, *pg_next, *pg_last;
    GtkWidget *info_box, *info_text, *info_ok;
    GtkWidget *input_box, *in_text, *in_btn[3], *kb_ar, *kb_en;
    GtkWidget *kb_key[MAXKEYS]; char kb_base[MAXKEYS][24]; int kb_letter[MAXKEYS]; int nkeys;

    int sw, sh, margin, title_h, foot_h, status_h, rowh, per_page;
    double sc;
    char f_item[48], f_title[48], f_small[48], f_input[48], f_info[48];

    char app_dir[PATH_MAX], dl_dir[PATH_MAX + 16], tmp_page[PATH_MAX];
    Catalog cat;
    char sources[MAXSRC][32]; int src_count[MAXSRC]; int nsources;

    View view; int page;
    Frame stack[16]; int sp;
    Row *rows; int nrows, rows_cap;
    Results R;

    /* input screen */
    InPurpose in_purpose; char in_text_buf[256]; int in_shift, in_en;
    /* info screen */
    char info_buf[2048]; View info_prev;

    /* book */
    const Entry *book;
    char book_url[1536];
    FileLink files[MAX_FILES]; int nfiles;

    /* jobs: 0 none, 1 book page, 2 download, 3 connection test */
    Job job; int job_kind; guint timer;
    int dlq[MAX_FILES], ndlq, dlpos, dl_saved, dl_skipped;
    char dl_failed[256], dl_final[PATH_MAX + 16], dl_part[PATH_MAX + 32];
    int test_i; char test_lines[1024];

    long back_guard_ms, last_back_ms;
} App;

static App A;

static const char *const TEST_NAME[] = { "waqfeya", "saaid", "darulkutub", NULL };
static const char *const TEST_URL[] = { "https://waqfeya.net/books", "https://saaid.org/book/index.php",
                                        "https://www.darulkutub.co/", NULL };

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void set_font(GtkWidget *w, const char *font)
{
    PangoFontDescription *fd = pango_font_description_from_string(font);
    gtk_widget_modify_font(w, fd);
    pango_font_description_free(fd);
}

static void set_status(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    gchar *s = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    gtk_label_set_text(GTK_LABEL(A.status), s);
    g_free(s);
}

static const char *source_long_name(const char *src)
{
    if (!strcmp(src, "Waqfeya")) return "\xD8\xA7\xD9\x84\xD9\x85\xD9\x83\xD8\xAA\xD8\xA8\xD8\xA9 \xD8\xA7\xD9\x84\xD9\x88\xD9\x82\xD9\x81\xD9\x8A\xD8\xA9 (waqfeya.net)";
    if (!strcmp(src, "Saaid")) return "\xD8\xB5\xD9\x8A\xD8\xAF \xD8\xA7\xD9\x84\xD9\x81\xD9\x88\xD8\xA7\xD8\xA6\xD8\xAF (saaid.org)";
    if (!strcmp(src, "DarulKutub")) return "\xD8\xAF\xD8\xA7\xD8\xB1 \xD8\xA7\xD9\x84\xD9\x83\xD8\xAA\xD8\xA8 (darulkutub.co)";
    return src;
}

static void count_sources(void)
{
    memset(A.src_count, 0, sizeof A.src_count);
    A.nsources = catalog_sources(&A.cat, A.sources, MAXSRC);
    for (int i = 0; i < A.cat.n; i++)
        for (int s = 0; s < A.nsources; s++)
            if (!strcmp(A.cat.e[i].src, A.sources[s])) { A.src_count[s]++; break; }
}

/* ------------------------------------------------------------------ */
/* results state                                                       */
/* ------------------------------------------------------------------ */

static void results_free(void)
{
    if (A.R.shown_owned) free(A.R.shown);
    free(A.R.hits);
    memset(&A.R, 0, sizeof A.R);
}

static void apply_filter(void)
{
    if (A.R.shown_owned) free(A.R.shown);
    A.R.shown = NULL; A.R.shown_owned = 0; A.R.nshown = 0;
    if (A.R.filter[0]) {
        A.R.nshown = catalog_filter(&A.cat, A.R.hits, A.R.nhits, A.R.filter, &A.R.shown);
        A.R.shown_owned = 1;
    } else {
        A.R.shown = A.R.hits;
        A.R.nshown = A.R.nhits;
    }
}

static int run_search(const char *kw)
{
    results_free();
    A.R.mode = 0;
    snprintf(A.R.keyword, sizeof A.R.keyword, "%s", kw);
    A.R.nhits = catalog_rank(&A.cat, kw, NULL, &A.R.hits);
    apply_filter();
    return A.R.nhits;
}

static void run_browse(int src)
{
    results_free();
    A.R.mode = 1;
    A.R.src = src;
    snprintf(A.R.keyword, sizeof A.R.keyword, "%s", src > 0 ? source_long_name(A.sources[src - 1]) : "All sources");
    A.R.nhits = catalog_rank(&A.cat, "", src > 0 ? A.sources[src - 1] : NULL, &A.R.hits);
    apply_filter();
}

/* ------------------------------------------------------------------ */
/* rows                                                                */
/* ------------------------------------------------------------------ */

static void rows_add(int kind, int a)
{
    if (A.nrows == A.rows_cap) {
        int nc = A.rows_cap ? A.rows_cap * 2 : 512;
        Row *nr = realloc(A.rows, sizeof(Row) * (size_t)nc);
        if (!nr) return;
        A.rows = nr; A.rows_cap = nc;
    }
    A.rows[A.nrows].kind = kind;
    A.rows[A.nrows].a = a;
    A.nrows++;
}

static int book_file_count(int extras)
{
    int n = 0;
    for (int i = 0; i < A.nfiles; i++) if (is_extra_ext(A.files[i].ext) == extras) n++;
    return n;
}

static void build_rows(void)
{
    A.nrows = 0;
    switch (A.view) {
    case V_HOME:
        rows_add(RK_ACT, ACT_SOURCES);
        rows_add(RK_ACT, ACT_SEARCH);
        rows_add(RK_ACT, ACT_FOLDER);
        rows_add(RK_ACT, ACT_TEST);
        rows_add(RK_ACT, ACT_RELOAD);
        rows_add(RK_ACT, ACT_EXIT);
        break;
    case V_SOURCES:
        rows_add(RK_BACK, 0);
        rows_add(RK_SRC, 0);
        for (int i = 0; i < A.nsources; i++) rows_add(RK_SRC, i + 1);
        break;
    case V_LIST:
        rows_add(RK_BACK, 0);
        rows_add(RK_ACT, ACT_FILTER);
        for (int i = 0; i < A.R.nshown; i++) rows_add(RK_BOOK, A.R.shown[i]);
        if (A.R.nshown == 0) rows_add(RK_NOTE, 1);
        break;
    case V_RESULTS:
        rows_add(RK_BACK, 0);
        rows_add(RK_ACT, ACT_NEWSEARCH);
        rows_add(RK_ACT, ACT_FILTER);
        for (int i = 0; i < A.R.nshown && i < MAX_RESULTS; i++) rows_add(RK_BOOK, A.R.shown[i]);
        if (A.R.nshown == 0) rows_add(RK_NOTE, 1);
        else if (A.R.nshown > MAX_RESULTS) rows_add(RK_NOTE, 2);
        break;
    case V_BOOK: {
        int nb = book_file_count(0), ne = book_file_count(1);
        for (int i = 0; i < A.nfiles; i++) if (!is_extra_ext(A.files[i].ext)) rows_add(RK_FILE, i);
        if (nb > 1) rows_add(RK_ACT, ACT_DL_BOOKS);
        for (int i = 0; i < A.nfiles; i++) if (is_extra_ext(A.files[i].ext)) rows_add(RK_FILE, i);
        if (ne > 0 && nb > 0) rows_add(RK_ACT, ACT_DL_ALL);
        rows_add(RK_BACK, 0);
        break;
    }
    default: break;
    }
}

static const char *act_label(int a)
{
    switch (a) {
    case ACT_SOURCES: return "Browse libraries (all sources)\xE2\x80\xA6";
    case ACT_SEARCH: return "Search\xE2\x80\xA6";
    case ACT_FOLDER: return "Download folder\xE2\x80\xA6";
    case ACT_TEST: return "Test connection (all sources)";
    case ACT_RELOAD: return "Reload saved catalog";
    case ACT_EXIT: return "Exit to Kindle";
    case ACT_NEWSEARCH: return "New search\xE2\x80\xA6";
    case ACT_DL_BOOKS: return "Download ALL book formats";
    case ACT_DL_ALL: return "Download EVERYTHING (books + cover + metadata)";
    default: return "";
    }
}

static void upper_ext(const char *ext, char *up, size_t usz)
{
    snprintf(up, usz, "%s", ext);
    for (char *p = up; *p; p++) *p = (char)g_ascii_toupper(*p);
}

static void file_label(int i, char *out, size_t osz)
{
    const char *ext = A.files[i].ext;
    char up[16];
    upper_ext(ext, up, sizeof up);
    if (is_extra_ext(ext)) {
        if (!strcmp(ext, "opf")) snprintf(out, osz, "Download Metadata (.opf)");
        else if (!strcmp(ext, "mp3") || !strcmp(ext, "m4a") || !strcmp(ext, "ogg")) snprintf(out, osz, "Download Audio (.%s)", ext);
        else if (!strcmp(ext, "mp4") || !strcmp(ext, "webm")) snprintf(out, osz, "Download Video (.%s)", ext);
        else snprintf(out, osz, "Download Cover (.%s)", ext);
        return;
    }
    int total = 0, seen = 0;
    for (int k = 0; k < A.nfiles; k++)
        if (!strcmp(A.files[k].ext, ext) && !is_extra_ext(A.files[k].ext)) { total++; if (k <= i) seen++; }
    if (total > 1) snprintf(out, osz, "Download %s #%d", up, seen);
    else snprintf(out, osz, "Download %s", up);
}

static void row_label(const Row *r, char *text, size_t tsz, char *mand, size_t msz)
{
    mand[0] = 0;
    switch (r->kind) {
    case RK_BACK: snprintf(text, tsz, "\xE2\x80\xB9 Back"); break;
    case RK_ACT:
        if (r->a == ACT_FILTER) {
            if (A.R.filter[0]) snprintf(text, tsz, "Filter: %s  (tap to change)", A.R.filter);
            else snprintf(text, tsz, A.R.mode == 1 ? "Filter this list\xE2\x80\xA6" : "Filter these results\xE2\x80\xA6");
        } else snprintf(text, tsz, "%s", act_label(r->a));
        break;
    case RK_SRC:
        if (r->a == 0) { snprintf(text, tsz, "All sources"); snprintf(mand, msz, "%d", A.cat.n); }
        else { snprintf(text, tsz, "%s", source_long_name(A.sources[r->a - 1])); snprintf(mand, msz, "%d", A.src_count[r->a - 1]); }
        break;
    case RK_BOOK: {
        const Entry *e = &A.cat.e[r->a];
        utf8_clip(e->title, 220, text, tsz);
        snprintf(mand, msz, "%s", e->src);
        break;
    }
    case RK_FILE: file_label(r->a, text, tsz); break;
    case RK_NOTE:
        if (r->a == 1) snprintf(text, tsz, "Nothing matches \xE2\x80\x94 tap \"Filter\" above to change it.");
        else snprintf(text, tsz, "Showing the best %d of %d matches \xE2\x80\x94 filter or add more words to narrow it down.",
                      MAX_RESULTS, A.R.nshown);
        break;
    default: text[0] = 0; break;
    }
}

/* ------------------------------------------------------------------ */
/* rendering                                                           */
/* ------------------------------------------------------------------ */

static int page_count(void)
{
    int n = (A.nrows + A.per_page - 1) / A.per_page;
    return n < 1 ? 1 : n;
}

static void title_text(char *out, size_t osz)
{
    char kw[300];
    switch (A.view) {
    case V_HOME: snprintf(out, osz, "Arabic Library (\xD8\xA7\xD9\x84\xD9\x85\xD9\x83\xD8\xAA\xD8\xA8\xD8\xA9 \xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9)"); break;
    case V_SOURCES: snprintf(out, osz, "Sources"); break;
    case V_LIST:
        utf8_clip(A.R.keyword, 120, kw, sizeof kw);
        if (A.R.filter[0]) snprintf(out, osz, "%s + %s (%d)", kw, A.R.filter, A.R.nshown);
        else snprintf(out, osz, "%s (%d)", kw, A.R.nshown);
        break;
    case V_RESULTS:
        utf8_clip(A.R.keyword, 120, kw, sizeof kw);
        if (A.R.filter[0]) snprintf(out, osz, "Search: %s + %s (%d)", kw, A.R.filter, A.R.nshown);
        else snprintf(out, osz, "Search: %s (%d)", kw, A.R.nshown);
        break;
    case V_BOOK: utf8_clip(A.book ? A.book->title : "", 160, out, osz); break;
    case V_INPUT:
        snprintf(out, osz, "%s", A.in_purpose == IN_SEARCH ? "Search Arabic Library" :
                 A.in_purpose == IN_FILTER ? "Filter by title or author" :
                 A.in_purpose == IN_FOLDER ? "Download folder" : "Go to page");
        break;
    default: snprintf(out, osz, "Arabic Library"); break;
    }
}

static void input_refresh(void)
{
    const char *hint = A.in_purpose == IN_SEARCH ? "Title, author or keywords\xE2\x80\xA6" :
                       A.in_purpose == IN_FILTER ? "Words in the title or author\xE2\x80\xA6" :
                       A.in_purpose == IN_GOTO ? "Page number" : "";
    gchar *m;
    if (A.in_text_buf[0]) m = g_markup_printf_escaped("%s|", A.in_text_buf);
    else m = g_markup_printf_escaped("<span foreground=\"#777777\">%s</span>|", hint);
    gtk_label_set_markup(GTK_LABEL(A.in_text), m);
    g_free(m);
}

static void render(void)
{
    char buf[512], text[512], mand[48];

    int is_list = (A.view != V_INPUT && A.view != V_INFO);
    if (is_list) { gtk_widget_show(A.rows_box); gtk_widget_show(A.status_box); }
    else { gtk_widget_hide(A.rows_box); gtk_widget_hide(A.status_box); }
    if (A.view == V_INFO) gtk_widget_show(A.info_box); else gtk_widget_hide(A.info_box);
    if (A.view == V_INPUT) gtk_widget_show(A.input_box); else gtk_widget_hide(A.input_box);

    title_text(buf, sizeof buf);
    gtk_label_set_text(GTK_LABEL(A.title), buf);

    if (A.view == V_INPUT) { gtk_widget_hide(A.pager); input_refresh(); return; }
    if (A.view == V_INFO) { gtk_widget_hide(A.pager); return; }

    build_rows();
    int pages = page_count();
    if (A.page >= pages) A.page = pages - 1;
    if (A.page < 0) A.page = 0;
    int home = (A.view == V_HOME);
    int rh = home ? A.rowh * 3 / 2 : A.rowh;
    int rw = A.sw - 2 * A.margin;
    for (int i = 0; i < MAXROWS; i++) {
        int idx = A.page * A.per_page + i;
        if (i < A.per_page && idx < A.nrows) {
            const Row *r = &A.rows[idx];
            row_label(r, text, sizeof text, mand, sizeof mand);
            gtk_label_set_text(GTK_LABEL(A.row_text[i]), text);
            gtk_label_set_text(GTK_LABEL(A.row_mand[i]), mand);
            gtk_misc_set_alignment(GTK_MISC(A.row_text[i]), home ? 0.5f : 0.0f, 0.5f);
            int mw = (mand[0] && !home) ? (int)(200 * A.sc) : 0;
            gtk_widget_set_size_request(A.row_text[i], rw - 40 - mw, -1);
            gtk_widget_set_size_request(A.row[i], rw, rh - 3);
            gtk_widget_show(A.row[i]);
            gtk_widget_show(A.row_sep[i]);
            if (mand[0] && !home) gtk_widget_show(A.row_mand[i]); else gtk_widget_hide(A.row_mand[i]);
        } else {
            gtk_widget_hide(A.row[i]);
            gtk_widget_hide(A.row_sep[i]);
        }
    }

    if (home) gtk_widget_hide(A.pager);
    else {
        gtk_widget_show(A.pager);
        gchar *p = g_strdup_printf("Page %d of %d", A.page + 1, pages);
        gtk_button_set_label(GTK_BUTTON(A.pg_page), p);
        g_free(p);
        gtk_widget_set_sensitive(A.pg_first, A.page > 0);
        gtk_widget_set_sensitive(A.pg_prev, A.page > 0);
        gtk_widget_set_sensitive(A.pg_next, A.page + 1 < pages);
        gtk_widget_set_sensitive(A.pg_last, A.page + 1 < pages);
    }
}

static void go(View v)
{
    if (A.sp < 16) { A.stack[A.sp].view = A.view; A.stack[A.sp].page = A.page; A.sp++; }
    A.view = v; A.page = 0;
    render();
}

static void replace_view(View v) { A.view = v; A.page = 0; render(); }

static void quit_app(void) { gtk_main_quit(); }

static void job_abort(void)
{
    if (A.job_kind) {
        job_cancel(&A.job);
        if (A.job_kind == 2) unlink(A.dl_part);
        A.job_kind = 0;
    }
    gtk_widget_hide(A.cancel_btn);
}

static void back(void)
{
    long t = now_ms();
    if (A.back_guard_ms && t - A.last_back_ms < A.back_guard_ms) return;   /* double tap */
    A.last_back_ms = t;
    job_abort();
    set_status(" ");
    if (A.sp == 0) { quit_app(); return; }
    A.sp--;
    A.view = A.stack[A.sp].view;
    A.page = A.stack[A.sp].page;
    render();
}

static void show_info(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(A.info_buf, sizeof A.info_buf, fmt, ap);
    va_end(ap);
    gtk_label_set_text(GTK_LABEL(A.info_text), A.info_buf);
    if (A.view != V_INFO) A.info_prev = A.view;
    A.view = V_INFO;
    render();
}

static void on_info_ok(GtkWidget *b, gpointer d)
{
    (void)b; (void)d;
    A.view = A.info_prev;
    render();
}

static void lipc_keep_awake(int on)
{
    char cmd[160];
    snprintf(cmd, sizeof cmd, "lipc-set-prop com.lab126.powerd preventScreenSaver %d >/dev/null 2>&1", on);
    if (system(cmd)) { /* not a Kindle: ignore */ }
}

/* ------------------------------------------------------------------ */
/* configuration                                                       */
/* ------------------------------------------------------------------ */

static void read_config(void)
{
    char path[PATH_MAX + 16];
    snprintf(path, sizeof path, "%s/config.txt", A.app_dir);
    char *txt = read_file(path, 8192);
    if (!txt) return;
    for (char *line = strtok(txt, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (!strncmp(line, "download_dir=", 13) && line[13]) snprintf(A.dl_dir, sizeof A.dl_dir, "%s", line + 13);
    }
    free(txt);
}

static int save_download_dir(const char *dir_in)
{
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", dir_in);
    size_t n = strlen(dir);
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == ' ')) dir[--n] = 0;
    if (dir[0] != '/') return -1;
    snprintf(A.dl_dir, sizeof A.dl_dir, "%s", dir);
    mkdir_p(A.dl_dir);
    char path[PATH_MAX + 16];
    snprintf(path, sizeof path, "%s/config.txt", A.app_dir);
    FILE *f = fopen(path, "w");
    if (!f) return -2;
    fprintf(f, "# Arabic Library settings\ndownload_dir=%s\n", A.dl_dir);
    fclose(f);
    return 0;
}

static void reload_catalog(void)
{
    results_free();
    catalog_free(&A.cat);
    char idx[PATH_MAX + 32];
    snprintf(idx, sizeof idx, "%s/catalog/index.txt", A.app_dir);
    catalog_load(&A.cat, idx);
    count_sources();
    if (A.cat.n > 0) set_status("Catalog reloaded: %d books in %d libraries.", A.cat.n, A.nsources);
    else show_info("Catalog not found.\nCopy index.txt to ArabicLib/catalog/");
}

/* ------------------------------------------------------------------ */
/* jobs (book page, downloads, connection test)                        */
/* ------------------------------------------------------------------ */

static gboolean job_tick(gpointer data);

static void start_timer(void)
{
    if (!A.timer) A.timer = g_timeout_add(400, job_tick, NULL);
}

static void target_path(int i, char *path, size_t psz)
{
    char name[400], base[300];
    safe_filename(A.book->title, base, sizeof base);
    int before = 0;
    for (int k = 0; k < i; k++) if (!strcmp(A.files[k].ext, A.files[i].ext)) before++;
    if (before) snprintf(name, sizeof name, "%s (%d).%s", base, before + 1, A.files[i].ext);
    else snprintf(name, sizeof name, "%s.%s", base, A.files[i].ext);
    snprintf(path, psz, "%s/%s", A.dl_dir, name);
}

/* a file saved earlier, also under the real extension it was renamed to */
static int existing_download(int i, const char *path)
{
    if (file_size(path) > 0) return 1;
    if (A.files[i].sniff) {
        static const char *const EX[] = { "pdf", "epub", "zip", "rar", "doc", "docx", "mobi", "djvu", "rtf", "7z", NULL };
        char base[PATH_MAX + 16], alt[PATH_MAX + 32];
        snprintf(base, sizeof base, "%s", path);
        char *dot = strrchr(base, '.');
        if (dot) *dot = 0;
        for (int k = 0; EX[k]; k++) {
            int other = 0;                    /* that extension belongs to another file of this book */
            for (int m = 0; m < A.nfiles; m++) if (m != i && !strcmp(A.files[m].ext, EX[k])) other = 1;
            if (other) continue;
            snprintf(alt, sizeof alt, "%s.%s", base, EX[k]);
            if (file_size(alt) > 0) return 1;
        }
    }
    return 0;
}

static void dl_failed_add(const char *ext)
{
    char up[16];
    upper_ext(ext, up, sizeof up);
    size_t n = strlen(A.dl_failed);
    snprintf(A.dl_failed + n, sizeof A.dl_failed - n, "%s%s", n ? ", " : "", up);
}

static void dl_report(void)
{
    A.job_kind = 0;
    gtk_widget_hide(A.cancel_btn);
    set_status(" ");
    if (A.dl_saved == 0) {
        show_info("Download failed:\n%s", A.dl_failed[0] ? A.dl_failed : "no file");
        return;
    }
    char title[300], extra[600];
    utf8_clip(A.book->title, 200, title, sizeof title);
    extra[0] = 0;
    if (A.dl_skipped > 0) snprintf(extra + strlen(extra), sizeof extra - strlen(extra), "\n(%d already existed)", A.dl_skipped);
    if (A.dl_failed[0]) snprintf(extra + strlen(extra), sizeof extra - strlen(extra), "\nFailed: %s", A.dl_failed);
    show_info("Saved %d file(s) for:\n%s%s\n%s", A.dl_saved, title, extra, A.dl_dir);
}

static void dl_next(void)
{
    while (A.dlpos < A.ndlq) {
        int i = A.dlq[A.dlpos];
        target_path(i, A.dl_final, sizeof A.dl_final);
        if (existing_download(i, A.dl_final)) { A.dl_skipped++; A.dl_saved++; A.dlpos++; continue; }
        mkdir_p(A.dl_dir);
        snprintf(A.dl_part, sizeof A.dl_part, "%s.part", A.dl_final);
        if (job_start(&A.job, A.files[i].url, A.dl_part, A.book_url) != 0) {
            dl_failed_add(A.files[i].ext);
            A.dlpos++;
            continue;
        }
        A.job_kind = 2;
        gtk_widget_show(A.cancel_btn);
        char up[16];
        upper_ext(A.files[i].ext, up, sizeof up);
        set_status("Downloading %d/%d (%s)\xE2\x80\xA6", A.dlpos + 1, A.ndlq, up);
        start_timer();
        return;
    }
    dl_report();
}

static void dl_start(int only_books, int only_one)
{
    if (A.job_kind || A.nfiles == 0) return;
    A.ndlq = 0;
    if (only_one >= 0) A.dlq[A.ndlq++] = only_one;
    else for (int i = 0; i < A.nfiles; i++)
        if (!only_books || !is_extra_ext(A.files[i].ext)) A.dlq[A.ndlq++] = i;
    A.dlpos = 0; A.dl_saved = 0; A.dl_skipped = 0; A.dl_failed[0] = 0;
    dl_next();
}

static void dl_part_done(void)
{
    int i = A.dlq[A.dlpos];
    const FileLink *f = &A.files[i];
    if (looks_like_html(A.dl_part)) {
        unlink(A.dl_part);
        dl_failed_add(f->ext);
        A.dlpos++; dl_next();
        return;
    }
    char final[PATH_MAX + 16];
    snprintf(final, sizeof final, "%s", A.dl_final);
    if (f->sniff) {
        const char *real = sniff_ext(A.dl_part);
        int zipfam = real && !strcmp(real, "zip") &&
            (!strcmp(f->ext, "epub") || !strcmp(f->ext, "docx") || !strcmp(f->ext, "xlsx") ||
             !strcmp(f->ext, "pptx") || !strcmp(f->ext, "odt") || !strcmp(f->ext, "cbz"));
        if (real && strcmp(real, f->ext) != 0 && !zipfam) {
            char *dot = strrchr(final, '.');
            if (dot) snprintf(dot + 1, sizeof final - (size_t)(dot + 1 - final), "%s", real);
        }
    }
    if (rename(A.dl_part, final) != 0) { unlink(A.dl_part); dl_failed_add(f->ext); }
    else A.dl_saved++;
    A.dlpos++;
    dl_next();
}

static void book_page_loaded(void)
{
    char *html = read_file(A.tmp_page, 4 * 1024 * 1024);
    A.job_kind = 0;
    gtk_widget_hide(A.cancel_btn);
    if (!html) { show_info("Could not read the downloaded page."); return; }
    char id[32], url[1536];
    A.nfiles = 0;
    if (split_path(A.book->path, id, sizeof id, url, sizeof url))
        A.nfiles = scrape_book(id, html, url, A.files, MAX_FILES);
    free(html);
    set_status(" ");
    render();
    if (A.nfiles == 0) { show_info("No downloadable file found on the book page."); return; }
    set_status("Saved to: %s", A.dl_dir);
}

static void test_begin(void)
{
    if (job_start(&A.job, TEST_URL[A.test_i], A.tmp_page, NULL) != 0) {
        size_t n = strlen(A.test_lines);
        snprintf(A.test_lines + n, sizeof A.test_lines - n, "%s: FAILED (cannot start wget)\n", TEST_NAME[A.test_i]);
        A.job_kind = 0;
        gtk_widget_hide(A.cancel_btn);
        show_info("%s", A.test_lines);
        return;
    }
    A.job_kind = 3;
    gtk_widget_show(A.cancel_btn);
    set_status("Testing %s\xE2\x80\xA6", TEST_NAME[A.test_i]);
    start_timer();
}

static void start_test(void)
{
    if (A.job_kind) return;
    A.test_i = 0;
    A.test_lines[0] = 0;
    test_begin();
}

static gboolean job_tick(gpointer data)
{
    (void)data;
    if (!A.job_kind) { A.timer = 0; return FALSE; }
    int st = job_poll(&A.job);
    if (st == 0) {
        if (A.job_kind == 2) {
            long sz = file_size(A.dl_part);
            char up[16];
            upper_ext(A.files[A.dlq[A.dlpos]].ext, up, sizeof up);
            set_status("Downloading %d/%d (%s)\xE2\x80\xA6  %ld KB", A.dlpos + 1, A.ndlq, up, sz > 0 ? sz / 1024 : 0L);
        }
        return TRUE;
    }
    A.timer = 0;
    if (A.job_kind == 1) {
        if (st == 1) book_page_loaded();
        else {
            A.job_kind = 0;
            gtk_widget_hide(A.cancel_btn);
            set_status(" ");
            show_info("Could not load the book page.\nIs Wi-Fi on?");
        }
    } else if (A.job_kind == 2) {
        if (st == 1) dl_part_done();
        else { unlink(A.dl_part); dl_failed_add(A.files[A.dlq[A.dlpos]].ext); A.dlpos++; dl_next(); }
    } else if (A.job_kind == 3) {
        size_t n = strlen(A.test_lines);
        if (st == 1) snprintf(A.test_lines + n, sizeof A.test_lines - n, "%s: OK, %ld KB\n", TEST_NAME[A.test_i], file_size(A.tmp_page) / 1024);
        else snprintf(A.test_lines + n, sizeof A.test_lines - n, "%s: FAILED (no answer)\n", TEST_NAME[A.test_i]);
        A.test_i++;
        if (TEST_NAME[A.test_i]) test_begin();
        else {
            A.job_kind = 0;
            gtk_widget_hide(A.cancel_btn);
            set_status(" ");
            show_info("%s", A.test_lines);
        }
    }
    return FALSE;
}

static void on_cancel(GtkWidget *b, gpointer d)
{
    (void)b; (void)d;
    job_abort();
    A.ndlq = 0;
    set_status("Cancelled.");
}

static void open_book(const Entry *e)
{
    char id[32];
    A.book = e;
    A.nfiles = 0;
    if (!split_path(e->path, id, sizeof id, A.book_url, sizeof A.book_url)) {
        show_info("This entry has no web address.");
        return;
    }
    go(V_BOOK);
    if (job_start(&A.job, A.book_url, A.tmp_page, NULL) != 0) {
        set_status("Could not start wget (is it installed?)");
        return;
    }
    A.job_kind = 1;
    gtk_widget_show(A.cancel_btn);
    set_status("Loading\xE2\x80\xA6");
    start_timer();
}

/* ------------------------------------------------------------------ */
/* input screen + keyboard                                             */
/* ------------------------------------------------------------------ */

static void kb_relabel(void)
{
    for (int i = 0; i < A.nkeys; i++) {
        if (!A.kb_letter[i]) continue;
        char l[24];
        snprintf(l, sizeof l, "%s", A.kb_base[i]);
        if (A.in_shift) for (char *p = l; *p; p++) *p = (char)g_ascii_toupper(*p);
        gtk_button_set_label(GTK_BUTTON(A.kb_key[i]), l);
    }
}

static void on_key(GtkWidget *b, gpointer d)
{
    (void)d;
    const char *s = gtk_button_get_label(GTK_BUTTON(b));
    if (!s) return;
    if (strlen(A.in_text_buf) + strlen(s) < sizeof A.in_text_buf) {
        strcat(A.in_text_buf, s);
        input_refresh();
    }
    if (A.in_shift) { A.in_shift = 0; kb_relabel(); }
}

static void on_space(GtkWidget *b, gpointer d)
{
    (void)b; (void)d;
    size_t n = strlen(A.in_text_buf);
    if (n && A.in_text_buf[n - 1] != ' ' && n + 1 < sizeof A.in_text_buf) {
        A.in_text_buf[n] = ' '; A.in_text_buf[n + 1] = 0; input_refresh();
    }
}

static void on_backspace(GtkWidget *b, gpointer d)
{
    (void)b; (void)d;
    size_t n = strlen(A.in_text_buf);
    while (n > 0 && ((unsigned char)A.in_text_buf[n - 1] & 0xC0) == 0x80) n--;
    if (n > 0) n--;
    A.in_text_buf[n] = 0;
    input_refresh();
}

static void kb_show_layout(int en)
{
    A.in_en = en;
    if (en) { gtk_widget_hide(A.kb_ar); gtk_widget_show(A.kb_en); }
    else { gtk_widget_hide(A.kb_en); gtk_widget_show(A.kb_ar); }
}

static void on_layout(GtkWidget *b, gpointer d) { (void)b; (void)d; kb_show_layout(!A.in_en); }

static void on_shift(GtkWidget *b, gpointer d)
{
    (void)b; (void)d;
    if (!A.in_en) return;
    A.in_shift = !A.in_shift;
    kb_relabel();
}

static GtkWidget *kb_grid(const char *const rows[], int keyw, int keyh, int letters)
{
    GtkWidget *box = gtk_vbox_new(FALSE, 4);
    for (int r = 0; rows[r]; r++) {
        GtkWidget *row = gtk_hbox_new(FALSE, 4);
        const char *p = rows[r];
        while (*p) {
            while (*p == ' ') p++;
            if (!*p) break;
            size_t n = strcspn(p, " ");
            char key[24];
            if (n >= sizeof key) n = sizeof key - 1;
            memcpy(key, p, n);
            key[n] = 0;
            GtkWidget *b = gtk_button_new_with_label(key);
            gtk_widget_set_size_request(b, keyw, keyh);
            gtk_button_set_focus_on_click(GTK_BUTTON(b), FALSE);
            g_signal_connect(b, "clicked", G_CALLBACK(on_key), NULL);
            gtk_box_pack_start(GTK_BOX(row), b, FALSE, FALSE, 0);
            if (A.nkeys < MAXKEYS) {
                A.kb_key[A.nkeys] = b;
                snprintf(A.kb_base[A.nkeys], sizeof A.kb_base[0], "%s", key);
                A.kb_letter[A.nkeys] = letters && n == 1 && key[0] >= 'a' && key[0] <= 'z';
                A.nkeys++;
            }
            p += n;
        }
        GtkWidget *al = gtk_alignment_new(0.5f, 0.0f, 0.0f, 0.0f);
        gtk_container_add(GTK_CONTAINER(al), row);
        gtk_box_pack_start(GTK_BOX(box), al, FALSE, FALSE, 0);
    }
    return box;
}

static void input_open(InPurpose p, const char *initial, int replace)
{
    A.in_purpose = p;
    snprintf(A.in_text_buf, sizeof A.in_text_buf, "%s", initial ? initial : "");
    A.in_shift = 0;
    kb_relabel();
    kb_show_layout(p == IN_FOLDER || p == IN_GOTO);
    switch (p) {
    case IN_SEARCH:
        gtk_button_set_label(GTK_BUTTON(A.in_btn[1]), "Search");
        gtk_widget_hide(A.in_btn[2]);
        break;
    case IN_FILTER:
        gtk_button_set_label(GTK_BUTTON(A.in_btn[1]), "Clear");
        gtk_button_set_label(GTK_BUTTON(A.in_btn[2]), "Filter");
        gtk_widget_show(A.in_btn[2]);
        break;
    case IN_FOLDER:
        gtk_button_set_label(GTK_BUTTON(A.in_btn[1]), "Save");
        gtk_widget_hide(A.in_btn[2]);
        break;
    default:
        gtk_button_set_label(GTK_BUTTON(A.in_btn[1]), "Go");
        gtk_widget_hide(A.in_btn[2]);
        break;
    }
    if (replace) replace_view(V_INPUT); else go(V_INPUT);
}

static void trim_text(char *s)
{
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ') s[--n] = 0;
    char *p = s;
    while (*p == ' ') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
}

/* role: 0 back, 1 first action (Search / Clear / Save / Go), 2 second (Filter) */
static void on_in_btn(GtkWidget *b, gpointer d)
{
    (void)b;
    int role = GPOINTER_TO_INT(d);
    if (role == 0) { back(); return; }
    trim_text(A.in_text_buf);
    char text[256];
    snprintf(text, sizeof text, "%s", A.in_text_buf);
    switch (A.in_purpose) {
    case IN_SEARCH:
        if (!text[0]) return;
        if (A.cat.n == 0) { show_info("Nothing is saved yet.\nCopy index.txt to ArabicLib/catalog/ and use \"Reload saved catalog\"."); return; }
        if (run_search(text) == 0) { show_info("No books found in the saved catalogs."); return; }
        replace_view(V_RESULTS);
        break;
    case IN_FILTER:
        A.last_back_ms = 0;
        back();
        snprintf(A.R.filter, sizeof A.R.filter, "%s", role == 1 ? "" : text);
        apply_filter();
        A.page = 0;
        render();
        break;
    case IN_FOLDER: {
        A.last_back_ms = 0;
        back();
        int rc = save_download_dir(text);
        if (rc == -1) show_info("The folder must start with /\nExample: /mnt/us/documents/Downloads/Items01");
        else if (rc == -2) show_info("Folder set, but config.txt could not be written.\n%s", A.dl_dir);
        else set_status("Download folder: %s", A.dl_dir);
        break;
    }
    case IN_GOTO: {
        int n = atoi(text);
        A.last_back_ms = 0;
        back();
        A.page = n > 0 ? n - 1 : 0;
        render();
        break;
    }
    }
}

/* ------------------------------------------------------------------ */
/* actions                                                             */
/* ------------------------------------------------------------------ */

static void act(int a)
{
    switch (a) {
    case ACT_SOURCES: go(V_SOURCES); break;
    case ACT_SEARCH: input_open(IN_SEARCH, "", 0); break;
    case ACT_FOLDER: input_open(IN_FOLDER, A.dl_dir, 0); break;
    case ACT_TEST: start_test(); break;
    case ACT_RELOAD: reload_catalog(); break;
    case ACT_EXIT: quit_app(); break;
    case ACT_NEWSEARCH: input_open(IN_SEARCH, A.R.keyword, 1); break;
    case ACT_FILTER: input_open(IN_FILTER, A.R.filter, 0); break;
    case ACT_DL_BOOKS: dl_start(1, -1); break;
    case ACT_DL_ALL: dl_start(0, -1); break;
    default: break;
    }
}

static void row_activate(const Row *r)
{
    switch (r->kind) {
    case RK_BACK: back(); break;
    case RK_ACT: act(r->a); break;
    case RK_SRC:
        run_browse(r->a);
        go(V_LIST);
        break;
    case RK_BOOK: open_book(&A.cat.e[r->a]); break;
    case RK_FILE: dl_start(0, r->a); break;
    default: break;
    }
}

static void on_row(GtkWidget *b, gpointer d)
{
    (void)d;
    int slot = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "slot")) - 1;
    int idx = A.page * A.per_page + slot;
    if (slot < 0 || idx < 0 || idx >= A.nrows) return;
    if (A.job_kind) return;                          /* busy: use Cancel */
    Row r = A.rows[idx];                             /* copy: rows are rebuilt by actions */
    row_activate(&r);
}

static void on_close(GtkWidget *b, gpointer d)
{
    (void)b; (void)d;
    if (A.view == V_INFO) { on_info_ok(NULL, NULL); return; }
    if (A.view == V_HOME && !A.job_kind) { quit_app(); return; }
    back();
}

static void on_first(GtkWidget *b, gpointer d) { (void)b; (void)d; A.page = 0; render(); }
static void on_prev(GtkWidget *b, gpointer d) { (void)b; (void)d; A.page--; render(); }
static void on_next(GtkWidget *b, gpointer d) { (void)b; (void)d; A.page++; render(); }
static void on_last(GtkWidget *b, gpointer d) { (void)b; (void)d; A.page = page_count() - 1; render(); }
static void on_goto(GtkWidget *b, gpointer d)
{
    (void)b; (void)d;
    if (page_count() > 1 && !A.job_kind) input_open(IN_GOTO, "", 0);
}

/* ------------------------------------------------------------------ */
/* window                                                              */
/* ------------------------------------------------------------------ */

static GtkWidget *flat_button(const char *label, int w, int h, GCallback cb, gpointer data)
{
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_set_size_request(b, w, h);
    gtk_button_set_focus_on_click(GTK_BUTTON(b), FALSE);
    if (cb) g_signal_connect(b, "clicked", cb, data);
    return b;
}

static void compute_metrics(void)
{
    A.sc = A.sw / 1072.0;
    if (A.sc < 0.6) A.sc = 0.6;
    A.margin = (int)(14 * A.sc);
    A.title_h = (int)(90 * A.sc);
    A.foot_h = (int)(84 * A.sc);
    A.status_h = (int)(60 * A.sc);
    int avail = A.sh - A.title_h - A.foot_h - A.status_h - 2 * A.margin - 12;
    int want = (int)(86 * A.sc);
    A.per_page = avail / (want > 40 ? want : 40);
    if (A.per_page > MAXROWS) A.per_page = MAXROWS;
    if (A.per_page < 6) A.per_page = 6;
    A.rowh = avail / A.per_page;
    int pt = (int)(15 * A.sc + 0.5);
    if (pt < 12) pt = 12;
    snprintf(A.f_item, sizeof A.f_item, "Sans %d", pt);
    snprintf(A.f_title, sizeof A.f_title, "Sans Bold %d", pt + 2);
    snprintf(A.f_small, sizeof A.f_small, "Sans %d", pt - 2 > 10 ? pt - 2 : 10);
    snprintf(A.f_input, sizeof A.f_input, "Sans %d", pt + 3);
    snprintf(A.f_info, sizeof A.f_info, "Sans %d", pt + 1);
}

static void build_ui(void)
{
    A.sw = gdk_screen_get_width(gdk_screen_get_default());
    A.sh = gdk_screen_get_height(gdk_screen_get_default());
    if (A.sw < 300) A.sw = 600;
    if (A.sh < 300) A.sh = 800;
    compute_metrics();

    const char *font = getenv("ARABICLIB_FONT");
    if (font && *font) snprintf(A.f_item, sizeof A.f_item, "%s", font);
    gchar *rc = g_strdup_printf("style \"al\" { font_name = \"%s\" }\nwidget_class \"*\" style \"al\"", A.f_item);
    gtk_rc_parse_string(rc);
    g_free(rc);

    /* The Kindle window manager treats a window as a real app window (full screen,
     * correct stacking) only when its title starts with "L:A_N:application_".
     * Override with env ARABICLIB_TITLE to try other formats without rebuilding. */
    const char *title = getenv("ARABICLIB_TITLE");
    A.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(A.win), title && *title ? title : "L:A_N:application_PC:N_ID:com.arabiclib");
    gtk_window_set_default_size(GTK_WINDOW(A.win), A.sw, A.sh);
    gtk_widget_set_size_request(A.win, A.sw, A.sh);
    gtk_window_set_decorated(GTK_WINDOW(A.win), FALSE);
    gtk_window_move(GTK_WINDOW(A.win), 0, 0);
    g_signal_connect(A.win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *root = gtk_vbox_new(FALSE, 0);
    gtk_container_set_border_width(GTK_CONTAINER(root), (guint)A.margin);
    gtk_container_add(GTK_CONTAINER(A.win), root);

    /* title bar */
    GtkWidget *tb = gtk_hbox_new(FALSE, 0);
    A.title = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(A.title), PANGO_ELLIPSIZE_END);
    gtk_label_set_justify(GTK_LABEL(A.title), GTK_JUSTIFY_CENTER);
    gtk_widget_set_size_request(A.title, A.sw - 2 * A.margin - A.title_h - 10, A.title_h);
    set_font(A.title, A.f_title);
    A.close_btn = flat_button("X", A.title_h, A.title_h, G_CALLBACK(on_close), NULL);
    gtk_box_pack_start(GTK_BOX(tb), A.title, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(tb), A.close_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), tb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), gtk_hseparator_new(), FALSE, FALSE, 2);

    /* body: list rows / info / input */
    GtkWidget *body = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(root), body, TRUE, TRUE, 0);

    A.rows_box = gtk_vbox_new(FALSE, 0);
    for (int i = 0; i < MAXROWS; i++) {
        A.row[i] = gtk_button_new();
        gtk_button_set_relief(GTK_BUTTON(A.row[i]), GTK_RELIEF_NONE);
        gtk_button_set_focus_on_click(GTK_BUTTON(A.row[i]), FALSE);
        GtkWidget *h = gtk_hbox_new(FALSE, 6);
        A.row_text[i] = gtk_label_new("");
        gtk_label_set_ellipsize(GTK_LABEL(A.row_text[i]), PANGO_ELLIPSIZE_END);
        gtk_misc_set_alignment(GTK_MISC(A.row_text[i]), 0.0f, 0.5f);
        A.row_mand[i] = gtk_label_new("");
        gtk_misc_set_alignment(GTK_MISC(A.row_mand[i]), 1.0f, 0.5f);
        set_font(A.row_mand[i], A.f_small);
        gtk_box_pack_start(GTK_BOX(h), A.row_text[i], TRUE, TRUE, 0);
        gtk_box_pack_end(GTK_BOX(h), A.row_mand[i], FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(A.row[i]), h);
        g_object_set_data(G_OBJECT(A.row[i]), "slot", GINT_TO_POINTER(i + 1));
        g_signal_connect(A.row[i], "clicked", G_CALLBACK(on_row), NULL);
        A.row_sep[i] = gtk_hseparator_new();
        gtk_box_pack_start(GTK_BOX(A.rows_box), A.row[i], FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(A.rows_box), A.row_sep[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(body), A.rows_box, TRUE, TRUE, 0);

    /* info message (plugin: InfoMessage) */
    A.info_box = gtk_vbox_new(FALSE, 10);
    {
        GtkWidget *fr = gtk_frame_new(NULL);
        A.info_text = gtk_label_new("");
        gtk_label_set_line_wrap(GTK_LABEL(A.info_text), TRUE);
        gtk_label_set_justify(GTK_LABEL(A.info_text), GTK_JUSTIFY_CENTER);
        gtk_widget_set_size_request(A.info_text, A.sw - 2 * A.margin - 60, (int)(300 * A.sc));
        set_font(A.info_text, A.f_info);
        gtk_container_add(GTK_CONTAINER(fr), A.info_text);
        gtk_box_pack_start(GTK_BOX(A.info_box), fr, FALSE, FALSE, (guint)(60 * A.sc));
        A.info_ok = flat_button("OK", A.sw - 2 * A.margin, (int)(100 * A.sc), G_CALLBACK(on_info_ok), NULL);
        gtk_box_pack_start(GTK_BOX(A.info_box), A.info_ok, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(body), A.info_box, TRUE, TRUE, 0);

    /* input + keyboard (plugin: InputDialog) */
    A.input_box = gtk_vbox_new(FALSE, 6);
    {
        GtkWidget *fr = gtk_frame_new(NULL);
        A.in_text = gtk_label_new("");
        gtk_label_set_line_wrap(GTK_LABEL(A.in_text), TRUE);
        gtk_misc_set_alignment(GTK_MISC(A.in_text), 0.0f, 0.5f);
        gtk_widget_set_size_request(A.in_text, A.sw - 2 * A.margin - 40, (int)(130 * A.sc));
        set_font(A.in_text, A.f_input);
        gtk_container_add(GTK_CONTAINER(fr), A.in_text);
        gtk_box_pack_start(GTK_BOX(A.input_box), fr, FALSE, FALSE, 6);

        GtkWidget *br = gtk_hbox_new(TRUE, 6);
        static const char *const BL[3] = { "\xE2\x80\xB9 Back", "Search", "Filter" };
        for (int i = 0; i < 3; i++) {
            A.in_btn[i] = flat_button(BL[i], 100, (int)(84 * A.sc), G_CALLBACK(on_in_btn), GINT_TO_POINTER(i));
            gtk_box_pack_start(GTK_BOX(br), A.in_btn[i], TRUE, TRUE, 0);
        }
        gtk_box_pack_start(GTK_BOX(A.input_box), br, FALSE, FALSE, 4);

        static const char *const AR[] = {
            "\xD8\xB6 \xD8\xB5 \xD8\xAB \xD9\x82 \xD9\x81 \xD8\xBA \xD8\xB9 \xD9\x87 \xD8\xAE \xD8\xAD \xD8\xAC \xD8\xAF",
            "\xD8\xB4 \xD8\xB3 \xD9\x8A \xD8\xA8 \xD9\x84 \xD8\xA7 \xD8\xAA \xD9\x86 \xD9\x85 \xD9\x83 \xD8\xB7",
            "\xD8\xA6 \xD8\xA1 \xD8\xA4 \xD8\xB1 \xD9\x84\xD8\xA7 \xD9\x89 \xD8\xA9 \xD9\x88 \xD8\xB2 \xD8\xB8 \xD8\xB0",
            "\xD8\xA3 \xD8\xA5 \xD8\xA2 1 2 3 4 5 6 7 8 9 0", NULL };
        static const char *const EN[] = {
            "q w e r t y u i o p", "a s d f g h j k l", "z x c v b n m",
            "1 2 3 4 5 6 7 8 9 0", "- _ / . , '", NULL };
        int keyw = (A.sw - 2 * A.margin - 14 * 4) / 13;
        int keyh = (int)(82 * A.sc);
        A.nkeys = 0;
        A.kb_ar = kb_grid(AR, keyw, keyh, 0);
        A.kb_en = kb_grid(EN, keyw + 12, keyh, 1);
        GtkWidget *kbbox = gtk_vbox_new(FALSE, 4);
        gtk_box_pack_start(GTK_BOX(kbbox), A.kb_ar, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(kbbox), A.kb_en, FALSE, FALSE, 0);
        GtkWidget *ctl = gtk_hbox_new(FALSE, 4);
        gtk_box_pack_start(GTK_BOX(ctl), flat_button("AR / EN", (int)(170 * A.sc), keyh, G_CALLBACK(on_layout), NULL), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(ctl), flat_button("Shift", (int)(150 * A.sc), keyh, G_CALLBACK(on_shift), NULL), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(ctl), flat_button("Space", 100, keyh, G_CALLBACK(on_space), NULL), TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(ctl), flat_button("<-", (int)(150 * A.sc), keyh, G_CALLBACK(on_backspace), NULL), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(kbbox), ctl, FALSE, FALSE, 4);
        gtk_box_pack_end(GTK_BOX(A.input_box), kbbox, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(body), A.input_box, TRUE, TRUE, 0);

    /* status line (plugin: the busy / info toasts) + Cancel */
    A.status_box = gtk_hbox_new(FALSE, 6);
    A.status = gtk_label_new(" ");
    gtk_label_set_ellipsize(GTK_LABEL(A.status), PANGO_ELLIPSIZE_END);
    gtk_misc_set_alignment(GTK_MISC(A.status), 0.0f, 0.5f);
    gtk_widget_set_size_request(A.status, A.sw - 2 * A.margin - (int)(200 * A.sc), A.status_h);
    set_font(A.status, A.f_small);
    A.cancel_btn = flat_button("Cancel", (int)(190 * A.sc), A.status_h, G_CALLBACK(on_cancel), NULL);
    gtk_box_pack_start(GTK_BOX(A.status_box), A.status, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(A.status_box), A.cancel_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(root), A.status_box, FALSE, FALSE, 0);

    /* page bar */
    A.pager = gtk_hbox_new(FALSE, 4);
    int pw = (int)(110 * A.sc);
    A.pg_first = flat_button("\xC2\xAB", pw, A.foot_h, G_CALLBACK(on_first), NULL);
    A.pg_prev = flat_button("\xE2\x80\xB9", pw, A.foot_h, G_CALLBACK(on_prev), NULL);
    A.pg_page = flat_button("Page 1 of 1", 100, A.foot_h, G_CALLBACK(on_goto), NULL);
    A.pg_next = flat_button("\xE2\x80\xBA", pw, A.foot_h, G_CALLBACK(on_next), NULL);
    A.pg_last = flat_button("\xC2\xBB", pw, A.foot_h, G_CALLBACK(on_last), NULL);
    gtk_box_pack_start(GTK_BOX(A.pager), A.pg_first, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.pager), A.pg_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.pager), A.pg_page, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(A.pager), A.pg_next, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.pager), A.pg_last, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(root), A.pager, FALSE, FALSE, 0);

    gtk_widget_show_all(A.win);
    gtk_widget_hide(A.cancel_btn);
    A.view = V_HOME;
    A.page = 0;
    A.sp = 0;
    A.back_guard_ms = 700;
    render();
    if (A.cat.n > 0) set_status("%d books in the catalog", A.cat.n);
    else set_status("Catalog not found. Copy index.txt to ArabicLib/catalog/");
}

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    memset(&A, 0, sizeof A);

    /* app folder: $ARABICLIB_DIR, else the folder of the executable, else /mnt/us/ArabicLib */
    const char *envdir = getenv("ARABICLIB_DIR");
    if (envdir && *envdir) snprintf(A.app_dir, sizeof A.app_dir, "%s", envdir);
    else {
        char exe[PATH_MAX];
        ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
        if (n > 0) { exe[n] = 0; snprintf(A.app_dir, sizeof A.app_dir, "%s", dirname(exe)); }
        else snprintf(A.app_dir, sizeof A.app_dir, "/mnt/us/ArabicLib");
    }
    if (access("/mnt/us/documents", W_OK) == 0) snprintf(A.dl_dir, sizeof A.dl_dir, "/mnt/us/documents/Downloads/Items01");
    else snprintf(A.dl_dir, sizeof A.dl_dir, "%s/downloads", A.app_dir);
    read_config();
    snprintf(A.tmp_page, sizeof A.tmp_page, "/tmp/arabiclib_page.html");

    char idx[PATH_MAX + 32];
    snprintf(idx, sizeof idx, "%s/catalog/index.txt", A.app_dir);
    catalog_load(&A.cat, idx);
    count_sources();

    gtk_init(&argc, &argv);
    lipc_keep_awake(1);
    build_ui();
    gtk_main();
    lipc_keep_awake(0);
    if (A.job_kind) job_cancel(&A.job);
    results_free();
    free(A.rows);
    catalog_free(&A.cat);
    return 0;
}
