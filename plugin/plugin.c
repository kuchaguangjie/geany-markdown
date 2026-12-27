/*
 * plugin.c - Part of the Geany Markdown plugin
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
#include <libintl.h>
#include <geanyplugin.h>
#include <gdk/gdkkeysyms.h>
#include "markdown_render.h"
#include "viewer.h"
#include "conf.h"

#ifndef SCI_GETSELECTIONSTART
#define SCI_GETSELECTIONSTART 2164
#endif
#ifndef SCI_GETSELECTIONEND
#define SCI_GETSELECTIONEND 2165
#endif
#ifndef SCI_LINEFROMPOSITION
#define SCI_LINEFROMPOSITION 2166
#endif
#ifndef SCI_POSITIONFROMLINE
#define SCI_POSITIONFROMLINE 2167
#endif
#ifndef SCI_GETLINEENDPOSITION
#define SCI_GETLINEENDPOSITION 2136
#endif
#ifndef SCI_GETLINECOUNT
#define SCI_GETLINECOUNT 2154
#endif
#ifndef SCI_GETCHARACTERPOINTER
#define SCI_GETCHARACTERPOINTER 2643
#endif
#ifndef SCI_SETSEL
#define SCI_SETSEL 2160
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

#ifndef _
#define _(s) gettext(s)
#endif

static GeanyPlugin *geany_plugin = NULL;

/* Should be defined by build system, this is just a fallback */
#ifndef MARKDOWN_DOC_DIR
#  define MARKDOWN_DOC_DIR "/usr/local/share/doc/geany-markdown"
#endif
#ifndef MARKDOWN_HELP_FILE
#  define MARKDOWN_HELP_FILE MARKDOWN_DOC_DIR "/html/help.html"
#endif

#define MARKDOWN_PREVIEW_LABEL _("Markdown Preview")

/* Global data */
static MarkdownViewer *g_viewer = NULL;
static GtkWidget *g_scrolled_win = NULL;
static GtkWidget *g_export_html = NULL;
static GtkWidget *g_refresh_menu = NULL;
static GtkWidget *g_toggle_pos_menu = NULL;
static guint g_scroll_sync_idle = 0;

/* Forward declarations */
static void update_markdown_viewer(MarkdownViewer *viewer);
static gboolean on_editor_notify(GObject *obj, GeanyEditor *editor, SCNotification *notif, MarkdownViewer *viewer);
static void on_document_signal(GObject *obj, GeanyDocument *doc, MarkdownViewer *viewer);
static void on_document_save(GObject *obj, GeanyDocument *doc, MarkdownViewer *viewer);
static void on_document_filetype_set(GObject *obj, GeanyDocument *doc, GeanyFiletype *ft_old, MarkdownViewer *viewer);
static void on_view_pos_notify(GObject *obj, GParamSpec *pspec, MarkdownViewer *viewer);
static void on_export_as_html_activate(GtkMenuItem *item, MarkdownViewer *viewer);
static void on_refresh_menu_activate(GtkMenuItem *item, gpointer data);
static void on_toggle_pos_menu_activate(GtkMenuItem *item, gpointer data);
static gboolean on_viewer_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data);
static void schedule_scroll_sync(MarkdownViewer *viewer);
static void do_refresh_now(MarkdownViewer *viewer);
static gboolean handle_editor_join_lines(void);
static void do_toggle_pos(MarkdownViewer *viewer);
static gboolean on_kb_shortcut(guint keyid);

/* Geany plugin keybinding IDs (user-configurable in Edit -> Preferences -> Keybindings). */
enum
{
  KB_PREVIEW_COPY = 0,
  KB_PREVIEW_SELECT_ALL,
  KB_PREVIEW_ZOOM_IN,
  KB_PREVIEW_ZOOM_OUT,
  KB_PREVIEW_ZOOM_RESET,
  KB_PREVIEW_SEARCH,
  KB_PREVIEW_MENU_REFRESH,
  KB_PREVIEW_MENU_TOGGLE_POS,
  KB_EDITOR_JOIN_LINES,
  KB_PREVIEW_COUNT
};
#if GTK_CHECK_VERSION(3, 24, 0)
static gboolean on_viewer_key_pressed_ctrl(GtkEventControllerKey *controller,
  guint keyval, guint keycode, GdkModifierType state, gpointer data);
#endif


