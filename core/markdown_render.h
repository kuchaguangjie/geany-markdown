/*
 * markdown_render.h - Markdown rendering core decoupled from Geany / GTK.
 * Uses only libc and returns malloc-allocated strings (release with md_render_free).
 */
#ifndef GEANY_MARKDOWN_RENDER_H
#define GEANY_MARKDOWN_RENDER_H

#include <stddef.h>

/* Render options */
#define MD_OPT_GFM       0x1u  /* GFM extensions: tables/tasklists/strikethrough/autolinks/footnotes */
#define MD_OPT_SAFE      0x2u  /* Disable raw HTML (escape as text) */
#define MD_OPT_HIGHLIGHT 0x4u  /* Lightweight code highlighting (.tok-kw/.tok-str/.tok-com) */
#define MD_OPT_TOC       0x8u  /* Build TOC into toc_out/@@toc@@ and replace standalone [TOC] */
#define MD_OPT_NO_TOC    0x10u /* Explicitly disable TOC: @@toc@@ becomes empty, [TOC] not expanded */

/* Built-in themes */
#define MD_THEME_LIGHT 0
#define MD_THEME_DARK  1

/* Default options: GFM + sanitize + highlight */
#define MD_OPT_DEFAULT (MD_OPT_GFM | MD_OPT_SAFE | MD_OPT_HIGHLIGHT)

/* TOC depth is encoded in the high 4 bits of opts (1-6); 0/absent means default depth 2.
 * Headings deeper than the depth still get an id but are excluded from the TOC. */
#define MD_TOC_DEPTH_SHIFT 8
#define MD_TOC_DEPTH_MASK  (0xFu << MD_TOC_DEPTH_SHIFT)
#define MD_OPT_TOC_DEPTH(n) (((unsigned)(n) & 0xFu) << MD_TOC_DEPTH_SHIFT)

char *md_render_html(const char *text, size_t len);

/* Render a Markdown fragment with options (supports MD_OPT_TOC_DEPTH(n) and MD_OPT_NO_TOC).
 * When toc_out is non-NULL, writes the TOC HTML there (caller frees with free()): NULL when
 * TOC is disabled, no headings fall within depth, or there is no [TOC] placeholder and
 * MD_OPT_TOC is off. If the document starts with a standalone --- line and has a closing
 * --- (or ...) line, YAML front matter is parsed and stripped from the body: `toc` (bool)
 * overrides MD_OPT_TOC (explicit MD_OPT_NO_TOC wins over front matter `toc: true`), and
 * `title` is applied by md_render_document_ex. */
char *md_render_html_ex(const char *text, size_t len, unsigned opts, char **toc_out);

/* Wrap fragment into a template. When template_text is NULL, uses the built-in default template.
 * Placeholders: @@markdown@@ @@title@@ @@toc@@ @@css@@ @@font_name@@ @@code_font_name@@
 *               @@font_point_size@@ @@code_font_point_size@@ @@bg_color@@ @@fg_color@@
 * title is HTML-escaped. If title is empty and front matter provides `title`, that title is
 * used; otherwise falls back to "Markdown Preview". */
char *md_render_document_ex(const char *text, size_t len, const char *template_text,
                            const char *title, unsigned opts, int theme,
                            const char *extra_css);

/* Legacy signature: default options + light theme. */
char *md_render_document(const char *text, size_t len, const char *template_text,
                         const char *title);

/* Built-in theme CSS (light/dark) and default template (shared by plugin template.html/export). */
const char *md_theme_css(int theme);
const char *md_default_template(void);

/* Render cache controls and counters (bounded LRU inside core; enabled by default).
 * Repeated renders with identical input and options skip re-parsing. */
unsigned long md_render_cache_hits(void);
unsigned long md_render_cache_misses(void);
void md_render_cache_clear(void);

/* Join lines for editor text span (UTF-8/ASCII byte span containing whole lines without
 * trailing EOL after last line). Trims trailing spaces on first line and both ends on
 * subsequent lines, skips blank lines, joins non-empty parts with one space.
 * Returns malloc string (free with md_render_free/free) and writes byte length to out_len. */
char *md_join_lines_text(const char *text, size_t len, size_t *out_len);

void md_render_free(char *s);

#endif /* GEANY_MARKDOWN_RENDER_H */
