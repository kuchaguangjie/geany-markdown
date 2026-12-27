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
  int applied_theme;
  long last_prog_preview_ms;
  long last_rev_sync_ms;
  gulong script_msg_handle;
  WebKitUserContentManager *um;
};

#ifndef SCI_GETLINECOUNT
#define SCI_GETLINECOUNT 2154
#endif
#ifndef SCI_SETFIRSTVISIBLELINE
#define SCI_SETFIRSTVISIBLELINE 2148
#endif
#ifndef SCI_GETFIRSTVISIBLELINE
#define SCI_GETFIRSTVISIBLELINE 2152
#endif
#ifndef SCI_DOCLINEFROMVISIBLE
#define SCI_DOCLINEFROMVISIBLE 2145
#endif
#ifndef SCI_STYLEGETBACK
#define SCI_STYLEGETBACK 2019
#endif
#ifndef STYLE_DEFAULT
#define STYLE_DEFAULT 32
#endif
#ifndef SCI_POSITIONFROMLINE
#define SCI_POSITIONFROMLINE 2167
#endif
#ifndef SCI_BEGINUNDOACTION
#define SCI_BEGINUNDOACTION 2078
#endif
#ifndef SCI_ENDUNDOACTION
#define SCI_ENDUNDOACTION 2079
#endif
#ifndef SCI_SETTARGETSTART
#define SCI_SETTARGETSTART 2190
#endif
#ifndef SCI_SETTARGETEND
#define SCI_SETTARGETEND 2192
#endif
#ifndef SCI_REPLACETARGET
#define SCI_REPLACETARGET 2194
#endif

static void markdown_viewer_finalize (GObject *object);
static gboolean on_webview_context_menu (WebKitWebView *web_view,
  WebKitContextMenu *wmenu, GdkEvent *event, WebKitHitTestResult *hit_test_result,
  gpointer user_data);
static gboolean on_webview_decide_policy (WebKitWebView *web_view,
  WebKitPolicyDecision *decision, WebKitPolicyDecisionType decision_type,
  gpointer user_data);
static void on_conf_zoom_notify (GObject *obj, GParamSpec *pspec, gpointer data);
static void on_md_bridge_message (WebKitUserContentManager *um, JSCValue *value, gpointer user_data);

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
  if (self->priv->script_msg_handle > 0 && self->priv->um != NULL) {
    g_signal_handler_disconnect(self->priv->um, self->priv->script_msg_handle);
    webkit_user_content_manager_unregister_script_message_handler(self->priv->um, "mdBridge");
    self->priv->script_msg_handle = 0;
    self->priv->um = NULL;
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
  /* Order required by spec: Copy, Copy as Plain Text, Select All (the two Copy items adjacent). */
  self->priv->ctx_copy_item = gtk_menu_item_new_with_label(_("Copy"));
  self->priv->ctx_copy_plain_item = gtk_menu_item_new_with_label(_("Copy as Plain Text"));
  self->priv->ctx_select_all_item = gtk_menu_item_new_with_label(_("Select All"));

  gtk_menu_shell_append(GTK_MENU_SHELL(self->priv->ctx_menu), self->priv->ctx_copy_item);
  gtk_menu_shell_append(GTK_MENU_SHELL(self->priv->ctx_menu), self->priv->ctx_copy_plain_item);
  gtk_menu_shell_append(GTK_MENU_SHELL(self->priv->ctx_menu), self->priv->ctx_select_all_item);

  gtk_widget_show(self->priv->ctx_copy_item);
  gtk_widget_show(self->priv->ctx_copy_plain_item);
  gtk_widget_show(self->priv->ctx_select_all_item);

  g_signal_connect(self->priv->ctx_copy_item, "activate",
                   G_CALLBACK(on_ctx_copy_activate), self);
  g_signal_connect(self->priv->ctx_copy_plain_item, "activate",
                   G_CALLBACK(on_ctx_copy_plain_activate), self);
  g_signal_connect(self->priv->ctx_select_all_item, "activate",
                   G_CALLBACK(on_ctx_select_all_activate), self);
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

void
markdown_viewer_do_copy(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(self),
                                          WEBKIT_EDITING_COMMAND_COPY);
}

void
markdown_viewer_do_select_all(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  webkit_web_view_execute_editing_command(WEBKIT_WEB_VIEW(self),
                                          WEBKIT_EDITING_COMMAND_SELECT_ALL);
}

void
markdown_viewer_do_zoom_in(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  markdown_viewer_change_zoom(self, 1);
}

void
markdown_viewer_do_zoom_out(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  markdown_viewer_change_zoom(self, -1);
}

void
markdown_viewer_do_zoom_reset(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  markdown_viewer_set_zoom_level(self, 1.0, TRUE);
}

void
markdown_viewer_open_search(MarkdownViewer *self)
{
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(self),
    "if (window.mdPreviewSearchOpen) { window.mdPreviewSearchOpen(); }",
    -1, NULL, NULL, NULL, NULL, NULL);
}

/* Preview-local fallback for Ctrl+Shift combos; Geany plugin keybindings are the
 * primary binding mechanism. Non-Shift bindings are intentionally NOT handled. */