static GeanyKeyGroup *g_kb_group = NULL;

static void on_kb_key(guint key_id)
{
  on_kb_shortcut(key_id);
}

static void keybindings_register_plugin(GeanyPlugin *plugin, guint id, guint key,
  GdkModifierType mods, gboolean (*cb)(guint), const gchar *name, const gchar *label)
{
  (void) cb;
  if (g_kb_group == NULL)
    g_kb_group = plugin_set_key_group(plugin, "markdown_preview", KB_PREVIEW_COUNT, on_kb_shortcut);
  keybindings_set_item(g_kb_group, id, on_kb_key, key, mods, name, label, NULL);
}

/* Plugin entry point on activation. */

static gboolean md_plugin_init(GeanyPlugin *plugin, gpointer data)
{
  gint page_num;
  gchar *conf_fn;
  MarkdownConfig *conf;
  MarkdownConfigViewPos view_pos;
  GtkWidget *viewer;
  GtkNotebook *nb;

  (void) data;
  geany_plugin = plugin;

  /* Setup the config object which is needed by the view. */
  conf_fn = g_build_filename(geany_plugin->geany_data->app->configdir,
    "plugins", "markdown", "markdown.conf", NULL);
  conf = markdown_config_new(conf_fn);
  g_free(conf_fn);

  viewer = markdown_viewer_new(conf);

  /* Bind key handling directly on the WebKitWebView itself (never on an outer container,
   * never on Geany's main window) so editor Ctrl+C / Ctrl+A are never affected. */
  g_signal_connect(viewer, "key-press-event", G_CALLBACK(on_viewer_key_press), NULL);
#if GTK_CHECK_VERSION(3, 24, 0)
  {
    /* GtkEventControllerKey (event-controller) on the webview also receives keys when focus
     * is on an internal child widget of WebKitGTK 4.1; widget holds its own reference. */
    GtkEventController *key_ctrl = gtk_event_controller_key_new(viewer);
    g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_viewer_key_pressed_ctrl), viewer);
    g_object_unref(key_ctrl);
  }
