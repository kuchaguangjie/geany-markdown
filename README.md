# geany-markdown

A standalone-buildable Geany Markdown preview plugin (derived from the `markdown` plugin in geany-plugins 2.0). The rendering core is decoupled from GTK/Geany (pure libc) and ships with a headless CLI renderer `md2html`.

- Current version: **0.4.3**
- Chinese guide (the only Chinese document in this repository): [README.zh-CN.md](README.zh-CN.md)

## Feature Overview

| Area | Features |
|------|----------|
| Markdown dialect | CommonMark via vendored md4c; GFM tables (column alignment), task lists, strikethrough, permissive autolinks, footnotes with bidirectional links; `--no-gfm` switch |
| Rendering | Heading slugs with Unicode/punctuation/emoji boundaries and global `-2/-3` dedup, TOC (configurable on/off and depth 1–6, default depth 2), YAML front matter (`title`, `toc`) |
| Code blocks | Token highlighting (`.tok-kw`/`.tok-str`/`.tok-com` only) for 24+ language tags, language label badge, per-block Copy button (even without language tag) |
| Themes | `light` / `dark` / `auto` (default `auto`: follows editor background color); template/view colors never override `light`/`dark` |
| Preview interaction | Preview keybindings via Geany Keybindings (`Ctrl+Shift+...` defaults), context menu (`Copy`, `Copy as Plain Text`, `Select All`), top search bar, clickable task checkboxes writing back to source with undo, current-section TOC highlight, link policy (`#anchor` in-page, `http(s)` external browser, relative ignored) |
| Zoom & scroll | `Ctrl+Shift` zoom in/out/reset (range 0.5–3.0, persisted `[render] zoom`), editor-to-preview proportional scroll sync (`scroll_sync`) |
| Customization & export | User custom CSS file overlay (`custom_css`), font/color/template preferences, `Export Markdown as HTML...` consistent with `md2html --standalone` (+ `--css` and TOC options) |
| Tools menu | `Export Markdown as HTML...`, `Refresh Markdown Preview`, `Toggle Preview Position (Sidebar / Message Window)` — all bindable in Geany Keybindings |
| Performance & tooling | Core LRU render cache, O(1) slug dedup, `make lint`, `make test`, `make bench`, `make demo`, `make dist`, `make verify`, `make coverage`, gettext i18n |

## Directory Layout

```
core/          Rendering core (pure libc): md_render_html_ex, md_render_document_ex, render cache
cli/           md2html command-line renderer
plugin/        Geany plugin sources (plugin.c, viewer.c, conf.c, markdown-gtk-compat.c)
vendor/md4c/   md4c parser (MIT license, unmodified)
po/            gettext catalogs (POTFILES.in, geany-markdown.pot, zh_CN.po)
tests/         Golden cases + run-tests.sh, bench.sh, demo.sh, verify.sh, make-dist.sh, coverage-core.sh
docs/          ARCHITECTURE.md, VERIFICATION.md
.github/       GitHub Actions CI workflow
Makefile       all / test / lint / plugin / translations / install / uninstall / bench / demo / dist / verify / coverage / clean
install.sh     Installer script (backs up and updates geany.conf and session.conf)
LICENSE        GPL-2.0 license (kept from upstream geany-plugins markdown plugin)
```

## Build, Lint, Test and Tooling Targets

- `make`, `make lint`, `make test` need only a C compiler and `make` (plus `gettext` for `msgfmt` checks and `gcov` for coverage). `core/` links only libc.
- `make plugin` / `make install` need pkg-config entries for `gtk+-3.0`, `webkit2gtk-4.1`, and `geany`.

