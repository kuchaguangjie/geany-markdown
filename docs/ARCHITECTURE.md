# ARCHITECTURE

```
                ┌─────────────────────────────────────────────────────────┐
  plugin/*.c ──▶│  core/markdown_render.c（纯 libc）                         │◀── cli/md2html.c
  (GTK/WebKit)  │  parse_front_matter（剥离 front matter，提取 title / toc）  │    (无界面，测试入口)
                │  md_render_html_ex() / render_html_internal()              │
                │    md4c-html -> sanitize_javascript -> add_heading_ids     │
                │    -> build_toc_html(toc_depth) / [TOC] 替换 -> highlight │
                │  md_render_document_ex()  套模板/主题/css/标题转义          │
                └───────────────┬─────────────────────────────────────────┘
                                │ md_html()
                        vendor/md4c (md4c + md4c-html，未改动)
```

## 分层约定

- `vendor/md4c/` 是第三方源码，**不要修改**；方言/扩展通过解析器 flags 传。
- `core/` 不依赖 glib/gtk/geany，只用 libc，返回 `malloc` 字符串（`md_render_free` 释放）。旧 API `md_render_html` / `md_render_document` 签名与默认行为保持不变。

### core 渲染管线

1. **YAML front matter（`parse_front_matter`）**：在 `md_render_html_ex` 与 `md_render_document_ex` 入口各解析一次（内部 `render_html_internal` 只渲染已剥离的正文，不重复解析，避免正文开头恰好又是 `---` 时被二次剥离）。仅当首行（允许 UTF-8 BOM 与行尾空白）为独立 `---` 且后续存在独立结束行 `---` 或 `...` 时生效：
   - `fm.body` / `fm.body_len` 指向结束行之后，正文不含 front matter；
   - `fm.toc`（`-1/0/1`）在 `apply_front_matter_opts` 中覆盖/清除 `MD_OPT_TOC`；
   - `fm.title`（去首尾空白与配对单/双引号，未转义原文）仅在 `md_render_document_ex` 中使用：`--title` 实参非空时优先，否则用 `fm.title`，都没有回退 `"Markdown Preview"`，经 `append_html_escaped` 转义后替换 `@@title@@`。
2. **md4c**：`MD_OPT_GFM` 决定 `MD_DIALECT_GITHUB` 扩展集或 `MD_DIALECT_COMMONMARK`；`MD_OPT_SAFE` 加 `MD_FLAG_NOHTMLBLOCKS | MD_FLAG_NOHTMLSPANS`。
3. **`sanitize_javascript`**：把 `href`/`src` 中的 `javascript:` 编码成 `javascript&#58;`。
4. **`add_heading_ids`（锚点 + TOC 收集）**：
   - 识别 `<h1>`–`<h6>`（含带其他属性的开始标签，引号内 `>` 不会截断标签）；
   - 若标签已有 `id` 属性：开始标签原样输出，不插第二个 `id`；非空 `id` 记入 `used_ids`（防止后续自动 slug 撞车）并用于 TOC 链接；
   - 否则由 `make_slug` 生成基础 slug（ASCII 字母数字小写、空白/`-`/`_` 归一为 `-`；同时用 UTF-8 解码 + `unicode_is_alnum` 判断是否存在真正的字母/数字字符，若标题纯标点/纯 emoji/无文字则回退 `"section"`），再用动态 `Buf` 与 `used_ids` 做 `-2`/`-3` 全局去重（缓冲区不截断，后缀一定写入，不会死循环）。无其他属性时输出 `<hN id="...">`（与旧金样逐字节一致），有其他属性时输出 `<hN id="..." ...>`。
