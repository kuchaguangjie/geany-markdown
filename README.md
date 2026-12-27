# geany-markdown

A standalone-buildable Geany Markdown preview plugin (derived from the `markdown` plugin in geany-plugins 2.0). The rendering core is decoupled from GTK/Geany and comes with a headless CLI renderer `md2html` for tests and scripting.

- Current version: **0.4.2**
- Language switcher / Chinese documentation: see [README.zh-CN.md](README.zh-CN.md) for the Chinese guide.

## Layout

```
core/          Rendering core (pure libc, no GTK/glib): md_render_html_ex / md_render_document_ex
cli/           md2html command-line renderer
plugin/        Geany plugin sources (plugin / viewer / conf), calling core
vendor/md4c/   md4c parser (MIT license, vendored unmodified)
po/            gettext catalogs (POTFILES.in, geany-markdown.pot, zh_CN.po)
tests/         tests/cases/*.md + *.html goldens and run-tests.sh
Makefile       all / test / lint / plugin / translations / install / uninstall / clean
install.sh     Installer script (backs up and updates geany.conf and session.conf)
.github/       GitHub Actions CI workflow
LICENSE        GPL-2.0 license (kept from upstream geany-plugins markdown plugin)
```

## Build, Lint, Test

- `make`, `make lint`, and `make test` need only a C compiler and `make` (plus `gettext` for `msgfmt` checks in tests). `core/` links only against libc.
- `make plugin` needs pkg-config entries for `gtk+-3.0`, `webkit2gtk-4.1`, and `geany`.

```bash
make            # builds bin/md2html
make lint       # gcc -fsyntax-only -Wall -Wextra -Wpedantic -Werror on core/, cli/ (and plugin/ when GTK dev packages exist)
make test       # runs lint first, then tests/run-tests.sh -> pass=N fail=0 (currently pass=384 fail=0)
make plugin     # builds build/markdown.so
make translations  # compiles po/*.po into locale/<lang>/LC_MESSAGES/geany-markdown.mo via msgfmt
```

CI (`.github/workflows/ci.yml`) runs two jobs on `ubuntu-latest`: one **without GTK installed** (`make lint`, `make`, `make test`) and one **with GTK3/WebKitGTK 4.1/Geany dev packages** (`make lint`, `make test`, `make plugin`, `make translations`).

## Installation

### Option 1: `install.sh` (recommended)

`install.sh` builds the plugin, creates timestamped backups, installs `markdown.so`, and **updates both `geany.conf` and `session.conf`** so Geany's exit-time session save cannot overwrite the plugin settings.

```bash
# User-local install (default --prefix is ~/.local)
./install.sh --prefix ~/.local

# System-wide install (requires root privileges)
sudo ./install.sh --prefix /usr/local

# Custom Geany configuration directory (default: $XDG_CONFIG_HOME/geany or ~/.config/geany)
./install.sh --prefix ~/.local --config-dir ~/.config/geany
```

What `install.sh` does:
1. Runs `make plugin PREFIX=<prefix>` and `make translations` (when `msgfmt` is available).
2. Backs up any existing `markdown.so`, `geany.conf`, and `session.conf` to `<file>.bak.YYYYmmddHHMMSS` (never clobbers an existing backup).
3. Copies `markdown.so` into `<prefix>/lib/geany/plugins/` and any built `.mo` files into `<prefix>/share/locale/<lang>/LC_MESSAGES/`.
4. Updates `[plugins]` in **both** `geany.conf` and `session.conf`:
   - `load_plugins=true`
   - `custom_plugin_path=<prefix>/lib/geany/plugins`
   - `active_plugins=` with `markdown.so` appended (your existing active plugins are preserved and `markdown.so` is de-duplicated).
5. Warns if a `geany` process is still running and reminds you to **fully quit and restart Geany**.

### Option 2: Makefile `install` (user directory or system directory)

```bash
# User directory: installs to ~/.local/lib/geany/plugins/markdown.so
make install PREFIX=~/.local

# System directory: installs to /usr/local/lib/geany/plugins/markdown.so
sudo make install PREFIX=/usr/local

# If your distribution keeps plugins under /usr/lib/geany/plugins:
sudo make install PREFIX=/usr
```

`make install` copies `markdown.so` into `$(PREFIX)/lib/geany/plugins/` and prints the lines you need to add yourself to the `[plugins]` section of **both `geany.conf` and `session.conf`** (also supports `DESTDIR` for packaging):

```ini
[plugins]
load_plugins=true
custom_plugin_path=/home/you/.local/lib/geany/plugins
active_plugins=markdown.so
```