gboolean
markdown_viewer_handle_key(MarkdownViewer *self, guint keyval, guint state)
{
  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), FALSE);

  if (!(state & GDK_CONTROL_MASK) || !(state & GDK_SHIFT_MASK) || !(state & GDK_MOD1_MASK))
    return FALSE;
  if (state & (GDK_SUPER_MASK | GDK_HYPER_MASK))
    return FALSE;

  switch (keyval) {
    case GDK_KEY_c:
    case GDK_KEY_C:
      markdown_viewer_do_copy(self);
      return TRUE;
    case GDK_KEY_a:
    case GDK_KEY_A:
      markdown_viewer_do_select_all(self);
      return TRUE;
    case GDK_KEY_0:
    case GDK_KEY_KP_0:
      markdown_viewer_do_zoom_reset(self);
      return TRUE;
    case GDK_KEY_equal:
    case GDK_KEY_plus:
    case GDK_KEY_KP_Add:
      markdown_viewer_do_zoom_in(self);
      return TRUE;
    case GDK_KEY_minus:
    case GDK_KEY_KP_Subtract:
      markdown_viewer_do_zoom_out(self);
      return TRUE;
    case GDK_KEY_f:
    case GDK_KEY_F:
      markdown_viewer_open_search(self);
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

/* Minimal flat-JSON string value extractor for script bridge messages (handles escapes). */
static void append_utf8_bmp(GString *gs, guint cp)
{
  if (cp < 0x80) {
    g_string_append_c(gs, (char)cp);
  } else if (cp < 0x800) {
    g_string_append_c(gs, (char)(0xC0 | (cp >> 6)));
    g_string_append_c(gs, (char)(0x80 | (cp & 0x3F)));
  } else {
    g_string_append_c(gs, (char)(0xE0 | (cp >> 12)));
    g_string_append_c(gs, (char)(0x80 | ((cp >> 6) & 0x3F)));
    g_string_append_c(gs, (char)(0x80 | (cp & 0x3F)));
  }
}

static gchar *json_get_str_field(const gchar *json, const gchar *key)
{
  if (!json || !key)
    return NULL;
  gchar *needle = g_strdup_printf("\"%s\"", key);
  const gchar *p = strstr(json, needle);
  g_free(needle);
  if (!p)
    return NULL;
  p = strchr(p, ':');
  if (!p)
    return NULL;
  p++;
  while (*p == ' ' || *p == '\t')
    p++;
  if (*p != '"')
    return NULL;
  p++;

  GString *out = g_string_new("");
  while (*p && *p != '"') {
    if (*p == '\\' && p[1] != '\0') {
      p++;
      switch (*p) {
        case 'n': g_string_append_c(out, '\n'); break;
        case 'r': g_string_append_c(out, '\r'); break;
        case 't': g_string_append_c(out, '\t'); break;
        case 'b': g_string_append_c(out, '\b'); break;
        case 'f': g_string_append_c(out, '\f'); break;
        case 'u': {
          guint cp = 0;
          int ok = 1;
          for (int i = 1; i <= 4; i++) {
            char c = p[i];
            int v = -1;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
            if (v < 0) { ok = 0; break; }
            cp = cp * 16 + (guint)v;
          }
          if (ok) {
            append_utf8_bmp(out, cp);
            p += 4;
          }
          break;
        }
        default: g_string_append_c(out, *p); break;
      }
      p++;
    } else {
      g_string_append_c(out, *p++);
    }
  }
  return g_string_free(out, FALSE);
}

static gint json_get_int_field(const gchar *json, const gchar *key, gboolean *found)
{
  *found = FALSE;
  if (!json || !key)
    return 0;
  gchar *needle = g_strdup_printf("\"%s\"", key);
  const gchar *p = strstr(json, needle);
  g_free(needle);
  if (!p)
    return 0;
  p = strchr(p, ':');
  if (!p)
    return 0;
  p++;
  while (*p == ' ' || *p == '\t')
    p++;
  if (*p != '-' && (*p < '0' || *p > '9'))
    return 0;
  gchar *end = NULL;
  long v = strtol(p, &end, 10);
  if (end == p)
    return 0;
  *found = TRUE;
  if (v < 0)
    return 0;
  if (v > 1000000L)
    return 1000000L;
  return (gint) v;
}

static gboolean json_bool_value(const gchar *json, const gchar *key, gboolean def, gboolean *found)
{
  *found = FALSE;
  if (!json || !key)
    return def;
  gchar *needle = g_strdup_printf("\"%s\"", key);
  const gchar *p = strstr(json, needle);
  g_free(needle);
  if (!p)
    return def;
  p = strchr(p, ':');
  if (!p)
    return def;
  p++;
  while (*p == ' ' || *p == '\t')
    p++;
  if (strncmp(p, "true", 4) == 0) {
    *found = TRUE;
    return TRUE;
  }
  if (strncmp(p, "false", 5) == 0) {
    *found = TRUE;
    return FALSE;
  }
  return def;
}

/* Match a GFM task checkbox at start of line [ls, le); sets *bracket_off (byte offset of inner char). */
static gboolean match_task_line(const char *ls, size_t len, size_t *bracket_off)
{
  size_t i = 0;
  while (i < len && (ls[i] == ' ' || ls[i] == '\t'))
    i++;
  if (i >= len || (ls[i] != '-' && ls[i] != '*' && ls[i] != '+'))
    return FALSE;
  i++;
  if (i >= len || (ls[i] != ' ' && ls[i] != '\t'))
    return FALSE;
  while (i < len && (ls[i] == ' ' || ls[i] == '\t'))
    i++;
  if (i + 3 > len)
    return FALSE;
  /* i is at '[', inner char at i+1, ']' at i+2 */
  if (ls[i] != '[' || ls[i + 2] != ']')
    return FALSE;
  char inner = ls[i + 1];
  if (inner != ' ' && inner != 'x' && inner != 'X')
    return FALSE;
  if (i + 3 < len && ls[i + 3] != ' ' && ls[i + 3] != '\t')
    return FALSE;
  *bracket_off = i + 1;
  return TRUE;
}

static gdouble json_get_double_field(const gchar *json, const gchar *key, gboolean *found)
{
  *found = FALSE;
  if (!json || !key)
    return 0.0;
  gchar *needle = g_strdup_printf("\"%s\"", key);
  const gchar *p = strstr(json, needle);
  g_free(needle);
  if (!p)
    return 0.0;
  p = strchr(p, ':');
  if (!p)
    return 0.0;
  p++;
  while (*p == ' ' || *p == '\t')
    p++;
  gchar *end = NULL;
  gdouble v = g_ascii_strtod(p, &end);
  if (end == p)
    return 0.0;
  *found = TRUE;
  return v;
}

static void handle_preview_scroll_to_editor(MarkdownViewer *self, gdouble ratio)
{
  if (!self->priv->conf ||
      !markdown_config_get_bool(self->priv->conf, "scroll_sync_back", TRUE))
    return;
  if (!(ratio >= 0.0) || ratio != ratio)
    ratio = 0.0;
  if (ratio > 1.0)
    ratio = 1.0;

  long now_ms = (long) (g_get_monotonic_time() / 1000);
  /* Anti-loop: ignore events echoing programmatic editor->preview scrolls for 200ms */
  if (self->priv->last_prog_preview_ms > 0 &&
      now_ms - self->priv->last_prog_preview_ms < 200)
    return;
  /* Throttle reverse updates to at most one per 60ms */
  if (self->priv->last_rev_sync_ms > 0 &&
      now_ms - self->priv->last_rev_sync_ms < 60)
    return;

  GeanyDocument *doc = document_get_current();
  if (!DOC_VALID(doc) || !doc->file_type ||
      g_strcmp0(doc->file_type->name, "Markdown") != 0)
    return;
  if (!doc->editor || !doc->editor->sci)
    return;

  ScintillaObject *sci = doc->editor->sci;
  gint line_count = (gint) scintilla_send_message(sci, SCI_GETLINECOUNT, 0, 0);
  if (line_count <= 1) {
    self->priv->last_rev_sync_ms = now_ms;
    return;
  }
  gint target_doc = (gint) (ratio * (gdouble)(line_count - 1) + 0.5);
  if (target_doc < 0)
    target_doc = 0;
  if (target_doc > line_count - 1)
    target_doc = line_count - 1;

  gint first_vis = (gint) scintilla_send_message(sci, SCI_GETFIRSTVISIBLELINE, 0, 0);
  gint first_doc = (gint) scintilla_send_message(sci, SCI_DOCLINEFROMVISIBLE, (unsigned long)first_vis, 0);
  gint diff = target_doc - first_doc;
  if (diff < 0)
    diff = -diff;
  if (diff <= 1) {
    self->priv->last_rev_sync_ms = now_ms;
    return; /* Already near target line; no need to fight */
  }

  gint target_vis = target_doc;
#ifdef SCI_VISIBLEFROMDOCLINE
  target_vis = (gint) scintilla_send_message(sci, SCI_VISIBLEFROMDOCLINE, (unsigned long)target_doc, 0);
#endif
  scintilla_send_message(sci, SCI_SETFIRSTVISIBLELINE, (unsigned long)target_vis, 0);
  self->priv->last_rev_sync_ms = now_ms;
}

static void handle_task_toggle(MarkdownViewer *self, gint task_index, gboolean checked)
{
  if (task_index < 0 || task_index > 1000000)
    return;
  GeanyDocument *doc = document_get_current();
  if (!DOC_VALID(doc) || !doc->file_type ||
      g_strcmp0(doc->file_type->name, "Markdown") != 0 ||
      doc->editor == NULL || doc->editor->sci == NULL)
    return;

  ScintillaObject *sci = doc->editor->sci;
  const char *src = (const char *) scintilla_send_message(sci, SCI_GETCHARACTERPOINTER, 0, 0);
  if (!src)
    return;

  /* Walk lines matching GFM task items until the requested task ordinal */
  const char *p = src;
  gint line_no = 0;
  gint task_ord = 0;
  while (*p) {
    const char *le = strchr(p, '\n');
    size_t len = le ? (size_t)(le - p) : strlen(p);
    if (len > 0 && p[len - 1] == '\r')
      len--;
    size_t boff = 0;
    if (match_task_line(p, len, &boff)) {
      if (task_ord == task_index) {
        long line_start = (long) scintilla_send_message(sci, SCI_POSITIONFROMLINE, (unsigned long)line_no, 0);
        long pos = line_start + (long) boff;
        char repl = checked ? 'x' : ' ';
        scintilla_send_message(sci, SCI_BEGINUNDOACTION, 0, 0);
        scintilla_send_message(sci, SCI_SETTARGETSTART, (unsigned long)pos, 0);
        scintilla_send_message(sci, SCI_SETTARGETEND, (unsigned long)(pos + 1), 0);
        scintilla_send_message(sci, SCI_REPLACETARGET, 1, (long) &repl);
        scintilla_send_message(sci, SCI_ENDUNDOACTION, 0, 0);

        const char *updated = (const char *) scintilla_send_message(sci, SCI_GETCHARACTERPOINTER, 0, 0);
        if (updated) {
          markdown_viewer_set_markdown(self, updated, doc->encoding ? doc->encoding : "UTF-8");
          markdown_viewer_update_now(self);
        }
        return;
      }
      task_ord++;
    }
    if (!le)
      break;
    p = le + 1;
    line_no++;
  }
  /* Task index not found (document changed or invalid index): ignore safely. */
}

static void on_md_bridge_message(WebKitUserContentManager *um, JSCValue *value, gpointer user_data)
{
  MarkdownViewer *self = MARKDOWN_VIEWER(user_data);
  (void) um;
  if (!MARKDOWN_IS_VIEWER(self) || value == NULL)
    return;

  gchar *msg = jsc_value_to_string(value);
  if (!msg)
    return;

  gchar *cmd = json_get_str_field(msg, "cmd");
  if (cmd && strcmp(cmd, "copy") == 0) {
    gchar *text = json_get_str_field(msg, "text");
    if (text != NULL)
      gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), text, -1);
    g_free(text);
  } else if (cmd && strcmp(cmd, "preview-scroll") == 0) {
    gboolean found_r = FALSE;
    gdouble ratio = json_get_double_field(msg, "ratio", &found_r);
    if (found_r)
      handle_preview_scroll_to_editor(self, ratio);
  } else if (cmd && strcmp(cmd, "task") == 0) {
    gboolean found_i = FALSE, found_c = FALSE;
    gint idx = json_get_int_field(msg, "index", &found_i);
    gboolean checked = json_bool_value(msg, "checked", FALSE, &found_c);
    if (found_i && found_c)
      handle_task_toggle(self, idx, checked);
  }
  g_free(cmd);
  g_free(msg);
}