| Target | What it does |
|--------|--------------|
| `make` / `make all` | Builds `bin/md2html` |
| `make lint` | Runs `gcc -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror` on `core/` and `cli/`, and also on `plugin/*.c` when GTK3/WebKitGTK 4.1/Geany dev packages are present |
| `make test` | Runs `make lint` first, then `tests/run-tests.sh` (goldens, CLI flags, packaging, gettext, and P1–P30 invariants) |
| `make plugin` | Builds `build/markdown.so` |
| `make translations` | Compiles `po/*.po` with `msgfmt` into `locale/<lang>/LC_MESSAGES/geany-markdown.mo` |
| `make bench` | Generates ~1 MB / 2000-heading documents (unique and duplicate titles), times cold render (< 1.5 s asserted) and verifies cache behavior/speedup |
| `make demo` | Renders sample corpus (empty, ~1 MB large, 2000 headings, aligned tables, task lists, footnotes, polyglot code) to a temp dir and prints summary |
| `make dist` | Builds `geany-markdown-0.4.3.tar.gz` source package excluding `bin/`, `build/`, `.git` (verifies archive contents; `DIST_DIR=...` overrides output dir) |
| `make verify` | Runs full acceptance twice from scratch in separate temp dirs (lint, build, test, P19–P30 behavior checks, bench, demo, dist tarball build) and asserts identical deterministic summaries |
| `make coverage` | Compiles core with `--coverage` and prints gcov line coverage of `core/markdown_render.c` |

## Installation

### Option 1: `install.sh` (recommended)

`install.sh` builds the plugin, creates timestamped backups, installs `markdown.so` (and `.mo` translations when `msgfmt` is available), and **updates both `geany.conf` and `session.conf`** so Geany's exit-time session save cannot overwrite settings.

```bash
# User-local install (default --prefix is ~/.local)
./install.sh --prefix ~/.local

# System-wide install
sudo ./install.sh --prefix /usr/local

# Custom Geany config directory (default: $GEANY_CONFIG_DIR, $XDG_CONFIG_HOME/geany, or ~/.config/geany)
./install.sh --prefix ~/.local --config-dir ~/.config/geany
```

It writes `load_plugins=true`, `custom_plugin_path=<prefix>/lib/geany/plugins` and `active_plugins` (preserving existing plugins, adding `markdown.so` once) into `[plugins]` of **both** `geany.conf` and `session.conf`, and backs up existing files to `<file>.bak.YYYYmmddHHMMSS`.

### Option 2: Makefile `install` (user or system directory)

```bash
make install PREFIX=~/.local                 # ~/.local/lib/geany/plugins/markdown.so
sudo make install PREFIX=/usr/local          # /usr/local/lib/geany/plugins/markdown.so
sudo make install PREFIX=/usr                # /usr/lib/geany/plugins/markdown.so
```

`make install` copies `markdown.so` and prints the lines to add to `[plugins]` in **both `geany.conf` and `session.conf`** (supports `DESTDIR`):

```ini
[plugins]
load_plugins=true
custom_plugin_path=/home/you/.local/lib/geany/plugins
active_plugins=markdown.so
```

Append `markdown.so` with a semicolon if `active_plugins` already lists other plugins (for example `foo.so;markdown.so`).

### Uninstall

```bash
./install.sh --uninstall --prefix ~/.local          # deletes .so and cleans active_plugins in both files
sudo ./install.sh --uninstall --prefix /usr/local
make uninstall PREFIX=~/.local                      # only deletes the .so file
```

`custom_plugin_path` is kept on uninstall because the directory may host other custom plugins. Timestamped `.bak.*` backups remain next to originals.

### How to verify the plugin loaded

1. **Fully quit Geany** (`File -> Quit`, verify `pgrep geany` is empty) and start it again.
2. Open `Tools -> Plugin Manager` and confirm **Markdown** is enabled (`load_plugins=true`).
3. Confirm the **`Markdown Preview`** tab appears in the sidebar (or bottom message window if Position is Message Window).
4. Open a Markdown filetype document; preview updates live.

## Keyboard Shortcuts

