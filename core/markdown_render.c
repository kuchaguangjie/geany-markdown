/*
 * markdown_render.c - rendering core: md4c -> HTML fragment -> anchors/TOC/sanitize/labels/highlight -> template.
 */
#include "markdown_render.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "md4c-html.h"

/* ------------------------------------------------------------------------- */
/* Dynamic string buffer                                                       */
/* ------------------------------------------------------------------------- */

typedef struct {
    char *data;
    size_t len;
    size_t cap;
    int oom;
} Buf;

static int buf_reserve(Buf *b, size_t extra)
{
    if (b->oom)
        return -1;
    if (b->len + extra + 1 <= b->cap)
        return 0;
    size_t cap = b->cap ? b->cap : 256;
    while (cap < b->len + extra + 1)
        cap *= 2;
    char *p = realloc(b->data, cap);
    if (!p) {
        b->oom = 1;
        return -1;
    }
    b->data = p;
    b->cap = cap;
    return 0;
}

static int buf_appendn(Buf *b, const char *s, size_t n)
{
    if (buf_reserve(b, n) != 0)
        return -1;
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 0;
}

static int buf_appends(Buf *b, const char *s)
{
    return buf_appendn(b, s, strlen(s));
}

static int buf_appendc(Buf *b, char c)
{
    return buf_appendn(b, &c, 1);
}

static char *buf_take(Buf *b)
{
    if (b->oom) {
        free(b->data);
        return NULL;
    }
    if (!b->data)
        return strdup("");
    return b->data;
}

/* ------------------------------------------------------------------------- */
/* Themes and default template                                                 */
/* ------------------------------------------------------------------------- */

static const char *LIGHT_CSS =
    "body { font-family: @@font_name@@; font-size: @@font_point_size@@pt;"
    " background-color: @@bg_color@@; color: @@fg_color@@; line-height: 1.6; }\n"
    "pre { background: #f6f8fa; padding: 10px; overflow: auto; border-radius: 4px; }\n"
    "code { font-family: @@code_font_name@@; font-size: @@code_font_point_size@@pt; }\n"
    "table { border-collapse: collapse; }\n"
    "th, td { border: 1px solid #d0d7de; padding: 4px 10px; }\n"
    "blockquote { margin: 0; padding-left: 12px; border-left: 3px solid #d0d7de; color: #57606a; }\n"
    "nav.toc { border: 1px solid #d0d7de; padding: 8px 12px; margin: 8px 0; }\n"
    "nav.toc ul { margin: 0; padding-left: 18px; }\n"
    "input[type=checkbox] { margin-right: 4px; }\n"
    ".code-block { margin: 10px 0; position: relative; }\n"
    ".code-lang { font-family: @@code_font_name@@; font-size: @@code_font_point_size@@pt;"
    " color: #57606a; background: #e8ecf0; padding: 3px 68px 3px 10px; border-radius: 4px 4px 0 0;"
    " border: 1px solid #d0d7de; border-bottom: none; text-transform: none; }\n"
    ".code-copy-btn { position: absolute; top: 3px; right: 6px; z-index: 3; pointer-events: auto; cursor: pointer;"
    " font-family: sans-serif; font-size: 11px; line-height: 1.4; padding: 1px 8px;"
    " color: #24292f; background: #ffffff; border: 1px solid #d0d7de; border-radius: 4px; }\n"
    ".code-copy-btn:hover { background: #f3f4f6; }\n"
    ".code-copy-btn.code-copy-ok { background: #dafbe1; color: #116329; border-color: #1a7f37; }\n"
    ".code-copy-btn.code-copy-err { background: #ffebe9; color: #cf222e; border-color: #cf222e; }\n"
    ".code-block pre { margin-top: 0; margin-bottom: 0; border-top-left-radius: 0;"
    " border-top-right-radius: 0; }\n"
    ".tok-kw { color: #cf222e; font-weight: bold; }\n"
    ".tok-str { color: #0a3069; }\n"
    ".tok-com { color: #6e7781; font-style: italic; }\n";

static const char *DARK_CSS =
    "body { font-family: @@font_name@@; font-size: @@font_point_size@@pt;"
    " background-color: @@bg_color@@; color: @@fg_color@@; line-height: 1.6; }\n"
    "pre { background: #161b22; padding: 10px; overflow: auto; border-radius: 4px; }\n"
    "code { font-family: @@code_font_name@@; font-size: @@code_font_point_size@@pt; }\n"
    "table { border-collapse: collapse; }\n"
    "th, td { border: 1px solid #30363d; padding: 4px 10px; }\n"
    "blockquote { margin: 0; padding-left: 12px; border-left: 3px solid #30363d; color: #8b949e; }\n"
    "nav.toc { border: 1px solid #30363d; padding: 8px 12px; margin: 8px 0; }\n"
    "nav.toc ul { margin: 0; padding-left: 18px; }\n"
    "a { color: #58a6ff; }\n"
    ".code-block { margin: 10px 0; position: relative; }\n"
    ".code-lang { font-family: @@code_font_name@@; font-size: @@code_font_point_size@@pt;"
    " color: #8b949e; background: #21262d; padding: 3px 68px 3px 10px; border-radius: 4px 4px 0 0;"
    " border: 1px solid #30363d; border-bottom: none; text-transform: none; }\n"
    ".code-copy-btn { position: absolute; top: 3px; right: 6px; z-index: 3; pointer-events: auto; cursor: pointer;"
    " font-family: sans-serif; font-size: 11px; line-height: 1.4; padding: 1px 8px;"
    " color: #e6edf3; background: #1c2128; border: 1px solid #30363d; border-radius: 4px; }\n"
    ".code-copy-btn:hover { background: #2d333b; }\n"
    ".code-copy-btn.code-copy-ok { background: #12261e; color: #3fb950; border-color: #238636; }\n"
    ".code-copy-btn.code-copy-err { background: #3c1618; color: #ff7b72; border-color: #f85149; }\n"
    ".code-block pre { margin-top: 0; margin-bottom: 0; border-top-left-radius: 0;"
    " border-top-right-radius: 0; }\n"
    ".tok-kw { color: #ff7b72; font-weight: bold; }\n"
    ".tok-str { color: #a5d6ff; }\n"
    ".tok-com { color: #8b949e; font-style: italic; }\n";

static const char *DEFAULT_TEMPLATE =
    "<!DOCTYPE html>\n"
    "<html>\n"
    "<head>\n"
    "<meta charset=\"utf-8\">\n"
    "<title>@@title@@</title>\n"
    "<style type=\"text/css\">\n"
    "@@css@@\n"
    "</style>\n"
    "</head>\n"
    "<body>\n"
    "@@toc@@\n"
    "@@markdown@@\n"
    "</body>\n"
    "</html>\n";

const char *md_theme_css(int theme)
{
    return theme == MD_THEME_DARK ? DARK_CSS : LIGHT_CSS;
}

const char *md_default_template(void)
{
    return DEFAULT_TEMPLATE;
}

/* ------------------------------------------------------------------------- */
/* HTML escaping / entity decoding                                             */
/* ------------------------------------------------------------------------- */

static void append_html_escaped(Buf *b, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        switch (s[i]) {
        case '&': buf_appends(b, "&amp;"); break;
        case '<': buf_appends(b, "&lt;"); break;
        case '>': buf_appends(b, "&gt;"); break;
        case '"': buf_appends(b, "&quot;"); break;
        default: buf_appendc(b, s[i]); break;
        }
    }
}

/* Decode a small HTML entity into one byte (used for heading text and code highlighting) */
static size_t decode_entity(const char *s, size_t n, char *out, size_t out_cap)
{
    struct { const char *ent; char ch; } map[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'},
        {"&#x27;", '\''}, {"&#39;", '\''}, {"&nbsp;", ' '},
    };
    for (size_t k = 0; k < sizeof(map) / sizeof(map[0]); k++) {
        size_t el = strlen(map[k].ent);
        if (n >= el && memcmp(s, map[k].ent, el) == 0 && out_cap > 0) {
            out[0] = map[k].ch;
            return el;
        }
    }
    if (out_cap > 0) {
        out[0] = s[0];
    }
    return 1;
}

/* ------------------------------------------------------------------------- */
/* Heading anchors and TOC                                                     */
/* ------------------------------------------------------------------------- */

typedef struct {
    int level;
    char *slug;
    char *text;
} TocEntry;

typedef struct {
    TocEntry *items;
    size_t len, cap;
    int oom;
} TocList;

typedef struct {
    char **items;
    size_t len, cap;
    int oom;
} StrList;

static int strlist_has(const StrList *s, const char *str)
{
    for (size_t i = 0; i < s->len; i++)
        if (strcmp(s->items[i], str) == 0)
            return 1;
    return 0;
}

static int strlist_push(StrList *s, const char *str)
{
    if (s->len == s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 32;
        char **p = realloc(s->items, cap * sizeof(*p));
        if (!p) {
            s->oom = 1;
            return -1;
        }
        s->items = p;
        s->cap = cap;
    }
    char *copy = strdup(str ? str : "");
    if (!copy) {
        s->oom = 1;
        return -1;
    }
    s->items[s->len++] = copy;
    return 0;
}

static void strlist_free(StrList *s)
{
    for (size_t i = 0; i < s->len; i++)
        free(s->items[i]);
    free(s->items);
    s->items = NULL;
    s->len = s->cap = 0;
}

static int toc_push(TocList *t, int level, const char *slug, const char *text)
{
    if (t->len == t->cap) {
        size_t cap = t->cap ? t->cap * 2 : 16;
        TocEntry *p = realloc(t->items, cap * sizeof(*p));
        if (!p) {
            t->oom = 1;
            return -1;
        }
        t->items = p;
        t->cap = cap;
    }
    TocEntry *e = &t->items[t->len++];
    e->level = level;
    e->slug = strdup(slug ? slug : "");
    e->text = strdup(text ? text : "");
    if (!e->slug || !e->text)
        t->oom = 1;
    return 0;
}

/* Decode one UTF-8 codepoint; invalid bytes yield U+FFFD and advance by 1 byte. */
static uint32_t utf8_decode(const char *s, size_t n, size_t *adv)
{
    unsigned char c0 = (unsigned char)s[0];
    *adv = 1;
    if (c0 < 0x80)
        return c0;
    if (c0 >= 0xC2 && c0 <= 0xDF && n >= 2 && ((unsigned char)s[1] & 0xC0) == 0x80) {
        *adv = 2;
        return ((uint32_t)(c0 & 0x1F) << 6) | ((uint32_t)(unsigned char)s[1] & 0x3F);
    }
    if (c0 >= 0xE0 && c0 <= 0xEF && n >= 3 &&
        ((unsigned char)s[1] & 0xC0) == 0x80 && ((unsigned char)s[2] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c0 & 0x0F) << 12) |
                      (((uint32_t)(unsigned char)s[1] & 0x3F) << 6) |
                      ((uint32_t)(unsigned char)s[2] & 0x3F);
        if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
            *adv = 3;
            return cp;
        }
        return 0xFFFD;
    }
    if (c0 >= 0xF0 && c0 <= 0xF4 && n >= 4 &&
        ((unsigned char)s[1] & 0xC0) == 0x80 && ((unsigned char)s[2] & 0xC0) == 0x80 &&
        ((unsigned char)s[3] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c0 & 0x07) << 18) |
                      (((uint32_t)(unsigned char)s[1] & 0x3F) << 12) |
                      (((uint32_t)(unsigned char)s[2] & 0x3F) << 6) |
                      ((uint32_t)(unsigned char)s[3] & 0x3F);
        if (cp >= 0x10000 && cp <= 0x10FFFF) {
            *adv = 4;
            return cp;
        }
        return 0xFFFD;
    }
    return 0xFFFD;
}

