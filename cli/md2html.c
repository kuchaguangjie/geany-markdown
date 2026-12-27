/* md2html - command-line renderer: converts Markdown (stdin or FILE) to HTML.
 *
 * Usage:
 *   md2html [--standalone] [--template FILE] [--title TITLE] [--theme light|dark]
 *           [--css FILE] [--toc | --no-toc] [--toc-depth N] [--no-gfm] [--allow-html]
 *           [--no-highlight] [--out FILE] [--watch] [--version] [--help] [FILE]
 */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "config.h"
#include "markdown_render.h"

static char *read_all(FILE *fp, size_t *len_out)
{
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (!buf)
        return NULL;
    for (;;) {
        if (len + 4096 > cap) {
            cap *= 2;
            char *p = realloc(buf, cap);
            if (!p) {
                free(buf);
                return NULL;
            }
            buf = p;
        }
        size_t n = fread(buf + len, 1, 4096, fp);
        len += n;
        if (n == 0)
            break;
    }
    buf[len] = '\0';
    *len_out = len;
    return buf;
}

static char *read_file(const char *path, size_t *len_out)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    char *data = read_all(fp, len_out);
    fclose(fp);
    return data;
}

static void usage(FILE *fp)
{
    fprintf(fp,
            "Usage: md2html [OPTIONS] [FILE]\n"
            "  FILE                    Input Markdown file; reads stdin when omitted.\n"
            "  --standalone            Wrap in template for a full HTML document (default: fragment).\n"
            "  --template FILE         Custom template (placeholders @@markdown@@ @@title@@ @@toc@@ @@css@@ etc.).\n"
            "  --title TITLE           Document title (HTML-escaped; default: front matter title).\n"
            "  --theme light|dark|auto Built-in theme (default: light on CLI; auto follows editor in plugin,\n"
            "                        and resolves to light for md2html output).\n"
            "  --css FILE              Append a CSS file after the built-in theme CSS.\n"
            "  --toc                   Output table of contents (fills @@toc@@ and replaces [TOC]).\n"
            "  --no-toc                Disable TOC completely (@@toc@@ empty, [TOC] not expanded).\n"
            "                          Mutually overrides --toc; the last flag given wins.\n"
            "  --toc-depth N           TOC depth 1-6 (default: 2). Deeper headings still get an id.\n"
            "  --no-gfm                CommonMark only (disables tables/tasks/strike/autolink/footnotes).\n"
            "  --allow-html            Pass raw HTML through unchanged (default: sanitized/escaped).\n"
            "  --no-highlight          Disable code token coloring (keeps language labels and class).\n"
            "  --out FILE              Write output to FILE instead of stdout.\n"
            "  --watch                 Poll input mtime every 500ms and re-render on change.\n"
            "                          Requires --out FILE and an input FILE.\n"
            "  --version / -h, --help  Show version / this help and exit.\n"
            "\n"
            "YAML front matter is parsed when the first line is a standalone --- and a closing\n"
            "--- (or ...) line exists. Supported keys: title (for @@title@@ / <title>, HTML-escaped)\n"
            "and toc (boolean). Front matter is never included in the body.\n");
}