5. **`build_toc_html(toc, toc_depth)` / `replace_toc_placeholder`**：
   - `toc_depth` 从 `opts` 的 `MD_TOC_DEPTH_MASK` 高 4 位取（`MD_OPT_TOC_DEPTH(n)`），无效值回退 `3`；
   - 只有 `level <= toc_depth` 的标题进 `<nav class="toc">`（所选深度无标题时 `toc_html` 为 NULL）；超过深度的标题已经有 `id`，只是不出现在目录里；
   - **TOC 是否允许（`toc_allowed = !(opts & MD_OPT_NO_TOC)`）**：显式 `MD_OPT_NO_TOC` 时 `toc_html = NULL`、`toc_out = NULL`（模板 `@@toc@@` 被替换为空串），且 `replace_toc_placeholder` 不替换正文 `[TOC]`/`[toc]` —— 正文里也不会生成 `<nav>`。`MD_OPT_NO_TOC` 优先级高于 `MD_OPT_TOC` 和 front matter `toc: true`（见 `apply_front_matter_opts`）。
   - 在未设置 `MD_OPT_NO_TOC` 的前提下，当 `MD_OPT_TOC` 开启、正文含 `<p>[TOC]</p>` 或 `<p>[toc]</p>`、或 front matter `toc: true` 时生成 `toc_html`：非 NULL 时替换正文 `[TOC]`/`[toc]` 占位并写入 `toc_out`（供 `md_render_document_ex` 替换模板 `@@toc@@`）。纯片段且模板不涉及 `@@toc@@` 时不会额外把 `<nav>` 插到片段最前面。
6. **`highlight_blocks`**：对 `<pre><code class="language-xxx">` 先反转义实体再跑轻量扫描 `highlight_code`（关键字 / 字符串 / 行与块注释 / 反引号代码 / diff 行首标记），只输出 `.tok-kw`、`.tok-str`、`.tok-com` 三类 span；`LangDef` 表现支持 14 种语言及常见别名。`--no-highlight` 跳过本步。

### 文档渲染（`md_render_document_ex`）

- `template_text` 为 NULL/空时使用 `DEFAULT_TEMPLATE`（与 `md_default_template()` 返回值相同），经 `replace_all` 依次替换 `@@markdown@@`、`@@title@@`、`@@toc@@`、`@@css@@`（内置主题 CSS + `extra_css`）以及字体/字号/颜色占位符；模板没有 `@@markdown@@` 时兜底插入到 `</body>` 前或末尾。与 CLI `--standalone` 完全同路径。

### CLI（`cli/md2html.c`）

- 薄壳参数解析 + 读文件/CSS/模板 + 调 core + 写出。`render_and_write` 统一生成输出字节，写 stdout 或 `--out FILE`（`fopen(..., "wb")`，检查 `ferror`/`fclose`）。
- `opts` 在参数循环结束后叠加 `MD_OPT_TOC_DEPTH(toc_depth)`（默认 `3`），与参数顺序无关。
- `--toc` / `--no-toc` 在参数循环中按出现顺序依次改写 `opts`（`--toc`：`opts |= MD_OPT_TOC; opts &= ~MD_OPT_NO_TOC;`，`--no-toc`：`opts &= ~MD_OPT_TOC; opts |= MD_OPT_NO_TOC;`），因此二者互斥且**后写者覆盖先写者**（`--toc --no-toc` 关、`--no-toc --toc` 开）。
- `--watch`：要求 `input_path != NULL` 且 `out_path != NULL`（否则退出码 2）。先同步执行一次 `render_and_write`，随后 `nanosleep` 500ms 循环，用 `stat` 比较 `st_mtim.tv_sec`/`tv_nsec` 与 `st_size`（临时 `stat` 失败不退出，兼容编辑器原子保存），变更时重新读取输入/模板/CSS 重渲染，单次失败只告警继续监听。
- 退出码：`0` 成功，`1` I/O 或渲染失败，`2` 参数错误（`--toc-depth` 非 1–6 整数、缺参数、`--watch` 缺 `--out` 或输入文件、未知参数、`--theme` 非法）。

### 插件（`plugin/`）