static void
markdown_viewer_init(MarkdownViewer *self)
{
  self->priv = markdown_viewer_get_instance_private(self);
  self->priv->applied_theme = -1;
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
  {
    WebKitUserContentManager *um = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(self));
    if (um != NULL) {
      self->priv->um = um;
      webkit_user_content_manager_register_script_message_handler(um, "mdBridge");
      self->priv->script_msg_handle =
        g_signal_connect(um, "script-message-received::mdBridge",
                         G_CALLBACK(on_md_bridge_message), self);
    }
  }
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

/* Detect editor background brightness via Scintilla SCI_STYLEGETBACK (0.5-weight symmetric RGB
 * luminance is robust to BGR/RGB packing differences; threshold 140 separates dark vs light). */
static gdouble parse_hex_lum(const gchar *hex)
{
  unsigned r = 0, g = 0, b = 0;
  if (hex && hex[0] == '#' && sscanf(hex + 1, "%2x%2x%2x", &r, &g, &b) == 3)
    return (206.0 * r + 588.0 * g + 206.0 * b) / 1000.0;
  return -1.0;
}

static gdouble editor_bg_luminance(MarkdownViewer *self)
{
  GeanyDocument *doc = document_get_current();
  if (DOC_VALID(doc) && doc->editor != NULL && doc->editor->sci != NULL) {
    long col = (long) scintilla_send_message(doc->editor->sci, SCI_STYLEGETBACK, STYLE_DEFAULT, 0);
    double r = (double)((col >> 16) & 0xFF);
    double g = (double)((col >> 8) & 0xFF);
    double b = (double)(col & 0xFF);
    return (206.0 * r + 588.0 * g + 206.0 * b) / 1000.0;
  }
  gchar *view_bg = NULL;
  if (self && self->priv && self->priv->conf)
    g_object_get(self->priv->conf, "bg-color", &view_bg, NULL);
  gdouble lum = parse_hex_lum(view_bg);
  g_free(view_bg);
  return lum;
}

