# Verification Report (P32-P39, version 0.4.4)

This document records the verification commands and **real captured outputs** for P32-P39, before/after `make test` pass counts and line coverage numbers, and engineering verification details. Everything in this file is in English.

## 1. Environment and verification methodology

- Sandbox: Linux x86_64, `gcc` 11.4, `make`, `git` 2.34, `gcov` 11.4, `gettext` (`msgfmt`/`xgettext`/`msgcmp`), `python3`. Development packages for `gtk+-3.0` / `webkit2gtk-4.1` / `geany` and a graphical display are **not** installed in the sandbox.
- `core/`, `cli/` and `md2html --serve` run natively and directly (`make`, `make lint`, `make test`, `make bench`, `make demo`, `make dist`, `make verify`, `make coverage`, plus ASan/UBSan builds).
- Plugin source files (`plugin/*.c`, unmodified) were compiled and linked with minimal GTK3/WebKitGTK/Geany header stubs in `/tmp/md-stubs` (outside this repository, never committed or shipped) combined with **real system GLib/GObject/GKeyFile**, and executed against real GLib main loops, GObject properties/signals and keyfiles. They were also syntax-linted with `-Wall -Wextra -Wpedantic -Werror` (zero warnings) and linked into a shared library `.so` with stubs.
- CI `.github/workflows/ci.yml` runs real GTK3/WebKitGTK 4.1/Geany builds on `ubuntu-latest` (`make lint && make test && make plugin` plus `make verify`, `make bench`, `make demo`, `make translations`).
- `vendor/md4c/` and `LICENSE` were re-verified byte-identical against the original archive (`diff -r` / `cmp`).

## 2. Before/after metrics (Round 5: 0.4.3 -> 0.4.4)

| Metric | Before (Round 4 commit `cf6b970`, 0.4.3) | After (Round 5, 0.4.4) | Change |
|--------|------------------------------------------|-----------------------|--------|
| `make test` pass count | **490** (`fail=0`) | **540** (`fail=0`) | +50, not decreased |
| Core line coverage (`core/markdown_render.c`, `gcov`) | **84.47%** of 1320 lines | **84.86%** of 1354 lines | **+0.39 percentage points (not decreased)** |
| Deterministic core unit assertions (`test-core-extra.c`) | 25 | **43** | +18 |
| GLib plugin runtime harness assertions | 130 (`crit_count=0`) | **143** (`crit_count=0`) | +13 |

Coverage measurement method: identical `tests/coverage-core.sh` script run on baseline extracted via `git archive cf6b970 | tar -x -C /tmp/base-r5` and on current tree, both with `CASES_DIR="$PWD/tests/cases"` so both measure the exact same input corpus. Real tail outputs:

Baseline coverage tail:
```
File '/tmp/base-r5/core/markdown_render.c'
Lines executed:84.47% of 1320
CORE_LINE_COVERAGE=84.47% of 1320 lines
```

After coverage tail:
```
File '/mnt/tos/workspace/geany-markdown/core/markdown_render.c'
Lines executed:84.86% of 1354
CORE_LINE_COVERAGE=84.86% of 1354 lines
```

Baseline `make test` real last line:
```
pass=490 fail=0
```

After `make test` real tail:
```
gcc -Icore -Ivendor/md4c -Iplugin -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror core/markdown_render.c cli/md2html.c
GTK/WebKit/Geany dev packages not found: skipping plugin lint (core/cli lint passed)
pass=540 fail=0
```

## 3. Per-requirement verification (P32-P39)

### P32 Default shortcuts work out of the box (`Ctrl+Shift+Alt+C` etc., no factory conflicts)

