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
- `make plugin` / `make install` 需要 `gtk+-3.0`、`webkit2gtk-4.1`、`geany` 的 pkg-config 开发包

```bash
make            # bin/md2html
make test       # 当前 pass=273 fail=0（验收要求 pass ≥ 60、fail=0，不低于上一轮）
make plugin     # build/markdown.so（有 gtk3/webkit2gtk-4.1/geany 开发包时）
bin/md2html --toc --standalone --theme dark tests/cases/10-toc.md
```

## 安装

### 方式一：`install.sh`（推荐，自动备份并同时写 `geany.conf` 和 `session.conf`）

```bash
# 用户目录安装（默认 --prefix 也是 ~/.local）
./install.sh --prefix ~/.local
# 或直接默认前缀：
./install.sh

# 指定非默认 Geany 配置目录（默认 $XDG_CONFIG_HOME/geany 或 ~/.config/geany）
./install.sh --prefix ~/.local --config-dir ~/.config/geany
```

`install.sh`（bash，`set -e`）依次执行：
1. `make plugin` 编译出 `build/markdown.so`；
2. 对已存在的 `markdown.so`、`geany.conf`、`session.conf` 生成带时间戳的备份（`.bak.YYYYmmddHHMMSS`，同秒不覆盖旧备份）；
3. 把 `markdown.so` 拷入 `<PREFIX>/lib/geany/plugins/markdown.so`；
4. **同时**修改 `geany.conf` 与 `session.conf` 的 `[plugins]` 段：`load_plugins=true`、`custom_plugin_path=<PREFIX>/lib/geany/plugins`、`active_plugins=`（保留你已有的其他插件，追加 `markdown.so` 并去重）；
5. 若检测到 Geany 进程仍在运行则发出警告，并提示**完全退出并重启 Geany**。

为什么必须同时改 `session.conf`：Geany 退出时会把内存中的 `[plugins]` 写进 `session.conf`，下次启动时 `session.conf` 的 `[plugins]` 又会覆盖 `geany.conf`。只改 `geany.conf`（或在 Geany 运行时改完让它正常退出）经常被覆盖回旧值。

### 方式二：Makefile `install`（用户目录 / 系统目录）

```bash
# 用户目录安装：装到 ~/.local/lib/geany/plugins/markdown.so
make install PREFIX=~/.local

# 系统目录安装（需要 root 权限）：装到 /usr/local/lib/geany/plugins/markdown.so
sudo make install PREFIX=/usr/local
# 或发行版常见的 /usr 前缀：sudo make install PREFIX=/usr  -> /usr/lib/geany/plugins/markdown.so
```

`make install` 把 `.so` 装进 `$(PREFIX)/lib/geany/plugins/`，并打印需要在 **`geany.conf` 与 `session.conf`** 两个文件的 `[plugins]` 段里设置的配置（若用 `make install`，这两个文件需要你自己按打印内容写入）：

```ini
[plugins]
load_plugins=true
custom_plugin_path=/home/你的用户名/.local/lib/geany/plugins
active_plugins=markdown.so
```

> `active_plugins` 是 Geany 的插件文件名列表（分号分隔）：如果原来已经有别的插件（例如 `active_plugins=geanygdb.so;`），请用分号接上 `markdown.so`，不要覆盖掉其他插件。`custom_plugin_path` 指向**包含 `markdown.so` 的目录**（末尾不带文件名）。

### 卸载

```bash
# 方式一：install.sh 卸载（删除 .so，并同时清理 geany.conf 与 session.conf 里 active_plugins 的 markdown.so，自动备份）
./install.sh --uninstall --prefix ~/.local
# 若当时装在系统目录：
sudo ./install.sh --uninstall --prefix /usr/local

# 方式二：make uninstall（只删除 $(PREFIX)/lib/geany/plugins/markdown.so 并提示清理 active_plugins）
make uninstall PREFIX=~/.local
sudo make uninstall PREFIX=/usr/local
```

卸载脚本不会删除你的 `custom_plugin_path`（因为该目录可能还放了其他自定义插件）；如确认不再使用自定义插件目录，可手工清理该行。被覆盖前的旧配置和旧 `.so` 都以 `.bak.<时间戳>` 形式保留在原目录，可直接复制回去恢复。

### 怎么确认加载成功

