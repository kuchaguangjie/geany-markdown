#!/usr/bin/env bash
# Golden tests: compare output of tests/cases/<name>.md byte-for-byte with tests/cases/<name>.html.
# Also verifies CLI flags, options, exit codes, plugin source invariants, and packaging behavior.
set -u
cd "$(dirname "$0")/.."
BIN=./bin/md2html
fail=0
pass=0

ok()   { pass=$((pass + 1)); }
bad()  { fail=$((fail + 1)); echo "FAIL $1"; }

has()   { printf '%s' "$2" | grep -qF -- "$3" && ok || bad "$1: missing $(printf '%q' "$3")"; }
hasnt() { printf '%s' "$2" | grep -qF -- "$3" && bad "$1: unexpected $(printf '%q' "$3")" || ok; }

for md in tests/cases/*.md; do
    base="${md%.md}"
    exp="${base}.html"
    if [ ! -f "$exp" ]; then
        echo "SKIP $md (missing $exp)"
        continue
    fi
    out=$("$BIN" "$md")
    if [ "$out" = "$(cat "$exp")" ]; then
        ok
    else
        bad "$md"
        diff <(printf '%s\n' "$out") "$exp" | head -20
    fi
done

# --- R1 GFM ---
gfm=$(printf '| a | b |\n|---|---|\n| 1 | 2 |\n\n- [ ] todo\n\n~~del~~ www.example.com\n')
gfm_out=$(printf '%s' "$gfm" | "$BIN")
has   gfm-table   "$gfm_out" "<table>"
has   gfm-task    "$gfm_out" 'type="checkbox"'
has   gfm-strike  "$gfm_out" "<del>del</del>"
nogfm=$(printf '%s' "$gfm" | "$BIN" --no-gfm)
hasnt nogfm-table "$nogfm" "<table>"
hasnt nogfm-task  "$nogfm" 'type="checkbox"'

# --- R2 TOC / anchors ---
toc=$(printf '# A\n\n## B\n\n## B\n\n[TOC]\n' | "$BIN" --toc)
has toc-nav  "$toc" '<nav class="toc">'
has toc-id   "$toc" 'id="a"'
has toc-dup  "$toc" 'id="b-2"'
has toc-frag "$(printf '# A\n\n## B\n\n[TOC]\n' | "$BIN")" '<nav class="toc">'
cjk=$(printf '# 中文标题\n' | "$BIN")
has cjk-id   "$cjk" 'id="中文标题"'

# --- R3 HTML sanitization ---
raw=$(printf '<script>alert(1)</script>\n')
hasnt safe-script   "$(printf '%s' "$raw" | "$BIN")" "<script>"
allow=$(printf '%s' "$raw" | "$BIN" --allow-html)
has   allow-script  "$allow" "<script>"
js=$(printf '[x](javascript:alert(1))\n' | "$BIN")
has   js-escaped    "$js" 'javascript&#58;'
title=$(printf '# x\n' | "$BIN" --standalone --title '<b>t</b>')
has   title-escape "$title" '&lt;b&gt;t&lt;/b&gt;'

# --- R4 code highlighting ---
code=$(printf '```c\nint main(void){ return "x"; } // c\n```\n')
out=$("$BIN" <<< "$code")
has   hl-lang  "$out" 'class="language-c"'
has   hl-kw    "$out" 'tok-kw'
has   hl-str   "$out" 'tok-str'
has   hl-com   "$out" 'tok-com'
nohl=$(printf '%s' "$code" | "$BIN" --no-highlight)
has   nohl-lang "$nohl" 'class="language-c"'
hasnt nohl-tok  "$nohl" 'tok-'

# --- R5 theme / CSS / template ---
light=$("$BIN" --standalone tests/cases/01-headings.md)
dark=$("$BIN" --standalone --theme dark tests/cases/01-headings.md)
[ "$light" != "$dark" ] && ok || bad "theme: light and dark outputs are identical"
has light-css "$light" '<!DOCTYPE html>'
hasnt light-tok "$light" '@@markdown@@'
tmpl=$(mktemp)
printf '<html><body><p>prefix</p></body></html>' > "$tmpl"
has custom-tmpl "$("$BIN" --standalone --template "$tmpl" tests/cases/01-headings.md)" '<h1'
cssf=$(mktemp)
printf 'body { color: #123456; }\n' > "$cssf"
has css-extra "$("$BIN" --standalone --css "$cssf" tests/cases/01-headings.md)" '#123456'

# --- R6 exit codes ---
if "$BIN" --bogus >/dev/null 2>&1; then bad "unknown flag should exit 2"; else
  "$BIN" --bogus >/dev/null 2>&1; [ $? -eq 2 ] && ok || bad "unknown flag exit code != 2"
fi
if "$BIN" tests/cases/__missing__.md >/dev/null 2>&1; then bad "missing input should fail"; else ok; fi
"$BIN" --help >/dev/null && ok || bad "--help failed"

# --- Temp directory and background process cleanup ---
TMPD=$(mktemp -d)
WATCH_PID=""
cleanup() {
    if [ -n "${WATCH_PID:-}" ]; then
        kill "$WATCH_PID" 2>/dev/null || true
        wait "$WATCH_PID" 2>/dev/null || true
    fi
    rm -rf "$TMPD"
}
trap cleanup EXIT

expect_rc() { # name expected_rc cmd...
    local name="$1" want="$2" rc
    shift 2
    "$@" >/dev/null 2>&1
    rc=$?
    [ "$rc" -eq "$want" ] && ok || bad "$name: exit rc=$rc, expected $want"
}

# --- P1 idempotency (rendering the same input twice yields identical output) ---
for f in tests/cases/10-toc.md tests/cases/18-slug-section-collision.md tests/cases/16-highlight-diff-markdown.md; do
    r1=$("$BIN" --toc --standalone --theme dark "$f")
    r2=$("$BIN" --toc --standalone --theme dark "$f")
    [ "$r1" = "$r2" ] && ok || bad "idempotency: $f rendered differently across two runs"
done
mix=$(printf -- '---\ntitle: Mix\ntoc: true\n---\n# A\n\n| x | y |\n|---|---|\n| 1 | 2 |\n\n### 深\n```rust\nlet s = "a"; // c\n```\n')
m1=$(printf '%s' "$mix" | "$BIN" --standalone --toc)
m2=$(printf '%s' "$mix" | "$BIN" --standalone --toc)
[ "$m1" = "$m2" ] && ok || bad "idempotency: mixed input rendered differently across two runs"

# --- P5.1 additional highlight languages (rust/java/css/sql/yaml/xml/diff/markdown) ---
check_lang() { # lang snippet
    local lang="$1" snip="$2" out
    out=$(printf '```%s\n%s\n```\n' "$lang" "$snip" | "$BIN")
    has "hl-$lang-cls"  "$out" "class=\"language-$lang\""
    has "hl-$lang-kw"   "$out" 'class="tok-kw"'
    has "hl-$lang-str"  "$out" 'class="tok-str"'
    has "hl-$lang-com"  "$out" 'class="tok-com"'
}
check_lang rust     'fn main() { let s = "x"; // c
}'
check_lang java     'class A { String s = "x"; // c
}'
check_lang css      '/* c */ a { color: red; content: "x"; }'
check_lang sql      '-- c
select '\''x'\'' from t;'
check_lang yaml     '# c
key: "v"
on: true'
check_lang xml      '<!-- c -->
<tag xml="1.0">t</tag>'
check_lang diff     '@@ -1 +1 @@
-old
+new'
check_lang markdown '<!-- c --> `code` TODO'

newhl=$(printf '```rust\nfn a() {}\n```\n\n```java\nclass B {}\n```\n\n```css\na { color: red; }\n```\n\n```sql\nselect 1;\n```\n\n```yaml\na: true\n```\n\n```xml\n<a/>\n```\n\n```diff\n+x\n```\n\n```markdown\n`c`\n```\n')
has   hl-alias-lang "$(printf '```rs\nlet x = 1;\n```\n' | "$BIN")" 'class="language-rs"'
has   hl-alias-kw   "$(printf '```rs\nlet x = 1;\n```\n' | "$BIN")" 'tok-kw'
nohl_new=$(printf '%s' "$newhl" | "$BIN" --no-highlight)
hasnt nohl-new-tok  "$nohl_new" 'tok-'
has   nohl-new-cls  "$nohl_new" 'class="language-sql"'
bad_tok_cls=$(printf '%s' "$newhl" | "$BIN" | grep -o 'class="tok-[^"]*"' | grep -vE '^class="tok-(kw|str|com)"$' || true)
[ -z "$bad_tok_cls" ] && ok || bad "highlight used classes outside tok-kw/str/com: $bad_tok_cls"