#endif

  /* store as global for plugin_cleanup() */
  g_viewer = MARKDOWN_VIEWER(viewer);

  /* Register preview shortcuts as Geany plugin keybindings using Ctrl+Shift combos.
   * Geany routes these before its main-window plain-Ctrl accelerators, and users can
   * rebind them in Geany's Keybindings preferences. Editor Ctrl+C/A etc. are untouched. */
  /* Ctrl+Shift+Alt family avoids Geany 2.0 factory conflicts (Ctrl+Shift+C comment toggle,
   * Ctrl+Shift+F find-in-files, Ctrl+Shift+D duplicate, etc.). User-rebindable in Keybindings. */
  keybindings_register_plugin(plugin, KB_PREVIEW_COPY, GDK_KEY_c,
    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
    "markdown_preview_copy", _("Markdown Preview: Copy selection"));
  keybindings_register_plugin(plugin, KB_PREVIEW_SELECT_ALL, GDK_KEY_a,
    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
    "markdown_preview_select_all", _("Markdown Preview: Select all"));
  keybindings_register_plugin(plugin, KB_PREVIEW_ZOOM_IN, GDK_KEY_plus,
    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
    "markdown_preview_zoom_in", _("Markdown Preview: Zoom in"));
  keybindings_register_plugin(plugin, KB_PREVIEW_ZOOM_OUT, GDK_KEY_minus,
    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
    "markdown_preview_zoom_out", _("Markdown Preview: Zoom out"));
  keybindings_register_plugin(plugin, KB_PREVIEW_ZOOM_RESET, GDK_KEY_0,
    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
    "markdown_preview_zoom_reset", _("Markdown Preview: Reset zoom to 1:1"));
  keybindings_register_plugin(plugin, KB_PREVIEW_SEARCH, GDK_KEY_f,
    GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK, on_kb_shortcut,
    "markdown_preview_search", _("Markdown Preview: Search preview"));
  /* Editor Join Lines: default Ctrl+J (matches Geany Join Lines; non-Markdown returns FALSE). */
  keybindings_register_plugin(plugin, KB_EDITOR_JOIN_LINES, GDK_KEY_j,
    GDK_CONTROL_MASK, on_kb_shortcut,
    "markdown_editor_join_lines", _("Markdown Preview: Join Lines"));
  /* Menu commands are bindable in Geany Keybindings too (unbound by default). */
  keybindings_register_plugin(plugin, KB_PREVIEW_MENU_REFRESH, 0,
    0, on_kb_shortcut,
    "markdown_preview_menu_refresh", _("Markdown Preview: Refresh preview"));
  keybindings_register_plugin(plugin, KB_PREVIEW_MENU_TOGGLE_POS, 0,
    0, on_kb_shortcut,
    "markdown_preview_menu_toggle_pos", _("Markdown Preview: Toggle position"));
  view_pos = markdown_config_get_view_pos(conf);

  g_scrolled_win = gtk_scrolled_window_new(NULL, NULL);
  gtk_container_add(GTK_CONTAINER(g_scrolled_win), viewer);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(g_scrolled_win),
    GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);

  if (view_pos == MARKDOWN_CONFIG_VIEW_POS_MSGWIN) {
    nb = GTK_NOTEBOOK(geany_plugin->geany_data->main_widgets->message_window_notebook);
    page_num = gtk_notebook_append_page(nb,
      g_scrolled_win, gtk_label_new(MARKDOWN_PREVIEW_LABEL));
  } else {
    nb = GTK_NOTEBOOK(geany_plugin->geany_data->main_widgets->sidebar_notebook);
    page_num = gtk_notebook_append_page(nb,
      g_scrolled_win, gtk_label_new(MARKDOWN_PREVIEW_LABEL));
  }

  gtk_widget_show_all(g_scrolled_win);
  gtk_notebook_set_current_page(nb, page_num);

  g_signal_connect_object(conf, "notify::view-pos",
    G_CALLBACK(on_view_pos_notify), viewer, 0);

  g_export_html = gtk_menu_item_new_with_label(_("Export Markdown as HTML..."));
  gtk_menu_shell_append(GTK_MENU_SHELL(geany_plugin->geany_data->main_widgets->tools_menu), g_export_html);
  g_signal_connect(g_export_html, "activate", G_CALLBACK(on_export_as_html_activate), viewer);
  gtk_widget_show(g_export_html);

  g_refresh_menu = gtk_menu_item_new_with_label(_("Refresh Markdown Preview"));
  gtk_menu_shell_append(GTK_MENU_SHELL(geany_plugin->geany_data->main_widgets->tools_menu), g_refresh_menu);
  g_signal_connect(g_refresh_menu, "activate", G_CALLBACK(on_refresh_menu_activate), viewer);
  gtk_widget_show(g_refresh_menu);

  g_toggle_pos_menu = gtk_menu_item_new_with_label(_("Toggle Preview Position (Sidebar / Message Window)"));
  gtk_menu_shell_append(GTK_MENU_SHELL(geany_plugin->geany_data->main_widgets->tools_menu), g_toggle_pos_menu);
  g_signal_connect(g_toggle_pos_menu, "activate", G_CALLBACK(on_toggle_pos_menu_activate), viewer);
  gtk_widget_show(g_toggle_pos_menu);

#define MD_PSC(sig, cb) \
  plugin_signal_connect(geany_plugin, NULL, (sig), TRUE, G_CALLBACK(cb), viewer)
  /* Geany takes care of disconnecting these for us when the plugin is unloaded.
   * Only connect real Geany core signals that exist in Geany 2.0. */
  MD_PSC("editor-notify", on_editor_notify);
  MD_PSC("document-activate", on_document_signal);
  MD_PSC("document-filetype-set", on_document_filetype_set);
  MD_PSC("document-new", on_document_signal);
  MD_PSC("document-open", on_document_signal);
  MD_PSC("document-reload", on_document_signal);
  MD_PSC("document-save", on_document_save);
#undef MD_PSC

  update_markdown_viewer(MARKDOWN_VIEWER(viewer));
  g_object_unref(conf); /* The viewer holds its own reference. */

  return TRUE;
}

