#!/usr/bin/env bash
# Install or uninstall the geany-markdown Geany plugin:
# build -> timestamped backups -> copy markdown.so -> update [plugins] in BOTH
# geany.conf and session.conf.
# Why session.conf too: on exit Geany rewrites session.conf from in-memory [plugins],
# and on the next start session.conf's [plugins] overrides geany.conf.
set -e
set -u

usage() {
    cat <<'EOF'
Usage: ./install.sh [--prefix DIR] [--uninstall] [--config-dir DIR]

  --prefix DIR      Install prefix (default: $HOME/.local; plugin goes to DIR/lib/geany/plugins/markdown.so)
  --uninstall       Remove the plugin and remove markdown.so from active_plugins in both config files
  --config-dir DIR  Geany config directory containing geany.conf and session.conf.
                    Defaults to $GEANY_CONFIG_DIR, or $XDG_CONFIG_HOME/geany, or ~/.config/geany.
  -h, --help        Show this help

What the installer does:
  * Builds with `make plugin` and compiles translations with `make translations` when msgfmt is available
  * Backs up existing markdown.so, geany.conf and session.conf with a timestamp suffix (.bak.YYYYmmddHHMMSS)
  * Writes load_plugins=true, custom_plugin_path and active_plugins into [plugins] of BOTH
    geany.conf and session.conf (existing active plugins are preserved; markdown.so is added once)
  * Installs compiled .mo translations into <PREFIX>/share/locale/<lang>/LC_MESSAGES/ when present
  * Reminds you to fully quit and restart Geany (and warns if a Geany process is currently running)
EOF
}

PREFIX_ARG=""
UNINSTALL=0
GEANY_CONF_DIR="${GEANY_CONFIG_DIR:-}"

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix)
            if [ $# -lt 2 ]; then
                echo "install.sh: --prefix requires a directory argument" >&2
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
                echo "install.sh: --config-dir requires a directory argument" >&2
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
            echo "install.sh: unknown option '$1'" >&2
            usage >&2
            exit 2
            ;;
    esac
done

# Resolve install prefix (supports environment variable PREFIX, defaults to ~/.local)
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
    echo "install.sh: refusing empty or root directory as --prefix" >&2
    exit 2
fi

# Resolve Geany config directory
if [ -z "$GEANY_CONF_DIR" ]; then
    if [ -n "${XDG_CONFIG_HOME:-}" ]; then
        GEANY_CONF_DIR="$XDG_CONFIG_HOME/geany"
    else
        GEANY_CONF_DIR="$HOME/.config/geany"
    fi
fi
case "$GEANY_CONF_DIR" in
    "~")   GEANY_CONF_DIR="$HOME/${GEANY_CONF_DIR#~/}" ;;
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
    # Back up existing file as <file>.bak.<timestamp> (never overwrite an existing backup).
    local f="$1" bak
    if [ -f "$f" ]; then
        bak="$f.bak.$TS"
        if [ -e "$bak" ]; then
            bak="$f.bak.$TS.$$"
        fi
        if ! cp -p "$f" "$bak" 2>/dev/null; then
            cp "$f" "$bak"
        fi
        echo "Backed up: $f -> $bak"
    fi
}

# Update the [plugins] section of an INI file using POSIX awk (no python dependency,
# leaves all other sections and keys untouched).
# mode=install: set load_plugins=true / custom_plugin_path=<dir> / active_plugins (keep existing + add markdown.so)
# mode=uninstall: remove markdown.so from active_plugins in [plugins] only.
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

    # Write back through the original file to preserve permissions and inode.
    cat "$TMPF" > "$f"
    rm -f "$TMPF"
    TMPF=""
}

