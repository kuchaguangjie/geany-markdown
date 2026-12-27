# ARCHITECTURE

```
                +---------------------------------------------------------+
  plugin/*.c -->|  core/markdown_render.c (pure libc, no GTK/glib)          |<-- cli/md2html.c
  (GTK/WebKit)  |  parse_front_matter -> md_html (md4c) -> sanitize_js      |    (headless test/CLI)
                |  -> add_heading_ids (slug + used-id dedup)               |
                |  -> build_toc_html(toc_depth) / [TOC] replace            |
                |  -> render_code_blocks (labels + optional highlighting)  |
                |  md_render_document_ex() wraps template/theme/css/title  |
                +---------------------------+-----------------------------+
                                            | md_html()
                                   vendor/md4c (unmodified)
```

## Layering rules

- `vendor/md4c/` is third-party MIT-licensed source and is **never modified**.
- `core/` uses only libc (no glib/GTK/Geany) and returns `malloc` strings freed by `md_render_free`. Legacy functions `md_render_html` and `md_render_document` keep their original signatures and default behavior (`MD_OPT_DEFAULT`, light theme).
- All user-facing plugin UI strings are English `msgid`s wrapped in `_()` (gettext domain `geany-markdown`). Code comments, CLI help/errors, and English docs are all English (`README.zh-CN.md` is the optional Chinese guide).

## Core rendering pipeline

1. **YAML front matter (`parse_front_matter`)**: Parsed once in `md_render_html_ex` and `md_render_document_ex` (the internal `render_html_internal` renders the already-stripped body so front matter is never stripped twice). Active only when line 1 (after optional UTF-8 BOM) is standalone `---` and a later line is standalone `---` or `...`:
   - `fm.body` / `fm.body_len` point after the closing delimiter so front matter never reaches `md_html`.
   - `fm.toc` (`-1`/`0`/`1`) sets or clears `MD_OPT_TOC` in `apply_front_matter_opts`, unless `MD_OPT_NO_TOC` is set.
   - `fm.title` (trimmed, surrounding quotes removed) is used by `md_render_document_ex` only when the explicit `title` argument is NULL/empty, then HTML-escaped into `@@title@@`; fallback is `"Markdown Preview"`. Unclosed `---` is not front matter.

2. **md4c**: `MD_OPT_GFM` selects GitHub dialect flags (tables, tasklists, strikethrough, autolinks, footnotes) or CommonMark. `MD_OPT_SAFE` adds `MD_FLAG_NOHTMLBLOCKS | MD_FLAG_NOHTMLSPANS`.

3. **`sanitize_javascript`**: Rewrites `href`/`src` `javascript:` prefixes to `javascript&#58;`.

4. **`add_heading_ids`**:
   - Matches `<h1>`–`<h6>` opening tags (quote-aware tag end finder).
   - Existing `id` attribute: opening tag emitted unchanged (never a duplicate `id`), non-empty id added to `used_ids` and used for the TOC link.
   - Otherwise `make_slug` builds a slug (`unicode_is_alnum` decides whether any real letter/digit is present; pure punctuation or pure emoji headings fall back to `"section"`) and a dynamic `Buf` + `used_ids` loop appends `-2`, `-3`, ... until globally unique. Other attributes on `<hN>` are preserved (`<hN id="slug" class="...">`).

5. **`build_toc_html` and `replace_toc_placeholder`**:
   - Depth comes from `opts & MD_TOC_DEPTH_MASK` (`MD_OPT_TOC_DEPTH(n)`), defaulting to **2** when bits are 0 or outside 1–6.
   - Only headings with `level <= toc_depth` appear in `<nav class="toc">`; deeper headings keep their `id` in the body.
   - With `MD_OPT_NO_TOC` set, `toc_allowed` is false: `toc_html` is `NULL`, `toc_out` is `NULL` (`@@toc@@` becomes `""` in documents), and body `<p>[TOC]</p>` is not expanded. `MD_OPT_NO_TOC` also overrides front matter `toc: true`.
   - Otherwise TOC HTML is built when `MD_OPT_TOC` is set or `[TOC]`/`[toc]` appears in the body, written to `toc_out`, and substituted for body placeholders.

