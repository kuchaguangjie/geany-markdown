# geany-markdown

Geany 的 Markdown 预览插件（源自 geany-plugins 2.0 的 `markdown` 插件），可独立构建：渲染核心与 GTK/Geany 解耦，带命令行渲染器 `md2html` 用来跑无界面测试。

## 目录

```
core/          渲染核心（纯 libc，不依赖 GTK/glib）：md_render_html_ex / md_render_document_ex
cli/           md2html 命令行渲染器
plugin/        Geany 插件源码（viewer/conf/plugin，渲染调用 core）
vendor/md4c/   解析器 md4c 源码（MIT，随仓库提供，不要修改）
tests/         tests/cases/*.md + 金样 *.html，run-tests.sh 逐字节比较 + 参数/源码检查
Makefile       all / test / plugin / clean
```

## 构建

- `make` / `make test` 只需要 C 编译器和 make（core 只用 libc，无第三方库）
- `make plugin` 需要 `gtk+-3.0`、`webkit2gtk-4.1`、`geany` 的 pkg-config

```bash
make            # bin/md2html
make test       # 当前 pass=203 fail=0（验收要求 pass ≥ 60、fail=0）
make plugin     # build/markdown.so（有 gtk3/webkit2gtk-4.1/geany 开发包时）
bin/md2html --toc --standalone --theme dark tests/cases/10-toc.md
```

## md2html 参数

```
md2html [--standalone] [--template FILE] [--title TITLE] [--theme light|dark]
        [--css FILE] [--toc] [--toc-depth N] [--no-gfm] [--allow-html]
        [--no-highlight] [--out FILE] [--watch] [--version] [--help] [FILE]
```

| 参数 | 说明 | 默认 |
|------|------|------|
| `FILE` | 输入 Markdown 文件；省略时从 stdin 读取（`--watch` 时必须给文件） | stdin |
| `--standalone` | 套模板输出完整 HTML 文档（`<!DOCTYPE html>...`）；不加则输出片段 | 片段模式 |
| `--template FILE` | 自定义模板文件；占位符见下文 | 内置默认模板 `md_default_template()` |
| `--title TITLE` | 文档标题（HTML 转义），优先级高于 front matter 的 `title` | front matter `title` 或 `Markdown Preview` |
| `--theme light\|dark` | 内置主题（`--standalone` 生效） | `light` |
| `--css FILE` | 在内置主题 CSS 之后追加 CSS 文件内容 | 无 |
| `--toc` | 生成 TOC：填入 `toc_out` / 模板 `@@toc@@`，并把正文独立一行的 `[TOC]`/`[toc]` 替换成目录 | 关闭（正文有 `[TOC]` 或 front matter `toc: true` 也会生成） |
| `--toc-depth N` | TOC 深度 `1`–`6`；超过 N 级的标题**不进 TOC**，但仍生成 `id` | `3` |
| `--no-gfm` | 关闭 GFM（表格/任务列表/删除线/宽松自动链接/脚注），回到 CommonMark | GFM 开 |
| `--allow-html` | 允许原始 HTML 原样透传（关闭安全清洗） | 清洗开（原始 HTML 转义） |
| `--no-highlight` | 关闭代码块着色（保留 `class="language-<lang>"`） | 着色开 |
| `--out FILE` | 把输出写入文件 `FILE`（与 stdout 模式字节一致）；写文件失败退出码 1 | 写 stdout |
| `--watch` | 每 500ms 检查输入 mtime（含纳秒与文件大小）变更后重渲染；首次立即渲染一次。须配合 `--out FILE` 与输入 `FILE`，否则退出码 2 | 关闭 |
| `--version` / `--help`（`-h`） | 打印版本 / 全部参数帮助 | — |

退出码：`0` 成功；`1` 读取/渲染/写出失败；`2` 参数错误（未知参数、`--toc-depth` 非 1–6 整数、`--watch` 缺 `--out` 或缺输入文件、`--theme` 非 light/dark 等）。

### 使用示例

```bash
bin/md2html --toc --toc-depth 2 --standalone --theme dark README.md --out /tmp/readme.html
bin/md2html --watch --out /tmp/live.html README.md    # 前台监听，修改 README.md 后 ≤500ms 自动重渲染
```

## 渲染能力

