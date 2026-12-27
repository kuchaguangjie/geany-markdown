#!/usr/bin/env bash
# Full from-scratch acceptance run in two independent temporary directories.
# Fails (non-zero exit) on any error or if the two deterministic summaries differ.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$(pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

summaries=()

for run in 1 2; do
    echo "==================== VERIFY RUN $run ===================="
    SRC="$WORK/src$run"
    mkdir -p "$SRC"
    tar --exclude='./bin' --exclude='./build' --exclude='./.git' --exclude='./locale' \
        --exclude='./*.tar.gz' -C "$ROOT" -cf - . | tar -xf - -C "$SRC"

    (
        cd "$SRC"
        make lint > "$WORK/lint$run.log" 2>&1
        make > "$WORK/make$run.log" 2>&1
        make test > "$WORK/test$run.log" 2>&1
    )
    echo "[run $run] lint and make: OK"

    test_line=$(grep -E '^pass=[0-9]+ fail=[0-9]+$' "$WORK/test$run.log" | tail -n 1)
    echo "[run $run] make test: $test_line"
    p_num=$(printf '%s' "$test_line" | sed -n 's/pass=\([0-9]*\) .*/\1/p')
    f_num=$(printf '%s' "$test_line" | sed -n 's/.*fail=\([0-9]*\)$/\1/p')
    if [ -z "$p_num" ] || [ "$f_num" != "0" ]; then
        echo "VERIFY FAILED: run $run make test did not pass" >&2
        exit 1
    fi

    behav_line=$( (cd "$SRC" && bash tests/verify-behavior.sh .) | grep '^BEHAVIOR SUMMARY:')
    echo "[run $run] $behav_line"

    bench_out=$(cd "$SRC" && make -s bench)
    printf '%s\n' "$bench_out" | grep -E 'Cold render|Repeated-title|BENCH SUMMARY|BENCH RESULT'
    if ! printf '%s' "$bench_out" | grep -q 'BENCH RESULT: PASS'; then
        echo "VERIFY FAILED: bench failed in run $run" >&2
        exit 1
    fi
    bench_summary=$(printf '%s' "$bench_out" | grep '^BENCH SUMMARY:')

    demo_out=$(cd "$SRC" && DEMO_OUT_DIR="$WORK/demo$run" make -s demo)
    printf '%s\n' "$demo_out" | grep -E 'in=|DEMO SUMMARY|DEMO RESULT'
    demo_summary=$(printf '%s' "$demo_out" | grep '^DEMO SUMMARY:')
    demo_files=$(printf '%s' "$demo_summary" | sed -n 's/.*files_rendered=\([0-9]*\).*/\1/p')
    if ! printf '%s' "$demo_summary" | grep -q 'fail=0'; then
        echo "VERIFY FAILED: demo failed in run $run" >&2
        exit 1
    fi

    # Source distribution package check and clean build from extracted tarball
    dist_dir="$WORK/dist$run"
    mkdir -p "$dist_dir"
    dist_out=$(cd "$SRC" && make -s dist DIST_DIR="$dist_dir")
    printf '%s\n' "$dist_out" | grep '^DIST '
    tar_pkg="$dist_dir/geany-markdown-0.4.4.tar.gz"
    mkdir -p "$WORK/extracted$run"
    tar -xzf "$tar_pkg" -C "$WORK/extracted$run"
    ex_dir=$(find "$WORK/extracted$run" -mindepth 1 -maxdepth 1 -type d | head -n 1)
    (
        cd "$ex_dir"
        make lint > "$WORK/extract-lint$run.log" 2>&1
        make > "$WORK/extract-make$run.log" 2>&1
    )
    ex_ver=$("$ex_dir/bin/md2html" --version)
    echo "[run $run] dist tarball builds standalone from scratch ($ex_ver): PASS"

    i18n="SKIP"
    if command -v msgfmt >/dev/null 2>&1; then
        (cd "$SRC" && make -s translations)
        if [ -s "$SRC/locale/zh_CN/LC_MESSAGES/geany-markdown.mo" ]; then
            i18n="PASS"
        else
            echo "VERIFY FAILED: zh_CN.mo missing after make translations" >&2
            exit 1
        fi
    fi

    shell_b=$(printf '%s' "$behav_line" | sed -n 's/.*shell_pass=\([0-9]*\).*/\1/p')
    core_u=$(printf '%s' "$behav_line" | sed -n 's/.*core_unit_pass=\([0-9]*\).*/\1/p')
    behav_f=$(printf '%s' "$behav_line" | sed -n 's/.*fail=\([0-9]*\)$/\1/p')
    if [ "$behav_f" != "0" ]; then
        echo "VERIFY FAILED: behavior fail != 0 in run $run" >&2
        exit 1
    fi

    summaries+=("make_test_pass=$p_num make_test_fail=$f_num lint=PASS behavior_shell=$shell_b behavior_core_unit=$core_u bench=PASS demo_files=$demo_files dist_build=PASS i18n=$i18n")
done

echo "VERIFY RUN 1 SUMMARY: ${summaries[0]}"
echo "VERIFY RUN 2 SUMMARY: ${summaries[1]}"

if [ "${summaries[0]}" != "${summaries[1]}" ]; then
    echo "VERIFY RESULT: FAIL (summaries differ between two runs)" >&2
    exit 1
fi

echo "VERIFY CONSISTENCY: identical summaries across two runs"
echo "VERIFY RESULT: PASS"
exit 0
