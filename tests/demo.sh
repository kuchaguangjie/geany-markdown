#!/usr/bin/env bash
# Demo renderer: builds a sample corpus covering empty doc, large doc, many headings,
# aligned tables, task lists, footnotes and multilingual/multi-language code blocks,
# renders them to a temporary directory and prints a summary.
set -euo pipefail
cd "$(dirname "$0")/.."

BIN="${BIN:-./bin/md2html}"

if [ -n "${DEMO_OUT_DIR:-}" ]; then
    OUT="$DEMO_OUT_DIR"
    mkdir -p "$OUT"
else
    OUT="$(mktemp -d /tmp/geany-markdown-demo-XXXXXX)"
fi
DEMO_TMP=$(mktemp -d)
trap 'rm -rf "$DEMO_TMP"' EXIT
mkdir -p "$OUT/inputs" "$OUT/html"

IN="$OUT/inputs"

# 1. Empty document
: > "$IN/empty.md"

# 2. Large document (~1 MB)
para="Markdown preview performance and cache check paragraph with **bold**, \`code\` and links https://example.com. "
: > "$IN/large.md"
for i in $(seq 1 2500); do
    printf '### Doc section %s\n\n%s%s%s\n\n' "$i" "$para" "$para" "$para" >> "$IN/large.md"
done

# 3. Many headings (2000 headings across levels)
: > "$IN/many-headings.md"
for i in $(seq 1 2000); do
    lv=$(( (i % 4) + 1 ))
    hashes=$(printf '%*s' "$lv" '' | tr ' ' '#')
    printf '%s Heading %s\n\n' "$hashes" "$i" >> "$IN/many-headings.md"
done

# 4. Table alignment
cat > "$IN/tables.md" <<'EOF'
# Alignment Demo

| Left column | Center column | Right column | Default column |
|:------------|:-------------:|-------------:|----------------|
| alpha       | beta          | gamma        | delta          |
| 10          | 20            | 30           | 40             |
EOF

# 5. Task lists
cat > "$IN/tasks.md" <<'EOF'
# Release Tasks

- [ ] Write documentation
- [x] Add unit tests
- [ ] Package tarball

1. Ordered step
2. Another step
EOF

# 6. Footnotes (including heading id collision and repeated reference)
cat > "$IN/footnotes.md" <<'EOF'
# fn-1

First reference[^a], repeated reference[^a], second footnote[^b].

[^a]: Details for note **A**.
[^b]: Details for note B with `code`.
EOF


# 8. Preview search target document (search keywords for live preview bar demo)
cat > "$IN/search-target.md" <<'EOF'
# Search Demo Section One

Alpha beta gamma. Search word: needleword here.

## Search Demo Section Two

Delta epsilon zeta. Another needleword appears in this section.

## Search Demo Section Three

End of document with unique raretoken for testing no-match vs match behavior.
EOF