Changes:
- All six preview keybindings now default to `GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK` (`Ctrl+Shift+Alt`): Copy `GDK_KEY_c` (`Ctrl+Shift+Alt+C`), Select all `GDK_KEY_a`, Zoom in `GDK_KEY_plus`, Zoom out `GDK_KEY_minus`, Reset `GDK_KEY_0`, Search `GDK_KEY_f` (`Ctrl+Shift+Alt+F` avoids Geany Find in Files `Ctrl+Shift+F`).
- `markdown_viewer_handle_key` fallback requires `!(state & GDK_CONTROL_MASK) || !(state & GDK_SHIFT_MASK) || !(state & GDK_MOD1_MASK)` -> returns `FALSE`, so non-Alt combos are no longer preview bindings. Still registered via `keybindings_register_plugin` (`Markdown Preview: ...` labels) so users can rebind in Geany Keybindings.
- README shortcut table lists all new defaults and explains why (`Ctrl+Shift+C` conflict with Geany factory binding, `Ctrl+Shift+F` Find in Files) and has a "How to change shortcuts when a conflict happens" section (`Edit -> Preferences -> Keybindings` -> `Markdown Preview:` entries -> press new combo -> OK/Apply).

Commands:
```bash
grep -n 'GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK' plugin/plugin.c
make test
bash tests/verify-behavior.sh
```

Real `grep -n` output (first 3 lines):
```
175:    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
178:    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
181:    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
```

GLib runtime harness real lines:
```
PASS: P19: legacy non-Shift Ctrl+C is no longer handled by preview
PASS: P32: all 6 preview keybindings default to Ctrl+Shift+Alt combos (conflict-free)
PASS: P19: Copy keybinding callback copies preview selection to clipboard
PASS: P19: clipboard holds text after default copy keybinding
PASS: P19: Select All keybinding callback runs SELECT_ALL
PASS: P19: Zoom in keybinding increases zoom
PASS: P19: Zoom out keybinding decreases zoom
PASS: P19: Reset zoom keybinding restores 1.0
PASS: P19: Search keybinding opens preview search via JS hook
```

Desktop `xclip` manual verification on fresh Geany 2.0 config (no manual rebinding):
1. Restart Geany after installing with `./install.sh --prefix ~/.local`.
2. Drag-select text in preview, press `Ctrl+Shift+Alt+C`, run `xclip -o -selection clipboard` -> outputs selected text.
3. Press `Ctrl+Shift+Alt+A` then `Ctrl+Shift+Alt+C` -> `xclip -o -selection clipboard` outputs full preview text.
4. Press `Ctrl+C` in editor -> normal editor copy.

### P33 Preferences entry path and theme default

Changes:
- `plugin->info->name` set to `"Markdown Preview"` so Geany's Plugin Manager lists `Markdown Preview`; `plugin->funcs->configure` (`md_plugin_configure`) opens the plugin's own preferences GUI. README specifies exact entry **`Tools -> Plugin Manager -> Markdown Preview -> Preferences`** (ASCII and arrow forms).
- `theme` default is `auto` (`Follow editor` index 2, `Light` index 0 -> `light`, `Dark` index 1 -> `dark`); OK/Apply writes `markdown.conf` immediately and updates preview. `md2html --theme light|dark|auto` supported (`auto` resolves to light in CLI).

Commands:
```bash
./bin/md2html --standalone --theme light tests/cases/01-headings.md | grep 'body {' | head -1
./bin/md2html --standalone --theme dark tests/cases/01-headings.md | grep 'body {' | head -1
./bin/md2html --standalone --theme auto tests/cases/01-headings.md | grep 'body {' | head -1
```
Real CLI body CSS output (light, dark, auto):
```
body { font-family: sans-serif; font-size: 11pt; background-color: #ffffff; color: #000000; line-height: 1.6; }
body { font-family: sans-serif; font-size: 11pt; background-color: #0d1117; color: #e6edf3; line-height: 1.6; }
body { font-family: sans-serif; font-size: 11pt; background-color: #ffffff; color: #000000; line-height: 1.6; }
```
GLib runtime harness lines:
```
PASS: P33: Plugin Manager displays entry name Markdown Preview
PASS: P21: old config without theme gets default auto, no crash
PASS: P21: theme=light preview stays light and ignores [view] dark bg_color
PASS: P21: theme=dark preview is dark
PASS: P21: theme=auto with dark editor background selects dark theme
PASS: P21: auto theme change triggers preview refresh
PASS: P21: theme=auto with light editor background selects light theme
PASS: P21: explicit light not overridden by dark editor in light mode
PASS: P21: theme=auto maps to dropdown index 2 (Follow editor)
PASS: P21: preferences index 0 writes theme=light
```
`make test` includes `p33-plugin-name`, `p33-readme-entry`, `p33-theme-auto-def`, `p33-cli-light`, `p33-cli-dark` (all passing in `pass=540 fail=0`).