/* Cleanup resources on plugin unload. */
static void md_plugin_cleanup(GeanyPlugin *plugin, gpointer data)
{
  (void) plugin;
  (void) data;
  /* Geany disconnects plugin_signal_connect handlers itself on unload;
   * never manually disconnect unowned or zero signal handler ids here. */
  if (g_scroll_sync_idle > 0) {
    g_source_remove(g_scroll_sync_idle);
    g_scroll_sync_idle = 0;
  }
  if (g_export_html != NULL) {
    gtk_widget_destroy(g_export_html);
    g_export_html = NULL;
  }
  if (g_refresh_menu != NULL) {
    gtk_widget_destroy(g_refresh_menu);
    g_refresh_menu = NULL;
  }
  if (g_toggle_pos_menu != NULL) {
    gtk_widget_destroy(g_toggle_pos_menu);
    g_toggle_pos_menu = NULL;
  }
  if (g_scrolled_win != NULL) {
    gtk_widget_destroy(g_scrolled_win);
    g_scrolled_win = NULL;
  }
  g_viewer = NULL;

  geany_plugin = NULL;
}

/* Called to show the preferences GUI. */
static GtkWidget *md_plugin_configure(GeanyPlugin *plugin, GtkDialog *dialog, gpointer data)
{
  MarkdownConfig *conf = NULL;
  (void) plugin;
  (void) data;
  g_return_val_if_fail(g_viewer != NULL, NULL);
  g_object_get(g_viewer, "config", &conf, NULL);
  if (!conf)
    return NULL;
  return markdown_config_gui(conf, dialog);
}

/* Called to show the plugin's help */
static void md_plugin_help(GeanyPlugin *plugin, gpointer data)
{
  (void) plugin;
  (void) data;
#ifdef G_OS_WIN32
  gchar *prefix = g_win32_get_package_installation_directory_of_module(NULL);
#else
  gchar *prefix = NULL;
#endif
  gchar *uri = g_strconcat("file://", prefix ? prefix : "", MARKDOWN_HELP_FILE, NULL);

  utils_open_browser(uri);

  g_free(uri);
  g_free(prefix);
}

/* Sync the viewer text with the current editor buffer. markdown_viewer_set_markdown()
 * deduplicates unchanged text and coalesces idle updates (preserving edit debounce). */
static void
update_markdown_viewer(MarkdownViewer *viewer)
{
  GeanyDocument *doc = document_get_current();

  if (DOC_VALID(doc) && doc->file_type != NULL &&
      g_strcmp0(doc->file_type->name, "Markdown") == 0 &&
      doc->editor != NULL && doc->editor->sci != NULL) {
    gchar *text;
    text = (gchar*) scintilla_send_message(doc->editor->sci, SCI_GETCHARACTERPOINTER, 0, 0);
    markdown_viewer_set_markdown(viewer, text ? text : "",
      doc->encoding ? doc->encoding : "UTF-8");
    if (g_export_html != NULL)
      gtk_widget_set_sensitive(g_export_html, TRUE);
  } else {
    markdown_viewer_set_markdown(viewer,
      _("The current document does not have a Markdown filetype."), "UTF-8");
    if (g_export_html != NULL)
      gtk_widget_set_sensitive(g_export_html, FALSE);
  }
}

/* Return TRUE if event is a buffer modification that inserts or deletes
 * text and which caused a text changed length greater than 0. */
#define IS_MOD_NOTIF(nt) (nt->nmhdr.code == SCN_MODIFIED && \
                          nt->length > 0 && ( \
                          (nt->modificationType & SC_MOD_INSERTTEXT) || \
                          (nt->modificationType & SC_MOD_DELETETEXT)))

/* Preview key handler attached to the WebView itself (P10: no outer container / focus check). */
static gboolean on_viewer_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
  (void) data;
  if (!MARKDOWN_IS_VIEWER(widget))
    return FALSE;
  return markdown_viewer_key_press(MARKDOWN_VIEWER(widget), event);
}

static gboolean is_markdown_for_join(const GeanyDocument *doc)
{
  if (!DOC_VALID(doc))
    return FALSE;
  const char *fn = doc->real_path ? doc->real_path : doc->file_name;
  if (fn && fn[0]) {
    const char *dot = strrchr(fn, '.');
    if (dot && (g_ascii_strcasecmp(dot, ".md") == 0 || g_ascii_strcasecmp(dot, ".markdown") == 0))
      return TRUE;
    /* Extension present but not .md/.markdown: only accept when filetype is Markdown and doc unnamed? Keep strict to extension + Markdown type */
    if (doc->file_type && g_strcmp0(doc->file_type->name, "Markdown") == 0 && dot == NULL)
      return TRUE;
    return FALSE;
  }
  return (doc->file_type && g_strcmp0(doc->file_type->name, "Markdown") == 0);
}

