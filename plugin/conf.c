/*
 * conf.c - Part of the Geany Markdown plugin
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
#include <gtk/gtk.h>
#include <geanyplugin.h>
#include "conf.h"
#include "markdown-gtk-compat.h"
#include "markdown_render.h"

#ifndef _
#define _(s) gettext(s)
#endif

#define FONT_NAME_MAX  256
#define COLOR_CODE_MAX 8
#define DEFAULT_CONF \
  "[general]\n" \
  "template=\n" \
  "\n" \
  "[view]\n" \
  "position=0\n" \
  "font_name=Serif\n" \
  "code_font_name=Mono\n" \
  "font_point_size=12\n" \
  "code_font_point_size=12\n" \
  "bg_color=#fff\n" \
  "fg_color=#000\n" \
  "\n" \
  "[render]\n" \
  "theme=auto\n" \
  "gfm=true\n" \
  "allow_html=false\n" \
  "scroll_sync=true\n" \
  "toc=true\n" \
  "toc_depth=2\n" \
  "zoom=1.0\n" \
  "custom_css=\n" \
  "scroll_sync_back=true\n"

enum
{
  PROP_0 = 0,
  PROP_TEMPLATE_FILE,
  PROP_FONT_NAME,
  PROP_CODE_FONT_NAME,
  PROP_FONT_POINT_SIZE,
  PROP_CODE_FONT_POINT_SIZE,
  PROP_BG_COLOR,
  PROP_FG_COLOR,
  PROP_VIEW_POS,
  PROP_THEME,
  PROP_GFM,
  PROP_ALLOW_HTML,
  PROP_SCROLL_SYNC,
  PROP_TOC,
  PROP_TOC_DEPTH,
  PROP_ZOOM,
  PROP_CUSTOM_CSS,
  PROP_SCROLL_BACK,
  PROP_LAST
};

static GParamSpec *md_props[PROP_LAST] = { NULL };

struct _MarkdownConfigPrivate
{
  gchar *filename;
  GKeyFile *kf;
  guint handle;
  gulong dlg_handle;
  gboolean initialized;
  gchar *tmpl_text;
  gsize tmpl_text_len;
  struct {
    GtkWidget *table;
    GtkWidget *pos_sb_radio;
    GtkWidget *pos_mw_radio;
    GtkWidget *font_button;
    GtkWidget *code_font_button;
    GtkWidget *bg_color_button;
    GtkWidget *fg_color_button;
    GtkWidget *tmpl_file_button;
    GtkWidget *theme_combo;
    GtkWidget *gfm_check;
    GtkWidget *allow_html_check;
    GtkWidget *scroll_sync_check;
    GtkWidget *toc_check;
    GtkWidget *toc_depth_spin;
    GtkWidget *zoom_spin;
    GtkWidget *custom_css_button;
    GtkWidget *scroll_back_check;
  } widgets;
};

static void markdown_config_finalize(GObject *object);
static void schedule_config_save(MarkdownConfig *conf);

G_DEFINE_TYPE_WITH_PRIVATE(MarkdownConfig, markdown_config, G_TYPE_OBJECT)

static gboolean on_idle_timeout(MarkdownConfig *conf)
{
  markdown_config_save(conf);
  conf->priv->handle = 0;
  return G_SOURCE_REMOVE;
}

static void
schedule_config_save(MarkdownConfig *conf)
{
  if (conf->priv->initialized && conf->priv->handle == 0) {
    conf->priv->handle = g_idle_add((GSourceFunc) on_idle_timeout, conf);
  }
}

static void
init_conf_file(MarkdownConfig *conf)
{
  GError *error = NULL;
  gchar *def_tmpl, *dirn;

  dirn = g_path_get_dirname(conf->priv->filename);
  if (!g_file_test(dirn, G_FILE_TEST_IS_DIR)) {
    g_mkdir_with_parents(dirn, 0755);
  }

  if (!g_file_test(conf->priv->filename, G_FILE_TEST_EXISTS)) {
    if (!g_file_set_contents(conf->priv->filename, DEFAULT_CONF, -1, &error)) {
      g_warning("Unable to write default configuration file: %s", error->message);
      g_error_free(error); error = NULL;
    }
  }

  def_tmpl = g_build_filename(dirn, "template.html", NULL);

  if (!g_file_test(def_tmpl, G_FILE_TEST_EXISTS)) {
    if (!g_file_set_contents(def_tmpl, md_default_template(), -1, &error)) {
      g_warning("Unable to write default template file: %s", error->message);
      g_error_free(error); error = NULL;
    }
  }

  g_free(dirn);
  g_free(def_tmpl);
}

static void
markdown_config_load_template_text(MarkdownConfig *conf)
{
  GError *error = NULL;
  gchar *tmpl_file = NULL;

  g_object_get(conf, "template-file", &tmpl_file, NULL);

  g_free(conf->priv->tmpl_text);
  conf->priv->tmpl_text = NULL;
  conf->priv->tmpl_text_len = 0;

  if (tmpl_file != NULL && tmpl_file[0] != '\0' &&
      !g_file_get_contents(tmpl_file, &(conf->priv->tmpl_text),
        &(conf->priv->tmpl_text_len), &error))
  {
    if (error) {
      g_warning("Error reading template file: %s", error->message);
      g_error_free(error); error = NULL;
    }
  }

  g_free(tmpl_file);
}

static void
markdown_config_set_property(GObject *obj, guint prop_id, const GValue *value, GParamSpec *pspec)
{
  gboolean save_later = FALSE;
  MarkdownConfig *conf = MARKDOWN_CONFIG(obj);

  /* Do not write to keyfile until initial load has completed. */
  if (!conf->priv->initialized)
    return;

  switch (prop_id) {
    case PROP_TEMPLATE_FILE:
      g_key_file_set_string(conf->priv->kf, "general", "template",
        g_value_get_string(value) ? g_value_get_string(value) : "");
      save_later = TRUE;
      break;
    case PROP_FONT_NAME:
      g_key_file_set_string(conf->priv->kf, "view", "font_name",
        g_value_get_string(value) ? g_value_get_string(value) : "");
      save_later = TRUE;
      break;
    case PROP_CODE_FONT_NAME:
      g_key_file_set_string(conf->priv->kf, "view", "code_font_name",
        g_value_get_string(value) ? g_value_get_string(value) : "");
      save_later = TRUE;
      break;
    case PROP_FONT_POINT_SIZE:
      g_key_file_set_integer(conf->priv->kf, "view", "font_point_size",
        (gint) g_value_get_uint(value));
      save_later = TRUE;
      break;
    case PROP_CODE_FONT_POINT_SIZE:
      g_key_file_set_integer(conf->priv->kf, "view", "code_font_point_size",
        (gint) g_value_get_uint(value));
      save_later = TRUE;
      break;
    case PROP_BG_COLOR:
      g_key_file_set_string(conf->priv->kf, "view", "bg_color",
        g_value_get_string(value) ? g_value_get_string(value) : "");
      save_later = TRUE;
      break;
    case PROP_FG_COLOR:
      g_key_file_set_string(conf->priv->kf, "view", "fg_color",
        g_value_get_string(value) ? g_value_get_string(value) : "");
      save_later = TRUE;
      break;
    case PROP_VIEW_POS:
      g_key_file_set_integer(conf->priv->kf, "view", "position",
        (gint) g_value_get_uint(value));
      save_later = TRUE;
      break;
    case PROP_THEME:
    {
      const gchar *t = g_value_get_string(value);
      const gchar *norm = "auto";
      if (t && strcmp(t, "light") == 0)
        norm = "light";
      else if (t && strcmp(t, "dark") == 0)
        norm = "dark";
      g_key_file_set_string(conf->priv->kf, "render", "theme", norm);
      save_later = TRUE;
      break;
    }
    case PROP_GFM:
      g_key_file_set_boolean(conf->priv->kf, "render", "gfm",
        g_value_get_boolean(value) ? TRUE : FALSE);
      save_later = TRUE;
      break;
    case PROP_ALLOW_HTML:
      g_key_file_set_boolean(conf->priv->kf, "render", "allow_html",
        g_value_get_boolean(value) ? TRUE : FALSE);
      save_later = TRUE;
      break;
    case PROP_SCROLL_SYNC:
      g_key_file_set_boolean(conf->priv->kf, "render", "scroll_sync",
        g_value_get_boolean(value) ? TRUE : FALSE);
      save_later = TRUE;
      break;
    case PROP_TOC:
      g_key_file_set_boolean(conf->priv->kf, "render", "toc",
        g_value_get_boolean(value) ? TRUE : FALSE);
      save_later = TRUE;
      break;
    case PROP_TOC_DEPTH:
      g_key_file_set_integer(conf->priv->kf, "render", "toc_depth",
        (gint) g_value_get_uint(value));
      save_later = TRUE;
      break;
    case PROP_SCROLL_BACK:
      g_key_file_set_boolean(conf->priv->kf, "render", "scroll_sync_back",
        g_value_get_boolean(value) ? TRUE : FALSE);
      save_later = TRUE;
      break;
    case PROP_CUSTOM_CSS:
      g_key_file_set_string(conf->priv->kf, "render", "custom_css",
        g_value_get_string(value) ? g_value_get_string(value) : "");
      save_later = TRUE;
      break;
    case PROP_ZOOM:
    {
      gdouble z = g_value_get_double(value);
      if (!(z >= 0.5 && z <= 3.0))
        z = 1.0;
      g_key_file_set_double(conf->priv->kf, "render", "zoom", z);
      save_later = TRUE;
      break;
    }
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
      break;
  }

  if (save_later) {
    schedule_config_save(conf);
  }
}

