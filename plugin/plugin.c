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
#include <libintl.h>
#include <geanyplugin.h>
#include "viewer.h"
#include "conf.h"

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
static guint g_scroll_sync_idle = 0;

/* Forward declarations */
static void update_markdown_viewer(MarkdownViewer *viewer);
static gboolean on_editor_notify(GObject *obj, GeanyEditor *editor, SCNotification *notif, MarkdownViewer *viewer);
static void on_document_signal(GObject *obj, GeanyDocument *doc, MarkdownViewer *viewer);
static void on_document_save(GObject *obj, GeanyDocument *doc, MarkdownViewer *viewer);
static void on_document_filetype_set(GObject *obj, GeanyDocument *doc, GeanyFiletype *ft_old, MarkdownViewer *viewer);
static void on_view_pos_notify(GObject *obj, GParamSpec *pspec, MarkdownViewer *viewer);
static void on_export_as_html_activate(GtkMenuItem *item, MarkdownViewer *viewer);
static gboolean on_viewer_key_press(GtkWidget *widget, GdkEventKey *event, gpointer data);
static void schedule_scroll_sync(MarkdownViewer *viewer);
#if GTK_CHECK_VERSION(3, 24, 0)
static gboolean on_viewer_key_pressed_ctrl(GtkEventControllerKey *controller,
  guint keyval, guint keycode, GdkModifierType state, gpointer data);
#endif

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
  plugin->info->name = "Markdown";
  plugin->info->description = _("Real-time Markdown preview");
  plugin->info->version = "0.4.2";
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
