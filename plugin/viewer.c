/*
 * viewer.c - Part of the Geany Markdown plugin
 *
 * Copyright 2012 Matthew Brush <mbrush@codebrainz.ca>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston,
 * MA 02110-1301, USA.
 */

#include "config.h"
#include <string.h>
#include <stdlib.h>
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <webkit2/webkit2.h>
#include <geanyplugin.h>
#include "markdown_render.h"
#include "viewer.h"
#include "conf.h"

#define MD_ENC_MAX 256

enum
{
  PROP_0,
  PROP_CONFIG,
  PROP_TEXT,
  PROP_ENCODING,
  N_PROPERTIES
};

struct _MarkdownViewerPrivate
{
  MarkdownConfig *conf;
  gulong load_handle;
  guint update_handle;
  guint scroll_handle;
  gulong prop_handle;
  GString *text;
  gchar enc[MD_ENC_MAX];
  gdouble vscroll_pos;
  gdouble hscroll_pos;
  GtkWidget *ctx_menu;
  GtkWidget *ctx_copy_item;
  GtkWidget *ctx_select_all_item;
  GtkWidget *ctx_copy_plain_item;
  gulong context_menu_handle;
};

static void markdown_viewer_finalize (GObject *object);
static gboolean on_webview_context_menu (WebKitWebView *web_view,
  WebKitContextMenu *wmenu, GdkEvent *event, WebKitHitTestResult *hit_test_result,
  gpointer user_data);

static GParamSpec *viewer_props[N_PROPERTIES] = { NULL };

G_DEFINE_TYPE (MarkdownViewer, markdown_viewer, WEBKIT_TYPE_WEB_VIEW)

static GString *
update_internal_text(MarkdownViewer *self, const gchar *val)
{
  if (!val)
    val = "";
  if (!self->priv->text) {
    self->priv->text = g_string_new(val);
  } else {
    g_string_assign(self->priv->text, val);
  }
  return self->priv->text;
}

static void
markdown_viewer_set_property(GObject *obj, guint prop_id, const GValue *value, GParamSpec *pspec)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(obj);

  switch (prop_id) {
    case PROP_CONFIG:
    {
      GObject *obj_val = g_value_get_object(value);
      MarkdownConfig *new_conf = obj_val ? MARKDOWN_CONFIG(obj_val) : NULL;
      if (self->priv->conf == new_conf)
        break;
      if (self->priv->conf) {
        if (self->priv->prop_handle != 0) {
          g_signal_handler_disconnect(self->priv->conf, self->priv->prop_handle);
          self->priv->prop_handle = 0;
        }
        g_object_unref(self->priv->conf);
      }
      self->priv->conf = new_conf ? g_object_ref(new_conf) : NULL;
      if (self->priv->conf) {
        self->priv->prop_handle = g_signal_connect_swapped(self->priv->conf, "notify",
            G_CALLBACK(markdown_viewer_queue_update), self);
      }
      break;
    }
    case PROP_TEXT:
      update_internal_text(self, g_value_get_string(value));
      break;
    case PROP_ENCODING:
    {
      const gchar *enc = g_value_get_string(value);
      if (!enc)
        enc = "UTF-8";
      g_strlcpy(self->priv->enc, enc, MD_ENC_MAX);
      break;
    }
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
      break;
  }
}

static void
markdown_viewer_get_property(GObject *obj, guint prop_id, GValue *value, GParamSpec *pspec)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(obj);

  switch (prop_id) {
    case PROP_CONFIG:
      g_value_set_object(value, self->priv->conf);
      break;
    case PROP_TEXT:
      g_value_set_string(value, self->priv->text ? self->priv->text->str : "");
      break;
    case PROP_ENCODING:
      g_value_set_string(value, self->priv->enc);
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
      break;
  }
}

static void
markdown_viewer_class_init(MarkdownViewerClass *klass)
{
  GObjectClass *g_object_class;
  guint i;

  g_object_class = G_OBJECT_CLASS(klass);
  g_object_class->set_property = markdown_viewer_set_property;
  g_object_class->get_property = markdown_viewer_get_property;
  g_object_class->finalize = markdown_viewer_finalize;
  g_type_class_add_private((gpointer)klass, sizeof(MarkdownViewerPrivate));

  viewer_props[PROP_CONFIG] = g_param_spec_object("config", "Config",
    "MarkdownConfig object", MARKDOWN_TYPE_CONFIG,
    G_PARAM_READWRITE | G_PARAM_CONSTRUCT);
  viewer_props[PROP_TEXT] = g_param_spec_string("text", "MarkdownText",
    "The Markdown text to render", "", G_PARAM_READWRITE);
  viewer_props[PROP_ENCODING] = g_param_spec_string("encoding", "TextEncoding",
    "The encoding of the Markdown text", "UTF-8", G_PARAM_READWRITE);

  for (i = 1 /* skip PROP_0 */; i < N_PROPERTIES; i++) {
    g_object_class_install_property(g_object_class, i, viewer_props[i]);
  }
}