static gboolean handle_editor_join_lines(void)
{
  GeanyDocument *doc = document_get_current();
  if (!is_markdown_for_join(doc) || !doc->editor || !doc->editor->sci)
    return FALSE; /* Not Markdown: return FALSE so Geany's default Ctrl+J still runs, untouched */

  ScintillaObject *sci = doc->editor->sci;
  const char *src = (const char *) scintilla_send_message(sci, SCI_GETCHARACTERPOINTER, 0, 0);
  if (!src)
    return FALSE;

  long sel_start = (long) scintilla_send_message(sci, SCI_GETSELECTIONSTART, 0, 0);
  long sel_end = (long) scintilla_send_message(sci, SCI_GETSELECTIONEND, 0, 0);
  gint first_line = 0, last_line = 0;
  gint line_count = (gint) scintilla_send_message(sci, SCI_GETLINECOUNT, 0, 0);
  if (line_count <= 0)
    return TRUE;

  if (sel_start == sel_end) {
    first_line = (gint) scintilla_send_message(sci, SCI_LINEFROMPOSITION, (unsigned long)sel_start, 0);
    if (first_line < 0 || first_line >= line_count - 1)
      return TRUE; /* Last line: nothing to join, leave editor unchanged */
    last_line = first_line + 1;
  } else {
    long lo = sel_start < sel_end ? sel_start : sel_end;
    long hi = sel_start < sel_end ? sel_end : sel_start;
    long last_probe = hi > lo ? hi - 1 : hi;
    first_line = (gint) scintilla_send_message(sci, SCI_LINEFROMPOSITION, (unsigned long)lo, 0);
    last_line = (gint) scintilla_send_message(sci, SCI_LINEFROMPOSITION, (unsigned long)last_probe, 0);
  }

  if (first_line < 0 || last_line < first_line || last_line >= line_count)
    return TRUE;

  long start_pos = (long) scintilla_send_message(sci, SCI_POSITIONFROMLINE, (unsigned long)first_line, 0);
  long end_pos = (long) scintilla_send_message(sci, SCI_GETLINEENDPOSITION, (unsigned long)last_line, 0);
  if (start_pos < 0 || end_pos < start_pos || (size_t)end_pos > strlen(src))
    return TRUE;

  size_t region_len = (size_t)(end_pos - start_pos);
  size_t joined_len = 0;
  char *joined = md_join_lines_text(src + start_pos, region_len, &joined_len);
  if (!joined)
    return TRUE;

  scintilla_send_message(sci, SCI_BEGINUNDOACTION, 0, 0);
  scintilla_send_message(sci, SCI_SETTARGETSTART, (unsigned long)start_pos, 0);
  scintilla_send_message(sci, SCI_SETTARGETEND, (unsigned long)end_pos, 0);
  scintilla_send_message(sci, SCI_REPLACETARGET, (long)joined_len, (long)joined);
  scintilla_send_message(sci, SCI_ENDUNDOACTION, 0, 0);
  scintilla_send_message(sci, SCI_SETSEL, (unsigned long)(start_pos + (long)joined_len),
                         (long)(start_pos + (long)joined_len));

  const char *updated = (const char *) scintilla_send_message(sci, SCI_GETCHARACTERPOINTER, 0, 0);
  if (updated && g_viewer)
    markdown_viewer_set_markdown(g_viewer, updated, doc->encoding ? doc->encoding : "UTF-8");

  free(joined);
  return TRUE;
}

/* Geany plugin keybinding callback (GeanyKeyCallback): invoked when user presses
 * the bound combination anywhere, without relying on focus-based discrimination. */
static gboolean on_kb_shortcut(guint keyid)
{
  MarkdownViewer *viewer = g_viewer;
  if (!MARKDOWN_IS_VIEWER(viewer))
    return FALSE;

  switch (keyid) {
    case KB_PREVIEW_COPY:
      markdown_viewer_do_copy(viewer);
      return TRUE;
    case KB_PREVIEW_SELECT_ALL:
      markdown_viewer_do_select_all(viewer);
      return TRUE;
    case KB_PREVIEW_ZOOM_IN:
      markdown_viewer_do_zoom_in(viewer);
      return TRUE;
    case KB_PREVIEW_ZOOM_OUT:
      markdown_viewer_do_zoom_out(viewer);
      return TRUE;
    case KB_PREVIEW_ZOOM_RESET:
      markdown_viewer_do_zoom_reset(viewer);
      return TRUE;
    case KB_PREVIEW_SEARCH:
      markdown_viewer_open_search(viewer);
      return TRUE;
    case KB_PREVIEW_MENU_REFRESH:
      do_refresh_now(viewer);
      return TRUE;
    case KB_PREVIEW_MENU_TOGGLE_POS:
      do_toggle_pos(viewer);
      return TRUE;
    case KB_EDITOR_JOIN_LINES:
      return handle_editor_join_lines();
    default:
      return FALSE;
  }
}