static gchar *
markdown_config_get_string_key(MarkdownConfig *conf, const gchar *group,
  const gchar *key, const gchar *default_value)
{
  gchar *out_str;
  GError *error = NULL;

  out_str = g_key_file_get_string(conf->priv->kf, group, key, &error);
  if (!out_str) {
    if (error) {
      g_debug("Config read failed: %s", error->message);
      g_error_free(error); error = NULL;
    }
    out_str = g_strdup(default_value);
  }

  return out_str;
}

static guint
markdown_config_get_uint_key(MarkdownConfig *conf, const gchar *group,
  const gchar *key, guint default_value)
{
  guint out_uint;
  GError *error = NULL;

  out_uint = (guint) g_key_file_get_integer(conf->priv->kf, group, key, &error);
  if (error) {
    g_debug("Config read failed: %s", error->message);
    g_error_free(error); error = NULL;
    out_uint = default_value;
  }

  return out_uint;
}

static void
markdown_config_get_property(GObject *obj, guint prop_id, GValue *value, GParamSpec *pspec)
{
  MarkdownConfig *conf = MARKDOWN_CONFIG(obj);

  switch (prop_id) {
    case PROP_TEMPLATE_FILE:
    {
      gchar *tmpl_file;
      tmpl_file = markdown_config_get_string_key(conf, "general", "template", "");
      /* If empty, use default template.html file. */
      if (!tmpl_file || !tmpl_file[0]) {
        gchar *dn;
        g_free(tmpl_file);
        dn = g_path_get_dirname(conf->priv->filename);
        tmpl_file = g_build_filename(dn, "template.html", NULL);
        g_free(dn);
      }
      g_value_set_string(value, tmpl_file);
      g_free(tmpl_file);
      break;
    }
    case PROP_FONT_NAME:
    {
      gchar *font_name;
      font_name = markdown_config_get_string_key(conf, "view", "font_name", "Serif");
      g_value_set_string(value, font_name);
      g_free(font_name);
      break;
    }
    case PROP_CODE_FONT_NAME:
    {
      gchar *font_name;
      font_name = markdown_config_get_string_key(conf, "view", "code_font_name", "Monospace");
      g_value_set_string(value, font_name);
      g_free(font_name);
      break;
    }
    case PROP_FONT_POINT_SIZE:
    {
      guint font_size;
      font_size = markdown_config_get_uint_key(conf, "view", "font_point_size", 12);
      g_value_set_uint(value, font_size);
      break;
    }
    case PROP_CODE_FONT_POINT_SIZE:
    {
      guint font_size;
      font_size = markdown_config_get_uint_key(conf, "view", "code_font_point_size", 12);
      g_value_set_uint(value, font_size);
      break;
    }
    case PROP_BG_COLOR:
    {
      gchar *bg_color;
      bg_color = markdown_config_get_string_key(conf, "view", "bg_color", "#ffffff");
      g_value_set_string(value, bg_color);
      g_free(bg_color);
      break;
    }
    case PROP_FG_COLOR:
    {
      gchar *fg_color;
      fg_color = markdown_config_get_string_key(conf, "view", "fg_color", "#000000");
      g_value_set_string(value, fg_color);
      g_free(fg_color);
      break;
    }
    case PROP_VIEW_POS:
    {
      guint view_pos;
      view_pos = markdown_config_get_uint_key(conf, "view", "position", 0);
      g_value_set_uint(value, view_pos);
      break;
    }
    case PROP_THEME:
    {
      gchar *t = markdown_config_get_str(conf, "theme", "auto");
      if (g_strcmp0(t, "dark") != 0 && g_strcmp0(t, "light") != 0 && g_strcmp0(t, "auto") != 0) {
        g_free(t);
        t = g_strdup("auto");
      }
      g_value_set_string(value, t);
      g_free(t);
      break;
    }
    case PROP_GFM:
      g_value_set_boolean(value, markdown_config_get_bool(conf, "gfm", TRUE));
      break;
    case PROP_ALLOW_HTML:
      g_value_set_boolean(value, markdown_config_get_bool(conf, "allow_html", FALSE));
      break;
    case PROP_SCROLL_SYNC:
      g_value_set_boolean(value, markdown_config_get_bool(conf, "scroll_sync", TRUE));
      break;
    case PROP_TOC:
      g_value_set_boolean(value, markdown_config_get_bool(conf, "toc", TRUE));
      break;
    case PROP_TOC_DEPTH:
    {
      gint td = markdown_config_get_int(conf, "toc_depth", 2);
      if (td < 1 || td > 6)
        td = 2;
      g_value_set_uint(value, (guint) td);
      break;
    }
    case PROP_SCROLL_BACK:
      g_value_set_boolean(value, markdown_config_get_bool(conf, "scroll_sync_back", TRUE));
      break;
    case PROP_CUSTOM_CSS:
      g_value_set_string(value, markdown_config_get_str(conf, "custom_css", ""));
      break;
    case PROP_ZOOM:
    {
      gdouble z = markdown_config_get_double(conf, "zoom", 1.0);
      if (!(z >= 0.5 && z <= 3.0))
        z = 1.0;
      g_value_set_double(value, z);
      break;
    }
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
      break;
  }
}

