# geany-markdown 中文说明（0.4.4）

本文档是本仓库唯一的中文文档；完整、权威的说明请参考英文版 [README.md](README.md)，逐条验证记录见英文版 [docs/VERIFICATION.md](docs/VERIFICATION.md)。

## 构建、测试与工程目标

- `make`：编译 `bin/md2html`（core 纯 libc）。
- `make lint`：`gcc -std=gnu99 -fsyntax-only -Wall -Wextra -Wpedantic -Werror` 检查 core/cli（有 GTK/WebKit/Geany 开发包时连同 plugin 一起检查），零警告。
- `make test`：先跑 lint，再跑全部金样、CLI、配置、打包、i18n 与 P1–P38 测试。
- `make bench`：生成 ~1 MB / 2000 标题文档测试冷渲染耗时（要求 < 1.5 s）与缓存命中加速。
- `make demo`：用空文档、大文档、2000 标题、表格对齐、任务列表、脚注、多语言代码块、搜索样例及自定义 CSS 渲染 13 份 HTML 到临时目录，并现场演示 C 层 Join Lines 结果与摘要（保留输出目录供查看）。
- `make dist`：打源码包 `geany-markdown-0.4.4.tar.gz`（排除 `bin/`、`build/`、`.git`）。
- `make verify`：在两个独立临时目录从零完整验收两遍（构建 + lint + test + P19–P38 行为断言 + bench + demo + 源码包解包构建），断言两遍确定性摘要一致。

## 安装、卸载与排错

```bash
./install.sh --prefix ~/.local      # 用户目录安装（自动备份并同时写 geany.conf 和 session.conf）
./install.sh --uninstall --prefix ~/.local
make install PREFIX=~/.local        # 手动安装（需自己按打印提示改两个配置文件的 [plugins]）
sudo make install PREFIX=/usr/local
```

加载成功标志：完全退出并重启 Geany（`pgrep geany` 无残留）后，插件管理器里 `Markdown Preview` 已启用，侧边栏（或底部消息窗口）出现 `Markdown Preview` 标签。

常见坑：`session.conf` 会在 Geany 退出时覆盖 `geany.conf` 的 `[plugins]`，所以改配置前**先完全退出 Geany**；插件做了 GType 常驻保护，替换 `.so` 后必须**重启整个 Geany 进程**，在插件管理器里重勾不会重新加载二进制。

## 快捷键（可配置 Geany Keybindings；预览默认 Ctrl+Shift+Alt，P19/P32）

改键冲突时：打开 Geany `编辑 → 首选项 → Keybindings`（快捷键页），找到 `Markdown Preview:` 开头的条目（或 Join Lines 项），点击快捷键列按下新组合并确定即可立即生效。插件自身选项入口为 `Tools -> Plugin Manager -> Markdown Preview -> Preferences`（插件管理器里选中 `Markdown Preview` 点 Preferences）。

预览快捷键注册为 **Geany 插件 keybindings**，在 `编辑 → 首选项 → Keybindings` 中能找到 `Markdown Preview: ...` 条目并可自行改键。不带 Shift 的旧预览绑定**已全部去掉**，编辑器的 `Ctrl+C`、`Ctrl+A`、`Ctrl+0`、`Ctrl+-`、`Ctrl+F` 完全不受影响。

| 功能 | 默认快捷键（Ctrl+Shift+Alt 组合避免 Geany 2.0 出厂键位冲突） |
|------|-----------|
| 复制预览选中内容 | `Ctrl+Shift+Alt+C`（`Ctrl+Shift+C` 会跟出厂键位冲突，已更换） |
| 预览全选 | `Ctrl+Shift+Alt+A` |
| 预览放大（0.1 步进） | `Ctrl+Shift+Alt++`（Ctrl+Shift+Alt 按 `+`/`=`） |
| 预览缩小（0.1 步进） | `Ctrl+Shift+Alt+-` |
| 缩放复位 1:1 | `Ctrl+Shift+Alt+0` |
| 打开预览搜索 | `Ctrl+Shift+Alt+F`（`Ctrl+Shift+F` 是出厂“在文件中查找”，故加 Alt） |
| 编辑器合并行 Join Lines（仅 Markdown） | `Ctrl+J`（非 Markdown 文件返回 FALSE 交给 Geany 默认处理，不改动文本） |
| 刷新预览（Tools 菜单项） | 默认未绑定（可在 Keybindings 自行设置） |
| 切换预览位置 侧边栏/消息窗口（Tools 菜单项） | 默认未绑定（可在 Keybindings 自行设置） |

桌面验证：全新默认配置下预览拖选文字按 `Ctrl+Shift+Alt+C`，终端运行 `xclip -o -selection clipboard` 能拿到选中文本；再按 `Ctrl+Shift+Alt+A` 和 `Ctrl+Shift+Alt+C` 能拿到全文；编辑器里 `Ctrl+C` 正常。

预览搜索条（P22）：顶部条输入即时高亮，回车下一个，`Shift+回车` 上一个，`Esc` 关闭并清除高亮；无匹配时输入框变红并显示 `0 / 0`。搜索条按键不会传给编辑器。

右键菜单顺序（P20）：`Copy`、`Copy as Plain Text`、`Select All`（前两个在无选区时置灰）。

## 主题三态、自定义 CSS 与交互（P21、P23–P27）