static void utf8_append_cp(Buf *b, uint32_t cp)
{
    char tmp[4];
    if (cp < 0x80) {
        buf_appendc(b, (char)cp);
    } else if (cp < 0x800) {
        tmp[0] = (char)(0xC0 | (cp >> 6));
        tmp[1] = (char)(0x80 | (cp & 0x3F));
        buf_appendn(b, tmp, 2);
    } else if (cp < 0x10000) {
        tmp[0] = (char)(0xE0 | (cp >> 12));
        tmp[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[2] = (char)(0x80 | (cp & 0x3F));
        buf_appendn(b, tmp, 3);
    } else if (cp <= 0x10FFFF) {
        tmp[0] = (char)(0xF0 | (cp >> 18));
        tmp[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        tmp[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[3] = (char)(0x80 | (cp & 0x3F));
        buf_appendn(b, tmp, 4);
    }
}

/* Return non-zero when a Unicode codepoint is a letter or digit (locale-independent).
 * Used to tell pure punctuation / pure emoji headings apart from text-bearing headings. */
static int unicode_is_alnum(uint32_t cp)
{
    static const struct { uint32_t lo, hi; } ranges[] = {
        {0x00AA, 0x00AA}, {0x00B5, 0x00B5}, {0x00BA, 0x00BA},
        {0x00C0, 0x00D6}, {0x00D8, 0x00F6}, {0x00F8, 0x02FF},
        {0x0370, 0x037D}, {0x037F, 0x0386}, {0x0388, 0x038A},
        {0x038C, 0x038C}, {0x038E, 0x03A1}, {0x03A3, 0x052F},
        {0x0531, 0x0556}, {0x0560, 0x0588}, {0x05D0, 0x05EA}, {0x05EF, 0x05F2},
        {0x0620, 0x064A}, {0x0660, 0x0669}, {0x066E, 0x066F}, {0x0671, 0x06D3},
        {0x06D5, 0x06D5}, {0x06E5, 0x06E6}, {0x06EE, 0x06FC}, {0x06FF, 0x06FF},
        {0x0710, 0x0710}, {0x0712, 0x072F}, {0x074D, 0x07A5}, {0x07B1, 0x07B1},
        {0x07CA, 0x07EA}, {0x07F4, 0x07F5}, {0x07FA, 0x07FA}, {0x0800, 0x0815},
        {0x081A, 0x081A}, {0x0824, 0x0824}, {0x0828, 0x0828}, {0x0840, 0x0858},
        {0x0860, 0x086A}, {0x08A0, 0x08B4}, {0x08B6, 0x08BD}, {0x08D3, 0x08E1},
        {0x08F0, 0x08F0},
        {0x0904, 0x0939}, {0x093D, 0x093D}, {0x0950, 0x0950}, {0x0958, 0x0961},
        {0x0966, 0x096F}, {0x0971, 0x0980}, {0x0985, 0x098C}, {0x098F, 0x0990},
        {0x0993, 0x09A8}, {0x09AA, 0x09B0}, {0x09B2, 0x09B2}, {0x09B6, 0x09B9},
        {0x09BD, 0x09BD}, {0x09CE, 0x09CE}, {0x09DC, 0x09DD}, {0x09DF, 0x09E1},
        {0x09E6, 0x09F1}, {0x09F4, 0x09F4},
        {0x0A05, 0x0A0A}, {0x0A0F, 0x0A10}, {0x0A13, 0x0A28}, {0x0A2A, 0x0A30},
        {0x0A32, 0x0A33}, {0x0A35, 0x0A36}, {0x0A38, 0x0A39}, {0x0A59, 0x0A5C},
        {0x0A5E, 0x0A5E}, {0x0A66, 0x0A6F}, {0x0A72, 0x0A74},
        {0x0A85, 0x0A8D}, {0x0A8F, 0x0A91}, {0x0A93, 0x0AA8}, {0x0AAA, 0x0AB0},
        {0x0AB2, 0x0AB3}, {0x0AB5, 0x0AB9}, {0x0ABD, 0x0ABD}, {0x0AD0, 0x0AD0},
        {0x0AE0, 0x0AE0}, {0x0AE6, 0x0AEF}, {0x0AF9, 0x0AF9},
        {0x0B05, 0x0B0C}, {0x0B0F, 0x0B10}, {0x0B13, 0x0B28}, {0x0B2A, 0x0B30},
        {0x0B32, 0x0B33}, {0x0B35, 0x0B39}, {0x0B3D, 0x0B3D}, {0x0B5C, 0x0B5D},
        {0x0B5F, 0x0B61}, {0x0B66, 0x0B6F}, {0x0B71, 0x0B71}, {0x0B83, 0x0B83},
        {0x0B85, 0x0B8A}, {0x0B8E, 0x0B90}, {0x0B92, 0x0B95}, {0x0B99, 0x0B9A},
        {0x0B9C, 0x0B9C}, {0x0B9E, 0x0B9F}, {0x0BA3, 0x0BA4}, {0x0BA8, 0x0BAA},
        {0x0BAE, 0x0BB9}, {0x0BD0, 0x0BD0}, {0x0BE6, 0x0BF2},
        {0x0C05, 0x0C0C}, {0x0C0E, 0x0C10}, {0x0C12, 0x0C28}, {0x0C2A, 0x0C39},
        {0x0C3D, 0x0C3D}, {0x0C58, 0x0C5A}, {0x0C60, 0x0C61}, {0x0C66, 0x0C6F},
        {0x0C80, 0x0C80}, {0x0C85, 0x0C8C}, {0x0C8E, 0x0C90}, {0x0C92, 0x0CA8},
        {0x0CAA, 0x0CB3}, {0x0CB5, 0x0CB9}, {0x0CBD, 0x0CBD}, {0x0CDE, 0x0CDE},
        {0x0CE0, 0x0CE1}, {0x0CE6, 0x0CEF}, {0x0CF1, 0x0CF2},
        {0x0D05, 0x0D0C}, {0x0D0E, 0x0D10}, {0x0D12, 0x0D3A}, {0x0D3D, 0x0D3D},
        {0x0D4E, 0x0D4E}, {0x0D54, 0x0D56}, {0x0D58, 0x0D5E}, {0x0D60, 0x0D61},
        {0x0D66, 0x0D78}, {0x0D7A, 0x0D7F}, {0x0D85, 0x0D96}, {0x0D9A, 0x0DB1},
        {0x0DB3, 0x0DBB}, {0x0DBD, 0x0DBD}, {0x0DC0, 0x0DC6}, {0x0DE6, 0x0DEF},
        {0x0E01, 0x0E30}, {0x0E32, 0x0E32}, {0x0E40, 0x0E46}, {0x0E50, 0x0E59},
        {0x0E81, 0x0E82}, {0x0E84, 0x0E84}, {0x0E86, 0x0E8A}, {0x0E8C, 0x0EA3},
        {0x0EA5, 0x0EA5}, {0x0EA7, 0x0EB0}, {0x0EB2, 0x0EB2}, {0x0EBD, 0x0EBD},
        {0x0EC0, 0x0EC4}, {0x0EC6, 0x0EC6}, {0x0ED0, 0x0ED9}, {0x0EDC, 0x0EDF},
        {0x0F00, 0x0F00}, {0x0F20, 0x0F33}, {0x0F40, 0x0F47}, {0x0F49, 0x0F6C},
        {0x0F88, 0x0F8C}, {0x1000, 0x102A}, {0x103F, 0x1049}, {0x1050, 0x1055},
        {0x105A, 0x105D}, {0x1061, 0x1061}, {0x1065, 0x1066}, {0x106E, 0x1070},
        {0x1075, 0x1081}, {0x108E, 0x108E}, {0x1090, 0x1099}, {0x10A0, 0x10C5},
        {0x10C7, 0x10C7}, {0x10CD, 0x10CD}, {0x10D0, 0x10FA}, {0x10FD, 0x1248},
        {0x124A, 0x124D}, {0x1250, 0x1256}, {0x1258, 0x1258}, {0x125A, 0x125D},
        {0x1260, 0x1288}, {0x128A, 0x128D}, {0x1290, 0x12B0}, {0x12B2, 0x12B5},
        {0x12B8, 0x12BE}, {0x12C0, 0x12C0}, {0x12C2, 0x12C5}, {0x12C8, 0x12D6},
        {0x12D8, 0x1310}, {0x1312, 0x1315}, {0x1318, 0x135A}, {0x1380, 0x138F},
        {0x13A0, 0x13F5}, {0x13F8, 0x13FD}, {0x1401, 0x166C}, {0x166F, 0x167F},
        {0x1681, 0x169A}, {0x16A0, 0x16EA}, {0x16EE, 0x16F8}, {0x1700, 0x170C},
        {0x170E, 0x1711}, {0x1720, 0x1731}, {0x1740, 0x1751}, {0x1760, 0x176C},
        {0x176E, 0x1770}, {0x1780, 0x17B3}, {0x17D7, 0x17D7}, {0x17DC, 0x17DC},
        {0x17E0, 0x17E9}, {0x1810, 0x1819}, {0x1820, 0x1878}, {0x1880, 0x1884},
        {0x1887, 0x18A8}, {0x18AA, 0x18AA}, {0x18B0, 0x18F5}, {0x1900, 0x191E},
        {0x1950, 0x196D}, {0x1970, 0x1974}, {0x1980, 0x19AB}, {0x19B0, 0x19C9},
        {0x19D0, 0x19DA}, {0x1A00, 0x1A16}, {0x1A20, 0x1A54}, {0x1A80, 0x1A89},
        {0x1A90, 0x1A99}, {0x1B05, 0x1B33}, {0x1B45, 0x1B4B}, {0x1B50, 0x1B59},
        {0x1B83, 0x1BA0}, {0x1BAE, 0x1BB9}, {0x1BC0, 0x1BE5}, {0x1C00, 0x1C23},
        {0x1C40, 0x1C49}, {0x1C4D, 0x1C7D}, {0x1C80, 0x1C88}, {0x1C90, 0x1CBA},
        {0x1CBD, 0x1CBF}, {0x1CEB, 0x1CEB},
        {0x1D00, 0x1DBF}, {0x1E00, 0x1F15}, {0x1F18, 0x1F1D}, {0x1F20, 0x1F45},
        {0x1F48, 0x1F4D}, {0x1F50, 0x1F57}, {0x1F59, 0x1F59}, {0x1F5B, 0x1F5B},
        {0x1F5D, 0x1F5D}, {0x1F5F, 0x1F7D}, {0x1F80, 0x1FB4}, {0x1FB6, 0x1FBC},
        {0x1FBE, 0x1FBE}, {0x1FC2, 0x1FC4}, {0x1FC6, 0x1FCC}, {0x1FD0, 0x1FD3},
        {0x1FD6, 0x1FDB}, {0x1FE0, 0x1FEC}, {0x1FF2, 0x1FF4}, {0x1FF6, 0x1FFC},
        {0x2071, 0x2071}, {0x207F, 0x207F}, {0x2102, 0x2102}, {0x2107, 0x2107},
        {0x210A, 0x2113}, {0x2115, 0x2115}, {0x2119, 0x211D}, {0x2124, 0x2124},
        {0x2126, 0x2126}, {0x2128, 0x2128}, {0x212A, 0x212D}, {0x212F, 0x2139},
        {0x213C, 0x213F}, {0x2145, 0x2149}, {0x214E, 0x214E}, {0x2180, 0x2188},
        {0x2C00, 0x2CE4}, {0x2CEB, 0x2CEE}, {0x2CF2, 0x2CF3}, {0x2D00, 0x2D25},
        {0x2D27, 0x2D27}, {0x2D2D, 0x2D2D}, {0x2D30, 0x2D67}, {0x2D6F, 0x2D6F},
        {0x2D80, 0x2D96}, {0x2DA0, 0x2DA6}, {0x2DA8, 0x2DAE}, {0x2DB0, 0x2DB6},
        {0x2DB8, 0x2DBE}, {0x2DC0, 0x2DC6}, {0x2DC8, 0x2DCE}, {0x2DD0, 0x2DD6},
        {0x2DD8, 0x2DDE}, {0x3005, 0x3005}, {0x3007, 0x3007}, {0x3031, 0x3035},
        {0x3038, 0x303C}, {0x3041, 0x3096}, {0x309D, 0x309F}, {0x30A1, 0x30FA},
        {0x30FC, 0x30FF}, {0x3105, 0x312F}, {0x3131, 0x318E}, {0x31A0, 0x31BA},
        {0x31F0, 0x31FF}, {0x3400, 0x4DBF}, {0x4E00, 0x9FFF}, {0xA000, 0xA48C},
        {0xA4D0, 0xA4FD}, {0xA500, 0xA60C}, {0xA610, 0xA62B}, {0xA640, 0xA66E},
        {0xA67F, 0xA69D}, {0xA6A0, 0xA6E5}, {0xA717, 0xA71F}, {0xA722, 0xA788},
        {0xA78B, 0xA7BF}, {0xA7D0, 0xA7D1}, {0xA7D3, 0xA7D3}, {0xA7D5, 0xA7D9},
        {0xA7F5, 0xA7F9}, {0xA840, 0xA873}, {0xA882, 0xA8B3}, {0xA8D0, 0xA8D9},
        {0xA900, 0xA925}, {0xA930, 0xA946}, {0xA960, 0xA97C}, {0xA984, 0xA9B2},
        {0xA9CF, 0xA9CF}, {0xA9D0, 0xA9D9}, {0xA9E0, 0xA9E4}, {0xA9E6, 0xA9FE},
        {0xAA00, 0xAA28}, {0xAA40, 0xAA42}, {0xAA44, 0xAA4B}, {0xAA50, 0xAA59},
        {0xAA60, 0xAA76}, {0xAA7A, 0xAA7A}, {0xAA80, 0xAAAF}, {0xAADB, 0xAADC},
        {0xAADE, 0xAADF}, {0xAB01, 0xAB06}, {0xAB09, 0xAB0E}, {0xAB11, 0xAB16},
        {0xAB20, 0xAB26}, {0xAB28, 0xAB2E}, {0xAB30, 0xAB5A}, {0xAB5C, 0xAB69},
        {0xAB70, 0xABE2}, {0xABF0, 0xABF9}, {0xAC00, 0xD7A3}, {0xD7B0, 0xD7C6},
        {0xD7CB, 0xD7FB}, {0xF900, 0xFA6D}, {0xFA70, 0xFAD9}, {0xFB00, 0xFB06},
        {0xFB13, 0xFB17}, {0xFF10, 0xFF19}, {0xFF21, 0xFF3A}, {0xFF41, 0xFF5A},
        {0xFF66, 0xFF6F}, {0xFF71, 0xFF9D}, {0x10400, 0x1049D}, {0x104B0, 0x104D3},
        {0x104D8, 0x104FB}, {0x10500, 0x10527}, {0x10530, 0x10563}, {0x10600, 0x10736},
        {0x10740, 0x10755}, {0x10760, 0x10767}, {0x10780, 0x10785}, {0x10787, 0x107B0},
        {0x107B2, 0x107BA}, {0x10800, 0x10805}, {0x10808, 0x10808}, {0x1080A, 0x10835},
        {0x10837, 0x10838}, {0x1083C, 0x1083C}, {0x1083F, 0x10855}, {0x10860, 0x10876},
        {0x10880, 0x1089E}, {0x108E0, 0x108F2}, {0x108F4, 0x108F5}, {0x10900, 0x10915},
        {0x10920, 0x10939}, {0x10980, 0x1099F}, {0x10C00, 0x10C48}, {0x10C80, 0x10CB2},
        {0x10CC0, 0x10CF2}, {0x10D00, 0x10D23}, {0x10D30, 0x10D39}, {0x10E80, 0x10EA9},
        {0x10EB0, 0x10EB1}, {0x10F00, 0x10F1C}, {0x10F27, 0x10F27}, {0x10F30, 0x10F45},
        {0x10F70, 0x10F81}, {0x10FB0, 0x10FC4}, {0x10FE0, 0x10FF6}, {0x11003, 0x11037},
        {0x11071, 0x11072}, {0x11075, 0x11075}, {0x11083, 0x110AF}, {0x110D0, 0x110E8},
        {0x11103, 0x11126}, {0x11144, 0x11144}, {0x11150, 0x11172}, {0x11176, 0x11176},
        {0x11183, 0x111B2}, {0x111C1, 0x111C4}, {0x111DA, 0x111DA}, {0x11200, 0x11211},
        {0x11213, 0x1122B}, {0x11280, 0x11286}, {0x11288, 0x11288}, {0x1128A, 0x1128D},
        {0x1128F, 0x1129D}, {0x1129F, 0x112A8}, {0x112B0, 0x112DE}, {0x112F2, 0x112F2},
        {0x112F4, 0x112F9}, {0x11305, 0x1130C}, {0x1130F, 0x11310}, {0x11313, 0x11328},
        {0x1132A, 0x11330}, {0x11332, 0x11333}, {0x11335, 0x11339}, {0x1133D, 0x1133D},
        {0x11350, 0x11350}, {0x1135D, 0x11361}, {0x11400, 0x11434}, {0x11447, 0x1144A},
        {0x1145F, 0x11461}, {0x11480, 0x114AF}, {0x114C4, 0x114C5}, {0x114C7, 0x114C7},
        {0x11580, 0x115AE}, {0x115D8, 0x115DB}, {0x11600, 0x1162F}, {0x11644, 0x11644},
        {0x11680, 0x116AA}, {0x11700, 0x1171A}, {0x11800, 0x1182B}, {0x118A0, 0x118DF},
        {0x118FF, 0x11906}, {0x11909, 0x11909}, {0x1190C, 0x11913}, {0x11915, 0x11916},
        {0x11918, 0x1192F}, {0x119A0, 0x119A7}, {0x119AA, 0x119D0}, {0x11A00, 0x11A00},
        {0x11A0B, 0x11A32}, {0x11A3A, 0x11A3A}, {0x11A50, 0x11A50}, {0x11A5C, 0x11A89},
        {0x11A9D, 0x11A9D}, {0x11AC0, 0x11AF8}, {0x11C00, 0x11C08}, {0x11C0A, 0x11C2E},
        {0x11C40, 0x11C40}, {0x11C72, 0x11C8F}, {0x11D00, 0x11D06}, {0x11D08, 0x11D09},
        {0x11D0B, 0x11D30}, {0x11D46, 0x11D46}, {0x11D60, 0x11D65}, {0x11D67, 0x11D68},
        {0x11D6A, 0x11D89}, {0x11D98, 0x11D98}, {0x11EE0, 0x11EF2}, {0x11FB0, 0x11FB0},
        {0x12000, 0x12399}, {0x12400, 0x1246E}, {0x12480, 0x12543}, {0x13000, 0x1342F},
        {0x14400, 0x14646}, {0x16800, 0x16A38}, {0x16A40, 0x16A5E}, {0x16A70, 0x16ABE},
        {0x16AD0, 0x16AED}, {0x16B00, 0x16B2F}, {0x16B40, 0x16B43}, {0x16B63, 0x16B77},
        {0x16B7D, 0x16B8F}, {0x16E40, 0x16E7F}, {0x16F00, 0x16F4A}, {0x16F50, 0x16F50},
        {0x17000, 0x187F7}, {0x18800, 0x18CD5}, {0x1B000, 0x1B11E}, {0x1B150, 0x1B152},
        {0x1B164, 0x1B167}, {0x1B170, 0x1B2FB}, {0x1BC00, 0x1BC6A}, {0x1BC70, 0x1BC7C},
        {0x1BC80, 0x1BC88}, {0x1BC90, 0x1BC99}, {0x1D400, 0x1D454}, {0x1D456, 0x1D49C},
        {0x1D49E, 0x1D49F}, {0x1D4A2, 0x1D4A2}, {0x1D4A5, 0x1D4A6}, {0x1D4A9, 0x1D4AC},
        {0x1D4AE, 0x1D4B9}, {0x1D4BB, 0x1D4BB}, {0x1D4BD, 0x1D4C3}, {0x1D4C5, 0x1D505},
        {0x1D507, 0x1D50A}, {0x1D50D, 0x1D514}, {0x1D516, 0x1D51C}, {0x1D51E, 0x1D539},
        {0x1D53B, 0x1D53E}, {0x1D540, 0x1D544}, {0x1D546, 0x1D546}, {0x1D54A, 0x1D550},
        {0x1D552, 0x1D6A5}, {0x1D6A8, 0x1D6C0}, {0x1D6C2, 0x1D6DA}, {0x1D6DC, 0x1D6FA},
        {0x1D6FC, 0x1D714}, {0x1D716, 0x1D734}, {0x1D736, 0x1D74E}, {0x1D750, 0x1D76E},
        {0x1D770, 0x1D788}, {0x1D78A, 0x1D7A8}, {0x1D7AA, 0x1D7C2}, {0x1D7C4, 0x1D7CB},
        {0x1D7CE, 0x1D7FF}, {0x1E100, 0x1E12C}, {0x1E137, 0x1E13D}, {0x1E14E, 0x1E14F},
        {0x1E290, 0x1E2AD}, {0x1E2C0, 0x1E2EB}, {0x1E2F0, 0x1E2F9}, {0x1E7E0, 0x1E7E6},
        {0x1E7E8, 0x1E7EB}, {0x1E7ED, 0x1E7EE}, {0x1E7F0, 0x1E7FE}, {0x1E800, 0x1E8C4},
        {0x1E900, 0x1E94A}, {0x1E950, 0x1E959}, {0x1EE00, 0x1EE03}, {0x1EE05, 0x1EE1F},
        {0x1EE21, 0x1EE22}, {0x1EE24, 0x1EE24}, {0x1EE27, 0x1EE27}, {0x1EE29, 0x1EE32},
        {0x1EE34, 0x1EE37}, {0x1EE39, 0x1EE39}, {0x1EE3B, 0x1EE3B}, {0x1EE42, 0x1EE42},
        {0x1EE47, 0x1EE47}, {0x1EE49, 0x1EE49}, {0x1EE4B, 0x1EE4B}, {0x1EE4D, 0x1EE4F},
        {0x1EE51, 0x1EE52}, {0x1EE54, 0x1EE54}, {0x1EE57, 0x1EE57}, {0x1EE59, 0x1EE59},
        {0x1EE5B, 0x1EE5B}, {0x1EE5D, 0x1EE5D}, {0x1EE5F, 0x1EE5F}, {0x1EE61, 0x1EE62},
        {0x1EE64, 0x1EE64}, {0x1EE67, 0x1EE6A}, {0x1EE6C, 0x1EE70}, {0x1EE72, 0x1EE74},
        {0x1EE76, 0x1EE77}, {0x1EE79, 0x1EE7C}, {0x1EE7E, 0x1EE7E}, {0x1EE80, 0x1EE89},
        {0x1EE8B, 0x1EE9B}, {0x1EEA1, 0x1EEA3}, {0x1EEA5, 0x1EEA9}, {0x1EEAB, 0x1EEBB},
        {0x1EEC0, 0x1EEC0}, {0x1EEF0, 0x1EEF1}, {0x1F130, 0x1F149}, {0x1F150, 0x1F169},
        {0x1F170, 0x1F189}, {0x1FBF0, 0x1FBF9}, {0x20000, 0x2FA1F}, {0x30000, 0x3134A},
    };
    if (cp < 0x80)
        return isalnum((unsigned char)cp) != 0;
    for (size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
        if (cp < ranges[i].lo)
            return 0;
        if (cp <= ranges[i].hi)
            return 1;
    }
    return 0;
}

/* Read an &...; entity into a codepoint and return bytes consumed, or -1 if unsupported. */
static long read_entity_cp(const char *s, size_t n, uint32_t *cp_out)
{
    if (n < 3 || s[0] != '&')
        return -1;
    if (s[1] == '#') {
        size_t i = 2;
        int base = 10;
        uint32_t val = 0;
        if (i < n && (s[i] == 'x' || s[i] == 'X')) {
            base = 16;
            i++;
        }
        size_t digits = 0;
        while (i < n && s[i] != ';' && digits < 8) {
            int d = -1;
            unsigned char c = (unsigned char)s[i];
            if (c >= '0' && c <= '9')
                d = c - '0';
            else if (base == 16 && c >= 'a' && c <= 'f')
                d = c - 'a' + 10;
            else if (base == 16 && c >= 'A' && c <= 'F')
                d = c - 'A' + 10;
            if (d < 0 || d >= base)
                return -1;
            val = val * (uint32_t)base + (uint32_t)d;
            i++;
            digits++;
        }
        if (digits == 0 || i >= n || s[i] != ';' || val == 0 || val > 0x10FFFF)
            return -1;
        *cp_out = val;
        return (long)(i + 1);
    }
    struct { const char *ent; uint32_t cp; } map[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'},
        {"&apos;", '\''}, {"&#x27;", '\''}, {"&#39;", '\''}, {"&nbsp;", ' '},
    };
    for (size_t k = 0; k < sizeof(map) / sizeof(map[0]); k++) {
        size_t el = strlen(map[k].ent);
        if (n >= el && memcmp(s, map[k].ent, el) == 0) {
            *cp_out = map[k].cp;
            return (long)el;
        }
    }
    return -1;
}

/* Build slug from heading inner HTML: keep ASCII alphanumerics (lowercased) and non-ASCII
 * characters; map whitespace/hyphen/underscore to '-'; drop other ASCII punctuation.
 * Fall back to "section" when the heading has no letter/digit (pure punctuation/emoji/empty). */
static void make_slug(const char *inner, size_t n, Buf *out)
{
    int prev_dash = 1;
    int has_word = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)inner[i];
        if (c == '<') { /* skip inline tags */
            while (i < n && inner[i] != '>')
                i++;
            continue;
        }
        uint32_t cp = 0;
        size_t adv = 1;
        int is_entity = 0;
        if (c == '&') {
            long used = read_entity_cp(inner + i, n - i, &cp);
            if (used > 0) {
                adv = (size_t)used;
                is_entity = 1;
            }
        }
        if (is_entity) {
            i += adv - 1;
            c = (unsigned char)(cp < 0x80 ? cp : 0);
            if (cp >= 0x80) {
                if (unicode_is_alnum(cp))
                    has_word = 1;
                utf8_append_cp(out, cp);
                prev_dash = 0;
                continue;
            }
        } else if (c >= 0x80) {
            size_t uadv = 1;
            cp = utf8_decode(inner + i, n - i, &uadv);
            if (unicode_is_alnum(cp))
                has_word = 1;
            if (cp != 0xFFFD)
                buf_appendn(out, inner + i, uadv);
            i += uadv - 1;
            prev_dash = 0;
            continue;
        }
        if (isalnum(c)) {
            has_word = 1;
            buf_appendc(out, (char)tolower(c));
            prev_dash = 0;
        } else if (c == ' ' || c == '\t' || c == '\n' || c == '-' || c == '_') {
            if (!prev_dash) {
                buf_appendc(out, '-');
                prev_dash = 1;
            }
        }
        /* ignore other punctuation */
    }
    while (out->len > 0 && out->data[out->len - 1] == '-') {
        out->data[--out->len] = '\0';
    }
    if (!has_word || out->len == 0) {
        out->len = 0;
        if (out->data)
            out->data[0] = '\0';
        buf_appends(out, "section");
    }
}

/* Extract plain text of heading inner HTML (tags removed, entities kept) for TOC labels */
static char *strip_tags(const char *s, size_t n)
{
    Buf b = {0};
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '<') {
            while (i < n && s[i] != '>')
                i++;
            continue;
        }
        buf_appendc(&b, s[i]);
    }
    return buf_take(&b);
}