Preview shortcuts are registered as **Geany plugin keybindings**, so they are processed before Geany's main-window plain-Ctrl accelerators and can be rebound by the user in **Edit → Preferences → Keybindings** (entries prefixed with `Markdown Preview:`). All legacy non-Shift preview shortcuts have been **removed**.

| Action | Default shortcut | Geany keybinding name / label | Scope |
|--------|------------------|-------------------------------|-------|
| Copy selected preview text | `Ctrl+Shift+C` | `markdown_preview_copy` — `Markdown Preview: Copy selection` | Preview copy action (works via keybinding even when inner widget holds focus) |
| Select all preview text | `Ctrl+Shift+A` | `markdown_preview_select_all` — `Markdown Preview: Select all` | Preview select-all action |
| Zoom preview in (+0.1) | `Ctrl+Shift++` (`Ctrl+Shift` with `+`/`=`) | `markdown_preview_zoom_in` — `Markdown Preview: Zoom in` | Preview zoom, range 0.5–3.0 |
| Zoom preview out (-0.1) | `Ctrl+Shift+-` | `markdown_preview_zoom_out` — `Markdown Preview: Zoom out` | Preview zoom, range 0.5–3.0 |
| Reset zoom to 1:1 (`1.0`) | `Ctrl+Shift+0` | `markdown_preview_zoom_reset` — `Markdown Preview: Reset zoom to 1:1` | Preview zoom reset |
| Open preview search bar | `Ctrl+Shift+F` | `markdown_preview_search` — `Markdown Preview: Search preview` | Opens in-preview top search bar |
| Refresh preview (Tools menu) | Unassigned by default (user-bindable) | `markdown_preview_menu_refresh` — `Markdown Preview: Refresh preview` | Refreshes preview immediately |
| Toggle preview position (Tools menu) | Unassigned by default (user-bindable) | `markdown_preview_menu_toggle_pos` — `Markdown Preview: Toggle position` | Switches Sidebar ↔ Message Window and saves config |

Editor shortcuts (`Ctrl+C`, `Ctrl+A`, `Ctrl+0`, `Ctrl+-`, `Ctrl+F`, etc.) are unchanged and belong entirely to Geany/the editor.

**Inside the preview search bar**: `Enter` jumps to next match, `Shift+Enter` jumps to previous match, `Esc` closes the bar and removes all search highlights. These keys stop propagation inside the search input so they never trigger editor actions.

### Manual shortcut verification on a desktop session

1. Install with `./install.sh --prefix ~/.local` and fully quit and restart Geany.
2. In Geany `Edit -> Preferences -> Keybindings`, find the `Markdown Preview: ...` entries and optionally customize keys.
3. Drag-select text in preview, press `Ctrl+Shift+C` (or your rebound copy key), then in a terminal run `xclip -o -selection clipboard` — it outputs the selected text.
4. Press `Ctrl+Shift+A` then `Ctrl+Shift+C` — `xclip -o -selection clipboard` outputs the whole preview text.
5. In the editor press `Ctrl+C` — editor copy still works normally.

## Plugin Tools Menu and Context Menu

- Tools menu items:
  - `Export Markdown as HTML...` — exports full standalone HTML using core `md_render_document_ex`, same theme/GFM/TOC options and custom CSS, default filename `<source stem>.html` (`<basename>.html`).
  - `Refresh Markdown Preview` — immediately re-reads the current editor buffer and renders synchronously (bypasses pending idle debounce).
  - `Toggle Preview Position (Sidebar / Message Window)` — flips `view-pos` between Sidebar and Message Window, updates config, emits `notify::view-pos` to move the tab immediately, and saves `markdown.conf` so Preferences shows the matching Position on next open.
- Preview context menu order is **`Copy`**, **`Copy as Plain Text`**, **`Select All`**. `Copy` and `Copy as Plain Text` are grayed out when there is no selection; `Select All` stays enabled.

## Themes (`light` / `dark` / `auto`)