static void
markdown_install_class_properties(GObjectClass *gclass, guint n_pspecs,
  GParamSpec **pspecs)
{
#if GLIB_CHECK_VERSION(2, 26, 0)
  g_object_class_install_properties(gclass, n_pspecs, pspecs);
#else
  guint i;
  for (i = 1; i < n_pspecs; i++)
    g_object_class_install_property(gclass, i, pspecs[i]);
#endif
}

static void
markdown_config_class_init(MarkdownConfigClass *klass)
{
  GObjectClass *g_object_class;

  g_object_class = G_OBJECT_CLASS(klass);
  g_object_class->finalize = markdown_config_finalize;
  g_object_class->set_property = markdown_config_set_property;
  g_object_class->get_property = markdown_config_get_property;

  md_props[PROP_TEMPLATE_FILE] = g_param_spec_string("template-file", "TemplateFile",
    "HTML template file for preview", "", G_PARAM_READWRITE);
  md_props[PROP_FONT_NAME] = g_param_spec_string("font-name", "FontName",
    "Font family name", "Serif", G_PARAM_READWRITE);
  md_props[PROP_CODE_FONT_NAME] = g_param_spec_string("code-font-name", "CodeFontName",
    "Font family for code blocks", "Monospace", G_PARAM_READWRITE);
  md_props[PROP_FONT_POINT_SIZE] = g_param_spec_uint("font-point-size", "FontPointSize",
    "Size in points of the font", 2, 100, 12, G_PARAM_READWRITE);
  md_props[PROP_CODE_FONT_POINT_SIZE] = g_param_spec_uint("code-font-point-size",
    "CodeFontPointSize", "Size in points of the font for code blocks", 2, 100, 12,
    G_PARAM_CONSTRUCT | G_PARAM_READWRITE);
  md_props[PROP_BG_COLOR] = g_param_spec_string("bg-color", "BackgroundColor",
    "Background colour of the page", "#ffffff", G_PARAM_READWRITE);
  md_props[PROP_FG_COLOR] = g_param_spec_string("fg-color", "ForegroundColor",
    "Foreground colour of the page", "#000000", G_PARAM_READWRITE);
  md_props[PROP_VIEW_POS] = g_param_spec_uint("view-pos", "ViewPosition",
    "Notebook where the view will be positioned", 0,
    MARKDOWN_CONFIG_VIEW_POS_MAX-1, (guint) MARKDOWN_CONFIG_VIEW_POS_SIDEBAR,
    G_PARAM_READWRITE);
  md_props[PROP_THEME] = g_param_spec_string("theme", "Theme",
    "Color theme of preview (light, dark or auto)", "auto", G_PARAM_READWRITE);
  md_props[PROP_GFM] = g_param_spec_boolean("gfm", "GFM",
    "Enable GitHub Flavored Markdown extensions", TRUE, G_PARAM_READWRITE);
  md_props[PROP_ALLOW_HTML] = g_param_spec_boolean("allow-html", "AllowHTML",
    "Allow raw HTML passthrough in Markdown", FALSE, G_PARAM_READWRITE);
  md_props[PROP_SCROLL_SYNC] = g_param_spec_boolean("scroll-sync", "ScrollSync",
    "Sync preview scroll position with editor", TRUE, G_PARAM_READWRITE);
  md_props[PROP_TOC] = g_param_spec_boolean("toc", "ShowTOC",
    "Show table of contents in preview", TRUE, G_PARAM_READWRITE);
  md_props[PROP_TOC_DEPTH] = g_param_spec_uint("toc-depth", "TOCDepth",
    "Maximum heading level in table of contents (1-6)", 1, 6, 2, G_PARAM_READWRITE);
  md_props[PROP_ZOOM] = g_param_spec_double("zoom", "Zoom",
    "Preview zoom level (0.5 to 3.0)", 0.5, 3.0, 1.0, G_PARAM_READWRITE);
  md_props[PROP_CUSTOM_CSS] = g_param_spec_string("custom-css", "CustomCSS",
    "User CSS file layered over preview and export", "", G_PARAM_READWRITE);
  md_props[PROP_SCROLL_BACK] = g_param_spec_boolean("scroll-sync-back", "PreviewScrollSync",
    "Sync editor scroll position when preview scrolls", TRUE, G_PARAM_READWRITE);

  markdown_install_class_properties(g_object_class, PROP_LAST, md_props);
}


