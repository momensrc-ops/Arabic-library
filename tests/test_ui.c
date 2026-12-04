/* Headless test of ui.c: real UI logic + fake GTK + fake wget.
 * Run from the repository root:  make test */
#define main app_main
#include "../src/ui.c"
#undef main
#include <assert.h>
#include <sys/stat.h>

extern void fake_click(GtkWidget *b);
extern GtkWidget *fake_find_button(GtkWidget *root, const char *label);
extern const char *fake_text(GtkWidget *w);
extern int fake_visible(GtkWidget *w);
extern GSourceFunc fake_timer_fn;
extern gpointer fake_timer_data;

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void run_timers(void)
{
    for (int i = 0; i < 300 && A.job_kind; i++) {
        usleep(20000);
        if (fake_timer_fn && !fake_timer_fn(fake_timer_data) && !A.timer) fake_timer_fn = NULL;
    }
}

static int visible_rows(void)
{
    int n = 0;
    for (int i = 0; i < MAXROWS; i++) if (fake_visible(A.row[i])) n++;
    return n;
}
static const char *row_txt(int slot) { return fake_text(A.row_text[slot]); }
static int find_row(const char *needle)
{
    for (int i = 0; i < MAXROWS; i++)
        if (fake_visible(A.row[i]) && strstr(row_txt(i), needle)) return i;
    return -1;
}
static int click_row(const char *needle)
{
    int s = find_row(needle);
    if (s < 0) { printf("FAIL: no row containing '%s' (view %d)\n", needle, A.view); fails++; return 0; }
    fake_click(A.row[s]);
    return 1;
}
static void press(const char *key)
{
    for (int i = 0; i < A.nkeys; i++)
        if (!strcmp(gtk_button_get_label(A.kb_key[i]), key)) { fake_click(A.kb_key[i]); return; }
    printf("FAIL: keyboard has no key '%s'\n", key);
    fails++;
}
static void press_btn(const char *label)
{
    GtkWidget *b = fake_find_button(A.input_box, label);
    if (!b) { printf("FAIL: no button '%s'\n", label); fails++; return; }
    fake_click(b);
}
static void type_arabic_query(void)   /* ابن تيمية */
{
    press("ا"); press("ب"); press("ن"); press_btn("Space");
    press("ت"); press("ي"); press("م"); press("ي"); press("ة");
}

