CC ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -g -std=gnu99 -Wall -Wextra
CPPFLAGS += -Icore -Ivendor/md4c -Iplugin

CORE_SRCS = core/markdown_render.c vendor/md4c/md4c.c vendor/md4c/md4c-html.c vendor/md4c/entity.c
CLI_SRCS = cli/md2html.c $(CORE_SRCS)
PLUGIN_SRCS = plugin/plugin.c plugin/viewer.c plugin/conf.c plugin/markdown-gtk-compat.c $(CORE_SRCS)

BIN = bin/md2html
PLUGIN = build/markdown.so

.PHONY: all test plugin clean

all: $(BIN)

$(BIN): $(CLI_SRCS) core/markdown_render.h
	@mkdir -p bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(CLI_SRCS)

test: $(BIN)
	@bash tests/run-tests.sh

plugin: $(PLUGIN)

$(PLUGIN): $(PLUGIN_SRCS) core/markdown_render.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -shared \
		$$($(PKG_CONFIG) --cflags gtk+-3.0 webkit2gtk-4.1 geany) \
		-o $@ $(PLUGIN_SRCS) \
		$$($(PKG_CONFIG) --libs gtk+-3.0 webkit2gtk-4.1 geany)

clean:
	rm -rf bin build