/* Find closing '>' of a tag, skipping quoted '>' characters; returns (size_t)-1 if absent */
static size_t find_tag_end(const char *s, size_t from, size_t len)
{
    char quote = 0;
    for (size_t i = from; i < len; i++) {
        char c = s[i];
        if (quote) {
            if (c == quote)
                quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '>') {
            return i;
        }
    }
    return (size_t)-1;
}

/* Extract attribute `name` value within tag range [from, end) (malloc); NULL if absent. */
static char *extract_tag_attr(const char *s, size_t from, size_t end, const char *name)
{
    size_t nlen = strlen(name);
    size_t i = from;
    while (i < end) {
        while (i < end && (isspace((unsigned char)s[i]) || s[i] == '/'))
            i++;
        if (i >= end)
            break;
        size_t ns = i;
        while (i < end && !isspace((unsigned char)s[i]) && s[i] != '=' && s[i] != '/')
            i++;
        size_t nl = i - ns;
        while (i < end && isspace((unsigned char)s[i]))
            i++;
        int has_val = (i < end && s[i] == '=');
        char *val = NULL;
        if (has_val) {
            i++;
            while (i < end && isspace((unsigned char)s[i]))
                i++;
            size_t vs = i;
            if (i < end && (s[i] == '"' || s[i] == '\'')) {
                char q = s[i++];
                vs = i;
                while (i < end && s[i] != q)
                    i++;
                val = strndup(s + vs, i - vs);
                if (i < end)
                    i++;
            } else {
                vs = i;
                while (i < end && !isspace((unsigned char)s[i]))
                    i++;
                val = strndup(s + vs, i - vs);
            }
        }
        if (nl == nlen && strncasecmp(s + ns, name, nlen) == 0) {
            if (!val)
                val = strdup("");
            return val;
        }
        free(val);
    }
    return NULL;
}

