#!/usr/bin/env bash
# Create a source release tarball excluding bin/, build/, .git and build outputs.
set -euo pipefail
cd "$(dirname "$0")/.."

VERSION="${1:-0.4.3}"
OUT_DIR="${DIST_DIR:-$(pwd)}"
mkdir -p "$OUT_DIR"

DIST_NAME="geany-markdown-$VERSION"
OUT_FILE="$OUT_DIR/$DIST_NAME.tar.gz"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

mkdir -p "$WORK/pkg/$DIST_NAME"
tar --exclude='./bin' --exclude='./build' --exclude='./.git' --exclude='./locale' \
    --exclude='./*.tar.gz' --exclude='./*.gcda' --exclude='./*.gcno' \
    -cf - . | tar -xf - -C "$WORK/pkg/$DIST_NAME"

tar -czf "$OUT_FILE" -C "$WORK/pkg" "$DIST_NAME"

# Verify exclusions and required files in the archive
listing="$WORK/listing.txt"
tar -tzf "$OUT_FILE" > "$listing"
if grep -Eq "(^|/)(bin|build|\.git)(/|$)" "$listing"; then
    echo "DIST FAILED: archive contains bin/, build/ or .git entries" >&2
    exit 1
fi
for req in Makefile core/markdown_render.c core/markdown_render.h cli/md2html.c \
           plugin/plugin.c plugin/viewer.c install.sh tests/run-tests.sh \
           tests/bench.sh tests/demo.sh po/zh_CN.po po/POTFILES.in README.md LICENSE; do
    if ! grep -qx "$DIST_NAME/$req" "$listing"; then
        echo "DIST FAILED: missing $req in archive" >&2
        exit 1
    fi
done

size=$(wc -c < "$OUT_FILE" | tr -d ' ')
echo "DIST PACKAGE: $OUT_FILE"
echo "DIST SIZE: $size bytes"
echo "DIST CHECK: PASS (excludes bin/build/.git, all required sources present)"