static void
markdown_viewer_finalize(GObject *object)
{
  MarkdownViewer *self;
  g_return_if_fail(MARKDOWN_IS_VIEWER(object));
  self = MARKDOWN_VIEWER(object);
  if (self->priv->update_handle != 0) {
    g_source_remove(self->priv->update_handle);
    self->priv->update_handle = 0;
  }
  if (self->priv->scroll_handle != 0) {
    g_source_remove(self->priv->scroll_handle);
    self->priv->scroll_handle = 0;
  }
  if (self->priv->load_handle != 0) {
    g_signal_handler_disconnect(self, self->priv->load_handle);
    self->priv->load_handle = 0;
  }
  if (self->priv->conf) {
    if (self->priv->prop_handle != 0) {
      g_signal_handler_disconnect(self->priv->conf, self->priv->prop_handle);
      self->priv->prop_handle = 0;
    }
    g_object_unref(self->priv->conf);
    self->priv->conf = NULL;
  }
  if (self->priv->text) {
    g_string_free(self->priv->text, TRUE);
    self->priv->text = NULL;
  }
  if (self->priv->context_menu_handle != 0) {
    g_signal_handler_disconnect(self, self->priv->context_menu_handle);
    self->priv->context_menu_handle = 0;
  }
  if (self->priv->ctx_menu != NULL) {
    gtk_widget_destroy(self->priv->ctx_menu);
    self->priv->ctx_menu = NULL;
  }
  G_OBJECT_CLASS(markdown_viewer_parent_class)->finalize(object);
}

static void
on_ctx_copy_activate(GtkMenuItem *item, gpointer data)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(data);
  (void) item;
  if (MARKDOWN_IS_VIEWER(self))
    webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(self),
                                            WEBKIT_EDITING_COMMAND_COPY);
}

static void
on_ctx_select_all_activate(GtkMenuItem *item, gpointer data)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(data);
  (void) item;
  if (MARKDOWN_IS_VIEWER(self))
    webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(self),
                                            WEBKIT_EDITING_COMMAND_SELECT_ALL);
}

static void
on_copy_plain_js_done(GObject *source, GAsyncResult *res, gpointer data)
{
  GError *error = NULL;
  JSCValue *val;

  (void) source;
  val = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(data), res, &error);
  if (val != NULL && error == NULL) {
    gchar *txt = jsc_value_to_string(val);
    if (txt != NULL) {
      gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), txt, -1);
      g_free(txt);
    }
  }
  if (error != NULL)
    g_error_free(error);
  if (val != NULL)
    g_object_unref(val);
  g_object_unref(data); /* 对应发起调用时持有的 viewer 引用 */
}

static void
on_ctx_copy_plain_activate(GtkMenuItem *item, gpointer data)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(data);
  (void) item;
  if (!MARKDOWN_IS_VIEWER(self))
    return;
  webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(self),
      "window.getSelection ? window.getSelection().toString() : ''", -1,
      NULL, NULL, NULL, on_copy_plain_js_done, g_object_ref(self));
}

static void
ensure_context_menu(MarkdownViewer *self)
{
  if (self->priv->ctx_menu != NULL)
    return;

  self->priv->ctx_menu = gtk_menu_new();
  self->priv->ctx_copy_item = gtk_menu_item_new_with_label("Copy");
  self->priv->ctx_select_all_item = gtk_menu_item_new_with_label("Select All");
  self->priv->ctx_copy_plain_item = gtk_menu_item_new_with_label("Copy as Plain Text");

  gtk_menu_shell_append(GTK_MENU_SHELL(self->priv->ctx_menu), self->priv->ctx_copy_item);
  gtk_menu_shell_append(GTK_MENU_SHELL(self->priv->ctx_menu), self->priv->ctx_select_all_item);
  gtk_menu_shell_append(GTK_MENU_SHELL(self->priv->ctx_menu), self->priv->ctx_copy_plain_item);

  gtk_widget_show(self->priv->ctx_copy_item);
  gtk_widget_show(self->priv->ctx_select_all_item);
  gtk_widget_show(self->priv->ctx_copy_plain_item);

  g_signal_connect(self->priv->ctx_copy_item, "activate",
                   G_CALLBACK(on_ctx_copy_activate), self);
  g_signal_connect(self->priv->ctx_select_all_item, "activate",
                   G_CALLBACK(on_ctx_select_all_activate), self);
  g_signal_connect(self->priv->ctx_copy_plain_item, "activate",
                   G_CALLBACK(on_ctx_copy_plain_activate), self);
}