- `[render] theme` accepts `light`, `dark`, or `auto`. **Default is `auto`** (new configs and missing-key fallbacks; explicit values in existing configs still apply).
- Preferences Theme dropdown has three options: **`Light`** (index 0 → `light`), **`Dark`** (index 1 → `dark`), **`Follow editor`** (index 2 → `auto`).
- `light` and `dark` **completely determine preview background and text colors**: theme CSS plus an enforced `html, body { background-color: ... !important; color: ... !important; }` rule is injected, and `@@bg_color@@` / `@@fg_color@@` placeholders are replaced with theme values (`#ffffff`/`#000000` for light, `#0d1117`/`#e6edf3` for dark), never `[view]` colors — so template or old `bg_color` settings cannot turn a light theme dark. Font family/size preferences still apply.
- `auto` reads the current editor background via Scintilla `SCI_STYLEGETBACK` (`STYLE_DEFAULT`) and computes luminance (symmetric red/blue weights to be robust to BGR/RGB packing); luminance `< 140` → dark theme, otherwise light theme (falls back to `[view] bg_color` if `sci` unavailable). The plugin re-checks on document switch (`document-activate`/`open`/`new`/`reload`) and in the throttled UI idle callback, reloading only when the resolved theme changes.
- CLI `md2html --theme` accepts `light`, `dark`, and `auto`. Because CLI has no editor, `--theme auto` resolves to `light` in `md2html` (`light` remains the CLI default when `--theme` is omitted). Plugin export uses the concrete theme resolved in the plugin.

## Custom CSS (`custom_css`)

- Config key: `[render]` `custom_css` (full path to a CSS file, default empty). Preferences row `Custom CSS` provides a file chooser plus a `Clear` button; clicking OK/Apply saves the path (or empty string after `Clear`).
- The CSS is layered **on top of theme CSS** in both the live preview and exported HTML.
- If the file cannot be read, the plugin logs a `g_warning` (`Could not read custom CSS file ...`) and **continues rendering** without that extra CSS (no crash).
- Export passes the CSS file contents as `extra_css` to `md_render_document_ex`, so with `custom_css=/path/x.css` export is byte-identical to `md2html --standalone ... --css /path/x.css` (with matching theme and TOC options). When `custom_css` is empty/unreadable, export passes `extra_css=NULL`.
- CLI `--css FILE` behavior is unchanged.

## `md2html` CLI Options

```
md2html [--standalone] [--template FILE] [--title TITLE] [--theme light|dark|auto]
        [--css FILE] [--toc | --no-toc] [--toc-depth N] [--no-gfm] [--allow-html]
        [--no-highlight] [--out FILE] [--watch] [--version] [--help] [FILE]
```

| Option | Description | Default |
|--------|-------------|---------|
| `FILE` | Input Markdown file (stdin when omitted; required with `--watch`) | stdin |
| `--standalone` | Wrap in template for full HTML document | fragment |
| `--template FILE` | Custom template file (`@@markdown@@`, `@@title@@`, `@@toc@@`, `@@css@@`, etc.) | built-in default |
| `--title TITLE` | Title (HTML-escaped, overrides front matter `title`) | front matter `title` or `Markdown Preview` |
| `--theme light\|dark\|auto` | Theme (`auto` maps to light in CLI) | `light` |
| `--css FILE` | Extra CSS appended after theme CSS (unchanged behavior) | none |
| `--toc` / `--no-toc` | Enable/disable TOC (`@@toc@@` and `[TOC]`); mutually override, last wins | off unless `[TOC]` or front matter `toc: true` |
| `--toc-depth N` | TOC depth `1`–`6`; deeper headings still get `id` | **`2`** |
| `--no-gfm` | CommonMark only | GFM on |
| `--allow-html` | Allow raw HTML passthrough | sanitize on |
| `--no-highlight` | Disable `.tok-*` spans (keeps labels, Copy buttons, `language-*` class) | highlight on |
| `--out FILE` | Write output to file (byte-identical to stdout mode) | stdout |
| `--watch` | Render immediately, then poll mtime every 500ms and re-render on change (uses core cache — touching mtime without content change is a cache hit) | off |
| `--version` / `-h` / `--help` | Version / English help | — |

