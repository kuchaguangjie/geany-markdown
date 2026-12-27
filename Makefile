CC ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2 -g -std=gnu99 -Wall -Wextra
CPPFLAGS += -Icore -Ivendor/md4c -Iplugin

VERSION ?= 0.4.4
PREFIX ?= /usr/local
DESTDIR ?=
plugindir = $(DESTDIR)$(PREFIX)/lib/geany/plugins
localedir = $(DESTDIR)$(PREFIX)/share/locale

CORE_SRCS = core/markdown_render.c vendor/md4c/md4c.c vendor/md4c/md4c-html.c vendor/md4c/entity.c
CLI_SRCS = cli/md2html.c $(CORE_SRCS)
PLUGIN_SRCS = plugin/plugin.c plugin/viewer.c plugin/conf.c plugin/markdown-gtk-compat.c $(CORE_SRCS)

BIN = bin/md2html
PLUGIN = build/markdown.so

LINT_CC ?= gcc
LINT_FLAGS = -fsyntax-only -Wall -Wextra -Wpedantic -Werror
LINT_CORE_CLI = core/markdown_render.c cli/md2html.c
LINT_PLUGIN = plugin/plugin.c plugin/viewer.c plugin/conf.c plugin/markdown-gtk-compat.c

PO_FILES := $(wildcard po/*.po)
MO_FILES := $(patsubst po/%.po,locale/%/LC_MESSAGES/geany-markdown.mo,$(PO_FILES))

.PHONY: all test lint plugin install uninstall translations bench demo dist verify coverage clean

all: $(BIN)

$(BIN): $(CLI_SRCS) core/markdown_render.h plugin/config.h
	@mkdir -p bin
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $(CLI_SRCS)

# Syntax-only lint with strict warnings; plugin is linted when GTK/WebKit/Geany dev files exist.
lint:
	$(LINT_CC) $(CPPFLAGS) -std=gnu99 $(LINT_FLAGS) $(LINT_CORE_CLI)
	@if $(PKG_CONFIG) --exists gtk+-3.0 webkit2gtk-4.1 geany 2>/dev/null; then \
		echo "GTK/WebKit/Geany dev packages found: linting plugin/"; \
		$(LINT_CC) $(CPPFLAGS) $$($(PKG_CONFIG) --cflags gtk+-3.0 webkit2gtk-4.1 geany | sed "s/-I/-isystem /g") -std=gnu99 $(LINT_FLAGS) -Wno-error=deprecated-declarations $(LINT_PLUGIN) || exit 1; \
	else \
		echo "GTK/WebKit/Geany dev packages not found: skipping plugin lint (core/cli lint passed)"; \
	fi

test: lint $(BIN)
	@bash tests/run-tests.sh

plugin: $(PLUGIN)

$(PLUGIN): $(PLUGIN_SRCS) core/markdown_render.h plugin/config.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) -DMARKDOWN_LOCALEDIR='"$(PREFIX)/share/locale"' $(CFLAGS) -fPIC -shared \
		$$($(PKG_CONFIG) --cflags gtk+-3.0 webkit2gtk-4.1 geany) \
		-o $@ $(PLUGIN_SRCS) \
		$$($(PKG_CONFIG) --libs gtk+-3.0 webkit2gtk-4.1 geany)

# Compile gettext .po files into locale/<lang>/LC_MESSAGES/geany-markdown.mo via msgfmt
translations: $(MO_FILES)

locale/%/LC_MESSAGES/geany-markdown.mo: po/%.po
	@mkdir -p $(dir $@)
	msgfmt -o $@ $<

# Install markdown.so to $(PREFIX)/lib/geany/plugins/ (user-local example: make install PREFIX=~/.local)
install: $(PLUGIN)
	@mkdir -p $(plugindir)
	cp $(PLUGIN) $(plugindir)/markdown.so
	@for mo in locale/*/LC_MESSAGES/geany-markdown.mo; do \
		[ -f "$$mo" ] || continue; \
		lang=$$(basename $$(dirname $$(dirname "$$mo"))); \
		mkdir -p "$(localedir)/$$lang/LC_MESSAGES"; \
		cp "$$mo" "$(localedir)/$$lang/LC_MESSAGES/"; \
	done
	@echo "Installed markdown.so to $(plugindir)/markdown.so"
	@echo ""
	@echo "Add or verify the following lines in the [plugins] section of BOTH geany.conf and session.conf:"
	@echo "  [plugins]"
	@echo "  load_plugins=true"
	@echo "  custom_plugin_path=$(PREFIX)/lib/geany/plugins"
	@echo "  active_plugins=markdown.so"
	@echo "(If active_plugins already lists other plugins, append with a semicolon, e.g. foo.so;markdown.so.)"
	@echo "Note: Geany writes [plugins] to session.conf on exit and session.conf overrides geany.conf,"
	@echo "so both files must be updated. Running ./install.sh --prefix $(PREFIX) does this automatically."
	@echo "Fully quit and restart Geany after changing these settings."

uninstall:
	rm -f $(plugindir)/markdown.so
	@echo "Removed $(plugindir)/markdown.so"
	@echo "If desired, remove markdown.so from active_plugins in geany.conf and session.conf, then restart Geany."

bench: $(BIN)
	@bash tests/bench.sh

demo: $(BIN)
	@bash tests/demo.sh

dist:
	@bash tests/make-dist.sh $(VERSION)

verify:
	@bash tests/verify.sh

coverage:
	@bash tests/coverage-core.sh

clean:
	rm -rf bin build locale