#if GTK_CHECK_VERSION(3, 24, 0)
static gboolean on_viewer_key_pressed_ctrl(GtkEventControllerKey *controller,
  guint keyval, guint keycode, GdkModifierType state, gpointer data)
{
  (void) controller;
  (void) keycode;
  return markdown_viewer_handle_key(MARKDOWN_VIEWER(data), keyval, (guint) state);
}
#endif

/* Queue update of the markdown preview on editor text change. */
static gboolean on_editor_notify(GObject *obj, GeanyEditor *editor,
  SCNotification *notif, MarkdownViewer *viewer)
{
  (void) obj;
  (void) editor;
  if (notif == NULL)
    return FALSE;
  if (IS_MOD_NOTIF(notif)) {
    update_markdown_viewer(viewer);
  } else if (notif->nmhdr.code == SCN_UPDATEUI) {
    /* Scroll or cursor movement: proportionally sync preview scroll position. */
    schedule_scroll_sync(viewer);
  }
  return FALSE; /* Allow others to handle this event too */
}

/* Sync preview scroll position in a throttled idle callback. */
static gboolean
scroll_sync_idle_cb(gpointer data)
{
  MarkdownViewer *viewer = MARKDOWN_VIEWER(data);
  MarkdownConfig *conf = NULL;
  GeanyDocument *doc;
  ScintillaObject *sci;
  gint first_vis, first_line, line_count;
  gdouble ratio = 0.0;

  g_scroll_sync_idle = 0;
  if (!MARKDOWN_IS_VIEWER(viewer))
    return G_SOURCE_REMOVE;
  if (!gtk_widget_get_visible(GTK_WIDGET(viewer)))
    return G_SOURCE_REMOVE;

  g_object_get(viewer, "config", &conf, NULL);
  if (conf != NULL && markdown_config_get_bool(conf, "scroll_sync", TRUE)) {
    doc = document_get_current();
    if (DOC_VALID(doc) && doc->file_type != NULL &&
        g_strcmp0(doc->file_type->name, "Markdown") == 0 &&
        doc->editor != NULL && doc->editor->sci != NULL) {
      sci = doc->editor->sci;
      first_vis = (gint) scintilla_send_message(sci, SCI_GETFIRSTVISIBLELINE, 0, 0);
      first_line = first_vis;
#ifdef SCI_DOCLINEFROMVISIBLE
      first_line = (gint) scintilla_send_message(sci, SCI_DOCLINEFROMVISIBLE, first_vis, 0);
#endif
      line_count = (gint) scintilla_send_message(sci, SCI_GETLINECOUNT, 0, 0);
      if (line_count > 1)
        ratio = (gdouble) first_line / (gdouble) (line_count - 1);
      if (!(ratio >= 0.0))
        ratio = 0.0;
      else if (ratio > 1.0)
        ratio = 1.0;
      markdown_viewer_sync_scroll(viewer, ratio);
    }
  }
  if (conf != NULL)
    g_object_unref(conf);
  /* Also sync auto theme if editor color scheme changed (throttled idle, only reloads on change). */
  markdown_viewer_check_auto_theme(viewer);
  return G_SOURCE_REMOVE;
}

static void
schedule_scroll_sync(MarkdownViewer *viewer)
{
  if (viewer != NULL && g_scroll_sync_idle == 0) {
    g_scroll_sync_idle = g_idle_add(scroll_sync_idle_cb, viewer);
  }
}

/* Save files immediately refreshes the preview without waiting for edit debounce. */
static void on_document_save(GObject *obj, GeanyDocument *doc, MarkdownViewer *viewer)
{
  GeanyDocument *cur;
  (void) obj;
  if (!DOC_VALID(doc) || !MARKDOWN_IS_VIEWER(viewer))
    return;
  cur = document_get_current();
  if (DOC_VALID(cur) && doc != cur)
    return;
  update_markdown_viewer(viewer);
  markdown_viewer_update_now(viewer);
}

