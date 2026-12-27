/* 本地独立构建用的 config.h（替代 geany-plugins 的 autotools 配置）。 */
#ifndef GEANY_MARKDOWN_CONFIG_H
#define GEANY_MARKDOWN_CONFIG_H

#define GETTEXT_PACKAGE "geany-markdown"
#define PACKAGE "geany-markdown"
#define VERSION "2.0"
#define LOCALEDIR "/usr/share/locale"
#define MD2HTML_VERSION "0.4.1"

#ifndef MARKDOWN_DOC_DIR
#define MARKDOWN_DOC_DIR "/home/eric/.config/geany/plugins/markdown"
#endif

#endif
