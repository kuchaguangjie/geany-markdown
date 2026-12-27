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
#include <jsc/jsc.h>
#include <geanyplugin.h>
#include "markdown_render.h"
#include "viewer.h"
#include "conf.h"

#ifndef _
#define _(s) gettext(s)
#endif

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
  gulong policy_handle;
  gulong context_menu_handle;
  gulong zoom_notify_handle;
  guint update_handle;
  guint scroll_handle;
  gulong prop_handle;
  GString *text;
  gchar enc[MD_ENC_MAX];
  gdouble vscroll_pos;
  gdouble hscroll_pos;
  gchar *last_base_uri;
  GtkWidget *ctx_menu;
  GtkWidget *ctx_copy_item;
  GtkWidget *ctx_select_all_item;
  GtkWidget *ctx_copy_plain_item;
};

static void markdown_viewer_finalize (GObject *object);
static gboolean on_webview_context_menu (WebKitWebView *web_view,
  WebKitContextMenu *wmenu, GdkEvent *event, WebKitHitTestResult *hit_test_result,
  gpointer user_data);
static gboolean on_webview_decide_policy (WebKitWebView *web_view,
  WebKitPolicyDecision *decision, WebKitPolicyDecisionType decision_type,
  gpointer user_data);
static void on_conf_zoom_notify (GObject *obj, GParamSpec *pspec, gpointer data);

static GParamSpec *viewer_props[N_PROPERTIES] = { NULL };

G_DEFINE_TYPE_WITH_PRIVATE(MarkdownViewer, markdown_viewer, WEBKIT_TYPE_WEB_VIEW)

static gdouble
clamp_zoom(gdouble z)
{
  if (!(z > 0.0) || z != z)
    return 1.0;
  if (z < 0.5)
    return 0.5;
  if (z > 3.0)
    return 3.0;
  return z;
}

static gdouble
viewer_conf_zoom(MarkdownViewer *self)
{
  if (!self->priv->conf)
    return 1.0;
  return clamp_zoom(markdown_config_get_double(self->priv->conf, "zoom", 1.0));
}

void
markdown_viewer_set_zoom_level(MarkdownViewer *self, gdouble level, gboolean persist)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  level = clamp_zoom(level);
  webkit_web_view_set_zoom_level(WEBKIT_WEB_VIEW(self), level);
  if (persist && self->priv->conf != NULL) {
    markdown_config_set_double(self->priv->conf, "zoom", level);
  }
}

static void
markdown_viewer_change_zoom(MarkdownViewer *self, gint steps)
{
  gdouble cur = webkit_web_view_get_zoom_level(WEBKIT_WEB_VIEW(self));
  gint tenths = (gint) (cur * 10.0 + 0.5) + steps; /* round positive cur to tenths, then step */
  if (tenths < 5)
    tenths = 5;
  if (tenths > 30)
    tenths = 30;
  markdown_viewer_set_zoom_level(self, tenths / 10.0, TRUE);
}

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
        if (self->priv->prop_handle > 0) {
          g_signal_handler_disconnect(self->priv->conf, self->priv->prop_handle);
          self->priv->prop_handle = 0;
        }
        if (self->priv->zoom_notify_handle > 0) {
          g_signal_handler_disconnect(self->priv->conf, self->priv->zoom_notify_handle);
          self->priv->zoom_notify_handle = 0;
        }
        g_object_unref(self->priv->conf);
      }
      self->priv->conf = new_conf ? g_object_ref(new_conf) : NULL;
      if (self->priv->conf) {
        self->priv->prop_handle = g_signal_connect_swapped(self->priv->conf, "notify",
            G_CALLBACK(markdown_viewer_queue_update), self);
        self->priv->zoom_notify_handle = g_signal_connect(self->priv->conf, "notify::zoom",
            G_CALLBACK(on_conf_zoom_notify), self);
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
  if (self->priv->update_handle > 0) {
    g_source_remove(self->priv->update_handle);
    self->priv->update_handle = 0;
  }
  if (self->priv->scroll_handle > 0) {
    g_source_remove(self->priv->scroll_handle);
    self->priv->scroll_handle = 0;
  }
  if (self->priv->load_handle > 0) {
    g_signal_handler_disconnect(self, self->priv->load_handle);
    self->priv->load_handle = 0;
  }
  if (self->priv->policy_handle > 0) {
    g_signal_handler_disconnect(self, self->priv->policy_handle);
    self->priv->policy_handle = 0;
  }
  if (self->priv->context_menu_handle > 0) {
    g_signal_handler_disconnect(self, self->priv->context_menu_handle);
    self->priv->context_menu_handle = 0;
  }
  if (self->priv->conf) {
    if (self->priv->prop_handle > 0) {
      g_signal_handler_disconnect(self->priv->conf, self->priv->prop_handle);
      self->priv->prop_handle = 0;
    }
    if (self->priv->zoom_notify_handle > 0) {
      g_signal_handler_disconnect(self->priv->conf, self->priv->zoom_notify_handle);
      self->priv->zoom_notify_handle = 0;
    }
    g_object_unref(self->priv->conf);
    self->priv->conf = NULL;
  }
  if (self->priv->text) {
    g_string_free(self->priv->text, TRUE);
    self->priv->text = NULL;
  }
  g_free(self->priv->last_base_uri);
  self->priv->last_base_uri = NULL;
  if (self->priv->ctx_menu != NULL) {
    gtk_widget_destroy(self->priv->ctx_menu);
    self->priv->ctx_menu = NULL;
  }
  G_OBJECT_CLASS(markdown_viewer_parent_class)->finalize(object);
}