static void
markdown_config_finalize(GObject *object)
{
  MarkdownConfig *self;

  g_return_if_fail(MARKDOWN_IS_CONFIG(object));

  self = MARKDOWN_CONFIG(object);

  if (self->priv->handle > 0) {
    g_source_remove(self->priv->handle);
    self->priv->handle = 0;
    markdown_config_save(self);
  }

  g_free(self->priv->tmpl_text);
  self->priv->tmpl_text = NULL;
  g_free(self->priv->filename);
  self->priv->filename = NULL;
  if (self->priv->kf != NULL) {
    g_key_file_free(self->priv->kf);
    self->priv->kf = NULL;
  }

  G_OBJECT_CLASS(markdown_config_parent_class)->finalize (object);
}


static void
markdown_config_init(MarkdownConfig *self)
{
  self->priv = markdown_config_get_instance_private(self);
}


MarkdownConfig *
markdown_config_new(const gchar *filename)
{
  MarkdownConfig *conf = g_object_new(MARKDOWN_TYPE_CONFIG, NULL);
  GError *error = NULL;

  g_return_val_if_fail(filename, conf);

  conf->priv->filename = g_strdup(filename);
  init_conf_file(conf);
  conf->priv->kf = g_key_file_new();
  if (!g_key_file_load_from_file(conf->priv->kf, conf->priv->filename,
    G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS, &error))
  {
    if (error) {
      g_warning("Error loading configuration file: %s", error->message);
      g_error_free(error); error = NULL;
    }
  }

  conf->priv->initialized = TRUE;

  return conf;
}

