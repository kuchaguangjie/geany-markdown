# CHANGELOG

## 0.4.1

- **P7 预览复制/全选与右键菜单**：`md_plugin_init` 在预览 WebView 上单独连接 `key-press-event`（`on_viewer_key_press` → `markdown_viewer_key_press`），仅在 webview 有焦点且按 Ctrl 时执行 `webkit_web_view_execute_editing_command`（`Ctrl+C` → `WEBKIT_EDITING_COMMAND_COPY`，`Ctrl+A` → `WEBKIT_EDITING_COMMAND_SELECT_ALL`）并返回 `TRUE` 截停向主窗口加速器传播，不影响编辑器快捷键。预览 `"context-menu"` 信号弹出 `GtkMenu`（`Copy`、`Select All`、`Copy as Plain Text`）：无选区时 `Copy` / `Copy as Plain Text` 置灰；`Copy as Plain Text` 用 JS 取选区纯文本写系统剪贴板；菜单在 `finalize` 销毁。
- **P8 TOC 开关与深度可配置**：`[render]` 新增 `toc`（bool，默认 `true`）与 `toc_depth`（1–6，默认 3；越界回退 3）；新增 `markdown_config_get_int` / `set_int` 与 `toc` / `toc-depth` GObject 属性；偏好对话框在 Scroll Sync 之后新增 `Show TOC` 勾选框与 `TOC depth` 1–6 数值框，OK/Apply 写回 `markdown.conf`。core 新增 `MD_OPT_NO_TOC` 选项位，`viewer.c` 据 `toc` 加 `MD_OPT_TOC` 或 `MD_OPT_NO_TOC` 并用 `MD_OPT_TOC_DEPTH(n)` 传深度；`toc=false` 时 `@@toc@@` 置空且正文 `[TOC]` 也不生成目录。CLI 新增 `--no-toc`（与 `--toc` 互斥、后写覆盖先写，优先于 front matter `toc: true`），插件导出与对应 CLI 命令逐字节一致。老 `[render]` 无此两项按默认值工作。
- **P9 安装与发布**：`Makefile` 新增 `install`（装到 `$(PREFIX)/lib/geany/plugins/` 并打印 `custom_plugin_path=`、`active_plugins=`、`load_plugins=true` 配置行）与 `uninstall`（支持 `PREFIX`、`DESTDIR`）。根目录新增可执行 `install.sh`（bash，`set -e`，支持 `--prefix`、`--uninstall`、`--config-dir`）：编译 → 时间戳备份 `.bak.YYYYmmddHHMMSS` → 拷贝 `.so` → 用 POSIX awk 同时更新 `geany.conf` 与 `session.conf` 的 `[plugins]`（保留其他插件与段落，幂等去重），警告运行中的 Geany 并提示完全退出重启。`README.md` 新增「安装」「故障排查」「版权与许可」段，保留上游 GPL-2.0+ `LICENSE` 与出处说明。
- 版本号升至 `0.4.1`（`MD2HTML_VERSION` 与插件元数据）；`run-tests.sh` 新增 P7/P8/P9 测试（含在临时目录与 fake HOME 下实测 `install.sh`、`make install/uninstall` 且不碰真实 home），`make test` 达 `pass=273 fail=0`；`README.md` 与 `docs/ARCHITECTURE.md` 同步更新。

## 0.4.0