/* Open-addressing hash set for heading ids with next-suffix tracking so deduplicating
 * 2000 identical titles stays O(n) instead of O(n^2)/O(n^3). */
typedef struct {
    char *key;
    int next_k;
} SlugSlot;

typedef struct {
    SlugSlot *slots;
    size_t cap;
    size_t used;
} SlugSet;

static unsigned long slug_hash(const char *s)
{
    unsigned long h = 1469598103934665603UL;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= (unsigned long)*p;
        h *= 1099511628211UL;
    }
    return h;
}

static int slugset_rehash(SlugSet *s, size_t new_cap)
{
    SlugSlot *ns = (SlugSlot *)calloc(new_cap, sizeof(*ns));
    if (!ns)
        return -1;
    if (s->slots) {
        for (size_t i = 0; i < s->cap; i++) {
            if (s->slots[i].key) {
                size_t idx = (size_t)slug_hash(s->slots[i].key) & (new_cap - 1);
                while (ns[idx].key)
                    idx = (idx + 1) & (new_cap - 1);
                ns[idx] = s->slots[i];
            }
        }
        free(s->slots);
    }
    s->slots = ns;
    s->cap = new_cap;
    return 0;
}

static SlugSlot *slugset_find_slot(SlugSet *s, const char *key, int *found)
{
    *found = 0;
    if (!s->slots || s->cap == 0)
        return NULL;
    size_t idx = (size_t)slug_hash(key) & (s->cap - 1);
    while (s->slots[idx].key) {
        if (strcmp(s->slots[idx].key, key) == 0) {
            *found = 1;
            return &s->slots[idx];
        }
        idx = (idx + 1) & (s->cap - 1);
    }
    return &s->slots[idx];
}

static int slugset_has(SlugSet *s, const char *key)
{
    int found = 0;
    slugset_find_slot(s, key, &found);
    return found;
}

static int slugset_insert(SlugSet *s, const char *key)
{
    if (!s->slots || (s->used + 1) * 2 >= s->cap) {
        size_t nc = s->cap ? s->cap * 2 : 512;
        if (slugset_rehash(s, nc) != 0)
            return -1;
    }
    int found = 0;
    SlugSlot *sl = slugset_find_slot(s, key, &found);
    if (!sl)
        return -1;
    if (found)
        return 0;
    char *copy = strdup(key);
    if (!copy)
        return -1;
    sl->key = copy;
    sl->next_k = 2;
    s->used++;
    return 0;
}

static void slugset_free(SlugSet *s)
{
    if (!s->slots)
        return;
    for (size_t i = 0; i < s->cap; i++)
        free(s->slots[i].key);
    free(s->slots);
    s->slots = NULL;
    s->cap = s->used = 0;
}

static void slugset_alloc_candidate(SlugSet *s, const char *base, Buf *cand)
{
    cand->len = 0;
    if (cand->data)
        cand->data[0] = '\0';

    int found = 0;
    SlugSlot *slot = slugset_find_slot(s, base, &found);
    if (!found) {
        buf_appends(cand, base);
        slugset_insert(s, base);
        return;
    }
    int start_k = slot ? slot->next_k : 2;
    int k = start_k;
    char suffix[32];
    for (;;) {
        cand->len = 0;
        if (cand->data)
            cand->data[0] = '\0';
        snprintf(suffix, sizeof(suffix), "-%d", k);
        buf_appends(cand, base);
        buf_appends(cand, suffix);
        if (cand->oom || !slugset_has(s, cand->data))
            break;
        k++;
    }
    if (!cand->oom) {
        slugset_insert(s, cand->data);
        int bf = 0;
        SlugSlot *bs = slugset_find_slot(s, base, &bf);
        if (bf && bs)
            bs->next_k = k + 1;
    }
}

/* First pass: insert id on h1..h6 (keep existing id attributes unchanged) and collect TOC entries */
static char *add_heading_ids(const char *html, size_t len, TocList *toc)
{
    Buf out = {0};
    SlugSet used_ids = {0};
    size_t i = 0;
    while (i < len) {
        if (html[i] == '<' && i + 3 < len && (html[i + 1] == 'h' || html[i + 1] == 'H') &&
            html[i + 2] >= '1' && html[i + 2] <= '6' &&
            (html[i + 3] == '>' || isspace((unsigned char)html[i + 3]))) {
            int level = html[i + 2] - '0';
            size_t open_end = find_tag_end(html, i + 3, len);
            if (open_end != (size_t)-1) {
                char close[8];
                snprintf(close, sizeof(close), "</h%d>", level);
                size_t cl = strlen(close);
                size_t close_pos = (size_t)-1;
                for (size_t j = open_end + 1; j + cl <= len; j++) {
                    if (strncasecmp(html + j, close, cl) == 0) {
                        close_pos = j;
                        break;
                    }
                }
                if (close_pos != (size_t)-1) {
                    size_t inner_start = open_end + 1;
                    size_t inner_len = close_pos - inner_start;
                    char *exist_id = extract_tag_attr(html, i + 3, open_end, "id");
                    char *text = strip_tags(html + inner_start, inner_len);
                    if (exist_id) {
                        /* Existing id: emit opening tag unchanged without adding another id */
                        buf_appendn(&out, html + i, open_end + 1 - i);
                        if (exist_id[0] != '\0') {
                            slugset_insert(&used_ids, exist_id);
                            toc_push(toc, level, exist_id, text ? text : "");
                        }
                        free(exist_id);
                    } else {
                        Buf slug = {0};
                        Buf cand = {0};
                        make_slug(html + inner_start, inner_len, &slug);
                        const char *base = slug.data ? slug.data : "section";
                        slugset_alloc_candidate(&used_ids, base, &cand);
                        const char *final_slug = cand.data ? cand.data : "section";
                        toc_push(toc, level, final_slug, text ? text : "");
                        buf_appendn(&out, html + i, 3); /* "<hN" */
                        buf_appends(&out, " id=\"");
                        buf_appends(&out, final_slug);
                        buf_appendc(&out, '"');
                        buf_appendn(&out, html + i + 3, open_end - (i + 3));
                        buf_appendc(&out, '>');
                        free(slug.data);
                        free(cand.data);
                    }
                    free(text);
                    buf_appendn(&out, html + inner_start, inner_len);
                    buf_appendn(&out, html + close_pos, cl);
                    i = close_pos + cl;
                    continue;
                }
            }
        }
        buf_appendc(&out, html[i]);
        i++;
    }
    slugset_free(&used_ids);
    return buf_take(&out);
}

static char *build_toc_html(TocList *toc, int toc_depth)
{
    Buf b = {0};
    if (toc_depth < 1 || toc_depth > 6)
        toc_depth = 2;
    int cur = 1;
    size_t emitted = 0;
    buf_appends(&b, "<nav class=\"toc\">\n<ul>\n");
    for (size_t i = 0; i < toc->len; i++) {
        int lv = toc->items[i].level;
        if (lv < 1 || lv > toc_depth)
            continue;
        if (lv > cur) {
            while (cur < lv) {
                buf_appends(&b, "<ul>\n");
                cur++;
            }
        } else if (lv < cur) {
            while (cur > lv) {
                buf_appends(&b, "</li>\n</ul>\n");
                cur--;
            }
            /* close previous sibling item */
            buf_appends(&b, "</li>\n");
        } else if (emitted > 0) {
            buf_appends(&b, "</li>\n");
        }
        emitted++;
        buf_appends(&b, "<li><a href=\"#");
        buf_appends(&b, toc->items[i].slug ? toc->items[i].slug : "");
        buf_appends(&b, "\">");
        buf_appends(&b, toc->items[i].text ? toc->items[i].text : "");
        buf_appends(&b, "</a>");
    }
    if (emitted == 0) {
        free(b.data);
        return NULL;
    }
    while (cur > 1) {
        buf_appends(&b, "</li>\n</ul>\n");
        cur--;
    }
    buf_appends(&b, "</li>\n</ul>\n</nav>\n");
    return buf_take(&b);
}

/* Replace standalone `<p>[TOC]</p>` with TOC html */
static char *replace_toc_placeholder(const char *html, const char *toc_html)
{
    if (!toc_html)
        return strdup(html);
    Buf out = {0};
    const char *p = html;
    const char *needles[] = {"<p>[TOC]</p>", "<p>[toc]</p>"};
    while (*p) {
        const char *best = NULL;
        size_t best_len = 0;
        for (int k = 0; k < 2; k++) {
            const char *hit = strstr(p, needles[k]);
            if (hit && (!best || hit < best)) {
                best = hit;
                best_len = strlen(needles[k]);
            }
        }
        if (!best) {
            buf_appends(&out, p);
            break;
        }
        buf_appendn(&out, p, (size_t)(best - p));
        buf_appends(&out, toc_html);
        p = best + best_len;
    }
    return buf_take(&out);
}

/* Neutralize unsafe javascript: links */
static int ci_prefix(const char *p, const char *lit)
{
    for (; *lit; lit++, p++) {
        if (tolower((unsigned char)*p) != *lit)
            return 0;
    }
    return 1;
}

static char *sanitize_javascript(const char *html)
{
    static const char *attrs[] = {"href=\"", "src=\"", "href='", "src='"};
    Buf out = {0};
    const char *p = html;
    while (*p) {
        for (size_t k = 0; k < sizeof(attrs) / sizeof(attrs[0]); k++) {
            size_t al = strlen(attrs[k]);
            if (strncmp(p, attrs[k], al) == 0) {
                buf_appendn(&out, p, al);
                p += al;
                if (ci_prefix(p, "javascript:")) {
                    buf_appends(&out, "javascript&#58;");
                    p += strlen("javascript:");
                }
                break;
            }
        }
        buf_appendc(&out, *p);
        p++;
    }
    return buf_take(&out);
}

/* ------------------------------------------------------------------------- */
/* Lightweight code highlighting and language labels                           */
/* ------------------------------------------------------------------------- */

#define HL_KW_ICASE    0x1u  /* Case-insensitive keywords (SQL, etc.) */
#define HL_BACKTICK    0x2u  /* Backtick code spans highlighted as strings (markdown, etc.) */
#define HL_DIFF_LINES  0x4u  /* Color whole lines by leading +/- / @@ (diff/patch) */

typedef struct {
    const char *lang;
    const char *const *keywords;
    const char *line_comment;   /* NULL if none */
    const char *block_start;    /* NULL if no block comment */
    const char *block_end;
    unsigned flags;
} LangDef;

static const char *const KW_C[] = {"auto","break","case","char","const","continue","default","do",
    "double","else","enum","extern","float","for","goto","if","inline","int","long","register",
    "return","short","signed","sizeof","static","struct","switch","typedef","union","unsigned",
    "void","volatile","while","NULL",NULL};
