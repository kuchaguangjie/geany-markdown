/* md2html - 命令行渲染器：把 Markdown（stdin 或文件）渲染成 HTML。
 *
 * 用法：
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
            "用法: md2html [选项] [FILE]\n"
            "  FILE 省略时读 stdin；默认输出 HTML 片段。\n"
            "  --standalone           套模板输出完整文档（默认亮色主题）\n"
            "  --template FILE        自定义模板（占位符 @@markdown@@ @@title@@ @@toc@@ @@css@@ 等）\n"
            "  --title TITLE          文档标题（HTML 转义；缺省取 front matter 的 title）\n"
            "  --theme light|dark     内置主题（默认 light，仅 --standalone 生效）\n"
            "  --css FILE             追加 CSS 文件\n"
            "  --toc                  输出目录（填入模板 @@toc@@，并替换正文 [TOC] 占位）\n"
            "  --no-toc               关闭目录（@@toc@@ 置空，正文 [TOC] 也不生成目录；与 --toc 后写者覆盖先写者）\n"
            "  --toc-depth N          TOC 深度 1-6（默认 3；超过 N 级的标题不进 TOC 但保留 id）\n"
            "  --no-gfm               只用 CommonMark（关闭表格/任务列表/删除线/自动链接/脚注）\n"
            "  --allow-html           允许原始 HTML 原样透传（默认转义）\n"
            "  --no-highlight         关闭代码块着色（保留 language-* class）\n"
            "  --out FILE             把渲染结果写入 FILE（默认写 stdout）\n"
            "  --watch                每 500ms 检查输入 mtime，变更时重新渲染（需配合 --out 和 FILE）\n"
            "  --version / --help     显示版本 / 帮助\n"
            "\n"
            "支持 YAML front matter：文档以独立一行 --- 开头且有结束行 --- 时解析\n"
            "  title（用于 @@title@@ / <title>，HTML 转义）和 toc（true/false），front matter 不进正文。\n");
}

static int render_and_write(const char *input_path, const char *template_path,
                            const char *css_path, const char *title,
                            unsigned opts, int theme, int standalone,
                            const char *out_path)
{
    size_t len = 0;
    char *text = input_path ? read_file(input_path, &len) : read_all(stdin, &len);
    if (!text) {
        fprintf(stderr, "md2html: 读取输入失败: %s\n", input_path ? input_path : "stdin");
        return 1;
    }

    char *tmpl = NULL;
    if (template_path) {
        size_t tlen = 0;
        tmpl = read_file(template_path, &tlen);
        if (!tmpl) {
            fprintf(stderr, "md2html: 读取模板失败: %s\n", template_path);
            free(text);
            return 1;
        }
    }
    char *css = NULL;
    if (css_path) {
        size_t clen = 0;
        css = read_file(css_path, &clen);
        if (!css) {
            fprintf(stderr, "md2html: 读取 CSS 失败: %s\n", css_path);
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
        fprintf(stderr, "md2html: 渲染失败\n");
        return 1;
    }

    FILE *out = stdout;
    if (out_path) {
        out = fopen(out_path, "wb");
        if (!out) {
            fprintf(stderr, "md2html: 无法写入输出文件: %s\n", out_path);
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
        fprintf(stderr, "md2html: 写出失败: %s\n", out_path ? out_path : "stdout");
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
    int toc_depth = 3;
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
            else if (strcmp(t, "light") == 0)
                theme = MD_THEME_LIGHT;
            else {
                fprintf(stderr, "md2html: --theme 只支持 light|dark\n");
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
                fprintf(stderr, "md2html: --toc-depth 需要参数 N（1-6）\n");
                return 2;
            }
            const char *s = argv[++i];
            char *end = NULL;
            long v = strtol(s, &end, 10);
            if (s[0] == '\0' || isspace((unsigned char)s[0]) || end == s ||
                *end != '\0' || v < 1 || v > 6) {
                fprintf(stderr, "md2html: --toc-depth 必须是 1-6 的整数（收到 '%s'）\n", s);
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
                fprintf(stderr, "md2html: --out 需要输出文件路径参数\n");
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
            fprintf(stderr, "md2html: 未知参数 %s\n", argv[i]);
            usage(stderr);
            return 2;
        } else if (!input_path) {
            input_path = argv[i];
        } else {
            fprintf(stderr, "md2html: 只能给一个输入文件\n");
            return 2;
        }
    }

    opts = (opts & ~MD_TOC_DEPTH_MASK) | MD_OPT_TOC_DEPTH(toc_depth);

    if (watch) {
        if (!out_path) {
            fprintf(stderr, "md2html: --watch 需配合 --out FILE 使用\n");
            return 2;
        }
        if (!input_path) {
            fprintf(stderr, "md2html: --watch 需要输入文件（不支持 stdin）\n");
            return 2;
        }
    }

    if (render_and_write(input_path, template_path, css_path, title, opts, theme,
                         standalone, out_path) != 0)
        return 1;

    if (!watch)
        return 0;

    /* watch 模式：初次已渲染一次，此后每 500ms 检查 mtime 变更后重渲染 */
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
            /* 被信号打断时睡满剩余时间 */
        }
        struct stat cur;
        if (stat(input_path, &cur) != 0)
            continue; /* 编辑器原子保存短暂不存在，下轮再试 */
        if (cur.st_mtim.tv_sec != last_sec || cur.st_mtim.tv_nsec != last_nsec ||
            (time_t)cur.st_size != last_size) {
            last_sec = cur.st_mtim.tv_sec;
            last_nsec = cur.st_mtim.tv_nsec;
            last_size = (time_t)cur.st_size;
            if (render_and_write(input_path, template_path, css_path, title, opts,
                                 theme, standalone, out_path) != 0) {
                fprintf(stderr, "md2html: watch 重渲染失败（继续监听）\n");
                fflush(stderr);
            }
        }
    }
}
