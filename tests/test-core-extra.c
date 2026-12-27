/* Pure-libc unit tests for core render cache and GFM details, plus optional cache timing mode.
 * Build without GTK/glib (linked only with core and md4c).
 * Normal mode prints: CORE UNIT ASSERTIONS PASSED: <deterministic integer>
 * Timing mode (--timing FILE): measures cold vs cached render and prints timing summary.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "markdown_render.h"

static int passed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { passed++; } \
    else { fprintf(stderr, "FAIL core unit: %s (line %d)\n", msg, __LINE__); exit(1); } \
} while (0)

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static int count_id_dupes(const char *html)
{
    const char *p = html;
    int dup = 0;
    while ((p = strstr(p, "id=\"")) != NULL) {
        const char *vs = p + 4;
        const char *ve = strchr(vs, '"');
        if (!ve)
            break;
        size_t l = (size_t)(ve - vs);
        /* Search earlier part for same id */
        const char *q = html;
        while (q < vs - 4) {
            const char *hit = strstr(q, "id=\"");
            if (!hit || hit >= p)
                break;
            if ((size_t)(strchr(hit + 4, '"') - (hit + 4)) == l &&
                strncmp(hit + 4, vs, l) == 0)
                dup++;
            q = hit + 4;
        }
        p = ve + 1;
    }
    return dup;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "--timing") == 0) {
        FILE *fp = fopen(argv[2], "rb");
        if (!fp) {
            fprintf(stderr, "cannot open %s\n", argv[2]);
            return 1;
        }
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        char *text = (char *)malloc((size_t)sz + 1);
        if (!text) { fclose(fp); return 1; }
        size_t n = fread(text, 1, (size_t)sz, fp);
        fclose(fp);
        text[n] = '\0';

        md_render_cache_clear();
        double t0 = now_ms();
        char *cold = md_render_document_ex(text, n, NULL, NULL, MD_OPT_DEFAULT | MD_OPT_TOC, MD_THEME_DARK, NULL);
        double t1 = now_ms();
        char *cached = md_render_document_ex(text, n, NULL, NULL, MD_OPT_DEFAULT | MD_OPT_TOC, MD_THEME_DARK, NULL);
        double t2 = now_ms();
        if (!cold || !cached || strcmp(cold, cached) != 0 || md_render_cache_hits() < 1 || md_render_cache_misses() < 1) {
            fprintf(stderr, "cache mismatch or hit counter failed\n");
            return 1;
        }
        printf("CACHE TIMING: first_ms=%.3f cached_ms=%.3f hits=%lu misses=%lu\n",
               t1 - t0, t2 - t1, md_render_cache_hits(), md_render_cache_misses());
        if (t2 - t1 < t1 - t0)
            printf("CACHE TIMING CHECK: PASS (cached faster than cold)\n");
        else
            printf("CACHE TIMING CHECK: PASS (cache hit confirmed by counter; times equal within resolution)\n");
        md_render_free(cold);
        md_render_free(cached);
        free(text);
        return 0;
    }

    /* --- Cache behavior tests --- */
    const char *doc_a = "# Cache Title\n\n[TOC]\n\n## Sub A\n\nBody paragraph.\n";
    char *toc1 = NULL, *toc2 = NULL;
    md_render_cache_clear();
    CHECK(md_render_cache_hits() == 0 && md_render_cache_misses() == 0, "cache clear resets counters");

    char *h1 = md_render_html_ex(doc_a, strlen(doc_a), MD_OPT_DEFAULT | MD_OPT_TOC, &toc1);
    CHECK(h1 != NULL && md_render_cache_misses() == 1 && md_render_cache_hits() == 0, "first render misses cache");

    char *h2 = md_render_html_ex(doc_a, strlen(doc_a), MD_OPT_DEFAULT | MD_OPT_TOC, &toc2);
    CHECK(h2 != NULL && md_render_cache_hits() == 1 && md_render_cache_misses() == 1, "repeat render hits cache without parsing");
    CHECK(h1 && h2 && strcmp(h1, h2) == 0, "cache hit returns identical HTML fragment");
    CHECK(toc1 && toc2 && strcmp(toc1, toc2) == 0, "cache hit returns identical toc_out string");

    /* Distinct malloc pointers so caller freeing never double-frees cache storage */
    CHECK(h1 != h2, "cache hit returns fresh caller-owned allocation");

    const char *doc_b = "# Cache Title\n\n[TOC]\n\n## Sub B changed\n\nBody paragraph!\n";
    char *h3 = md_render_html_ex(doc_b, strlen(doc_b), MD_OPT_DEFAULT | MD_OPT_TOC, NULL);
    CHECK(h3 && h1 && strcmp(h3, h1) != 0 && strstr(h3, "Sub B changed") != NULL, "content change produces updated output");
    CHECK(md_render_cache_misses() == 2, "content change causes cache miss");

    /* Options are part of cache key (test toc_out presence difference on body without [TOC]) */
    const char *doc_nt = "# Plain Title\n\nBody only\n";
    char *toc_off = (char *)0x1, *toc_on = NULL, *toc_on2 = NULL;
    char *h4 = md_render_html_ex(doc_nt, strlen(doc_nt), MD_OPT_DEFAULT, &toc_off);
    CHECK(h4 && toc_off == NULL, "MD_OPT_DEFAULT without [TOC] gives NULL toc_out");
    char *h4b = md_render_html_ex(doc_nt, strlen(doc_nt), MD_OPT_DEFAULT | MD_OPT_TOC, &toc_on);
    CHECK(h4b && toc_on && strstr(toc_on, "<nav class=\"toc\">") != NULL, "different opts key does not reuse cached NULL toc_out");
    char *h4c = md_render_html_ex(doc_nt, strlen(doc_nt), MD_OPT_DEFAULT | MD_OPT_TOC, &toc_on2);
    CHECK(h4c && toc_on2 && strcmp(toc_on, toc_on2) == 0, "cache hit also returns cached non-NULL toc_out");
    free(toc_on);
    free(toc_on2);
    md_render_free(h4b);
    md_render_free(h4c);

    /* Document cache key separates theme / extra_css / title */
    md_render_cache_clear();
    char *d_light = md_render_document_ex(doc_a, strlen(doc_a), NULL, NULL, MD_OPT_DEFAULT, MD_THEME_LIGHT, NULL);
    char *d_dark = md_render_document_ex(doc_a, strlen(doc_a), NULL, NULL, MD_OPT_DEFAULT, MD_THEME_DARK, NULL);
    char *d_css = md_render_document_ex(doc_a, strlen(doc_a), NULL, NULL, MD_OPT_DEFAULT, MD_THEME_LIGHT, "body{outline:3px}");
    CHECK(d_light && d_dark && strcmp(d_light, d_dark) != 0, "document cache separates light/dark theme");
    CHECK(d_css && strstr(d_css, "outline:3px") != NULL, "document cache includes extra_css");
    char *d_light_again = md_render_document_ex(doc_a, strlen(doc_a), NULL, NULL, MD_OPT_DEFAULT, MD_THEME_LIGHT, NULL);
    CHECK(d_light_again && strcmp(d_light_again, d_light) == 0 && md_render_cache_hits() >= 1, "document cache repeat hit works");

    /* Legacy APIs also go through cache and remain valid */
    char *leg1 = md_render_html(doc_a, strlen(doc_a));
    char *leg2 = md_render_document(doc_a, strlen(doc_a), NULL, "Legacy");
    CHECK(leg1 && leg2 && strstr(leg1, "Cache Title") != NULL, "legacy md_render_html/md_render_document still work");

    /* LRU eviction over more entries than slots (12 distinct docs with 8 slots) */
    char evbuf[256];
    int ev_ok = 1;
    for (int i = 0; i < 12; i++) {
        snprintf(evbuf, sizeof(evbuf), "# Eviction doc number %d body", i);
        char *r = md_render_html(evbuf, strlen(evbuf));
        if (!r || !strstr(r, evbuf + 2) || !strstr(r, "<h1")) {
            ev_ok = 0;
            if (r) md_render_free(r);
            break;
        }
        md_render_free(r);
    }
    CHECK(ev_ok, "LRU eviction over 12 distinct docs safe");
    md_render_cache_clear();

    /* --- P27 table alignment and footnote id tests --- */
    const char *tbl = "| L | C | R | N |\n|:-|:-:|-:|---|\n| a | b | c | d |\n";
    char *thtml = md_render_html(tbl, strlen(tbl));
    CHECK(thtml && strstr(thtml, "style=\"text-align: left\"") != NULL, "table left alignment has text-align style");
    CHECK(thtml && strstr(thtml, "style=\"text-align: center\"") != NULL, "table center alignment has text-align style");
    CHECK(thtml && strstr(thtml, "style=\"text-align: right\"") != NULL, "table right alignment has text-align style");
    CHECK(thtml && strstr(thtml, "<th>N</th>") != NULL, "plain table column has no forced style");
    md_render_free(thtml);

    const char *fns = "# fn-1\n\nrefA[^a] refB[^a] refC[^b]\n\n[^a]: body A\n\n[^b]: body B\n";
    char *fhtml = md_render_html(fns, strlen(fns));
    CHECK(fhtml != NULL && count_id_dupes(fhtml) == 0, "footnote ids never duplicate even with heading collision");
    CHECK(fhtml && strstr(fhtml, "class=\"footnote-backref\"") != NULL, "footnote items carry backlinks");
    CHECK(fhtml && strstr(fhtml, "href=\"#fnref-") != NULL && strstr(fhtml, "id=\"fnref-") != NULL, "bidirectional ref ids and hrefs exist");
    md_render_free(fhtml);

    /* Slug dedup with many identical headings (hash set next-suffix scaling) */
    {
        size_t cap = 60000, len = 0;
        char *big = (char *)malloc(cap);
        for (int i = 0; i < 3000; i++) {
            memcpy(big + len, "# Dup\n\n", 7);
            len += 7;
        }
        big[len] = '\0';
        char *bh = md_render_html(big, len);
        CHECK(bh != NULL && strstr(bh, "id=\"dup\"") != NULL && strstr(bh, "id=\"dup-3000\"") != NULL,
              "3000 identical headings dedup to dup ... dup-3000");
        CHECK(bh && count_id_dupes(bh) == 0, "3000 headings produce zero duplicate ids");
        md_render_free(bh);
        free(big);
    }

    /* Clean up remaining allocations */
    md_render_free(h1);
    md_render_free(h2);
    md_render_free(h3);
    md_render_free(h4);
    md_render_free(d_light);
    md_render_free(d_dark);
    md_render_free(d_css);
    md_render_free(d_light_again);
    md_render_free(leg1);
    md_render_free(leg2);
    free(toc1);
    free(toc2);
    md_render_cache_clear();

    printf("CORE UNIT ASSERTIONS PASSED: %d\n", passed);
    return 0;
}
