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
   - 当 `MD_OPT_TOC` 开启、正文含 `<p>[TOC]</p>` 或 `<p>[toc]</p>`、或 front matter `toc: true` 时生成 `toc_html`：非 NULL 时替换正文 `[TOC]`/`[toc]` 占位并写入 `toc_out`（供 `md_render_document_ex` 替换模板 `@@toc@@`）。纯片段且模板不涉及 `@@toc@@` 时不会额外把 `<nav>` 插到片段最前面。
6. **`highlight_blocks`**：对 `<pre><code class="language-xxx">` 先反转义实体再跑轻量扫描 `highlight_code`（关键字 / 字符串 / 行与块注释 / 反引号代码 / diff 行首标记），只输出 `.tok-kw`、`.tok-str`、`.tok-com` 三类 span；`LangDef` 表现支持 14 种语言及常见别名。`--no-highlight` 跳过本步。

### 文档渲染（`md_render_document_ex`）

- `template_text` 为 NULL/空时使用 `DEFAULT_TEMPLATE`（与 `md_default_template()` 返回值相同），经 `replace_all` 依次替换 `@@markdown@@`、`@@title@@`、`@@toc@@`、`@@css@@`（内置主题 CSS + `extra_css`）以及字体/字号/颜色占位符；模板没有 `@@markdown@@` 时兜底插入到 `</body>` 前或末尾。与 CLI `--standalone` 完全同路径。

### CLI（`cli/md2html.c`）

- 薄壳参数解析 + 读文件/CSS/模板 + 调 core + 写出。`render_and_write` 统一生成输出字节，写 stdout 或 `--out FILE`（`fopen(..., "wb")`，检查 `ferror`/`fclose`）。
- `opts` 在参数循环结束后叠加 `MD_OPT_TOC_DEPTH(toc_depth)`（默认 `3`），与参数顺序无关。
- `--watch`：要求 `input_path != NULL` 且 `out_path != NULL`（否则退出码 2）。先同步执行一次 `render_and_write`，随后 `nanosleep` 500ms 循环，用 `stat` 比较 `st_mtim.tv_sec`/`tv_nsec` 与 `st_size`（临时 `stat` 失败不退出，兼容编辑器原子保存），变更时重新读取输入/模板/CSS 重渲染，单次失败只告警继续监听。
- 退出码：`0` 成功，`1` I/O 或渲染失败，`2` 参数错误（`--toc-depth` 非 1–6 整数、缺参数、`--watch` 缺 `--out` 或输入文件、未知参数、`--theme` 非法）。

### 插件（`plugin/`）

- **配置（`conf.c` / `conf.h`）**：`MarkdownConfig` 包一个 `GKeyFile`。`[render]` 段键：`theme`（`light|dark`，默认 `light`）、`gfm`（默认 `TRUE`）、`allow_html`（默认 `FALSE`）、`scroll_sync`（默认 `TRUE`）。
  - 读：`markdown_config_get_bool(conf, key, def)` / `markdown_config_get_str(conf, key, def)`（读不到返回 `def`，旧配置无 `[render]` 不报错）；也有同名 GObject 属性 `theme`/`gfm`/`allow-html`/`scroll-sync`。
  - 写：偏好界面 `markdown_config_gui` 在原有 6 行（0–5：Position/Font/Code Font/BG Color/FG Color/Template）之后加第 6–9 行控件（Theme combo、GFM/Allow HTML/Scroll Sync check button）；`on_dialog_response` 在 OK/APPLY 时用 `g_object_set` 写属性（`set_property` 写 keyfile 并 `schedule_config_save`），随后取消 pending idle 并立即 `markdown_config_save` 落盘。也提供 `markdown_config_set_bool`/`set_str` 供代码直接写 `[render]`。
  - 新建 `markdown.conf` 的 `DEFAULT_CONF` 自带 `[render]` 默认值；新建 `template.html` 直接写 `md_default_template()`，与 CLI 默认模板同源。
- **预览刷新与生命周期（`viewer.c`）**：
  - `markdown_viewer_set_markdown(text, encoding)`：文本或编码变化才 `g_object_set` 并 `queue_update`；相同文本+编码直接返回。`update_internal_text` 处理 NULL 并 `g_string_assign`。
  - `markdown_viewer_queue_update`：仅当 `update_handle == 0` 时 `g_idle_add(markdown_viewer_update_view, self)`，天然合并防抖。
  - `markdown_viewer_update_view`：入口立即 `self->priv->update_handle = 0`，返回 `FALSE` 让 GLib 自动销毁当前 source，绝不 `g_source_remove` 正在运行的 handle；结束时 `update_handle` 保持 `0`。`markdown_viewer_update_now` 供保存立即刷新：先 `g_source_remove` 未执行的 pending idle 再直接调 `update_view`。
  - 滚动恢复：`update_view` 前 `push_scroll_pos` 记录外层 `GtkScrolledWindow` 的非零 adjustment；`load-changed` 收到 `WEBKIT_LOAD_FINISHED` 只调 `schedule_scroll_restore`（`g_idle_add(restore_scroll_idle, self)`，`scroll_handle` 去重），`pop_scroll_pos` 在 idle 中设置 adjustment。没有嵌套主循环。`finalize` 移除所有 pending source、断开信号、释放 `conf`/`text`。
  - 预览 HTML：`markdown_viewer_get_html` 用 `viewer_render_opts`（`gfm`/`allow_html` 布尔 + `MD_OPT_HIGHLIGHT | MD_OPT_TOC`）调 `md_render_html_ex` 得片段和 `toc`，再 `template_replace`（替换 `@@toc@@` `@@css@@` `@@title@@` 与 `[view]` 字体颜色占位符；模板缺 `@@markdown@@` 时兜底插入）。
  - 导出 HTML：`markdown_viewer_get_export_html` 调 `md_render_document_ex(text, len, NULL, NULL, opts, theme, NULL)`，因此与 `md2html --standalone --toc --theme <theme> [--no-gfm] [--allow-html]` 逐字节一致。