static gboolean
context_menu_has_selection(WebKitContextMenu *wmenu)
{
  GList *items, *l;

  if (wmenu == NULL)
    return TRUE;

  items = webkit_context_menu_get_items(wmenu);
  for (l = items; l != NULL; l = l->next) {
    WebKitContextMenuItem *it = WEBKIT_CONTEXT_MENU_ITEM(l->data);
    if (it == NULL)
      continue;
    if (webkit_context_menu_item_get_action(it) == WEBKIT_CONTEXT_MENU_ACTION_COPY) {
      /* WebKit 默认菜单的 Copy 项在无文本选区时自身就是灰的，直接复用该状态 */
      return gtk_widget_get_sensitive(GTK_WIDGET(it));
    }
  }
  return TRUE;
}

static gboolean
on_webview_context_menu(WebKitWebView *web_view,
                        WebKitContextMenu *wmenu,
                        GdkEvent *event,
                        WebKitHitTestResult *hit_test_result,
                        gpointer user_data)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(web_view);
  gboolean has_sel;

  (void) hit_test_result;
  (void) user_data;
  if (!MARKDOWN_IS_VIEWER(self))
    return FALSE;

  ensure_context_menu(self);
  has_sel = context_menu_has_selection(wmenu);
  /* 无选区时 Copy / Copy as Plain Text 置灰；Select All 本来就是在无选区时要用 */
  gtk_widget_set_sensitive(self->priv->ctx_copy_item, has_sel);
  gtk_widget_set_sensitive(self->priv->ctx_copy_plain_item, has_sel);
  gtk_widget_set_sensitive(self->priv->ctx_select_all_item, TRUE);

  gtk_menu_popup_at_pointer(GTK_MENU(self->priv->ctx_menu), event);
  return TRUE;
}

gboolean
markdown_viewer_key_press(MarkdownViewer *self, GdkEventKey *event)
{
  GtkWidget *w;

  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), FALSE);
  if (event == NULL)
    return FALSE;

  w = GTK_WIDGET(self);
  /* 双重保险：只在预览 webview 有焦点且按 Ctrl 时处理，绝不影响编辑器的 Ctrl+C / Ctrl+A */
  if (!gtk_widget_is_focus(w) && !gtk_widget_has_focus(w))
    return FALSE;
  if (!(event->state & GDK_CONTROL_MASK))
    return FALSE;

  switch (event->keyval) {
    case GDK_KEY_c:
    case GDK_KEY_C:
      webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(self),
                                              WEBKIT_EDITING_COMMAND_COPY);
      return TRUE;
    case GDK_KEY_a:
    case GDK_KEY_A:
      webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(self),
                                              WEBKIT_EDITING_COMMAND_SELECT_ALL);
      return TRUE;
    default:
      return FALSE;
  }
}

static void
markdown_viewer_init(MarkdownViewer *self)
{
  self->priv = G_TYPE_INSTANCE_GET_PRIVATE(self, MARKDOWN_TYPE_VIEWER, MarkdownViewerPrivate);
  self->priv->context_menu_handle =
    g_signal_connect(self, "context-menu", G_CALLBACK(on_webview_context_menu), NULL);
}


GtkWidget *
markdown_viewer_new(MarkdownConfig *conf)
{
  MarkdownViewer *self;

  self = g_object_new(MARKDOWN_TYPE_VIEWER, "config", conf, NULL);

  return GTK_WIDGET(self);
}

static void
replace_all(MarkdownViewer *self,
            GString *haystack,
            const gchar *needle,
            const gchar *replacement)
{
  gchar *ptr;
  gsize needle_len;
  gsize replacement_len;
  goffset offset = 0;

  (void) self;
  if (!haystack || !needle || !needle[0])
    return;
  if (!replacement)
    replacement = "";
  needle_len = strlen(needle);
  replacement_len = strlen(replacement);

  /* For each occurrence of needle in haystack */
  while ((gsize)offset <= haystack->len &&
         (ptr = strstr(haystack->str + offset, needle)) != NULL) {
    offset = ptr - haystack->str;
    g_string_erase(haystack, offset, needle_len);
    g_string_insert(haystack, offset, replacement);
    offset += replacement_len;
  }
}

