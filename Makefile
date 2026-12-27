CC ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -g -std=gnu99 -Wall -Wextra
CPPFLAGS += -Icore -Ivendor/md4c -Iplugin

PREFIX ?= /usr/local
DESTDIR ?=
plugindir = $(DESTDIR)$(PREFIX)/lib/geany/plugins

CORE_SRCS = core/markdown_render.c vendor/md4c/md4c.c vendor/md4c/md4c-html.c vendor/md4c/entity.c
CLI_SRCS = cli/md2html.c $(CORE_SRCS)
PLUGIN_SRCS = plugin/plugin.c plugin/viewer.c plugin/conf.c plugin/markdown-gtk-compat.c $(CORE_SRCS)

BIN = bin/md2html
PLUGIN = build/markdown.so

.PHONY: all test plugin install uninstall clean

all: $(BIN)

$(BIN): $(CLI_SRCS) core/markdown_render.h plugin/config.h
	@mkdir -p bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(CLI_SRCS)

test: $(BIN)
	@bash tests/run-tests.sh

plugin: $(PLUGIN)

$(PLUGIN): $(PLUGIN_SRCS) core/markdown_render.h plugin/config.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -shared \
		$$($(PKG_CONFIG) --cflags gtk+-3.0 webkit2gtk-4.1 geany) \
		-o $@ $(PLUGIN_SRCS) \
		$$($(PKG_CONFIG) --libs gtk+-3.0 webkit2gtk-4.1 geany)

# 安装 markdown.so 到 $(PREFIX)/lib/geany/plugins/（用户目录示例：make install PREFIX=~/.local）
install: $(PLUGIN)
	@mkdir -p $(plugindir)
	cp $(PLUGIN) $(plugindir)/markdown.so
	@echo "Installed markdown.so to $(plugindir)/markdown.so"
	@echo ""
	@echo "请在 Geany 的 geany.conf 与 session.conf 两个文件里确认以下配置（[plugins] 段）："
	@echo "  [plugins]"
	@echo "  load_plugins=true"
	@echo "  custom_plugin_path=$(PREFIX)/lib/geany/plugins"
	@echo "  active_plugins=markdown.so"
	@echo "（若 active_plugins 已有其他插件，用分号连接，如 active_plugins=foo.so;markdown.so）"
	@echo "提示：Geany 退出时会用 session.conf 的 [plugins] 覆盖 geany.conf，两处都要写；"
	@echo "推荐直接运行 ./install.sh --prefix $(PREFIX) 自动备份并同时写好两个文件。"
	@echo "修改后请完全退出并重启 Geany。"

uninstall:
	rm -f $(plugindir)/markdown.so
	@echo "Removed $(plugindir)/markdown.so"
	@echo "如有需要，请从 geany.conf 和 session.conf 的 active_plugins= 中移除 markdown.so，并重启 Geany。"

clean:
	rm -rf bin build