`active_plugins` is a semicolon-separated list of plugin filenames. If other plugins are already listed (e.g. `active_plugins=geanygdb.so;`), append `markdown.so` with a semicolon instead of replacing the existing entries.

### Uninstall

```bash
# Removes markdown.so and cleans active_plugins in both geany.conf and session.conf (with backups)
./install.sh --uninstall --prefix ~/.local
sudo ./install.sh --uninstall --prefix /usr/local

# Or remove only the binary via Makefile
make uninstall PREFIX=~/.local
sudo make uninstall PREFIX=/usr/local
```

Uninstall keeps `custom_plugin_path` because that directory may also host other custom plugins. Timestamped `.bak.*` backups of config files and previous binaries remain alongside the originals if you want to restore them.

### How to verify the plugin loaded

1. **Fully quit Geany** (`File -> Quit`, verify `pgrep geany` returns nothing) and start it again.
2. Open `Tools -> Plugin Manager` and confirm **Markdown** appears and is checked (`load_plugins=true`).
3. Look for the **`Markdown Preview`** tab in the sidebar (or in the message window at the bottom if Position is set to Message Window).
4. Open or create a file with Markdown filetype; the preview updates as you type.

## Troubleshooting

- **Plugin does not load after restart, or old settings keep coming back (`session.conf` override)**: On exit, Geany writes its in-memory `[plugins]` settings to `session.conf`, and on startup `session.conf` overrides `geany.conf`. Editing only `geany.conf` while Geany is running — or editing it and then quitting Geany — often gets overwritten. Fix: **fully quit Geany first** (`pgrep geany` shows no process), re-run `./install.sh --prefix <original-prefix>` (or edit both `geany.conf` and `session.conf` `[plugins]` sections), then start Geany.
- **Updated `.so` but behavior did not change**: The plugin calls `plugin_module_make_resident()` to avoid GType re-registration crashes, so unchecking/rechecking it in the Plugin Manager does **not** reload a new binary. Always fully quit and restart the Geany process after replacing the `.so`.
- **Ctrl+C / Ctrl+A does nothing in preview**: Make sure keyboard focus is in the preview pane (click or drag-select text in the preview first). Keyboard shortcuts are intentionally bound only to the preview WebView so editor `Ctrl+C`/`Ctrl+A` keep working in the editor.
- **Build fails with missing `gtk+-3.0`, `webkit2gtk-4.1`, or `geany`**: Install `pkg-config` and development packages for GTK 3, **WebKitGTK 4.1** (not 4.0), and Geany (on Debian/Ubuntu: `libgtk-3-dev`, `libwebkit2gtk-4.1-dev`, `libgeany-dev`).
- **Restoring backups**: Backups are saved next to the originals as `geany.conf.bak.<timestamp>`, `session.conf.bak.<timestamp>` in your Geany config directory and `markdown.so.bak.<timestamp>` in `<prefix>/lib/geany/plugins/`. Quit Geany before copying them back.

## `md2html` CLI

```
md2html [--standalone] [--template FILE] [--title TITLE] [--theme light|dark]
        [--css FILE] [--toc | --no-toc] [--toc-depth N] [--no-gfm] [--allow-html]
        [--no-highlight] [--out FILE] [--watch] [--version] [--help] [FILE]
```

| Option | Description | Default |
|--------|-------------|---------|
| `FILE` | Input Markdown file (stdin when omitted; `FILE` is required with `--watch`) | stdin |
| `--standalone` | Wrap fragment in a full HTML document via the template | fragment only |
| `--template FILE` | Custom template file with `@@...@@` placeholders | built-in default template |
| `--title TITLE` | Document title (HTML-escaped; overrides front matter `title`) | front matter `title` or `Markdown Preview` |
| `--theme light\|dark` | Built-in theme (affects `--standalone` output CSS) | `light` |
| `--css FILE` | Extra CSS appended after theme CSS | none |
| `--toc` | Build TOC for `@@toc@@` and replace body `[TOC]`/`[toc]` placeholders | off unless `[TOC]` or front matter `toc: true` |
| `--no-toc` | Disable TOC completely: `@@toc@@` becomes empty and `[TOC]` is not expanded. Mutually overrides `--toc` (last flag wins) and wins over front matter `toc: true` | off |
| `--toc-depth N` | TOC depth `1`–`6` (invalid values exit 2). Headings deeper than N still get `id` but are excluded from TOC | **`2`** |
| `--no-gfm` | CommonMark only (disable tables, task lists, strikethrough, permissive autolinks, footnotes) | GFM on |
| `--allow-html` | Allow raw HTML to pass through (disable sanitizer) | sanitize on |
| `--no-highlight` | Disable code token coloring (language label and `language-*` class remain) | highlight on |
| `--out FILE` | Write output to `FILE` (byte-identical to stdout mode; I/O failure exits 1) | stdout |
| `--watch` | Render once immediately, then poll input mtime every 500ms and re-render on change. Requires `--out` and `FILE` | off |
| `--version`, `-h`, `--help` | Print version or English help and exit | — |