- **配置（`conf.c` / `conf.h`）**：`MarkdownConfig` 包一个 `GKeyFile`。`[render]` 段键如下表（键名统一由 `markdown_config_get_*` 读写 `render` 组，旧配置无 `[render]` 或缺键时用默认值）：

  | 文件段 | 键 | GObject 属性名 | 类型 | 默认值 | 读取处（用途） |
  |--------|----|----------------|------|--------|----------------|
  | `[render]` | `theme` | `theme` | string (`light`/`dark`) | `light` | `viewer.c` `viewer_render_opts`（主题） |
  | `[render]` | `gfm` | `gfm` | bool | `true` | `viewer.c` `viewer_render_opts`（`MD_OPT_GFM`） |
  | `[render]` | `allow_html` | `allow-html` | bool | `false` | `viewer.c` `viewer_render_opts`（`MD_OPT_SAFE` 反相） |
  | `[render]` | `scroll_sync` | `scroll-sync` | bool | `true` | `plugin.c` `scroll_sync_idle_cb`（滚动同步开关） |
  | `[render]` | `toc` | `toc` | bool | `true` | `viewer.c` `viewer_render_opts`（加 `MD_OPT_TOC` 或 `MD_OPT_NO_TOC`） |
  | `[render]` | `toc_depth` | `toc-depth` | int（1–6） | `3` | `viewer.c` `viewer_render_opts`（`MD_OPT_TOC_DEPTH(n)`，越界回退 3） |
  | `[general]` | `template` | `template-file` | string | `""`（同目录 `template.html`） | `conf.c` `markdown_config_get_template_text`（预览模板） |
  | `[view]` | `position` | `view-pos` | int (0/1) | `0` | `plugin.c`（侧边栏/底部消息窗位置） |
  | `[view]` | `font_name` / `code_font_name` / `font_point_size` / `code_font_point_size` / `bg_color` / `fg_color` | `font-name` 等 | string / uint | `Serif`/`Mono`/`12`/`#fff` 等 | `viewer.c` `template_replace`（预览模板字体颜色） |

  - 读：`markdown_config_get_bool(conf, key, def)` / `markdown_config_get_str(conf, key, def)` / `markdown_config_get_int(conf, key, def)`（读不到或类型不对返回 `def`）；同时有对应 GObject 属性。
  - 写：偏好界面 `markdown_config_gui` 用 12 行 2 列表格（行 0–5 为原有 Position/Font/Code Font/BG Color/FG Color/Template，行 6–9 为 Theme combo / GFM / Allow HTML / Scroll Sync，行 10 为 `Show TOC` 复选框 `toc_check`，行 11 为 `TOC depth` 1–6 `GtkSpinButton` `toc_depth_spin`）；`on_dialog_response` 在 OK/APPLY 时用 `g_object_set` 写属性（`set_property` 写 keyfile 的 `render` 组并 `schedule_config_save`），随后取消 pending idle 并立即 `markdown_config_save` 落盘。也提供 `markdown_config_set_bool`/`set_str`/`set_int` 供代码直接写 `[render]`。
  - 新建 `markdown.conf` 的 `DEFAULT_CONF` 自带 `[render]` 全部默认值（含 `toc=true`、`toc_depth=3`）；新建 `template.html` 直接写 `md_default_template()`，与 CLI 默认模板同源。