gboolean
markdown_config_save(MarkdownConfig *conf)
{
  gchar *contents;
  gsize len;
  gboolean success = FALSE;
  GError *error = NULL;

  if (!MARKDOWN_IS_CONFIG(conf) || !conf->priv->kf || !conf->priv->filename)
    return FALSE;

  contents = g_key_file_to_data(conf->priv->kf, &len, &error);

  if (!contents) {
    if (error) {
      g_warning("Error getting config data as string: %s", error->message);
      g_error_free(error); error = NULL;
    }
    return success;
  }

  success = g_file_set_contents(conf->priv->filename, contents, len, &error);
  g_free(contents);

  if (!success && error) {
    g_warning("Error writing config data to disk: %s", error->message);
    g_error_free(error); error = NULL;
  }

  return success;
}

static gchar *
color_button_get_color(GtkColorButton *color_button)
{
  MarkdownColor color;

  markdown_gtk_color_button_get_color(color_button, &color);

  return g_strdup_printf("#%02x%02x%02x", color.red, color.green, color.blue);
}

static gboolean
get_font_info(const gchar *font_desc, gchar **font_name, guint *font_size)
{
  gboolean success = FALSE;
  PangoFontDescription *pfd;

  pfd = pango_font_description_from_string(font_desc);
  if (pfd) {
    *font_name = g_strdup(pango_font_description_get_family(pfd));
    *font_size = (guint) (pango_font_description_get_size(pfd) / PANGO_SCALE);
    success = TRUE;
    pango_font_description_free(pfd);
  }

  return success;
}

static void
on_custom_css_clear(GtkWidget *btn, gpointer data)
{
  (void) btn;
  if (data != NULL)
    gtk_file_chooser_unselect_all(GTK_FILE_CHOOSER(data));
}

static void
on_dialog_response(MarkdownConfig *conf, gint response_id, GtkDialog *dialog)
{
  (void) dialog;
  if (response_id == GTK_RESPONSE_APPLY || response_id == GTK_RESPONSE_OK) {
    GtkWidget *wid = conf->priv->widgets.pos_sb_radio;
    gboolean pos_sidebar = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(wid));
    gchar *bg_color, *fg_color;
    gchar *tmpl_file = NULL, *fnt = NULL, *code_fnt = NULL;
    guint fnt_size = 0, code_fnt_size = 0;
    const gchar *font_desc;
    MarkdownConfigViewPos view_pos;
    gint theme_idx, toc_depth;
    const gchar *theme_str;
    gboolean gfm_on, allow_html_on, scroll_sync_on, toc_on;
    gdouble zoom_val;
    gboolean scroll_back_on;
    gchar *custom_css_path = NULL;

    view_pos = pos_sidebar ? MARKDOWN_CONFIG_VIEW_POS_SIDEBAR : MARKDOWN_CONFIG_VIEW_POS_MSGWIN;

    bg_color = color_button_get_color(GTK_COLOR_BUTTON(conf->priv->widgets.bg_color_button));
    fg_color = color_button_get_color(GTK_COLOR_BUTTON(conf->priv->widgets.fg_color_button));

    font_desc = gtk_font_button_get_font_name(GTK_FONT_BUTTON(conf->priv->widgets.font_button));
    if (!font_desc)
      fnt_size = 12;
    get_font_info(font_desc ? font_desc : "Serif 12", &fnt, &fnt_size);
    if (!fnt) {
      fnt = g_strdup("Serif");
      fnt_size = 12;
    }

    font_desc = gtk_font_button_get_font_name(GTK_FONT_BUTTON(conf->priv->widgets.code_font_button));
    if (!font_desc)
      code_fnt_size = 12;
    get_font_info(font_desc ? font_desc : "Monospace 12", &code_fnt, &code_fnt_size);
    if (!code_fnt) {
      code_fnt = g_strdup("Monospace");
      code_fnt_size = 12;
    }

    tmpl_file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(conf->priv->widgets.tmpl_file_button));

    theme_idx = gtk_combo_box_get_active(GTK_COMBO_BOX(conf->priv->widgets.theme_combo));
    theme_str = (theme_idx == 1) ? "dark" : (theme_idx == 2 ? "auto" : "light");
    gfm_on = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(conf->priv->widgets.gfm_check));
    allow_html_on = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(conf->priv->widgets.allow_html_check));
    scroll_sync_on = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(conf->priv->widgets.scroll_sync_check));
    toc_on = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(conf->priv->widgets.toc_check));
    toc_depth = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(conf->priv->widgets.toc_depth_spin));
    if (toc_depth < 1 || toc_depth > 6)
      toc_depth = 2;
    zoom_val = gtk_spin_button_get_value(GTK_SPIN_BUTTON(conf->priv->widgets.zoom_spin));
    custom_css_path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(conf->priv->widgets.custom_css_button));
    scroll_back_on = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(conf->priv->widgets.scroll_back_check));
    if (!(zoom_val >= 0.5 && zoom_val <= 3.0))
      zoom_val = 1.0;

    g_object_set(conf,
                 "font-name", fnt,
                 "font-point-size", fnt_size,
                 "code-font-name", code_fnt,
                 "code-font-point-size", code_fnt_size,
                 "view-pos", view_pos,
                 "bg-color", bg_color,
                 "fg-color", fg_color,
                 "template-file", tmpl_file ? tmpl_file : "",
                 "theme", theme_str,
                 "gfm", gfm_on,
                 "allow-html", allow_html_on,
                 "scroll-sync", scroll_sync_on,
                 "toc", toc_on,
                 "toc-depth", (guint) toc_depth,
                 "zoom", zoom_val,
                 "custom-css", custom_css_path ? custom_css_path : "",
                 "scroll-sync-back", scroll_back_on,
                 NULL);

    /* Persist [render] and view changes to markdown.conf immediately. */
    if (conf->priv->handle > 0) {
      g_source_remove(conf->priv->handle);
      conf->priv->handle = 0;
    }
    markdown_config_save(conf);

    g_free(fnt);
    g_free(code_fnt);
    g_free(bg_color);
    g_free(fg_color);
    g_free(tmpl_file);
    g_free(custom_css_path);
  }
}

