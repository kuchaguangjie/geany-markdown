# CHANGELOG

## 0.3.3

- **渲染扩展**：
  - 代码块高亮新增 8 种语言：`rust`（`rs`）、`java`、`css`、`sql`、`yaml`（`yml`）、`xml`、`diff`（`patch`）、`markdown`（`md`），仍只用 `.tok-kw`/`.tok-str`/`.tok-com` 三类，`--no-highlight` 可关闭。
  - 标题 slug 边界：纯标点/纯 emoji 标题回退 `section`；重复 slug 依次 `-2`、`-3`（含与字面 `section-2` 冲突）；已有 `id` 的标题不重复加。
  - TOC 深度：`--toc-depth N`（1–6，默认 3，非法值退出码 2）；超过深度的标题不进 TOC 但仍生成 `id`。
  - YAML front matter：解析 `title`（HTML 转义，`--title` 优先）与 `toc`（布尔）；front matter 不进正文。
  - 文件输出与 watch：`--out FILE`、`--watch`（500ms mtime 轮询）；`--help` 补齐。
- **测试与文档**：金样 12 → 22 个；`run-tests.sh` 覆盖参数/退出码/`--out`/`--watch`/front matter/幂等/旧 API libc 编译；README 与 `docs/ARCHITECTURE.md` 同步。
- **已知缺口（留给后续）**：插件偏好对话框缺 `[render]` 控件、预览卡死、无滚动同步、预览快捷键被 Geany 截走、无右键菜单、导出与 CLI 不一致、无安装脚本、无英文文档与 gettext、无 lint/CI。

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