### P34 Code block Copy button truly works and shows feedback

Changes:
- `CODE_COPY_SCRIPT` uses capture-phase delegated click handler on `.code-copy-btn`, posts `{cmd:'copy', text}` to native `mdBridge` (`gtk_clipboard_set_text` on `GDK_SELECTION_CLIPBOARD`) and also runs synchronous hidden-textarea `execCommand('copy')` fallback, plus Clipboard API promise fallback.
- Success shows `Copied!` with `.code-copy-ok` (green theme CSS) for 2000 ms then reverts; failure shows `Copy failed!` with `.code-copy-err` (red theme CSS) for 2000 ms then reverts. Works on unlabeled blocks and with `--no-highlight`.
- Plugin preview injects localized labels (`__mdCopyLabels` via `_('Copy')`, `_('Copied!')`, `_('Copy failed!')`); msgids `Copied!` and `Copy failed!` are in `po/zh_CN.po` (verified by `run-tests.sh` and `msgfmt`/`msgcmp`).

Real runtime harness lines:
```
PASS: P23: mdBridge copy message writes exact unescaped plain code text to system clipboard
PASS: P34: preview injects localized Copy feedback labels and buttons
```
`make test` checks passing: `p34-fb-ok`, `p34-fb-err`, `p34-fb-txt`, `p34-fb-errtxt`, `p34-po-ok`, `p34-po-err`, `p34-view-labels` plus core C unit assertions on `Copied!`, `Copy failed!`, `.code-copy-ok`, `.code-copy-err` in light CSS. Golden `24-code-copy-btn.html` and `04-code-fence.html` include the updated script.

Desktop check: in Geany preview click any block's `Copy` -> button turns `Copied!` for ~2 s and reverts; `xclip -o -selection clipboard` prints that block's pure code text.

### P35 Editor Join Lines (`Ctrl+J`)

Changes and rules (all documented in README under "Editor Join Lines (`Ctrl+J`, P35)"):
- Registered via `keybindings_register_plugin` with `GDK_KEY_j` + `GDK_CONTROL_MASK` (default `Ctrl+J`), user-rebindable in Keybindings (`Markdown Preview: Join Lines`).
- Only `.md` / `.markdown` (case-insensitive) files or unsaved Markdown filetype buffers; non-Markdown callback returns `FALSE` without editing so Geany default behavior runs.
- Pure libc core function `md_join_lines_text` handles trimming and single-space joining; last line without next is a no-op; blank lines skipped cleanly (all-blank -> empty); selection joins whole lines to `sel_end - 1` line (next line excluded when selection ends at its line start); applied inside Scintilla undo group so Ctrl+Z restores everything in one step.

GLib runtime harness lines (invoking actual registered `markdown_editor_join_lines` callback):
```
PASS: P35: Join Lines registered as Geany keybinding (Ctrl+J)
PASS: P35: Ctrl+J no selection joins current and next line with single space
PASS: P35: Join Lines undoable via Scintilla undo action
PASS: P35: multi-line selection joins selected lines into one line
PASS: P35: selection ending at next line start excludes next line (boundary)
PASS: P35: last line without next line is a no-op
PASS: P35: non-Markdown Ctrl+J returns FALSE and leaves editor content unchanged
```
Pure core unit assertions: `tests/test-core-extra.c` runs 43 deterministic assertions total (including 5 `md_join_lines_text` cases), also run under ASan/UBSan with zero errors (`CORE UNIT ASSERTIONS PASSED: 43`).
`make demo` real Join Lines outputs (verbatim):
```
Join sample 1: 'alpha beta'
Join sample 2: 'first line second line third line'
```

### P36 More highlight languages