static gchar *
template_replace(MarkdownViewer *self, const gchar *html_text, const gchar *toc_text)
{
  MarkdownConfigViewPos view_pos;
  guint font_point_size = 0, code_font_point_size = 0;
  gchar *font_name = NULL, *code_font_name = NULL;
  gchar *bg_color = NULL, *fg_color = NULL;
  gchar font_pt_size[16] = { 0 };
  gchar code_font_pt_size[16] = { 0 };
  GString *tmpl;
  gboolean has_md_slot;

  { /* Read all the configuration settings into strings */
    if (self->priv->conf) {
      g_object_get(self->priv->conf,
                   "view-pos", &view_pos,
                   "font-name", &font_name,
                   "code-font-name", &code_font_name,
                   "font-point-size", &font_point_size,
                   "code-font-point-size", &code_font_point_size,
                   "bg-color", &bg_color,
                   "fg-color", &fg_color,
                   NULL);
    }
    g_snprintf(font_pt_size, sizeof(font_pt_size), "%u", font_point_size);
    g_snprintf(code_font_pt_size, sizeof(code_font_pt_size), "%u", code_font_point_size);
  }

  /* Load the template into a GString to be modified in place */
  {
    const gchar *tmpl_src = self->priv->conf
                          ? markdown_config_get_template_text(self->priv->conf)
                          : md_default_template();
    if (!tmpl_src || !*tmpl_src)
      tmpl_src = md_default_template();
    tmpl = g_string_new(tmpl_src);
  }
  has_md_slot = strstr(tmpl->str, "@@markdown@@") != NULL;

  {
    gchar *theme_s = self->priv->conf
                   ? markdown_config_get_str(self->priv->conf, "theme", "light")
                   : g_strdup("light");
    const gchar *css = md_theme_css(g_strcmp0(theme_s, "dark") == 0 ? MD_THEME_DARK : MD_THEME_LIGHT);
    replace_all(self, tmpl, "@@title@@", "Markdown Preview");
    replace_all(self, tmpl, "@@toc@@", toc_text ? toc_text : "");
    replace_all(self, tmpl, "@@css@@", css);
    g_free(theme_s);
  }
  replace_all(self, tmpl, "@@font_name@@", font_name);
  replace_all(self, tmpl, "@@code_font_name@@", code_font_name);
  replace_all(self, tmpl, "@@font_point_size@@", font_pt_size);
  replace_all(self, tmpl, "@@code_font_point_size@@", code_font_pt_size);
  replace_all(self, tmpl, "@@bg_color@@", bg_color);
  replace_all(self, tmpl, "@@fg_color@@", fg_color);
  replace_all(self, tmpl, "@@markdown@@", html_text ? html_text : "");

  if (!has_md_slot) {
    const gchar *close_body = strstr(tmpl->str, "</body>");
    if (close_body) {
      g_string_insert(tmpl, close_body - tmpl->str, html_text ? html_text : "");
    } else {
      g_string_append(tmpl, html_text ? html_text : "");
    }
  }

  g_free(font_name);
  g_free(code_font_name);
  g_free(bg_color);
  g_free(fg_color);

  return g_string_free(tmpl, FALSE);
}

static gboolean
push_scroll_pos(MarkdownViewer *self)
{
  GtkWidget *parent;
  gboolean pushed = FALSE;

  parent = gtk_widget_get_parent(GTK_WIDGET(self));
  if (GTK_IS_SCROLLED_WINDOW(parent)) {
    GtkAdjustment *adj;
    adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(parent));
    /* Another hack to try and keep scroll position from
     * resetting to top while typing, just don't store the new
     * scroll positions if they're 0. */
    if (adj && gtk_adjustment_get_value(adj) != 0)
        self->priv->vscroll_pos = gtk_adjustment_get_value(adj);
    adj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(parent));
    if (adj && gtk_adjustment_get_value(adj) != 0)
        self->priv->hscroll_pos = gtk_adjustment_get_value(adj);
    pushed = TRUE;
  }

  return pushed;
}