# --- P5.2 heading slug boundaries ---
has slug-emoji-fallback "$(printf '# 🎉\n' | "$BIN")" '<h1 id="section">'
has slug-cjk-punct-fb   "$(printf '## ！！！？？？\n' | "$BIN")" 'id="section"'
has slug-ascii-punct-fb  "$(printf '# --- === ***\n' | "$BIN")" 'id="section"'
has slug-punct-entity-fb "$(printf '# &amp; &lt; &#x1F600;\n' | "$BIN")" 'id="section"'
raw_h=$(printf '<h2 id="custom" class="c">已有</h2>\n\n<h3 id="keep2">Keep</h3>\n')
got_h=$(printf '%s' "$raw_h" | "$BIN" --allow-html)
has   exist-id-raw1 "$got_h" '<h2 id="custom" class="c">已有</h2>'
has   exist-id-raw2 "$got_h" '<h3 id="keep2">Keep</h3>'
id_cnt=$(printf '%s' "$got_h" | grep -o 'id="' | wc -l | tr -d ' ')
[ "$id_cnt" = "2" ] && ok || bad "existing id duplicated/lost (id count=$id_cnt): $got_h"
doc_h=$(printf '%s\n' "$raw_h" | "$BIN" --allow-html --toc --standalone --toc-depth 3)
has exist-id-toc1 "$doc_h" 'href="#custom"'
has exist-id-toc2 "$doc_h" 'href="#keep2"'
attr_h=$(printf '<h2 class="lead">属性标题</h2>\n' | "$BIN" --allow-html)
has attr-id-added "$attr_h" '<h2 id="属性标题" class="lead">'
long_title=$(printf '超长标题文字%.0s' {1..20})
long_out=$(printf '# %s\n\n# %s\n' "$long_title" "$long_title" | "$BIN")
has slug-long-full  "$long_out" "id=\"$long_title\""
has slug-long-dedup "$long_out" "id=\"$long_title-2\""

# --- P5.3 / P11 TOC depth (--toc-depth N, 1-6, default 2) ---
deep=$(printf '# H1\n\n## H2\n\n### H3\n\n#### H4\n\n##### H5\n\n###### H6\n')
d_def=$(printf '%s' "$deep" | "$BIN" --toc --standalone)
has   td-def-h2      "$d_def" 'href="#h2"'
hasnt td-def-no-h3   "$d_def" 'href="#h3"'
hasnt td-def-no-h4   "$d_def" 'href="#h4"'
has   td-def-h3-id   "$d_def" '<h3 id="h3">'
d_exp3=$(printf '%s' "$deep" | "$BIN" --toc --standalone --toc-depth 3)
has   td-exp3-h3     "$d_exp3" 'href="#h3"'
d2=$(printf '%s' "$deep" | "$BIN" --toc --standalone --toc-depth 2)
has   td2-h2         "$d2" 'href="#h2"'
hasnt td2-no-h3      "$d2" 'href="#h3"'
has   td2-h3-id      "$d2" '<h3 id="h3">'
d1=$(printf '%s' "$deep" | "$BIN" --toc --standalone --toc-depth 1)
has   td1-h1         "$d1" 'href="#h1"'
hasnt td1-no-h2      "$d1" 'href="#h2"'
d6=$(printf '%s' "$deep" | "$BIN" --toc --standalone --toc-depth 6)
has   td6-h6         "$d6" 'href="#h6"'
dfrag=$(printf '[TOC]\n\n# A\n\n## B\n\n### C\n' | "$BIN" --toc-depth 2)
has   td-frag-nav    "$dfrag" '<nav class="toc">'
has   td-frag-h2     "$dfrag" 'href="#b"'
hasnt td-frag-no-h3  "$dfrag" 'href="#c"'
has   td-frag-h3-id  "$dfrag" '<h3 id="c">'
expect_rc td-depth-0    2 "$BIN" --toc-depth 0
expect_rc td-depth-7    2 "$BIN" --toc-depth 7
expect_rc td-depth-neg  2 "$BIN" --toc-depth -1
expect_rc td-depth-abc  2 "$BIN" --toc-depth abc
expect_rc td-depth-frac 2 "$BIN" --toc-depth 2.5
expect_rc td-depth-miss 2 "$BIN" --toc-depth

# --- P5.4 YAML front matter ---
fm_doc=$(printf -- '---\ntitle: X\ntoc: true\n---\n# 标题一\n\n## 小节\n')
fm_html=$(printf '%s' "$fm_doc" | "$BIN" --standalone)
has fm-title-tag      "$fm_html" '<title>X</title>'
has fm-toc-on         "$fm_html" '<nav class="toc">'
has fm-body-heading   "$fm_html" '<h1 id="标题一">标题一</h1>'
hasnt fm-no-leak-txt  "$fm_html" 'title:'
hasnt fm-no-leak-hr   "$fm_html" '<hr>'
fm_esc=$(printf -- '---\ntitle: A & "B" <C>\n---\n正文\n' | "$BIN" --standalone)
has fm-title-escaped  "$fm_esc" '<title>A &amp; &quot;B&quot; &lt;C&gt;</title>'
fm_q=$(printf -- '---\ntitle: "Quoted # title"\n---\n正文\n' | "$BIN" --standalone)
has fm-title-quoted   "$fm_q" '<title>Quoted # title</title>'
fm_cli_t=$(printf -- '---\ntitle: FM Title\n---\n正文\n' | "$BIN" --standalone --title 'CLI Title')
has fm-cli-title-prio "$fm_cli_t" '<title>CLI Title</title>'
tmpl2="$TMPD/tmpl.html"
printf '<html><head><title>@@title@@</title></head><body>@@toc@@|@@markdown@@</body></html>' > "$tmpl2"
fm_tmpl=$(printf -- '---\ntitle: 自定义 <模板>\ntoc: true\n---\n# T\n' | "$BIN" --standalone --template "$tmpl2")
has fm-tmpl-title     "$fm_tmpl" '<title>自定义 &lt;模板&gt;</title>'
has   fm-tmpl-toc     "$fm_tmpl" '<nav class="toc">'
hasnt fm-tmpl-no-ph   "$fm_tmpl" '@@title@@'
fm_toc_false=$(cat tests/cases/22-frontmatter-toc-false.md | "$BIN" --standalone --toc)
hasnt fm-toc-false-no "$fm_toc_false" '<nav class="toc">'
has   fm-toc-false-ti "$fm_toc_false" '<title>无目录文档</title>'
hasnt fm-toc-false-le "$fm_toc_false" 'toc:'
fm_dots=$(printf -- '---\ntitle: Ellipsis\n...\n\n内容\n' | "$BIN" --standalone)
has   fm-dots-title   "$fm_dots" '<title>Ellipsis</title>'
hasnt fm-dots-leak    "$fm_dots" 'title:'
fm_unclosed=$("$BIN" --standalone tests/cases/21-frontmatter-unclosed.md)
has   fm-unclosed-hr  "$fm_unclosed" '<hr>'
has   fm-unclosed-tt  "$fm_unclosed" '<title>Markdown Preview</title>'
has   fm-unclosed-txt "$fm_unclosed" 'title: 没有结束行'
nofm=$("$BIN" --standalone tests/cases/06-blockquote.md)
has   nofm-default-tt "$nofm" '<title>Markdown Preview</title>'
has   nofm-mid-hr     "$nofm" '<hr>'

# --- P5.5 file output --out, --watch, and --help ---
out_f="$TMPD/out-standalone.html"
"$BIN" --standalone --toc --theme dark --out "$out_f" tests/cases/10-toc.md
[ -s "$out_f" ] && ok || bad "--out standalone file missing or empty"
exp_std=$("$BIN" --standalone --toc --theme dark tests/cases/10-toc.md)
got_f=$(cat "$out_f")
[ "$got_f" = "$exp_std" ] && ok || bad "--out content differs from stdout"
out_f2="$TMPD/out-frag.html"
"$BIN" --out "$out_f2" tests/cases/07-table.md
exp_frag=$(cat tests/cases/07-table.html)
got_f2=$(cat "$out_f2")
[ "$got_f2" = "$exp_frag" ] && ok || bad "--out fragment content differs from golden"
expect_rc out-bad-dir 1 "$BIN" --out "$TMPD/no-such-dir/x.html" tests/cases/01-headings.md
expect_rc out-no-arg   2 "$BIN" --out