- **P1 预览防卡死**：`viewer.c` 去掉信号回调中的嵌套主循环（滚动位置恢复改到 `WEBKIT_LOAD_FINISHED` 后的 idle 回调中执行）；`markdown_viewer_set_markdown` 对相同文本与编码不再重复排队；`markdown_viewer_queue_update` 单 idle 合并；`markdown_viewer_update_view` 入口清零 `update_handle` 并返回 `FALSE`，不再 `g_source_remove` 正在运行的自己；`conf` 引用计数、信号与 idle source 在属性切换/`finalize` 中正确清理。
- **P2 偏好设置界面**：偏好对话框在 Template 之后新增 Theme（light/dark 下拉）、GFM、Allow HTML、Scroll Sync 控件；新增 `theme`/`gfm`/`allow-html`/`scroll-sync` GObject 属性与 `markdown_config_set_bool`/`set_str`；OK/Apply 立即写回 `markdown.conf` 的 `[render]`（`theme`/`gfm`/`allow_html`/`scroll_sync`）。旧配置无 `[render]` 段按默认值（`light`/`true`/`false`/`true`）工作。`viewer.c` 从同样三项读取渲染参数。
- **P3 滚动同步与保存刷新**：编辑器 `SCN_UPDATEUI`（滚动/光标移动）按首可见行占全文行数比例经 `webkit_web_view_evaluate_javascript` 执行 `window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight))`，idle 节流、比例限幅到 `[0,1]`，拿不到信息安全跳过；`scroll_sync`（默认 `true`）写入 `[render]` 并可在偏好界面开关。连接 `document-save`/`document-save-as`，保存立即刷新预览，编辑防抖保留。
- **P4 导出 HTML 与 CLI 一致**：导出改为调用 `markdown_viewer_get_export_html()` → `md_render_document_ex`（`template=NULL` 用 core 内置默认模板、`title=NULL` 支持 front matter 标题），与 `md2html --standalone --toc --theme <theme>`（按 `gfm`/`allow_html` 加 `--no-gfm`/`--allow-html`）逐字节一致（含 `@@toc@@` 与正文 `[TOC]` 替换）；导出对话框默认文件名 `<源文件基名>.html`；默认生成的 `template.html` 与 core 内置默认模板相同（新增 `md_default_template()`）。
- **P5 渲染扩展**：
  - 代码块高亮新增 8 种语言：`rust`（`rs`）、`java`、`css`、`sql`（大小写不敏感关键字、`--` 与块注释）、`yaml`（`yml`）、`xml`、`diff`（`patch`）、`markdown`（`md`），仍只用 `.tok-kw`/`.tok-str`/`.tok-com` 三类，`--no-highlight` 可关闭。
  - 标题 slug 边界：纯标点（含中文/全角标点）/纯 emoji 标题回退 `section`；重复 slug 依次 `-2`、`-3`，全局去重覆盖与字面 `section-2`/`section` 冲突；已有 `id` 属性的标题不重复加 `id` 并保持原标签、TOC 链接到已有 `id`；slug/TOC 链接改用动态缓冲，消除超长标题截断及去重死循环隐患。
  - TOC 深度：`--toc-depth N`（1–6，默认 3，非法值退出码 2）；超出深度的标题不进 TOC 但仍生成 `id`；core 通过 `MD_OPT_TOC_DEPTH(n)` 宏编码在 `opts` 中，旧 API 签名不变。
  - YAML front matter：文档以独立 `---` 开头且有结束行 `---`（或 `...`）时解析 `title`（`@@title@@`/`<title>`，HTML 转义，`--title` 优先）与 `toc`（布尔，覆盖 `MD_OPT_TOC`），front matter 不进正文；未闭合或无 front matter 行为不变。
  - 文件输出与 watch：新增 `--out FILE`（写文件，内容同 stdout 模式）与 `--watch`（配合 `--out` 和输入文件，首次立即渲染，每 500ms 检查 mtime 变更后重渲染）；`--help` 补齐全部参数说明；`MD2HTML_VERSION` 更新为 `0.4.0`。
- **P6 测试与文档**：金样用例从 12 增至 22（新增 10 个，`tests/cases/13-*` 至 `22-*`）；`run-tests.sh` 覆盖 P5 全部边界、`--out`/`--watch` 实测、幂等性、旧 API 纯 libc 编译运行、插件源码不变量检查；`make test` 达 `pass=203 fail=0`；同步 `README.md`（参数/配置表）与 `docs/ARCHITECTURE.md`（管线与已知缺口）。

## 0.3.0（本地自用版）

- GFM 扩展：表格 / 任务列表 / 删除线 / 宽松自动链接 / 脚注（`--no-gfm` 可回退 CommonMark）
- 标题锚点（中文保留、重名 `-2/-3`）与 TOC（`--toc` / `[TOC]` 占位 / 模板 `@@toc@@`）
- 默认禁用原始 HTML 并转义；`--allow-html` 放行；`javascript:` 链接编码；`@@title@@` 转义
- 代码块轻量着色（c/go/python/js/json/bash，`.tok-kw/.tok-str/.tok-com`，`--no-highlight` 关闭）
- `--theme light|dark` 内置主题 CSS、`--css FILE`、模板 `@@css@@`
- md2html 新增参数 `--toc --no-gfm --allow-html --theme --css --no-highlight`，未知参数退出码 2
- 插件：viewer 走 `md_render_html_ex`（GFM/清洗/着色/TOC），模板替换补 `@@toc@@ @@css@@`；`conf.c` 新增 `[render]` 段读取（theme/gfm/allow_html）
- 测试：新增 3 个用例（TOC / 脚注 / 中文标题），`run-tests.sh` 覆盖全部参数，`pass=40 fail=0`

## 0.2.0

- 从 geany-plugins 2.0 的 markdown 插件抽出独立仓库
- 渲染核心改为 vendor/md4c（CommonMark 方言），去掉 Discount / peg-markdown 依赖
- core 提供与 GTK 无关的 API；新增 cli/md2html 与金样测试