- **GFM**：表格、任务列表（`<input type="checkbox" ... disabled>`）、删除线、宽松自动链接（URL / 邮箱 / www）、脚注；`--no-gfm` 回到 CommonMark
- **锚点与目录**：
  - h1–h6 自动加 `id`：保留中文/UTF-8 文字与非 ASCII 字符、英文转小写、空白/`-`/`_` 归一成单个 `-`、去首尾 `-`
  - **slug 边界**：纯标点（含中文/全角标点 `！！！`）或纯 emoji 标题回退为 `section`
  - **去重**：重复 slug 依次 `-2`、`-3`……全局去重，包含与字面 `section-2` / `section` 的交叉冲突（例如 `section-2`、两个标点标题、字面 `section` 依次得到 `section-2`、`section`、`section-3`、`section-4`）；使用动态缓冲不截断长标题
  - **已有 `id` 的标题不重复加**：开启 `--allow-html` 时若 HTML 标题标签本身带 `id="..."`，开始标签原样保留，目录直接链接到该已有 `id`；带其他属性的 `<hN class="...">` 会插入 `id` 而不丢属性
  - **TOC 深度**：`--toc-depth N`（1–6，默认 3），超过深度的标题不进入目录但仍有 `id`；`--toc` 填充模板 `@@toc@@` 并替换正文 `[TOC]`/`[toc]`（纯片段模式不自动在片段顶部插入 `<nav>`，需要目录请用 `--standalone` 或 `[TOC]`）
- **YAML front matter**：
  - 文档第一行（可有 UTF-8 BOM）是独立 `---` 且后面存在结束行 `---`（或 `...`）时识别为 front matter；**没有结束行则不当成 front matter**（仍按普通 Markdown 的 `<hr>` 等渲染，行为与 0.3.0 一致）
  - front matter 本身**不进正文**
  - `title`：支持裸值或单/双引号包裹；用于 `@@title@@` / `<title>`，会做 HTML 转义（`&` `<` `>` `"`）。命令行显式 `--title` 优先；都没有则回退 `Markdown Preview`
  - `toc`：布尔值（`true/false`、`yes/no`、`on/off`、`1/0`，不区分大小写）；`toc: true` 相当于开启 `--toc`，`toc: false` 关闭自动 TOC（正文里手写 `[TOC]` 仍会按占位符替换）
- **HTML 清洗（默认）**：禁用原始 HTML（`--allow-html` 放行）；`javascript:` 链接编码成 `javascript&#58;`；`@@title@@` 做 HTML 转义
- **代码块着色**：统一只用 `.tok-kw`（关键字）/ `.tok-str`（字符串）/ `.tok-com`（注释）三类 span，保留 `class="language-<lang>"`，`--no-highlight` 关闭：

  | 语言 | 标签（含别名） |
  |------|----------------|
  | C | `c`、`h` |
  | Go | `go` |
  | Python | `python`、`py` |
  | JavaScript | `js`、`javascript` |
  | JSON | `json` |
  | Bash | `bash`、`sh`、`shell` |
  | Rust（新增） | `rust`、`rs` |
  | Java（新增） | `java` |
  | CSS（新增） | `css` |
  | SQL（新增，关键字不区分大小写，`--`/`/* */` 注释） | `sql` |
  | YAML（新增） | `yaml`、`yml` |
  | XML（新增，`<!-- -->` 注释） | `xml` |
  | Diff（新增，行首 `+`/`-`/`@@` 着色） | `diff`、`patch` |
  | Markdown（新增，反引号代码/注释/TODO） | `markdown`、`md` |

- **主题与模板**：内置 `light` / `dark` CSS（`--theme`），`--css FILE` 追加；模板占位符：
  `@@markdown@@ @@title@@ @@toc@@ @@css@@ @@font_name@@ @@code_font_name@@ @@font_point_size@@ @@code_font_point_size@@ @@bg_color@@ @@fg_color@@`
  旧接口 `md_render_html` / `md_render_document` 继续可用（默认 GFM+清洗+着色、亮色主题）。

## 插件配置与功能

配置文件位于 `<configdir>/plugins/markdown/markdown.conf`（旧配置缺少 `[render]` 段或某个键时不报错，按默认值处理）。

| 段 | 键 | 类型 / 取值 | 默认值 | 说明 |
|----|----|-------------|--------|------|
| `[general]` | `template` | 文件路径 | 空（用同目录 `template.html`） | 自定义 HTML 模板；新生成的 `template.html` 与 CLI 内置默认模板一致 |
| `[view]` | `position` | `0`（侧边栏）/ `1`（底部消息窗） | `0` | 预览面板位置 |
| `[view]` | `font_name` / `code_font_name` | 字体名 | `Serif` / `Monospace` | 正文 / 代码字体 |
| `[view]` | `font_point_size` / `code_font_point_size` | 整数磅值 | `12` | 正文 / 代码字号 |
| `[view]` | `bg_color` / `fg_color` | 颜色 `#rrggbb` | `#ffffff` / `#000000` | 预览背景 / 文字色（预览模板替换） |
| `[render]` | `theme` | `light` 或 `dark` | `light` | 预览与导出主题（非法值按 `light`） |
| `[render]` | `gfm` | `true` / `false` | `true` | 是否开启 GFM 扩展 |
| `[render]` | `allow_html` | `true` / `false` | `false` | 是否放行原始 HTML（`false` 时清洗转义） |
| `[render]` | `scroll_sync` | `true` / `false` | `true` | 编辑器滚动/光标移动时按比例同步预览滚动位置 |

