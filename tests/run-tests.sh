#!/usr/bin/env bash
# 金样测试：tests/cases/<name>.md -> 与 tests/cases/<name>.html 逐字节比较。
# 另验证各参数（--toc/--no-gfm/--allow-html/--theme/--css/--no-highlight）、退出码。
set -u
cd "$(dirname "$0")/.."
BIN=./bin/md2html
fail=0
pass=0

ok()   { pass=$((pass + 1)); }
bad()  { fail=$((fail + 1)); echo "FAIL $1"; }

has()   { printf '%s' "$2" | grep -qF -- "$3" && ok || bad "$1: 缺少 $(printf '%q' "$3")"; }
hasnt() { printf '%s' "$2" | grep -qF -- "$3" && bad "$1: 不应出现 $(printf '%q' "$3")" || ok; }

for md in tests/cases/*.md; do
    base="${md%.md}"
    exp="${base}.html"
    if [ ! -f "$exp" ]; then
        echo "SKIP $md (缺少 $exp)"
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

# --- R2 TOC / 锚点 ---
toc=$(printf '# A\n\n## B\n\n## B\n\n[TOC]\n' | "$BIN" --toc)
has toc-nav  "$toc" '<nav class="toc">'
has toc-id   "$toc" 'id="a"'
has toc-dup  "$toc" 'id="b-2"'
has toc-frag "$(printf '# A\n\n## B\n\n[TOC]\n' | "$BIN")" '<nav class="toc">'
cjk=$(printf '# 中文标题\n' | "$BIN")
has cjk-id   "$cjk" 'id="中文标题"'

# --- R3 清洗 ---
raw=$(printf '<script>alert(1)</script>\n')
hasnt safe-script   "$(printf '%s' "$raw" | "$BIN")" "<script>"
allow=$(printf '%s' "$raw" | "$BIN" --allow-html)
has   allow-script  "$allow" "<script>"
js=$(printf '[x](javascript:alert(1))\n' | "$BIN")
has   js-escaped    "$js" 'javascript&#58;'
title=$(printf '# x\n' | "$BIN" --standalone --title '<b>t</b>')
has   title-escape "$title" '&lt;b&gt;t&lt;/b&gt;'

# --- R4 高亮 ---
code=$(printf '```c\nint main(void){ return "x"; } // c\n```\n')
out=$("$BIN" <<< "$code")
has   hl-lang  "$out" 'class="language-c"'
has   hl-kw    "$out" 'tok-kw'
has   hl-str   "$out" 'tok-str'
has   hl-com   "$out" 'tok-com'
nohl=$(printf '%s' "$code" | "$BIN" --no-highlight)
has   nohl-lang "$nohl" 'class="language-c"'
hasnt nohl-tok  "$nohl" 'tok-'

# --- R5 主题 / CSS / 模板 ---
light=$("$BIN" --standalone tests/cases/01-headings.md)
dark=$("$BIN" --standalone --theme dark tests/cases/01-headings.md)
[ "$light" != "$dark" ] && ok || bad "theme: light 与 dark 输出相同"
has light-css "$light" '<!DOCTYPE html>'
hasnt light-tok "$light" '@@markdown@@'
tmpl=$(mktemp)
printf '<html><body><p>前置</p></body></html>' > "$tmpl"
has custom-tmpl "$("$BIN" --standalone --template "$tmpl" tests/cases/01-headings.md)" '<h1'
cssf=$(mktemp)
printf 'body { color: #123456; }\n' > "$cssf"
has css-extra "$("$BIN" --standalone --css "$cssf" tests/cases/01-headings.md)" '#123456'

# --- R6 退出码 ---
if "$BIN" --bogus >/dev/null 2>&1; then bad "unknown flag should exit 2"; else
  "$BIN" --bogus >/dev/null 2>&1; [ $? -eq 2 ] && ok || bad "unknown flag exit code != 2"
fi
if "$BIN" tests/cases/__missing__.md >/dev/null 2>&1; then bad "missing input should fail"; else ok; fi
"$BIN" --help >/dev/null && ok || bad "--help failed"

# --- 临时目录与后台进程清理 ---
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

# --- P1 幂等检查（同一输入连续渲染两次输出一致） ---
for f in tests/cases/10-toc.md tests/cases/18-slug-section-collision.md tests/cases/16-highlight-diff-markdown.md; do
    r1=$("$BIN" --toc --standalone --theme dark "$f")
    r2=$("$BIN" --toc --standalone --theme dark "$f")
    [ "$r1" = "$r2" ] && ok || bad "idempotent: $f 两次渲染输出不同"
done
mix=$(printf -- '---\ntitle: Mix\ntoc: true\n---\n# A\n\n| x | y |\n|---|---|\n| 1 | 2 |\n\n### 深\n```rust\nlet s = "a"; // c\n```\n')
m1=$(printf '%s' "$mix" | "$BIN" --standalone --toc)
m2=$(printf '%s' "$mix" | "$BIN" --standalone --toc)
[ "$m1" = "$m2" ] && ok || bad "idempotent: mixed input 两次渲染输出不同"

# --- P5.1 新增语言高亮（rust/java/css/sql/yaml/xml/diff/markdown 共 8 种） ---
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

# --- P5.2 标题 slug 边界 ---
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
doc_h=$(printf '%s\n' "$raw_h" | "$BIN" --allow-html --toc --standalone)
has exist-id-toc1 "$doc_h" 'href="#custom"'
has exist-id-toc2 "$doc_h" 'href="#keep2"'
attr_h=$(printf '<h2 class="lead">属性标题</h2>\n' | "$BIN" --allow-html)
has attr-id-added "$attr_h" '<h2 id="属性标题" class="lead">'
long_title=$(printf '超长标题文字%.0s' {1..20})
long_out=$(printf '# %s\n\n# %s\n' "$long_title" "$long_title" | "$BIN")
has slug-long-full  "$long_out" "id=\"$long_title\""
has slug-long-dedup "$long_out" "id=\"$long_title-2\""

# --- P5.3 TOC 深度（--toc-depth N，1–6，默认 3） ---
deep=$(printf '# H1\n\n## H2\n\n### H3\n\n#### H4\n\n##### H5\n\n###### H6\n')
d_def=$(printf '%s' "$deep" | "$BIN" --toc --standalone)
has   td-def-h3      "$d_def" 'href="#h3"'
hasnt td-def-no-h4   "$d_def" 'href="#h4"'
has   td-def-h4-id   "$d_def" '<h4 id="h4">'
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

# --- P5.5 文件输出 --out 与 --watch 与 --help ---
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
for flag in --standalone --template --title --theme --css --toc --toc-depth --no-gfm --allow-html --no-highlight --out --watch --version; do
    has "help-$flag" "$help_out" "$flag"
done

# --- §1 旧 API 与 core 纯 libc 编译检查（不链 glib/GTK） ---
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

# --- P1–P4 插件源码不变量检查（无 GTK 环境下静态验证） ---
# P1: 无嵌套主循环；update_view 结束时 update_handle == 0 且不自杀式 remove；set_markdown 同文本去重
if grep -q 'gtk_main_iteration' plugin/*.c; then bad "P1: gtk_main_iteration still used in plugin/*.c"; else ok; fi
if grep -q 'gtk_events_pending' plugin/*.c; then bad "P1: gtk_events_pending loop still used in plugin/*.c"; else ok; fi
upd_fn=$(awk '/^markdown_viewer_update_view\(MarkdownViewer \*self\)/,/^}/' plugin/viewer.c)
has   p1-upd-handle-zero "$upd_fn" 'self->priv->update_handle = 0'
hasnt p1-upd-no-self-rem "$upd_fn" 'g_source_remove(self->priv->update_handle)'
setmd_fn=$(awk '/^markdown_viewer_set_markdown\(MarkdownViewer \*self/,/^}/' plugin/viewer.c)
has   p1-setmd-dedup     "$setmd_fn" 'strcmp(self->priv->text->str, new_text) == 0'
has   p1-scroll-idle     "$(tr -s ' \t\n' ' ' < plugin/viewer.c)" 'g_idle_add(restore_scroll_idle'

# P2: conf.c 对话框写入 [render]，viewer.c 从同三项读取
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
has   p2-viewer-use-theme "$viewer_src" 'markdown_config_get_str(self->priv->conf, "theme", "light")'

# P3: 滚动同步与保存刷新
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

# P4: 导出与 md2html --standalone 共用 md_render_document_ex，默认文件名 <源文件基名>.html
has   p4-export-doc-ex    "$viewer_src" 'md_render_document_ex'
exp_fn=$(awk '/markdown_viewer_get_export_html\(MarkdownViewer \*self\)/,/^}/' plugin/viewer.c)
has   p4-export-fn-shared "$exp_fn" 'md_render_document_ex'
has   p4-export-fn-css    "$exp_fn" 'NULL, NULL, opts, theme, NULL'
has   p4-plugin-export    "$plugin_src" 'markdown_viewer_get_export_html(viewer)'
has   p4-default-basename "$plugin_src" 'g_path_get_basename'
has   p4-default-ext      "$plugin_src" 'g_strconcat(base, ".html", NULL)'
has   p4-default-ch-name  "$plugin_src" 'gtk_file_chooser_set_current_name'

# --- P7 预览复制/全选与右键菜单 ---
has   p7-exec-cmd         "$viewer_src" 'webkit_web_view_execute_editing_command'
has   p7-cmd-copy         "$viewer_src" 'WEBKIT_EDITING_COMMAND_COPY'
has   p7-cmd-selall       "$viewer_src" 'WEBKIT_EDITING_COMMAND_SELECT_ALL'
has   p7-ctrl-mask        "$viewer_src" 'GDK_CONTROL_MASK'
has   p7-focus-check      "$viewer_src" 'gtk_widget_is_focus'
has   p7-ctx-menu         "$viewer_src" '"context-menu"'
has   p7-ctx-copy-item    "$viewer_src" '"Copy"'
has   p7-ctx-selall-item  "$viewer_src" '"Select All"'
has   p7-ctx-sensitive   "$viewer_src" 'gtk_widget_set_sensitive'
init_fn=$(awk '/md_plugin_init\(GeanyPlugin \*plugin/,/^}/' plugin/plugin.c)
has   p7-keypress-in-init "$init_fn" '"key-press-event"'
has   p7-keypress-cb-init "$init_fn" 'on_viewer_key_press'
has   p7-keypress-gconn   "$init_fn" 'g_signal_connect(viewer, "key-press-event"'

# --- P8 TOC 开关 + 深度（CLI --no-toc / --toc 互斥覆盖 + 配置路径源码检查） ---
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
has   p8-view-read-td     "$viewer_src" 'markdown_config_get_int(self->priv->conf, "toc_depth", 3)'
has   p8-view-depth-opt   "$viewer_src" 'MD_OPT_TOC_DEPTH(toc_depth)'
has   p8-view-notoc-opt   "$viewer_src" 'MD_OPT_NO_TOC'
hasnt p8-view-no-hardcode "$viewer_src" 'opts = MD_OPT_HIGHLIGHT | MD_OPT_TOC'

# --- P9 安装与发布（Makefile install/uninstall 与 install.sh 在隔离临时目录实测） ---
has p9-makefile-install-target "$(cat Makefile)" 'install: $(PLUGIN)'
has p9-makefile-uninstall-target "$(cat Makefile)" 'uninstall:'
has p9-install-sh-set-e "$(grep '^set -e' install.sh || true)" 'set -e'
[ -x install.sh ] && ok || bad "install.sh should be executable (chmod +x)"
expect_rc install-sh-help 0 bash install.sh --help
expect_rc install-sh-bad-arg 2 bash install.sh --bogus-flag

# 保存真实 home 下 Geany 配置状态，确认测试完全不碰真实 home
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
# 预置一个“已编译好”的 build/markdown.so（时间戳晚于源码，make plugin 不会重编，便于无 GTK 环境测安装逻辑）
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

# 幂等性：再跑一次（走 XDG_CONFIG_HOME 分支）不出现重复 active_plugins 键或重复 markdown.so
env XDG_CONFIG_HOME="$fake_home/.config" HOME="$fake_home" bash "$pkg_tree/install.sh" --prefix "$gm_prefix" >/dev/null 2>&1
ap_lines_g=$(grep -c '^active_plugins=' "$g_conf" || true)
md_count_g=$(grep '^active_plugins=' "$g_conf" | tr ';' '\n' | grep -c '^markdown\.so$' || true)
ap_lines_s=$(grep -c '^active_plugins=' "$s_conf" || true)
[ "$ap_lines_g" = "1" ] && [ "$ap_lines_s" = "1" ] && [ "$md_count_g" = "1" ] && ok \
    || bad "install.sh not idempotent: active_lines(g=$ap_lines_g s=$ap_lines_s) md_count=$md_count_g"

# 卸载：markdown.so 删除、active_plugins 去掉 markdown.so 但保留其他插件
env -u XDG_CONFIG_HOME HOME="$fake_home" bash "$pkg_tree/install.sh" --prefix "$gm_prefix" --uninstall >/dev/null 2>&1
[ ! -e "$gm_prefix/lib/geany/plugins/markdown.so" ] && ok || bad "install.sh --uninstall left markdown.so"
hasnt p9-uninstall-no-md-g "$(cat "$g_conf")" 'markdown.so'
hasnt p9-uninstall-no-md-s "$(cat "$s_conf")" 'markdown.so'
has   p9-uninstall-keep-o  "$(cat "$g_conf")" 'other.so'

# 确认真实 home 配置没有被测试改动
real_conf_after=""
for f in "$REAL_HOME/.config/geany/geany.conf" "$REAL_HOME/.config/geany/session.conf"; do
    if [ -f "$f" ]; then
        real_conf_after="$real_conf_after$(sha256sum "$f")"
    else
        real_conf_after="$real_conf_after:absent:$f"
    fi
done
[ "$real_conf_before" = "$real_conf_after" ] && ok || bad "install tests modified REAL home Geany config!"

echo "pass=$pass fail=$fail"
[ "$fail" -eq 0 ]