expect_rc watch-no-out     2 "$BIN" --watch tests/cases/01-headings.md
expect_rc watch-no-input   2 "$BIN" --watch --out "$TMPD/w-none.html"
expect_rc watch-missing-in 1 "$BIN" --watch --out "$TMPD/w-miss.html" "$TMPD/no-input.md"

w_in="$TMPD/watch.md"
w_out="$TMPD/watch.html"
printf '# First Version\n' > "$w_in"
"$BIN" --watch --out "$w_out" "$w_in" >/dev/null 2>&1 &
WATCH_PID=$!
for _ in $(seq 1 30); do [ -s "$w_out" ] && break; sleep 0.1; done
w_first=$(cat "$w_out" 2>/dev/null || true)
has watch-initial "$w_first" '<h1 id="first-version">First Version</h1>'
printf '# Second Changed Content\n' > "$w_in"
for _ in $(seq 1 40); do
    grep -qF 'Second Changed Content' "$w_out" 2>/dev/null && break
    sleep 0.1
done
w_second=$(cat "$w_out" 2>/dev/null || true)
has   watch-updated   "$w_second" '<h1 id="second-changed-content">Second Changed Content</h1>'
hasnt watch-old-gone  "$w_second" 'id="first-version"'
kill "$WATCH_PID" 2>/dev/null || true
wait "$WATCH_PID" 2>/dev/null || true
WATCH_PID=""

help_out=$("$BIN" --help)
for flag in --standalone --template --title --theme --css --toc --no-toc --toc-depth --no-gfm --allow-html --no-highlight --out --watch --version; do
    has "help-$flag" "$help_out" "$flag"
done

has help-depth-default2 "$help_out" 'default: 2'

# --- Section 1: legacy API and core libc-only build check (no glib/GTK linkage) ---
cat > "$TMPD/legacy_api_test.c" <<'EOF'
#include <string.h>
#include "markdown_render.h"
int main(void) {
    const char *md = "# Hi\n\n**bold** and `code`\n";
    char *a = md_render_html(md, strlen(md));
    char *b = md_render_document(md, strlen(md), NULL, "T");
    int ok = a && b && strstr(a, "<strong>bold</strong>") != 0 &&
             strstr(b, "<title>T</title>") != 0 && strstr(b, "<!DOCTYPE html>") != 0;
    md_render_free(a);
    md_render_free(b);
    return ok ? 0 : 1;
}
EOF
if ${CC:-cc} -Icore -Ivendor/md4c -std=gnu99 -Wall -Wextra -o "$TMPD/legacy_api_test" \
    "$TMPD/legacy_api_test.c" core/markdown_render.c vendor/md4c/md4c.c \
    vendor/md4c/md4c-html.c vendor/md4c/entity.c >"$TMPD/cc.log" 2>&1 && "$TMPD/legacy_api_test"; then
    ok
else
    bad "legacy API (md_render_html/md_render_document) libc-only build/run failed"
    cat "$TMPD/cc.log"
fi