Added `lua` (with `--` line and `--[[ ]]` block comments; block checked before line comment in `highlight_code`), `toml`, `ini`, `dockerfile`/`docker` (case-insensitive instructions) in addition to existing `ruby`, `kotlin`, `swift`, `php`. Total 24 language families / 41 tags, still only `.tok-kw`/`.tok-str`/`.tok-com`, `--no-highlight` works. New golden `tests/cases/27-more-langs.md` + `.html` and per-language assertions in `run-tests.sh`, `verify-behavior.sh` and C unit tests.

Real CLI outputs (`bin/md2html` on one-line snippets per language):
```
$ for lua/toml/ini/dockerfile snippets through bin/md2html
<div class="code-block"><div class="code-lang">lua</div><pre><code class="language-lua"><span class="tok-kw">local</span> x = <span class="tok-kw">true</span>
<div class="code-block"><div class="code-lang">toml</div><pre><code class="language-toml">enabled = <span class="tok-kw">true</span>
<div class="code-block"><div class="code-lang">ini</div><pre><code class="language-ini">active = <span class="tok-kw">yes</span>
<div class="code-block"><div class="code-lang">dockerfile</div><pre><code class="language-dockerfile"><span class="tok-kw">FROM</span> alpine
```
`--no-highlight` tests (`p36-nohl-tok`, C unit check) confirmed `tok-kw` absent on new languages.

### P37 Preview scroll -> editor sync (bidirectional, loop-safe, default on)

Changes:
- Existing `[render] scroll_sync` (editor -> preview) kept; new `[render] scroll_sync_back` default `true` plus Preferences `Preview Scroll Sync` checkbox (row 14).
- Preview `scroll` posts `{cmd:'preview-scroll', ratio}` via `mdBridge` (throttled ~90 ms); C maps to editor line via `SCI_SETFIRSTVISIBLELINE` (or `SCI_VISIBLEFROMDOCLINE`) with 60 ms C throttle and +/-1 line tolerance.
- Anti-loop: JS `window.__mdSuppressPreviewScroll` flag during programmatic `window.scrollTo` (+150 ms timer), C 200 ms ignore window after `last_prog_preview_ms`, and 150 ms suppression of editor -> preview JS right after `last_rev_sync_ms`.

GLib runtime harness lines:
```
PASS: P37: preview scroll to 0.5 ratio scrolls editor to ~100th line
PASS: P37: editor->preview suppressed right after preview->editor scroll
PASS: P37: preview scroll echoes ignored within suppression window
PASS: P37: scroll_sync_back=false disables preview->editor scroll sync
```
`make test` also checks `p37-*` source invariants (all passing).

### P38 Local preview server (`md2html --serve PORT`)

Implementation (`cli/md2html.c`, only libc/POSIX sockets): binds `htonl(INADDR_LOOPBACK)` on `127.0.0.1` only, prints `Serving on http://127.0.0.1:PORT/` to stdout, serves full `md_render_document_ex` HTML from fresh file read on `/`, injects script polling `/__md_version` (FNV-1a content token) every 700 ms and reloading on change, `Cache-Control: no-store`, 404 on unknown paths, 405 on non-GET/HEAD, `bind` error exit 1 on occupied port, arg errors exit 2, `SIGINT` via `sig_atomic_t` flag with 200 ms `select` timeout exits 0.

Commands and real outputs:
```bash
python3 tests/test-serve.py ./bin/md2html
```
```
SERVE CHECKS PASSED: 14
```
ASan + LeakSanitizer (`detect_leaks=1`) binary run (process exits 0 with zero leaks reported):
```
SERVE CHECKS PASSED: 14
```
`make test` and `verify-behavior.sh` also run `test-serve.py`. Cleanup of child processes and temp dirs is guaranteed by `finally` / `TemporaryDirectory`; no leftover server processes remain.

### P39 Engineering delivery and documentation