static int resolve_preview_theme(MarkdownViewer *self)
{
  gchar *mode = self->priv->conf ? markdown_config_get_str(self->priv->conf, "theme", "auto") : g_strdup("auto");
  int t;
  if (g_strcmp0(mode, "dark") == 0) {
    t = MD_THEME_DARK;
  } else if (g_strcmp0(mode, "light") == 0) {
    t = MD_THEME_LIGHT;
  } else {
    gdouble lum = editor_bg_luminance(self);
    t = (lum >= 0.0 && lum < 140.0) ? MD_THEME_DARK : MD_THEME_LIGHT;
  }
  g_free(mode);
  return t;
}

void
markdown_viewer_check_auto_theme(MarkdownViewer *self)
{
  gchar *mode;
  int cur;
  g_return_if_fail(MARKDOWN_IS_VIEWER(self));
  if (!self->priv->conf)
    return;
  mode = markdown_config_get_str(self->priv->conf, "theme", "auto");
  gboolean is_auto = (g_strcmp0(mode, "auto") == 0 || (g_strcmp0(mode, "light") != 0 && g_strcmp0(mode, "dark") != 0));
  g_free(mode);
  if (!is_auto)
    return;
  cur = resolve_preview_theme(self);
  if (self->priv->applied_theme >= 0 && cur != self->priv->applied_theme)
    markdown_viewer_update_now(self);
}