- **预览刷新与生命周期（`viewer.c`）**：
  - `markdown_viewer_set_markdown(text, encoding)`：文本或编码变化才 `g_object_set` 并 `queue_update`；相同文本+编码直接返回。`update_internal_text` 处理 NULL 并 `g_string_assign`。
  - `markdown_viewer_queue_update`：仅当 `update_handle == 0` 时 `g_idle_add(markdown_viewer_update_view, self)`，天然合并防抖。
  - `markdown_viewer_update_view`：入口立即 `self->priv->update_handle = 0`，返回 `FALSE` 让 GLib 自动销毁当前 source，绝不 `g_source_remove` 正在运行的 handle；结束时 `update_handle` 保持 `0`。`markdown_viewer_update_now` 供保存立即刷新：先 `g_source_remove` 未执行的 pending idle 再直接调 `update_view`。
  - 滚动恢复：`update_view` 前 `push_scroll_pos` 记录外层 `GtkScrolledWindow` 的非零 adjustment；`load-changed` 收到 `WEBKIT_LOAD_FINISHED` 只调 `schedule_scroll_restore`（`g_idle_add(restore_scroll_idle, self)`，`scroll_handle` 去重），`pop_scroll_pos` 在 idle 中设置 adjustment。没有嵌套主循环。`finalize` 移除所有 pending source、断开信号、释放 `conf`/`text`。
  - 预览 HTML：`markdown_viewer_get_html` 用 `viewer_render_opts`（`gfm`/`allow_html`/`toc`/`toc_depth` + `MD_OPT_HIGHLIGHT`）调 `md_render_html_ex` 得片段和 `toc`，再 `template_replace`（替换 `@@toc@@` `@@css@@` `@@title@@` 与 `[view]` 字体颜色占位符；`toc=false` 时 `toc` 为 NULL，`@@toc@@` 被替换为 `""`，正文 `[TOC]` 也不展开；模板缺 `@@markdown@@` 时兜底插入）。
  - 导出 HTML：`markdown_viewer_get_export_html` 调 `md_render_document_ex(text, len, NULL, NULL, opts, theme, NULL)`，`opts` 与预览同源，因此与 `md2html --standalone (--toc|--no-toc) --toc-depth <toc_depth> --theme <theme> [--no-gfm] [--allow-html]`（`toc=true` 用 `--toc`，`toc=false` 用 `--no-toc`）逐字节一致。
  - **预览复制/全选（P7）**：
    - 键盘：`md_plugin_init` 只对 `viewer`（预览 WebView）调用 `g_signal_connect(viewer, "key-press-event", G_CALLBACK(on_viewer_key_press), NULL)`，不在 Geany 主窗口上挂快捷键。GTK3 键盘事件先投递给焦点控件的 `key-press-event`，返回 `FALSE` 才会继续交给 `GtkWindow` 的加速器组（Geany 全局快捷键）。`on_viewer_key_press` 转调 `markdown_viewer_key_press(self, event)`：先检查 `gtk_widget_is_focus(w) || gtk_widget_has_focus(w)`，再检查 `event->state & GDK_CONTROL_MASK`，匹配 `GDK_KEY_c`/`GDK_KEY_C` 调 `webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(self), WEBKIT_EDITING_COMMAND_COPY)`，匹配 `GDK_KEY_a`/`GDK_KEY_A` 调 `..._SELECT_ALL`，命中时返回 `TRUE` 截停传播。编辑器有焦点时该回调根本不会被触发（即便直接调用也因无焦点返回 `FALSE`），所以**完全不影响编辑器的 Ctrl+C / Ctrl+A**。`webkit_web_view_execute_editing_command` 的 `COPY` 由 WebKit 原生写入系统剪贴板（`GDK_SELECTION_CLIPBOARD`）。
    - 右键菜单：`markdown_viewer_init` 连接 `"context-menu"` 信号到 `on_webview_context_menu`（懒创建 `self->priv->ctx_menu` 这个 `GtkMenu`，含 `Copy`、`Select All`、`Copy as Plain Text` 三个 `GtkMenuItem`）。无选区判断 `context_menu_has_selection` 复用传入的默认 `WebKitContextMenu` 里 `WEBKIT_CONTEXT_MENU_ACTION_COPY` 项的 `gtk_widget_get_sensitive` 状态（WebKit 自身已按选区计算好），据此设置 `ctx_copy_item` 与 `ctx_copy_plain_item` 的敏感度，再 `gtk_menu_popup_at_pointer` 弹出并返回 `TRUE`。`Select All` 恒可用（无选区时正需要全选）。`Copy`/`Select All` 走 `execute_editing_command`；`Copy as Plain Text` 异步执行 JS `window.getSelection().toString()`（持有 viewer 引用防异步回调悬空），回调里 `jsc_value_to_string` 取出后经 `gtk_clipboard_set_text` 写入系统剪贴板并释放引用。`ctx_menu` 与信号句柄在 `finalize` 清理。

  ### P7 手工验证步骤（真实桌面 Geany + WebKitGTK 4.1）

  无界面自动化覆盖不到 X11/Wayland 剪贴板，装好后可按以下步骤实测：

  1. 完全退出并重启 Geany，打开一篇 Markdown 文档并确保预览区已渲染出文字。终端执行 `xclip -o -selection clipboard`（或先清空剪贴板 `xclip -selection clipboard /dev/null`）确认剪贴板初始不含待选文本。
  2. 用鼠标在预览区拖选一段独特文字（如一个单词 `UNIQUEWORD`），**点击/拖选后保持预览区有焦点**（不要点回编辑器），按 `Ctrl+C`。
  3. 终端运行 `xclip -o`（默认读 `CLIPBOARD`），应打印出 `UNIQUEWORD`（Wayland 会话若用 XWayland 则看 X11 剪贴板，原生 Wayland 可用 `wl-paste` 查看）。
  4. 预览区按 `Ctrl+A`：预览全文被高亮选中；再按 `Ctrl+C` 后 `xclip -o` 输出整个预览文本。
  5. 点击编辑器文本区让它获得焦点，分别按 `Ctrl+C` / `Ctrl+A`：应仍然是**编辑器的复制/全选**，预览区选中状态与剪贴板不被预览命令覆盖。
  6. 预览无选区时右键：菜单出现 `Copy`、`Select All`（以及 `Copy as Plain Text`），`Copy` / `Copy as Plain Text` 为灰色不可点，`Select All` 可点。拖选一段文字后右键：三项均可点，点 `Copy` 后 `xclip -o` 有对应文本；点 `Copy as Plain Text` 后剪贴板是纯文本（不含 HTML 标签）。