/* Queue update of the markdown preview on document signals (new, open,
 * activate, etc.) */
static void on_document_signal(GObject *obj, GeanyDocument *doc, MarkdownViewer *viewer)
{
  (void) obj;
  (void) doc;
  update_markdown_viewer(viewer);
  schedule_scroll_sync(viewer);
  /* auto theme follows the active editor document's colors on switch */
  markdown_viewer_check_auto_theme(viewer);
}

/* Queue update of the markdown preview when a document's filetype is set */
static void on_document_filetype_set(GObject *obj, GeanyDocument *doc, GeanyFiletype *ft_old,
  MarkdownViewer *viewer)
{
  (void) obj;
  (void) doc;
  (void) ft_old;
  update_markdown_viewer(viewer);
}

/* Move the MarkdownViewer to the correct notebook when the view position
 * is changed. */
static void
on_view_pos_notify(GObject *obj, GParamSpec *pspec, MarkdownViewer *viewer)
{
  gint page_num;
  GtkNotebook *newnb;
  GtkNotebook *snb = GTK_NOTEBOOK(geany_plugin->geany_data->main_widgets->sidebar_notebook);
  GtkNotebook *mnb = GTK_NOTEBOOK(geany_plugin->geany_data->main_widgets->message_window_notebook);
  MarkdownConfigViewPos view_pos;

  (void) pspec;
  if (!geany_plugin || !MARKDOWN_IS_VIEWER(viewer))
    return;
  g_object_ref(g_scrolled_win); /* Prevent it from being destroyed */

  /* Remove the tab from whichever notebook its in (sidebar or msgwin) */
  page_num = gtk_notebook_page_num(snb, g_scrolled_win);
  if (page_num >= 0) {
    gtk_notebook_remove_page(snb, page_num);
  } else {
    page_num = gtk_notebook_page_num(mnb, g_scrolled_win);
    if (page_num >= 0) {
      gtk_notebook_remove_page(mnb, page_num);
    } else {
      g_warning("Unable to relocate the Markdown preview tab: not found");
    }
  }

  /* Check the user preference to get the new notebook */
  view_pos = markdown_config_get_view_pos(MARKDOWN_CONFIG(obj));
  newnb = (view_pos == MARKDOWN_CONFIG_VIEW_POS_MSGWIN) ? mnb : snb;

  page_num = gtk_notebook_append_page(newnb, g_scrolled_win,
    gtk_label_new(MARKDOWN_PREVIEW_LABEL));

  gtk_notebook_set_current_page(newnb, page_num);

  g_object_unref(g_scrolled_win); /* The new notebook owns it now */

  update_markdown_viewer(viewer);
}

/* Default export filename `<source stem>.html` (UTF-8, for GtkFileChooser current_name). */
static gchar *default_export_name(const gchar *src_path)
{
  gchar *base = g_path_get_basename((src_path && src_path[0]) ? src_path : "untitled.md");
  gchar *dot = strrchr(base, '.');
  if (dot != NULL && dot != base)
    *dot = '\0';
  gchar *html_name = g_strconcat(base, ".html", NULL);
  gchar *utf8_name = g_filename_to_utf8(html_name, -1, NULL, NULL, NULL);

  if (!utf8_name)
    utf8_name = g_strdup(html_name);
  g_free(base);
  g_free(html_name);
  return utf8_name;
}

static void do_refresh_now(MarkdownViewer *viewer)
{
  if (!MARKDOWN_IS_VIEWER(viewer))
    return;
  update_markdown_viewer(viewer);
  markdown_viewer_update_now(viewer);
}

static void do_toggle_pos(MarkdownViewer *viewer)
{
  if (!MARKDOWN_IS_VIEWER(viewer))
    return;
  MarkdownConfig *conf = NULL;
  g_object_get(viewer, "config", &conf, NULL);
  if (!conf)
    return;
  MarkdownConfigViewPos cur = markdown_config_get_view_pos(conf);
  MarkdownConfigViewPos next = (cur == MARKDOWN_CONFIG_VIEW_POS_MSGWIN)
                               ? MARKDOWN_CONFIG_VIEW_POS_SIDEBAR
                               : MARKDOWN_CONFIG_VIEW_POS_MSGWIN;
  markdown_config_set_view_pos(conf, next); /* emits notify::view-pos, moves tab, updates keyfile */
  markdown_config_save(conf);              /* persist immediately */
  g_object_unref(conf);
}