6. **`render_code_blocks(html, do_highlight)`**:
   - Finds `<pre><code` blocks and emits them unchanged if they have no `class="language-...` (unlabeled indented/plain fences get **no** label).
   - Labeled blocks emit `<div class="code-block"><div class="code-lang">LANG</div>` followed by the exact original `<pre><code class="language-LANG">` opening tag, the body, and `</code></pre></div>`. The `<pre><code ...>` substring is therefore preserved verbatim.
   - When `do_highlight` is true (`MD_OPT_HIGHLIGHT`) and `LANG` is found in `LANGS`, the block body is entity-decoded and passed through `highlight_code` (only `.tok-kw`, `.tok-str`, `.tok-com` spans). Otherwise the body HTML is copied unchanged — so `--no-highlight` disables token spans while keeping labels and `language-*` classes.
   - `LangDef` supports keywords, line comment prefix, block comment delimiters, and flags `HL_KW_ICASE` (SQL), `HL_BACKTICK` (markdown), and `HL_DIFF_LINES` (diff). Languages and aliases:
     - Original six: `c`/`h`, `go`, `python`/`py`, `js`/`javascript`, `json`, `bash`/`sh`/`shell`
     - P5 additions: `rust`/`rs`, `java`, `css`, `sql`, `yaml`/`yml`, `xml`, `diff`/`patch`, `markdown`/`md`
     - P18 additions: `ts`/`typescript`, `cpp`/`c++`/`cc`/`cxx`, `html`/`htm`, plus bonus `ruby`/`rb`, `kotlin`, `swift`, `php`
   - Both `LIGHT_CSS` and `DARK_CSS` include `.code-lang` and `.code-block` rules with theme-appropriate foreground/background colors and `@@code_font_name@@` / `@@code_font_point_size@@` placeholders.

### Document rendering (`md_render_document_ex`)

Calls `render_html_internal` with `eff_opts` and fills `DEFAULT_TEMPLATE` (or custom `template_text`) via `replace_all` for `@@markdown@@`, `@@title@@`, `@@toc@@` (`toc` or `""`), `@@css@@` (`md_theme_css(theme)` + `extra_css`), and font/size/color placeholders. `md_default_template()` exposes `DEFAULT_TEMPLATE` so the plugin's default `template.html` and export use the exact same template as `md2html --standalone`.

### CLI (`cli/md2html.c`)

- Thin argument parser and file/stdin reader. `render_and_write` renders once and writes identical bytes to stdout or `--out FILE`.
- Default `toc_depth = 2`. `--toc` and `--no-toc` update `opts` sequentially during the loop so the last flag on the command line wins (`MD_OPT_TOC` vs `MD_OPT_NO_TOC`). `MD_OPT_TOC_DEPTH(toc_depth)` is applied after parsing (bits 8–11 do not overlap bit `0x10` `MD_OPT_NO_TOC`).
- `--watch` validates `--out` and input `FILE` (exit 2 otherwise), renders once immediately, then `nanosleep`s 500ms per tick and compares `st_mtim.tv_sec`, `st_mtim.tv_nsec`, and `st_size` from `stat()`. Transient missing files (atomic saves) or render errors are tolerated and watching continues.
- All help text and `stderr` diagnostics are English. Exit codes: `0` success, `1` I/O/render failure, `2` usage errors.

## Plugin (`plugin/`)

### Configuration table (`markdown.conf`)

`MarkdownConfig` wraps a `GKeyFile`. All `[render]` values are read via `markdown_config_get_bool`/`get_int`/`get_double`/`get_str` (each falls back to its default argument when the key/group is absent or malformed) and written via `g_key_file_set_*` / `markdown_config_set_*`.