Exit codes: `0` success, `1` I/O/render error, `2` invalid arguments.

## Rendering and GFM Conventions

- **GFM extensions**: tables, task lists, strikethrough, permissive URL/email/www autolinks, footnotes. `--no-gfm` reverts to CommonMark.
- **Table column alignment convention**: GFM separator cells map to both HTML `align` and inline CSS `style` on `<th>` and `<td>`:
  - `:---` / `:--` → left: `<th align="left" style="text-align: left">` (same for `<td>`)
  - `:---:` / `:-:` → center: `<th align="center" style="text-align: center">`
  - `---:` / `--:` → right: `<th align="right" style="text-align: right">`
  - `---` (no colons) → no `align`/`style` attribute (browser default alignment).
- **Footnotes**: Every footnote reference `<sup><a href="#li_id" id="fnref_id">` links to its footnote `<li id="li_id">`, and each footnote item includes one or more `<a href="#fnref_id" class="footnote-backref">` return links to its reference anchor(s). Repeated references get distinct `fnref` ids (`fnref-1-1`, `fnref-1-2`, ...). If a footnote `id` collides with a heading or other id (for example heading `# fn-1` with footnote `id="fn-1"`, or heading `# fnref-1-1`), the footnote id is renamed with `-2` suffixes and matching links updated so **all `id` values in the output are unique** and links remain bidirectional.
- **Heading slugs**: Lowercase ASCII, keep non-ASCII letters, collapse spaces/`-`/`_` to `-`; pure punctuation (incl. fullwidth) or pure emoji → `section`. Duplicates get `-2`, `-3` globally without colliding with literal `section-2`. Headings with existing `id` attributes are left unchanged. Slug set uses an open-addressing hash map with next-suffix tracking so thousands of repeated titles dedup in O(n).
- **TOC**: Default depth is **2** (`toc_depth` default `2`, `toc` default `true`). Headings deeper than `toc_depth` still get `id` but not TOC entries. `toc=false` or `--no-toc` (`MD_OPT_NO_TOC`) empties `@@toc@@` and also disables body `[TOC]` expansion. Explicit `toc_depth=N` from older configs is honored; out-of-range values fall back to `2`.
- **YAML front matter**: Leading standalone `---` plus closing `---` or `...` line: stripped from body, parses `title` (HTML-escaped into `<title>`/`@@title@@`, `--title` takes precedence) and `toc` boolean. Unclosed `---` renders as ordinary Markdown.
- **Code highlighting languages** (`.tok-kw`/`.tok-str`/`.tok-com` only):
  `c`/`h`, `cpp`/`c++`/`cc`/`cxx`, `go`, `python`/`py`, `js`/`javascript`, `ts`/`typescript`, `json`, `bash`/`sh`/`shell`, `rust`/`rs`, `java`, `css`, `sql`, `yaml`/`yml`, `xml`, `html`/`htm`, `diff`/`patch`, `markdown`/`md`, plus `ruby`/`rb`, `kotlin`, `swift`, `php`.
- **Code block structure (P18/P23)**:
  - Labeled: `<div class="code-block"><div class="code-lang">python</div><pre><code class="language-python">...</code></pre><button type="button" class="code-copy-btn">Copy</button></div>`
  - Unlabeled: `<div class="code-block"><pre><code>...</code></pre><button ...>Copy</button></div>` — has Copy button and wrapper but **no** `code-lang` label.
  - Copy button sits outside `<pre>` so `pre` text extraction never includes button text. A self-contained delegated click script is appended once when code blocks exist: in plugin preview it posts to native `mdBridge` (`gtk_clipboard_set_text` → system clipboard), in exported HTML it uses `navigator.clipboard.writeText` with textarea/`execCommand('copy')` fallback.

## Preview Interactive Features (P22, P24, P25)