static gboolean
pop_scroll_pos(MarkdownViewer *self)
{
  GtkWidget *parent;
  gboolean popped = FALSE;

  parent = gtk_widget_get_parent(GTK_WIDGET(self));
  if (GTK_IS_SCROLLED_WINDOW(parent)) {
    GtkAdjustment *adj;
    adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(parent));
    if (adj)
      gtk_adjustment_set_value(adj, self->priv->vscroll_pos);
    adj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(parent));
    if (adj)
      gtk_adjustment_set_value(adj, self->priv->hscroll_pos);
    popped = TRUE;
  }

  return popped;
}

/* 在 idle 中恢复滚动位置：不在信号回调里跑嵌套主循环，避免重入卡死。 */
static gboolean
restore_scroll_idle(gpointer data)
{
  MarkdownViewer *self = data;
  self->priv->scroll_handle = 0;
  pop_scroll_pos(self);
  return G_SOURCE_REMOVE;
}

static void
schedule_scroll_restore(MarkdownViewer *self)
{
  if (self->priv->scroll_handle == 0) {
    self->priv->scroll_handle = g_idle_add(restore_scroll_idle, self);
  }
}

static void
on_webview_load_changed(MarkdownViewer  *self,
                        WebKitLoadEvent  load_event,
                        WebKitWebView   *web_view)
{
  (void) web_view;
  /* When the webkit is done loading, restore scroll position in an idle handler. */
  if (load_event == WEBKIT_LOAD_FINISHED) {
    schedule_scroll_restore(self);
  }
}

/* 从 conf 的 [render] 段读取渲染选项（theme/gfm/allow_html/toc/toc_depth），供预览与导出共用。 */
static unsigned
viewer_render_opts(MarkdownViewer *self, int *theme_out)
{
  unsigned opts = MD_OPT_HIGHLIGHT;
  gboolean gfm = TRUE, allow_html = FALSE, toc_on = TRUE;
  gint toc_depth = 3;
  gchar *theme_s = NULL;
  int theme = MD_THEME_LIGHT;

  if (self->priv->conf) {
    gfm = markdown_config_get_bool(self->priv->conf, "gfm", TRUE);
    allow_html = markdown_config_get_bool(self->priv->conf, "allow_html", FALSE);
    toc_on = markdown_config_get_bool(self->priv->conf, "toc", TRUE);
    toc_depth = markdown_config_get_int(self->priv->conf, "toc_depth", 3);
    theme_s = markdown_config_get_str(self->priv->conf, "theme", "light");
  }
  theme = g_strcmp0(theme_s, "dark") == 0 ? MD_THEME_DARK : MD_THEME_LIGHT;
  g_free(theme_s);
  if (toc_depth < 1 || toc_depth > 6)
    toc_depth = 3;

  if (toc_on)
    opts |= MD_OPT_TOC;
  else
    opts |= MD_OPT_NO_TOC;
  opts |= MD_OPT_TOC_DEPTH(toc_depth);

  if (gfm)
    opts |= MD_OPT_GFM;
  if (!allow_html)
    opts |= MD_OPT_SAFE;
  if (theme_out)
    *theme_out = theme;
  return opts;
}

gchar *
markdown_viewer_get_html(MarkdownViewer *self)
{
  gchar *md_as_html, *html = NULL;
  char *toc = NULL;

  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), NULL);

  /* Ensure the internal buffer is created */
  if (!self->priv->text) {
    update_internal_text(self, "");
  }

  {
    unsigned opts = viewer_render_opts(self, NULL);
    md_as_html = md_render_html_ex(self->priv->text->str, self->priv->text->len, opts, &toc);
    if (md_as_html != NULL) {
      html = template_replace(self, md_as_html, toc);
      md_render_free(md_as_html);
    } else {
      html = g_strdup("");
    }
    free(toc);
  }

  return html;
}

/* 导出用完整 HTML 文档：直接走 core 的 md_render_document_ex（默认模板 = md2html --standalone
 * 默认模板），同一主题、同一 GFM/清洗/着色/TOC 开关与深度选项，
 * 因此与 `md2html --standalone (--toc|--no-toc) --toc-depth <d> --theme <theme> [--no-gfm] [--allow-html]`
 * 输出一致（toc=false 时 @@toc@@ 置空串、正文 [TOC] 也不生成目录）。 */
