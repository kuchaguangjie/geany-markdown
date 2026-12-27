#!/usr/bin/env bash
# Measure gcov line coverage of core/markdown_render.c with a deterministic render matrix.
# Usage: bash tests/coverage-core.sh [ROOT_DIR]   (defaults to repository root)
set -euo pipefail

ROOT="${1:-$(cd "$(dirname "$0")/.." && pwd)}"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/obj"

CFLAGS="--coverage -O0 -g -std=gnu99 -I$ROOT/core -I$ROOT/plugin -I$ROOT/vendor/md4c"
gcc $CFLAGS -c "$ROOT/core/markdown_render.c" -o "$WORK/obj/markdown_render.o"
gcc $CFLAGS -c "$ROOT/cli/md2html.c" -o "$WORK/obj/md2html.o"
gcc $CFLAGS -c "$ROOT/vendor/md4c/md4c.c" -o "$WORK/obj/md4c.o"
gcc $CFLAGS -c "$ROOT/vendor/md4c/md4c-html.c" -o "$WORK/obj/md4c-html.o"
gcc $CFLAGS -c "$ROOT/vendor/md4c/entity.c" -o "$WORK/obj/entity.o"
gcc --coverage "$WORK/obj/markdown_render.o" "$WORK/obj/md2html.o" "$WORK/obj/md4c.o" \
    "$WORK/obj/md4c-html.o" "$WORK/obj/entity.o" -o "$WORK/md2html"

cat > "$WORK/driver.c" <<'CEOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "markdown_render.h"
extern char *md_join_lines_text(const char *text, size_t len, size_t *out_len) __attribute__((weak));
int main(void) {
    const char *a = "# Title\n\n| a | b |\n|:-|--:|\n| 1 | 2 |\n\n- [x] done\n\n[^1] ref\n\n[^1]: note\n\n```python\ndef f():\n    return 'x' # c\n```\n";
    const char *b = "# Changed\n\nHello world\n";
    char *p = NULL;
    for (int i = 0; i < 4; i++) {
        p = md_render_html(a, strlen(a));
        if (p) md_render_free(p);
        p = md_render_html(a, strlen(a));
        if (p) md_render_free(p);
        p = md_render_html(b, strlen(b));
        if (p) md_render_free(p);
        p = md_render_document(b, strlen(b), NULL, "Doc");
        if (p) md_render_free(p);
        char *toc = NULL;
        p = md_render_html_ex(a, strlen(a), MD_OPT_DEFAULT | MD_OPT_TOC | MD_OPT_TOC_DEPTH(3), &toc);
        if (p) md_render_free(p);
        if (toc) free(toc);
        p = md_render_document_ex(a, strlen(a), NULL, "T", MD_OPT_DEFAULT, MD_THEME_DARK, "body{}");
        if (p) md_render_free(p);
        p = md_render_document_ex(a, strlen(a), "<body>@@markdown@@</body>", "T2", MD_OPT_DEFAULT, MD_THEME_LIGHT, NULL);
        if (p) md_render_free(p);
    }
    /* Exercise eviction and clear if cache API exists in this version */
    for (int i = 0; i < 12; i++) {
        char buf[64];
        int n = snprintf(buf, sizeof(buf), "# Evict case %d\n", i);
        p = md_render_html(buf, (size_t)n);
        if (p) md_render_free(p);
    }
    if (md_join_lines_text) {
        const char *spans[] = {
            "", "single line", "a   \n  b", "  first\n\t second\n\nthird",
            "   \n\t\n", "a\r\nb\r\nc", "\t\tx\ty\t\n z ",
            "line with trailing spaces        \n    line with leading spaces",
        };
        for (size_t i = 0; i < sizeof(spans) / sizeof(spans[0]); i++) {
            size_t ol = 0;
            char *r = md_join_lines_text(spans[i], strlen(spans[i]), &ol);
            if (r) free(r);
        }
        size_t zero_len = 123;
        char *rnull = md_join_lines_text(NULL, 0, &zero_len);
        if (rnull) free(rnull);
        size_t dummy_len = 0;
        char *r2 = md_join_lines_text(NULL, 5, &dummy_len);
        if (r2) free(r2);
        char *r3 = md_join_lines_text("abc\ndef", 7, NULL);
        if (r3) free(r3);
        char *bigline = (char *)malloc(2048);
        if (bigline) {
            memset(bigline, 'x', 2000); bigline[2000] = ' '; bigline[2001] = '\0';
            size_t bl = strlen(bigline); bigline[bl] = '\n';
            for (int k = 0; k < 10; k++) bigline[bl + 1 + k] = ' ';
            size_t tot = bl + 11;
            bigline[tot] = 'y'; bigline[tot + 1] = '\0';
            size_t gl = 0;
            char *rj = md_join_lines_text(bigline, strlen(bigline), &gl);
            if (rj) free(rj);
            free(bigline);
        }
    }
    return 0;
}
CEOF
gcc $CFLAGS "$WORK/driver.c" "$WORK/obj/markdown_render.o" "$WORK/obj/md4c.o" \
    "$WORK/obj/md4c-html.o" "$WORK/obj/entity.o" -o "$WORK/driver"
