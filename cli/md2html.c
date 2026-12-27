/* md2html - command-line renderer: converts Markdown (stdin or FILE) to HTML.
 *
 * Usage:
 *   md2html [--standalone] [--template FILE] [--title TITLE] [--theme light|dark]
 *           [--css FILE] [--toc | --no-toc] [--toc-depth N] [--no-gfm] [--allow-html]
 *           [--no-highlight] [--out FILE] [--watch] [--serve PORT] [--version] [--help] [FILE]
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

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
            "  --serve PORT            Serve on http://127.0.0.1:PORT/ (loopback only) with auto-reload.\n"
            "                          Requires an input FILE; cannot combine with --out/--watch.\n"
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

/* ------------------------------------------------------------------------- */
/* Loopback-only local preview HTTP server (libc/POSIX sockets only)            */
/* ------------------------------------------------------------------------- */

static volatile sig_atomic_t g_serve_stop = 0;

static void on_serve_sigint(int sig)
{
    (void)sig;
    g_serve_stop = 1;
}

static void serve_set_sigint_flag(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_serve_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
}

static int send_all_bytes(int fd, const char *buf, size_t n)
{
    size_t off = 0;
    while (off < n) {
#ifdef MSG_NOSIGNAL
        ssize_t w = send(fd, buf + off, n - off, MSG_NOSIGNAL);
#else
        ssize_t w = send(fd, buf + off, n - off, 0);
#endif
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (w == 0)
            return -1;
        off += (size_t)w;
    }
    return 0;
}

static void send_http_response(int fd, int status, const char *reason,
                               const char *ctype, const char *body, size_t blen, int is_head)
{
    char hdr[512];
    int hn = snprintf(hdr, sizeof(hdr),
                      "HTTP/1.1 %d %s\r\n"
                      "Content-Type: %s\r\n"
                      "Content-Length: %lu\r\n"
                      "Cache-Control: no-store\r\n"
                      "Connection: close\r\n\r\n",
                      status, reason, ctype, (unsigned long)blen);
    if (hn > 0)
        send_all_bytes(fd, hdr, (size_t)hn);
    if (!is_head && blen > 0)
        send_all_bytes(fd, body, blen);
}

static void content_version_hex(const char *data, size_t len, char out[17])
{
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)(unsigned char)data[i];
        h *= 1099511628211ULL;
    }
    snprintf(out, 17, "%016llx", (unsigned long long)h);
}

/* Render full standalone HTML document for serving, injecting live-reload script. */
static char *render_for_server(const char *input_path, const char *template_path,
                               const char *css_path, const char *title,
                               unsigned opts, int theme, char version_out[17])
{
    size_t len = 0;
    char *text = read_file(input_path, &len);
    if (!text)
        return NULL;

    char *tmpl = NULL;
    if (template_path) {
        size_t tl = 0;
        tmpl = read_file(template_path, &tl);
    }
    char *css = NULL;
    if (css_path) {
        size_t cl = 0;
        css = read_file(css_path, &cl);
    }

    /* opts passed in for serve omit MD_OPT_NO_TOC override from CLI --no-toc unless set; core handles flags */
    char *doc = md_render_document_ex(text, len, tmpl, title, opts, theme, css);
    content_version_hex(text, len, version_out);

    free(text);
    free(tmpl);
    free(css);
    if (!doc)
        return NULL;

    char script[1200];
    int sn = snprintf(script, sizeof(script),
        "<script>(function(){if(window.__mdLiveReload){return;}window.__mdLiveReload=true;"
        "var v='%s';setInterval(function(){try{var x=new XMLHttpRequest();"
        "x.open('GET','/__md_version?t='+Date.now(),true);"
        "x.onreadystatechange=function(){if(x.readyState===4&&x.status===200){"
        "var nv=x.responseText||'';if(nv.length>0&&nv!==v){v=nv;window.location.reload();}}};"
        "x.send(null);}catch(e){}},700);})();</script>\n", version_out);
    if (sn <= 0) {
        return doc;
    }

    size_t script_len = (size_t)sn;
    if (script_len >= sizeof(script))
        script_len = strlen(script);

    const char *close_b = strstr(doc, "</body>");
    size_t doc_len = strlen(doc);
    char *out = (char *)malloc(doc_len + script_len + 1);
    if (!out) {
        free(doc);
        return doc_len ? strdup(doc) : NULL;
    }
    if (close_b) {
        size_t head = (size_t)(close_b - doc);
        memcpy(out, doc, head);
        memcpy(out + head, script, script_len);
        memcpy(out + head + script_len, close_b, doc_len - head + 1);
    } else {
        memcpy(out, doc, doc_len);
        memcpy(out + doc_len, script, script_len + 1);
    }
    free(doc);
    return out;
}