- 主题 `[render] theme` 支持 `light` / `dark` / `auto`（默认 **`auto`**），偏好设置下拉为 `Light` / `Dark` / `Follow editor`（浅色/深色/跟随编辑器）。`light`/`dark` 强制使用主题前景背景色，模板里的背景色不会盖掉主题（修复了 light 仍深色底的 bug）。`auto` 读取编辑器背景亮度，切换文档或改变编辑器配色时自动跟随。CLI 的 `--theme` 也支持 `auto`（CLI 无编辑器，映射为 light）。
- 自定义 CSS：配置 `[render] custom_css`，偏好设置里 `Custom CSS` 文件选择器可选文件或点 `Clear` 清空。文件读不到时打印警告并继续渲染；预览和导出 HTML 都会带上这份 CSS（等价于 CLI `--css`），CLI `--css` 原有行为不变。
- 代码块右上角都有 `Copy` 按钮（没有语言标签的代码块也有），复制的是纯代码文本，按钮在 `<pre>` 外不会被一起复制；语言标签随 light/dark 主题。
- 任务列表勾选写回（P24）：预览里点击 GFM 复选框会把编辑器对应行 `- [ ]` 与 `- [x]` 互换，用 Scintilla 撤销组包裹（编辑器里 Ctrl+Z 一次撤销），预览立即刷新。文档已改找不到对应任务或非 Markdown 文档时安全忽略不崩。
- 目录当前章节高亮（P25）：预览滚动时 `nav.toc` 中当前章节链接加 `.md-toc-active` 高亮；点击目录链接仍然页内平滑跳转不刷新整页。
- 链接行为（P14）：`#anchor` 页内跳转，`http(s)://` 用系统默认浏览器打开（预览不变），相对文件链接忽略不跳走。
- 缩放（P15）：范围 0.5–3.0、步进 0.1，`[render] zoom=1.0` 持久化，偏好设置有 `Zoom` 数值框。

## TOC、GFM 与性能缓存（P11、P27、P28）

- TOC 默认开启（`toc=true`），默认深度 2（`toc_depth=2`）；旧配置显式 `toc_depth=N` 仍按 N 生效。`toc=false` / `--no-toc` 时 `@@toc@@` 为空且正文 `[TOC]` 也不展开。
- 表格对齐：`:--` / `:-:` / `--:` 输出 `align` 和 `style="text-align: left|center|right"`；无对齐列不加样式。
- 脚注：引用处与尾注双向链接，重复引用有独立 `fnref` id；即使标题叫 `fn-1` 与尾注 id 冲突也会自动改名加后缀，保证所有 `id` 不重复。
- 缓存（P28）：core 内置 8 槽 LRU 渲染缓存，同一内容同一选项重复渲染不重复解析（返回新拷贝保证调用方释放安全）；内容或选项变化必然重新渲染。`make bench` 实测 1 MB / 2000 标题冷渲染约 65–105 ms（远小于 1.5 s 上限）。


### 0.4.4 其他新增

- **代码块 Copy 按钮反馈（P34）**：点击后纯代码写入系统剪贴板，按钮显示 `Copied!`（绿色样式）约 2 秒后恢复；失败显示 `Copy failed!`（红色样式）约 2 秒后恢复；无语言标签的代码块也可用；提示文案已进翻译目录（`Copied!`/`Copy failed!` 对应中文 `已复制！`/`复制失败！`）。
- **Join Lines 边界规则（P35）**：无选区合并当前行与下一行（去行尾空白，行间保留一个空格，首行缩进保留，空行不产生多余空格）；最后一行无操作不改动；有选区合并选区覆盖的完整行（选区末尾恰在下一行行首时下一行不算入）；合并后光标在合并行末尾，一次 Ctrl+Z 可撤销。只处理 `.md` / `.markdown`（或无文件名但 Markdown 类型），其它文件类型不拦截、不动编辑器内容。
- **更多高亮语言（P36）**：在已有 ruby/kotlin/swift/php 等基础上新增 `lua`（支持 `--` 行注释和 `--[[ ]]` 块注释）、`toml`、`ini`、`dockerfile`（指令不区分大小写）等，共 24 种语言族 / 41 个围栏标签，仍只有三类 token，`--no-highlight` 可关。
- **预览滚动 → 编辑器同步（P37）**：配置 `[render] scroll_sync_back`（默认 `true`）与偏好设置 `Preview Scroll Sync` 复选框，按比例滚动编辑器到对应行附近；用 JS `__mdSuppressPreviewScroll` 标志、C 端 200ms/150ms 时间窗和 60ms 节流以及 ±1 行容差防止双向回环打架。原编辑器 → 预览同步保留。
- **本地预览服务器（P38）**：`md2html --serve PORT 文件.md` 只绑定 `127.0.0.1`，打印 `http://127.0.0.1:PORT/` 地址；访问 `/` 返回当前文件完整 HTML，页面每 700ms 轮询 `/__md_version` 自动刷新；文件变化重请求即更新；端口被占用退出码非 0（1），参数错误退出码 2；按 Ctrl+C 干净退出（退出码 0）。只用标准库 socket，不外网连接。

## 切换插件界面语言（P17）

```bash
make translations
./install.sh --prefix ~/.local

# 中文界面
LANGUAGE=zh_CN:zh LC_ALL=C.UTF-8 geany
# 英文界面
LANGUAGE=en_US:en LC_ALL=C.UTF-8 geany
```

找不到对应 `.mo` 时自动回退英文。新增语言：用 `po/geany-markdown.pot` 新建 `po/<lang>.po` 翻译后执行 `make translations`（会自动编译 `po/` 下所有 `.po`）。

## 许可与出处

插件源自 geany-plugins 中 Matthew Brush 的 `markdown` 插件（GPL-2.0+），根目录 `LICENSE` 与上游版权头保留未改；`vendor/md4c/` 为 MIT 许可且未修改。