/* Load user custom CSS from [render] custom_css. Returns NULL when unset or unreadable
 * (logging a warning on unreadable files and continuing rendering). Caller g_free()s result. */
static gchar *
load_user_css(MarkdownViewer *self)
{
  gchar *path = self->priv->conf ? markdown_config_get_str(self->priv->conf, "custom_css", "") : NULL;
  if (!path || !path[0]) {
    g_free(path);
    return NULL;
  }
  gchar *content = NULL;
  GError *err = NULL;
  if (!g_file_get_contents(path, &content, NULL, &err)) {
    g_warning("Could not read custom CSS file '%s': %s (continuing without custom CSS)",
              path, (err && err->message) ? err->message : "read error");
    if (err)
      g_error_free(err);
    g_free(path);
    return NULL;
  }
  g_free(path);
  return content;
}

static gchar *
template_replace(MarkdownViewer *self, int theme, const gchar *html_text, const gchar *toc_text)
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
    const gchar *css = md_theme_css(theme);
    const gchar *bg = (theme == MD_THEME_DARK) ? "#0d1117" : "#ffffff";
    const gchar *fg = (theme == MD_THEME_DARK) ? "#e6edf3" : "#000000";
    GString *css_all = g_string_new(css);
    /* Enforce theme background/foreground colors so template backgrounds cannot override. */
    g_string_append_printf(css_all,
      "\nhtml, body { background-color: %s !important; color: %s !important; }\n", bg, fg);
    gchar *user_css = load_user_css(self);
    if (user_css && user_css[0]) {
      g_string_append_c(css_all, '\n');
      g_string_append(css_all, user_css);
      g_string_append_c(css_all, '\n');
    }
    g_free(user_css);
    replace_all(self, tmpl, "@@title@@", "Markdown Preview");
    replace_all(self, tmpl, "@@toc@@", toc_text ? toc_text : "");
    replace_all(self, tmpl, "@@css@@", css_all->str);
    g_string_free(css_all, TRUE);
  }
  replace_all(self, tmpl, "@@font_name@@", font_name);
  replace_all(self, tmpl, "@@code_font_name@@", code_font_name);
  replace_all(self, tmpl, "@@font_point_size@@", font_pt_size);
  replace_all(self, tmpl, "@@code_font_point_size@@", code_font_pt_size);
  (void) bg_color;
  (void) fg_color;
  replace_all(self, tmpl, "@@bg_color@@", theme == MD_THEME_DARK ? "#0d1117" : "#ffffff");
  replace_all(self, tmpl, "@@fg_color@@", theme == MD_THEME_DARK ? "#e6edf3" : "#000000");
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
    theme_s = markdown_config_get_str(self->priv->conf, "theme", "auto");
  }
  if (g_strcmp0(theme_s, "dark") == 0)
    theme = MD_THEME_DARK;
  else if (g_strcmp0(theme_s, "light") == 0)
    theme = MD_THEME_LIGHT;
  else
    theme = resolve_preview_theme(self); /* auto: follow editor colors */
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