static void
on_conf_zoom_notify(GObject *obj, GParamSpec *pspec, gpointer data)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(data);
  (void) obj;
  (void) pspec;
  if (MARKDOWN_IS_VIEWER(self))
    markdown_viewer_set_zoom_level(self, viewer_conf_zoom(self), FALSE);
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
  g_object_unref(data); /* Release viewer reference taken when starting the async call. */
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
  self->priv->ctx_copy_item = gtk_menu_item_new_with_label(_("Copy"));
  self->priv->ctx_select_all_item = gtk_menu_item_new_with_label(_("Select All"));
  self->priv->ctx_copy_plain_item = gtk_menu_item_new_with_label(_("Copy as Plain Text"));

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
    {
      GAction *ga = webkit_context_menu_item_get_gaction(it);
      const gchar *an = ga != NULL ? g_action_get_name(ga) : NULL;
      if (an != NULL && (g_strcmp0(an, "Copy") == 0 || g_strcmp0(an, "copy") == 0)) {
        /* WebKit's stock Copy item is insensitive when there is no selected text. */
        return gtk_widget_get_sensitive(GTK_WIDGET(it));
      }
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
  /* Disable Copy items when nothing is selected; Select All stays usable. */
  gtk_widget_set_sensitive(self->priv->ctx_copy_item, has_sel);
  gtk_widget_set_sensitive(self->priv->ctx_copy_plain_item, has_sel);
  gtk_widget_set_sensitive(self->priv->ctx_select_all_item, TRUE);

  gtk_menu_popup_at_pointer(GTK_MENU(self->priv->ctx_menu), event);
  return TRUE;
}

gboolean
markdown_viewer_handle_key(MarkdownViewer *self, guint keyval, guint state)
{
  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), FALSE);

  /* Only handle Ctrl shortcuts directed at the preview webview; never inspect outer focus. */
  if (!(state & GDK_CONTROL_MASK))
    return FALSE;
  if (state & (GDK_MOD1_MASK | GDK_SUPER_MASK | GDK_HYPER_MASK))
    return FALSE;

  switch (keyval) {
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
    case GDK_KEY_0:
    case GDK_KEY_KP_0:
      markdown_viewer_set_zoom_level(self, 1.0, TRUE);
      return TRUE;
    case GDK_KEY_equal:
    case GDK_KEY_plus:
    case GDK_KEY_KP_Add:
      markdown_viewer_change_zoom(self, 1);
      return TRUE;
    case GDK_KEY_minus:
    case GDK_KEY_KP_Subtract:
      markdown_viewer_change_zoom(self, -1);
      return TRUE;
    default:
      return FALSE;
  }
}

gboolean
markdown_viewer_key_press(MarkdownViewer *self, GdkEventKey *event)
{
  if (event == NULL)
    return FALSE;
  return markdown_viewer_handle_key(self, event->keyval, (guint) event->state);
}

/* Build a JavaScript double-quoted string literal (without surrounding quotes). */
static gchar *
js_quote_fragment(const gchar *s)
{
  GString *out = g_string_new("");
  const unsigned char *p = (const unsigned char *) (s ? s : "");
  for (; *p; p++) {
    switch (*p) {
      case '\\': g_string_append(out, "\\\\"); break;
      case '"':  g_string_append(out, "\\\""); break;
      case '\n': g_string_append(out, "\\n"); break;
      case '\r': g_string_append(out, "\\r"); break;
      case '\t': g_string_append(out, "\\t"); break;
      default:
        if (*p < 0x20) {
          g_string_append_printf(out, "\\u%04x", (unsigned int)*p);
        } else {
          g_string_append_c(out, (char)*p);
        }
        break;
    }
  }
  return g_string_free(out, FALSE);
}