- **信号与同步（`plugin.c`）**：
  - `editor-notify`：`SCN_MODIFIED`（插入/删除且长度 > 0）→ `update_markdown_viewer`（安全判空 `file_type`/`editor`/`sci`）；`SCN_UPDATEUI` → `schedule_scroll_sync`（全局单 idle `g_scroll_sync_idle` 节流）。
  - `scroll_sync_idle_cb`：检查 `scroll_sync` 配置、预览可见、当前文档是 Markdown 且有 `sci`；读 `SCI_GETFIRSTVISIBLELINE`（经 `SCI_DOCLINEFROMVISIBLE`）与 `SCI_GETLINECOUNT` 算 `ratio = first_line / (line_count - 1)`，限幅 `[0,1]` 后调 `markdown_viewer_sync_scroll`，后者用 `g_ascii_formatd`（不受小数点 locale 影响）生成 `var ratio = ...; window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight));` 并调 `webkit_web_view_evaluate_javascript`。
  - `document-save` / `document-save-as` → `on_document_save`：若是当前文档，`update_markdown_viewer` 后调 `markdown_viewer_update_now` 立即刷新。
  - 导出菜单 `on_export_as_html_activate`：先用 `g_path_get_basename` 去最后一个扩展名拼 `.html`（UTF-8 转换）作为 `gtk_file_chooser_set_current_name` 默认值，目录设为源文件目录；确认保存后调 `markdown_viewer_get_export_html` 并 `g_file_set_contents` 写文件。

## 已知缺口

（0.3.0 的旧缺口中：纯标点标题 slug 回退 `section`、插件滚动同步与「保存即刷新」、插件偏好界面缺少 `[render]` 控件、预览卡死、导出与 CLI 模板/选项不一致、缺少 slug 去重边界用例，均已在 0.4.0 补齐。）

目前仍存在的已知限制：

1. **`--toc` 与 `[TOC]` / `@@toc@@` 的关系**：`--toc` 生成目录供 `@@toc@@` 使用并替换正文 `[TOC]`，纯片段（非 `--standalone`）不会自动在片段顶部插入 `<nav>`（见 core 第 5 步）。当默认模板有 `@@toc@@` 且正文也写了 `[TOC]` 并同时开启 TOC 时，两处都会出现目录（保留 0.3.0 行为未改）。
2. **TOC 跳级 HTML 结构**：保持与 0.3.0 相同的 `<ul>` 嵌套输出格式，若标题层级跨级跳跃（如 h1 直接到 h3），相邻 `<ul>` 之间不会自动补空 `<li>`，HTML 结构以兼容性优先。
3. **语法高亮仍是轻量扫描器**：只区分关键字、字符串、注释三类（统一输出 `.tok-kw`/`.tok-str`/`.tok-com` 三类 span），不是完整词法器；raw string、多行字符串、嵌套块注释或带连字符的属性名等复杂词法边界按简单规则处理。`markdown`/`diff` 为面向通用 span 的近似着色。
4. **YAML front matter 只支持简单标量**：只解析单行 `title:` 与 `toc:`（值可带配对引号），不支持 YAML 嵌套映射、多行 `|`/`>` 标量或数组；`--title` 显式参数优先于 front matter `title`。
5. **滚动同步是比例近似**：按“编辑器首可见行号 / 总行数”映射到 `ratio * (scrollHeight - innerHeight)`，并非按标题锚点精确对齐；当文档含有超高代码块/表格/图片导致 HTML 高度与文本行数分布不均时，存在视觉偏差。
6. **插件测试在无 GTK 环境下的边界**：`make test` 覆盖 core/CLI 全量行为与插件源码不变量；插件内部逻辑（`MarkdownViewer`/`MarkdownConfig`/`plugin.c` 信号回调）在无头环境下可用 GLib + 桩 GTK/WebKit 测试，但真实 `make plugin` 编译与 WebKit 实机交互需在装有 `gtk+-3.0` / `webkit2gtk-4.1` / `geany` 开发包的环境中执行。