1. **完全退出 Geany**（`文件 → 退出`，确认 `pgrep geany` 没有残留进程），再启动 Geany。
2. 打开 `工具(Tools) → 插件管理器(Plugin Manager)`，应能看到 **Markdown** 插件且已勾选启用（插件管理器里 `插件加载` 总开关 `load_plugins` 需为 true）。
3. 默认在右侧**侧边栏**（若偏好设置 Position 选了 Message Window 则在底部消息窗口）出现 **`Markdown Preview`** 标签页。
4. 打开一个 `.md`（Markdown 文件类型）文档，预览区实时显示渲染结果；修改设置后重启即可持久生效。

## 故障排查

- **重启后插件没加载 / 侧边栏没有 `Markdown Preview`**：多半是 `session.conf` 覆盖。检查 `~/.config/geany/geany.conf` **和** `session.conf` 两个文件 `[plugins]` 段是否都有 `load_plugins=true`、正确的 `custom_plugin_path=...` 且 `active_plugins=` 包含 `markdown.so`。若刚才是 Geany 开着时改的 conf，Geany 退出时已把内存旧值写回 `session.conf` —— 请**先完全退出 Geany** 后重跑 `./install.sh --prefix <原前缀>`，再启动 Geany。
- **换了新 `.so` 但行为还是旧的**：本插件用 `plugin_module_make_resident()` 常驻内存（防止 GType 重复注册崩溃），在插件管理器里取消勾选再勾选**不会重新加载新二进制**。任何升级/改配置后都必须**完全退出并重启 Geany**。
- **Ctrl+C / Ctrl+A 复制/全选没反应**：先用鼠标**点击预览区域让它获得焦点**再按快捷键（焦点在编辑器时按 Ctrl+C/Ctrl+A 依然是编辑器的复制/全选，这是刻意设计）。也可在预览上右键选择 `Copy` / `Select All`。
- **编译报错 `Package gtk+-3.0 / webkit2gtk-4.1 / geany was not found`**：`make plugin` 需要 `pkg-config` 和 GTK3、WebKitGTK 4.1（非 4.0）、Geany 的开发头文件包（如 Debian/Ubuntu 上的 `libgtk-3-dev`、`libwebkit2gtk-4.1-dev`、`libgeany-dev`，包名以发行版为准）。
- **想回滚配置或插件二进制**：到 `~/.config/geany/` 找 `geany.conf.bak.<时间戳>`、`session.conf.bak.<时间戳>`，到 `<前缀>/lib/geany/plugins/` 找 `markdown.so.bak.<时间戳>`，先退出 Geany 再复制回原文件名。

## md2html 参数