"$WORK/driver"

flagsets=(
  ""
  "--standalone"
  "--standalone --toc --theme dark"
  "--standalone --theme light --no-gfm"
  "--allow-html --toc --toc-depth 1"
  "--no-highlight --toc-depth 6"
  "--no-toc --standalone"
  "--toc-depth 4 --toc"
  "--toc --no-toc --standalone"
  "--no-toc --toc --standalone"
  "--standalone --theme auto --toc"
)
CASES_DIR="${CASES_DIR:-$ROOT/tests/cases}"
for md in "$CASES_DIR"/*.md; do
  for fl in "${flagsets[@]}"; do
    # shellcheck disable=SC2086
    "$WORK/md2html" $fl "$md" >/dev/null 2>&1 || true
  done
done

python3 - "$WORK/md2html" <<'PY'
import subprocess, sys
binp = sys.argv[1]
strs = [
    "",
    "---\ntitle: 'Q & A'\ntoc: false\n---\n# A\n\n## B\n\n### C\n",
    '---\ntitle: "Double"\ntoc: yes\n...\nbody\n',
    "---\ntitle: 1\ntoc: off\n...\n",
    '---\ntitle: ""\ntoc: 1\n---\n# x',
    "---\ntitle: unclosed\n",
    "---\r\ntitle: CRLF\r\ntoc: true\r\n---\r\n# H\r\n",
    "# !!!\n\n# :smile:\n\n# 🎉\n\n# section\n\n# section-2\n\n# !!!\n",
    "<h2 id='keep' class='c'>Hi</h2>\n<h3 class='x' data-a='q>r'>T</h3>\n",
    '<h1 id="dup">A</h1><h2 id="dup">B</h2><h3 id="fn-1">C</h3>',
    "# <em>Italic</em> &amp; &#x1F600; &unknown; &#65; &#xZZ;\n",
    "# " + "x"*300 + "\n# " + "x"*300 + "\n",
    "| l | c | r | n |\n|:-|:-:|-:|---|\n| 1 | 2 | 3 | 4 |\n",
    "ref[^a] and again[^a]\n\n[^a]: footnote text\n\n[TOC]\n",
    "# fn-1\n\nref[^1]\n\n[^1]: note\n",
    "# fnref-1-1\n\nref[^1]\n\n[^1]: note\n",
    '```c\n/* multi\nline */ "str" \'c\' // line\n#undef\n```\n',
    "```yaml\n# c\na: true\ns: 'v'\n```\n```css\n/*c*/ a { color: 'x'; }\n```\n",
    "```diff\n@@ -1 +1 @@\n+a\n-b\nctx\n```\n```markdown\n`c` TODO <!-- x -->\n```\n",
    "```xml\n<!-- x --> <a b='c'>t</a>\n```\n```sql\n-- c\nSELECT 'x' FROM t; /* z */\n```\n",
    '<a href="javascript:alert(1)" src=\'javascript:x\'>x</a>\n',
    "<pre><code class=\"language-c\" style=\"x\">int a;</code></pre>",
    "<pre><code class=\"language-xyz\">unknown lang</code></pre>",
    "<pre><code>plain</code></pre>",
]
inputs = [s.encode('utf-8') if isinstance(s, str) else s for s in strs]
inputs.append(b"\xef\xbb\xbf---\ntitle: bom\n---\n# Hi")
inputs.append(b"# \x80\xff\xfe broken utf8\n")
flagsets = [
    [], ["--allow-html", "--toc"], ["--standalone", "--toc", "--theme", "dark"],
    ["--standalone", "--no-gfm", "--no-highlight"], ["--no-toc", "--standalone"],
    ["--toc-depth", "1"], ["--toc-depth", "5", "--standalone", "--toc"],
    ["--no-gfm", "--allow-html", "--standalone", "--theme", "dark", "--toc"],
]
for data in inputs:
    for fl in flagsets:
        subprocess.run([binp] + fl, input=data, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
PY

gcov_out=$(cd "$WORK/obj" && gcov -o "$WORK/obj" "$ROOT/core/markdown_render.c")
echo "$gcov_out" | grep -A2 "File.*markdown_render.c" || true
pct=$(echo "$gcov_out" | awk '/File.*markdown_render\.c/{f=1; next} f && /Lines executed:/{sub(/Lines executed:/,""); sub(/%.*/,""); print; exit}')
total=$(echo "$gcov_out" | awk '/File.*markdown_render\.c/{f=1; next} f && /Lines executed:/{sub(/.* of /,""); print; exit}')
echo "CORE_LINE_COVERAGE=${pct}% of ${total} lines"
