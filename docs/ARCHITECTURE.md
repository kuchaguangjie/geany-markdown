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
   - `LangDef` supports keywords, line comment prefix, block comment delimiters, and flags `HL_KW_ICASE` (SQL), `HL_BACKTICK` (markdown), and `HL_DIFF_LINES` (diff). Languages and aliases (0.4.3 list; P36 adds lua/toml/ini/dockerfile in 0.4.4 — see 0.4.4 section):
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
| `[render]` | `theme` | `theme` | string (`light`/`dark`/`auto`) | `auto` | `viewer.c` `resolve_preview_theme` (explicit theme colors or auto from editor bg) |
| `[render]` | `gfm` | `gfm` | bool | `true` | `viewer.c` `viewer_render_opts` (`MD_OPT_GFM`) |
| `[render]` | `allow_html` | `allow-html` | bool | `false` | `viewer.c` `viewer_render_opts` (`MD_OPT_SAFE` inverted) |
| `[render]` | `scroll_sync` | `scroll-sync` | bool | `true` | `plugin.c` `scroll_sync_idle_cb` |
| `[render]` | `toc` | `toc` | bool | `true` | `viewer.c` `viewer_render_opts` (`MD_OPT_TOC` vs `MD_OPT_NO_TOC`) |
| `[render]` | `toc_depth` | `toc-depth` | int 1–6 | `2` | `viewer.c` `viewer_render_opts` (`MD_OPT_TOC_DEPTH(n)`, fallback `2`) |
| `[render]` | `custom_css` | `custom-css` | string (path) | `""` | `viewer.c` `load_user_css` (preview `@@css@@` and export `extra_css`) |
| `[render]` | `zoom` | `zoom` | double 0.5–3.0 | `1.0` | `viewer.c` `viewer_conf_zoom` and zoom shortcuts (`webkit_web_view_set_zoom_level`) |
| `[general]` | `template` | `template-file` | string | `""` (uses `template.html` beside config) | `viewer.c` `template_replace` (preview only) |
| `[view]` | `position` | `view-pos` | int 0/1 | `0` | `plugin.c` (sidebar vs message window notebook) |
| `[view]` | `font_name` etc. | `font-name` etc. | string/uint | `Serif`/`12`/`#ffffff` etc. | `viewer.c` `template_replace` font/color placeholders |

- **Defaults and explicit values (P11)**: `DEFAULT_CONF` writes `toc=true`, `toc_depth=2`, `zoom=1.0` for brand-new configs. Older `[render]` groups lacking `toc_depth` get `2`; if a user explicitly set `toc_depth=4` (1–6), `markdown_config_get_int` returns `4` and it is honored. Only out-of-range values fall back to `2`.
- **Preferences UI (`markdown_config_gui`)**: 13-row table using `GtkGrid` (via `markdown-gtk-compat.h`):
  - Rows 0–5: Position (radio buttons), Font, Code Font, BG Color, FG Color, Template.
  - Row 6: Theme (`light`/`dark` `GtkComboBoxText`), row 7: GFM check, row 8: Allow HTML check, row 9: Scroll Sync check.
  - Row 10: `Show TOC` check (`toc_check`), row 11: `TOC depth` `GtkSpinButton` range 1.0–6.0 step 1.0 digits 0 (`toc_depth_spin`), row 12: `Zoom` `GtkSpinButton` range 0.5–3.0 step 0.1 digits 1 (`zoom_spin`), row 13: `Custom CSS` file chooser + `Clear` button (`custom_css_button` inside an hbox, `on_custom_css_clear` calls `gtk_file_chooser_unselect_all`). Theme row uses `gtk_combo_box_text` with `_("Light")`, `_("Dark")`, `_("Follow editor")` (indices 0/1/2 map to `light`/`dark`/`auto`).
  - Labels use `gtk_label_set_xalign` and `gtk_box_new` (no deprecated `GtkMisc`/`gtk_hbox_new`), non-deprecated `G_DEFINE_TYPE_WITH_PRIVATE` (`markdown_config_get_instance_private`). The dialog `"response"` signal is connected with `g_signal_connect_object(..., G_CONNECT_SWAPPED)` so it auto-disconnects if `MarkdownConfig` is disposed first.
  - `on_dialog_response` on OK/APPLY collects widget values and calls `g_object_set` (`theme`, `gfm`, `allow-html`, `scroll-sync`, `toc`, `toc-depth`, `zoom`, etc.), cancels any pending save idle (`handle > 0`), and calls `markdown_config_save` immediately so `markdown.conf` is written synchronously.
- `markdown_config_set_double(conf, "zoom", z)` (used by zoom shortcuts) writes the keyfile directly and schedules the existing debounced idle save — it does not emit `notify`, avoiding reload loops during rapid zooming.

### Preview lifecycle and scrolling (P1, P3)

- `markdown_viewer_set_markdown` compares `text->str` and `enc` and returns early when unchanged. `queue_update` only schedules `g_idle_add` when `update_handle == 0`.
- `markdown_viewer_update_view` sets `update_handle = 0` at entry (and at end), never calls `g_source_remove` on its own running source, and returns `FALSE`. `markdown_viewer_update_now` removes a pending idle first and calls `update_view` synchronously (used by `on_document_save`).
- Scroll position restore is scheduled via `g_idle_add(restore_scroll_idle, self)` on `WEBKIT_LOAD_FINISHED` (`scroll_handle` deduplicated). All pending sources and signal handlers are cleaned up in `finalize` guarded by `> 0` / non-NULL checks.
- Scroll sync: `SCN_UPDATEUI` in `editor-notify` schedules a single `scroll_sync_idle_cb` idle which checks `scroll_sync`, preview visibility, current Markdown document and `sci`, computes `ratio = first_line / (line_count - 1)` clamped to `[0, 1]`, and calls `markdown_viewer_sync_scroll` → `webkit_web_view_evaluate_javascript` with `window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight))` (`g_ascii_formatd` for locale-independent decimals).