| Group | Key | GObject property | Type | Default | Where it is read / used |
|-------|-----|------------------|------|---------|-------------------------|
| `[render]` | `theme` | `theme` | string (`light`/`dark`) | `light` | `viewer.c` `viewer_render_opts` (preview + export theme) |
| `[render]` | `gfm` | `gfm` | bool | `true` | `viewer.c` `viewer_render_opts` (`MD_OPT_GFM`) |
| `[render]` | `allow_html` | `allow-html` | bool | `false` | `viewer.c` `viewer_render_opts` (`MD_OPT_SAFE` inverted) |
| `[render]` | `scroll_sync` | `scroll-sync` | bool | `true` | `plugin.c` `scroll_sync_idle_cb` |
| `[render]` | `toc` | `toc` | bool | `true` | `viewer.c` `viewer_render_opts` (`MD_OPT_TOC` vs `MD_OPT_NO_TOC`) |
| `[render]` | `toc_depth` | `toc-depth` | int 1–6 | `2` | `viewer.c` `viewer_render_opts` (`MD_OPT_TOC_DEPTH(n)`, fallback `2`) |
| `[render]` | `zoom` | `zoom` | double 0.5–3.0 | `1.0` | `viewer.c` `viewer_conf_zoom` and zoom shortcuts (`webkit_web_view_set_zoom_level`) |
| `[general]` | `template` | `template-file` | string | `""` (uses `template.html` beside config) | `viewer.c` `template_replace` (preview only) |
| `[view]` | `position` | `view-pos` | int 0/1 | `0` | `plugin.c` (sidebar vs message window notebook) |
| `[view]` | `font_name` etc. | `font-name` etc. | string/uint | `Serif`/`12`/`#ffffff` etc. | `viewer.c` `template_replace` font/color placeholders |

- **Defaults and explicit values (P11)**: `DEFAULT_CONF` writes `toc=true`, `toc_depth=2`, `zoom=1.0` for brand-new configs. Older `[render]` groups lacking `toc_depth` get `2`; if a user explicitly set `toc_depth=4` (1–6), `markdown_config_get_int` returns `4` and it is honored. Only out-of-range values fall back to `2`.
- **Preferences UI (`markdown_config_gui`)**: 13-row table using `GtkGrid` (via `markdown-gtk-compat.h`):
  - Rows 0–5: Position (radio buttons), Font, Code Font, BG Color, FG Color, Template.
  - Row 6: Theme (`light`/`dark` `GtkComboBoxText`), row 7: GFM check, row 8: Allow HTML check, row 9: Scroll Sync check.
  - Row 10: `Show TOC` check (`toc_check`), row 11: `TOC depth` `GtkSpinButton` range 1.0–6.0 step 1.0 digits 0 (`toc_depth_spin`), row 12: `Zoom` `GtkSpinButton` range 0.5–3.0 step 0.1 digits 1 (`zoom_spin`).
  - Labels use `gtk_label_set_xalign` and `gtk_box_new` (no deprecated `GtkMisc`/`gtk_hbox_new`), non-deprecated `G_DEFINE_TYPE_WITH_PRIVATE` (`markdown_config_get_instance_private`). The dialog `"response"` signal is connected with `g_signal_connect_object(..., G_CONNECT_SWAPPED)` so it auto-disconnects if `MarkdownConfig` is disposed first.
  - `on_dialog_response` on OK/APPLY collects widget values and calls `g_object_set` (`theme`, `gfm`, `allow-html`, `scroll-sync`, `toc`, `toc-depth`, `zoom`, etc.), cancels any pending save idle (`handle > 0`), and calls `markdown_config_save` immediately so `markdown.conf` is written synchronously.
- `markdown_config_set_double(conf, "zoom", z)` (used by zoom shortcuts) writes the keyfile directly and schedules the existing debounced idle save — it does not emit `notify`, avoiding reload loops during rapid zooming.

### Preview lifecycle and scrolling (P1, P3)