if [ "$UNINSTALL" -eq 0 ]; then
    echo "==> Building plugin (make plugin PREFIX=$PREFIX)"
    if ! make -C "$SRC_DIR" PREFIX="$PREFIX" plugin; then
        echo "Error: failed to build markdown.so. Install pkg-config and the development packages for gtk+-3.0, webkit2gtk-4.1 and geany." >&2
        exit 1
    fi

    # Compile gettext catalogs when gettext tools are available (optional at install time).
    if command -v msgfmt >/dev/null 2>&1; then
        make -C "$SRC_DIR" translations || echo "Note: translations build skipped due to an error."
    fi

    mkdir -p "$PREFIX/lib/geany/plugins"
    PLUGIN_DIR_ABS="$(cd "$PREFIX/lib/geany/plugins" && pwd)"
    LOCALEDIR_ABS="$PREFIX/share/locale"

    # Back up existing binary and both configuration files before touching them.
    backup_file "$PLUGIN_DIR_ABS/markdown.so"

    mkdir -p "$GEANY_CONF_DIR"
    touch "$GEANY_CONF_DIR/geany.conf" "$GEANY_CONF_DIR/session.conf"
    backup_file "$GEANY_CONF_DIR/geany.conf"
    backup_file "$GEANY_CONF_DIR/session.conf"

    echo "==> Installing markdown.so to $PLUGIN_DIR_ABS/"
    cp "$SRC_DIR/build/markdown.so" "$PLUGIN_DIR_ABS/markdown.so"
    chmod 755 "$PLUGIN_DIR_ABS/markdown.so"

    # Install compiled .mo catalogs (if built) to <PREFIX>/share/locale matching MARKDOWN_LOCALEDIR.
    for mo in "$SRC_DIR"/locale/*/LC_MESSAGES/geany-markdown.mo; do
        [ -f "$mo" ] || continue
        lang="$(basename "$(dirname "$(dirname "$mo")")")"
        mkdir -p "$LOCALEDIR_ABS/$lang/LC_MESSAGES"
        cp "$mo" "$LOCALEDIR_ABS/$lang/LC_MESSAGES/"
        echo "Installed translation: $LOCALEDIR_ABS/$lang/LC_MESSAGES/geany-markdown.mo"
    done

    echo "==> Updating [plugins] in both $GEANY_CONF_DIR/geany.conf and session.conf"
    update_plugins_section "$GEANY_CONF_DIR/geany.conf" install
    update_plugins_section "$GEANY_CONF_DIR/session.conf" install

    AP_LINE="$(grep -E '^[[:space:]]*active_plugins[[:space:]]*=' "$GEANY_CONF_DIR/session.conf" | tail -n 1 | sed 's/^[^=]*=[[:space:]]*//')"
    echo ""
    echo "Installation complete. Both config files now contain in [plugins]:"
    echo "  load_plugins=true"
    echo "  custom_plugin_path=$PLUGIN_DIR_ABS"
    echo "  active_plugins=$AP_LINE"
else
    mkdir -p "$PREFIX/lib/geany/plugins"
    PLUGIN_DIR_ABS="$(cd "$PREFIX/lib/geany/plugins" && pwd)"

    echo "==> Uninstalling plugin"
    backup_file "$PLUGIN_DIR_ABS/markdown.so"
    rm -f "$PLUGIN_DIR_ABS/markdown.so"
    echo "Removed: $PLUGIN_DIR_ABS/markdown.so"

    if [ -d "$GEANY_CONF_DIR" ]; then
        for name in geany.conf session.conf; do
            f="$GEANY_CONF_DIR/$name"
            if [ -f "$f" ]; then
                backup_file "$f"
                update_plugins_section "$f" uninstall
                echo "Removed markdown.so from active_plugins in $f (custom_plugin_path left unchanged)"
            fi
        done
    fi
fi

if command -v pgrep >/dev/null 2>&1 && pgrep -x geany >/dev/null 2>&1; then
    echo ""
    echo "Warning: a Geany process is currently running! Geany may overwrite session.conf with its in-memory [plugins] on exit." >&2
    echo "Fully quit Geany first and re-run this script so the configuration is not overwritten." >&2
fi

echo ""
echo "IMPORTANT: Fully quit and restart Geany (File -> Quit; make sure all Geany processes have exited,"
echo "not just closed windows or tabs)."
echo "After restarting, check Tools -> Plugin Manager that 'Markdown' is enabled and look for the"
echo "'Markdown Preview' tab in the sidebar (or message window)."