GtkWidget *markdown_config_gui(MarkdownConfig *conf, GtkDialog *dialog)
{
  GSList *grp = NULL;
  GtkWidget *table, *label, *hbox, *wid;
  gchar *tmpl_file=NULL, *fnt=NULL, *code_fnt=NULL, *bg=NULL, *fg=NULL, *theme_s=NULL;
  guint view_pos=0, fnt_sz=0, code_fnt_sz=0, toc_depth=2;
  gboolean gfm_on=TRUE, allow_html_on=FALSE, scroll_sync_on=TRUE, toc_on=TRUE, scroll_back_on=TRUE;
  gdouble zoom_val=1.0;
  gchar *custom_css_s=NULL;

  g_object_get(conf,
               "view-pos", &view_pos,
               "font-name", &fnt,
               "code-font-name", &code_fnt,
               "font-point-size", &fnt_sz,
               "code-font-point-size", &code_fnt_sz,
               "bg-color", &bg,
               "fg-color", &fg,
               "template-file", &tmpl_file,
               "theme", &theme_s,
               "gfm", &gfm_on,
               "allow-html", &allow_html_on,
               "scroll-sync", &scroll_sync_on,
               "toc", &toc_on,
               "toc-depth", &toc_depth,
               "zoom", &zoom_val,
               "custom-css", &custom_css_s,
               "scroll-sync-back", &scroll_back_on,
               NULL);

  table = markdown_gtk_table_new(15, 2, FALSE);
  markdown_gtk_table_set_col_spacing(MARKDOWN_GTK_TABLE(table), 6);
  markdown_gtk_table_set_row_spacing(MARKDOWN_GTK_TABLE(table), 6);

  conf->priv->widgets.table = table;

  { /* POSITION OF VIEW */
    label = gtk_label_new(_("Position:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 0, 1, GTK_FILL, GTK_FILL);

    hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);

    wid = gtk_radio_button_new_with_label(grp, _("Sidebar"));
    grp = gtk_radio_button_get_group(GTK_RADIO_BUTTON(wid));
    gtk_box_pack_start(GTK_BOX(hbox), wid, FALSE, TRUE, 0);
    conf->priv->widgets.pos_sb_radio = wid;
    if (((MarkdownConfigViewPos) view_pos) == MARKDOWN_CONFIG_VIEW_POS_SIDEBAR) {
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(wid), TRUE);
    }

    wid = gtk_radio_button_new_with_label(grp, _("Message Window"));
    grp = gtk_radio_button_get_group(GTK_RADIO_BUTTON(wid));
    gtk_box_pack_start(GTK_BOX(hbox), wid, FALSE, TRUE, 0);
    conf->priv->widgets.pos_mw_radio = wid;
    if (((MarkdownConfigViewPos) view_pos) == MARKDOWN_CONFIG_VIEW_POS_MSGWIN) {
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(wid), TRUE);
    }

    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), hbox, 1, 2, 0, 1, GTK_FILL, GTK_FILL);
  }

  { /* FONT BUTTON */
    gchar *font_desc;

    label = gtk_label_new(_("Font:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 1, 2, GTK_FILL, GTK_FILL);

    font_desc = g_strdup_printf("%s %d", fnt ? fnt : "Serif", fnt_sz);
    wid = gtk_font_button_new_with_font(font_desc);
    conf->priv->widgets.font_button = wid;
    g_free(font_desc);

    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 1, 2, GTK_FILL | GTK_EXPAND, GTK_FILL);

    g_free(fnt);
  }

  { /* CODE FONT BUTTON */
    gchar *font_desc;

    label = gtk_label_new(_("Code Font:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 2, 3, GTK_FILL, GTK_FILL);

    font_desc = g_strdup_printf("%s %d", code_fnt ? code_fnt : "Monospace", code_fnt_sz);
    wid = gtk_font_button_new_with_font(font_desc);
    conf->priv->widgets.code_font_button = wid;
    g_free(font_desc);

    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 2, 3, GTK_FILL | GTK_EXPAND, GTK_FILL);

    g_free(code_fnt);
  }

  { /* BG COLOR */
    MarkdownColor bgclr;

    label = gtk_label_new(_("BG Color:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 3, 4, GTK_FILL, GTK_FILL);

    markdown_color_parse(bg, &bgclr);

    wid = markdown_gtk_color_button_new_with_color(&bgclr);
    conf->priv->widgets.bg_color_button = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 3, 4, GTK_FILL | GTK_EXPAND, GTK_FILL);

    g_free(bg);
  }

  { /* FG COLOR */
    MarkdownColor fgclr;

    label = gtk_label_new(_("FG Color:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 4, 5, GTK_FILL, GTK_FILL);

    markdown_color_parse(fg, &fgclr);

    wid = markdown_gtk_color_button_new_with_color(&fgclr);
    conf->priv->widgets.fg_color_button = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 4, 5, GTK_FILL | GTK_EXPAND, GTK_FILL);

    g_free(fg);
  }

  { /* TEMPLATE FILE */
    label = gtk_label_new(_("Template:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 5, 6, GTK_FILL, GTK_FILL);

    wid = gtk_file_chooser_button_new(_("Select Template File"),
      GTK_FILE_CHOOSER_ACTION_OPEN);
    conf->priv->widgets.tmpl_file_button = wid;
    gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(wid), g_get_home_dir());
    if (tmpl_file && tmpl_file[0]) {
      gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(wid), tmpl_file);
    }
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 5, 6, GTK_FILL | GTK_EXPAND, GTK_FILL);

    g_free(tmpl_file);
  }

  { /* THEME (light / dark) -> [render] theme */
    label = gtk_label_new(_("Theme:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 6, 7, GTK_FILL, GTK_FILL);

    wid = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(wid), _("Light"));
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(wid), _("Dark"));
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(wid), _("Follow editor"));
    gtk_combo_box_set_active(GTK_COMBO_BOX(wid),
      g_strcmp0(theme_s, "dark") == 0 ? 1 : (g_strcmp0(theme_s, "auto") == 0 ? 2 : 0));
    conf->priv->widgets.theme_combo = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 6, 7, GTK_FILL | GTK_EXPAND, GTK_FILL);

    g_free(theme_s);
  }

  { /* GFM -> [render] gfm */
    label = gtk_label_new(_("GFM:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 7, 8, GTK_FILL, GTK_FILL);

    wid = gtk_check_button_new_with_label(_("Enable GFM (tables, tasks, strikethrough, footnotes)"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(wid), gfm_on);
    conf->priv->widgets.gfm_check = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 7, 8, GTK_FILL | GTK_EXPAND, GTK_FILL);
  }

  { /* ALLOW HTML -> [render] allow_html */
    label = gtk_label_new(_("Allow HTML:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 8, 9, GTK_FILL, GTK_FILL);

    wid = gtk_check_button_new_with_label(_("Allow raw HTML passthrough"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(wid), allow_html_on);
    conf->priv->widgets.allow_html_check = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 8, 9, GTK_FILL | GTK_EXPAND, GTK_FILL);
  }

  { /* SCROLL SYNC -> [render] scroll_sync */
    label = gtk_label_new(_("Scroll Sync:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 9, 10, GTK_FILL, GTK_FILL);

    wid = gtk_check_button_new_with_label(_("Sync preview scroll position with editor"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(wid), scroll_sync_on);
    conf->priv->widgets.scroll_sync_check = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 9, 10, GTK_FILL | GTK_EXPAND, GTK_FILL);
  }

  { /* SHOW TOC -> [render] toc */
    label = gtk_label_new(_("Show TOC:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 10, 11, GTK_FILL, GTK_FILL);

    wid = gtk_check_button_new_with_label(_("Show TOC (table of contents)"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(wid), toc_on);
    conf->priv->widgets.toc_check = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 10, 11, GTK_FILL | GTK_EXPAND, GTK_FILL);
  }

  { /* TOC DEPTH -> [render] toc_depth (1-6, default 2) */
    label = gtk_label_new(_("TOC depth:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 11, 12, GTK_FILL, GTK_FILL);

    wid = gtk_spin_button_new_with_range(1.0, 6.0, 1.0);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(wid), 0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(wid), (gdouble) toc_depth);
    conf->priv->widgets.toc_depth_spin = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 11, 12, GTK_FILL | GTK_EXPAND, GTK_FILL);
  }

  { /* ZOOM -> [render] zoom (0.5-3.0, default 1.0) */
    label = gtk_label_new(_("Zoom:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 12, 13, GTK_FILL, GTK_FILL);

    wid = gtk_spin_button_new_with_range(0.5, 3.0, 0.1);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(wid), 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(wid), zoom_val);
    conf->priv->widgets.zoom_spin = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 12, 13, GTK_FILL | GTK_EXPAND, GTK_FILL);
  }

  { /* CUSTOM CSS -> [render] custom_css */
    label = gtk_label_new(_("Custom CSS:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 13, 14, GTK_FILL, GTK_FILL);

    hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    wid = gtk_file_chooser_button_new(_("Select Custom CSS File"), GTK_FILE_CHOOSER_ACTION_OPEN);
    conf->priv->widgets.custom_css_button = wid;
    if (custom_css_s && custom_css_s[0]) {
      gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(wid), custom_css_s);
    }
    gtk_box_pack_start(GTK_BOX(hbox), wid, TRUE, TRUE, 0);
    {
      GtkWidget *clr = gtk_button_new_with_label(_("Clear"));
      g_signal_connect(clr, "clicked", G_CALLBACK(on_custom_css_clear), wid);
      gtk_box_pack_start(GTK_BOX(hbox), clr, FALSE, TRUE, 0);
    }
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), hbox, 1, 2, 13, 14, GTK_FILL | GTK_EXPAND, GTK_FILL);
    g_free(custom_css_s);
  }

  { /* PREVIEW SCROLL SYNC BACK -> [render] scroll_sync_back */
    label = gtk_label_new(_("Preview Scroll Sync:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), label, 0, 1, 14, 15, GTK_FILL, GTK_FILL);

    wid = gtk_check_button_new_with_label(_("Sync editor scroll when preview scrolls"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(wid), scroll_back_on);
    conf->priv->widgets.scroll_back_check = wid;
    markdown_gtk_table_attach(MARKDOWN_GTK_TABLE(table), wid, 1, 2, 14, 15, GTK_FILL | GTK_EXPAND, GTK_FILL);
  }

  conf->priv->dlg_handle = g_signal_connect_object(dialog, "response",
    G_CALLBACK(on_dialog_response), conf, G_CONNECT_SWAPPED);

  gtk_widget_show_all(table);

  return table;
}

const gchar *
markdown_config_get_template_text(MarkdownConfig *conf)
{
  g_return_val_if_fail(conf, NULL);
  if (!conf->priv->tmpl_text) {
    markdown_config_load_template_text(conf);
  }
  if (!conf->priv->tmpl_text || !conf->priv->tmpl_text[0])
    return md_default_template();
  return (const gchar *) conf->priv->tmpl_text;
}

gchar *
markdown_config_get_dirname(MarkdownConfig *conf)
{
  g_return_val_if_fail(conf, NULL);
  return g_path_get_dirname(conf->priv->filename);
}

MarkdownConfigViewPos markdown_config_get_view_pos(MarkdownConfig *conf)
{
  guint view_pos;
  g_return_val_if_fail(MARKDOWN_IS_CONFIG(conf), MARKDOWN_CONFIG_VIEW_POS_SIDEBAR);
  g_object_get(conf, "view-pos", &view_pos, NULL);
  return (MarkdownConfigViewPos) view_pos;
}

void markdown_config_set_view_pos(MarkdownConfig *conf, MarkdownConfigViewPos view_pos)
{
  g_return_if_fail(MARKDOWN_IS_CONFIG(conf));
  g_object_set(conf, "view-pos", view_pos, NULL);
}

gboolean
markdown_config_get_bool(MarkdownConfig *conf, const gchar *key, gboolean def)
{
  GError *error = NULL;
  gboolean v;
  g_return_val_if_fail(MARKDOWN_IS_CONFIG(conf), def);
  if (!conf->priv->kf || !key)
    return def;
  v = g_key_file_get_boolean(conf->priv->kf, "render", key, &error);
  if (error) {
    g_error_free(error);
    return def;
  }
  return v;
}

gchar *
markdown_config_get_str(MarkdownConfig *conf, const gchar *key, const gchar *def)
{
  GError *error = NULL;
  gchar *v;
  g_return_val_if_fail(MARKDOWN_IS_CONFIG(conf), g_strdup(def));
  if (!conf->priv->kf || !key)
    return g_strdup(def);
  v = g_key_file_get_string(conf->priv->kf, "render", key, &error);
  if (error) {
    g_error_free(error);
    return g_strdup(def);
  }
  if (!v || !*v) {
    g_free(v);
    return g_strdup(def);
  }
  return v;
}

void
markdown_config_set_bool(MarkdownConfig *conf, const gchar *key, gboolean value)
{
  g_return_if_fail(MARKDOWN_IS_CONFIG(conf) && key != NULL);
  if (!conf->priv->kf)
    return;
  g_key_file_set_boolean(conf->priv->kf, "render", key, value ? TRUE : FALSE);
  schedule_config_save(conf);
}

void
markdown_config_set_str(MarkdownConfig *conf, const gchar *key, const gchar *value)
{
  g_return_if_fail(MARKDOWN_IS_CONFIG(conf) && key != NULL);
  if (!conf->priv->kf)
    return;
  g_key_file_set_string(conf->priv->kf, "render", key, value ? value : "");
  schedule_config_save(conf);
}

gint
markdown_config_get_int(MarkdownConfig *conf, const gchar *key, gint def)
{
  GError *error = NULL;
  gint v;
  g_return_val_if_fail(MARKDOWN_IS_CONFIG(conf), def);
  if (!conf->priv->kf || !key)
    return def;
  v = g_key_file_get_integer(conf->priv->kf, "render", key, &error);
  if (error) {
    g_error_free(error);
    return def;
  }
  return v;
}

void
markdown_config_set_int(MarkdownConfig *conf, const gchar *key, gint value)
{
  g_return_if_fail(MARKDOWN_IS_CONFIG(conf) && key != NULL);
  if (!conf->priv->kf)
    return;
  g_key_file_set_integer(conf->priv->kf, "render", key, value);
  schedule_config_save(conf);
}

gdouble
markdown_config_get_double(MarkdownConfig *conf, const gchar *key, gdouble def)
{
  GError *error = NULL;
  gdouble v;
  g_return_val_if_fail(MARKDOWN_IS_CONFIG(conf), def);
  if (!conf->priv->kf || !key)
    return def;
  v = g_key_file_get_double(conf->priv->kf, "render", key, &error);
  if (error) {
    g_error_free(error);
    return def;
  }
  return v;
}

void
markdown_config_set_double(MarkdownConfig *conf, const gchar *key, gdouble value)
{
  g_return_if_fail(MARKDOWN_IS_CONFIG(conf) && key != NULL);
  if (!conf->priv->kf)
    return;
  g_key_file_set_double(conf->priv->kf, "render", key, value);
  schedule_config_save(conf);
}