# --- P1-P4 plugin source invariant checks (static verification without GTK) ---
# P1: no nested main loop; update_handle cleared without self-removal; set_markdown deduplicates text
if grep -q 'gtk_main_iteration' plugin/*.c; then bad "P1: gtk_main_iteration still used in plugin/*.c"; else ok; fi
if grep -q 'gtk_events_pending' plugin/*.c; then bad "P1: gtk_events_pending loop still used in plugin/*.c"; else ok; fi
upd_fn=$(awk '/^markdown_viewer_update_view\(MarkdownViewer \*self\)/,/^}/' plugin/viewer.c)
has   p1-upd-handle-zero "$upd_fn" 'self->priv->update_handle = 0'
hasnt p1-upd-no-self-rem "$upd_fn" 'g_source_remove(self->priv->update_handle)'
setmd_fn=$(awk '/^markdown_viewer_set_markdown\(MarkdownViewer \*self/,/^}/' plugin/viewer.c)
has   p1-setmd-dedup     "$setmd_fn" 'strcmp(self->priv->text->str, new_text) == 0'
has   p1-scroll-idle     "$(tr -s ' \t\n' ' ' < plugin/viewer.c)" 'g_idle_add(restore_scroll_idle'

# P2: conf.c dialog writes [render] keys; viewer.c reads the same keys
conf_src=$(tr -s ' \t\n' ' ' < plugin/conf.c)
has   p2-conf-theme-key   "$conf_src" '"render", "theme"'
has   p2-conf-gfm-key     "$conf_src" '"render", "gfm"'
has   p2-conf-html-key    "$conf_src" '"render", "allow_html"'
has   p2-conf-combo       "$conf_src" 'gtk_combo_box_text_new'
has   p2-conf-gfm-wid     "$conf_src" 'widgets.gfm_check'
has   p2-conf-html-wid    "$conf_src" 'widgets.allow_html_check'
has   p2-dialog-set-theme "$conf_src" '"theme", theme_str'
has   p2-dialog-set-gfm   "$conf_src" '"gfm", gfm_on'
has   p2-dialog-set-html  "$conf_src" '"allow-html", allow_html_on'
viewer_src=$(tr -s ' \t\n' ' ' < plugin/viewer.c)
has   p2-viewer-use-gfm   "$viewer_src" 'markdown_config_get_bool(self->priv->conf, "gfm", TRUE)'
has   p2-viewer-use-html  "$viewer_src" 'markdown_config_get_bool(self->priv->conf, "allow_html", FALSE)'
has   p2-viewer-use-theme "$viewer_src" 'markdown_config_get_str(self->priv->conf, "theme", "auto")'

# P3: scroll sync and save refresh
plugin_src=$(tr -s ' \t\n' ' ' < plugin/plugin.c)
has   p3-scroll-js-api    "$viewer_src" 'webkit_web_view_evaluate_javascript'
has   p3-scroll-js-expr   "$viewer_src" 'window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight))'
has   p3-scroll-sync-cfg  "$conf_src" '"scroll-sync", "ScrollSync"'
has   p3-scroll-sync-key  "$conf_src" '"render", "scroll_sync"'
has   p3-scroll-def-true  "$conf_src" 'scroll_sync=true'
has   p3-scroll-read-use  "$plugin_src" 'markdown_config_get_bool(conf, "scroll_sync", TRUE)'
has   p3-editor-firstline "$plugin_src" 'SCI_GETFIRSTVISIBLELINE'
has   p3-editor-totlines  "$plugin_src" 'SCI_GETLINECOUNT'
has   p3-save-signal      "$plugin_src" '"document-save"'
has   p3-save-now         "$plugin_src" 'markdown_viewer_update_now(viewer)'

# P4: export shares md_render_document_ex with md2html --standalone and defaults to <basename>.html
has   p4-export-doc-ex    "$viewer_src" 'md_render_document_ex'
exp_fn=$(awk '/markdown_viewer_get_export_html\(MarkdownViewer \*self\)/,/^}/' plugin/viewer.c)
has   p4-export-fn-shared "$exp_fn" 'md_render_document_ex'
exp_fn=$(printf '%s' "$exp_fn" | tr -s ' \t\n' ' ')
has   p4-export-fn-css    "$exp_fn" 'NULL, NULL, opts, theme, extra_css)'
has   p4-plugin-export    "$plugin_src" 'markdown_viewer_get_export_html(viewer)'
has   p4-default-basename "$plugin_src" 'g_path_get_basename'
has   p4-default-ext      "$plugin_src" 'g_strconcat(base, ".html", NULL)'
has   p4-default-ch-name  "$plugin_src" 'gtk_file_chooser_set_current_name'

# --- P7 preview copy / select-all and context menu ---
has   p7-exec-cmd         "$viewer_src" 'webkit_web_view_execute_editing_command'
has   p7-cmd-copy         "$viewer_src" 'WEBKIT_EDITING_COMMAND_COPY'
has   p7-cmd-selall       "$viewer_src" 'WEBKIT_EDITING_COMMAND_SELECT_ALL'
has   p7-ctrl-mask        "$viewer_src" 'GDK_CONTROL_MASK'
hasnt p10-no-outer-focus  "$viewer_src" 'gtk_widget_is_focus'
has   p7-ctx-menu         "$viewer_src" '"context-menu"'
has   p7-ctx-copy-item    "$viewer_src" '"Copy"'
has   p7-ctx-selall-item  "$viewer_src" '"Select All"'
has   p7-ctx-sensitive   "$viewer_src" 'gtk_widget_set_sensitive'
init_fn=$(awk '/md_plugin_init\(GeanyPlugin \*plugin/,/^}/' plugin/plugin.c)
has   p7-keypress-in-init "$init_fn" '"key-press-event"'
has   p7-keypress-cb-init "$init_fn" 'on_viewer_key_press'
has   p7-keypress-gconn   "$init_fn" 'g_signal_connect(viewer, "key-press-event"'

# --- P8 TOC toggle and depth (CLI --no-toc / --toc override plus config source checks) ---
toc_doc=$(printf '# H1\n\n[TOC]\n\n## H2\n\n### H3\n')
nt_frag=$(printf '%s' "$toc_doc" | "$BIN" --no-toc)
hasnt p8-no-toc-frag-nav  "$nt_frag" '<nav class="toc">'
has   p8-no-toc-keeps-id  "$nt_frag" '<h3 id="h3">'
nt_tmpl="$TMPD/p8-toc-tmpl.html"
printf '<html><head><title>@@title@@</title></head><body>@@toc@@<main>@@markdown@@</main></body></html>' > "$nt_tmpl"
nt_full=$(printf '%s' "$toc_doc" | "$BIN" --standalone --no-toc --template "$nt_tmpl")
hasnt p8-no-toc-no-nav    "$nt_full" '<nav class="toc">'
hasnt p8-no-toc-no-atph   "$nt_full" '@@toc@@'
has   p8-no-toc-main      "$nt_full" '<main><h1'
nt_def=$(printf '%s' "$toc_doc" | "$BIN" --standalone --no-toc --theme dark)
hasnt p8-def-tmpl-no-nav  "$nt_def" '<nav class="toc">'
hasnt p8-def-tmpl-no-at   "$nt_def" '@@toc@@'
o_a=$(printf '%s' "$toc_doc" | "$BIN" --standalone --toc --no-toc)
o_b=$(printf '%s' "$toc_doc" | "$BIN" --standalone --no-toc --toc)
hasnt p8-then-notoc-off   "$o_a" '<nav class="toc">'
has   p8-notoc-then-toc   "$o_b" '<nav class="toc">'
fm_notoc=$(printf -- '---\ntitle: T\ntoc: true\n---\n# H\n' | "$BIN" --standalone --no-toc)
hasnt p8-notoc-over-fm    "$fm_notoc" '<nav class="toc">'
has   p8-help-no-toc      "$help_out" '--no-toc'
d2_cli=$(printf '%s' "$toc_doc" | "$BIN" --toc --toc-depth 2)
has   p8-td2-cli-h2       "$d2_cli" 'href="#h2"'
hasnt p8-td2-cli-no-h3    "$d2_cli" 'href="#h3"'
has   p8-td2-cli-h3id     "$d2_cli" '<h3 id="h3">'

has   p8-conf-toc-key     "$conf_src" '"render", "toc"'
has   p8-conf-td-key      "$conf_src" '"render", "toc_depth"'
has   p8-conf-toc-label   "$conf_src" 'Show TOC'
has   p8-conf-td-label    "$conf_src" 'TOC depth'
has   p8-conf-spin        "$conf_src" 'gtk_spin_button_new_with_range'
has   p8-conf-toc-wid     "$conf_src" 'widgets.toc_check'
has   p8-conf-td-wid      "$conf_src" 'widgets.toc_depth_spin'
has   p8-dlg-set-toc      "$conf_src" '"toc", toc_on'
has   p8-dlg-set-td       "$conf_src" '"toc-depth", (guint) toc_depth'
has   p8-view-read-toc    "$viewer_src" 'markdown_config_get_bool(self->priv->conf, "toc", TRUE)'
has   p8-view-read-td     "$viewer_src" 'markdown_config_get_int(self->priv->conf, "toc_depth", 2)'
has   p8-view-depth-opt   "$viewer_src" 'MD_OPT_TOC_DEPTH(toc_depth)'
has   p8-view-notoc-opt   "$viewer_src" 'MD_OPT_NO_TOC'
hasnt p8-view-no-hardcode "$viewer_src" 'opts = MD_OPT_HIGHLIGHT | MD_OPT_TOC'

# --- P9 install and release (Makefile and install.sh exercised in isolated temp dirs) ---
has p9-makefile-install-target "$(cat Makefile)" 'install: $(PLUGIN)'
has p9-makefile-uninstall-target "$(cat Makefile)" 'uninstall:'
has p9-install-sh-set-e "$(grep '^set -e' install.sh || true)" 'set -e'
[ -x install.sh ] && ok || bad "install.sh should be executable (chmod +x)"
expect_rc install-sh-help 0 bash install.sh --help
expect_rc install-sh-bad-arg 2 bash install.sh --bogus-flag

# Snapshot real home Geany config files to prove tests never touch them
REAL_HOME="$(cd ~ && pwd)"
real_conf_before=""
for f in "$REAL_HOME/.config/geany/geany.conf" "$REAL_HOME/.config/geany/session.conf"; do
    if [ -f "$f" ]; then
        real_conf_before="$real_conf_before$(sha256sum "$f")"
    else
        real_conf_before="$real_conf_before:absent:$f"
    fi
done

pkg_tree="$TMPD/pkg-tree"
fake_home="$TMPD/pkg-home"
mkdir -p "$pkg_tree" "$fake_home/.config/geany"
cp -r Makefile install.sh core cli plugin vendor "$pkg_tree/"
# Pre-seed a newer build/markdown.so so make plugin is up to date without needing GTK headers
mkdir -p "$pkg_tree/build"
printf 'placeholder markdown.so for packaging test\n' > "$pkg_tree/build/markdown.so"
touch "$pkg_tree/build/markdown.so"

cat > "$fake_home/.config/geany/geany.conf" <<'EOF'
[geany]
load_plugins_dummy=0

[plugins]
load_plugins=false
active_plugins=other.so;foo.so

[files]
keep=123
EOF
cat > "$fake_home/.config/geany/session.conf" <<'EOF'
[ui]
sidebar=1
EOF

mk_out=$(make -C "$pkg_tree" install PREFIX="$TMPD/gm-make" 2>&1)
[ -f "$TMPD/gm-make/lib/geany/plugins/markdown.so" ] && ok || bad "make install did not install markdown.so into \$(PREFIX)/lib/geany/plugins/"
has p9-make-install-path  "$mk_out" "lib/geany/plugins"
has p9-make-print-cpath   "$mk_out" 'custom_plugin_path='
has p9-make-print-active  "$mk_out" 'active_plugins='
has p9-make-print-load    "$mk_out" 'load_plugins=true'
make -C "$pkg_tree" uninstall PREFIX="$TMPD/gm-make" >/dev/null 2>&1 || true
[ ! -e "$TMPD/gm-make/lib/geany/plugins/markdown.so" ] && ok || bad "make uninstall did not remove markdown.so"

gm_prefix="$TMPD/gmtest"
sh_out=$(env -u XDG_CONFIG_HOME HOME="$fake_home" bash "$pkg_tree/install.sh" --prefix "$gm_prefix" 2>&1)
sh_rc=$?
[ "$sh_rc" -eq 0 ] && ok || { bad "install.sh exited rc=$sh_rc"; printf '%s\n' "$sh_out"; }
[ -f "$gm_prefix/lib/geany/plugins/markdown.so" ] && ok || bad "install.sh did not install markdown.so to --prefix"

g_conf="$fake_home/.config/geany/geany.conf"
s_conf="$fake_home/.config/geany/session.conf"
for f in "$g_conf" "$s_conf"; do
    has "p9-conf-load-$f"   "$(cat "$f")" 'load_plugins=true'
    has "p9-conf-cpath-$f"  "$(cat "$f")" "custom_plugin_path=$gm_prefix/lib/geany/plugins"
    has "p9-conf-active-$f" "$(cat "$f")" 'markdown.so'
done
has p9-geany-preserve-other "$(cat "$g_conf")" 'other.so'
has p9-geany-preserve-foo   "$(cat "$g_conf")" 'foo.so'
has p9-geany-preserve-sec   "$(cat "$g_conf")" 'keep=123'

bak_cnt=$(ls "$fake_home/.config/geany/"*.bak.* 2>/dev/null | wc -l | tr -d ' ')
[ "$bak_cnt" -ge 2 ] && ok || bad "install.sh did not create timestamped backups (found $bak_cnt)"

# Idempotency: second run via XDG_CONFIG_HOME produces no duplicate active_plugins or markdown.so entries
env XDG_CONFIG_HOME="$fake_home/.config" HOME="$fake_home" bash "$pkg_tree/install.sh" --prefix "$gm_prefix" >/dev/null 2>&1
ap_lines_g=$(grep -c '^active_plugins=' "$g_conf" || true)
md_count_g=$(grep '^active_plugins=' "$g_conf" | tr ';' '\n' | grep -c '^markdown\.so$' || true)
ap_lines_s=$(grep -c '^active_plugins=' "$s_conf" || true)
[ "$ap_lines_g" = "1" ] && [ "$ap_lines_s" = "1" ] && [ "$md_count_g" = "1" ] && ok \
    || bad "install.sh not idempotent: active_lines(g=$ap_lines_g s=$ap_lines_s) md_count=$md_count_g"

# Uninstall: markdown.so removed while other active_plugins entries are preserved
env -u XDG_CONFIG_HOME HOME="$fake_home" bash "$pkg_tree/install.sh" --prefix "$gm_prefix" --uninstall >/dev/null 2>&1
[ ! -e "$gm_prefix/lib/geany/plugins/markdown.so" ] && ok || bad "install.sh --uninstall left markdown.so"
hasnt p9-uninstall-no-md-g "$(cat "$g_conf")" 'markdown.so'
hasnt p9-uninstall-no-md-s "$(cat "$s_conf")" 'markdown.so'
has   p9-uninstall-keep-o  "$(cat "$g_conf")" 'other.so'

# Verify real home Geany configuration was not modified by tests
real_conf_after=""
for f in "$REAL_HOME/.config/geany/geany.conf" "$REAL_HOME/.config/geany/session.conf"; do
    if [ -f "$f" ]; then
        real_conf_after="$real_conf_after$(sha256sum "$f")"
    else
        real_conf_after="$real_conf_after:absent:$f"
    fi
done
[ "$real_conf_before" = "$real_conf_after" ] && ok || bad "install tests modified REAL home Geany config!"


# --- P10 / P12 keyboard handling on WebView itself and clean signals ---
if grep -Eq 'key-press-event|event-controller' plugin/*.c >/dev/null 2>&1; then ok; else bad "expected key-press-event or event-controller in plugin/*.c"; fi
has   p10-key-controller "$plugin_src" 'gtk_event_controller_key_new'
has   p10-webview-direct "$plugin_src" 'g_signal_connect(viewer, "key-press-event"'
has   p10-shared-key-fn  "$plugin_src" 'markdown_viewer_handle_key'
has   p10-handle-mask    "$viewer_src" 'state & GDK_CONTROL_MASK'
hasnt p12-no-save-as-sig "$plugin_src" '"document-save-as"'
hasnt p12-no-cleanup-disc "$plugin_src" 'g_signal_handler_disconnect'

bad_disc=0
prev1=""
while IFS= read -r line; do
    case "$line" in
        *g_signal_handler_disconnect*)
            case "$prev1" in
                *"> 0"*) ;;
                *) bad_disc=$((bad_disc + 1)) ;;
            esac
            ;;
    esac
    prev1="$line"
done < plugin/viewer.c
[ "$bad_disc" -eq 0 ] && ok || bad "viewer.c has g_signal_handler_disconnect without immediate > 0 guard"

bad_sig=0
psc_sig_count=0
for s in $(grep -oE 'MD_PSC\("[^"]+"' plugin/plugin.c | cut -d'"' -f2); do
    psc_sig_count=$((psc_sig_count + 1))
    case "$s" in
        editor-notify|document-activate|document-filetype-set|document-new|document-open|document-reload|document-save) ;;
        *) bad_sig=$((bad_sig + 1)) ;;
    esac
done
[ "$psc_sig_count" -gt 0 ] && [ "$bad_sig" -eq 0 ] && ok || bad "plugin.c connects unexpected Geany signals (bad=$bad_sig)"

# P11 defaults synced across conf and help
has p11-defconf-td2   "$conf_src" 'toc_depth=2'
has p11-view-td2-fb   "$viewer_src" 'if (toc_depth < 1 || toc_depth > 6) toc_depth = 2'
has p11-toc-still-true "$viewer_src" 'markdown_config_get_bool(self->priv->conf, "toc", TRUE)'

# --- P13 English-only docs, code and CLI text ---
if python3 - <<'PYEOF'
import glob, sys
bad = []
for pat in ['README.md', 'CHANGELOG.md', 'docs/ARCHITECTURE.md', 'core/*.c', 'core/*.h', 'cli/*.c', 'plugin/*.c', 'plugin/*.h']:
    for f in glob.glob(pat):
        txt = open(f, encoding='utf-8').read()
        for ch in txt:
            if '一' <= ch <= '鿿' or '　' <= ch <= '〿' or '＀' <= ch <= '￯':
                bad.append(f)
                break
sys.exit(1 if bad else 0)
PYEOF
then ok; else bad "Chinese text found in English docs or C source files"; fi
has help-english-usage "$help_out" 'Usage: md2html'

# --- P14 link policy source invariants ---
has p14-decide-policy   "$viewer_src" '"decide-policy"'
has p14-ignore-policy   "$viewer_src" 'webkit_policy_decision_ignore'
has p14-gtk-show-uri    "$viewer_src" 'gtk_show_uri'
has p14-link-clicked    "$viewer_src" 'WEBKIT_NAVIGATION_TYPE_LINK_CLICKED'
has p14-anchor-js       "$viewer_src" 'scrollIntoView'
has p14-https-prefix    "$viewer_src" '"https://"'
hasnt p14-no-depr-req   "$viewer_src" 'webkit_navigation_policy_decision_get_request'

# --- P15 zoom shortcuts and persistence source invariants ---
has p15-set-zoom        "$viewer_src" 'webkit_web_view_set_zoom_level'
has p15-get-zoom        "$viewer_src" 'webkit_web_view_get_zoom_level'
has p15-key-0           "$viewer_src" 'GDK_KEY_0'
has p15-key-equal       "$viewer_src" 'GDK_KEY_equal'
has p15-key-plus        "$viewer_src" 'GDK_KEY_plus'
has p15-key-minus       "$viewer_src" 'GDK_KEY_minus'
has p15-zoom-persist    "$viewer_src" 'markdown_config_set_double(self->priv->conf, "zoom", level)'
has p15-conf-zoom-def   "$conf_src" 'zoom=1.0'
has p15-conf-zoom-key   "$conf_src" '"render", "zoom"'
has p15-conf-zoom-label "$conf_src" '_("Zoom:")'
has p15-conf-zoom-spin  "$conf_src" 'widgets.zoom_spin'
has p15-conf-zoom-range "$conf_src" '"Preview zoom level (0.5 to 3.0)", 0.5, 3.0, 1.0'

# --- P17 gettext / i18n files and .mo behavior ---
[ -f po/POTFILES.in ] && ok || bad "missing po/POTFILES.in"
[ -f po/zh_CN.po ] && ok || bad "missing po/zh_CN.po"
potf=$(cat po/POTFILES.in)
has p17-potfiles-plugin "$potf" 'plugin/plugin.c'
has p17-potfiles-conf   "$potf" 'plugin/conf.c'
has p17-potfiles-viewer "$potf" 'plugin/viewer.c'
has p17-plugin-bt       "$plugin_src" 'bindtextdomain(GETTEXT_PACKAGE, locale_dir)'
has p17-plugin-td       "$plugin_src" 'textdomain(GETTEXT_PACKAGE)'
has p17-plugin-mli      "$plugin_src" 'main_locale_init(locale_dir, GETTEXT_PACKAGE)'

if command -v msgfmt >/dev/null 2>&1; then
    if msgfmt --check --check-format -o "$TMPD/zh_CN.mo" po/zh_CN.po 2>"$TMPD/msgfmt.err"; then
        [ ! -s "$TMPD/msgfmt.err" ] && ok || bad "msgfmt --check emitted warnings: $(cat "$TMPD/msgfmt.err")"
    else
        bad "msgfmt --check failed on po/zh_CN.po"
    fi
    make -s translations >/dev/null 2>&1 || true
    mo_path="locale/zh_CN/LC_MESSAGES/geany-markdown.mo"
    [ -s "$mo_path" ] && ok || bad "make translations did not produce $mo_path"

    cat > "$TMPD/gettext_check.c" <<'EOF'
#include <libintl.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    (void) argc;
    setlocale(LC_ALL, "zh_CN.utf8");
    setenv("LANGUAGE", "zh_CN", 1);
    bindtextdomain("geany-markdown", argv[1]);
    textdomain("geany-markdown");
    const char *zh = gettext("Copy");
    if (zh == NULL || strcmp(zh, "Copy") == 0)
        return 1; /* expected Chinese translation from zh_CN.mo */
    bindtextdomain("geany-markdown", argv[2]); /* directory without .mo -> English fallback */
    const char *en = gettext("Copy");
    return (en != NULL && strcmp(en, "Copy") == 0) ? 0 : 2;
}
EOF
    if ${CC:-cc} -o "$TMPD/gettext_check" "$TMPD/gettext_check.c" 2>/dev/null || \
       ${CC:-cc} -o "$TMPD/gettext_check" "$TMPD/gettext_check.c" -lintl 2>/dev/null; then
        if "$TMPD/gettext_check" "$PWD/locale" "$TMPD/empty-locale-dir"; then
            ok
        else
            bad "gettext zh_CN lookup or missing-.mo English fallback failed"
        fi
    else
        bad "failed to compile gettext check program"
    fi

    if command -v xgettext >/dev/null 2>&1 && command -v msgcmp >/dev/null 2>&1; then
        if xgettext --from-code=UTF-8 --keyword=_ -o "$TMPD/test.pot" -f po/POTFILES.in >/dev/null 2>&1 && \
           msgcmp po/zh_CN.po "$TMPD/test.pot" >/dev/null 2>&1; then
            ok
        else
            bad "po/zh_CN.po does not cover all _() strings in po/POTFILES.in"
        fi
    fi
