#!/usr/bin/env bash
# geany-markdown 安装/卸载脚本：
#   编译插件 -> 备份（带时间戳）-> 拷贝 markdown.so -> 同时修改 geany.conf 与 session.conf 的 [plugins] 段。
# 为什么要同时改 session.conf：Geany 退出时会用内存里的 [plugins] 重写 session.conf，
# 而下次启动加载插件时 session.conf 会覆盖 geany.conf，只改 geany.conf 容易“装了没生效”。
set -e
set -u

usage() {
    cat <<'EOF'
用法: ./install.sh [--prefix DIR] [--uninstall] [--config-dir DIR]

  --prefix DIR      安装前缀，默认 $HOME/.local（插件装到 DIR/lib/geany/plugins/markdown.so）
  --uninstall       卸载插件，并从 geany.conf / session.conf 的 active_plugins 中移除 markdown.so
  --config-dir DIR  Geany 配置目录（geany.conf 与 session.conf 所在目录），默认遵循 XDG_CONFIG_HOME，
                    缺省 ~/.config/geany；也可设环境变量 GEANY_CONFIG_DIR
  -h, --help        显示本帮助

特性：
  * 同时写入 geany.conf 和 session.conf 的 [plugins]：
      load_plugins=true
      custom_plugin_path=<PREFIX>/lib/geany/plugins
      active_plugins=<保留原有插件并追加>markdown.so
  * 覆盖前为已存在的 markdown.so、geany.conf、session.conf 创建 .bak.YYYYmmddHHMMSS 时间戳备份
  * 不改真实的其他插件配置；最后提示完全退出并重启 Geany
EOF
}

PREFIX_ARG=""
UNINSTALL=0
GEANY_CONF_DIR="${GEANY_CONFIG_DIR:-}"

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix)
            if [ $# -lt 2 ]; then
                echo "install.sh: --prefix 需要一个目录参数" >&2
                exit 2
            fi
            PREFIX_ARG="$2"
            shift 2
            ;;
        --prefix=*)
            PREFIX_ARG="${1#--prefix=}"
            shift
            ;;
        --uninstall)
            UNINSTALL=1
            shift
            ;;
        --config-dir)
            if [ $# -lt 2 ]; then
                echo "install.sh: --config-dir 需要一个目录参数" >&2
                exit 2
            fi
            GEANY_CONF_DIR="$2"
            shift 2
            ;;
        --config-dir=*)
            GEANY_CONF_DIR="${1#--config-dir=}"
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "install.sh: 未知参数 $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

# 解析安装前缀（支持环境变量 PREFIX，默认 ~/.local）
if [ -n "$PREFIX_ARG" ]; then
    PREFIX="$PREFIX_ARG"
elif [ -n "${PREFIX:-}" ]; then
    PREFIX="${PREFIX}"
else
    PREFIX="$HOME/.local"
fi

case "$PREFIX" in
    "~")   PREFIX="$HOME" ;;
    "~/"*) PREFIX="$HOME/${PREFIX#~/}" ;;
esac
if [ -z "$PREFIX" ] || [ "$PREFIX" = "/" ]; then
    echo "install.sh: 拒绝使用空或根目录作为 --prefix" >&2
    exit 2
fi

# 解析 Geany 配置目录
if [ -z "$GEANY_CONF_DIR" ]; then
    if [ -n "${XDG_CONFIG_HOME:-}" ]; then
        GEANY_CONF_DIR="$XDG_CONFIG_HOME/geany"
    else
        GEANY_CONF_DIR="$HOME/.config/geany"
    fi
fi
case "$GEANY_CONF_DIR" in
    "~")   GEANY_CONF_DIR="$HOME" ;;
    "~/"*) GEANY_CONF_DIR="$HOME/${GEANY_CONF_DIR#~/}" ;;
esac

SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TS="$(date +%Y%m%d%H%M%S)"
TMPF=""

cleanup_tmp() {
    if [ -n "${TMPF:-}" ] && [ -f "$TMPF" ]; then
        rm -f "$TMPF"
    fi
}
trap cleanup_tmp EXIT

backup_file() {
    # 存在则备份为 <file>.bak.<时间戳>（已存在同名时间戳备份时不覆盖旧备份）
    local f="$1" bak
    if [ -f "$f" ]; then
        bak="$f.bak.$TS"
        if [ -e "$bak" ]; then
            bak="$f.bak.$TS.$$"
        fi
        if ! cp -p "$f" "$bak" 2>/dev/null; then
            cp "$f" "$bak"
        fi
        echo "已备份: $f -> $bak"
    fi
}