- **Preview search (P22)**: Open via `Ctrl+Shift+F` (`Markdown Preview: Search preview` keybinding). A fixed top bar with input, count label and `Previous` / `Next` / `Close` buttons appears inside the preview. Typing searches immediately and wraps matches in `<mark class="md-search-hit">` (skipping script/style/bar itself), highlighting the current match with `.md-search-current` and scrolling it into view. `Enter` → next, `Shift+Enter` → previous, `Esc` → close bar and clear all `<mark>` highlights and body padding. When query is non-empty with 0 matches, bar gets `.md-search-nomatch` (red input background/border and red `0 / 0` count). Preview search keys stop propagation so editor search never fires. Interactive bar is not added to exported HTML.
- **Task list checkbox writeback (P24)**: Preview script removes `disabled` from GFM task checkboxes, assigns sequential task indices, and on `change` sends `{cmd:"task", index, checked}` over the native WebKit script message bridge (`mdBridge`). The plugin finds the `index`-th GFM task line (`- [ ]`, `* [x]`, `+ [X]` etc.) in the current Markdown editor buffer, replaces just the inner character with `x` or space inside a Scintilla undo group (`SCI_BEGINUNDOACTION` ... `SCI_ENDUNDOACTION` with `SCI_SETTARGETSTART`/`SCI_SETTARGETEND`/`SCI_REPLACETARGET`, so a single editor Ctrl+Z undoes it without moving the cursor), then refreshes preview immediately. If document is invalid/non-Markdown or the index can no longer be located (document edited since preview), the message is ignored safely without modifying text or crashing. CLI/static export output keeps static checkboxes without bridge scripts.
- **Current section highlight (P25)**: Preview script tracks `h1`–`h6` headings with `id` referenced by `nav.toc a[href^="#"]` and, on `scroll` (requestAnimationFrame-throttled), adds `.md-toc-active` (bold, underlined, translucent highlight background styled to work on both light and dark themes) to the current section's TOC link. Clicking a TOC link highlights it immediately and navigates in-page via the `#anchor` policy handler without page reload.

## Link Behavior (P14)

- `#anchor` links jump in-page via DOM `scrollIntoView` and `webkit_policy_decision_ignore` (no full-page reload).
- `http://` and `https://` links open in the system default browser via `gtk_show_uri_on_window` (fallback `gtk_show_uri`) with navigation ignored so preview content is unchanged.
- Relative file links are ignored so preview never navigates away. Programmatic preview loads are not blocked.

## Performance and Render Cache (P28)

- **Cache**: core maintains a bounded LRU cache of 8 entries for both fragment (`md_render_html_ex`/`md_render_html`) and document (`md_render_document_ex`/`md_render_document`) renders. Cache key covers input bytes (`len` + `memcmp`), `opts`, and (for documents) `theme`, `title`, `template` and `extra_css` (normalized so `NULL` and `""` match core semantics). On hit, core skips md4c parsing and post-processing and returns a fresh `strdup` copy of the cached HTML (and cached `toc_out` when applicable) so caller `free`/`md_render_free` ownership is unchanged. Content or option changes miss and produce fresh updated output. Public helpers `md_render_cache_hits()`, `md_render_cache_misses()`, and `md_render_cache_clear()` (clears entries and resets counters) support tests/benchmarks.
- **Slug scaling**: `SlugSet` hash table replaces linear scans and `k=2` rescan loops, preventing O(n²)/O(n³) blowups on thousands of identical titles.
- **Measured performance**: On this machine a ~1.14 MB input with 2000 headings renders cold in **~65–105 ms** (well below the **1.5 s** requirement), and repeated-title documents in ~80 ms; cached repeat render takes ~0.15 ms. `make bench` regenerates inputs deterministically, measures timings, and verifies cache hit behavior and cache-invalidating changes.

## Plugin Configuration (`markdown.conf`)

