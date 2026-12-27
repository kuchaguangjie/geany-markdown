# geany-markdown 中文说明（0.4.2）

本文档是本仓库唯一的中文文档；完整、权威的说明请参考英文版 [README.md](README.md)。插件界面文案默认为英文 `msgid`，通过 gettext 提供中文翻译。

## 构建与测试

- `make`：编译命令行渲染器 `bin/md2html`（core 只用 libc）。
- `make lint`：用 `gcc -fsyntax-only -Wall -Wextra -Wpedantic -Werror` 检查 `core/`、`cli/`；若系统有 `gtk+-3.0`/`webkit2gtk-4.1`/`geany` 的 pkg-config 开发包，也会同样严格检查 `plugin/`。
- `make test`：先跑 `make lint`，再运行金样与参数测试（要求 `fail=0`）。
- `make plugin`：需要 GTK3、WebKitGTK **4.1**、Geany 的开发包，生成 `build/markdown.so`。
- `make translations`：用 `msgfmt` 把 `po/*.po` 编译到 `locale/<语言>/LC_MESSAGES/geany-markdown.mo`。

## 安装与卸载

推荐用 `install.sh`（自动做带时间戳的备份，并同时写 `geany.conf` 和 `session.conf` 的 `[plugins]` 段）：

```bash
# 用户目录安装（默认前缀 ~/.local）
./install.sh --prefix ~/.local

# 完全退出 Geany（确认 pgrep geany 无进程）后再启动 Geany
```

手动 Makefile 方式：

```bash
make install PREFIX=~/.local                 # 用户目录：~/.local/lib/geany/plugins/
sudo make install PREFIX=/usr/local          # 系统目录：/usr/local/lib/geany/plugins/
```

手动方式需自己在 `geany.conf` **和** `session.conf` 的 `[plugins]` 段写上 `load_plugins=true`、`custom_plugin_path=...`、`active_plugins=`（已有其他插件用分号追加 `markdown.so`）。

卸载：

```bash
./install.sh --uninstall --prefix ~/.local   # 删除 .so 并清理两个配置文件的 active_plugins
make uninstall PREFIX=~/.local               # 只删除 .so
```

## 常见坑

- **session.conf 覆盖**：Geany 退出时把内存里的 `[plugins]` 写进 `session.conf`，启动时 `session.conf` 覆盖 `geany.conf`。所以改配置/装插件前**先完全退出 Geany**（只关窗口不够），改完再重启。若开着 Geany 跑过脚本导致配置被覆盖，完全退出后重跑一次 `./install.sh --prefix <前缀>` 即可。
- **换 `.so` 必须重启整个 Geany**：插件做了 GType 常驻保护，在插件管理器里取消勾选再勾选不会加载新二进制。
- 加载成功标志：工具 → 插件管理器里 `Markdown` 已勾选，侧边栏（或底部消息窗口，取决于 Position）出现 `Markdown Preview` 标签。

## 预览快捷键、链接与缩放

- **复制/全选（P10）**：快捷键直接接在预览 `WebKitWebView` 本体上（同时挂 `key-press-event` 与 GTK>=3.24 的 `GtkEventControllerKey`），不再检查外层 `gtk_widget_is_focus()`。`Ctrl+C` 复制选中文本，`Ctrl+A` 全选；编辑器里的 Ctrl+C/Ctrl+A 不受影响。验证：拖选文字按 Ctrl+C 后执行 `xclip -o -selection clipboard` 能拿到文字。
- **右键菜单**：`Copy`、`Select All`、`Copy as Plain Text`；无选区时复制项置灰。
- **缩放（P15）**：`Ctrl+0` 复位 1.0，`Ctrl+=` / `Ctrl++` 放大 0.1，`Ctrl+-` 缩小 0.1（范围 0.5–3.0），写入 `[render] zoom` 持久化，偏好设置里也有 `Zoom` 数值框。
- **链接（P14）**：点 `#anchor` 页内滚动跳转不刷新整页；点 `http(s)://` 用系统默认浏览器打开且预览不变；相对文件链接忽略不跳转。

## 目录与代码块

- TOC 默认开启（`toc=true`），**默认深度改为 2**（`toc_depth=2`，超过 2 级的标题仍生成 `id` 但不进目录）。旧配置显式写的 `toc_depth=N`（1–6）仍按 N 生效。CLI 对应 `--toc`、`--no-toc`（与 `--toc` 后写覆盖先写）、`--toc-depth N`（默认 2）。
- 带语言标记的代码块会显示语言标签 `<div class="code-lang">...</div>`（配色随 light/dark 主题），无语言标记的代码块不显示标签。支持 `python/go/js/javascript/ts/typescript/rust/java/c/cpp/c++/html/css/json/yaml/sql/bash/sh/xml/diff/markdown` 等，仍只用 `.tok-kw`/`.tok-str`/`.tok-com` 三类 token，`--no-highlight` 关闭 token 着色。

## 切换插件界面语言与新增语言（P17）

插件使用 gettext，域名 `geany-markdown`，查找目录为编译时的 `<PREFIX>/share/locale`（可用环境变量 `GEANY_MARKDOWN_LOCALEDIR` 指定自定义目录）。找不到对应 `.mo` 时自动回退英文。

```bash
make translations                 # 生成 locale/zh_CN/LC_MESSAGES/geany-markdown.mo
./install.sh --prefix ~/.local    # 安装 .mo 到 ~/.local/share/locale/...

# 用中文界面启动 Geany
LANGUAGE=zh_CN:zh LC_ALL=C.UTF-8 geany

# 强制英文界面启动 Geany
LANGUAGE=en_US:en LC_ALL=C.UTF-8 geany
```

**新增语言**（例如法语）：复制 `po/geany-markdown.pot` 为 `po/fr.po`，头部设置 `"Language: fr\n"`，翻译所有 `msgstr`（保留 `%s` 占位符），运行 `make translations` 即会自动生成 `locale/fr/LC_MESSAGES/geany-markdown.mo`，再用上述 `LANGUAGE=fr LC_ALL=C.UTF-8` 启动即可。新增含 `_()` 的源文件时记得同步加入 `po/POTFILES.in`。

## 许可与出处

插件源自 geany-plugins 中 Matthew Brush 的 `markdown` 插件（GPL-2.0+），根目录 `LICENSE`（GPL-2.0）与源文件上游版权声明保留未动。`vendor/md4c/` 为 MIT 许可第三方源码，未做任何修改。
