#!/usr/bin/env bash
# Deterministic behavioral assertions for P19-P30 against a built source tree.
# Prints a deterministic summary line (counts only, no timings) for make verify comparison.
set -euo pipefail

ROOT="${1:-.}"
cd "$ROOT"
BIN="./bin/md2html"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

pass=0
fail() { echo "BEHAVIOR FAIL: $1" >&2; exit 1; }
ok() { pass=$((pass + 1)); }
assert_has() { grep -qF -- "$2" <<<"$1" && ok || fail "missing '$2'"; }
assert_hasnt() { if grep -qF -- "$2" <<<"$1"; then fail "unexpected '$2'"; else ok; fi; }

plugin_src=$(tr -s ' \t\n' ' ' < plugin/plugin.c)
viewer_src=$(tr -s ' \t\n' ' ' < plugin/viewer.c)
conf_src=$(tr -s ' \t\n' ' ' < plugin/conf.c)

# P19 keybindings & Ctrl+Shift
kb_n=$(grep -c 'keybindings_register_plugin(' plugin/plugin.c || true)
[ "$kb_n" -ge 8 ] && ok || fail "expected >=8 keybindings, got $kb_n"
assert_has "$plugin_src" 'GDK_CONTROL_MASK | GDK_SHIFT_MASK'
assert_has "$plugin_src" '_("Markdown Preview: Copy selection")'
assert_has "$viewer_src" 'GDK_CONTROL_MASK) || !(state & GDK_SHIFT_MASK)'
assert_hasnt "$viewer_src" 'gtk_widget_is_focus'

# P20 menu order
l_c=$(grep -n '_("Copy")' plugin/viewer.c | head -n1 | cut -d: -f1)
l_p=$(grep -n '_("Copy as Plain Text")' plugin/viewer.c | head -n1 | cut -d: -f1)
l_s=$(grep -n '_("Select All")' plugin/viewer.c | head -n1 | cut -d: -f1)
[ "$l_c" -lt "$l_p" ] && [ "$l_p" -lt "$l_s" ] && ok || fail "context menu order wrong"

# P21 theme three-state
l_out=$(printf '# A\n' | "$BIN" --standalone --theme light)
d_out=$(printf '# A\n' | "$BIN" --standalone --theme dark)
assert_has "$l_out" 'background-color: #ffffff'
assert_has "$d_out" 'background-color: #0d1117'
printf '# A\n' | "$BIN" --standalone --theme auto >/dev/null && ok || fail "--theme auto failed"
if "$BIN" --theme bogus </dev/null >/dev/null 2>&1; then fail "bad theme should exit 2"; else [ $? -eq 2 ] && ok; fi
assert_has "$conf_src" '_("Follow editor")'

# P22 search source hooks
assert_has "$viewer_src" 'md-searchbar'
assert_has "$viewer_src" 'md-search-nomatch'
assert_has "$viewer_src" 'window.mdPreviewSearchOpen'

# P23 code buttons on labeled and unlabeled blocks
lbl_b=$(printf '```go\nfunc a() {}\n```\n' | "$BIN")
unl_b=$(printf '```\nplain\n```\n' | "$BIN")
assert_has "$lbl_b" 'code-copy-btn'
assert_has "$unl_b" 'code-copy-btn'
assert_hasnt "$unl_b" 'code-lang'

# P24 task writeback hooks
assert_has "$viewer_src" 'SCI_BEGINUNDOACTION'
assert_has "$viewer_src" 'SCI_REPLACETARGET'
assert_has "$viewer_src" 'handle_task_toggle'

# P25 scroll spy hooks
assert_has "$viewer_src" 'md-toc-active'
assert_has "$viewer_src" "addEventListener('scroll'"

# P26 custom CSS hooks and CLI --css unchanged
assert_has "$conf_src" '"render", "custom_css"'
assert_has "$conf_src" 'gtk_file_chooser_unselect_all'
printf '.x{content:"zz"}' > "$TMP/u.css"
assert_has "$(printf '# x\n' | "$BIN" --css "$TMP/u.css" --standalone)" 'zz'

# P27 table alignment & footnotes
t_out=$(printf '| A | B | C |\n|:-|:-:|-:|\n| 1 | 2 | 3 |\n' | "$BIN")
assert_has "$t_out" 'style="text-align: left"'
assert_has "$t_out" 'style="text-align: center"'
assert_has "$t_out" 'style="text-align: right"'

if python3 - "$BIN" <<'PY'
import subprocess, sys, re
out = subprocess.check_output([sys.argv[1]], input=b'# fn-1\n\na[^a] b[^a]\n\n[^a]: note\n').decode()
ids = re.findall(r'id="([^"]*)"', out)
if len(ids) != len(set(ids)):
    sys.exit(1)
sys.exit(0 if ('class="footnote-backref"' in out and 'href="#fn-' in out) else 1)
PY
then ok; else fail "footnote uniqueness/backlink check failed"; fi

# P28 performance and cache unit binary
${CC:-cc} -O2 -std=gnu99 -Wall -Wextra -Icore -Iplugin -Ivendor/md4c \
    tests/test-core-extra.c core/markdown_render.c vendor/md4c/md4c.c \
    vendor/md4c/md4c-html.c vendor/md4c/entity.c -o "$TMP/core-unit"
unit_out=$("$TMP/core-unit")
core_unit=$(printf '%s' "$unit_out" | sed -n 's/CORE UNIT ASSERTIONS PASSED: //p')
[ -n "$core_unit" ] || fail "core unit test binary failed"

# Quick 1 MB timing assertion (< 1.5s)
python3 - "$BIN" "$TMP" <<'PY'
import subprocess, sys, time
binp = sys.argv[1]
para = "Lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod. " * 10 + "\n\n"
doc = "".join(f"## H {i}\n\n{para}" for i in range(2000)).encode()
t0 = time.monotonic()
out = subprocess.check_output([binp, "--standalone", "--toc"], input=doc)
ms = (time.monotonic() - t0) * 1000.0
if ms >= 1500.0:
    print(f"render too slow: {ms:.1f} ms", file=sys.stderr)
    sys.exit(1)
PY
ok

# P29 menu items source checks
assert_has "$plugin_src" '_("Refresh Markdown Preview")'
assert_has "$plugin_src" '_("Toggle Preview Position (Sidebar / Message Window)")'
assert_has "$plugin_src" 'markdown_config_set_view_pos(conf, next)'
assert_has "$plugin_src" 'KB_PREVIEW_MENU_REFRESH'

# P30 / release checks
assert_has "$("$BIN" --version)" '0.4.3'
assert_has "$(cat .github/workflows/ci.yml)" 'make lint && make test && make plugin'
assert_has "$(cat CHANGELOG.md)" '## 0.4.3'
assert_has "$(cat README.md)" 'custom_css'
assert_has "$(cat README.md)" 'Shortcuts'

echo "BEHAVIOR SUMMARY: shell_pass=$pass core_unit_pass=$core_unit fail=0"