- `make verify` (`tests/verify.sh`): runs full acceptance twice in two separate `mktemp -d` directories populated by `tar` excluding `bin`/`build`/`.git`/`locale`: `make lint`, `make`, `make test` (includes `test-serve.py` and all goldens), `tests/verify-behavior.sh` (P19-P38 assertions including serve and core unit), `make bench`, extended `make demo` (into per-run temp dirs), `make dist` (`geany-markdown-0.4.4.tar.gz`) plus tarball extraction and `make lint` + `make` inside extracted source, and `make translations`. Compares canonical `VERIFY RUN k SUMMARY` strings for exact equality; any failure exits non-zero.
- `make demo` (`tests/demo.sh`): covers empty document, large ~1 MB document, 2000 headings, aligned tables, task lists, footnotes (with id collision), multilingual/multi-language code blocks, custom CSS overlay (`custom.css` via `--css`), theme three-state (`light`, `dark`, `auto` outputs verified), preview search target and plugin search assets, code Copy buttons + `Copied!`/`Copy failed!` strings, `--no-highlight` and `--out` variants, plus live C `md_join_lines_text` Join Lines outputs. Asserts exact counts (13 HTML outputs, 8 `.md` inputs) and deterministic summary (`DEMO SUMMARY: files_rendered=13 fail=0 corpus_files=8 features=11`).
- `README.md` and `docs/ARCHITECTURE.md` synchronized (all English; `README.zh-CN.md` updated separately as the only Chinese document); `CHANGELOG.md` has `## 0.4.4` in English; version is `0.4.4` everywhere.
- CI `.github/workflows/ci.yml`: `core-cli-no-gtk` runs lint, build, `make test`, `make bench`, `make demo`; `plugin-with-gtk` installs GTK3/WebKitGTK 4.1/Geany dev packages and runs `make lint && make test && make plugin`, `make translations`, `make verify`.
- Tests cover P32-P38; no old cases deleted and no assertions weakened (`pass` grew from 490 to 540; core line coverage grew from 84.47% to 84.86%).

## 4. Full required verbatim command outputs

### `make lint`
```
gcc -Icore -Ivendor/md4c -Iplugin -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror core/markdown_render.c cli/md2html.c
GTK/WebKit/Geany dev packages not found: skipping plugin lint (core/cli lint passed)
```
(Also ran identical `-Wall -Wextra -Wpedantic -Werror` syntax check on all 4 `plugin/*.c` with stub headers: exited 0 with zero warnings.)

### `make test` (tail)
```
gcc -Icore -Ivendor/md4c -Iplugin -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror core/markdown_render.c cli/md2html.c
GTK/WebKit/Geany dev packages not found: skipping plugin lint (core/cli lint passed)
pass=540 fail=0
```