- **信号与同步（`plugin.c`）**：
  - `editor-notify`：`SCN_MODIFIED`（插入/删除且长度 > 0）→ `update_markdown_viewer`（安全判空 `file_type`/`editor`/`sci`）；`SCN_UPDATEUI` → `schedule_scroll_sync`（全局单 idle `g_scroll_sync_idle` 节流）。
  - `scroll_sync_idle_cb`：检查 `scroll_sync` 配置、预览可见、当前文档是 Markdown 且有 `sci`；读 `SCI_GETFIRSTVISIBLELINE`（经 `SCI_DOCLINEFROMVISIBLE`）与 `SCI_GETLINECOUNT` 算 `ratio = first_line / (line_count - 1)`，限幅 `[0,1]` 后调 `markdown_viewer_sync_scroll`，后者用 `g_ascii_formatd`（不受小数点 locale 影响）生成 `var ratio = ...; window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight));` 并调 `webkit_web_view_evaluate_javascript`。
  - `document-save` / `document-save-as` → `on_document_save`：若是当前文档，`update_markdown_viewer` 后调 `markdown_viewer_update_now` 立即刷新。
  - 导出菜单 `on_export_as_html_activate`：先用 `g_path_get_basename` 去最后一个扩展名拼 `.html`（UTF-8 转换）作为 `gtk_file_chooser_set_current_name` 默认值，目录设为源文件目录；确认保存后调 `markdown_viewer_get_export_html` 并 `g_file_set_contents` 写文件。

### 安装与发布（P9：`Makefile` 与 `install.sh`）

- **`Makefile`**：新增 `PREFIX ?= /usr/local`、`DESTDIR ?=`、`plugindir = $(DESTDIR)$(PREFIX)/lib/geany/plugins` 及 `.PHONY` 目标 `install` / `uninstall`：
  - `make install PREFIX=~/.local`（或 `/usr/local`）依赖 `$(PLUGIN)`（`build/markdown.so`），先确保插件编译完成，再 `mkdir -p $(plugindir)` 并 `cp` 到 `$(plugindir)/markdown.so`，随后 `echo` 打印 `geany.conf` 和 `session.conf` 两个文件中 `[plugins]` 段所需的 `load_plugins=true`、`custom_plugin_path=...`、`active_plugins=markdown.so` 三行（并提示分号追加已有插件、建议直接跑 `install.sh`）。
  - `make uninstall PREFIX=...` 只删除 `$(plugindir)/markdown.so` 并提示从 `active_plugins` 清理 `markdown.so`（不碰用户可能共用的 `custom_plugin_path`）。