Exit codes: `0` success, `1` read/render/write failure, `2` invalid command-line arguments (unknown flag, bad `--toc-depth` or `--theme`, missing argument value, invalid `--watch` combination, multiple input files).

Examples:

```bash
bin/md2html --toc --toc-depth 2 --standalone --theme dark README.md --out /tmp/readme.html
bin/md2html --no-toc --standalone notes.md            # full document without any TOC
bin/md2html --watch --out /tmp/live.html notes.md     # re-renders within ~500ms after edits
```

## Rendering features

- **GFM**: tables, task lists, strikethrough, permissive URL/email/www autolinks, footnotes (`--no-gfm` reverts to CommonMark).
- **Heading anchors and TOC**:
  - Auto `id` on h1–h6: English lowercased, spaces/`_`/`-` collapse to `-`, non-ASCII letters kept.
  - Pure-punctuation (including fullwidth/CJK punctuation) or pure-emoji headings fall back to `section`.
  - Duplicate slugs are de-duplicated globally with `-2`, `-3`, ... including collisions with literal `section` / `section-2` headings. Long slugs use dynamic buffers without truncation.
  - Headings that already carry an `id` attribute (with `--allow-html`) are left untouched and linked by their existing `id`; other attributes are preserved.
  - **Default TOC depth is `2`** (`toc` is enabled by default in the plugin). Deeper headings keep their `id` but do not appear in the TOC unless `--toc-depth N` (1–6) or `[render] toc_depth` raises the limit.
  - TOC appears at `@@toc@@` in the document template and replaces `[TOC]`/`[toc]` in the body; `--no-toc` or `[render] toc=false` suppresses both.
- **YAML front matter**: Parsed only when line 1 (after optional UTF-8 BOM) is standalone `---` and a closing `---` or `...` line exists. Front matter never appears in the body. Supported keys:
  - `title`: raw or single/double-quoted value; used for `@@title@@` and `<title>` after HTML escaping. Explicit `--title` takes precedence; fallback is `Markdown Preview`.
  - `toc`: boolean (`true/false`, `yes/no`, `on/off`, `1/0`, case-insensitive). Unclosed `---` without a closing line is treated as ordinary Markdown (unchanged legacy behavior).
- **Sanitization (default on)**: Raw HTML is escaped unless `--allow-html` is set; `javascript:` URLs are rewritten as `javascript&#58;`.
- **Themes and template**: `light` and `dark` CSS built in, `extra_css`/`--css` appended; template placeholders `@@markdown@@ @@title@@ @@toc@@ @@css@@ @@font_name@@ @@code_font_name@@ @@font_point_size@@ @@code_font_point_size@@ @@bg_color@@ @@fg_color@@`. Legacy C APIs `md_render_html` and `md_render_document` remain available.
- **Code block language labels (P18)**: Fenced blocks with an info string render as:
  ```html
  <div class="code-block"><div class="code-lang">python</div><pre><code class="language-python">...</code></pre></div>
  ```
  Blocks without a language tag render plain `<pre><code>...</code></pre>` with **no** `code-lang` label. Label and block styles are included in both `light` and `dark` theme CSS. Labels are shown even with `--no-highlight`; `--no-highlight` disables the `.tok-*` token spans.
- **Code highlighting languages** (token classes are strictly `.tok-kw`, `.tok-str`, `.tok-com`):

  | Language | Fence info tags |
  |----------|-----------------|
  | C | `c`, `h` |
  | C++ (new) | `cpp`, `c++`, `cc`, `cxx` |
  | Go | `go` |
  | Python | `python`, `py` |
  | JavaScript | `js`, `javascript` |
  | TypeScript (new) | `ts`, `typescript` |
  | JSON | `json` |
  | Bash / Shell | `bash`, `sh`, `shell` |
  | Rust | `rust`, `rs` |
  | Java | `java` |
  | CSS | `css` |
  | SQL (case-insensitive keywords, `--` and block comments) | `sql` |
  | YAML | `yaml`, `yml` |
  | XML | `xml` |
  | HTML (new, `<!-- -->` comments, tag/attr keywords) | `html`, `htm` |
  | Diff / Patch | `diff`, `patch` |
  | Markdown | `markdown`, `md` |
  | Ruby / Kotlin / Swift / PHP (bonus) | `ruby`/`rb`, `kotlin`, `swift`, `php` |

