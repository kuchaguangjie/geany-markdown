# Verification Report (P19-P31, version 0.4.3)

This document records the verification method, commands and **real captured outputs** for P19-P31, the before/after `make test` pass counts and line coverage numbers, and the commit grouping history. All files in this report and the repository documentation (apart from `README.zh-CN.md`) are in English.

## 1. Environment and verification methodology

- Sandbox environment: Linux x86_64, `gcc` 11.4, `git` 2.34, `gcov` 11.4, `gettext` (`msgfmt`, `xgettext`, `msgcmp`), `python3`, `xclip` binary present, **without** `gtk+-3.0` / `webkit2gtk-4.1` / `geany` development packages and without a display server.
- Consequently:
  - `core/` and `cli/` run natively (`make`, `make lint`, `make test`, `make bench`, `make demo`, `make dist`, `make verify`, `make coverage`, ASan/UBSan runs).
  - Plugin source files compile with `-Wall -Wextra -Wpedantic -Werror` using minimal GTK3/WebKit2GTK-4.1/Geany stub headers in `/tmp/md-stubs` (outside the repository, **not** committed or shipped) combined with **real system GLib/GObject/GKeyFile**. All `plugin/*.c` were also compiled and linked into a shared object `.so` with stubs to verify linking.
  - Plugin runtime behavior was exercised on real GLib main loops, GObject properties/signals, keyfiles, and stub WebKit/Scintilla objects by compiling the **unmodified `plugin/*.c` sources** with that harness (`RUNTIME SUMMARY: passes=130 fails=0 crit_count=0` under ASan/UBSan, with zero unexpected GLib CRITICAL/WARNING).
  - CI (`.github/workflows/ci.yml`) builds and tests with real GTK3/WebKitGTK 4.1/Geany development packages on `ubuntu-latest` (`make lint && make test && make plugin`).
  - Desktop `xclip` manual commands for the user are documented in `README.md` ("Manual shortcut verification on a desktop session") and below.

## 2. Before/after metrics

### 2.1 `make test` pass counts

- Before (baseline commit `540ebe4`, 0.4.2): **`pass=384 fail=0`**
- After (0.4.3, Commit 4): **`pass=490 fail=0`** (`fail=0`, pass count +106, well above the baseline; no old case deleted and no assertion weakened — assertions updated only where P11/P21/P19 behavior changes were explicitly specified).

Baseline real output tail:

```
pass=384 fail=0
```

After real output tail:

```
gcc -Icore -Ivendor/md4c -Iplugin -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror core/markdown_render.c cli/md2html.c
GTK/WebKit/Geany dev packages not found: skipping plugin lint (core/cli lint passed)
pass=490 fail=0
```

### 2.2 Line coverage (`gcov` on `core/markdown_render.c`)