static const char *const KW_GO[] = {"break","case","chan","const","continue","default","defer",
    "else","fallthrough","for","func","go","goto","if","import","interface","map","package",
    "range","return","select","struct","switch","type","var","true","false","nil",NULL};
static const char *const KW_PY[] = {"and","as","assert","async","await","break","class","continue",
    "def","del","elif","else","except","finally","for","from","global","if","import","in","is",
    "lambda","None","nonlocal","not","or","pass","raise","return","True","False","try","while",
    "with","yield","self",NULL};
static const char *const KW_JS[] = {"break","case","catch","class","const","continue","debugger",
    "default","delete","do","else","export","extends","finally","for","function","if","import",
    "in","instanceof","let","new","return","super","switch","this","throw","try","typeof","var",
    "void","while","with","yield","true","false","null","undefined","async","await",NULL};
static const char *const KW_JSON[] = {"true","false","null",NULL};
static const char *const KW_BASH[] = {"if","then","else","elif","fi","for","while","do","done",
    "case","esac","function","return","local","export","echo","set","unset","source","cd",NULL};

static const char *const KW_RUST[] = {"as","async","await","break","const","continue","crate",
    "dyn","else","enum","extern","false","fn","for","if","impl","in","let","loop","match","mod",
    "move","mut","pub","ref","return","Self","self","static","struct","super","trait","true",
    "type","unsafe","use","where","while","None","Some","Ok","Err",NULL};
static const char *const KW_JAVA[] = {"abstract","assert","boolean","break","byte","case","catch",
    "char","class","const","continue","default","do","double","else","enum","extends","final",
    "finally","float","for","if","implements","import","instanceof","int","interface","long",
    "native","new","package","private","protected","public","return","short","static","super",
    "switch","this","throw","throws","try","void","volatile","while","true","false","null",
    "var","record",NULL};
static const char *const KW_CSS[] = {"important","media","supports","keyframes","font-face","import",
    "color","background","background-color","margin","margin-top","margin-bottom","margin-left",
    "margin-right","padding","border","display","position","width","height","font","font-family",
    "font-size","font-weight","line-height","text-align","content","flex","grid","block","inline",
    "none","solid","absolute","relative","fixed","auto","inherit","initial","unset","var","calc",
    "rgb","rgba","url",NULL};
static const char *const KW_SQL[] = {"select","from","where","insert","into","values","update","set",
    "delete","create","table","drop","alter","add","column","primary","key","foreign","references",
    "not","null","default","and","or","in","is","like","between","join","left","right","inner",
    "outer","cross","on","as","group","by","order","having","limit","offset","union","all",
    "distinct","case","when","then","else","end","begin","commit","rollback","transaction",
    "index","view","if","exists","asc","desc",NULL};
static const char *const KW_YAML[] = {"true","false","null","yes","no","on","off",NULL};
static const char *const KW_XML[] = {"xml","version","encoding","standalone","xmlns",NULL};
static const char *const KW_DIFF[] = {"diff","index",NULL};
static const char *const KW_MARKDOWN[] = {"TODO","FIXME","NOTE",NULL};
static const char *const KW_CPP[] = {"auto","bool","break","case","catch","char","class","const",
    "constexpr","continue","default","delete","do","double","else","enum","explicit","extern",
    "false","float","for","friend","goto","if","inline","int","long","mutable","namespace",
    "new","noexcept","nullptr","operator","override","private","protected","public","register",
    "return","short","signed","sizeof","static","struct","switch","template","this","throw",
    "true","try","typedef","typename","union","unsigned","using","virtual","void","volatile",
    "while",NULL};
static const char *const KW_TS[] = {"abstract","any","as","async","await","boolean","break",
    "case","catch","class","const","continue","declare","default","delete","do","else","enum",
    "export","extends","false","finally","for","from","function","if","implements","import",
    "in","instanceof","interface","is","keyof","let","namespace","never","new","null","number",
    "of","private","protected","public","readonly","return","static","string","super","switch",
    "symbol","this","throw","true","try","type","typeof","undefined","unknown","var","void",
    "while","yield",NULL};
static const char *const KW_HTML[] = {"html","head","body","title","meta","link","style","script",
    "div","span","section","article","header","footer","main","nav","p","a","img","ul","ol",
    "li","table","thead","tbody","tr","td","th","h1","h2","h3","h4","h5","h6","br","hr","form",
    "input","button","label","select","option","pre","code","class","id","href","src","type","rel",NULL};
static const char *const KW_RUBY[] = {"def","end","class","module","if","elsif","else","unless",
    "then","do","while","until","for","in","return","yield","begin","rescue","ensure","raise",
    "require","true","false","nil","self","new","attr_accessor","super",NULL};
static const char *const KW_KOTLIN[] = {"fun","val","var","class","object","interface","if",
    "else","when","for","while","do","return","break","continue","import","package","public",
    "private","internal","protected","override","open","data","sealed","companion","init",
    "is","in","as","true","false","null","this","super","try","catch","finally","throw",NULL};
static const char *const KW_SWIFT[] = {"func","let","var","class","struct","protocol","enum",
    "if","else","switch","case","for","in","while","repeat","return","break","continue","import",
    "public","private","internal","open","override","init","self","super","is","as","try",
    "catch","throw","throws","guard","defer","extension","true","false","nil","default",NULL};
static const char *const KW_PHP[] = {"function","class","public","private","protected","static",
    "return","if","else","elseif","endif","foreach","endforeach","for","while","do","echo",
    "require","include","namespace","use","new","try","catch","finally","throw","true","false",
    "null","this","self","extends","implements",NULL};

static const char *const KW_LUA[] = {"and","break","do","else","elseif","end","false",
    "for","function","goto","if","in","local","nil","not","or","repeat","return","then",
    "true","until","while",NULL};
static const char *const KW_TOML[] = {"true","false",NULL};
static const char *const KW_INI[] = {"true","false","yes","no","on","off",NULL};
static const char *const KW_DOCKER[] = {"FROM","AS","RUN","CMD","LABEL","MAINTAINER","EXPOSE",
    "ENV","ADD","COPY","ENTRYPOINT","VOLUME","USER","WORKDIR","ARG","ONBUILD","STOPSIGNAL",
    "HEALTHCHECK","SHELL",NULL};

static const LangDef LANGS[] = {
    {"c", KW_C, "//", "/*", "*/", 0},
    {"h", KW_C, "//", "/*", "*/", 0},
    {"go", KW_GO, "//", "/*", "*/", 0},
    {"python", KW_PY, "#", NULL, NULL, 0},
    {"py", KW_PY, "#", NULL, NULL, 0},
    {"js", KW_JS, "//", "/*", "*/", 0},
    {"javascript", KW_JS, "//", "/*", "*/", 0},
    {"json", KW_JSON, NULL, NULL, NULL, 0},
    {"bash", KW_BASH, "#", NULL, NULL, 0},
    {"sh", KW_BASH, "#", NULL, NULL, 0},
    {"shell", KW_BASH, "#", NULL, NULL, 0},
    /* P5 additional languages: rust / java / css / sql / yaml / xml / diff / markdown */
    {"rust", KW_RUST, "//", "/*", "*/", 0},
    {"rs", KW_RUST, "//", "/*", "*/", 0},
    {"java", KW_JAVA, "//", "/*", "*/", 0},
    {"css", KW_CSS, NULL, "/*", "*/", 0},
    {"sql", KW_SQL, "--", "/*", "*/", HL_KW_ICASE},
    {"yaml", KW_YAML, "#", NULL, NULL, 0},
    {"yml", KW_YAML, "#", NULL, NULL, 0},
    {"xml", KW_XML, NULL, "<!--", "-->", 0},
    {"diff", KW_DIFF, NULL, NULL, NULL, HL_DIFF_LINES},
    {"patch", KW_DIFF, NULL, NULL, NULL, HL_DIFF_LINES},
    {"markdown", KW_MARKDOWN, NULL, "<!--", "-->", HL_BACKTICK},
    {"md", KW_MARKDOWN, NULL, "<!--", "-->", HL_BACKTICK},
    /* P18 additional languages */
    {"ts", KW_TS, "//", "/*", "*/", 0},
    {"typescript", KW_TS, "//", "/*", "*/", 0},
    {"cpp", KW_CPP, "//", "/*", "*/", 0},
    {"c++", KW_CPP, "//", "/*", "*/", 0},
    {"cc", KW_CPP, "//", "/*", "*/", 0},
    {"cxx", KW_CPP, "//", "/*", "*/", 0},
    {"html", KW_HTML, NULL, "<!--", "-->", 0},
    {"htm", KW_HTML, NULL, "<!--", "-->", 0},
    {"ruby", KW_RUBY, "#", "=begin", "=end", 0},
    {"rb", KW_RUBY, "#", "=begin", "=end", 0},
    {"kotlin", KW_KOTLIN, "//", "/*", "*/", 0},
    {"swift", KW_SWIFT, "//", "/*", "*/", 0},
    {"php", KW_PHP, "//", "/*", "*/", 0},
    /* P36 additional common languages */
    {"lua", KW_LUA, "--", "--[[", "]]", 0},
    {"toml", KW_TOML, "#", NULL, NULL, 0},
    {"ini", KW_INI, ";", NULL, NULL, 0},
    {"dockerfile", KW_DOCKER, "#", NULL, NULL, HL_KW_ICASE},
    {"docker", KW_DOCKER, "#", NULL, NULL, HL_KW_ICASE},
};

static const LangDef *find_lang(const char *lang, size_t n)
{
    for (size_t i = 0; i < sizeof(LANGS) / sizeof(LANGS[0]); i++) {
        if (strlen(LANGS[i].lang) == n && strncasecmp(LANGS[i].lang, lang, n) == 0)
            return &LANGS[i];
    }
    return NULL;
}

static int is_kw(const LangDef *ld, const char *word)
{
    int icase = (ld->flags & HL_KW_ICASE) != 0;
    for (size_t i = 0; ld->keywords[i]; i++) {
        if (icase ? (strcasecmp(ld->keywords[i], word) == 0)
                  : (strcmp(ld->keywords[i], word) == 0))
            return 1;
    }
    return 0;
}

static void emit_span(Buf *out, const char *cls, const char *s, size_t n)
{
    buf_appends(out, "<span class=\"");
    buf_appends(out, cls);
    buf_appends(out, "\">");
    append_html_escaped(out, s, n);
    buf_appends(out, "</span>");
}

/* Highlight decoded plain code text (HTML-escaped output, only tok-kw/tok-str/tok-com spans) */
static void highlight_code(Buf *out, const char *code, size_t n, const LangDef *ld)
{
    size_t i = 0;
    size_t lc_len = ld->line_comment ? strlen(ld->line_comment) : 0;
    size_t bs_len = ld->block_start ? strlen(ld->block_start) : 0;
    size_t be_len = ld->block_end ? strlen(ld->block_end) : 0;
    while (i < n) {
        /* Diff languages: color whole lines based on leading marker */
        if (ld->flags & HL_DIFF_LINES) {
            int bol = (i == 0 || code[i - 1] == '\n');
            if (bol && code[i] != '\n') {
                const char *cls = NULL;
                if (n - i >= 4 && memcmp(code + i, "diff", 4) == 0)
                    cls = "tok-kw";
                else if (n - i >= 2 && code[i] == '@' && code[i + 1] == '@')
                    cls = "tok-com";
                else if (code[i] == '+' && !(n - i >= 3 && memcmp(code + i, "+++", 3) == 0))
                    cls = "tok-str";
                else if (code[i] == '-' && !(n - i >= 3 && memcmp(code + i, "---", 3) == 0))
                    cls = "tok-kw";
                if (cls) {
                    size_t j = i;
                    while (j < n && code[j] != '\n')
                        j++;
                    emit_span(out, cls, code + i, j - i);
                    i = j;
                    continue;
                }
            }
        }
        /* Block comment */
        if (bs_len > 0 && be_len > 0 && n - i >= bs_len &&
            memcmp(code + i, ld->block_start, bs_len) == 0) {
            size_t j = i + bs_len;
            while (j < n) {
                if (n - j >= be_len && memcmp(code + j, ld->block_end, be_len) == 0) {
                    j += be_len;
                    break;
                }
                j++;
            }
            emit_span(out, "tok-com", code + i, j - i);
            i = j;
            continue;
        }
        /* Line comment */
        if (lc_len > 0 && n - i >= lc_len && memcmp(code + i, ld->line_comment, lc_len) == 0) {
            size_t j = i;
            while (j < n && code[j] != '\n')
                j++;
            emit_span(out, "tok-com", code + i, j - i);
            i = j;
            continue;
        }
        /* Quoted string */
        if (code[i] == '"' || code[i] == '\'') {
            char q = code[i];
            size_t j = i + 1;
            while (j < n) {
                if (code[j] == '\\' && j + 1 < n) {
                    j += 2;
                    continue;
                }
                if (code[j] == q) {
                    j++;
                    break;
                }
                if (code[j] == '\n')
                    break;
                j++;
            }
            emit_span(out, "tok-str", code + i, j - i);
            i = j;
            continue;
        }
        /* Backtick inline code (markdown, etc.) */
        if ((ld->flags & HL_BACKTICK) && code[i] == '`') {
            size_t j = i + 1;
            while (j < n && code[j] != '`')
                j++;
            if (j < n)
                j++;
            emit_span(out, "tok-str", code + i, j - i);
            i = j;
            continue;
        }
        /* Identifier / keyword */
        if (isalpha((unsigned char)code[i]) || code[i] == '_') {
            size_t j = i + 1;
            while (j < n && (isalnum((unsigned char)code[j]) || code[j] == '_'))
                j++;
            char word[64];
            size_t wl = j - i < sizeof(word) - 1 ? j - i : sizeof(word) - 1;
            memcpy(word, code + i, wl);
            word[wl] = '\0';
            if (j - i < sizeof(word) && is_kw(ld, word)) {
                emit_span(out, "tok-kw", code + i, j - i);
            } else {
                append_html_escaped(out, code + i, j - i);
            }
            i = j;
            continue;
        }
        append_html_escaped(out, code + i, 1);
        i++;
    }
}