Located at `<geany configdir>/plugins/markdown/markdown.conf`. Missing `[render]` group or keys fall back to defaults without crashing.

| Group | Key | Values | Default | Description |
|-------|-----|--------|---------|-------------|
| `[general]` | `template` | path | empty (`template.html` next to config) | Preview HTML template (theme colors still enforced) |
| `[view]` | `position` | `0` / `1` | `0` | Sidebar (`0`) or Message Window (`1`) |
| `[view]` | `font_name` / `code_font_name` | string | `Serif` / `Monospace` | Preview body / code font family (font only, does not override theme colors) |
| `[view]` | `font_point_size` / `code_font_point_size` | int pt | `12` | Body / code font size |
| `[view]` | `bg_color` / `fg_color` | `#rrggbb` | `#fff` / `#000` | Legacy view background/foreground — **not** used to override `light`/`dark` theme colors (used only as fallback for `auto` when editor colors unavailable) |
| `[render]` | `theme` | `light` / `dark` / `auto` | **`auto`** | Theme mode (`Light` / `Dark` / `Follow editor` in preferences) |
| `[render]` | `gfm` | bool | `true` | Enable GFM extensions |
| `[render]` | `allow_html` | bool | `false` | Allow raw HTML (`false` sanitizes) |
| `[render]` | `scroll_sync` | bool | `true` | Proportional editor-to-preview scroll sync |
| `[render]` | `toc` | bool | `true` | Show TOC (`@@toc@@` and `[TOC]`) |
| `[render]` | `toc_depth` | int `1`–`6` | `2` | TOC max depth (explicit values in existing configs honored; invalid falls back to 2) |
| `[render]` | `zoom` | float `0.5`–`3.0` | `1.0` | Preview zoom level |
| `[render]` | `custom_css` | path | `""` (empty) | User CSS file layered over preview and export |

All preferences rows in order: Position, Font, Code Font, BG Color, FG Color, Template, Theme (`Light`/`Dark`/`Follow editor`), GFM, Allow HTML, Scroll Sync, Show TOC, TOC depth, Zoom, Custom CSS (file chooser + `Clear`). OK/Apply writes to keyfile and saves `markdown.conf` immediately.

## Translations / Switching UI Language (gettext)

The plugin uses GNU gettext with domain `geany-markdown`. All user-visible strings use `_()` with English msgids (54 unique strings). `po/zh_CN.po` provides Simplified Chinese translations (passes `msgfmt --check --check-format`). At load, `geany_load_module` calls `main_locale_init`, `bindtextdomain`, `bind_textdomain_codeset` and `textdomain` pointing at `MARKDOWN_LOCALEDIR` (`<prefix>/share/locale`, baked at compile time, or `GEANY_MARKDOWN_LOCALEDIR` env override). If no matching `.mo` exists, strings fall back to English automatically.

```bash
make translations                        # builds locale/zh_CN/LC_MESSAGES/geany-markdown.mo
./install.sh --prefix ~/.local           # also installs .mo into ~/.local/share/locale/...

# Launch Geany with Chinese plugin UI
LANGUAGE=zh_CN:zh LC_ALL=C.UTF-8 geany

# Launch Geany with English plugin UI (overrides Chinese system locale)
LANGUAGE=en_US:en LC_ALL=C.UTF-8 geany

# Use custom catalog directory (must contain <lang>/LC_MESSAGES/geany-markdown.mo)
GEANY_MARKDOWN_LOCALEDIR=/custom/locale LANGUAGE=zh_CN LC_ALL=C.UTF-8 geany
```

**Adding a new language** (e.g. French): copy `po/geany-markdown.pot` to `po/fr.po`, set `"Language: fr\n"` and UTF-8 charset in the header, translate `msgstr` strings (keeping `%s` intact), verify with `msgfmt --check po/fr.po`, and run `make translations` (builds all `po/*.po` automatically). If new source files use `_()`, add them to `po/POTFILES.in`.

## Troubleshooting