static gboolean
uri_same_document(const gchar *a, const gchar *b)
{
  const gchar *ha, *hb;
  gchar *da, *db;
  gboolean same;

  if (!a || !b)
    return FALSE;
  ha = strchr(a, '#');
  hb = strchr(b, '#');
  da = ha ? g_strndup(a, (gsize)(ha - a)) : g_strdup(a);
  db = hb ? g_strndup(b, (gsize)(hb - b)) : g_strdup(b);
  same = (g_strcmp0(da, db) == 0 && da[0] != '\0');
  g_free(da);
  g_free(db);
  return same;
}

static gboolean
on_webview_decide_policy(WebKitWebView *web_view,
                         WebKitPolicyDecision *decision,
                         WebKitPolicyDecisionType decision_type,
                         gpointer user_data)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(web_view);
  WebKitNavigationAction *action = NULL;
  WebKitURIRequest *request;
  const gchar *uri;
  const gchar *hash;
  const gchar *frag = NULL;

  (void) user_data;
  if (decision == NULL)
    return FALSE;

  /* Only intercept navigation/new-window decisions; leave response/other policies alone. */
  if (decision_type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION &&
      decision_type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION)
    return FALSE;

  if (WEBKIT_IS_NAVIGATION_POLICY_DECISION(decision)) {
    action = webkit_navigation_policy_decision_get_navigation_action(
               WEBKIT_NAVIGATION_POLICY_DECISION(decision));
  }
  if (action == NULL)
    return FALSE;

  /* Never block programmatic loads such as webkit_web_view_load_html (navigation type OTHER). */
  if (decision_type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION &&
      webkit_navigation_action_get_navigation_type(action) != WEBKIT_NAVIGATION_TYPE_LINK_CLICKED)
    return FALSE;

  request = webkit_navigation_action_get_request(action);
  uri = request ? webkit_uri_request_get_uri(request) : NULL;
  if (!uri || !uri[0]) {
    webkit_policy_decision_ignore(decision);
    return TRUE;
  }

  /* 1. In-page #anchor links: scroll via DOM without reloading the whole page. */
  if (uri[0] == '#') {
    frag = uri + 1;
  } else if ((hash = strchr(uri, '#')) != NULL) {
    const gchar *cur_uri = webkit_web_view_get_uri(web_view);
    if (uri_same_document(uri, cur_uri) ||
        (self->priv && uri_same_document(uri, self->priv->last_base_uri)) ||
        g_str_has_prefix(uri, "about:")) {
      frag = hash + 1;
    }
  }

  if (frag != NULL) {
    gchar *unesc = g_uri_unescape_string(frag, NULL);
    gchar *esc = js_quote_fragment(unesc ? unesc : frag);
    gchar *js = g_strdup_printf(
      "var id=\"%s\";var el=document.getElementById(id);"
      "if(el){el.scrollIntoView();}else{window.location.hash=id;}",
      esc ? esc : "");
    webkit_web_view_evaluate_javascript(web_view, js, -1,
                                       NULL, NULL, NULL, NULL, NULL);
    webkit_policy_decision_ignore(decision);
    g_free(js);
    g_free(esc);
    g_free(unesc);
    return TRUE;
  }

  /* 2. External http(s) links: open with the system default browser, keep preview unchanged. */
  if (g_ascii_strncasecmp(uri, "http://", 7) == 0 ||
      g_ascii_strncasecmp(uri, "https://", 8) == 0) {
    GtkWidget *top = gtk_widget_get_toplevel(GTK_WIDGET(web_view));
    GError *error = NULL;
    webkit_policy_decision_ignore(decision);
#if GTK_CHECK_VERSION(3, 22, 0)
    gtk_show_uri_on_window(GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL,
                           uri, gtk_get_current_event_time(), &error);
#else
    gtk_show_uri(GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL,
                 uri, gtk_get_current_event_time(), &error);
#endif
    if (error != NULL)
      g_error_free(error);
    return TRUE;
  }

  /* 3. Relative file links and other non-web schemes: ignore so preview never navigates away. */
  webkit_policy_decision_ignore(decision);
  return TRUE;
}

static void
markdown_viewer_init(MarkdownViewer *self)
{
  self->priv = markdown_viewer_get_instance_private(self);
  self->priv->context_menu_handle =
    g_signal_connect(self, "context-menu", G_CALLBACK(on_webview_context_menu), NULL);
  self->priv->policy_handle =
    g_signal_connect(self, "decide-policy", G_CALLBACK(on_webview_decide_policy), NULL);
}