/* Build preview-only search bar markup and client-side script (not included in export/CLI). */
static gchar *
inject_preview_search(MarkdownViewer *self, const gchar *full_html, int theme)
{
  (void) self;
  GString *bar = g_string_new("");
  g_string_append(bar, "<div id=\"md-searchbar\" class=\"md-searchbar\" hidden>");
  g_string_append_printf(bar,
    "<input type=\"text\" id=\"md-search-input\" placeholder=\"%s\" autocomplete=\"off\">",
    _("Search preview..."));
  g_string_append(bar, "<span id=\"md-search-count\" class=\"md-search-count\"></span>");
  g_string_append_printf(bar, "<button type=\"button\" id=\"md-search-prev\">%s</button>", _("Previous"));
  g_string_append_printf(bar, "<button type=\"button\" id=\"md-search-next\">%s</button>", _("Next"));
  g_string_append_printf(bar, "<button type=\"button\" id=\"md-search-close\">%s</button>", _("Close"));
  g_string_append(bar, "</div>");

  const char *bar_bg = (theme == MD_THEME_DARK) ? "#1e242b" : "#f6f8fa";
  const char *bar_fg = (theme == MD_THEME_DARK) ? "#e6edf3" : "#24292f";
  GString *style = g_string_new("<style>\n");
  g_string_append_printf(style,
    ".md-searchbar { position: fixed; top: 0; left: 0; right: 0; z-index: 9999;"
    " align-items: center; gap: 6px; padding: 6px 10px; font-family: sans-serif; font-size: 13px;"
    " background: %s; color: %s; border-bottom: 1px solid rgba(128,128,128,0.45); }\n"
    ".md-searchbar[hidden] { display: none !important; }\n"
    ".md-searchbar:not([hidden]) { display: flex !important; }\n"
    ".md-searchbar input { flex: 1; padding: 4px 8px; }\n"
    ".md-searchbar.md-search-nomatch input { background: #ffe3e3; color: #c92a2a; border: 2px solid #e03131; }\n"
    ".md-searchbar.md-search-nomatch .md-search-count { color: #fa5252; font-weight: bold; }\n"
    "mark.md-search-hit { background: #ffe066; color: #000000; }\n"
    "mark.md-search-hit.md-search-current { background: #ff922b; color: #000000; outline: 2px solid #d9480f; }\n",
    bar_bg, bar_fg);
  g_string_append(style, "</style>\n");

  static const char *js =
    "<script>(function(){\n"
    "var bar=document.getElementById('md-searchbar');\n"
    "var input=document.getElementById('md-search-input');\n"
    "var cnt=document.getElementById('md-search-count');\n"
    "if(!bar||!input||!cnt){return;}\n"
    "var marks=[];var cur=0;\n"
    "function clearMarks(){\n"
    "  var list=document.querySelectorAll('mark.md-search-hit');\n"
    "  for(var i=0;i<list.length;i++){var m=list[i];var p=m.parentNode;if(!p)continue;\n"
    "    p.replaceChild(document.createTextNode(m.textContent),m);}\n"
    "  document.body.normalize();marks=[];cur=0;\n"
    "}\n"
    "function showCurrent(){\n"
    "  for(var i=0;i<marks.length;i++){if(i===cur){marks[i].classList.add('md-search-current');}else{marks[i].classList.remove('md-search-current');}}\n"
    "  var q=input.value;\n"
    "  if(marks.length===0){cnt.textContent=q?'0 / 0':'';bar.classList.toggle('md-search-nomatch',!!q);return;}\n"
    "  bar.classList.remove('md-search-nomatch');\n"
    "  if(cur<0){cur=marks.length-1;}if(cur>=marks.length){cur=0;}\n"
    "  cnt.textContent=(cur+1)+' / '+marks.length;\n"
    "  marks[cur].classList.add('md-search-current');\n"
    "  if(marks[cur].scrollIntoView){marks[cur].scrollIntoView({block:'center'});}\n"
    "}\n"
    "function runSearch(){\n"
    "  clearMarks();var q=input.value;if(!q){cnt.textContent='';bar.classList.remove('md-search-nomatch');return;}\n"
    "  var ql=q.toLowerCase();\n"
    "  var walker=document.createTreeWalker(document.body,NodeFilter.SHOW_TEXT,{\n"
    "    acceptNode:function(n){var p=n.parentElement;if(!p){return NodeFilter.FILTER_REJECT;}\n"
    "      if(p.closest&&(p.closest('#md-searchbar')||p.closest('script')||p.closest('style')||p.closest('mark.md-search-hit'))){return NodeFilter.FILTER_REJECT;}\n"
    "      return n.nodeValue&&n.nodeValue.toLowerCase().indexOf(ql)>=0?NodeFilter.FILTER_ACCEPT:NodeFilter.FILTER_REJECT;}\n"
    "  },false);\n"
    "  var nodes=[];while(walker.nextNode()){nodes.push(walker.currentNode);}\n"
    "  for(var i=0;i<nodes.length;i++){var n=nodes[i];var t=n.nodeValue;var low=t.toLowerCase();\n"
    "    var frag=document.createDocumentFragment();var pos=0;var idx;\n"
    "    while((idx=low.indexOf(ql,pos))!==-1){if(idx>pos){frag.appendChild(document.createTextNode(t.substring(pos,idx)));}\n"
    "      var mk=document.createElement('mark');mk.className='md-search-hit';mk.textContent=t.substring(idx,idx+q.length);\n"
    "      frag.appendChild(mk);marks.push(mk);pos=idx+q.length;}\n"
    "    if(pos<t.length){frag.appendChild(document.createTextNode(t.substring(pos)));}\n"
    "    if(n.parentNode){n.parentNode.replaceChild(frag,n);}\n"
    "  }\n"
    "  cur=0;showCurrent();\n"
    "}\n"
    "function nextHit(){if(!marks.length){return;}cur=(cur+1)%marks.length;showCurrent();}\n"
    "function prevHit(){if(!marks.length){return;}cur=(cur-1+marks.length)%marks.length;showCurrent();}\n"
    "window.mdPreviewSearchOpen=function(){\n"
    "  bar.hidden=false;document.body.style.paddingTop=(bar.offsetHeight||36)+'px';\n"
    "  input.focus();if(input.select){input.select();}runSearch();\n"
    "};\n"
    "window.mdPreviewSearchClose=function(){\n"
    "  clearMarks();bar.hidden=true;bar.classList.remove('md-search-nomatch');\n"
    "  document.body.style.paddingTop='';\n"
    "};\n"
    "input.addEventListener('input',function(){runSearch();});\n"
    "input.addEventListener('keydown',function(e){\n"
    "  if(e.key==='Enter'||e.keyCode===13){e.preventDefault();e.stopPropagation();if(e.shiftKey){prevHit();}else{nextHit();}return;}\n"
    "  if(e.key==='Escape'||e.key==='Esc'||e.keyCode===27){e.preventDefault();e.stopPropagation();window.mdPreviewSearchClose();}\n"
    "});\n"
    "document.getElementById('md-search-next').addEventListener('click',function(e){e.preventDefault();nextHit();input.focus();});\n"
    "document.getElementById('md-search-prev').addEventListener('click',function(e){e.preventDefault();prevHit();input.focus();});\n"
    "document.getElementById('md-search-close').addEventListener('click',function(e){e.preventDefault();window.mdPreviewSearchClose();});\n"
    "})();</script>\n";

  GString *out = g_string_new("");
  /* Insert search bar right after <body ...> if present, else at start */
  const char *body_tag = strstr(full_html, "<body");
  if (body_tag) {
    const char *body_end = strchr(body_tag, '>');
    if (body_end) {
      g_string_append_len(out, full_html, body_end + 1 - full_html);
      g_string_append(out, bar->str);
      g_string_append(out, body_end + 1);
    } else {
      g_string_append(out, bar->str);
      g_string_append(out, full_html);
    }
  } else {
    g_string_append(out, bar->str);
    g_string_append(out, full_html);
  }
  /* Insert CSS + JS before </body> (or append at end) */
  GString *bundle = g_string_new("");
  g_string_append(bundle, style->str);
  g_string_append(bundle, js);

  char *joined = out->str;
  const char *close_b = strstr(joined, "</body>");
  GString *final_s = g_string_new("");
  if (close_b) {
    g_string_append_len(final_s, joined, close_b - joined);
    g_string_append(final_s, bundle->str);
    g_string_append(final_s, close_b);
  } else {
    g_string_append(final_s, joined);
    g_string_append(final_s, bundle->str);
  }
  g_string_free(bar, TRUE);
  g_string_free(style, TRUE);
  g_string_free(out, TRUE);
  g_string_free(bundle, TRUE);
  return g_string_free(final_s, FALSE);
}