## Plugin configuration (`markdown.conf`)

Stored at `<geany configdir>/plugins/markdown/markdown.conf`. Older configs missing `[render]` or individual keys fall back to defaults without warnings or crashes.

| Group | Key | Values | Default | Description |
|-------|-----|--------|---------|-------------|
| `[general]` | `template` | path | empty (uses `template.html` next to config) | Preview HTML template |
| `[view]` | `position` | `0` sidebar / `1` message window | `0` | Preview tab location |
| `[view]` | `font_name` / `code_font_name` | font family | `Serif` / `Monospace` | Preview body / code font |
| `[view]` | `font_point_size` / `code_font_point_size` | integer pt | `12` | Body / code font size |
| `[view]` | `bg_color` / `fg_color` | `#rrggbb` | `#ffffff` / `#000000` | Preview background / text color |
| `[render]` | `theme` | `light` or `dark` | `light` | Theme for preview and export |
| `[render]` | `gfm` | bool | `true` | Enable GFM extensions |
| `[render]` | `allow_html` | bool | `false` | Allow raw HTML (`false` sanitizes) |
| `[render]` | `scroll_sync` | bool | `true` | Sync preview scroll to editor proportionally |
| `[render]` | `toc` | bool | `true` | Show TOC (`@@toc@@` and `[TOC]`); `false` suppresses both |
| `[render]` | `toc_depth` | integer `1`–`6` | **`2`** | Maximum heading level included in TOC; explicit values from old configs are honored, out-of-range values fall back to `2` |
| `[render]` | `zoom` | float `0.5`–`3.0` | `1.0` | Preview zoom level (persisted from shortcuts and preferences) |

Preferences dialog rows (in order): Position, Font, Code Font, BG Color, FG Color, Template, Theme, GFM, Allow HTML, Scroll Sync, Show TOC, TOC depth, Zoom. Clicking OK or Apply writes all `[render]` and `[view]` values back to `markdown.conf` immediately.

## Preview behavior details

- **Copy / Select All shortcuts (P7/P10)**: Bound **directly on the `WebKitWebView` itself** using both `g_signal_connect(viewer, "key-press-event", ...)` and a `GtkEventControllerKey` (`key-pressed`, GTK >= 3.24) attached to the webview, so keys are caught even when GTK focus is on an internal child widget of WebKitGTK. Neither handler checks outer `gtk_widget_is_focus()`. `Ctrl+C` runs `WEBKIT_EDITING_COMMAND_COPY`, `Ctrl+A` runs `WEBKIT_EDITING_COMMAND_SELECT_ALL` via `webkit_web_view_execute_editing_command`, and returns `TRUE` to stop propagation. Handlers are attached only to the preview widget/controller — editor `Ctrl+C`/`Ctrl+A` never reach them.
  - Manual verification: drag-select text in preview, press `Ctrl+C`, then run `xclip -o -selection clipboard` — it prints the selected text. Press `Ctrl+A` then `Ctrl+C` — `xclip -o -selection clipboard` prints the whole preview text.
- **Context menu**: Right-click in preview shows `Copy`, `Select All`, and `Copy as Plain Text`. `Copy` and `Copy as Plain Text` are insensitive (grayed out) when nothing is selected; `Select All` remains enabled.
- **Zoom shortcuts (P15)**: `Ctrl+0` resets zoom to `1.0`, `Ctrl+=` or `Ctrl++` zooms in by `0.1`, `Ctrl+-` zooms out by `0.1`. Implemented with `webkit_web_view_set_zoom_level` and clamped to **`0.5`–`3.0`**. Each change persists `zoom` into `[render]` in `markdown.conf` (debounced idle save) and a Zoom spin box in Preferences (0.5–3.0, step 0.1) also reads and writes `zoom`. Bound only to the preview webview/controller, never affecting the editor.
- **Links (P14)**: The viewer handles WebKit `decide-policy` for link-click navigation/new-window actions:
  - `#anchor` links jump within the page via DOM (`getElementById(...).scrollIntoView()`) and `webkit_policy_decision_ignore` — the whole page is **not** reloaded.
  - `http://` and `https://` links open in the system default browser via `gtk_show_uri_on_window` (fallback `gtk_show_uri`) and the preview decision is ignored — preview content stays unchanged.
  - Relative file links and other non-web links are ignored (`webkit_policy_decision_ignore`) so the preview never navigates away. Programmatic `webkit_web_view_load_html` loads are not intercepted.