- `markdown_viewer_set_markdown` compares `text->str` and `enc` and returns early when unchanged. `queue_update` only schedules `g_idle_add` when `update_handle == 0`.
- `markdown_viewer_update_view` sets `update_handle = 0` at entry (and at end), never calls `g_source_remove` on its own running source, and returns `FALSE`. `markdown_viewer_update_now` removes a pending idle first and calls `update_view` synchronously (used by `on_document_save`).
- Scroll position restore is scheduled via `g_idle_add(restore_scroll_idle, self)` on `WEBKIT_LOAD_FINISHED` (`scroll_handle` deduplicated). All pending sources and signal handlers are cleaned up in `finalize` guarded by `> 0` / non-NULL checks.
- Scroll sync: `SCN_UPDATEUI` in `editor-notify` schedules a single `scroll_sync_idle_cb` idle which checks `scroll_sync`, preview visibility, current Markdown document and `sci`, computes `ratio = first_line / (line_count - 1)` clamped to `[0, 1]`, and calls `markdown_viewer_sync_scroll` → `webkit_web_view_evaluate_javascript` with `window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight))` (`g_ascii_formatd` for locale-independent decimals).

### Keyboard copy, select-all, and zoom (P7, P10, P15)

- **Binding directly on the WebView itself**: `md_plugin_init` runs:
  - `g_signal_connect(viewer, "key-press-event", G_CALLBACK(on_viewer_key_press), NULL);` on `viewer` (the `MarkdownViewer`, which *is* a `WebKitWebView`), never on an outer scrolled window or on Geany's main window.
  - On GTK >= 3.24, creates `GtkEventController *key_ctrl = gtk_event_controller_key_new(viewer)` and connects `"key-pressed"` to `on_viewer_key_pressed_ctrl`, then `g_object_unref(key_ctrl)` (the widget owns its reference). `GtkEventControllerKey` runs in GTK's controller phase on the webview subtree, so key events arriving at WebKitGTK's internal child widgets still reach the handler.
- **No outer focus check**: Neither `on_viewer_key_press` nor `markdown_viewer_key_press` nor `markdown_viewer_handle_key` calls `gtk_widget_is_focus()`. Because handlers live only on the preview `webview` and its controller, they only ever see events targeted at the preview subtree — editor key presses never enter these handlers at all.
- **Shared dispatch (`markdown_viewer_handle_key`)**:
  - Requires `(state & GDK_CONTROL_MASK)` and rejects Alt/Super/Hyper combinations.
  - `GDK_KEY_c`/`GDK_KEY_C` → `webkit_web_view_execute_editing_command(..., WEBKIT_EDITING_COMMAND_COPY)`, returns `TRUE`.
  - `GDK_KEY_a`/`GDK_KEY_A` → `WEBKIT_EDITING_COMMAND_SELECT_ALL`, returns `TRUE`.
  - `GDK_KEY_0`/`GDK_KEY_KP_0` → `markdown_viewer_set_zoom_level(self, 1.0, TRUE)`, returns `TRUE`.
  - `GDK_KEY_equal`/`GDK_KEY_plus`/`GDK_KEY_KP_Add` → `markdown_viewer_change_zoom(self, +1)` (`+0.1`), returns `TRUE`.
  - `GDK_KEY_minus`/`GDK_KEY_KP_Subtract` → `markdown_viewer_change_zoom(self, -1)` (`-0.1`), returns `TRUE`.
  - Any other key returns `FALSE` so normal WebKit/browser keys and Geany shortcuts work normally.
  - When a handler returns `TRUE`, GTK stops event propagation (the controller also stops the event before default `key-press-event` handlers run), so the editing command runs once and Geany's main-window accelerators never see `Ctrl+C`/`Ctrl+A` from the preview.