# 用 POSIX awk 更新 INI 文件的 [plugins] 段（不依赖 python，不碰其他段与其他键）
# mode=install: 写 load_plugins=true / custom_plugin_path=<dir> / active_plugins（保留已有并加 markdown.so）
# mode=uninstall: 仅把 [plugins] 里 active_plugins 的 markdown.so 项去掉
update_plugins_section() {
    local f="$1" mode="$2"
    TMPF="$f.gm-tmp.$$"
    awk -v mode="$mode" -v pdir="$PLUGIN_DIR_ABS" '
    function trim(s) {
        gsub(/^[ \t\r]+|[ \t\r]+$/, "", s)
        return s
    }
    function merge_md(s,    n, a, i, tok, out, seen) {
        out = ""; seen = 0
        n = split(s, a, ";")
        for (i = 1; i <= n; i++) {
            tok = trim(a[i])
            if (tok == "") continue
            if (tok == "markdown.so") {
                if (seen) continue
                seen = 1
            }
            out = (out == "") ? tok : out ";" tok
        }
        if (!seen) out = (out == "") ? "markdown.so" : out ";markdown.so"
        return out
    }
    function strip_md(s,    n, a, i, tok, out) {
        out = ""
        n = split(s, a, ";")
        for (i = 1; i <= n; i++) {
            tok = trim(a[i])
            if (tok == "" || tok == "markdown.so") continue
            out = (out == "") ? tok : out ";" tok
        }
        return out
    }
    function flush_plugins() {
        if (!in_plugins) return
        if (mode == "install") {
            print "load_plugins=true"
            print "custom_plugin_path=" pdir
            print "active_plugins=" merge_md(ap_val)
        }
        in_plugins = 0
        ap_val = ""
    }
    {
        sub(/\r$/, "")
    }
    /^[ \t]*\[/ {
        flush_plugins()
        sec = $0
        sub(/^[ \t]*\[/, "", sec)
        sub(/\].*$/, "", sec)
        sec = trim(sec)
        if (sec == "plugins") {
            in_plugins = 1
            found_plugins = 1
            ap_val = ""
        }
        print $0
        next
    }
    {
        if (in_plugins) {
            if (mode == "install") {
                if ($0 ~ /^[ \t]*active_plugins[ \t]*=/) {
                    v = $0
                    sub(/^[^=]*=[ \t]*/, "", v)
                    ap_val = v
                    next
                }
                if ($0 ~ /^[ \t]*(load_plugins|custom_plugin_path)[ \t]*=/) {
                    next
                }
            } else {
                if ($0 ~ /^[ \t]*active_plugins[ \t]*=/) {
                    v = $0
                    sub(/^[^=]*=[ \t]*/, "", v)
                    print "active_plugins=" strip_md(v)
                    next
                }
            }
        }
        print $0
    }
    END {
        if (in_plugins) {
            flush_plugins()
        } else if (mode == "install" && !found_plugins) {
            print ""
            print "[plugins]"
            in_plugins = 1
            ap_val = ""
            flush_plugins()
        }
    }
    ' "$f" > "$TMPF"

    # 保留原文件权限写回
    cat "$TMPF" > "$f"
    rm -f "$TMPF"
    TMPF=""
}

if [ "$UNINSTALL" -eq 0 ]; then
    echo "==> 编译插件 (make plugin)"
    if ! make -C "$SRC_DIR" plugin; then
        echo "错误: 编译 markdown.so 失败。请确认已安装 pkg-config 及 gtk+-3.0、webkit2gtk-4.1、geany 的开发包。" >&2
        exit 1
    fi

    mkdir -p "$PREFIX/lib/geany/plugins"
    PLUGIN_DIR_ABS="$(cd "$PREFIX/lib/geany/plugins" && pwd)"

    # 备份已存在的插件二进制与两个配置文件
    backup_file "$PLUGIN_DIR_ABS/markdown.so"

    mkdir -p "$GEANY_CONF_DIR"
    touch "$GEANY_CONF_DIR/geany.conf" "$GEANY_CONF_DIR/session.conf"
    backup_file "$GEANY_CONF_DIR/geany.conf"
    backup_file "$GEANY_CONF_DIR/session.conf"

    echo "==> 安装 markdown.so 到 $PLUGIN_DIR_ABS/"
    cp "$SRC_DIR/build/markdown.so" "$PLUGIN_DIR_ABS/markdown.so"
    chmod 755 "$PLUGIN_DIR_ABS/markdown.so"

    echo "==> 同时更新 $GEANY_CONF_DIR/geany.conf 与 session.conf 的 [plugins] 段"
    update_plugins_section "$GEANY_CONF_DIR/geany.conf" install
    update_plugins_section "$GEANY_CONF_DIR/session.conf" install

    echo ""
    echo "安装完成！写入两个配置文件的内容（[plugins] 段）："
    echo "  load_plugins=true"
    echo "  custom_plugin_path=$PLUGIN_DIR_ABS"
    echo "  active_plugins=$(grep -E '^[[:space:]]*active_plugins[[:space:]]*=' "$GEANY_CONF_DIR/session.conf" | tail -n 1 | sed 's/^[^=]*=[[:space:]]*//')"
    echo "（geany.conf 与 session.conf 均已同步更新。）"
else
    mkdir -p "$PREFIX/lib/geany/plugins"
    PLUGIN_DIR_ABS="$(cd "$PREFIX/lib/geany/plugins" && pwd)"

    echo "==> 卸载插件"
    backup_file "$PLUGIN_DIR_ABS/markdown.so"
    rm -f "$PLUGIN_DIR_ABS/markdown.so"
    echo "已删除: $PLUGIN_DIR_ABS/markdown.so"

    if [ -d "$GEANY_CONF_DIR" ]; then
        for name in geany.conf session.conf; do
            f="$GEANY_CONF_DIR/$name"
            if [ -f "$f" ]; then
                backup_file "$f"
                update_plugins_section "$f" uninstall
                echo "已从 $f 的 active_plugins 移除 markdown.so（custom_plugin_path 保留不动）"
            fi
        done
    fi
fi

if command -v pgrep >/dev/null 2>&1 && pgrep -x geany >/dev/null 2>&1; then
    echo ""
    echo "警告: 检测到当前有 Geany 进程正在运行！Geany 退出时可能用内存中的旧 [plugins] 覆盖 session.conf。" >&2
    echo "请先完全退出 Geany，再重新运行一次本脚本以确保配置不被覆盖。" >&2
fi

echo ""
echo "提示：请完全退出并重启 Geany（File -> Quit 退出所有 Geany 窗口/进程，而不只是关掉标签页）。"
echo "重启后可在 工具(Tools) -> 插件管理器(Plugin Manager) 中确认 Markdown 插件已勾选启用，"
echo "并在侧边栏（或底部消息窗口）看到 'Markdown Preview' 标签页。"