**偏好对话框**（Plugin Preferences）：在 Position / Font / Code Font / BG Color / FG Color / Template 之后新增：
Theme（`light`/`dark` 下拉框）、GFM（复选框）、Allow HTML（复选框）、Scroll Sync（复选框）。
点 OK / Apply 时通过 GObject 属性写入 keyfile 的 `[render]` 段并**立即保存**到 `markdown.conf`；`viewer.c` 从同样的 `markdown_config_get_bool/get_str` 读取 `theme`/`gfm`/`allow_html`，`scroll_sync` 由 `plugin.c` 读取，读、写、用三处键名与默认值完全一致。

**插件运行行为**：

- **预览不卡死**：`viewer.c` 不再在信号回调中跑嵌套主循环；WebKit 加载完成后的滚动位置恢复放到 `g_idle_add` 中执行；`markdown_viewer_set_markdown` 对相同文本与编码直接返回不排队；`markdown_viewer_queue_update` 最多只保留一个 idle source；`markdown_viewer_update_view` 在入口清零 `update_handle` 并返回 `FALSE`，不手动移除正在运行的 idle source；所有 idle 句柄在 `finalize` 中清理。编辑时保留 idle 合并防抖。
- **滚动同步**：`editor-notify` 收到 `SCN_UPDATEUI`（滚动或光标变化）时按 idle 节流合并，读取 `SCI_GETFIRSTVISIBLELINE`（经 `SCI_DOCLINEFROMVISIBLE` 换算）与 `SCI_GETLINECOUNT` 计算比例 `ratio`（限制在 `[0,1]`），调用 `webkit_web_view_evaluate_javascript` 执行 `window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight))`；信息缺失或 `scroll_sync=false` 或预览隐藏时静默跳过。
- **保存即刷新**：连接 Geany `document-save` 与 `document-save-as` 信号，保存时同步取消 pending idle 并立即刷新预览（编辑防抖不受影响）。
- **导出 HTML**：Tools 菜单 `Export Markdown as HTML...` 走 `markdown_viewer_get_export_html()` → core 的 `md_render_document_ex(text, len, NULL, NULL, opts, theme, NULL)`。因为模板参数为 `NULL`（即内置 `DEFAULT_TEMPLATE`）、`title` 为 `NULL`（front matter `title` 生效）、`opts` 与 `theme` 与预览同源，导出结果与
  `md2html --standalone --toc --theme <theme>`（当 `gfm=false` 加 `--no-gfm`，当 `allow_html=true` 加 `--allow-html`）**逐字节一致**（含 `<title>`、`@@toc@@` 和正文 `[TOC]` 替换、GFM/清洗/着色）。
  导出对话框默认文件名为 `<源文件基名>.html`（源文件名去掉最后一个扩展名后加 `.html`，如 `notes.v1.md` → `notes.v1.html`，未保存文档回退 `untitled.html`）。

## 测试约定

- `tests/cases/<name>.md` 与同名 `.html`（当前输出的金样，共 22 个用例：原有 12 个 + 新增 10 个覆盖 8 种新语言、slug 边界/冲突、默认 TOC 深度、front matter 正常/未闭合/`toc:false`）；改渲染行为要一起更新金样，不删旧用例、不改弱断言
- `tests/run-tests.sh` 末尾打印 `pass=N fail=M`（要求 `pass ≥ 60`、`fail=0`），全过返回 0；除金样外还覆盖各 CLI 参数与退出码、`--watch` 实测、`--out` 实测、front matter 转义、TOC 深度边界、幂等检查、旧 API 纯 libc 链接测试、插件源码不变量检查

## 来源与许可

本项目基于 Geany 官方插件 [geany-plugin-markdown](https://plugins.geany.org/markdown.html)
（作者 Matthew Brush，GPL-2.0+）抽出的渲染核心与插件源码，渲染后端换成 vendored md4c（MIT）。
许可证见 `LICENSE`（GPL-2.0+）。