- **`install.sh`**（根目录，可执行，bash，`set -e` + `set -u`）：
  - 参数：`--prefix DIR`（默认 `$PREFIX` 或 `$HOME/.local`，支持展开字面 `~/`）、`--uninstall`、`--config-dir DIR`（或环境变量 `GEANY_CONFIG_DIR`；默认 `$XDG_CONFIG_HOME/geany` 或 `$HOME/.config/geany`）、`--help`。未知参数/缺参数退出码 2。
  - 安装流程：① `make -C "$SRC_DIR" plugin` 编译；② 备份已存在的 `markdown.so`、`geany.conf`、`session.conf` 为 `<原名>.bak.YYYYmmddHHMMSS`（同秒已有同名备份则附加 `.PID` 不覆盖旧备份）；③ 复制 `build/markdown.so` 到 `<PREFIX>/lib/geany/plugins/markdown.so`；④ 用纯 POSIX `awk`（零额外解释器依赖）**同时**更新 `geany.conf` 和 `session.conf` 的 `[plugins]` 段：`load_plugins=true`、`custom_plugin_path=<绝对插件目录>`、`active_plugins=`（按 `;` 拆分，保留原插件及原顺序，首次出现的 `markdown.so` 保留、重复项去掉，没有则追加）。其他 section 与其他键（含注释行）原样保留；没有 `[plugins]` 段时自动新建；结果写临时文件后 `cat` 覆盖原文件（保留原文件权限/inode）。⑤ 检测 `pgrep -x geany` 若有运行中 Geany 打印警告；最后提示完全退出并重启 Geany。
  - 卸载流程：备份并删除 `markdown.so`，对存在的 `geany.conf` / `session.conf` 先备份再从 `active_plugins` 过滤掉 `markdown.so`（保留其他插件），不新建 conf、不动 `custom_plugin_path`。
  - **为什么必须同时写 `session.conf`**：Geany 运行内存里维护插件启用状态，退出时把 `[plugins]` 写进 `session.conf`；下次启动读配置时 `session.conf` 的 `[plugins]` 覆盖 `geany.conf`。因此只改 `geany.conf`、或在 Geany 运行时改了再让 Geany 正常退出，都会被覆盖。`install.sh` 两个文件一起写，并在运行时提醒用户退出后重跑（若运行中跑过被覆盖，退出 Geany 后再执行一次 `install.sh` 即可恢复）。

## 已知缺口

（0.3.0 的旧缺口中：纯标点标题 slug 回退 `section`、插件滚动同步与「保存即刷新」、插件偏好界面缺少 `[render]` 控件、预览卡死、导出与 CLI 模板/选项不一致、缺少 slug 去重边界用例，均已在 0.4.0 补齐。）

目前仍存在的已知限制：

1. **TOC 与 `[TOC]` / `@@toc@@` 的关系**：`--toc`（或插件 `toc=true`）生成目录供 `@@toc@@` 使用，纯片段（非 `--standalone`）不会自动在片段顶部插入 `<nav>`（见 core 第 5 步）。front matter 的 `toc: false` 只关闭自动 TOC（`MD_OPT_TOC`），正文里手写的独立 `[TOC]` 仍会被替换（文档作者显式放置的占位）；若要连正文 `[TOC]` 也一并禁用，用 CLI `--no-toc` 或插件 `[render] toc=false`（`MD_OPT_NO_TOC`）。当默认模板有 `@@toc@@` 且正文也写了 `[TOC]` 且 TOC 开启时，两处都会出现目录（保留 0.3.0 以来的兼容行为）。
2. **TOC 跳级 HTML 结构**：保持与 0.3.0 相同的 `<ul>` 嵌套输出格式，若标题层级跨级跳跃（如 h1 直接到 h3），相邻 `<ul>` 之间不会自动补空 `<li>`，HTML 结构以兼容性优先。
3. **语法高亮仍是轻量扫描器**：只区分关键字、字符串、注释三类（统一输出 `.tok-kw`/`.tok-str`/`.tok-com` 三类 span），不是完整词法器；raw string、多行字符串、嵌套块注释或带连字符的属性名等复杂词法边界按简单规则处理。`markdown`/`diff` 为面向通用 span 的近似着色。
4. **YAML front matter 只支持简单标量**：只解析单行 `title:` 与 `toc:`（值可带配对引号），不支持 YAML 嵌套映射、多行 `|`/`>` 标量或数组；`--title` 显式参数优先于 front matter `title`。
5. **滚动同步是比例近似**：按“编辑器首可见行号 / 总行数”映射到 `ratio * (scrollHeight - innerHeight)`，并非按标题锚点精确对齐；当文档含有超高代码块/表格/图片导致 HTML 高度与文本行数分布不均时，存在视觉偏差。
6. **插件测试与剪贴板/安装实机的边界**：`make test` 覆盖 core/CLI 全量行为、插件源码不变量，以及在临时目录 + fake HOME 下的 `install.sh` / `make install` / `make uninstall` 全流程（不碰真实 home）。`Ctrl+C` 后 `xclip -o` 的实际系统剪贴板读取、WebKit 实机右键菜单表现、`make plugin` 对真实 GTK3/WebKitGTK-4.1/Geany 头文件的编译，需要在装有桌面环境与对应开发包的机器上按上面的「P7 手工验证步骤」实测。