### `make verify` (full real output)
```
==================== VERIFY RUN 1 ====================
[run 1] lint and make: OK
[run 1] make test: pass=540 fail=0
[run 1] BEHAVIOR SUMMARY: shell_pass=84 core_unit_pass=43 fail=0
Cold render ms for 1MB/2000 headings (3 runs): 61, 61, 60 (min=60 ms, max=61 ms)
Repeated-title 1MB (slug dedup stress) cold render ms: 62
BENCH SUMMARY: size_bytes=1140893 headings=2000 limit_ms=1500 cache_verified=1 result=PASS
BENCH RESULT: PASS
empty                  in=        0 B  out=     1754 B  time=   1 ms
large                  in=   868893 B  out=  1382040 B  time=  69 ms
many-headings          in=    33893 B  out=   133954 B  time=   5 ms
tables                 in=      274 B  out=     2439 B  time=   1 ms
tasks                  in=      119 B  out=     2209 B  time=   1 ms
footnotes              in=      143 B  out=     2330 B  time=   1 ms
code-multilang         in=      499 B  out=     6180 B  time=   2 ms
DEMO SUMMARY: files_rendered=13 fail=0 corpus_files=8 features=11
DEMO RESULT: PASS
DIST PACKAGE: /tmp/tmp.ln0ilVluGf/dist1/geany-markdown-0.4.4.tar.gz
DIST SIZE: 261183 bytes
DIST CHECK: PASS (excludes bin/build/.git, all required sources present)
[run 1] dist tarball builds standalone from scratch (md2html 0.4.4): PASS
==================== VERIFY RUN 2 ====================
[run 2] lint and make: OK
[run 2] make test: pass=540 fail=0
[run 2] BEHAVIOR SUMMARY: shell_pass=84 core_unit_pass=43 fail=0
Cold render ms for 1MB/2000 headings (3 runs): 60, 62, 60 (min=60 ms, max=62 ms)
Repeated-title 1MB (slug dedup stress) cold render ms: 62
BENCH SUMMARY: size_bytes=1140893 headings=2000 limit_ms=1500 cache_verified=1 result=PASS
BENCH RESULT: PASS
empty                  in=        0 B  out=     1754 B  time=   1 ms
large                  in=   868893 B  out=  1382040 B  time=  72 ms
many-headings          in=    33893 B  out=   133954 B  time=   6 ms
tables                 in=      274 B  out=     2439 B  time=   1 ms
tasks                  in=      119 B  out=     2209 B  time=   1 ms
footnotes              in=      143 B  out=     2330 B  time=   1 ms
code-multilang         in=      499 B  out=     6180 B  time=   1 ms
DEMO SUMMARY: files_rendered=13 fail=0 corpus_files=8 features=11
DEMO RESULT: PASS
DIST PACKAGE: /tmp/tmp.ln0ilVluGf/dist2/geany-markdown-0.4.4.tar.gz
DIST SIZE: 261185 bytes
DIST CHECK: PASS (excludes bin/build/.git, all required sources present)
[run 2] dist tarball builds standalone from scratch (md2html 0.4.4): PASS
VERIFY RUN 1 SUMMARY: make_test_pass=540 make_test_fail=0 lint=PASS behavior_shell=84 behavior_core_unit=43 bench=PASS demo_files=13 dist_build=PASS i18n=PASS
VERIFY RUN 2 SUMMARY: make_test_pass=540 make_test_fail=0 lint=PASS behavior_shell=84 behavior_core_unit=43 bench=PASS demo_files=13 dist_build=PASS i18n=PASS
VERIFY CONSISTENCY: identical summaries across two runs
VERIFY RESULT: PASS
```

### `make bench` (full real output)
```
Generated input: 1140893 bytes (~1 MiB), headings=2000
Cold render ms for 1MB/2000 headings (3 runs): 67, 75, 74 (min=67 ms, max=75 ms)
Repeated-title 1MB (slug dedup stress) cold render ms: 75
--out mode render ms: 85 (output size 1297357 bytes)
CORE UNIT ASSERTIONS PASSED: 43
CACHE TIMING: first_ms=59.928 cached_ms=0.140 hits=1 misses=1
CACHE TIMING CHECK: PASS (cached faster than cold)
BENCH SUMMARY: size_bytes=1140893 headings=2000 limit_ms=1500 cache_verified=1 result=PASS
BENCH RESULT: PASS
```

### `make demo` (full real output)
```
Rendering sample corpus to /tmp/geany-markdown-demo-ZQyDSX/html ...
empty                  in=        0 B  out=     1754 B  time=   6 ms
large                  in=   868893 B  out=  1382040 B  time= 105 ms
many-headings          in=    33893 B  out=   133954 B  time=  26 ms
tables                 in=      274 B  out=     2439 B  time=  20 ms
tasks                  in=      119 B  out=     2209 B  time=  17 ms
footnotes              in=      143 B  out=     2330 B  time=  18 ms
code-multilang         in=      499 B  out=     6180 B  time=  17 ms
Join sample 1: 'alpha beta'
Join sample 2: 'first line second line third line'
Demo preview-search and code-copy features verified (plugin assets + C core output)
DEMO OUT DIR: /tmp/geany-markdown-demo-ZQyDSX
DEMO SUMMARY: files_rendered=13 fail=0 corpus_files=8 features=11
DEMO RESULT: PASS
```

## 5. Commit history

Round 5 work is committed on top of the previous four grouped commits; view with:
```bash
git log --oneline -7
git status
```
Working tree is clean after committing (`.gitignore` ignores `/bin/`, `/build/`, `/locale/`, `*.tar.gz` and gcov artifacts). Prior four grouped commits (`2fc12a8`, `eae37ca`, `d0bb4c7`, `cf6b970`) were each verified via `git archive` clean extraction running `make lint` and `make test` (`pass=396`, `pass=431`, `pass=465`, `pass=490` respectively, all `fail=0`).