fi

# --- P18 language labels and language coverage ---
pylbl=$(printf '```python\ndef f():\n    return 1\n```\n' | "$BIN")
has p18-label-div    "$pylbl" '<div class="code-lang">python</div>'
has p18-label-pre    "$pylbl" '<pre><code class="language-python">'
has p18-label-wrap   "$pylbl" 'class="code-block"'
plain_fence=$(printf '```\nplain text\n```\n\n    indented code\n' | "$BIN")
hasnt p18-unlabeled-none "$plain_fence" 'code-lang'
has   p18-unlabeled-pre  "$plain_fence" '<pre><code>'

has light-code-lang-css "$light" '.code-lang'
has dark-code-lang-css  "$dark" '.code-lang'
has light-label-bg      "$light" '#e8ecf0'
has dark-label-bg       "$dark" '#21262d'

check_kw() { # lang snippet
    local lang="$1" snip="$2" out
    out=$(printf '```%s\n%s\n```\n' "$lang" "$snip" | "$BIN")
    has "p18-kw-$lang"     "$out" 'class="tok-kw"'
    has "p18-lbl-$lang"    "$out" "<div class=\"code-lang\">$lang</div>"
}
check_kw python     $'def f():\n    pass'
check_kw go         'func main() {}'
check_kw js         'const x = 1;'
check_kw javascript 'let y = 2;'
check_kw ts         'interface A { a: string; }'
check_kw typescript 'type T = string;'
check_kw rust       'fn main() {}'
check_kw java       'class A {}'
check_kw c          'int main(void) { return 0; }'
check_kw cpp        'namespace ns {}'
check_kw 'c++'      'bool ok = true;'
check_kw html       '<div class="x">hi</div>'
check_kw css        'a { color: red; }'
check_kw json       '{"k": true}'
check_kw yaml       'enabled: true'
check_kw sql        'SELECT 1 FROM t;'
check_kw bash       'if true; then echo ok; fi'
check_kw sh         'for i in a; do echo $i; done'
check_kw xml        '<tag version="1.0"/>'
check_kw diff       $'+added\n-removed'
check_kw markdown   'TODO note'
check_kw ruby       'def run; end'
check_kw kotlin     'fun main() {}'
check_kw swift      'func main() {}'
check_kw php        'function f() {}'