### Preview keyboard dispatch history (P7/P10/P15, superseded by P19)

In 0.4.2, preview handled plain `Ctrl+C`/`Ctrl+A` and `Ctrl+0`/`Ctrl+-`/`Ctrl+=` through webview bindings. Real-desktop testing showed Geany main-window accelerators intercepted those plain-Ctrl combinations. In 0.4.3 all preview shortcuts are unified under user-configurable `Ctrl+Shift` Geany plugin keybindings (see the P19 section above); the old non-Shift bindings have been removed. Context menu Copy/Clear behavior is described in the P20 section.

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
  - Job `plugin-with-gtk` on `ubuntu-latest` installs `libgtk-3-dev`, `libwebkit2gtk-4.1-dev`, `libgeany-dev`, `gettext` and runs `make lint && make test && make plugin` (and `make translations`).

## Architecture for 0.4.4 Additions (P32-P39)

### Shortcut defaults and registration (`plugin.c`, `viewer.c`, P32, P33)

- All six preview plugin keybindings (`KB_PREVIEW_COPY` .. `KB_PREVIEW_SEARCH`) are registered via `keybindings_register_plugin` with modifier mask `GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK` (Ctrl+Shift+Alt; `GDK_MOD1_MASK` is Alt in GDK3) and labels `_("Markdown Preview: ...")` (unchanged msgids so `.po` stays intact). Copy uses `GDK_KEY_c` (`Ctrl+Shift+Alt+C` — user confirmed manual `Ctrl+Shift+Alt+C` worked when `Ctrl+Shift+C` was stolen by a Geany factory binding). Search uses `GDK_KEY_f` with the same modifiers (`Ctrl+Shift+Alt+F` avoids Geany's `Ctrl+Shift+F` Find in Files).
- `markdown_viewer_handle_key` fallback now requires all three modifiers: `if (!(state & GDK_CONTROL_MASK) || !(state & GDK_SHIFT_MASK) || !(state & GDK_MOD1_MASK)) return FALSE;` and only excludes `GDK_SUPER_MASK | GDK_HYPER_MASK` (Alt is allowed). Neither Geany keybinding callbacks nor fallback call `gtk_widget_is_focus` or block editor keys.
- `plugin->info->name` is set to `"Markdown Preview"` so Geany Plugin Manager shows `Markdown Preview`, giving the exact preferences entry path `Tools -> Plugin Manager -> Markdown Preview -> Preferences` -> Geany calls `plugin->funcs->configure` (`md_plugin_configure`), which returns `markdown_config_gui` on the dialog and writes/saves on `"response"`. Module filename stays `markdown.so` (`active_plugins` uses filename). `theme` default `auto` unchanged from P21 and `md2html --theme light|dark|auto` supported.

### Copy button copy path and feedback (P34)

- Core `CODE_COPY_SCRIPT` (appended once when code blocks exist) installs a single capture-phase (`addEventListener('click', ..., true)`) delegated click listener on `.code-copy-btn` with `preventDefault()` + `stopPropagation()`.
- On click: finds enclosing `.code-block` and `<pre>`, reads `code.textContent` (pure code, button is outside `<pre>`), remembers `btn.__mdOrig` initial label once per button, and calls `doCopy(btn, txt)`:
  1. `try` posting `{cmd:'copy', text: txt}` to `window.webkit.messageHandlers.mdBridge` (`bridgeOk`). In plugin preview `on_md_bridge_message` decodes `"text"` and calls `gtk_clipboard_set_text` on `GDK_SELECTION_CLIPBOARD`.
  2. Also runs `legacyCopy(txt)` (hidden fixed `<textarea>` offscreen + `select()` + `document.execCommand('copy')` returning boolean), returning `domOk`.
  3. If `bridgeOk || domOk`, immediately `feedback(btn, true)` (synchronous `Copied!` — no waiting on promises). Otherwise if `navigator.clipboard.writeText` exists uses its `.then` success/failure callbacks; otherwise `feedback(btn, false)`.
- `feedback(btn, ok)` sets label `L.ok` (`Copied!`) or `L.e` (`Copy failed!`), toggles `.code-copy-ok` (green themed) or `.code-copy-err` (red themed) classes in both `LIGHT_CSS`/`DARK_CSS` (`pointer-events: auto` and `z-index: 3` on `.code-copy-btn`), clears any previous timer on `btn.__mdTimer` and sets a 2000 ms `setTimeout` restoring `btn.__mdOrig` and removing both feedback classes.
- `labels()` returns `window.__mdCopyLabels` when defined else `{d:'Copy',ok:'Copied!',e:'Copy failed!'}`. Plugin `inject_preview_interactive` prepends `window.__mdCopyLabels={d:"...",ok:"...",e:"..."}` (escaped via `js_quote_fragment` from `_('Copy')`, `_('Copied!')`, `_('Copy failed!')`) inside the body script area and also replaces initial `<button...>Copy</button>` text in preview HTML with localized `_('Copy')` via `local_replace_all`. New msgids added to `po/zh_CN.po` (Simplified Chinese translations for Copied! and Copy failed!).

### Editor Join Lines (`plugin.c`, `core/markdown_render.c`, P35)

- Registration: `keybindings_register_plugin(plugin, KB_EDITOR_JOIN_LINES, GDK_KEY_j, GDK_CONTROL_MASK, on_kb_shortcut, "markdown_editor_join_lines", _("Markdown Preview: Join Lines"))` (enum value appended before `KB_PREVIEW_COUNT`, existing IDs unchanged).
- `on_kb_shortcut` case `KB_EDITOR_JOIN_LINES` directly returns `handle_editor_join_lines()` — returning **`FALSE`** for non-Markdown lets Geany continue to its default `Ctrl+J` handling, fulfilling "do not intercept on other filetypes".
- `is_markdown_for_join(doc)`: requires `DOC_VALID(doc)`; with a filename, extension after last `.` must `g_ascii_strcasecmp` equal `.md` or `.markdown` (files without extension allowed only when `file_type->name` is `"Markdown"`); unnamed buffers require Markdown filetype.
- `handle_editor_join_lines`:
  - Reads `SCI_GETCHARACTERPOINTER`, `SCI_GETSELECTIONSTART`, `SCI_GETSELECTIONEND`, `SCI_GETLINECOUNT`.
  - No selection (`sel_start == sel_end`): `first_line = SCI_LINEFROMPOSITION(sel_start)`; if `first_line >= line_count - 1` returns `TRUE` with zero edits (last-line no-op); else `last_line = first_line + 1`.
  - With selection: `lo`/`hi` min/max bounds, `last_probe = hi - 1` (when `hi > lo`), `last_line = line_of(last_probe)` — naturally excludes next line if `sel_end` is at its column 0 start (the newline byte belongs to the previous line).
  - `start_pos = SCI_POSITIONFROMLINE(first_line)`, `end_pos = SCI_GETLINEENDPOSITION(last_line)` (excludes trailing newline). Calls `md_join_lines_text(src + start_pos, end_pos - start_pos, &joined_len)`.
  - `md_join_lines_text` splits span on `\n` (stripping trailing `\r`), strips trailing `' '`/`'\t'` from every line and also leading `' '`/`'\t'` for line index > 0, appends non-empty parts separated by single `' '` (skipping blank parts), writes `out_len` and returns malloc buffer.
  - Replaces target range `[start_pos, end_pos)` via `SCI_BEGINUNDOACTION` / `SCI_SETTARGETSTART` / `SCI_SETTARGETEND` / `SCI_REPLACETARGET` (length `joined_len`) / `SCI_ENDUNDOACTION`, collapses selection to `start_pos + joined_len` via `SCI_SETSEL`, updates viewer markdown text via `markdown_viewer_set_markdown` for preview refresh, frees buffer and returns `TRUE`.

### Additional languages (`core/markdown_render.c`, P36)

- Added `lua` (`line_comment = "--"`, `block_start = "--[["`, `block_end = "]]"`), `toml` (`#` comment, `true/false`), `ini` (`;` comment, boolean keywords `yes/no/on/off/true/false`), `dockerfile`/`docker` (`#` comment, `HL_KW_ICASE` instruction keywords) to `LANGS` (now 41 entries = 24 language families with aliases).
- `highlight_code` checks **block comments before line comments** so Lua `--[[ ... ]]` is matched as a block comment rather than swallowed as a `--` line comment; for languages with distinct prefixes (`//` vs `/*`) behavior is unchanged. All emit only `tok-kw`/`tok-str`/`tok-com` spans.

### Reverse scroll sync and anti-loop (`plugin.c`, `viewer.c`, `conf.c`, P37)

- `conf.c`: `[render]` `scroll_sync_back` boolean (default `TRUE` in `DEFAULT_CONF`, `markdown_config_get_bool`/`set_bool`, GObject property `scroll-sync-back`, Preferences row 14 `Preview Scroll Sync` check button `scroll_back_check` -> `scroll_back_on` in `on_dialog_response`; table now 15 rows). Existing `scroll_sync` untouched.
- Preview JS: a dedicated `scroll` listener sends `{cmd:'preview-scroll', ratio}` via `mdBridge` every ~90 ms (with trailing timeout coalescing), skipping when `window.__mdSuppressPreviewScroll` is set. Ratio is `pageYOffset / (scrollHeight - innerHeight)` clamped to `[0, 1]`.
- C handler `handle_preview_scroll_to_editor`:
  - Checks `markdown_config_get_bool(conf, "scroll_sync_back", TRUE)` first (off returns immediately).
  - Monotonic ms timestamps (`g_get_monotonic_time()/1000`): ignores events within **200 ms** after `last_prog_preview_ms` (set by `markdown_viewer_sync_scroll`); throttles to one accepted move per **60 ms** (`last_rev_sync_ms`).
  - Maps `ratio` to `target_doc = round(ratio * (line_count - 1))` and compares with current `SCI_DOCLINEFROMVISIBLE` first visible line — skips if within ±1 line (no micro-jitter fighting). Otherwise converts via `SCI_VISIBLEFROMDOCLINE` (ifdef guard) and calls `SCI_SETFIRSTVISIBLELINE`, then records `last_rev_sync_ms = now_ms`.
- Reverse guard in `markdown_viewer_sync_scroll` (editor → preview): if `now_ms - last_rev_sync_ms < 150` it returns early without emitting JS; otherwise sets `last_prog_preview_ms = now_ms` and emits:
  `window.__mdSuppressPreviewScroll=true;var ratio = ...; window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight));setTimeout(function(){window.__mdSuppressPreviewScroll=false;}, 150);`
  (preserving the exact `window.scrollTo` expression). This forms a two-sided guard that breaks both directions of echo loops.

### CLI local preview server (`cli/md2html.c`, P38)

- Pure libc / POSIX sockets (`sys/socket.h`, `netinet/in.h`, `arpa/inet.h`, `sys/select.h`, `signal.h`, `unistd.h`) — compiles with `-std=gnu99 -Wall -Wextra -Wpedantic -Werror` zero warnings and links with existing libc command in `Makefile`.
- `run_serve`:
  - `socket(AF_INET, SOCK_STREAM, 0)` with `SO_REUSEADDR` set (fast restart across TIME_WAIT; still fails bind on active listeners).
  - `sockaddr_in` with `sin_family = AF_INET`, `sin_addr.s_addr = htonl(INADDR_LOOPBACK)` (never wildcard) and `sin_port = htons(port)`. `bind` failure prints `cannot bind to 127.0.0.1:PORT: strerror(errno)` to stderr, closes fd and returns **1**. `listen` failure returns 1.
  - `serve_set_sigint_flag` installs `SIGINT`/`SIGTERM` handlers via `sigaction` setting only `static volatile sig_atomic_t g_serve_stop` and ignores `SIGPIPE`.
  - Prints `Serving on http://127.0.0.1:%d/` and `fflush(stdout)`.
  - Loop `while (!g_serve_stop)` uses `select(lfd + 1, &rfds, ..., 200 ms timeout)` — `EINTR` continues, timeout wakes to re-check `g_serve_stop` → returns `0` on Ctrl+C within ~200 ms. Accepts one connection at a time, sets `SO_RCVTIMEO`/`SO_SNDTIMEO` 2 s on client socket, handles HTTP and `close(cfd)`.
- `handle_client_conn`: reads headers up to 16 KB or `

` (bounded loop, `EINTR` retry unless stopping), parses request method/path and strips query `?...`.
  - `/__md_version` (and `/__version` alias): fresh `read_file` of input and FNV-1a 64-bit hex string (`content_version_hex`) as `text/plain; charset=utf-8` (`503`/unavailable token if file temporarily unreadable). Query strings `?t=...` stripped before routing.
  - `/` and `/index.html`: `render_for_server` reads input fresh and calls `md_render_document_ex` (full standalone document with CLI options/theme/template/CSS — cache inside core handles identical content) and inserts a small `<script>` before `</body>` polling `/__md_version?t=...` via `XMLHttpRequest` every 700 ms, reloading only when version token changes and updating stored token `v` first. The script embeds the exact version of the content just rendered so first poll never reloads spuriously. Transient input read failure returns `503 Service Unavailable` without crashing server.
  - Other paths → `404 Not Found`; non-GET/HEAD → `405 Method Not Allowed`. All responses include `Cache-Control: no-store`, `Connection: close`, exact `Content-Length`, and support `HEAD` (headers only). `send_all_bytes` loops on partial writes with `MSG_NOSIGNAL` (ifdef) and `EINTR` retry.
- `main` parses `--serve PORT` strict integer 1–65535 (`strtol` with full-string check) and after parsing validates `input_path != NULL` and not combined with `--out` or `--watch` (violations exit `2`), then calls `run_serve` and returns its exit status.

### Tooling and test extensions (P39)

- `tests/test-core-extra.c`: grew from 25 to **43** deterministic `CHECK` assertions by adding P34 feedback string/CSS assertions, five `md_join_lines_text` cases (single space, indent/blank lines, all blank, single line, CRLF), eight per-language `tok-kw` assertions (`ruby`, `kotlin`, `swift`, `php`, `lua`, `toml`, `ini`, `dockerfile`), Lua block comment `tok-com` check, and `--no-highlight` on new languages. `make bench` and `verify-behavior.sh` and `run-tests.sh` run this binary so all suites cover these new unit cases.
- `tests/test-serve.py` (stdlib Python3 only): tests argument exit codes (5 cases), real server startup and stdout address line, root full HTML + reload script, version endpoint, live file edit reflected in `/` HTML and changed version token, 404 then healthy `/`, occupied port non-zero exit with bind error, and `SIGINT` exit code `0`. Uses `TemporaryDirectory` and `finally` kill/wait guards so no process or temp files survive. Prints deterministic `SERVE CHECKS PASSED: 14`. Run by both `run-tests.sh` and `verify-behavior.sh` (its check count is added into `verify-behavior.sh`'s deterministic `shell_pass`).
- `make demo` (`tests/demo.sh`): now generates 8 `.md` inputs (original 7 plus `search-target.md` with search keywords) and a `custom.css`, renders **13 HTML files** into `<out>/html/` (the previous 10 plus `tables-custom-css.html`, `theme-auto.html`, `search-target.html`), asserts exact counts (`files_rendered=13`, `corpus_files=8`), verifies custom CSS marker, light `#ffffff` vs dark `#0d1117` vs CLI auto `#ffffff` colors, search keyword presence, `Copied!`/`Copy failed!`/`code-copy-ok` strings, plugin `md-searchbar`/`mdPreviewSearchOpen` presence, and compiles/runs a tiny C program calling `md_join_lines_text` printing two real Join Lines sample strings (`alpha beta`, `first line second line third line`). Deterministic summary `DEMO SUMMARY: files_rendered=13 fail=0 corpus_files=8 features=11` is compared identically across `make verify` runs.
- `make verify` (`tests/verify.sh`): same two independent from-scratch runs comparing deterministic `VERIFY RUN k SUMMARY` strings (now with updated `make test` pass count, `behavior_shell` count and `behavior_core_unit=43`, plus `make test` itself running `test-serve.py`), `make bench`, extended `make demo`, `make dist` (`geany-markdown-0.4.4.tar.gz` extracted and rebuilt with `make lint` + `make`), and `make translations`. All pass counts and flags in summaries are deterministic; wall-clock ms are printed as info only outside the compared strings.
- CI: `core-cli-no-gtk` job (no GTK installed) runs `make lint`, `make`, `make test`, `make bench`, `make demo` (covers all new CLI/unit/serve tests); `plugin-with-gtk` job installs `libgtk-3-dev libwebkit2gtk-4.1-dev libgeany-dev gettext` and runs `make lint && make test && make plugin` plus `make verify` and `make translations`.

## Architecture for 0.4.3 Additions (P19-P31)

### Preview keybindings via Geany (`plugin.c`, P19)

Geany's main-window plain-Ctrl accelerators intercept keys before composite WebView widgets reliably see them, and focus-based discrimination failed. Therefore:
- `md_plugin_init` calls `keybindings_register_plugin` for six actions with `GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK` (Ctrl+Shift+Alt as of 0.4.4; two-modifier Ctrl+Shift in 0.4.3 had conflicts) defaults and labels starting with `Markdown Preview: ` so they appear in Geany's Keybindings preferences and can be rebound by users:
  - `KB_PREVIEW_COPY` (`GDK_KEY_c`): Copy selection
  - `KB_PREVIEW_SELECT_ALL` (`GDK_KEY_a`): Select all
  - `KB_PREVIEW_ZOOM_IN` (`GDK_KEY_plus`): Zoom in
  - `KB_PREVIEW_ZOOM_OUT` (`GDK_KEY_minus`): Zoom out
  - `KB_PREVIEW_ZOOM_RESET` (`GDK_KEY_0`): Reset 1:1
  - `KB_PREVIEW_SEARCH` (`GDK_KEY_f`): Search preview
- Two menu commands (`KB_PREVIEW_MENU_REFRESH`, `KB_PREVIEW_MENU_TOGGLE_POS`, P29) are also registered with default key `0` (unassigned) so users can bind them without stealing defaults.
- All keybinding callbacks point to `on_kb_shortcut(guint keyid)` (`GeanyKeyCallback`), which acts on `g_viewer` through viewer action methods (`markdown_viewer_do_copy`, `..._select_all`, `..._zoom_in/out/reset`, `..._open_search`, `do_refresh_now`, `do_toggle_pos`) and returns `TRUE` for handled IDs. They do not discriminate by focus — combos are deliberately distinct from editor shortcuts, and editor `Ctrl+C`/`Ctrl+A` are never touched.
- The webview-local `key-press-event` / `GtkEventControllerKey` bindings remain attached only to the preview webview as fallback, but `markdown_viewer_handle_key` now requires `GDK_CONTROL_MASK`, `GDK_SHIFT_MASK` and (since 0.4.4) `GDK_MOD1_MASK` (`if (!(state & GDK_CONTROL_MASK) || !(state & GDK_SHIFT_MASK) || !(state & GDK_MOD1_MASK)) return FALSE;`), so non-Shift bindings are completely removed.
- Context menu items are appended in exact order `Copy`, `Copy as Plain Text`, `Select All`; `ctx_copy_item` and `ctx_copy_plain_item` are set insensitive when no selection (`has_sel` false), while `ctx_select_all_item` stays sensitive.

### Theme three-state and color enforcement (P21)

- `theme` values: `light`, `dark`, `auto` (default `auto` in `DEFAULT_CONF`, `PROP_THEME` param spec, `get_property`/`set_property` normalization, and `viewer.c` `markdown_config_get_str(conf, "theme", "auto")`).
- `resolve_preview_theme` returns `MD_THEME_DARK`/`MD_THEME_LIGHT`: explicit `light`/`dark` map directly; `auto` computes `editor_bg_luminance` from `SCI_STYLEGETBACK` (`STYLE_DEFAULT`) with symmetric weights `(206*r + 588*g + 206*b)/1000` (robust to RGB/BGR ordering) and threshold `140` (fallback to parsed `[view] bg_color` hex luminance if `sci` unavailable).
- `viewer_render_opts` returns the resolved concrete `MD_THEME_*` int for both preview and export, so export via `md_render_document_ex` gets exact `light`/`dark` CSS. CLI `--theme auto` maps to `MD_THEME_LIGHT` since `md2html` has no editor.
- `template_replace(self, int theme, ...)` fixes the light-appears-dark bug by:
  1. Building `@@css@@` from `md_theme_css(theme)` plus `html, body { background-color: <theme_bg> !important; color: <theme_fg> !important; }` plus any custom CSS;
  2. Replacing `@@bg_color@@` with `#ffffff` (light) or `#0d1117` (dark) and `@@fg_color@@` with `#000000` or `#e6edf3` — **never** `[view]` `bg_color`/`fg_color` (those `[view]` strings are only freed). Font family/size placeholders still come from `[view]`.
- Auto-theme synchronization: `markdown_viewer_get_html` stores `self->priv->applied_theme = resolved_theme`. `markdown_viewer_check_auto_theme` runs only when mode is `auto` and calls `markdown_viewer_update_now` only if current resolved theme differs from `applied_theme`. `plugin.c` calls it on document signals (activate/open/new/reload) and in `scroll_sync_idle_cb` (which already runs throttled on editor `SCN_UPDATEUI`, catching editor color scheme changes without timer polling).

### Preview-only HTML augmentation (`viewer.c`, P22/P24/P25)

`markdown_viewer_get_html` runs core fragment + `template_replace` then applies two preview-only wrappers (neither affects `markdown_viewer_get_export_html` or `md2html` goldens):
1. `inject_preview_search` inserts `<div id="md-searchbar" ... hidden>` after `<body ...>` and appends `<style>` and `<script>` before `</body>`:
   - Search CSS defines fixed bar layout, theme-specific bar bg/fg, `mark.md-search-hit` (`#ffe066` bg) and `.md-search-current` (`#ff922b` bg + outline), and `.md-search-nomatch` rules (red input border/background and red `.md-search-count`) plus `[hidden] { display: none !important }` so hiding is reliable despite flex layout.
   - Search JS exposes `window.mdPreviewSearchOpen` (unhides bar, sets `body.style.paddingTop`, focuses/selects input, runs search) and `window.mdPreviewSearchClose` (unwraps every `<mark>` back into text nodes, normalizes body, hides bar, clears no-match class and padding).
   - `runSearch()` snapshots matching text nodes via `TreeWalker` (`NodeFilter.SHOW_TEXT`, rejecting `#md-searchbar`, `<script>`, `<style>` and existing marks) before mutating DOM, wraps non-overlapping case-insensitive matches in `<mark>` elements, and `showCurrent()` updates `<current> / <total>` (or `0 / 0` with `.md-search-nomatch` when query non-empty and zero matches).
   - `keydown` on input handles `Enter` (`shiftKey` → previous, else next) and `Escape` (`Esc` alias handled too) with `preventDefault()` and `stopPropagation()` so Geany never sees them. Buttons wire to `nextHit`/`prevHit`/`close`.
2. `inject_preview_interactive` appends task-list writeback and TOC active-section scripts:
   - Tasks: finds GFM task checkboxes (`input.task-list-item-checkbox` or inside `li.task-list-item`), removes `disabled`, tags them with sequential `data-md-task-idx`, and on `change` posts `{cmd:'task', index: ti, checked: !!this.checked}` over `window.webkit.messageHandlers.mdBridge`.
   - Scroll-spy: builds pairs of `nav.toc a[href^="#"]` and their target elements (`decodeURIComponent` of fragment in try/catch), `updateActive` picks the last heading with `getBoundingClientRect().top <= 110` (defaulting to first at top) and `markLink` applies `.md-toc-active` + `aria-current` only to that link. Runs on `window` `'scroll'` via rAF throttling and on TOC link `click`. Anchor clicks themselves continue through P14 `decide-policy` (JS scroll, no page reload).

### Native bridge and task writeback (P23, P24)

- `markdown_viewer_new` obtains `webkit_web_view_get_user_content_manager`, calls `webkit_user_content_manager_register_script_message_handler(um, "mdBridge")` and connects detailed signal `"script-message-received::mdBridge"` to `on_md_bridge_message`. `finalize` disconnects (guarded `> 0` and `um != NULL`) and unregisters the handler.
- JS posts strings (`JSON.stringify(obj)`); C converts `JSCValue*` via `jsc_value_to_string` and extracts flat JSON fields using small local parsers (`json_get_str_field` handling `\"`, `\\`, `\n`, `\t`, `\uXXXX` etc., `json_get_int_field` via `strtol` with bounds, `json_bool_value` for `true`/`false`). No external JSON library needed.
- `cmd == "copy"`: writes decoded `"text"` to system clipboard via `gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), text, -1)` (makes `xclip -o` work reliably in preview).
- `cmd == "task"` → `handle_task_toggle(self, index, checked)`:
  - Guards index range and validates `document_get_current()` is a valid Markdown `GeanyDocument` with `editor->sci`.
  - Walks `SCI_GETCHARACTERPOINTER` lines, matching GFM task pattern (`-`/`*`/`+`, space, `[` + `' '`/`'x'`/`'X'` + `]`, boundary space/EOL) via `match_task_line` which returns byte offset of the inner character (`b + 1` — all preceding chars ASCII so byte offset exact). Tracks task ordinal separately from line number.
  - When ordinal matches, computes `pos = SCI_POSITIONFROMLINE(line_no) + bracket_off` and performs a single-char target replacement inside `SCI_BEGINUNDOACTION`/`SCI_ENDUNDOACTION` (`SCI_SETTARGETSTART`, `SCI_SETTARGETEND`, `SCI_REPLACETARGET` length 1 with `'x'` or `' '`), so editor Ctrl+Z undoes it in one step and cursor position is untouched.
  - Reads updated text and calls `markdown_viewer_set_markdown` + `markdown_viewer_update_now` for immediate preview refresh. If ordinal not found (document changed or stale click), returns without modifying anything.

### Core code Copy buttons (P23, `core/markdown_render.c`)

`render_code_blocks` now wraps **every** `<pre><code>` block in `<div class="code-block">...` and appends `<button type="button" class="code-copy-btn">Copy</button>` after `</pre>` (so outside `<pre>`):
- Labeled blocks also contain `<div class="code-lang">LANG</div>` before `<pre>`; unlabeled blocks omit `code-lang`.
- When at least one code block was emitted, one `CODE_COPY_SCRIPT` is appended once at the end of the fragment. It installs a single guarded (`window.__mdCodeCopyBound`) delegated `click` listener on `.code-copy-btn`: finds enclosing `.code-block` and its `<pre>`/`code`, reads `textContent`, then posts `{cmd:'copy', text: txt}` to `mdBridge` when available (plugin preview native clipboard), otherwise uses `navigator.clipboard.writeText` with textarea + `execCommand('copy')` fallback (works in exported HTML opened in a browser).
- `.code-copy-btn` CSS with light/dark colors and `position: absolute; top: 3px; right: 6px` is in both `LIGHT_CSS` and `DARK_CSS`, and `.code-lang` reserves right padding so label and button do not overlap.

### GFM polish passes (P27, `core/markdown_render.c`)

After `add_heading_ids` and before TOC placeholder replacement:
1. `polish_table_alignment` scans `<th align="` and `<td align="` tags (`find_tag_end` starting before the `align=` opening quote so quote state is correct) and, when no `style=` exists, inserts ` style="text-align: <val>"` before `>` while keeping `align="<val>"`. Unaligned columns have no `align` and are left unchanged (existing `07-table.html` golden unchanged).
2. `polish_footnote_ids` collects all `id="..."` values (`counts`), finds `<li id="...">` tags whose id is duplicated anywhere (`count > 1` or repeated `<li>`), assigns fresh `-2` suffixes via parallel `old_list`/`new_list` arrays, and rewrites `<li id="OLD">` plus `href="#OLD" id="fnref-` reference links so `<li>` ids never collide with heading slugs like `fn-1`.
3. `polish_fnref_ids` de-duplicates `<a>` `id="fnref-..."` values colliding with other ids (e.g. heading `# fnref-1-1`), rebuilding each colliding `<a>` tag in place and rewriting matching `href="#OLD" class="footnote-backref"` links in the same positional tag pass (fast path returns `strdup(html)` when there are no duplicates, keeping `11-footnote.html` byte-identical).

### Render cache and slug hash table (P28, `core/markdown_render.c`)

- `SlugSet` is an open-addressing hash table (FNV-1a 64-bit hash, power-of-two buckets starting at 512, grows at load factor 0.5 via linear probing rehash). Each slot stores `key` and `next_k`. `slugset_alloc_candidate(base)`:
  - Unused `base`: insert `base` (`next_k = 2`), candidate = `base`.
  - Existing `base`: start `k = slot->next_k`, probe `base-k` until free (only cross-collisions advance `k`), insert candidate, then **re-find** `base` slot (in case insert rehashed) and set `next_k = k + 1`.
  - Amortized O(1) per heading even for 3000 identical titles (which produce `dup` ... `dup-3000` verified by unit tests).
- Cache: fixed 8-slot array `g_cache` of `MdCacheEntry` with `used`, `kind` (`1` fragment / `2` document), `age` (LRU clock), deep-copied input key fields (`text`+`len`, `opts`, `theme`, `title`, `tmpl`, `css` — normalized `NULL`/`""` for optional strings), deep-copied `html` and `toc` (with `toc_nonnull` flag).
  - `md_render_html_ex` and `md_render_document_ex` are thin cache wrappers around `render_html_ex_uncached` / `render_document_ex_uncached` (old implementations unchanged inside).
  - Hit path: `strdup(e->html)` (and `strdup(e->toc)` when requested) returned as fresh caller-owned buffers (no aliasing/double-free), updates `age` and `g_cache_hits`. On OOM during `strdup` it falls through to a fresh uncached render.
  - Miss path: increments `g_cache_misses`, renders uncached, and on success stores deep copies into a free slot or the least-recently-used slot (`cache_store` builds a temporary entry first, freeing/rolling back on partial OOM so no half-initialized entries enter the cache). Cache stores nothing on render failure (`html == NULL`).
  - `md_render_cache_clear()` frees all slots and resets clock and hit/miss counters to 0.

### Custom CSS data flow (P26)

- `load_user_css` reads `markdown_config_get_str(conf, "custom_css", "")`; empty → `NULL`; unreadable → `g_warning` with path and `GError` message and returns `NULL` (rendering continues).
- Preview `template_replace` appends non-empty CSS after theme CSS and theme enforcement rule inside `@@css@@` (layered over theme; template `@@bg_color@@`/`@@fg_color@@` still theme values).
- Export `markdown_viewer_get_export_html` sets `extra_css = (user_css && user_css[0]) ? user_css : NULL`, calls `md_render_document_ex(..., NULL, NULL, opts, theme, extra_css)` on a single line and frees `user_css` with `g_free` (`md_render_document_ex` copies `extra_css` internally). Thus with custom CSS set, export equals `md2html --standalone ... --css <file>` byte-for-byte; without custom CSS it equals CLI without `--css`.

### Tools menu commands (P29)

- Tools menu items created in `md_plugin_init` with `_()` labels `Refresh Markdown Preview` and `Toggle Preview Position (Sidebar / Message Window)`, connected via `"activate"` to `on_refresh_menu_activate` / `on_toggle_pos_menu_activate` calling `do_refresh_now` / `do_toggle_pos`.
- `do_refresh_now` runs `update_markdown_viewer` + `markdown_viewer_update_now` (immediate refresh bypassing idle debounce).
- `do_toggle_pos` reads `view-pos`, flips Sidebar ↔ Message Window via `markdown_config_set_view_pos` (GObject `set_property` updates `position` in keyfile and emits `notify::view-pos` which moves `g_scrolled_win` between notebooks through `on_view_pos_notify`), then calls `markdown_config_save` immediately. Preferences reads `view-pos` on next open so UI and config stay consistent.
- Menu pointers are destroyed and nulled in `md_plugin_cleanup` like `g_export_html`. Both menu commands have `keybindings_register_plugin` entries (default key `0`, mods `0`) dispatching through `on_kb_shortcut`.

## Verification, Benchmark, Demo and Dist Tooling (P31)

- `tests/test-core-extra.c` (pure libc, linked only with core and md4c): normal mode runs a fixed set of `CHECK` assertions (25 deterministic assertions covering cache clear/hit/miss/caller-ownership/`toc_out` caching, opts/theme/extra_css key separation, legacy API passthrough, LRU eviction over 12 entries with 8 slots, table alignment styles, footnote unique IDs/backlinks, and 3000 repeated-heading `dup` ... `dup-3000` dedup with zero duplicate ids). Prints `CORE UNIT ASSERTIONS PASSED: 25` and exits non-zero on any failure. `--timing FILE` mode measures cold vs cached document render (`clock_gettime(CLOCK_MONOTONIC)`), verifies byte-identical output and cache hit counters, and prints timing numbers.
- `make bench` (`tests/bench.sh`): generates `bench-1mb.md` (2000 `## Section i` headings, ~1.14 MB) and `bench-dup.md` (2000 identical `## Repeated Title` headings), times three cold renders with `date +%s%N` asserting every run `< 1500 ms`, times `--out` render and duplicate-title render, runs the unit test binary and cache timing mode, and prints deterministic `BENCH SUMMARY` and `BENCH RESULT: PASS`.
- `make demo` (`tests/demo.sh`): creates 7 input files in `<out>/inputs/` (empty, large ~1 MB, 2000 headings, aligned tables, tasks, footnotes with collision, polyglot/multilingual code blocks), renders 7 main HTML files plus dark-theme, no-highlight and `--out` variants (10 HTML files total) into `<out>/html/` (`mktemp -d` or `DEMO_OUT_DIR`), checks content markers and absence of unreplaced `@@` placeholders, prints per-file byte/time lines and deterministic `DEMO SUMMARY: files_rendered=10 fail=0 corpus_files=7` plus `DEMO RESULT: PASS`. Leaves output directory on disk for inspection (path printed as `DEMO OUT DIR`).
- `make dist` (`tests/make-dist.sh [VERSION]`, `DIST_DIR` env override): stages via `tar` excluding `./bin`, `./build`, `./.git`, `./locale`, `*.tar.gz`, coverage files into `geany-markdown-<VERSION>/`, archives `geany-markdown-<VERSION>.tar.gz`, and verifies archive listing has no `bin`/`build`/`.git` path components and contains all required source files.
- `make verify` (`tests/verify.sh`): runs the whole pipeline twice in two separate `mktemp -d` source trees copied via `tar` excluding build artifacts: `make lint`, `make`, `make test` (parses `pass=N fail=0`), `tests/verify-behavior.sh` (deterministic shell + core unit assertion counts covering P19–P30), `make bench`, `make demo` (into per-run temp dir), `make dist` into per-run temp dir followed by extracting the tarball into another temp dir and running `make lint && make` from the extracted source, and `make translations` when `msgfmt` is available. Produces a canonical `VERIFY RUN k SUMMARY:` string containing only deterministic fields (pass counts, fail=0, PASS flags, deterministic demo file count, i18n status), compares Run 1 and Run 2 strings with exact equality, and prints `VERIFY RESULT: PASS` (exit 0) or exits non-zero.
- `make coverage` (`tests/coverage-core.sh`): builds core with `--coverage` into a temp dir and runs a broad deterministic CLI flag matrix, stdin edge-case corpus and a C driver over `md_render_html`/`_ex`/`md_render_document`/`_ex` (supporting `CASES_DIR` override so baseline and new code can be measured with the exact same input corpus). Prints `Lines executed:XX.XX% of N` from `gcov` and `CORE_LINE_COVERAGE=XX.XX% of N lines`. Numbers and methodology are recorded in `docs/VERIFICATION.md`.

## Known limitations

1. **TOC placement and legacy `[TOC]` semantics**: `--toc` fills `@@toc@@` and replaces body `[TOC]`; pure fragment output without `@@toc@@` only shows a TOC where `[TOC]` appears. Front matter `toc: false` only disables `MD_OPT_TOC` (leaving explicit body `[TOC]` working per document author's intent), whereas CLI `--no-toc` and plugin `toc=false` use `MD_OPT_NO_TOC` to suppress both. When `toc` is enabled with both `@@toc@@` and body `[TOC]` present, two TOC blocks appear (preserved compatibility behavior).
2. **TOC nesting across skipped levels**: `<ul>` nesting follows the historical markup pattern (`cur` level tracking). Large jumps like h1 directly to h3 without h2 produce adjacent nested `<ul>` elements (kept compatible with golden markup).
3. **Lightweight highlighter**: Token classes are limited to keywords, strings, and comments (`.tok-kw`/`.tok-str`/`.tok-com`) — not a full lexer. Multi-line strings, raw strings, nested block comments, hyphenated CSS property names, and Markdown constructs are approximated with simple rules.
4. **YAML front matter subset**: Only single-line `title:` and `toc:` scalars (optionally quoted) are parsed. Multi-line YAML blocks, arrays, and nested mappings are ignored. Explicit `--title` overrides front matter `title`.
5. **Proportional scroll sync**: Scroll sync maps editor first visible line / total lines to document scroll ratio, which is approximate when blocks have very different rendered heights (large tables, images, long code blocks).
6. **Link handling scope**: `mailto:` and other non-http schemes clicked in preview are ignored rather than opened externally (only `http(s)` opens via `gtk_show_uri*` per spec). Relative file links are intentionally ignored so the preview never navigates away.
7. **Zoom rounding**: Zoom steps accumulate in 0.1 increments from the current zoom level rounded to tenths and clamp to 0.5–3.0; arbitrary zoom levels set externally are snapped to the nearest 0.1 on the next keyboard step.
8. **Headless testing boundary**: This environment lacks GTK3/WebKitGTK/Geany development packages, so `make test` here lints `core/` and `cli/` and checks `plugin/` invariants statically (plus packaging and gettext tests). Full plugin runtime logic has additionally been exercised against real GLib/GObject with stub GTK/WebKit classes (143 runtime assertions including keyboard shortcuts, controller path, link policy decisions, zoom clamping and persistence, second init/cleanup cycle with zero GLib warnings, and gettext `zh_CN`/English switching), and `.so` linking was verified with stubs. Running `make lint` (with `plugin/`), `make plugin`, and `xclip -o -selection clipboard` on a machine with GTK3/WebKitGTK 4.1/Geany dev packages is covered by the CI `plugin-with-gtk` job and the manual steps above.