GtkWidget *
markdown_viewer_new(MarkdownConfig *conf)
{
  MarkdownViewer *self;

  self = g_object_new(MARKDOWN_TYPE_VIEWER, "config", conf, NULL);
  if (conf != NULL)
    markdown_viewer_set_zoom_level(self, viewer_conf_zoom(self), FALSE);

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
    /* Keep previous non-zero scroll offsets so typing does not reset view to top. */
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

/* Restore scroll position in an idle callback rather than a nested main loop in signals. */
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
  if (load_event == WEBKIT_LOAD_FINISHED) {
    schedule_scroll_restore(self);
  }
}

/* Read render options from [render] (theme/gfm/allow_html/toc/toc_depth); shared by preview and export. */
static unsigned
viewer_render_opts(MarkdownViewer *self, int *theme_out)
{
  unsigned opts = MD_OPT_HIGHLIGHT;
  gboolean gfm = TRUE, allow_html = FALSE, toc_on = TRUE;
  gint toc_depth = 2;
  gchar *theme_s = NULL;
  int theme = MD_THEME_LIGHT;

  if (self->priv->conf) {
    gfm = markdown_config_get_bool(self->priv->conf, "gfm", TRUE);
    allow_html = markdown_config_get_bool(self->priv->conf, "allow_html", FALSE);
    toc_on = markdown_config_get_bool(self->priv->conf, "toc", TRUE);
    toc_depth = markdown_config_get_int(self->priv->conf, "toc_depth", 2);
    theme_s = markdown_config_get_str(self->priv->conf, "theme", "light");
  }
  theme = g_strcmp0(theme_s, "dark") == 0 ? MD_THEME_DARK : MD_THEME_LIGHT;
  g_free(theme_s);
  if (toc_depth < 1 || toc_depth > 6)
    toc_depth = 2;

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

/* Export full HTML document through core md_render_document_ex (built-in default template
 * identical to `md2html --standalone`), same theme and GFM/sanitize/highlight/TOC options. */
gchar *
markdown_viewer_get_export_html(MarkdownViewer *self)
{
  char *doc;
  gchar *out;

  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), NULL);

  if (!self->priv->text) {
    update_internal_text(self, "");
  }

  {
    int theme = MD_THEME_LIGHT;
    unsigned opts = viewer_render_opts(self, &theme);
    doc = md_render_document_ex(self->priv->text->str, self->priv->text->len,
                                NULL, NULL, opts, theme, NULL);
    out = doc ? g_strdup(doc) : g_strdup("");
    if (doc)
      md_render_free(doc);
  }
  return out;
}

gboolean
markdown_viewer_update_view(MarkdownViewer *self)
{
  gchar *html;

  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), FALSE);

  /* This idle source is removed by GLib when we return FALSE; never remove it manually here. */
  self->priv->update_handle = 0;

  html = markdown_viewer_get_html(self);

  push_scroll_pos(self);

  if (html) {
    gchar *base_path;
    gchar *base_uri; /* A file URI not a path URI; last component is stripped */
    GError *error = NULL;
    GeanyDocument *doc = document_get_current();

    /* If the current document has a known path (i.e. is saved), use that as base URI. */
    if (DOC_VALID(doc) && doc->real_path != NULL) {
      gchar *base_dir = g_path_get_dirname(doc->real_path);
      base_path = g_build_filename(base_dir, "index.html", NULL);
      g_free(base_dir);
    }
    /* Otherwise use a file `index.html` in the current working directory. */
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

    g_free(self->priv->last_base_uri);
    self->priv->last_base_uri = g_strdup(base_uri);

    /* Connect a signal handler (only needed once) to restore the scroll
     * position once the webview is reloaded. */
    if (self->priv->load_handle == 0) {
      self->priv->load_handle =
        g_signal_connect_swapped(WEBKIT_WEB_VIEW(self), "load-changed",
          G_CALLBACK(on_webview_load_changed), self);
    }

    webkit_web_view_load_html(WEBKIT_WEB_VIEW(self), html, base_uri);
    webkit_web_view_set_zoom_level(WEBKIT_WEB_VIEW(self), viewer_conf_zoom(self));

    g_free(base_uri);
    g_free(html);
  }

  self->priv->update_handle = 0;
  return FALSE; /* Remove idle source. */
}

void
markdown_viewer_update_now(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  if (self->priv->update_handle > 0) {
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

  /* Skip re-queuing when both text and encoding are unchanged. */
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

  /* Clamp invalid/out-of-range ratios to [0, 1] without raising errors. */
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