- **Plugin not loaded after install (`session.conf` override)**: Geany writes its in-memory `[plugins]` to `session.conf` on exit, which overrides `geany.conf` on next start. **Fully quit Geany first** (`pgrep geany` empty), re-run `./install.sh --prefix <prefix>` (or edit `[plugins]` in both files), then start Geany.
- **Updated `.so` behaves like old version**: Plugin is marked resident (`plugin_module_make_resident`) to protect GTypes — toggling in Plugin Manager does not reload binary. Fully quit and restart Geany process.
- **Preview copy/zoom shortcut did nothing**: Do not use old plain `Ctrl+C` / `Ctrl+A` / `Ctrl+0` for preview — those belong to Geany/editor. Use `Ctrl+Shift+C`, `Ctrl+Shift+A`, `Ctrl+Shift+0` (or your customized bindings in `Edit -> Preferences -> Keybindings` under `Markdown Preview: ...`).
- **Shortcut conflicts with another plugin**: Open Geany Keybindings preferences and rebind the `Markdown Preview: ...` entry to an unused combination; changes apply through Geany's keybinding system.
- **Theme background looks wrong (`auto`)**: `auto` follows editor background brightness; set `theme=light` or `theme=dark` (or pick `Light`/`Dark` in preferences) to force explicit theme colors. If custom CSS sets body colors, remember `custom_css` is layered last by design.
- **Checkbox click did not change source**: Task toggle requires the active editor document to be a saved/buffer Markdown document and the same task line still present. If the document was edited so the task ordinal no longer matches, the click is safely ignored.
- **Custom CSS warning in Geany console (`Could not read custom CSS file`)**: Check `custom_css` path permissions/existence, or open Preferences → Custom CSS → `Clear` to clear it. Preview keeps working without the file meanwhile.
- **Startup `CRITICAL`/`WARNING` logs**: Current version connects only valid Geany signals and guards every manual disconnect with `handler_id > 0`; a clean run produces no startup/cleanup GLib warnings.
- **Build error missing `gtk+-3.0` / `webkit2gtk-4.1` / `geany`**: Install pkg-config and dev packages for GTK3, WebKitGTK **4.1** and Geany (`libgtk-3-dev libwebkit2gtk-4.1-dev libgeany-dev` on Debian/Ubuntu).
- **Restoring backups**: Restore `.bak.<timestamp>` files next to `geany.conf`/`session.conf` or `markdown.so` after quitting Geany.

## Tests and CI

- Golden cases: 26 `.md` + `.html` pairs in `tests/cases/` (original 12 kept; expected HTML synced only for specified behavior changes). `tests/run-tests.sh` runs golden byte comparisons, CLI flags and exit codes, idempotency, cache and benchmark checks, slug/TOC/front matter rules, packaging in isolated fake-home temp dirs, gettext `msgfmt` and `.mo` translation/fallback tests, P19–P30 source and behavior invariants, and `tests/verify-behavior.sh`.
- `docs/VERIFICATION.md` records real verification commands and outputs, before/after `make test` pass counts, core line coverage before/after (`gcov`), and the four grouped commits with pre-commit `make lint` and `make test` checks.
- CI (`.github/workflows/ci.yml`) on `ubuntu-latest`: `core-cli-no-gtk` runs without GTK (`make lint`, `make`, `make test`); `plugin-with-gtk` installs GTK3/WebKitGTK 4.1/Geany dev packages and runs `make lint && make test && make plugin` (plus `make translations`).

## License and Attribution

- `plugin/` derives from the upstream `markdown` plugin by **Matthew Brush** in `geany-plugins` (GPL-2.0-or-later); upstream copyright and license headers are preserved in source files.
- The root `LICENSE` file (GPL-2.0) is kept unmodified. All modifications and new project files in this repository are licensed under GPL-2.0-or-later.
- `vendor/md4c/` is third-party code under the MIT license (see `vendor/md4c/LICENSE.md`), completely unmodified.