static gchar *local_replace_all(const gchar *src, const gchar *needle, const gchar *replacement)
{
  GString *out = g_string_new("");
  const gchar *p = src;
  gsize nl = strlen(needle);
  while (*p) {
    const gchar *hit = strstr(p, needle);
    if (!hit)
      break;
    g_string_append_len(out, p, hit - p);
    g_string_append(out, replacement);
    p = hit + nl;
  }
  g_string_append(out, p);
  return g_string_free(out, FALSE);
}

/* Inject task-list writeback and TOC active-section scroll-spy into preview HTML only. */
static gchar *
inject_preview_interactive(MarkdownViewer *self, const gchar *html)
{
  (void) self;
  gchar *labels_js = NULL;
  {
    gchar *ld = js_quote_fragment(_("Copy"));
    gchar *lok = js_quote_fragment(_("Copied!"));
    gchar *lerr = js_quote_fragment(_("Copy failed!"));
    labels_js = g_strdup_printf("<script>window.__mdCopyLabels={d:\"%s\",ok:\"%s\",e:\"%s\"};</script>\n", ld, lok, lerr);
    g_free(ld);
    g_free(lok);
    g_free(lerr);
  }
  gchar *loc_button = g_strdup_printf("<button type=\"button\" class=\"code-copy-btn\">%s</button>", _("Copy"));
  gchar *localized_html = local_replace_all(html, "<button type=\"button\" class=\"code-copy-btn\">Copy</button>", loc_button);
  g_free(loc_button);

  static const char *bundle =
    "<style>\n"
    "nav.toc a.md-toc-active { font-weight: bold; text-decoration: underline;"
    " background: rgba(88,166,255,0.25); border-radius: 3px; }\n"
    "input.task-list-item-checkbox { cursor: pointer; }\n"
    "</style>\n"
    "<script>(function(){\n"
    "function bridgeSend(o){try{if(window.webkit&&window.webkit.messageHandlers&&window.webkit.messageHandlers.mdBridge){window.webkit.messageHandlers.mdBridge.postMessage(JSON.stringify(o));}}catch(e){}}\n"
    "var inputs=document.querySelectorAll('input[type=\"checkbox\"]');\n"
    "var idx=0;\n"
    "for(var i=0;i<inputs.length;i++){(function(cb){\n"
    "  var isTask=cb.classList.contains('task-list-item-checkbox')||(cb.parentNode&&cb.parentNode.classList&&cb.parentNode.classList.contains('task-list-item'));\n"
    "  if(!isTask){return;}\n"
    "  cb.removeAttribute('disabled');cb.disabled=false;\n"
    "  cb.setAttribute('data-md-task-idx',String(idx));idx++;\n"
    "  cb.addEventListener('change',function(ev){if(ev&&ev.stopPropagation){ev.stopPropagation();}var ti=parseInt(this.getAttribute('data-md-task-idx'),10);bridgeSend({cmd:'task',index:ti,checked:!!this.checked});});\n"
    "})(inputs[i]);}\n"
    "var tocPairs=[];var links=document.querySelectorAll('nav.toc a[href^=\"#\"]');\n"
    "for(var j=0;j<links.length;j++){(function(a){\n"
    "  var href=a.getAttribute('href');if(!href||href.length<2){return;}\n"
    "  var id=href.slice(1);try{id=decodeURIComponent(id);}catch(e){}\n"
    "  var el=document.getElementById(id);if(!el){return;}\n"
    "  tocPairs.push({link:a,el:el});\n"
    "})(links[j]);}\n"
    "var curLink=null;\n"
    "function markLink(l){\n"
    "  for(var k=0;k<tocPairs.length;k++){var al=tocPairs[k].link;if(al===l){al.classList.add('md-toc-active');al.setAttribute('aria-current','true');}else{al.classList.remove('md-toc-active');al.removeAttribute('aria-current');}}\n"
    "  curLink=l;\n"
    "}\n"
    "for(var c=0;c<tocPairs.length;c++){(function(p){p.link.addEventListener('click',function(){markLink(p.link);});})(tocPairs[c]);}\n"
    "var ticking=false;\n"
    "function updateActive(){\n"
    "  if(!tocPairs.length){return;}\n"
    "  var best=tocPairs[0];\n"
    "  for(var m=0;m<tocPairs.length;m++){var r=tocPairs[m].el.getBoundingClientRect();if(r.top<=110){best=tocPairs[m];}else{break;}}\n"
    "  markLink(best.link);\n"
    "}\n"
    "function onScroll(){if(ticking){return;}ticking=true;var run=function(){ticking=false;updateActive();};if(window.requestAnimationFrame){window.requestAnimationFrame(run);}else{setTimeout(run,50);}}\n"
    "window.addEventListener('scroll',onScroll,false);\n"
    "updateActive();\n"
    "})();</script>\n"
    "<script>(function(){\n"
    "var lastSent=0,timer=null;\n"
    "function postScroll(){if(window.__mdSuppressPreviewScroll){return;}var now=Date.now();\n"
    "if(now-lastSent<90){if(!timer){timer=setTimeout(function(){timer=null;postScroll();},95);}return;}\n"
    "lastSent=now;\n"
    "try{if(window.webkit&&window.webkit.messageHandlers&&window.webkit.messageHandlers.mdBridge){\n"
    "var sh=document.documentElement.scrollHeight-window.innerHeight;var r=sh>0?(window.pageYOffset||document.documentElement.scrollTop||0)/sh:0;\n"
    "if(r<0){r=0;}if(r>1){r=1;}window.webkit.messageHandlers.mdBridge.postMessage(JSON.stringify({cmd:'preview-scroll',ratio:r}));}}catch(e){}}\n"
    "window.addEventListener('scroll',postScroll,false);\n"
    "})();</script>\n";

  GString *out = g_string_new("");
  const char *base_in = localized_html;
  const char *close_b = strstr(base_in, "</body>");
  if (close_b) {
    g_string_append_len(out, base_in, close_b - base_in);
    g_string_append(out, labels_js);
    g_string_append(out, bundle);
    g_string_append(out, close_b);
  } else {
    g_string_append(out, base_in);
    g_string_append(out, labels_js);
    g_string_append(out, bundle);
  }
  g_free(labels_js);
  g_free(localized_html);
  return g_string_free(out, FALSE);
}