cpp_nohl=$(printf '```cpp\nclass A {};\n```\n' | "$BIN" --no-highlight)
hasnt p18-nohl-tok   "$cpp_nohl" 'tok-kw'
has   p18-nohl-class "$cpp_nohl" 'class="language-cpp"'


# --- P19 preview shortcuts via Geany plugin keybindings (Ctrl+Shift combos, no plain Ctrl) ---
kb_count=$(grep -c 'keybindings_register_plugin(' plugin/plugin.c || true)
[ "$kb_count" -ge 6 ] && ok || bad "expected at least 6 keybindings_register_plugin calls, got $kb_count"
has p19-kb-mods-shift  "$plugin_src" 'GDK_CONTROL_MASK | GDK_SHIFT_MASK'
has p19-kb-copy-label  "$plugin_src" '_("Markdown Preview: Copy selection")'
has p19-kb-all-label   "$plugin_src" '_("Markdown Preview: Select all")'
has p19-kb-zin-label   "$plugin_src" '_("Markdown Preview: Zoom in")'
has p19-kb-zout-label  "$plugin_src" '_("Markdown Preview: Zoom out")'
has p19-kb-reset-label "$plugin_src" '_("Markdown Preview: Reset zoom to 1:1")'
has p19-kb-search-label "$plugin_src" '_("Markdown Preview: Search preview")'
has p19-kb-cb          "$plugin_src" 'on_kb_shortcut'
handle_fn=$(tr -s ' \t\n' ' ' < plugin/viewer.c)
handle_fn=$(printf '%s' "$handle_fn" | sed -n 's/.*markdown_viewer_handle_key(MarkdownViewer \*self, guint keyval, guint state) {\(.*\)} gboolean markdown_viewer_key_press.*/\1/p')
has p19-handle-ctrl-shift "$handle_fn" 'GDK_CONTROL_MASK) || !(state & GDK_SHIFT_MASK)'
has p19-handle-copy-case  "$handle_fn" 'case GDK_KEY_c:'
has p19-handle-search-case "$handle_fn" 'case GDK_KEY_f:'


# --- P20 context menu order: Copy, Copy as Plain Text, Select All ---
l_copy=$(grep -n '_("Copy")' plugin/viewer.c | head -n 1 | cut -d: -f1)
l_plain=$(grep -n '_("Copy as Plain Text")' plugin/viewer.c | head -n 1 | cut -d: -f1)
l_sel=$(grep -n '_("Select All")' plugin/viewer.c | head -n 1 | cut -d: -f1)
[ -n "$l_copy" ] && [ -n "$l_plain" ] && [ -n "$l_sel" ] && \
  [ "$l_copy" -lt "$l_plain" ] && [ "$l_plain" -lt "$l_sel" ] && ok || \
  bad "context menu item order wrong (Copy=$l_copy, CopyPlain=$l_plain, SelectAll=$l_sel)"
has p20-copy-sens      "$viewer_src" 'gtk_widget_set_sensitive(self->priv->ctx_copy_item, has_sel)'
has p20-plain-sensitive "$viewer_src" 'gtk_widget_set_sensitive(self->priv->ctx_copy_plain_item, has_sel)'

# --- P21 theme three-state: light / dark / auto (default auto) ---
l_st=$(printf '# T\n\nText\n' | "$BIN" --standalone --theme light)
d_st=$(printf '# T\n\nText\n' | "$BIN" --standalone --theme dark)
a_st=$(printf '# T\n\nText\n' | "$BIN" --standalone --theme auto)
has   p21-light-bg    "$l_st" 'background-color: #ffffff'
hasnt p21-light-notdk "$l_st" 'background-color: #0d1117'
has   p21-dark-bg     "$d_st" 'background-color: #0d1117'
hasnt p21-dark-notlt  "$d_st" 'background-color: #ffffff'
has   p21-cli-auto-ok "$a_st" 'background-color: #ffffff'
expect_rc p21-bad-theme 2 "$BIN" --standalone --theme blue
has p21-help-auto "$help_out" 'light|dark|auto'
has p21-conf-theme-auto "$conf_src" 'theme=auto'
has p21-conf-opt-light "$conf_src" '_("Light")'
has p21-conf-opt-dark  "$conf_src" '_("Dark")'
has p21-conf-opt-auto  "$conf_src" '_("Follow editor")'
has p21-theme-bg-enforce "$viewer_src" 'replace_all(self, tmpl, "@@bg_color@@", theme == MD_THEME_DARK ? "#0d1117" : "#ffffff")'
has p21-theme-important "$viewer_src" 'background-color: %s !important'
has p21-auto-detect     "$viewer_src" 'SCI_STYLEGETBACK'
has p21-auto-sync-call  "$plugin_src" 'markdown_viewer_check_auto_theme'