Method: `tests/coverage-core.sh` compiles `core/markdown_render.c` (and CLI) with `--coverage -O0`, runs a C driver plus an identical CLI flag/stdin corpus (`CASES_DIR` pinned to the new tree's `tests/cases` for both measurements so both versions see the exact same input files). Both measurements use the same script and the same input corpus.

Commands run:

```bash
CASES_DIR="$PWD/tests/cases" bash tests/coverage-core.sh /tmp/base-r4
CASES_DIR="$PWD/tests/cases" bash tests/coverage-core.sh "$PWD"
```

Real before output tail:

```
Lines executed:82.35% of 884
CORE_LINE_COVERAGE=82.35% of 884 lines
```

Real after output tail:

```
Lines executed:84.47% of 1320
CORE_LINE_COVERAGE=84.47% of 1320 lines
```

| Metric | Before (0.4.2) | After (0.4.3) | Change |
|--------|----------------|---------------|--------|
| `make test` pass count | 384 (`fail=0`) | 490 (`fail=0`) | +106 (not decreased) |
| Core line coverage (`core/markdown_render.c`) | **82.35%** of 884 lines | **84.47%** of 1320 lines | +2.12 percentage points (**not decreased**) |
| Plugin runtime harness assertions | 38 (Round 1 harness baseline concept) | **130** (`fails=0`, `crit_count=0`) | Increased coverage of P19-P29 paths |

## 3. Commit grouping and pre-commit checks

Repository was initialized with git (`.gitignore` excludes `/bin/`, `/build/`, `/locale/`, `*.tar.gz`, coverage files). Commits in order (view exact hashes with `git log --oneline -5`):

1. Baseline commit: `Baseline 0.4.2 before P19-P30` (hash `540ebe4`) — committed only after `make lint` and `make test` passed (`pass=384 fail=0`).
2. Group 1 commit: `P19: Move preview shortcuts to configurable Ctrl+Shift Geany keybindings` (hash `2fc12a8`) — pre-commit `make lint` (0 warnings) and `make test` passed with `pass=396 fail=0`.
3. Group 2 commit: `P20-P23: Menu order, three-state theme, preview search and code Copy buttons` (hash `eae37ca`) — pre-commit `make lint` (0 warnings) and `make test` passed with `pass=431 fail=0`.
4. Group 3 commit: `P24-P27: Task writeback, TOC active highlight, custom CSS and GFM polish` (hash `d0bb4c7`) — pre-commit `make lint` (0 warnings) and `make test` passed with `pass=465 fail=0`.
5. Group 4 commit: `P28-P30: Render cache, benchmarks, Tools menu and release/verification tooling` (final `HEAD` — includes P28, P29, P30 and P31 tooling/tests/docs) — pre-commit `make lint` (0 warnings) and `make test` passed with `pass=490 fail=0` immediately before `git commit`.

Each commit contains all changes belonging to its group (code, goldens, gettext `po/zh_CN.po` + `po/geany-markdown.pot` kept in sync with `_()` so `msgcmp` passes at every commit, and `tests/run-tests.sh` checks passing at that commit). Working tree is clean after the fourth commit (`git status` empty except ignored build outputs).

## 4. Per-item verification (P19-P31)

Notes on evidence blocks:
- Blocks labeled `repo test` come from `make test` (`tests/run-tests.sh` / `tests/verify-behavior.sh` / `tests/test-core-extra.c`, all committed in this repository).
- Blocks labeled `GLib runtime harness` come from compiling unmodified `plugin/*.c` against `/tmp/md-stubs` GTK/WebKit stub headers + real GLib, run with ASan/UBSan.

### P19 Preview shortcuts changed to configurable Ctrl+Shift keybindings

Requirements verified: all preview shortcuts on `Ctrl+Shift` combos, registered with `keybindings_register_plugin` and visible in Geany Keybindings under `Markdown Preview: ...` labels, user-rebindable, old non-Shift bindings removed, editor `Ctrl+C` unaffected.

Commands:
- `grep -n 'keybindings_register_plugin' plugin/plugin.c`
- `make test` (P19 source checks) and `bash tests/verify-behavior.sh`
- GLib runtime harness invoking registered `GeanyKeyBinding.cb` callbacks and `markdown_viewer_handle_key`

Real outputs:
- `make test` passes P19 checks (`pass=490 fail=0`).
- GLib runtime harness lines:

```
PASS: P19: legacy non-Shift Ctrl+C is no longer handled by preview
PASS: P19: at least 6 Geany plugin keybindings registered
PASS: P19: all 6 named preview keybindings registered
PASS: P19: all 6 preview keybindings default to Ctrl+Shift combos
PASS: P19: all 6 keybinding labels start with 'Markdown Preview:'
PASS: P19: Copy keybinding callback copies preview selection to clipboard
PASS: P19: clipboard holds text after default copy keybinding
PASS: P19: Select All keybinding callback runs SELECT_ALL
PASS: P19: Zoom in keybinding increases zoom
PASS: P19: Zoom out keybinding decreases zoom
PASS: P19: Reset zoom keybinding restores 1.0
PASS: P19: Search keybinding opens preview search via JS hook
```

Keybinding registration code facts (in `plugin/plugin.c`):
- `KB_PREVIEW_COPY` `GDK_KEY_c` + `GDK_CONTROL_MASK | GDK_SHIFT_MASK`
- `KB_PREVIEW_SELECT_ALL` `GDK_KEY_a` + `GDK_CONTROL_MASK | GDK_SHIFT_MASK`
- `KB_PREVIEW_ZOOM_IN` `GDK_KEY_plus` + `GDK_CONTROL_MASK | GDK_SHIFT_MASK`
- `KB_PREVIEW_ZOOM_OUT` `GDK_KEY_minus` + `GDK_CONTROL_MASK | GDK_SHIFT_MASK`
- `KB_PREVIEW_ZOOM_RESET` `GDK_KEY_0` + `GDK_CONTROL_MASK | GDK_SHIFT_MASK`
- `KB_PREVIEW_SEARCH` `GDK_KEY_f` + `GDK_CONTROL_MASK | GDK_SHIFT_MASK`
- Menu commands `KB_PREVIEW_MENU_REFRESH` and `KB_PREVIEW_MENU_TOGGLE_POS` with default key `0` (unassigned, user-bindable).

Desktop manual verification (`xclip`):
1. Install and restart Geany, press `Ctrl+Shift+C` after selecting preview text → `xclip -o -selection clipboard` returns the selected text.
2. Press `Ctrl+Shift+A` then `Ctrl+Shift+C` → `xclip -o -selection clipboard` returns the whole preview text.
3. Editor `Ctrl+C` copies editor selection normally; Geany `Edit -> Preferences -> Keybindings` shows `Markdown Preview: ...` entries.

### P20 Context menu order

Command: `grep -n '_("Copy")\|_("Copy as Plain Text")\|_("Select All")' plugin/viewer.c` and runtime context-menu popup inspection.

Real `grep -n` output (in exact source order):
```
391:  self->priv->ctx_copy_item = gtk_menu_item_new_with_label(_("Copy"));
392:  self->priv->ctx_copy_plain_item = gtk_menu_item_new_with_label(_("Copy as Plain Text"));
393:  self->priv->ctx_select_all_item = gtk_menu_item_new_with_label(_("Select All"));
```
Real test lines:
- `repo test` `pass=490 fail=0` includes `p20` order checks and gray-out checks.
- GLib runtime harness:
```
PASS: P20: context menu order is Copy, Copy as Plain Text, Select All
```
Copy and Copy as Plain Text are set insensitive (`has_sel` false) when there is no selection (verified in runtime tests inherited from P7/P20).

### P21 Theme three-state light / dark / auto

CLI commands:
```bash
./bin/md2html --standalone --theme light tests/cases/01-headings.md | grep 'body {' | head -1
./bin/md2html --standalone --theme dark tests/cases/01-headings.md | grep 'body {' | head -1
./bin/md2html --standalone --theme auto tests/cases/01-headings.md | grep 'body {' | head -1
```
Real output:
```
body { font-family: sans-serif; font-size: 11pt; background-color: #ffffff; color: #000000; line-height: 1.6; }
body { font-family: sans-serif; font-size: 11pt; background-color: #0d1117; color: #e6edf3; line-height: 1.6; }
body { font-family: sans-serif; font-size: 11pt; background-color: #ffffff; color: #000000; line-height: 1.6; }
```
Plugin runtime harness lines:
```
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
Also verified: missing `theme` defaults to `auto` (`theme=auto` in `DEFAULT_CONF`), dropdown labels `Light`/`Dark`/`Follow editor` map to indices 0/1/2 (`light`/`dark`/`auto`), `[view] bg_color` `#111111` never overrides explicit `light` background (`#ffffff` + `!important` rule).

### P22 Preview search

Commands: `grep -n 'md-searchbar\|mdPreviewSearchOpen\|md-search-nomatch' plugin/viewer.c` and runtime inspection of `markdown_viewer_get_html`.

Real runtime harness output:
```
PASS: P22: preview contains top search bar JS/CSS
PASS: P22: exported HTML stays clean of preview search UI
```
Injected JS implements: `input` event immediate search and `<mark class="md-search-hit">` wrapping, `Enter` next (`nextHit`), `Shift+Enter` previous (`e.shiftKey` -> `prevHit`), `Escape` (`Esc` alias) -> `window.mdPreviewSearchClose()` clearing marks and padding, `.md-search-nomatch` red visual cue and `0 / 0` count on zero matches, `e.stopPropagation()` so editor find never triggers. Opened via `Ctrl+Shift+F` keybinding (`window.mdPreviewSearchOpen()` JS call).

### P23 Code block Copy buttons

Commands: CLI checks in `make test` (golden `24-code-copy-btn` plus `p23-*` checks on labeled and unlabeled blocks) and native `mdBridge` message test.

Real runtime harness output:
```
PASS: P23: mdBridge copy message writes exact unescaped plain code text to system clipboard
```
Confirmed structure: every `<pre>` block (labeled or unlabeled) has `<button type="button" class="code-copy-btn">Copy</button>` outside `<pre>` inside `.code-block`; `.code-copy-btn` CSS colors differ between light and dark themes; script uses `mdBridge` in preview (`gtk_clipboard_set_text`) and browser clipboard fallback in exported HTML.

### P24 Task list checkbox writeback

Real runtime harness lines (bridge messages posted through real `WebKitUserContentManager` signal into unmodified `viewer.c` bridge handler, stub Scintilla implementing real target/undo messages on editor text buffer):
```
PASS: P24: clicking first task checkbox toggles source '- [ ]' to '- [x]' on matching line
PASS: P24: preview refreshes immediately after task toggle
PASS: P24: task toggle wrapped in Scintilla undo action
PASS: P24: Scintilla undo restores checkbox state (undoable in editor)
PASS: P24: task ordinal indexing skips non-task lines correctly
PASS: P24: out-of-range task index ignored safely without modifying file
PASS: P24: missing current document ignored safely
```
Also `make test` checks source invariants (`SCI_BEGINUNDOACTION`, `SCI_ENDUNDOACTION`, `SCI_REPLACETARGET`, `SCI_POSITIONFROMLINE`, JS `removeAttribute('disabled')`). CLI output has no bridge scripts (static goldens unchanged for `08-tasklist.html`).

### P25 Current section highlight

Real runtime harness output:
```
PASS: P25: preview contains TOC active-section highlight CSS/JS
PASS: P25: export free of scroll-spy script
```
Preview JS listens to `window` `'scroll'` (rAF-throttled), computes current heading from `getBoundingClientRect().top <= 110`, marks matching `nav.toc` link with `.md-toc-active` (`font-weight: bold; text-decoration: underline; background: rgba(88,166,255,0.25)`). TOC clicks route through P14 `#anchor` in-page policy (JS `scrollIntoView` + `webkit_policy_decision_ignore`, verified in P14 runtime checks).

### P26 Custom CSS (plugin side)

Real runtime harness lines:
```
PASS: P26: custom CSS applied to live preview
PASS: P26: custom CSS included in exported HTML
PASS: P26: export with custom CSS byte-identical to md2html --css
PASS: P26: preferences Custom CSS chooser populated from config
PASS: P26: Clear button + OK clears custom_css config
PASS: P26: unreadable custom CSS emits warning
PASS: P26: preview continues rendering despite unreadable custom CSS
```
Also `make test` verifies `custom_css` in `[render]` (`custom-css` property), `gtk_file_chooser_unselect_all` Clear button, `g_warning` + continuing message in `load_user_css`, and CLI `--css` unchanged (`css-extra` and `p26-cli-css-intact` pass).

### P27 GFM details (table alignment + footnotes)

Commands: `bin/md2html tests/cases/25-table-align.md` and golden `26-footnote-bidir`, plus Python bidirectional/uniqueness checker in `make test` and `tests/test-core-extra.c` C checks.

Real golden snippets (from `tests/cases/25-table-align.html` and `26-footnote-bidir.html`):
```html
<th align="left" style="text-align: left">Left</th>
<th align="center" style="text-align: center">Center</th>
<th align="right" style="text-align: right">Right</th>
<th>Plain</th>
```
Footnote collision case (`# fn-1` heading with footnote `[^1]`): heading stays `<h1 id="fn-1">`, footnote `<li>` becomes `<li id="fn-1-2">`, references use `href="#fn-1-2"` with unique `id="fnref-1-1"`, `id="fnref-1-2"` and back links `href="#fnref-1-1"`, `href="#fnref-1-2"`; `uniq -d` on `id="..."` values is empty. Table alignment convention is documented in `README.md` ("Rendering and GFM Conventions").

### P28 Performance and cache benchmark

Command: `make bench` (and `tests/test-core-extra` run in `make test`).

Real output:
```
Generated input: 1140893 bytes (~1 MiB), headings=2000
Cold render ms for 1MB/2000 headings (3 runs): 62, 79, 79 (min=62 ms, max=79 ms)
Repeated-title 1MB (slug dedup stress) cold render ms: 73
--out mode render ms: 72 (output size 1297150 bytes)
CORE UNIT ASSERTIONS PASSED: 25
CACHE TIMING: first_ms=58.475 cached_ms=0.162 hits=1 misses=1
CACHE TIMING CHECK: PASS (cached faster than cold)
BENCH SUMMARY: size_bytes=1140893 headings=2000 limit_ms=1500 cache_verified=1 result=PASS
BENCH RESULT: PASS
```
All runs well under 1500 ms; cached render ~0.16 ms vs ~58 ms cold, cache hits/misses and invalidation verified by unit tests. `make test` also runs `tests/test-core-extra.c` (25 assertions).

### P29 Plugin Tools menu items

Real runtime harness lines:
```
PASS: P29: Refresh and Toggle Position items added to Tools menu
PASS: P29: Refresh menu item immediately refreshes preview
PASS: P29: Toggle Position switches view-pos and moves preview tab
PASS: P29: toggled position persisted in markdown.conf [view] position
PASS: P29: Preferences Position radio matches toggled position
PASS: P29: second toggle restores original position
```
Both menu items appear in Geany Tools menu, trigger immediate refresh / position toggle, persist to `markdown.conf` `[view] position`, keep Preferences Position radio consistent, and have bindable Geany keybindings registered (default unbound `0`).

### P30 Documentation / CI / Release

- `README.md` (English) contains Feature Overview table, Keyboard Shortcuts table, full configuration table (all `[render]`/`[view]`/`[general]` keys including `custom_css` and `theme` three-state), Themes section, Custom CSS section, Troubleshooting.
- `docs/ARCHITECTURE.md` synchronized for all P19-P31 internals and tooling.
- `CHANGELOG.md` has English `## 0.4.3` entry; `plugin/config.h`, `plugin.c` metadata report `0.4.3`.
- `.github/workflows/ci.yml` `plugin-with-gtk` job installs `libgtk-3-dev libwebkit2gtk-4.1-dev libgeany-dev gettext` and runs `make lint && make test && make plugin`.

`make dist` real output:

```
DIST PACKAGE: /tmp/gm-dist-final/geany-markdown-0.4.3.tar.gz
DIST SIZE: 226690 bytes
DIST CHECK: PASS (excludes bin/build/.git, all required sources present)
```

### P31 Engineering verification targets

- `make verify` runs two independent from-scratch temporary copies (`tar` copy excluding `bin`/`build`/`.git`/`locale`) and executes lint, build, `make test`, `tests/verify-behavior.sh` (deterministic assertions), `make bench`, `make demo`, `make dist` plus extraction and clean build from extracted tarball, and `make translations` in each run. It compares the two deterministic summary strings and exits 0 only if identical (exit non-zero on any failure). Full real output below.
- `docs/VERIFICATION.md` is this file.
- `make demo` uses samples covering empty, large, many-headings, table alignment, task lists, footnotes and multilingual/multi-language code blocks (full output below).
- Four grouped commits (`P19`, `P20-P23`, `P24-P27`, `P28-P30`) each passed `make lint` and `make test` before committing (see Section 3).
- Old test cases retained and assertions not weakened (`pass` grew from 384 to 490, core coverage from 82.35% to 84.47%).

## 5. Full required command outputs (verbatim)

### `make lint`
```
gcc -Icore -Ivendor/md4c -Iplugin -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror core/markdown_render.c cli/md2html.c
GTK/WebKit/Geany dev packages not found: skipping plugin lint (core/cli lint passed)
```
Additional strict plugin lint with stub headers (same flags `-Wall -Wextra -Wpedantic -Werror` on all 4 `plugin/*.c`):
```
0 warnings across all 4 plugin files (command exited 0)
```

### `make test` (tail)
```
gcc -Icore -Ivendor/md4c -Iplugin -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror core/markdown_render.c cli/md2html.c
GTK/WebKit/Geany dev packages not found: skipping plugin lint (core/cli lint passed)
pass=490 fail=0
```

### `make verify` (full output of a real run)
```
==================== VERIFY RUN 1 ====================
[run 1] lint and make: OK
[run 1] make test: pass=490 fail=0
[run 1] BEHAVIOR SUMMARY: shell_pass=39 core_unit_pass=25 fail=0
Cold render ms for 1MB/2000 headings (3 runs): 58, 57, 57 (min=57 ms, max=58 ms)
Repeated-title 1MB (slug dedup stress) cold render ms: 59
BENCH SUMMARY: size_bytes=1140893 headings=2000 limit_ms=1500 cache_verified=1 result=PASS
BENCH RESULT: PASS
empty                  in=        0 B  out=     1547 B  time=   1 ms
large                  in=   868893 B  out=  1381833 B  time=  69 ms
many-headings          in=    33893 B  out=   133747 B  time=   5 ms
tables                 in=      274 B  out=     2232 B  time=   1 ms
tasks                  in=      119 B  out=     2002 B  time=   1 ms
footnotes              in=      143 B  out=     2123 B  time=   1 ms
code-multilang         in=      499 B  out=     5030 B  time=   2 ms
DEMO SUMMARY: files_rendered=10 fail=0 corpus_files=7
DEMO RESULT: PASS
DIST PACKAGE: /tmp/tmp.2o8pgxkKns/dist1/geany-markdown-0.4.3.tar.gz
DIST SIZE: 226690 bytes
DIST CHECK: PASS (excludes bin/build/.git, all required sources present)
[run 1] dist tarball builds standalone from scratch (md2html 0.4.3): PASS
==================== VERIFY RUN 2 ====================
[run 2] lint and make: OK
[run 2] make test: pass=490 fail=0
[run 2] BEHAVIOR SUMMARY: shell_pass=39 core_unit_pass=25 fail=0
Cold render ms for 1MB/2000 headings (3 runs): 60, 59, 59 (min=59 ms, max=60 ms)
Repeated-title 1MB (slug dedup stress) cold render ms: 70
BENCH SUMMARY: size_bytes=1140893 headings=2000 limit_ms=1500 cache_verified=1 result=PASS
BENCH RESULT: PASS
empty                  in=        0 B  out=     1547 B  time=   1 ms
large                  in=   868893 B  out=  1381833 B  time=  67 ms
many-headings          in=    33893 B  out=   133747 B  time=   6 ms
tables                 in=      274 B  out=     2232 B  time=   2 ms
tasks                  in=      119 B  out=     2002 B  time=   1 ms
footnotes              in=      143 B  out=     2123 B  time=   2 ms
code-multilang         in=      499 B  out=     5030 B  time=   2 ms
DEMO SUMMARY: files_rendered=10 fail=0 corpus_files=7
DEMO RESULT: PASS
DIST PACKAGE: /tmp/tmp.2o8pgxkKns/dist2/geany-markdown-0.4.3.tar.gz
DIST SIZE: 226692 bytes
DIST CHECK: PASS (excludes bin/build/.git, all required sources present)
[run 2] dist tarball builds standalone from scratch (md2html 0.4.3): PASS
VERIFY RUN 1 SUMMARY: make_test_pass=490 make_test_fail=0 lint=PASS behavior_shell=39 behavior_core_unit=25 bench=PASS demo_files=10 dist_build=PASS i18n=PASS
VERIFY RUN 2 SUMMARY: make_test_pass=490 make_test_fail=0 lint=PASS behavior_shell=39 behavior_core_unit=25 bench=PASS demo_files=10 dist_build=PASS i18n=PASS
VERIFY CONSISTENCY: identical summaries across two runs
VERIFY RESULT: PASS
```

### `make bench` (full output)
```
Generated input: 1140893 bytes (~1 MiB), headings=2000
Cold render ms for 1MB/2000 headings (3 runs): 62, 79, 79 (min=62 ms, max=79 ms)
Repeated-title 1MB (slug dedup stress) cold render ms: 73
--out mode render ms: 72 (output size 1297150 bytes)
CORE UNIT ASSERTIONS PASSED: 25
CACHE TIMING: first_ms=58.475 cached_ms=0.162 hits=1 misses=1
CACHE TIMING CHECK: PASS (cached faster than cold)
BENCH SUMMARY: size_bytes=1140893 headings=2000 limit_ms=1500 cache_verified=1 result=PASS
BENCH RESULT: PASS
```

### `make demo` (full output; `DEMO_OUT_DIR=/tmp/gm-demo-final` set to use a fixed temp path)
```
Rendering sample corpus to /tmp/gm-demo-final/html ...
empty                  in=        0 B  out=     1547 B  time=   7 ms
large                  in=   868893 B  out=  1381833 B  time= 106 ms
many-headings          in=    33893 B  out=   133747 B  time=  28 ms
tables                 in=      274 B  out=     2232 B  time=  27 ms
tasks                  in=      119 B  out=     2002 B  time=  29 ms
footnotes              in=      143 B  out=     2123 B  time=  18 ms
code-multilang         in=      499 B  out=     5030 B  time=  23 ms
DEMO OUT DIR: /tmp/gm-demo-final
DEMO SUMMARY: files_rendered=10 fail=0 corpus_files=7
DEMO RESULT: PASS
```

## 6. Deliverable summary for this round

All P1-P18 behavior is preserved; P19-P31 are implemented and verified. For desktop confirmation with real GTK/WebKitGTK/Geany binaries, run:

```bash
./install.sh --prefix ~/.local
# Fully quit Geany (File -> Quit, pgrep geany empty), then start Geany.
# Select preview text, press Ctrl+Shift+C, then:
xclip -o -selection clipboard
```