static void handle_client_conn(int fd, const char *input_path, const char *template_path,
                               const char *css_path, const char *title, unsigned opts,
                               int theme)
{
    struct timeval tv;
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    char req[16384];
    size_t rlen = 0;
    while (rlen + 1 < sizeof(req)) {
        ssize_t r = recv(fd, req + rlen, sizeof(req) - 1 - rlen, 0);
        if (r < 0) {
            if (errno == EINTR && !g_serve_stop)
                continue;
            break;
        }
        if (r == 0)
            break;
        rlen += (size_t)r;
        req[rlen] = '\0';
        if (strstr(req, "\r\n\r\n") || strstr(req, "\n\n"))
            break;
    }
    req[rlen] = '\0';

    char method[16] = {0};
    char path[2048] = {0};
    char *sp1 = strchr(req, ' ');
    if (sp1) {
        size_t ml = (size_t)(sp1 - req);
        if (ml >= sizeof(method))
            ml = sizeof(method) - 1;
        memcpy(method, req, ml);
        method[ml] = '\0';
        char *sp2 = strchr(sp1 + 1, ' ');
        size_t pl = sp2 ? (size_t)(sp2 - (sp1 + 1)) : strlen(sp1 + 1);
        if (pl >= sizeof(path))
            pl = sizeof(path) - 1;
        memcpy(path, sp1 + 1, pl);
        path[pl] = '\0';
    }

    char *qm = strchr(path, '?');
    if (qm)
        *qm = '\0';

    int is_head = (strcmp(method, "HEAD") == 0);
    if (strcmp(method, "GET") != 0 && !is_head) {
        const char *msg = "Method Not Allowed\n";
        send_http_response(fd, 405, "Method Not Allowed", "text/plain; charset=utf-8", msg, strlen(msg), is_head);
        return;
    }

    if (strcmp(path, "/__md_version") == 0 || strcmp(path, "/__version") == 0) {
        size_t len = 0;
        char *text = read_file(input_path, &len);
        char ver[17] = "unavailable";
        if (text) {
            content_version_hex(text, len, ver);
            free(text);
        }
        send_http_response(fd, 200, "OK", "text/plain; charset=utf-8", ver, strlen(ver), is_head);
        return;
    }

    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
        char ver[17];
        char *html = render_for_server(input_path, template_path, css_path, title, opts, theme, ver);
        if (!html) {
            const char *msg = "Input file temporarily unavailable\n";
            send_http_response(fd, 503, "Service Unavailable", "text/plain; charset=utf-8", msg, strlen(msg), is_head);
            return;
        }
        send_http_response(fd, 200, "OK", "text/html; charset=utf-8", html, strlen(html), is_head);
        free(html);
        return;
    }

    {
        const char *msg = "Not Found\n";
        send_http_response(fd, 404, "Not Found", "text/plain; charset=utf-8", msg, strlen(msg), is_head);
    }
}

static int run_serve(int port, const char *input_path, const char *template_path,
                     const char *css_path, const char *title, unsigned opts, int theme)
{
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) {
        fprintf(stderr, "md2html: failed to create socket: %s\n", strerror(errno));
        return 1;
    }
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* loopback interface only (127.0.0.1), never wildcard address */
    sa.sin_port = htons((uint16_t)port);

    if (bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        fprintf(stderr, "md2html: cannot bind to 127.0.0.1:%d: %s\n", port, strerror(errno));
        close(lfd);
        return 1;
    }
    if (listen(lfd, 16) != 0) {
        fprintf(stderr, "md2html: listen failed on 127.0.0.1:%d: %s\n", port, strerror(errno));
        close(lfd);
        return 1;
    }

    g_serve_stop = 0;
    serve_set_sigint_flag();

    printf("Serving on http://127.0.0.1:%d/\n", port);
    fflush(stdout);

    while (!g_serve_stop) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(lfd, &rfds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 200000; /* 200ms tick so Ctrl+C exits promptly */
        int rc = select(lfd + 1, &rfds, NULL, NULL, &tv);
        if (rc < 0) {
            if (errno == EINTR)
                continue;
            if (g_serve_stop)
                break;
            fprintf(stderr, "md2html: select error: %s\n", strerror(errno));
            close(lfd);
            return 1;
        }
        if (rc == 0 || !FD_ISSET(lfd, &rfds))
            continue;

        struct sockaddr_in caddr;
        memset(&caddr, 0, sizeof(caddr));
        socklen_t clen = sizeof(caddr);
        int cfd = accept(lfd, (struct sockaddr *)&caddr, &clen);
        if (cfd < 0) {
            if (errno == EINTR || errno == EAGAIN)
                continue;
            continue;
        }
        handle_client_conn(cfd, input_path, template_path, css_path, title, opts, theme);
        close(cfd);
    }

    close(lfd);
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
    int serve = 0;
    int serve_port = 0;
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
        } else if (strcmp(argv[i], "--serve") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "md2html: --serve requires a port number (1-65535)\n");
                return 2;
            }
            const char *s = argv[++i];
            char *end = NULL;
            long v = strtol(s, &end, 10);
            if (s[0] == '\0' || isspace((unsigned char)s[0]) || end == s ||
                *end != '\0' || v < 1 || v > 65535) {
                fprintf(stderr, "md2html: --serve port must be an integer between 1 and 65535 (got '%s')\n", s);
                return 2;
            }
            serve = 1;
            serve_port = (int)v;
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

    if (serve) {
        if (!input_path) {
            fprintf(stderr, "md2html: --serve requires an input FILE\n");
            return 2;
        }
        if (out_path || watch) {
            fprintf(stderr, "md2html: --serve cannot be combined with --out or --watch\n");
            return 2;
        }
        return run_serve(serve_port, input_path, template_path, css_path, title, opts, theme);
    }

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