# --- P22 preview search bar ---
has p22-search-id       "$viewer_src" 'md-searchbar'
has p22-search-input    "$viewer_src" 'md-search-input'
has p22-search-open-js  "$viewer_src" 'window.mdPreviewSearchOpen'
has p22-search-hit      "$viewer_src" 'mark.md-search-hit'
has p22-search-nomatch  "$viewer_src" 'md-search-nomatch'
has p22-search-shift    "$viewer_src" 'e.shiftKey'
has p22-search-esc      "$viewer_src" "e.key==='Escape'"
has p22-search-js-open  "$viewer_src" 'window.mdPreviewSearchOpen();'

# --- P23 code block Copy buttons on all code blocks (labeled and unlabeled) ---
cb_lbl=$(printf '```python\ndef f():\n    return 1\n```\n' | "$BIN")
cb_unl=$(printf '```\nplain block\n```\n' | "$BIN")
has p23-lbl-btn     "$cb_lbl" 'class="code-copy-btn"'
has p23-unl-btn     "$cb_unl" 'class="code-copy-btn"'
hasnt p23-unl-label "$cb_unl" 'code-lang'
has p23-light-css   "$light" '.code-copy-btn'
has p23-dark-css    "$dark" '.code-copy-btn'
has light-copy-bg   "$light" 'background: #ffffff'
has dark-copy-bg    "$dark" 'background: #1c2128'
if python3 - "$BIN" <<'PYEOF'
import subprocess, sys
binp = sys.argv[1]
doc = b'```python\nx = 1\n```\n\n```\ny = 2\n```\n\n```cpp\nint z;\n```\n'
out = subprocess.check_output([binp], input=doc).decode('utf-8')
# Remove trailing script after last code block for structural check
script_pos = out.find('<script>')
body = out[:script_pos] if script_pos != -1 else out
pres = body.count('<pre')
btns = body.count('class="code-copy-btn"')
# Ensure no <button> appears inside any <pre>...</pre>
pos = 0
while True:
    a = body.find('<pre', pos)
    if a == -1:
        break
    b = body.find('</pre>', a)
    if b == -1:
        sys.exit(1)
    if '<button' in body[a:b]:
        sys.exit(1)
    pos = b + 6
sys.exit(0 if (pres == 3 and btns == 3 and 'mdBridge' in out) else 1)
PYEOF
then ok; else bad "code copy buttons missing or placed inside <pre>"; fi


# --- P24 task list checkbox writeback source invariants ---
has p24-task-cmd       "$viewer_src" 'strcmp(cmd, "task")'
has p24-undo-begin     "$viewer_src" 'SCI_BEGINUNDOACTION'
has p24-undo-end       "$viewer_src" 'SCI_ENDUNDOACTION'
has p24-replace-target "$viewer_src" 'SCI_REPLACETARGET'
has p24-fromline       "$viewer_src" 'SCI_POSITIONFROMLINE'
has p24-enable-js      "$viewer_src" "removeAttribute('disabled')"
has p24-idx-attr       "$viewer_src" 'data-md-task-idx'
has p24-ignore-guard   "$viewer_src" 'handle_task_toggle'

# --- P25 current section highlight source invariants ---
has p25-active-css     "$viewer_src" '.md-toc-active'
has p25-scroll-listen  "$viewer_src" "addEventListener('scroll'"
has p25-rect-top       "$viewer_src" 'getBoundingClientRect'
has p25-mark-fn        "$viewer_src" 'markLink'

# --- P26 custom CSS config, GUI and rendering checks ---
has p26-conf-key       "$conf_src" '"render", "custom_css"'
has p26-conf-label     "$conf_src" '_("Custom CSS:")'
has p26-conf-clear     "$conf_src" '_("Clear")'
has p26-conf-unselect  "$conf_src" 'gtk_file_chooser_unselect_all'
has p26-conf-button    "$conf_src" 'widgets.custom_css_button'
css_fn=$(awk '/^load_user_css\(MarkdownViewer \*self\)/,/^}/' plugin/viewer.c)
has p26-load-warn      "$css_fn" 'g_warning'
has p26-load-cont      "$css_fn" 'continuing without custom CSS'
has p26-get-str-use    "$css_fn" 'markdown_config_get_str(self->priv->conf, "custom_css", "")'
has p26-preview-loads  "$viewer_src" 'load_user_css(self)'
has p26-export-extracs "$exp_fn" 'extra_css'
ucssf="$TMPD/user-extra.css"
printf '.user-marker-rule { border-top-color: #abcdef; }\n' > "$ucssf"
has p26-cli-css-intact "$(printf '# x\n' | "$BIN" --standalone --css "$ucssf")" '#abcdef'

# --- P27 GFM table alignment and footnote bidirectional links / unique ids ---
ta=$("$BIN" tests/cases/25-table-align.md)
has ta-left-attr  "$ta" 'align="left"'
has ta-left-css   "$ta" 'style="text-align: left"'
has ta-center-attr "$ta" 'align="center"'
has ta-center-css "$ta" 'style="text-align: center"'
has ta-right-attr "$ta" 'align="right"'
has ta-right-css  "$ta" 'style="text-align: right"'
has ta-plain-th   "$ta" '<th>Plain</th>'
hasnt ta-plain-style "$ta" '<th style='

if python3 - "$BIN" <<'PYEOF'
import subprocess, sys, re
binp = sys.argv[1]
docs = [
    open('tests/cases/11-footnote.md', 'rb').read(),
    open('tests/cases/26-footnote-bidir.md', 'rb').read(),
    b'ref1[^x] ref2[^x] ref3[^y]\n\n[^x]: note x\n\n[^y]: note y\n\n# fnref-1-1\n\n# fn-x\n'.decode('utf-8').encode('utf-8'),
]
for md in docs:
    for fl in ([], ['--standalone', '--toc']):
        out = subprocess.check_output([binp] + fl, input=md).decode('utf-8')
        ids = re.findall(r'id="([^"]*)"', out)
        if len(ids) != len(set(ids)):
            sys.exit(1)
        # forward links: every footnote li id has at least one href to it
        lis = re.findall(r'<li id="([^"]*)">', out)
        hrefs = re.findall(r'href="#([^"]*)"', out)
        if not lis:
            sys.exit(1)
        for li in lis:
            if li not in hrefs:
                sys.exit(1)
        # back links: every footnote-backref href has an existing target id and class footnote-backref exists
        backs = re.findall(r'<a href="#([^"]*)" class="footnote-backref"', out)
        if len(backs) < len(lis):
            sys.exit(1)
        for b in backs:
            if b not in ids:
                sys.exit(1)
sys.exit(0)
PYEOF
then ok; else bad "footnote bidirectional links or id uniqueness check failed"; fi


# --- P28 cache + slug hash scaling + benchmark assertions ---
core_src=$(tr -s ' \t\n' ' ' < core/markdown_render.c)
hdr_src=$(cat core/markdown_render.h)
has p28-cache-hit-fn   "$hdr_src" 'md_render_cache_hits'
has p28-cache-miss-fn  "$hdr_src" 'md_render_cache_misses'
has p28-cache-clear-fn "$hdr_src" 'md_render_cache_clear'
has p28-slugset-core   "$core_src" 'SlugSet'
has p28-cache-store    "$core_src" 'cache_store'

if ${CC:-cc} -O2 -std=gnu99 -Wall -Wextra -Werror -Icore -Iplugin -Ivendor/md4c \
    tests/test-core-extra.c core/markdown_render.c vendor/md4c/md4c.c \
    vendor/md4c/md4c-html.c vendor/md4c/entity.c -o "$TMPD/test-core-extra" 2>"$TMPD/unit-cc.log"; then
    unit_out=$("$TMPD/test-core-extra")
    has p28-unit-passed "$unit_out" 'CORE UNIT ASSERTIONS PASSED:'
    unit_n=$(printf '%s' "$unit_out" | sed -n 's/CORE UNIT ASSERTIONS PASSED: //p')
    [ "${unit_n:-0}" -ge 20 ] && ok || bad "expected >=20 core unit assertions, got $unit_n"
else
    bad "failed to compile tests/test-core-extra.c: $(cat "$TMPD/unit-cc.log")"
fi