```
md2html [--standalone] [--template FILE] [--title TITLE] [--theme light|dark]
        [--css FILE] [--toc | --no-toc] [--toc-depth N] [--no-gfm] [--allow-html]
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
| `--no-toc` | 彻底关闭目录：模板 `@@toc@@` 置空串，正文 `[TOC]` 也不生成目录。与 `--toc` 互斥，**后写的覆盖先写的**（`--toc --no-toc` 关、`--no-toc --toc` 开），并优先于 front matter `toc: true` | 关闭 |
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
| `[render]` | `toc` | `true` / `false` | `true` | 是否显示目录：同时控制模板 `@@toc@@` 与正文独立一行 `[TOC]`；`false` 时二者都不生成 `<nav class="toc">` |
| `[render]` | `toc_depth` | 整数 `1`–`6` | `3` | TOC 最大标题级数（对应 core 的 `MD_OPT_TOC_DEPTH(n)`）；超出深度的标题不进 TOC 但仍有 `id`；非法/越界值按 `3` |

**偏好对话框**（Plugin Preferences）：在 Position / Font / Code Font / BG Color / FG Color / Template 之后依次新增：
Theme（`light`/`dark` 下拉框）、GFM（复选框）、Allow HTML（复选框）、Scroll Sync（复选框）、**Show TOC**（复选框）与 **TOC depth**（`1`–`6` 数值框 `GtkSpinButton`）。
点 OK / Apply 时通过 GObject 属性写入 keyfile 的 `[render]` 段并**立即保存**到 `markdown.conf`；`viewer.c` 从同样的 `markdown_config_get_bool/get_str/get_int` 读取 `theme`/`gfm`/`allow_html`/`toc`/`toc_depth`，`scroll_sync` 由 `plugin.c` 读取，读、写、用三处键名与默认值完全一致。

**插件运行行为**：

- **预览不卡死**：`viewer.c` 不再在信号回调中跑嵌套主循环；WebKit 加载完成后的滚动位置恢复放到 `g_idle_add` 中执行；`markdown_viewer_set_markdown` 对相同文本与编码直接返回不排队；`markdown_viewer_queue_update` 最多只保留一个 idle source；`markdown_viewer_update_view` 在入口清零 `update_handle` 并返回 `FALSE`，不手动移除正在运行的 idle source；所有 idle 句柄在 `finalize` 中清理。编辑时保留 idle 合并防抖。
- **滚动同步**：`editor-notify` 收到 `SCN_UPDATEUI`（滚动或光标变化）时按 idle 节流合并，读取 `SCI_GETFIRSTVISIBLELINE`（经 `SCI_DOCLINEFROMVISIBLE` 换算）与 `SCI_GETLINECOUNT` 计算比例 `ratio`（限制在 `[0,1]`），调用 `webkit_web_view_evaluate_javascript` 执行 `window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight))`；信息缺失或 `scroll_sync=false` 或预览隐藏时静默跳过。
- **保存即刷新**：连接 Geany `document-save` 与 `document-save-as` 信号，保存时同步取消 pending idle 并立即刷新预览（编辑防抖不受影响）。
- **预览快捷键与右键菜单（复制/全选）**：
  - `Ctrl+C` 复制预览中选中的文本到系统剪贴板（`webkit_web_view_execute_editing_command(..., WEBKIT_EDITING_COMMAND_COPY)`），`Ctrl+A` 全选预览（`WEBKIT_EDITING_COMMAND_SELECT_ALL`）。
  - 实现方式：`md_plugin_init` 只把 `key-press-event` 连接在预览 WebView 控件上（不挂到 Geany 主窗口或全局），处理函数 `markdown_viewer_key_press` 先确认 webview 拥有焦点且按下 `GDK_CONTROL_MASK`，执行命令后返回 `TRUE` 阻止事件继续传给 Geany 主窗口加速器；**编辑器里的 `Ctrl+C`/`Ctrl+A` 完全不受影响**。
  - 预览右键菜单：`Copy`、`Select All`、`Copy as Plain Text`。无选区时 `Copy` 与 `Copy as Plain Text` 自动置灰（复用 WebKit 默认菜单 `Copy` 项的可用状态判断），`Select All` 保持可用；`Copy as Plain Text` 取 `window.getSelection().toString()` 写入系统剪贴板。
- **导出 HTML**：Tools 菜单 `Export Markdown as HTML...` 走 `markdown_viewer_get_export_html()` → core 的 `md_render_document_ex(text, len, NULL, NULL, opts, theme, NULL)`。模板、标题、GFM/清洗/着色、`toc`/`toc_depth` 选项都与预览同源，因此导出结果与
  `md2html --standalone (--toc|--no-toc) --toc-depth <toc_depth> --theme <theme>`（当 `gfm=false` 加 `--no-gfm`，当 `allow_html=true` 加 `--allow-html`；`toc=true` 对应 `--toc`，`toc=false` 对应 `--no-toc`）**逐字节一致**。
  导出对话框默认文件名为 `<源文件基名>.html`（源文件名去掉最后一个扩展名后加 `.html`，如 `notes.v1.md` → `notes.v1.html`，未保存文档回退 `untitled.html`）。

## 版权与许可

- 插件主体（`plugin/`）源自上游 geany-plugins 的 `markdown` 插件（原作者 Matthew Brush，GPL-2.0-or-later），源文件头部保留了上游版权与 GPL 声明。
- 根目录 `LICENSE`（GPL-2.0）原样保留未改动；本仓库的修改与新增文件同样遵循 GPL-2.0-or-later。
- `vendor/md4c/` 为第三方 Markdown 解析器（MIT 许可证，见 `vendor/md4c/LICENSE.md`），未做任何修改。

## 测试约定

- `tests/cases/<name>.md` 与同名 `.html`（当前输出的金样，共 22 个用例：原有 12 个 + 新增 10 个覆盖 8 种新语言、slug 边界/冲突、默认 TOC 深度、front matter 正常/未闭合/`toc:false`）；改渲染行为要一起更新金样，不删旧用例、不改弱断言
- `tests/run-tests.sh` 末尾打印 `pass=N fail=M`（要求 `pass ≥ 60`、`fail=0`），全过返回 0；除金样外还覆盖各 CLI 参数与退出码、`--watch` 实测、`--out` 实测、front matter 转义、TOC 深度边界、幂等检查、旧 API 纯 libc 链接测试、插件源码不变量检查