# Custom CSS file to overlay via --css (equivalent to plugin custom_css)
cat > "$IN/custom.css" <<'EOF'
.demo-custom-banner { outline: 3px solid #c0ffee; }
body { letter-spacing: 0.33px; }
EOF

# 7. Multi-language and multilingual code blocks
cat > "$IN/code-multilang.md" <<'EOF'
# Polyglot Code Samples

```python
# 中文注释: Python sample
def greet(name):
    return f"Hello, {name}"  # greeting
```

```rust
// 中文注释: Rust sample
fn main() { let s = "你好 Rust"; println!("{}", s); }
```

```cpp
class Greeter { public: void say() { /* 注释 */ return; } };
```

```go
func main() { x := "go"; _ = x } // 注释
```

```ts
interface User { name: string; }
```

```html
<!-- HTML 注释 -->
<div class="greet">你好</div>
```

```
plain unlabeled code block
```
EOF

render_one() {
    local name="$1"
    shift
    local in_f="$IN/$name.md" out_f="$OUT/html/$name.html"
    local t0 t1 ms
    t0=$(date +%s%N)
    "$BIN" "$@" "$in_f" > "$out_f"
    t1=$(date +%s%N)
    ms=$(( (t1 - t0) / 1000000 ))
    local ib ob
    ib=$(wc -c < "$in_f" | tr -d ' ')
    ob=$(wc -c < "$out_f" | tr -d ' ')
    printf '%-22s in=%9s B  out=%9s B  time=%4s ms\n' "$name" "$ib" "$ob" "$ms"
}

echo "Rendering sample corpus to $OUT/html ..."
render_one empty --standalone
render_one large --standalone --toc --theme auto
render_one many-headings --standalone --toc --theme dark
render_one tables --standalone --theme light
render_one tasks --standalone
render_one footnotes --standalone
render_one code-multilang --standalone --theme light

# Extra variants demonstrating theme three-state and --no-highlight
"$BIN" --standalone --theme dark "$IN/tables.md" > "$OUT/html/tables-dark.html"
"$BIN" --no-highlight --standalone "$IN/code-multilang.md" > "$OUT/html/code-nohl.html"
"$BIN" --standalone "$IN/empty.md" --out "$OUT/html/empty-out.html"

# Content verification

# Additional variants: custom CSS overlay, theme auto (light/dark already rendered above), search sample
"$BIN" --standalone --css "$IN/custom.css" "$IN/tables.md" > "$OUT/html/tables-custom-css.html"
"$BIN" --standalone --theme auto "$IN/tables.md" > "$OUT/html/theme-auto.html"
"$BIN" --standalone --toc "$IN/search-target.md" > "$OUT/html/search-target.html"
grep -q '<!DOCTYPE html>' "$OUT/html/empty.html"
grep -q 'text-align: center' "$OUT/html/tables.html"
grep -q 'text-align: right' "$OUT/html/tables.html"
grep -q 'type="checkbox"' "$OUT/html/tasks.html"
grep -q 'footnote-backref' "$OUT/html/footnotes.html"
grep -q '<div class="code-lang">rust</div>' "$OUT/html/code-multilang.html"
grep -q 'code-copy-btn' "$OUT/html/code-multilang.html"
grep -q 'tok-kw' "$OUT/html/code-multilang.html"
! grep -q 'tok-kw' "$OUT/html/code-nohl.html"
grep -q '#0d1117' "$OUT/html/tables-dark.html"
grep -q '#ffffff' "$OUT/html/tables.html"
for h in "$OUT/html/"*.html; do
    if grep -q '@@markdown@@\|@@toc@@\|@@css@@' "$h"; then
        echo "Unreplaced placeholder found in $h" >&2
        exit 1
    fi
done

count_out=$(ls -1 "$OUT/html/"*.html | wc -l | tr -d ' ')
in_count=$(ls -1 "$IN/"*.md | wc -l | tr -d ' ')
if [ "$count_out" -ne 13 ] || [ "$in_count" -ne 8 ]; then
    echo "Demo count mismatch: html=$count_out md=$in_count" >&2
    exit 1
fi

# P39 extended demo checks: custom CSS, theme three-state, search content, copy feedback, Join Lines C demo
grep -q '#c0ffee\|letter-spacing: 0.33px' "$OUT/html/tables-custom-css.html"
grep -q 'background-color: #ffffff' "$OUT/html/tables.html"
grep -q 'background-color: #0d1117' "$OUT/html/tables-dark.html"
grep -q 'background-color: #ffffff' "$OUT/html/theme-auto.html"   # CLI auto resolves to light
grep -q 'needleword' "$OUT/html/search-target.html"
grep -q 'Copied!' "$OUT/html/code-multilang.html"
grep -q 'Copy failed!' "$OUT/html/code-multilang.html"
grep -q 'code-copy-ok' "$OUT/html/code-multilang.html"
grep -q 'md-searchbar' plugin/viewer.c
grep -q 'mdPreviewSearchOpen' plugin/viewer.c

# Join Lines live C function demo (pure libc core function)
cat > "$DEMO_TMP/join_demo.c" <<'CEOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "markdown_render.h"
int main(void) {
    const char *s1 = "alpha   \n   beta  ";
    const char *s2 = "first line  \n\n  second line\n\tthird line";
    size_t n1 = 0, n2 = 0;
    char *j1 = md_join_lines_text(s1, strlen(s1), &n1);
    char *j2 = md_join_lines_text(s2, strlen(s2), &n2);
    if (!j1 || !j2) return 1;
    printf("Join sample 1: '%s'\n", j1);
    printf("Join sample 2: '%s'\n", j2);
    free(j1); free(j2);
    return (n1 > 0 && n2 > 0) ? 0 : 1;
}
CEOF
${CC:-cc} -O2 -std=gnu99 -Icore -Iplugin -Ivendor/md4c "$DEMO_TMP/join_demo.c" \
    core/markdown_render.c vendor/md4c/md4c.c vendor/md4c/md4c-html.c vendor/md4c/entity.c -o "$DEMO_TMP/join_demo"
"$DEMO_TMP/join_demo"
echo "Demo preview-search and code-copy features verified (plugin assets + C core output)"

echo "DEMO OUT DIR: $OUT"
echo "DEMO SUMMARY: files_rendered=$count_out fail=0 corpus_files=$in_count features=11"
echo "DEMO RESULT: PASS"