# 1 MB cold CLI render time < 1.5s check
if python3 - "$BIN" <<'PYEOF'
import subprocess, sys, time
binp = sys.argv[1]
para = "Lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod tempor. " * 7 + "\n\n"
doc = "".join(f"## Perf Heading {i}\n\n{para}" for i in range(2000)).encode()
assert len(doc) >= 1000000, len(doc)
t0 = time.monotonic()
out = subprocess.check_output([binp, "--standalone", "--toc"], input=doc)
ms = (time.monotonic() - t0) * 1000.0
sys.exit(0 if (ms < 1500.0 and len(out) > 0) else 1)
PYEOF
then ok; else bad "1 MB / 2000 headings CLI render took >= 1.5 s"; fi

# --- P29 Tools menu items and P30 release/CI checks ---
has p29-refresh-label  "$plugin_src" '_("Refresh Markdown Preview")'
has p29-toggle-label   "$plugin_src" '_("Toggle Preview Position (Sidebar / Message Window)")'
has p29-refresh-conn   "$plugin_src" 'g_signal_connect(g_refresh_menu, "activate"'
has p29-toggle-conn    "$plugin_src" 'g_signal_connect(g_toggle_pos_menu, "activate"'
tg_fn=$(awk '/^static void do_toggle_pos\(MarkdownViewer \*viewer\)/,/^}/' plugin/plugin.c)
has p29-toggle-setpos  "$tg_fn" 'markdown_config_set_view_pos'
has p29-toggle-save    "$tg_fn" 'markdown_config_save(conf)'
has p29-menu-kb-bind   "$plugin_src" 'KB_PREVIEW_MENU_REFRESH'
has p30-ci-combined    "$(cat .github/workflows/ci.yml)" 'make lint && make test && make plugin'
has p30-ci-deps        "$(cat .github/workflows/ci.yml)" 'libwebkit2gtk-4.1-dev'
has p30-version-044    "$("$BIN" --version)" '0.4.4'
has p30-changelog-044  "$(head -5 CHANGELOG.md)" '## 0.4.4'

# --- P30 make dist tarball excludes bin/build/.git and builds standalone ---
mkdir -p "$TMPD/dist-out"
dist_out=$(DIST_DIR="$TMPD/dist-out" make -s dist)
has p30-dist-check "$dist_out" 'DIST CHECK: PASS'
pkg_tar="$TMPD/dist-out/geany-markdown-0.4.4.tar.gz"
[ -s "$pkg_tar" ] && ok || bad "make dist tarball missing"
if tar -tzf "$pkg_tar" | grep -Eq '(^|/)(bin|build|\.git)(/|$)'; then
    bad "dist tarball contains bin/build/.git entries"
else
    ok
fi
mkdir -p "$TMPD/dist-unpack"
tar -xzf "$pkg_tar" -C "$TMPD/dist-unpack"
exd=$(find "$TMPD/dist-unpack" -mindepth 1 -maxdepth 1 -type d | head -n 1)
if make -C "$exd" >/dev/null 2>&1 && "$exd/bin/md2html" --version | grep -qF '0.4.4'; then
    ok
else
    bad "extracted dist tarball failed to build cleanly"
fi

# --- P31 verify-behavior script self-check ---
behav_out=$(bash tests/verify-behavior.sh .)
has p31-behav-ok "$behav_out" 'BEHAVIOR SUMMARY:'
behav_f=$(printf '%s' "$behav_out" | sed -n 's/.*fail=\([0-9]*\)$/\1/p')
[ "$behav_f" = "0" ] && ok || bad "verify-behavior reported fail != 0: $behav_out"


# --- P32 conflict-free default keybindings (Ctrl+Shift+Alt) ---
alt_defs=$(grep -c 'GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK' plugin/plugin.c || true)
[ "$alt_defs" -ge 6 ] && ok || bad "expected >=6 Ctrl+Shift+Alt preview defaults, got $alt_defs"
handle_body=$(awk '/^markdown_viewer_handle_key\(MarkdownViewer \*self, guint keyval, guint state\)/,/^}/' plugin/viewer.c | tr -s ' \t\n' ' ')
has p32-handle-alt "$handle_body" 'GDK_MOD1_MASK'
has p32-readme-conflict "$(cat README.md)" 'Ctrl+Shift+Alt+C'

# --- P33 entry and theme default ---
has p33-plugin-name "$plugin_src" 'plugin->info->name = "Markdown Preview"'
has p33-readme-entry "$(cat README.md)" 'Tools -> Plugin Manager -> Markdown Preview -> Preferences'
has p33-theme-auto-def "$conf_src" 'theme=auto'
l_t33=$(printf '# x\n' | "$BIN" --standalone --theme light)
d_t33=$(printf '# x\n' | "$BIN" --standalone --theme dark)
has p33-cli-light "$l_t33" 'background-color: #ffffff'
has p33-cli-dark "$d_t33" 'background-color: #0d1117'

# --- P34 Copy feedback and i18n strings ---
cb_out=$(printf '```python\nx = 1\n```\n' | "$BIN")
has p34-fb-ok    "$cb_out" 'code-copy-ok'
has p34-fb-err   "$cb_out" 'code-copy-err'
has p34-fb-txt   "$cb_out" 'Copied!'
has p34-fb-errtxt "$cb_out" 'Copy failed!'
has p34-po-ok    "$(cat po/zh_CN.po)" 'msgid "Copied!"'
has p34-po-err   "$(cat po/zh_CN.po)" 'msgid "Copy failed!"'
has p34-view-labels "$viewer_src" '__mdCopyLabels'

# --- P35 Join Lines ---
has p35-kb-id      "$plugin_src" 'KB_EDITOR_JOIN_LINES'
has p35-gdk-j      "$plugin_src" 'GDK_KEY_j'
has p35-only-md    "$plugin_src" 'is_markdown_for_join'
has p35-undo-grp   "$plugin_src" 'handle_editor_join_lines'
has p35-pure-fn    "$(cat core/markdown_render.h)" 'md_join_lines_text'

# --- P36 languages per-language assertions ---
for pair in 'ruby:def f; end' 'kotlin:fun f() {}' 'swift:func f() {}' 'php:function f() {}' 'lua:local x = true' 'toml:a = true' 'ini:a = yes' 'dockerfile:FROM alpine'; do
    lg="${pair%%:*}"; sn="${pair#*:}"
    out_l=$(printf '```%s\n%s\n```\n' "$lg" "$sn" | "$BIN")
    has "p36-kw-$lg" "$out_l" 'class="tok-kw"'
    has "p36-lbl-$lg" "$out_l" "<div class=\"code-lang\">$lg</div>"
done
nohl_p36=$(printf '```toml\na = true\n```\n\n```ini\na = yes\n```\n\n```dockerfile\nFROM a\n```\n' | "$BIN" --no-highlight)
hasnt p36-nohl-tok "$nohl_p36" 'tok-kw'

# --- P37 reverse scroll sync config & anti-loop ---
has p37-conf-key    "$conf_src" '"scroll_sync_back"'
has p37-def-conf    "$conf_src" 'scroll_sync_back=true'
has p37-back-bridge "$viewer_src" '"preview-scroll"'
has p37-editor-sci  "$viewer_src" 'SCI_SETFIRSTVISIBLELINE'
has p37-anti-loop   "$viewer_src" '__mdSuppressPreviewScroll'
has p37-gui-widget  "$conf_src" 'widgets.scroll_back_check'

# --- P38 --serve CLI integration ---
assert_ok_rc() { local nm="$1" want="$2"; shift 2; "$@" >/dev/null 2>&1; local rc=$?; [ "$rc" -eq "$want" ] && ok || bad "$nm rc=$rc want=$want"; }
expect_rc serve-no-port 2 "$BIN" --serve
expect_rc serve-bad-port 2 "$BIN" --serve 99999
has help-serve "$help_out" '--serve'
if command -v python3 >/dev/null 2>&1; then
    serve_out=$(python3 tests/test-serve.py "$BIN" 2>"$TMPD/serve.err")
    if [ -n "$serve_out" ] && printf '%s' "$serve_out" | grep -q 'SERVE CHECKS PASSED:'; then
        ok
    else
        bad "test-serve.py failed: $(cat "$TMPD/serve.err")"
    fi
fi

# --- P39 version & dist 0.4.4 ---
has version-044 "$("$BIN" --version)" '0.4.4'
has changelog-044 "$(head -4 CHANGELOG.md)" '## 0.4.4'

echo "pass=$pass fail=$fail"
[ "$fail" -eq 0 ]