gchar *
markdown_viewer_get_html(MarkdownViewer *self)
{
  gchar *md_as_html, *html = NULL;
  char *toc = NULL;
  int resolved_theme = MD_THEME_LIGHT;

  g_return_val_if_fail(MARKDOWN_IS_VIEWER(self), NULL);

  /* Ensure the internal buffer is created */
  if (!self->priv->text) {
    update_internal_text(self, "");
  }

  {
    unsigned opts = viewer_render_opts(self, &resolved_theme);
    self->priv->applied_theme = resolved_theme;
    md_as_html = md_render_html_ex(self->priv->text->str, self->priv->text->len, opts, &toc);
    if (md_as_html != NULL) {
      gchar *base_html = template_replace(self, resolved_theme, md_as_html, toc);
      gchar *with_search = inject_preview_search(self, base_html, resolved_theme);
      html = inject_preview_interactive(self, with_search);
      g_free(with_search);
      g_free(base_html);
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
    gchar *user_css = load_user_css(self);
    const gchar *extra_css = (user_css && user_css[0]) ? user_css : NULL;
    doc = md_render_document_ex(self->priv->text->str, self->priv->text->len, NULL, NULL, opts, theme, extra_css);
    g_free(user_css);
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

  {
    long now_ms = (long) (g_get_monotonic_time() / 1000);
    /* Avoid fighting a just-performed preview-initiated editor scroll */
    if (self->priv->last_rev_sync_ms > 0 && now_ms - self->priv->last_rev_sync_ms < 150)
      return;
    self->priv->last_prog_preview_ms = now_ms;
  }
  g_ascii_formatd(rbuf, sizeof(rbuf), "%.6f", ratio);
  script = g_strdup_printf(
    "window.__mdSuppressPreviewScroll=true;"
    "var ratio = %s; window.scrollTo(0, ratio * (document.documentElement.scrollHeight - window.innerHeight));"
    "setTimeout(function(){window.__mdSuppressPreviewScroll=false;}, 150);",
    rbuf);
  webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(self), script, -1,
                                      NULL, NULL, NULL, NULL, NULL);
  g_free(script);
}