- **Zoom levels**: `markdown_viewer_change_zoom` converts current `webkit_web_view_get_zoom_level()` to integer tenths (`(gint)(cur * 10.0 + 0.5)`), adds `±1`, clamps to `5..30` (`0.5`–`3.0`), and calls `markdown_viewer_set_zoom_level(..., persist=TRUE)` which calls `webkit_web_view_set_zoom_level` and `markdown_config_set_double(conf, "zoom", level)`. Persisted zoom is applied when the viewer is created with `conf`, on `notify::zoom` (preferences changes), and after `webkit_web_view_load_html` in `update_view`.
- **Preview context menu**: Connected in `markdown_viewer_init` via `"context-menu"`. Labels are `_()`-wrapped (`Copy`, `Select All`, `Copy as Plain Text`). Sensitivity of Copy items is synced from WebKit's default menu `WEBKIT_CONTEXT_MENU_ACTION_COPY` item sensitivity (grayed when selection is empty). `Copy as Plain Text` evaluates `window.getSelection().toString()` asynchronously (holding a reference to viewer) and writes it via `gtk_clipboard_set_text` on `GDK_SELECTION_CLIPBOARD`.

#### Manual verification for P10 (desktop X11/XWayland)

1. Fully quit and restart Geany with the rebuilt plugin installed; open a long Markdown document.
2. Drag-select a distinctive word in the preview and press `Ctrl+C` (without clicking back into the editor). In a terminal run `xclip -o -selection clipboard` — it must output the selected word.
3. Press `Ctrl+A` in the preview then `Ctrl+C`; run `xclip -o -selection clipboard` again — it must output the full preview text.
4. Click back into the editor and press `Ctrl+A` and `Ctrl+C` — the editor selects/copies editor text as usual, proving editor shortcuts are unaffected.

### Link policy (`decide-policy`, P14)

`on_webview_decide_policy` is connected to `"decide-policy"` on the viewer:

- Non-navigation decisions (`RESPONSE`) return `FALSE` immediately so WebKit handles them normally.
- For `NAVIGATION_ACTION`, checks `webkit_navigation_action_get_navigation_type` using `webkit_navigation_policy_decision_get_navigation_action` and `webkit_navigation_action_get_request` (non-deprecated WebKit 4.1 APIs; the deprecated `webkit_navigation_policy_decision_get_request` is not used). Anything other than `WEBKIT_NAVIGATION_TYPE_LINK_CLICKED` returns `FALSE`, so `webkit_web_view_load_html` (`WEBKIT_NAVIGATION_TYPE_OTHER`) always loads.
- Extracts `uri` from `webkit_uri_request_get_uri`:
  1. **In-page anchor**: raw `uri[0] == '#'`, or fragment `#...` whose document part (before `#`) matches `webkit_web_view_get_uri` or `last_base_uri` (or an `about:` document). Percent-decodes with `g_uri_unescape_string`, JS-escapes into `js_quote_fragment`, evaluates `getElementById(id).scrollIntoView()` (fallback `window.location.hash = id`), then calls `webkit_policy_decision_ignore(decision)` and returns `TRUE`. The page never reloads.
  2. **External web link**: case-insensitive `http://` or `https://` prefix → `webkit_policy_decision_ignore` and `gtk_show_uri_on_window` (GTK >= 3.22; `gtk_show_uri` fallback) with the top-level `GtkWindow` and `gtk_get_current_event_time()`. Errors (`GError`) are freed. Returns `TRUE`; preview HTML stays unchanged.
  3. **Everything else on link click** (relative file links resolved to `file://`, other schemes): `webkit_policy_decision_ignore` and return `TRUE` — no navigation, no external window, no error dialogs.

### Signal hygiene and cleanup (P12)

- `plugin.c` connects only Geany signals that actually exist (`editor-notify`, `document-activate`, `document-filetype-set`, `document-new`, `document-open`, `document-reload`, `document-save`); nonexistent signal names are never passed to `plugin_signal_connect`.
- Geany owns `plugin_signal_connect` connections and disconnects them on unload. `notify::view-pos` uses `g_signal_connect_object` tied to `viewer` lifetime. `md_plugin_cleanup` only removes its own pending idle source (guarded by `g_scroll_sync_idle > 0`) and destroys non-NULL widgets.
- In `viewer.c`, every `g_signal_handler_disconnect` call is immediately preceded by `if (self->priv->... > 0)` and followed by setting the handle back to `0`.

### Preview and export rendering (P2, P4, P8)