/* Self-contained copy-button handler appended once when code blocks exist.
 * Uses the plugin's native bridge in preview, and browser clipboard APIs elsewhere.
 * Button lives outside <pre>, so reading <pre> never includes button text. */
static const char *CODE_COPY_SCRIPT =
    "<script>(function(){"
    "if(window.__mdCodeCopyBound){return;}window.__mdCodeCopyBound=true;"
    "function legacyCopy(t){try{var ta=document.createElement('textarea');ta.value=t;"
    "ta.style.position='fixed';ta.style.top='-9999px';document.body.appendChild(ta);"
    "ta.focus();ta.select();var ok=document.execCommand('copy');"
    "document.body.removeChild(ta);return ok;}catch(e){return false;}}"
    "function labels(){return window.__mdCopyLabels||{d:'Copy',ok:'Copied!',e:'Copy failed!'};}"
    "function feedback(btn,ok){var L=labels();"
    "if(!btn.__mdOrig){btn.__mdOrig=btn.getAttribute('data-orig-label')||btn.textContent||L.d;}"
    "btn.textContent=ok?L.ok:L.e;"
    "if(ok){btn.classList.add('code-copy-ok');btn.classList.remove('code-copy-err');}"
    "else{btn.classList.add('code-copy-err');btn.classList.remove('code-copy-ok');}"
    "if(btn.__mdTimer){clearTimeout(btn.__mdTimer);}"
    "btn.__mdTimer=setTimeout(function(){btn.textContent=btn.__mdOrig;btn.classList.remove('code-copy-ok');btn.classList.remove('code-copy-err');btn.__mdTimer=null;},2000);"
    "}"
    "function doCopy(btn,txt){var L=labels();if(!btn.__mdOrig){btn.__mdOrig=btn.getAttribute('data-orig-label')||btn.textContent||L.d;}"
    "var bridgeOk=false;"
    "try{if(window.webkit&&window.webkit.messageHandlers&&window.webkit.messageHandlers.mdBridge){"
    "window.webkit.messageHandlers.mdBridge.postMessage(JSON.stringify({cmd:'copy',text:txt}));bridgeOk=true;}}catch(e){bridgeOk=false;}"
    "var domOk=legacyCopy(txt);"
    "if(bridgeOk||domOk){feedback(btn,true);return;}"
    "try{if(navigator.clipboard&&navigator.clipboard.writeText){"
    "navigator.clipboard.writeText(txt).then(function(){feedback(btn,true);},function(){feedback(btn,false);});return;}}catch(e){}"
    "feedback(btn,false);"
    "}"
    "document.addEventListener('click',function(ev){"
    "var t=ev.target;var b=(t&&t.closest)?t.closest('.code-copy-btn'):null;"
    "if(!b){return;}ev.preventDefault();ev.stopPropagation();"
    "var box=b.parentNode;while(box&&!box.classList.contains('code-block')){box=box.parentNode;}"
    "var pre=box?box.querySelector('pre'):null;if(!pre){feedback(b,false);return;}"
    "var code=pre.querySelector('code')||pre;"
    "var txt=code.textContent||'';"
    "doCopy(b,txt);"
    "},true);})();</script>\n";

/* Process `<pre><code ...>...</code></pre>` blocks:
 * - Labeled fences (`class="language-xxx"`): wrap in <div class="code-block"> with a
 *   <div class="code-lang">xxx</div> label above the untouched <pre><code ...> opening tag.
 * - Unlabeled blocks: emit unchanged with no label. */
static char *render_code_blocks(const char *html, int do_highlight)
{
    const char *marker = "<pre><code class=\"language-";
    size_t marker_len = strlen(marker);
    Buf out = {0};
    const char *p = html;
    int emitted_any = 0;

    while (*p) {
        const char *hit = strstr(p, "<pre><code");
        if (!hit) {
            buf_appends(&out, p);
            break;
        }
        buf_appendn(&out, p, (size_t)(hit - p));
        const char *open_end = strchr(hit + 10, '>'); /* skip past "<pre><code" to the <code> tag's '>' */
        const char *close_code = strstr(hit, "</code></pre>");
        if (!open_end || !close_code || close_code < open_end) {
            buf_appends(&out, hit);
            break;
        }
        const char *close_end = close_code + strlen("</code></pre>");

        const char *lang_start = NULL;
        size_t lang_len = 0;
        if (strncmp(hit, marker, marker_len) == 0) {
            const char *ls = hit + marker_len;
            const char *le = strchr(ls, '"');
            if (le && le < open_end && le > ls) {
                lang_start = ls;
                lang_len = (size_t)(le - ls);
            }
        }

        buf_appends(&out, "<div class=\"code-block\">");
        if (lang_start != NULL) {
            /* Labeled block: show language label above <pre> */
            buf_appends(&out, "<div class=\"code-lang\">");
            buf_appendn(&out, lang_start, lang_len);
            buf_appends(&out, "</div>");
        }
        buf_appendn(&out, hit, (size_t)(open_end + 1 - hit));

        const char *content = open_end + 1;
        const LangDef *ld = (do_highlight && lang_start) ? find_lang(lang_start, lang_len) : NULL;
        if (!ld) {
            buf_appendn(&out, content, (size_t)(close_code - content));
        } else {
            /* Decode HTML entities -> plain text -> token coloring */
            size_t raw_len = (size_t)(close_code - content);
            char *plain = malloc(raw_len + 1);
            size_t pl = 0;
            if (plain) {
                for (size_t i = 0; i < raw_len;) {
                    char ch[2] = {0};
                    size_t used = decode_entity(content + i, raw_len - i, ch, 1);
                    plain[pl++] = ch[0];
                    i += used;
                }
                plain[pl] = '\0';
                highlight_code(&out, plain, pl, ld);
                free(plain);
            } else {
                buf_appendn(&out, content, raw_len);
            }
        }
        buf_appends(&out, "</code></pre><button type=\"button\" class=\"code-copy-btn\">Copy</button></div>");
        emitted_any = 1;
        p = close_end;
    }
    if (emitted_any)
        buf_appends(&out, CODE_COPY_SCRIPT);
    return buf_take(&out);
}

/* ------------------------------------------------------------------------- */
/* YAML front matter                                                         */
/* ------------------------------------------------------------------------- */

typedef struct {
    const char *body;
    size_t body_len;
    char *title;    /* malloc-allocated, unescaped original text; NULL if absent */
    int toc;        /* -1 unset, 0 false, 1 true */
} FrontMatter;

static int ci_equal_n(const char *s, size_t n, const char *lit)
{
    size_t ll = strlen(lit);
    return n == ll && strncasecmp(s, lit, ll) == 0;
}

/* Trim leading/trailing spaces, tabs and CR from a line span */
static void trim_span(const char *s, size_t n, const char **out_s, size_t *out_n)
{
    while (n > 0 && (s[0] == ' ' || s[0] == '\t' || s[0] == '\r'))
        s++, n--;
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        n--;
    *out_s = s;
    *out_n = n;
}

static int is_delim_line(const char *s, size_t n, const char *delim)
{
    const char *ts;
    size_t tn;
    trim_span(s, n, &ts, &tn);
    return tn == 3 && memcmp(ts, delim, 3) == 0;
}

/* Strip matching surrounding single/double quotes (returns malloc string) */
static char *unquote_value(const char *s, size_t n)
{
    const char *ts;
    size_t tn;
    trim_span(s, n, &ts, &tn);
    if (tn >= 2 && ((ts[0] == '"' && ts[tn - 1] == '"') ||
                    (ts[0] == '\'' && ts[tn - 1] == '\''))) {
        ts++;
        tn -= 2;
    }
    char *out = malloc(tn + 1);
    if (!out)
        return NULL;
    memcpy(out, ts, tn);
    out[tn] = '\0';
    return out;
}

/* Parse leading YAML front matter (first line standalone --- and a closing --- or ... line).
 * When absent or unclosed, body stays unchanged, title is NULL, and toc is -1. */