static void on_refresh_menu_activate(GtkMenuItem *item, gpointer data)
{
  (void) item;
  do_refresh_now(MARKDOWN_VIEWER(data));
}

static void on_toggle_pos_menu_activate(GtkMenuItem *item, gpointer data)
{
  (void) item;
  do_toggle_pos(MARKDOWN_VIEWER(data));
}

static void on_export_as_html_activate(GtkMenuItem *item, MarkdownViewer *viewer)
{
  GtkWidget *dialog;
  GtkFileFilter *filter;
  gchar *fn;
  GeanyDocument *doc;
  gboolean saved = FALSE;

  (void) item;
  doc = document_get_current();
  g_return_if_fail(DOC_VALID(doc));

  /* Make sure viewer's internal buffer matches the current editor text before export. */
  update_markdown_viewer(viewer);

  dialog = gtk_file_chooser_dialog_new(_("Save HTML File As"),
    GTK_WINDOW(geany_plugin->geany_data->main_widgets->window), GTK_FILE_CHOOSER_ACTION_SAVE,
    _("_Cancel"), GTK_RESPONSE_CANCEL,
    _("_Save"), GTK_RESPONSE_ACCEPT,
    NULL);
  gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);

  {
    const gchar *src_path = (doc->real_path != NULL) ? doc->real_path : DOC_FILENAME(doc);
    gchar *dir = src_path ? g_path_get_dirname(src_path) : g_get_current_dir();
    gchar *def_name = default_export_name(src_path);
    gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), dir);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), def_name);
    g_free(dir);
    g_free(def_name);
  }

  filter = gtk_file_filter_new();
  gtk_file_filter_set_name(filter, _("HTML Files"));
  gtk_file_filter_add_mime_type(filter, "text/html");
  gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);

  filter = gtk_file_filter_new();
  gtk_file_filter_set_name(filter, _("All Files"));
  gtk_file_filter_add_pattern(filter, "*");
  gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);

  while (!saved &&
         gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
    gchar *html = markdown_viewer_get_export_html(viewer);
    GError *error = NULL;
    fn = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
    if (fn == NULL || !g_file_set_contents(fn, html ? html : "", -1, &error)) {
      dialogs_show_msgbox(GTK_MESSAGE_ERROR,
        _("Failed to export Markdown HTML to file '%s': %s"),
        fn ? fn : "", (error && error->message) ? error->message : _("unknown error"));
      if (error)
        g_error_free(error);
    } else {
      saved = TRUE;
    }
    g_free(fn);
    g_free(html);
  }

  gtk_widget_destroy(dialog);
}

/* Main plugin entry point on plugin load */
G_MODULE_EXPORT
void geany_load_module(GeanyPlugin *plugin)
{
  const gchar *locale_dir = MARKDOWN_LOCALEDIR;
  const gchar *env_locale = g_getenv("GEANY_MARKDOWN_LOCALEDIR");

  /* Setup gettext/i18n locale: bind domain to plugin locale directory; when .mo is absent
   * gettext falls back to the untranslated English msgid. */
  if (env_locale != NULL && env_locale[0] != '\0')
    locale_dir = env_locale;
  main_locale_init(locale_dir, GETTEXT_PACKAGE);
  bindtextdomain(GETTEXT_PACKAGE, locale_dir);
  bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
  textdomain(GETTEXT_PACKAGE);

  /* metadata */
  plugin->info->name = "Markdown Preview";
  plugin->info->description = _("Real-time Markdown preview");
  plugin->info->version = "0.4.4";
  plugin->info->author = "Matthew Brush <mbrush@codebrainz.ca>";

  /* entry points */
  plugin->funcs->init = md_plugin_init;
  plugin->funcs->cleanup = md_plugin_cleanup;
  plugin->funcs->configure = md_plugin_configure;
  plugin->funcs->help = md_plugin_help;

  /* Prevent segfault in plugin when it registers GTypes and gets unloaded
   * and when reloaded tries to re-register the GTypes. */
  plugin_module_make_resident(plugin);

  /* register */
  GEANY_PLUGIN_REGISTER(plugin, 224);
}