- `viewer_render_opts` builds `MD_OPT_HIGHLIGHT | (toc ? MD_OPT_TOC : MD_OPT_NO_TOC) | MD_OPT_TOC_DEPTH(toc_depth)` plus `MD_OPT_GFM` (if `gfm`) and `MD_OPT_SAFE` (if `!allow_html`).
- Live preview (`markdown_viewer_get_html`) renders fragment + `toc_out` via `md_render_html_ex` and substitutes into the configured template (`template_replace`), replacing `@@toc@@` with `toc_text` (empty string when `toc` is false) and `@@css@@` with `md_theme_css(theme)`.
- Export (`markdown_viewer_get_export_html`) calls `md_render_document_ex(text, len, NULL, NULL, opts, theme, NULL)`, so output is byte-identical to `md2html --standalone (--toc|--no-toc) --toc-depth <toc_depth> --theme <theme>` (plus `--no-gfm` / `--allow-html` according to config). Default filename in the save dialog is `<source basename without last extension>.html`.

## i18n (gettext, P17)

- Domain: `GETTEXT_PACKAGE` = `"geany-markdown"` (defined in `plugin/config.h`).
- `po/POTFILES.in` lists `plugin/plugin.c`, `plugin/conf.c`, `plugin/viewer.c`. `po/geany-markdown.pot` is generated via `xgettext`, and `po/zh_CN.po` translates all 34 unique UI strings (validated by `msgfmt --check --check-format` and `msgcmp` in tests).
- `Makefile` `translations` compiles `$(wildcard po/*.po)` into `locale/<lang>/LC_MESSAGES/geany-markdown.mo` using `msgfmt -o $@ $<` (pattern rule `locale/%/LC_MESSAGES/geany-markdown.mo: po/%.po`).
- `Makefile` `plugin` passes `-DMARKDOWN_LOCALEDIR='"$(PREFIX)/share/locale"'` to the compiler (`plugin/config.h` has an `#ifndef` fallback). `install.sh` builds with `make PREFIX="$PREFIX" plugin`, compiles translations when `msgfmt` is present, and installs `.mo` files to `<PREFIX>/share/locale/<lang>/LC_MESSAGES/`. `make install` also copies any existing `locale/*/LC_MESSAGES/geany-markdown.mo` there.
- `geany_load_module` resolves `locale_dir` as `GEANY_MARKDOWN_LOCALEDIR` env var (if set) or `MARKDOWN_LOCALEDIR`, then calls `main_locale_init(locale_dir, GETTEXT_PACKAGE)`, `bindtextdomain(GETTEXT_PACKAGE, locale_dir)`, `bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8")`, and `textdomain(GETTEXT_PACKAGE)`.
- **Fallback**: When `LANGUAGE`/`LC_ALL`/`LANG` requests a language for which no `.mo` exists in `locale_dir`, GNU gettext returns the untranslated `msgid` (English). Tests verify both `zh_CN` translation loading and missing-directory English fallback.

## Installation, Lint, and CI (P9, P16)

- **Makefile targets**:
  - `lint`: runs `$(CC) $(CPPFLAGS) -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror` on `core/markdown_render.c` and `cli/md2html.c`. When `pkg-config --exists gtk+-3.0 webkit2gtk-4.1 geany` succeeds, it also runs the same strict flags (with `pkg-config --cflags`) on all four `plugin/*.c` files; otherwise prints a skip message and succeeds.
  - `test`: depends on `lint` and `$(BIN)` so lint always runs before `tests/run-tests.sh`.
  - `install` / `uninstall`: copy/remove `$(DESTDIR)$(PREFIX)/lib/geany/plugins/markdown.so`. `install` also copies any built `.mo` catalogs to `$(DESTDIR)$(PREFIX)/share/locale/<lang>/LC_MESSAGES/` and prints `load_plugins=true`, `custom_plugin_path=...`, `active_plugins=markdown.so` for both `geany.conf` and `session.conf`.
