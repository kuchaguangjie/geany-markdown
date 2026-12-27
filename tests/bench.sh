#!/usr/bin/env bash
# Benchmark: generates ~1 MB Markdown with 2000 headings (unique and repeated-title variants),
# measures cold CLI render time and asserts < 1500 ms, and verifies the render cache.
set -euo pipefail
cd "$(dirname "$0")/.."

BIN="${BIN:-./bin/md2html}"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

para="Lorem ipsum dolor sit amet, consectetur adipiscing elit sed do eiusmod tempor. "
unit=""
for _ in 1 2 3 4 5 6 7; do
    unit="$unit$para"
done

b1="$TMP/bench-1mb.md"
b2="$TMP/bench-dup.md"
: > "$b1"
: > "$b2"
for i in $(seq 1 2000); do
    printf '## Section %s\n\n%s\n' "$i" "$unit" >> "$b1"
    printf '## Repeated Title\n\n%s\n' "$unit" >> "$b2"
done

size1=$(wc -c < "$b1" | tr -d ' ')
heads1=$(grep -c '^## ' "$b1" || true)
if [ "$size1" -lt 1000000 ] || [ "$heads1" -ne 2000 ]; then
    echo "BENCH GENERATION FAILED: size=$size1 headings=$heads1" >&2
    exit 1
fi

echo "Generated input: $size1 bytes (~$(($size1 / 1048576)) MiB), headings=$heads1"

time_ms() {
    local t0 t1
    t0=$(date +%s%N)
    "$@" >/dev/null
    t1=$(date +%s%N)
    echo $(( (t1 - t0) / 1000000 ))
}

r1=$(time_ms "$BIN" --standalone --toc --theme dark "$b1")
r2=$(time_ms "$BIN" --standalone --toc --theme dark "$b1")
r3=$(time_ms "$BIN" --standalone --toc --theme dark "$b1")
d1=$(time_ms "$BIN" --standalone --toc "$b2")
out_check="$TMP/out-check.html"
tout=$(time_ms "$BIN" --standalone --toc --theme dark --out "$out_check" "$b1")

max_r=$(( r1 > r2 ? (r1 > r3 ? r1 : r3) : (r2 > r3 ? r2 : r3) ))
min_r=$(( r1 < r2 ? (r1 < r3 ? r1 : r3) : (r2 < r3 ? r2 : r3) ))

echo "Cold render ms for 1MB/2000 headings (3 runs): $r1, $r2, $r3 (min=${min_r} ms, max=${max_r} ms)"
echo "Repeated-title 1MB (slug dedup stress) cold render ms: $d1"
echo "--out mode render ms: $tout (output size $(wc -c < "$out_check" | tr -d ' ') bytes)"

[ -s "$out_check" ] || { echo "BENCH FAILED: --out produced empty file" >&2; exit 1; }
if [ "$max_r" -ge 1500 ] || [ "$d1" -ge 1500 ]; then
    echo "BENCH RESULT: FAIL (render >= 1500 ms)" >&2
    exit 1
fi

# Compile and run pure-libc unit tests + cache timing check
${CC:-cc} -O2 -std=gnu99 -Wall -Wextra -Icore -Iplugin -Ivendor/md4c \
    tests/test-core-extra.c core/markdown_render.c vendor/md4c/md4c.c \
    vendor/md4c/md4c-html.c vendor/md4c/entity.c -o "$TMP/test-core"
"$TMP/test-core"
"$TMP/test-core" --timing "$b1"

echo "BENCH SUMMARY: size_bytes=$size1 headings=$heads1 limit_ms=1500 cache_verified=1 result=PASS"
echo "BENCH RESULT: PASS"