void fake_scenario(void)
{
    A.back_guard_ms = 0;                       /* tests tap faster than a person */

    /* ---------- home: plugin button dialog ---------- */
    CHECK(A.view == V_HOME);
    CHECK(A.per_page >= 12 && A.per_page <= 16);     /* KOReader-like density at 1072x1448 */
    printf("per page: %d, row height %d px\n", A.per_page, A.rowh);
    CHECK(visible_rows() == 6);
    CHECK(!strcmp(row_txt(0), "Browse libraries (all sources)\xE2\x80\xA6"));
    CHECK(!strcmp(row_txt(1), "Search\xE2\x80\xA6"));
    CHECK(strstr(row_txt(3), "Test connection"));
    CHECK(strstr(fake_text(A.status), "22987"));
    CHECK(!fake_visible(A.pager));

    /* ---------- search through the inline keyboard (no dialog window) ---------- */
    click_row("Search");
    CHECK(A.view == V_INPUT && fake_visible(A.input_box) && !fake_visible(A.rows_box));
    type_arabic_query();
    CHECK(!strcmp(A.in_text_buf, "ابن تيمية"));
    press_btn("Search");
    CHECK(A.view == V_RESULTS);
    CHECK(A.R.nhits == 7);
    CHECK(strstr(fake_text(A.title), "Search: ابن تيمية (7)"));
    CHECK(!strcmp(row_txt(0), "\xE2\x80\xB9 Back"));
    CHECK(strstr(row_txt(1), "New search"));
    CHECK(strstr(row_txt(2), "Filter these results"));
    CHECK(visible_rows() == 3 + 7);
    CHECK(!strcmp(fake_text(A.row_mand[3]), A.cat.e[A.R.shown[0]].src));
    CHECK(strstr(fake_text(A.pg_page), "Page 1 of 1"));
    {   /* ranking: phrase-at-start first, then phrase, then the rest */
        char w[8][128]; int nw = query_words("ابن تيمية", w, 8);
        CHECK(nw == 2);
        int prev = 99;
        for (int i = 0; i < A.R.nhits; i++) {
            const char *nm = A.cat.e[A.R.hits[i]].norm;
            char ph[300]; snprintf(ph, sizeof ph, "%s %s", w[0], w[1]);
            int sc = strstr(nm, ph) ? (strncmp(nm, ph, strlen(ph)) == 0 ? 4 : 2) : 0;
            CHECK(sc <= prev); prev = sc;
        }
    }

    /* ---------- filter these results: narrow, then clear ---------- */
    click_row("Filter these results");
    CHECK(A.view == V_INPUT && A.in_purpose == IN_FILTER);
    press_btn("AR / EN");
    press("z"); press("z"); press("z"); press("z");
    press_btn("Filter");
    CHECK(A.view == V_RESULTS && A.R.nshown == 0);
    CHECK(strstr(fake_text(A.title), "+ zzzz (0)"));
    CHECK(find_row("Nothing matches") >= 0);
    CHECK(strstr(row_txt(2), "Filter: zzzz"));
    click_row("Filter: zzzz");
    press_btn("Clear");
    CHECK(A.view == V_RESULTS && A.R.nshown == 7 && A.R.filter[0] == 0);

    /* ---------- new search replaces the results, Back goes home ---------- */
    click_row("New search");
    CHECK(A.view == V_INPUT && !strcmp(A.in_text_buf, "ابن تيمية"));
    press_btn("Search");
    CHECK(A.view == V_RESULTS && A.R.nhits == 7);
    click_row("Back");
    CHECK(A.view == V_HOME);

    /* nothing found: message, then OK returns to the keyboard */
    click_row("Search");
    press_btn("AR / EN"); press("q"); press("q"); press("q"); press("q");
    press_btn("Search");
    CHECK(A.view == V_INFO && strstr(A.info_buf, "No books found"));
    fake_click(A.info_ok);
    CHECK(A.view == V_INPUT);
    press_btn("\xE2\x80\xB9 Back");
    CHECK(A.view == V_HOME);

    /* ---------- browse libraries: sources, long list, page bar ---------- */
    click_row("Browse libraries");
    CHECK(A.view == V_SOURCES);
    CHECK(visible_rows() == 5);                         /* Back, All, 3 sources */
    CHECK(!strcmp(fake_text(A.row_mand[1]), "22987"));
    click_row("All sources");
    CHECK(A.view == V_LIST && A.R.nshown == 22987);
    int pages = (22987 + 2 + A.per_page - 1) / A.per_page;
    char want[64]; snprintf(want, sizeof want, "Page 1 of %d", pages);
    CHECK(!strcmp(fake_text(A.pg_page), want));
    CHECK(visible_rows() == A.per_page);
    fake_click(A.pg_next); CHECK(A.page == 1);
    fake_click(A.pg_prev); CHECK(A.page == 0);
    fake_click(A.pg_last); CHECK(A.page == pages - 1);
    fake_click(A.pg_first); CHECK(A.page == 0);
    fake_click(A.pg_page);                               /* jump to a page */
    CHECK(A.view == V_INPUT && A.in_purpose == IN_GOTO);
    press("5"); press_btn("Go");
    CHECK(A.view == V_LIST && A.page == 4);
    fake_click(A.pg_first);                              /* "Back" is the first row of page 1 */
    click_row("Back");
    CHECK(A.view == V_SOURCES);
    click_row("darulkutub");
    CHECK(A.view == V_LIST && A.R.nshown == 2397);
    CHECK(strstr(fake_text(A.row_text[1]), "Filter this list"));
    click_row("Back");
    click_row("Back");
    CHECK(A.view == V_HOME);

    /* ---------- open a Saaid book, download formats ---------- */
    click_row("Search");
    type_arabic_query();
    press_btn("Search");
    int first = -1;
    for (int i = 0; i < A.R.nshown; i++) if (!strcmp(A.cat.e[A.R.shown[i]].src, "Saaid")) { first = A.R.shown[i]; break; }
    CHECK(first >= 0);
    open_book(&A.cat.e[first]);
    CHECK(A.view == V_BOOK && A.job_kind == 1);
    run_timers();
    CHECK(A.job_kind == 0 && A.nfiles == 2);
    CHECK(visible_rows() == 4);                          /* PDF, DOC, ALL book formats, Back */
    CHECK(!strcmp(row_txt(0), "Download PDF"));
    CHECK(!strcmp(row_txt(1), "Download DOC"));
    CHECK(!strcmp(row_txt(2), "Download ALL book formats"));
    CHECK(strstr(row_txt(3), "Back"));

    fake_click(A.row[0]);
    CHECK(A.job_kind == 2 && fake_visible(A.cancel_btn));
    run_timers();
    CHECK(A.view == V_INFO && strstr(A.info_buf, "Saved 1 file(s) for:"));
    printf("report: %s\n", A.info_buf);
    char pdf[PATH_MAX + 8];
    target_path(0, pdf, sizeof pdf);
    CHECK(file_size(pdf) > 0);
    char *body = read_file(pdf, 100);
    CHECK(body && !strncmp(body, "%PDF", 4));
    free(body);
    CHECK(file_size(A.dl_part) < 0);
    fake_click(A.info_ok);
    CHECK(A.view == V_BOOK);

    fake_click(A.row[0]);                                /* again: already there */
    CHECK(A.view == V_INFO && strstr(A.info_buf, "(1 already existed)"));
    fake_click(A.info_ok);

    fake_click(A.row[1]);                                /* DOC serves an HTML error page */
    run_timers();
    CHECK(A.view == V_INFO && strstr(A.info_buf, "Download failed:\nDOC"));
    fake_click(A.info_ok);
    char doc[PATH_MAX + 8];
    target_path(1, doc, sizeof doc);
    CHECK(file_size(doc) < 0);

    fake_click(A.row[2]);                                /* ALL: pdf exists, doc fails */
    run_timers();
    CHECK(A.view == V_INFO && strstr(A.info_buf, "Failed: DOC") && strstr(A.info_buf, "(1 already existed)"));
    fake_click(A.info_ok);

    /* cancel a running download */
    fake_click(A.row[1]);
    CHECK(A.job_kind == 2);
    fake_click(A.cancel_btn);
    CHECK(A.job_kind == 0 && !fake_visible(A.cancel_btn) && strstr(fake_text(A.status), "Cancelled"));

    click_row("Back");                                   /* book -> results */
    CHECK(A.view == V_RESULTS);
    click_row("Back");
    CHECK(A.view == V_HOME);

    /* ---------- DarulKutub: real type sniffed from the bytes ---------- */
    for (int i = 0; i < A.cat.n; i++)
        if (!strcmp(A.cat.e[i].src, "DarulKutub")) { open_book(&A.cat.e[i]); break; }
    run_timers();
    CHECK(A.nfiles == 1 && A.files[0].sniff);
    fake_click(A.row[0]);
    run_timers();
    CHECK(A.view == V_INFO && strstr(A.info_buf, "Saved 1 file(s)"));
    printf("report: %s\n", A.info_buf);
    fake_click(A.info_ok);
    A.sp = 0; A.view = V_HOME; render();

    /* ---------- cover + metadata rows (Waqfeya style) ---------- */
    A.book = &A.cat.e[0];
    A.nfiles = 3;
    snprintf(A.files[0].url, sizeof A.files[0].url, "https://x/a.pdf"); snprintf(A.files[0].ext, sizeof A.files[0].ext, "pdf");
    snprintf(A.files[1].url, sizeof A.files[1].url, "https://x/c.jpg"); snprintf(A.files[1].ext, sizeof A.files[1].ext, "jpg");
    snprintf(A.files[2].url, sizeof A.files[2].url, "https://x/b.opf"); snprintf(A.files[2].ext, sizeof A.files[2].ext, "opf");
    A.view = V_BOOK; render();
    CHECK(visible_rows() == 5);
    CHECK(!strcmp(row_txt(0), "Download PDF"));
    CHECK(!strcmp(row_txt(1), "Download Cover (.jpg)"));
    CHECK(!strcmp(row_txt(2), "Download Metadata (.opf)"));
    CHECK(!strcmp(row_txt(3), "Download EVERYTHING (books + cover + metadata)"));
    A.view = V_HOME; A.nfiles = 0; render();

    /* ---------- test connection (all sources) ---------- */
    click_row("Test connection");
    CHECK(A.job_kind == 3);
    run_timers();
    CHECK(A.view == V_INFO);
    printf("test: %s", A.info_buf);
    CHECK(strstr(A.info_buf, "waqfeya: OK") && strstr(A.info_buf, "saaid: OK") && strstr(A.info_buf, "darulkutub: OK"));
    fake_click(A.info_ok);

    /* ---------- download folder ---------- */
    click_row("Download folder");
    CHECK(A.view == V_INPUT && A.in_purpose == IN_FOLDER && !strcmp(A.in_text_buf, A.dl_dir));
    snprintf(A.in_text_buf, sizeof A.in_text_buf, "relative/path");
    press_btn("Save");
    CHECK(A.view == V_INFO && strstr(A.info_buf, "must start with /"));
    fake_click(A.info_ok);
    click_row("Download folder");
    snprintf(A.in_text_buf, sizeof A.in_text_buf, "/tmp/_alapp/dl2/");
    press_btn("Save");
    CHECK(A.view == V_HOME && !strcmp(A.dl_dir, "/tmp/_alapp/dl2"));
    char *cfg = read_file("/tmp/_alapp/config.txt", 500);
    CHECK(cfg && strstr(cfg, "download_dir=/tmp/_alapp/dl2"));
    free(cfg);

    /* ---------- reload catalog ---------- */
    click_row("Reload saved catalog");
    CHECK(A.cat.n == 22987 && strstr(fake_text(A.status), "reloaded"));

    /* ---------- failing network ---------- */
    setenv("ARABICLIB_WGET", "/bin/false", 1);
    open_book(&A.cat.e[0]);
    run_timers();
    CHECK(A.view == V_INFO && strstr(A.info_buf, "Could not load the book page"));
    fake_click(A.info_ok);
    CHECK(A.view == V_BOOK);
    on_close(NULL, NULL);                                /* X = back */
    CHECK(A.view == V_HOME);

    printf(fails ? "\nUI: %d FAILED\n" : "\nUI TESTS PASSED\n", fails);
    exit(fails != 0);
}

int main(int argc, char **argv)
{
    char cwd[PATH_MAX], wget[PATH_MAX + 32], cmd[PATH_MAX + 200];
    if (!getcwd(cwd, sizeof cwd)) return 2;
    system("rm -rf /tmp/_alapp && mkdir -p /tmp/_alapp/catalog");
    snprintf(cmd, sizeof cmd, "cp %s/kindle/ArabicLib/catalog/index.txt /tmp/_alapp/catalog/index.txt", cwd);
    if (system(cmd)) return 2;
    snprintf(wget, sizeof wget, "%s/tests/fake_wget.sh", cwd);
    setenv("ARABICLIB_DIR", "/tmp/_alapp", 1);
    setenv("ARABICLIB_WGET", wget, 1);
    return app_main(argc, argv);
}