- **Preview hang prevention (P1)** and **scroll/save behavior (P3/P4)**: no nested main loops, scroll restored in idle, unchanged markdown not re-queued, single coalesced idle update with `update_handle` cleared on entry, synchronous refresh on Geany's real `document-save` signal (invalid signal names are never connected, and all manual signal disconnects are guarded by `handler_id > 0`), and export matching `md2html --standalone` with the same TOC/theme/GFM options and default `<basename>.html` filename.

## Translations / Switching UI Language (P17)

The plugin uses GNU gettext with domain **`geany-markdown`** (`GETTEXT_PACKAGE`). All user-visible strings (preferences labels, context menu, export dialog, plugin description) are wrapped in `_()`. Catalogs live in `po/` (`POTFILES.in`, `geany-markdown.pot`, `zh_CN.po`). At load time `geany_load_module` calls `main_locale_init`, `bindtextdomain`, `bind_textdomain_codeset`, and `textdomain` pointing at `MARKDOWN_LOCALEDIR` (`$(PREFIX)/share/locale`, set when `markdown.so` was compiled). When no matching `.mo` file exists, gettext automatically falls back to the English source strings.

Build and install catalogs:

```bash
make translations      # msgfmt po/zh_CN.po -> locale/zh_CN/LC_MESSAGES/geany-markdown.mo
./install.sh --prefix ~/.local   # builds and installs .mo into ~/.local/share/locale/... as well
```

Switch the interface language (standard gettext environment variables, set before launching Geany):

```bash
# Simplified Chinese UI (requires zh_CN locale or C.UTF-8 for LANGUAGE processing; glibc accepts C.UTF-8)
LANGUAGE=zh_CN:zh LC_ALL=C.UTF-8 geany

# English UI (explicitly override a Chinese system locale)
LANGUAGE=en_US:en LC_ALL=C.UTF-8 geany

# Or simply launch normally to follow the system locale (LANG / LC_ALL)
geany
```

If your `.mo` files were placed in a custom directory rather than `<prefix>/share/locale`, point the plugin at that directory (it must contain `<lang>/LC_MESSAGES/geany-markdown.mo`):

```bash
GEANY_MARKDOWN_LOCALEDIR=/path/to/locale LANGUAGE=zh_CN LC_ALL=C.UTF-8 geany
```

**How to add a new language** (for example French):

1. Create `po/fr.po` from the template (or copy `po/zh_CN.po` and clear `msgstr`s), setting `"Language: fr\n"` and UTF-8 charset in the header.
2. Translate `msgstr` entries (keep `%s` placeholders intact; validate with `msgfmt --check --check-format po/fr.po`).
3. Run `make translations` — the Makefile pattern rule builds every `po/*.po` into `locale/<lang>/LC_MESSAGES/geany-markdown.mo` automatically, and `install.sh` / `make install` install them under `<prefix>/share/locale/<lang>/LC_MESSAGES/`.
4. Update `po/POTFILES.in` if you ever add a new source file that contains `_()` strings.

## Tests

- Golden cases: 23 `.md` + `.html` pairs in `tests/cases/` (the original 12 files are kept; expected HTML is updated only for specified rendering changes such as TOC default depth 2 and language labels; 11 new cases added since 0.3.0). Chinese strings inside test fixtures only exercise CJK slug/title handling.
- `tests/run-tests.sh` compares every golden byte-for-byte and covers CLI options and exit codes, `--out` and live `--watch`, front matter edge cases, slug dedup boundaries, TOC defaults/depths/`--no-toc` precedence, legacy libc-only API build, plugin source invariants, packaging in isolated temp dirs with fake `HOME` (never touching real user config), `make lint`, gettext `msgfmt --check`, `.mo` translation and English fallback, and code language labels and per-language `tok-kw` coverage.
- Test script summary line: `pass=N fail=0` (must have `fail=0`).

## License and attribution

- `plugin/` derives from the upstream `markdown` plugin by **Matthew Brush** in `geany-plugins` (GPL-2.0-or-later); upstream copyright and license headers are preserved in source files.
- The root `LICENSE` file (GPL-2.0) is kept unmodified. All modifications and new project files in this repository are licensed under GPL-2.0-or-later.
- `vendor/md4c/` is third-party code distributed under the MIT license (see `vendor/md4c/LICENSE.md`) and is completely unmodified.