static void parse_front_matter(const char *text, size_t len, FrontMatter *fm)
{
    memset(fm, 0, sizeof(*fm));
    fm->body = text;
    fm->body_len = len;
    fm->toc = -1;

    size_t pos = 0;
    if (len >= 3 && (unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        pos = 3;

    /* First line must be standalone --- (trailing spaces ok) followed by more lines */
    size_t line_end = pos;
    while (line_end < len && text[line_end] != '\n')
        line_end++;
    size_t raw_len = line_end - pos;
    if (raw_len > 0 && text[pos + raw_len - 1] == '\r')
        raw_len--;
    const char *ts;
    size_t tn;
    trim_span(text + pos, raw_len, &ts, &tn);
    if (tn != 3 || memcmp(ts, "---", 3) != 0 || line_end >= len)
        return;
    size_t inner_start = line_end + 1;

    size_t p = inner_start;
    while (p <= len) {
        size_t e = p;
        while (e < len && text[e] != '\n')
            e++;
        size_t content_len = e - p;
        if (content_len > 0 && text[p + content_len - 1] == '\r')
            content_len--;
        int closing = is_delim_line(text + p, content_len, "---") ||
                      is_delim_line(text + p, content_len, "...");
        if (closing) {
            size_t after = e < len ? e + 1 : e;
            /* Parse simple `key: value` lines between inner_start and p */
            size_t q = inner_start;
            while (q < p) {
                size_t qe = q;
                while (qe < p && text[qe] != '\n')
                    qe++;
                size_t ln = qe - q;
                if (ln > 0 && text[q + ln - 1] == '\r')
                    ln--;
                const char *ls;
                size_t lsn;
                trim_span(text + q, ln, &ls, &lsn);
                if (lsn > 0 && ls[0] != '#') {
                    const char *colon = memchr(ls, ':', lsn);
                    if (colon) {
                        size_t kl = (size_t)(colon - ls);
                        const char *ks;
                        size_t kn;
                        trim_span(ls, kl, &ks, &kn);
                        const char *vs = colon + 1;
                        size_t vn = (ls + lsn) - vs;
                        if (kn == 5 && memcmp(ks, "title", 5) == 0) {
                            char *val = unquote_value(vs, vn);
                            if (val) {
                                free(fm->title);
                                if (val[0]) {
                                    fm->title = val;
                                } else {
                                    free(val);
                                    fm->title = NULL;
                                }
                            }
                        } else if (kn == 3 && memcmp(ks, "toc", 3) == 0) {
                            char *val = unquote_value(vs, vn);
                            if (val) {
                                if (ci_equal_n(val, strlen(val), "true") ||
                                    ci_equal_n(val, strlen(val), "yes") ||
                                    ci_equal_n(val, strlen(val), "on") ||
                                    strcmp(val, "1") == 0) {
                                    fm->toc = 1;
                                } else if (ci_equal_n(val, strlen(val), "false") ||
                                           ci_equal_n(val, strlen(val), "no") ||
                                           ci_equal_n(val, strlen(val), "off") ||
                                           strcmp(val, "0") == 0) {
                                    fm->toc = 0;
                                }
                                free(val);
                            }
                        }
                    }
                }
                q = qe < p ? qe + 1 : p;
            }
            fm->body = text + after;
            fm->body_len = len - after;
            return;
        }
        if (e >= len)
            break;
        p = e + 1;
    }
    /* No closing delimiter line found: not front matter */
    free(fm->title);
    fm->title = NULL;
    fm->toc = -1;
    fm->body = text;
    fm->body_len = len;
}

static unsigned apply_front_matter_opts(unsigned opts, const FrontMatter *fm)
{
    if (opts & MD_OPT_NO_TOC) {
        opts &= ~MD_OPT_TOC;
        return opts;
    }
    if (fm->toc == 1)
        opts |= MD_OPT_TOC;
    else if (fm->toc == 0)
        opts &= ~MD_OPT_TOC;
    return opts;
}

static int effective_toc_depth(unsigned opts)
{
    int td = (int)((opts & MD_TOC_DEPTH_MASK) >> MD_TOC_DEPTH_SHIFT);
    if (td < 1 || td > 6)
        td = 2;
    return td;
}

static void toc_list_free(TocList *toc)
{
    for (size_t i = 0; i < toc->len; i++) {
        free(toc->items[i].slug);
        free(toc->items[i].text);
    }
    free(toc->items);
}

/* ------------------------------------------------------------------------- */
/* GFM table alignment and footnote id uniqueness                              */
/* ------------------------------------------------------------------------- */

static char *str_replace_all_c(const char *src, const char *needle, const char *replacement)
{
    Buf out = {0};
    const char *p = src;
    size_t nl = strlen(needle);
    if (nl == 0)
        return strdup(src);
    while (*p) {
        const char *hit = strstr(p, needle);
        if (!hit)
            break;
        buf_appendn(&out, p, (size_t)(hit - p));
        buf_appends(&out, replacement);
        p = hit + nl;
    }
    buf_appends(&out, p);
    return buf_take(&out);
}

/* Insert `style="text-align: X"` into `<th align="X">` / `<td align="X">` tags that
 * do not already carry a style attribute, keeping the align attribute too. */
static char *polish_table_alignment(const char *html)
{
    Buf out = {0};
    size_t n = strlen(html);
    size_t i = 0;
    while (i < n) {
        if (i + 13 < n && (strncmp(html + i, "<th align=\"", 11) == 0 ||
                           strncmp(html + i, "<td align=\"", 11) == 0)) {
            size_t open_end = find_tag_end(html, i + 4, n);
            if (open_end != (size_t)-1) {
                const char *val_start = html + i + 11;
                const char *q = memchr(val_start, '"', (size_t)((html + open_end) - val_start));
                int has_style = 0;
                for (size_t k = i; k + 6 < open_end; k++) {
                    if (memcmp(html + k, "style=", 6) == 0) {
                        has_style = 1;
                        break;
                    }
                }
                if (q && !has_style) {
                    size_t alen = (size_t)(q - val_start);
                    buf_appendn(&out, html + i, open_end - i);
                    buf_appends(&out, " style=\"text-align: ");
                    buf_appendn(&out, val_start, alen);
                    buf_appends(&out, "\">");
                    i = open_end + 1;
                    continue;
                }
            }
        }
        buf_appendc(&out, html[i]);
        i++;
    }
    return buf_take(&out);
}

static char *polish_footnote_ids(const char *html)
{
    StrList counts = {0};
    const char *p = html;
    while ((p = strstr(p, " id=\"")) != NULL) {
        const char *vs = p + 5;
        const char *ve = strchr(vs, '"');
        if (!ve)
            break;
        char *id = strndup(vs, (size_t)(ve - vs));
        if (id) {
            strlist_push(&counts, id);
            free(id);
        }
        p = ve + 1;
    }

    /* Collect rename pairs (old_id -> new_id) for duplicated footnote <li> ids */
    StrList old_list = {0}, new_list = {0};
    StrList seen_li = {0};
    p = html;
    while ((p = strstr(p, "<li id=\"")) != NULL) {
        const char *vs = p + 8;
        const char *ve = strchr(vs, '"');
        if (!ve || ve[1] != '>')
            break;
        char *old_id = strndup(vs, (size_t)(ve - vs));
        if (!old_id)
            break;
        int cnt = 0;
        for (size_t k = 0; k < counts.len; k++)
            if (strcmp(counts.items[k], old_id) == 0)
                cnt++;
        if (cnt > 1 || strlist_has(&seen_li, old_id)) {
            char *new_id = NULL;
            for (int suffix = 2; ; suffix++) {
                char num[32];
                snprintf(num, sizeof(num), "-%d", suffix);
                size_t cap = strlen(old_id) + strlen(num) + 1;
                char *cand = (char *)malloc(cap);
                if (!cand)
                    break;
                snprintf(cand, cap, "%s%s", old_id, num);
                if (!strlist_has(&counts, cand) && !strlist_has(&new_list, cand)) {
                    new_id = cand;
                    break;
                }
                free(cand);
            }
            if (new_id) {
                strlist_push(&old_list, old_id);
                strlist_push(&new_list, new_id);
                strlist_push(&seen_li, new_id);
                strlist_push(&counts, new_id); /* reserve new_id so no two renames collide */
                free(new_id);
            }
        } else {
            strlist_push(&seen_li, old_id);
        }
        free(old_id);
        p = ve + 2;
    }

    char *cur = strdup(html);
    for (size_t r = 0; cur && r < old_list.len; r++) {
        const char *old_id = old_list.items[r] ? old_list.items[r] : "";
        const char *new_id = new_list.items[r] ? new_list.items[r] : "";
        Buf b1 = {0}, b2 = {0}, b3 = {0}, b4 = {0};
        buf_appends(&b1, "<li id=\""); buf_appends(&b1, old_id); buf_appends(&b1, "\">");
        buf_appends(&b2, "<li id=\""); buf_appends(&b2, new_id); buf_appends(&b2, "\">");
        buf_appends(&b3, "href=\"#"); buf_appends(&b3, old_id); buf_appends(&b3, "\" id=\"fnref-");
        buf_appends(&b4, "href=\"#"); buf_appends(&b4, new_id); buf_appends(&b4, "\" id=\"fnref-");
        char *li_old = buf_take(&b1);
        char *li_new = buf_take(&b2);
        char *href_old = buf_take(&b3);
        char *href_new = buf_take(&b4);
        if (li_old && li_new && href_old && href_new) {
            char *s1 = str_replace_all_c(cur, li_old, li_new);
            char *s2 = s1 ? str_replace_all_c(s1, href_old, href_new) : NULL;
            free(cur);
            cur = s2;
            free(s1);
        }
        free(li_old);
        free(li_new);
        free(href_old);
        free(href_new);
    }

    strlist_free(&counts);
    strlist_free(&old_list);
    strlist_free(&new_list);
    strlist_free(&seen_li);
    return cur ? cur : strdup("");
}

/* ------------------------------------------------------------------------- */
/* md4c invocation and main rendering pipeline                                 */
/* ------------------------------------------------------------------------- */

static int count_exact_id(const char *html, const char *id)
{
    size_t il = strlen(id);
    int cnt = 0;
    const char *p = html;
    while ((p = strstr(p, "id=\"")) != NULL) {
        const char *vs = p + 4;
        if (strncmp(vs, id, il) == 0 && vs[il] == '"')
            cnt++;
        p = vs;
    }
    return cnt;
}

static char *substr_dup2(const char *s, size_t n)
{
    char *out = (char *)malloc(n + 1);
    if (!out)
        return NULL;
    memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

/* De-duplicate footnote reference anchor ids (`id="fnref-..."` on `<a>` tags) that collide
 * with heading or other ids, updating matching `class="footnote-backref"` hrefs. */
static char *polish_fnref_ids(const char *html)
{
    StrList seen_ids = {0};   /* ids used by earlier footnote ref anchors */
    StrList new_used = {0};   /* fresh ids assigned */
    StrList rename_from = {0}, rename_to = {0}; /* backlink href rewrites */

    /* Pre-check fast path: only run when any fnref id is duplicated */
    int any_dup = 0;
    const char *scan = html;
    StrList tmp_seen = {0};
    while ((scan = strstr(scan, "id=\"fnref-")) != NULL) {
        const char *vs = scan + 4;
        const char *ve = strchr(vs, '"');
        if (!ve)
            break;
        char *id = substr_dup2(vs, (size_t)(ve - vs));
        if (id) {
            if (strlist_has(&tmp_seen, id) || count_exact_id(html, id) > 1)
                any_dup = 1;
            strlist_push(&tmp_seen, id);
            free(id);
        }
        scan = ve + 1;
    }
    strlist_free(&tmp_seen);
    if (!any_dup)
        return strdup(html);

    Buf out = {0};
    size_t n = strlen(html), i = 0;
    while (i < n) {
        if (i + 3 < n && strncmp(html + i, "<a ", 3) == 0) {
            size_t open_end = find_tag_end(html, i + 3, n);
            if (open_end != (size_t)-1) {
                const char *is = NULL, *ie = NULL;
                /* Find id="..." inside tag [i, open_end) */
                for (size_t k = i; k + 5 < open_end; k++) {
                    if (strncmp(html + k, "id=\"", 4) == 0) {
                        is = html + k + 4;
                        ie = memchr(is, '"', (size_t)((html + open_end) - is));
                        break;
                    }
                }
                char *id = (is && ie) ? substr_dup2(is, (size_t)(ie - is)) : NULL;
                char *new_tag = NULL;

                if (id && strncmp(id, "fnref-", 6) == 0 &&
                    (strlist_has(&seen_ids, id) || count_exact_id(html, id) > 1)) {
                    char *fresh = NULL;
                    for (int s = 2; ; s++) {
                        char num[32];
                        snprintf(num, sizeof(num), "-%d", s);
                        size_t cap = strlen(id) + strlen(num) + 1;
                        char *cand = (char *)malloc(cap);
                        if (!cand)
                            break;
                        snprintf(cand, cap, "%s%s", id, num);
                        if (!strlist_has(&new_used, cand) && count_exact_id(html, cand) == 0 &&
                            !strlist_has(&seen_ids, cand)) {
                            fresh = cand;
                            break;
                        }
                        free(cand);
                    }
                    if (fresh) {
                        /* Build tag [i, open_end) with id value replaced */
                        Buf tb = {0};
                        buf_appendn(&tb, html + i, (size_t)(is - (html + i)));
                        buf_appends(&tb, fresh);
                        buf_appendn(&tb, ie, (size_t)((html + open_end + 1) - ie));
                        new_tag = buf_take(&tb);
                        strlist_push(&rename_from, id);
                        strlist_push(&rename_to, fresh);
                        strlist_push(&new_used, fresh);
                        strlist_push(&seen_ids, fresh);
                        free(fresh);
                    }
                } else if (id && strncmp(id, "fnref-", 6) == 0) {
                    strlist_push(&seen_ids, id);
                }

                if (!new_tag && strstr(html + i, "class=\"footnote-backref\"") != NULL) {
                    /* Check if href matches a renamed reference and rewrite href */
                    for (size_t r = 0; r < rename_from.len; r++) {
                        size_t ol = strlen(rename_from.items[r]);
                        const char *hstart = NULL;
                        for (size_t k = i; k + 6 < open_end; k++) {
                            if (strncmp(html + k, "href=\"#", 7) == 0) {
                                hstart = html + k + 7;
                                break;
                            }
                        }
                        if (hstart && (size_t)((html + open_end) - hstart) > ol &&
                            strncmp(hstart, rename_from.items[r], ol) == 0 && hstart[ol] == '"') {
                            Buf tb = {0};
                            buf_appendn(&tb, html + i, (size_t)(hstart - (html + i)));
                            buf_appends(&tb, rename_to.items[r]);
                            buf_appendn(&tb, hstart + ol, (size_t)((html + open_end + 1) - (hstart + ol)));
                            new_tag = buf_take(&tb);
                            break;
                        }
                    }
                }

                if (new_tag) {
                    buf_appends(&out, new_tag);
                    free(new_tag);
                } else {
                    buf_appendn(&out, html + i, open_end + 1 - i);
                }
                i = open_end + 1;
                free(id);
                continue;
            }
        }
        buf_appendc(&out, html[i]);
        i++;
    }

    strlist_free(&seen_ids);
    strlist_free(&new_used);
    strlist_free(&rename_from);
    strlist_free(&rename_to);
    return buf_take(&out);
}

static void md4c_output(const MD_CHAR *text, MD_SIZE size, void *userdata)
{
    buf_appendn((Buf *)userdata, text, (size_t)size);
}

/* Render body with front matter already stripped (never parse front matter twice) */
static char *render_html_internal(const char *text, size_t len, unsigned opts, char **toc_out)
{
    static const char empty[] = "";
    if (toc_out)
        *toc_out = NULL;
    if (!text) {
        text = empty;
        len = 0;
    }
    unsigned parser_flags;
    if (opts & MD_OPT_GFM) {
        parser_flags = MD_DIALECT_GITHUB | MD_FLAG_TABLES | MD_FLAG_TASKLISTS |
                       MD_FLAG_STRIKETHROUGH | MD_FLAG_PERMISSIVEURLAUTOLINKS |
                       MD_FLAG_PERMISSIVEEMAILAUTOLINKS | MD_FLAG_PERMISSIVEWWWAUTOLINKS |
                       MD_FLAG_FOOTNOTES;
    } else {
        parser_flags = MD_DIALECT_COMMONMARK;
    }
    if (opts & MD_OPT_SAFE)
        parser_flags |= MD_FLAG_NOHTMLBLOCKS | MD_FLAG_NOHTMLSPANS;

    Buf raw = {0};
    if (md_html(text, (MD_SIZE)len, md4c_output, &raw, parser_flags, 0) != 0 || raw.oom) {
        free(raw.data);
        return NULL;
    }
    char *html = buf_take(&raw);
    if (!html)
        return NULL;

    char *step = sanitize_javascript(html);
    free(html);
    if (!step)
        return NULL;
    html = step;

    TocList toc = {0};
    step = add_heading_ids(html, strlen(html), &toc);
    free(html);
    if (!step) {
        toc_list_free(&toc);
        return NULL;
    }
    html = step;

    step = polish_table_alignment(html);
    free(html);
    html = step;
    if (!html)
        return NULL;
    step = polish_footnote_ids(html);
    free(html);
    html = step;
    if (!html)
        return NULL;
    step = polish_fnref_ids(html);
    free(html);
    html = step;
    if (!html)
        return NULL;

    int toc_allowed = (opts & MD_OPT_NO_TOC) == 0;
    char *toc_html = (toc_allowed && ((opts & MD_OPT_TOC) || strstr(html, "<p>[TOC]</p>") ||
                                      strstr(html, "<p>[toc]</p>")))
                         ? build_toc_html(&toc, effective_toc_depth(opts))
                         : NULL;
    step = replace_toc_placeholder(html, toc_html);
    free(html);
    html = step;

    step = render_code_blocks(html, (opts & MD_OPT_HIGHLIGHT) != 0);
    free(html);
    html = step;

    if (toc_out)
        *toc_out = toc_html;
    else
        free(toc_html);
    toc_list_free(&toc);
    return html;
}

static char *render_html_ex_uncached(const char *text, size_t len, unsigned opts, char **toc_out)
{
    static const char empty[] = "";
    if (!text) {
        text = empty;
        len = 0;
    }
    FrontMatter fm;
    parse_front_matter(text, len, &fm);
    unsigned eff_opts = apply_front_matter_opts(opts, &fm);
    char *ret = render_html_internal(fm.body, fm.body_len, eff_opts, toc_out);
    free(fm.title);
    return ret;
}

char *md_render_html(const char *text, size_t len)
{
    return md_render_html_ex(text, len, MD_OPT_DEFAULT, NULL);
}

/* ------------------------------------------------------------------------- */
/* Template substitution                                                       */
/* ------------------------------------------------------------------------- */

static int replace_all(Buf *out, const char *src, const char *key, const char *value)
{
    const char *p = src;
    while (*p) {
        const char *hit = strstr(p, key);
        if (!hit)
            return buf_appends(out, p);
        if (buf_appendn(out, p, (size_t)(hit - p)) != 0)
            return -1;
        if (buf_appends(out, value ? value : "") != 0)
            return -1;
        p = hit + strlen(key);
    }
    return 0;
}

static char *render_document_ex_uncached(const char *text, size_t len, const char *template_text,
                            const char *title, unsigned opts, int theme,
                            const char *extra_css)
{
    static const char empty[] = "";
    if (!text) {
        text = empty;
        len = 0;
    }
    FrontMatter fm;
    parse_front_matter(text, len, &fm);
    unsigned eff_opts = apply_front_matter_opts(opts, &fm);

    char *toc = NULL;
    char *fragment = render_html_internal(fm.body, fm.body_len, eff_opts, &toc);
    if (!fragment) {
        free(toc);
        free(fm.title);
        return NULL;
    }

    const char *use_title = (title && *title) ? title
                            : (fm.title && *fm.title) ? fm.title
                            : NULL;
    Buf title_esc = {0};
    if (use_title)
        append_html_escaped(&title_esc, use_title, strlen(use_title));
    const char *title_s = title_esc.data ? title_esc.data : "Markdown Preview";
    free(fm.title);

    Buf css = {0};
    buf_appends(&css, md_theme_css(theme));
    if (extra_css && *extra_css) {
        buf_appendc(&css, '\n');
        buf_appends(&css, extra_css);
    }

    const char *tmpl = template_text && *template_text ? template_text : DEFAULT_TEMPLATE;
    const char *vals[][2] = {
        {"@@markdown@@", fragment},
        {"@@title@@", title_s},
        {"@@toc@@", toc ? toc : ""},
        {"@@css@@", css.data ? css.data : ""},
        {"@@font_name@@", "sans-serif"},
        {"@@code_font_name@@", "monospace"},
        {"@@font_point_size@@", "11"},
        {"@@code_font_point_size@@", "10"},
        {"@@bg_color@@", theme == MD_THEME_DARK ? "#0d1117" : "#ffffff"},
        {"@@fg_color@@", theme == MD_THEME_DARK ? "#e6edf3" : "#000000"},
    };

    char *cur = strdup(tmpl);
    if (!cur) {
        free(fragment);
        free(toc);
        free(css.data);
        free(title_esc.data);
        return NULL;
    }
    for (size_t i = 0; i < sizeof(vals) / sizeof(vals[0]); i++) {
        Buf next = {0};
        if (replace_all(&next, cur, vals[i][0], vals[i][1]) != 0 || next.oom) {
            free(next.data);
            free(cur);
            free(fragment);
            free(toc);
            free(css.data);
            free(title_esc.data);
            return NULL;
        }
        free(cur);
        cur = next.data ? next.data : strdup("");
    }
    if (!strstr(tmpl, "@@markdown@@")) {
        Buf b = {0};
        buf_appends(&b, cur);
        const char *close = strstr(b.data, "</body>");
        if (close) {
            size_t head = (size_t)(close - b.data);
            size_t tail = b.len - head;
            Buf out = {0};
            buf_appendn(&out, b.data, head);
            buf_appends(&out, fragment);
            buf_appendn(&out, close, tail);
            free(b.data);
            free(cur);
            free(fragment);
            free(toc);
            free(css.data);
            free(title_esc.data);
            return buf_take(&out);
        }
        buf_appends(&b, fragment);
        free(cur);
        cur = buf_take(&b);
    }
    free(fragment);
    free(toc);
    free(css.data);
    free(title_esc.data);
    return cur;
}

/* ------------------------------------------------------------------------- */
/* Editor line joining helper (pure text, libc only)                           */
/* ------------------------------------------------------------------------- */

char *md_join_lines_text(const char *text, size_t len, size_t *out_len)
{
    static const char empty_s[] = "";
    if (!text) {
        text = empty_s;
        len = 0;
    }
    Buf out = {0};
    size_t pos = 0;
    int line_idx = 0;
    int any = 0;

    while (pos <= len) {
        size_t ls = pos;
        while (pos < len && text[pos] != '\n')
            pos++;
        size_t le = pos;
        if (le > ls && text[le - 1] == '\r')
            le--;
        size_t tstart = ls, tend = le;
        /* Trailing spaces/tabs removed on all lines; leading spaces removed on lines after first. */
        while (tend > tstart && (text[tend - 1] == ' ' || text[tend - 1] == '\t'))
            tend--;
        if (line_idx > 0) {
            while (tstart < tend && (text[tstart] == ' ' || text[tstart] == '\t'))
                tstart++;
        }
        size_t tlen = tend - tstart;
        if (tlen > 0) {
            if (any)
                buf_appendc(&out, ' ');
            buf_appendn(&out, text + tstart, tlen);
            any = 1;
        }
        line_idx++;
        if (pos >= len)
            break;
        pos++; /* skip '\n' */
    }

    if (out_len)
        *out_len = out.len;
    return buf_take(&out);
}

/* ------------------------------------------------------------------------- */
/* Bounded LRU render cache (pure libc, non-threaded like core API)              */
/* ------------------------------------------------------------------------- */

#define MD_CACHE_SLOTS 8

typedef struct {
    int used;
    int kind; /* 1 = fragment (html_ex), 2 = document */
    unsigned long age;
    char *text;
    size_t len;
    unsigned opts;
    int theme;
    char *title;
    char *tmpl;
    char *css;
    char *html;
    char *toc;
    int toc_nonnull;
} MdCacheEntry;

static MdCacheEntry g_cache[MD_CACHE_SLOTS];
static unsigned long g_cache_clock = 1;
static unsigned long g_cache_hits = 0;
static unsigned long g_cache_misses = 0;

static void cache_free_entry(MdCacheEntry *e)
{
    free(e->text);
    free(e->title);
    free(e->tmpl);
    free(e->css);
    free(e->html);
    free(e->toc);
    memset(e, 0, sizeof(*e));
}

void md_render_cache_clear(void)
{
    for (int i = 0; i < MD_CACHE_SLOTS; i++)
        cache_free_entry(&g_cache[i]);
    g_cache_clock = 1;
    g_cache_hits = 0;
    g_cache_misses = 0;
}

unsigned long md_render_cache_hits(void)
{
    return g_cache_hits;
}

unsigned long md_render_cache_misses(void)
{
    return g_cache_misses;
}

static int cache_entry_matches(const MdCacheEntry *e, int kind, const char *text, size_t len,
                               unsigned opts, int theme, const char *title,
                               const char *tmpl, const char *css)
{
    if (!e->used || e->kind != kind || e->len != len || e->opts != opts)
        return 0;
    if (len > 0 && memcmp(e->text, text, len) != 0)
        return 0;
    if (kind == 2) {
        if (e->theme != theme)
            return 0;
        if (strcmp(e->title ? e->title : "", title) != 0 ||
            strcmp(e->tmpl ? e->tmpl : "", tmpl) != 0 ||
            strcmp(e->css ? e->css : "", css) != 0)
            return 0;
    }
    return 1;
}

static MdCacheEntry *cache_store(int kind, const char *text, size_t len, unsigned opts,
                                 int theme, const char *title, const char *tmpl, const char *css,
                                 const char *html, const char *toc)
{
    MdCacheEntry *victim = NULL;
    for (int i = 0; i < MD_CACHE_SLOTS; i++) {
        if (!g_cache[i].used) {
            victim = &g_cache[i];
            break;
        }
        if (!victim || g_cache[i].age < victim->age)
            victim = &g_cache[i];
    }
    if (!victim)
        return NULL;

    MdCacheEntry tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.text = (char *)malloc(len + 1);
    tmp.title = strdup(title ? title : "");
    tmp.tmpl = strdup(tmpl ? tmpl : "");
    tmp.css = strdup(css ? css : "");
    tmp.html = strdup(html);
    tmp.toc_nonnull = (toc != NULL);
    tmp.toc = toc ? strdup(toc) : NULL;
    if (!tmp.text || !tmp.title || !tmp.tmpl || !tmp.css || !tmp.html || (toc && !tmp.toc)) {
        free(tmp.text);
        free(tmp.title);
        free(tmp.tmpl);
        free(tmp.css);
        free(tmp.html);
        free(tmp.toc);
        return NULL;
    }
    memcpy(tmp.text, text, len);
    tmp.text[len] = '\0';
    tmp.used = 1;
    tmp.kind = kind;
    tmp.len = len;
    tmp.opts = opts;
    tmp.theme = (kind == 2) ? theme : 0;
    tmp.age = ++g_cache_clock;

    cache_free_entry(victim);
    *victim = tmp;
    return victim;
}

char *md_render_html_ex(const char *text, size_t len, unsigned opts, char **toc_out)
{
    static const char empty[] = "";
    if (toc_out)
        *toc_out = NULL;
    if (!text) {
        text = empty;
        len = 0;
    }

    for (int i = 0; i < MD_CACHE_SLOTS; i++) {
        MdCacheEntry *e = &g_cache[i];
        if (cache_entry_matches(e, 1, text, len, opts, 0, "", "", "")) {
            char *copy = strdup(e->html ? e->html : "");
            if (copy) {
                g_cache_hits++;
                e->age = ++g_cache_clock;
                if (toc_out && e->toc_nonnull && e->toc)
                    *toc_out = strdup(e->toc);
                return copy;
            }
            break;
        }
    }

    g_cache_misses++;
    char *toc_local = NULL;
    char **toc_ptr = toc_out ? toc_out : &toc_local;
    char *html = render_html_ex_uncached(text, len, opts, toc_ptr);
    if (html) {
        cache_store(1, text, len, opts, 0, "", "", "", html, *toc_ptr);
        if (!toc_out)
            free(toc_local);
    }
    return html;
}

char *md_render_document_ex(const char *text, size_t len, const char *template_text,
                            const char *title, unsigned opts, int theme,
                            const char *extra_css)
{
    static const char empty[] = "";
    if (!text) {
        text = empty;
        len = 0;
    }
    const char *tn = (title && *title) ? title : "";
    const char *tmn = template_text ? template_text : "";
    const char *cn = (extra_css && *extra_css) ? extra_css : "";

    for (int i = 0; i < MD_CACHE_SLOTS; i++) {
        MdCacheEntry *e = &g_cache[i];
        if (cache_entry_matches(e, 2, text, len, opts, theme, tn, tmn, cn)) {
            char *copy = strdup(e->html ? e->html : "");
            if (copy) {
                g_cache_hits++;
                e->age = ++g_cache_clock;
                return copy;
            }
            break;
        }
    }

    g_cache_misses++;
    char *html = render_document_ex_uncached(text, len, template_text, title, opts, theme, extra_css);
    if (html)
        cache_store(2, text, len, opts, theme, tn, tmn, cn, html, NULL);
    return html;
}

char *md_render_document(const char *text, size_t len, const char *template_text,
                         const char *title)
{
    return md_render_document_ex(text, len, template_text, title, MD_OPT_DEFAULT,
                                 MD_THEME_LIGHT, NULL);
}

void md_render_free(char *s)
{
    free(s);
}
