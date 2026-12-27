/*
 * markdown_render.h - 与 Geany / GTK 无关的 Markdown 渲染核心。
 */
#ifndef GEANY_MARKDOWN_RENDER_H
#define GEANY_MARKDOWN_RENDER_H

#include <stddef.h>

/* 渲染选项 */
#define MD_OPT_GFM       0x1u  /* GFM 扩展：表格/任务列表/删除线/宽松自动链接/脚注 */
#define MD_OPT_SAFE      0x2u  /* 禁用原始 HTML（转义成文本） */
#define MD_OPT_HIGHLIGHT 0x4u  /* 代码块轻量着色（.tok-kw/.tok-str/.tok-com） */
#define MD_OPT_TOC       0x8u  /* 生成 TOC 并把正文里独立一行 [TOC] 替换成目录 */
#define MD_OPT_NO_TOC    0x10u /* 显式禁用 TOC：不填 @@toc@@（置空串），正文 [TOC] 也不生成目录 */

/* 主题 */
#define MD_THEME_LIGHT 0
#define MD_THEME_DARK  1

/* 默认选项：GFM + 清洗 + 着色 */
#define MD_OPT_DEFAULT (MD_OPT_GFM | MD_OPT_SAFE | MD_OPT_HIGHLIGHT)

/* TOC 深度编码在 opts 的高 4 位（1–6），0/缺省表示默认深度 3；超出深度的标题不进 TOC 但保留 id。 */
#define MD_TOC_DEPTH_SHIFT 8
#define MD_TOC_DEPTH_MASK  (0xFu << MD_TOC_DEPTH_SHIFT)
#define MD_OPT_TOC_DEPTH(n) (((unsigned)(n) & 0xFu) << MD_TOC_DEPTH_SHIFT)

char *md_render_html(const char *text, size_t len);

/* 同上，可选选项（支持 MD_OPT_TOC_DEPTH(n) 设置 TOC 深度，MD_OPT_NO_TOC 彻底关闭目录）。
 * toc_out 非 NULL 时把生成的 TOC HTML 写进去（调用方 free）：TOC 禁用或所选深度内没有标题时
 * 为 NULL；正文没有 [TOC] 占位且未启用 MD_OPT_TOC 时也是 NULL。
 * 文档若以独立一行 `---` 开头且存在结束行 `---`（或 `...`），按 YAML front matter 解析：
 * 不进正文；其中 `toc` 布尔值覆盖 MD_OPT_TOC（显式 MD_OPT_NO_TOC 优先于 front matter `toc: true`），
 * `title` 在 md_render_document_ex 中生效。 */
char *md_render_html_ex(const char *text, size_t len, unsigned opts, char **toc_out);

/* 把片段套进模板。template_text 为 NULL 时用内置默认模板。
 * 占位符：@@markdown@@ @@title@@ @@toc@@ @@css@@ @@font_name@@ @@code_font_name@@
 *         @@font_point_size@@ @@code_font_point_size@@ @@bg_color@@ @@fg_color@@
 * title 会做 HTML 转义；title 为空且 front matter 提供 title 时用 front matter 的 title，
 * 都没有时回退 "Markdown Preview"。 */
char *md_render_document_ex(const char *text, size_t len, const char *template_text,
                            const char *title, unsigned opts, int theme,
                            const char *extra_css);

/* 旧签名：默认选项 + 亮色主题。 */
char *md_render_document(const char *text, size_t len, const char *template_text,
                         const char *title);

/* 内置主题 CSS（light/dark）与内置默认模板（供插件默认 template.html 与导出保持一致）。 */
const char *md_theme_css(int theme);
const char *md_default_template(void);

void md_render_free(char *s);

#endif /* GEANY_MARKDOWN_RENDER_H */