- **`install.sh`**: Bash `set -e`/`set -u`. Supports `--prefix` (default `$HOME/.local`), `--uninstall`, `--config-dir` (or `GEANY_CONFIG_DIR`, `$XDG_CONFIG_HOME/geany`, `~/.config/geany`), `--help`. Backs up files as `.bak.YYYYmmddHHMMSS` (falls back to `.PID` suffix on same-second collisions) and updates `[plugins]` via POSIX `awk` in both `geany.conf` and `session.conf` while preserving all other sections, keys, comments, and existing `active_plugins` tokens (de-duplicating `markdown.so`). Writes through temp files + `cat > file` to preserve inode and permissions, warns on running `pgrep -x geany` processes, and prompts for full Geany restart. All messages are in English.
- **CI (`.github/workflows/ci.yml`)**:
  - Job `core-cli-no-gtk` on `ubuntu-latest` installs only `build-essential` and `gettext` (no GTK/WebKit dev packages) and runs `make lint`, `make`, `make test`.
  - Job `plugin-with-gtk` on `ubuntu-latest` installs `libgtk-3-dev`, `libwebkit2gtk-4.1-dev`, `libgeany-dev`, `gettext` and runs `make lint` (now including `plugin/`), `make`, `make test`, `make plugin`, `make translations`.

## Known limitations

1. **TOC placement and legacy `[TOC]` semantics**: `--toc` fills `@@toc@@` and replaces body `[TOC]`; pure fragment output without `@@toc@@` only shows a TOC where `[TOC]` appears. Front matter `toc: false` only disables `MD_OPT_TOC` (leaving explicit body `[TOC]` working per document author's intent), whereas CLI `--no-toc` and plugin `toc=false` use `MD_OPT_NO_TOC` to suppress both. When `toc` is enabled with both `@@toc@@` and body `[TOC]` present, two TOC blocks appear (preserved compatibility behavior).
2. **TOC nesting across skipped levels**: `<ul>` nesting follows the historical markup pattern (`cur` level tracking). Large jumps like h1 directly to h3 without h2 produce adjacent nested `<ul>` elements (kept compatible with golden markup).
3. **Lightweight highlighter**: Token classes are limited to keywords, strings, and comments (`.tok-kw`/`.tok-str`/`.tok-com`) — not a full lexer. Multi-line strings, raw strings, nested block comments, hyphenated CSS property names, and Markdown constructs are approximated with simple rules.
4. **YAML front matter subset**: Only single-line `title:` and `toc:` scalars (optionally quoted) are parsed. Multi-line YAML blocks, arrays, and nested mappings are ignored. Explicit `--title` overrides front matter `title`.
5. **Proportional scroll sync**: Scroll sync maps editor first visible line / total lines to document scroll ratio, which is approximate when blocks have very different rendered heights (large tables, images, long code blocks).
6. **Link handling scope**: `mailto:` and other non-http schemes clicked in preview are ignored rather than opened externally (only `http(s)` opens via `gtk_show_uri*` per spec). Relative file links are intentionally ignored so the preview never navigates away.
7. **Zoom rounding**: Zoom steps accumulate in 0.1 increments from the current zoom level rounded to tenths and clamp to 0.5–3.0; arbitrary zoom levels set externally are snapped to the nearest 0.1 on the next keyboard step.
8. **Headless testing boundary**: This environment lacks GTK3/WebKitGTK/Geany development packages, so `make test` here lints `core/` and `cli/` and checks `plugin/` invariants statically (plus packaging and gettext tests). Full plugin runtime logic has additionally been exercised against real GLib/GObject with stub GTK/WebKit classes (85 runtime assertions including keyboard shortcuts, controller path, link policy decisions, zoom clamping and persistence, second init/cleanup cycle with zero GLib warnings, and gettext `zh_CN`/English switching), and `.so` linking was verified with stubs. Running `make lint` (with `plugin/`), `make plugin`, and `xclip -o -selection clipboard` on a machine with GTK3/WebKitGTK 4.1/Geany dev packages is covered by the CI `plugin-with-gtk` job and the manual steps above.