static int render_and_write(const char *input_path, const char *template_path,
                            const char *css_path, const char *title,
                            unsigned opts, int theme, int standalone,
                            const char *out_path)
{
    size_t len = 0;
    char *text = input_path ? read_file(input_path, &len) : read_all(stdin, &len);
    if (!text) {
        fprintf(stderr, "md2html: failed to read input: %s\n", input_path ? input_path : "stdin");
        return 1;
    }

    char *tmpl = NULL;
    if (template_path) {
        size_t tlen = 0;
        tmpl = read_file(template_path, &tlen);
        if (!tmpl) {
            fprintf(stderr, "md2html: failed to read template: %s\n", template_path);
            free(text);
            return 1;
        }
    }
    char *css = NULL;
    if (css_path) {
        size_t clen = 0;
        css = read_file(css_path, &clen);
        if (!css) {
            fprintf(stderr, "md2html: failed to read CSS file: %s\n", css_path);
            free(text);
            free(tmpl);
            return 1;
        }
    }

    char *html = standalone
                     ? md_render_document_ex(text, len, tmpl, title, opts, theme, css)
                     : md_render_html_ex(text, len, opts, NULL);
    free(text);
    free(tmpl);
    free(css);
    if (!html) {
        fprintf(stderr, "md2html: rendering failed\n");
        return 1;
    }

    FILE *out = stdout;
    if (out_path) {
        out = fopen(out_path, "wb");
        if (!out) {
            fprintf(stderr, "md2html: cannot open output file for writing: %s\n", out_path);
            md_render_free(html);
            return 1;
        }
    }
    fputs(html, out);
    if (!standalone && html[0] && html[strlen(html) - 1] != '\n')
        fputc('\n', out);
    int failed = ferror(out);
    if (out_path) {
        if (fclose(out) != 0)
            failed = 1;
    } else {
        fflush(out);
    }
    md_render_free(html);
    if (failed) {
        fprintf(stderr, "md2html: write error: %s\n", out_path ? out_path : "stdout");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *input_path = NULL;
    const char *template_path = NULL;
    const char *css_path = NULL;
    const char *title = NULL;
    const char *out_path = NULL;
    int standalone = 0;
    int watch = 0;
    int toc_depth = 2;
    int theme = MD_THEME_LIGHT;
    unsigned opts = MD_OPT_DEFAULT;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--standalone") == 0) {
            standalone = 1;
        } else if (strcmp(argv[i], "--template") == 0 && i + 1 < argc) {
            template_path = argv[++i];
        } else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc) {
            title = argv[++i];
        } else if (strcmp(argv[i], "--theme") == 0 && i + 1 < argc) {
            const char *t = argv[++i];
            if (strcmp(t, "dark") == 0)
                theme = MD_THEME_DARK;
            else if (strcmp(t, "light") == 0 || strcmp(t, "auto") == 0)
                theme = MD_THEME_LIGHT; /* CLI has no editor to follow; auto maps to light */
            else {
                fprintf(stderr, "md2html: --theme accepts only light, dark or auto (got '%s')\n", t);
                return 2;
            }
        } else if (strcmp(argv[i], "--css") == 0 && i + 1 < argc) {
            css_path = argv[++i];
        } else if (strcmp(argv[i], "--toc") == 0) {
            opts |= MD_OPT_TOC;
            opts &= ~MD_OPT_NO_TOC;
        } else if (strcmp(argv[i], "--no-toc") == 0) {
            opts &= ~MD_OPT_TOC;
            opts |= MD_OPT_NO_TOC;
        } else if (strcmp(argv[i], "--toc-depth") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "md2html: --toc-depth requires an integer N between 1 and 6\n");
                return 2;
            }
            const char *s = argv[++i];
            char *end = NULL;
            long v = strtol(s, &end, 10);
            if (s[0] == '\0' || isspace((unsigned char)s[0]) || end == s ||
                *end != '\0' || v < 1 || v > 6) {
                fprintf(stderr, "md2html: --toc-depth must be an integer between 1 and 6 (got '%s')\n", s);
                return 2;
            }
            toc_depth = (int)v;
        } else if (strcmp(argv[i], "--no-gfm") == 0) {
            opts &= ~MD_OPT_GFM;
        } else if (strcmp(argv[i], "--allow-html") == 0) {
            opts &= ~MD_OPT_SAFE;
        } else if (strcmp(argv[i], "--no-highlight") == 0) {
            opts &= ~MD_OPT_HIGHLIGHT;
        } else if (strcmp(argv[i], "--out") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "md2html: --out requires an output file path\n");
                return 2;
            }
            out_path = argv[++i];
        } else if (strcmp(argv[i], "--watch") == 0) {
            watch = 1;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("md2html %s\n", MD2HTML_VERSION);
            return 0;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            fprintf(stderr, "md2html: unknown option '%s'\n", argv[i]);
            usage(stderr);
            return 2;
        } else if (!input_path) {
            input_path = argv[i];
        } else {
            fprintf(stderr, "md2html: at most one input FILE may be given\n");
            return 2;
        }
    }

    opts = (opts & ~MD_TOC_DEPTH_MASK) | MD_OPT_TOC_DEPTH(toc_depth);

    if (watch) {
        if (!out_path) {
            fprintf(stderr, "md2html: --watch requires --out FILE\n");
            return 2;
        }
        if (!input_path) {
            fprintf(stderr, "md2html: --watch requires an input FILE (stdin cannot be watched)\n");
            return 2;
        }
    }

    if (render_and_write(input_path, template_path, css_path, title, opts, theme,
                         standalone, out_path) != 0)
        return 1;

    if (!watch)
        return 0;

    /* Watch mode: initial render already done above; poll every 500ms for mtime changes. */
    time_t last_sec = 0, last_size = 0;
    long last_nsec = 0;
    struct stat st;
    if (stat(input_path, &st) == 0) {
        last_sec = st.st_mtim.tv_sec;
        last_nsec = st.st_mtim.tv_nsec;
        last_size = (time_t)st.st_size;
    }
    fprintf(stderr, "md2html: watching %s -> %s (interval 500ms)\n", input_path, out_path);
    fflush(stderr);

    for (;;) {
        struct timespec req = {0, 500L * 1000L * 1000L};
        while (nanosleep(&req, &req) != 0 && errno == EINTR) {
            /* Keep sleeping for the remaining interval after signal interruption. */
        }
        struct stat cur;
        if (stat(input_path, &cur) != 0)
            continue; /* File temporarily absent during atomic editor save; retry next tick. */
        if (cur.st_mtim.tv_sec != last_sec || cur.st_mtim.tv_nsec != last_nsec ||
            (time_t)cur.st_size != last_size) {
            last_sec = cur.st_mtim.tv_sec;
            last_nsec = cur.st_mtim.tv_nsec;
            last_size = (time_t)cur.st_size;
            if (render_and_write(input_path, template_path, css_path, title, opts,
                                 theme, standalone, out_path) != 0) {
                fprintf(stderr, "md2html: watch re-render failed (continuing to watch)\n");
                fflush(stderr);
            }
        }
    }
}