gchar *
markdown_viewer_get_export_html(MarkdownViewer *self)
{
  char *doc;
  gchar *out;

  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), NULL);

  if (!self->priv->text) {
    update_internal_text(self, "");
  }

  int theme = MD_THEME_LIGHT;
  unsigned opts = viewer_render_opts(self, &theme);
  doc = md_render_document_ex(self->priv->text->str, self->priv->text->len,
                              NULL, NULL, opts, theme, NULL);
  out = doc ? g_strdup(doc) : g_strdup("");
  if (doc)
    md_render_free(doc);
  return out;
}

gboolean
markdown_viewer_update_view(MarkdownViewer *self)
{
  gchar *html;

  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), FALSE);

  /* 本回调一旦开始执行，其 idle source 就会随返回 FALSE 被 GLib 移除；
   * 在入口清零 update_handle，绝不手动 g_source_remove 正在运行的自己。 */
  self->priv->update_handle = 0;

  html = markdown_viewer_get_html(self);

  push_scroll_pos(self);

  if (html) {
    gchar *base_path;
    gchar *base_uri; /* A file URI not a path URI; last component is stripped */
    GError *error = NULL;
    GeanyDocument *doc = document_get_current();

    /* If the current document has a known path (ie. is saved), use that,
     * substituting the file's basename for `index.html`. */
    if (DOC_VALID(doc) && doc->real_path != NULL) {
      gchar *base_dir = g_path_get_dirname(doc->real_path);
      base_path = g_build_filename(base_dir, "index.html", NULL);
      g_free(base_dir);
    }
    /* Otherwise assume use a file `index.html` in the current working directory. */
    else {
      gchar *cwd = g_get_current_dir();
      base_path = g_build_filename(cwd, "index.html", NULL);
      g_free(cwd);
    }

    base_uri = g_filename_to_uri(base_path, NULL, &error);
    if (base_uri == NULL) {
      if (error) {
        g_warning("failed to encode path '%s' as URI: %s", base_path, error->message);
        g_error_free(error);
      }
      base_uri = g_strdup("file://./index.html");
    }
    g_free(base_path);

    /* Connect a signal handler (only needed once) to restore the scroll
     * position once the webview is reloaded. */
    if (self->priv->load_handle == 0) {
      self->priv->load_handle =
        g_signal_connect_swapped(WEBKIT_WEB_VIEW(self), "load-changed",
          G_CALLBACK(on_webview_load_changed), self);
    }

    webkit_web_view_load_html(WEBKIT_WEB_VIEW(self), html, base_uri);

    g_free(base_uri);
    g_free(html);
  }

  self->priv->update_handle = 0;
  return FALSE; /* When used as an idle handler, says to remove the source */
}

void
markdown_viewer_update_now(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  if (self->priv->update_handle != 0) {
    g_source_remove(self->priv->update_handle);
    self->priv->update_handle = 0;
  }
  markdown_viewer_update_view(self);
}

void
markdown_viewer_queue_update(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  if (self->priv->update_handle == 0) {
    self->priv->update_handle = g_idle_add(
      (GSourceFunc) markdown_viewer_update_view, self);
  }
}

void
markdown_viewer_set_markdown(MarkdownViewer *self, const gchar *text, const gchar *encoding)
{
  const gchar *new_text = text ? text : "";
  const gchar *new_enc = encoding ? encoding : "UTF-8";

  g_return_if_fail(MARKDOWN_IS_VIEWER(self));

  /* 相同文本与编码重复调用时直接返回，不重复排队刷新预览 */
  if (self->priv->text != NULL &&
      strcmp(self->priv->text->str, new_text) == 0 &&
      strcmp(self->priv->enc, new_enc) == 0) {
    return;
  }

  g_object_set(self, "text", new_text, "encoding", new_enc, NULL);
  markdown_viewer_queue_update(self);
}

void
markdown_viewer_sync_scroll(MarkdownViewer *self, gdouble ratio)
{
  gchar rbuf[G_ASCII_DTOSTR_BUF_SIZE];
  gchar *script;

  g_return_if_fail(MARKDOWN_IS_VIEWER(self));

  /* 非法值/越界安全收敛到 [0, 1]，拿不到位置时也不报错不崩 */
  if (!(ratio >= 0.0))
    ratio = 0.0;
  else if (ratio > 1.0)
    ratio = 1.0;

  g_ascii_formatd(rbuf, sizeof(rbuf), "%.6f", ratio);
  script = g_strdup_printf(
    "var ratio = %s; window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight));",
    rbuf);
  webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(self), script, -1,
                                      NULL, NULL, NULL, NULL, NULL);
  g_free(script);
}
