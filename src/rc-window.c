/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>

#include "rc-window.h"

struct _RcWindow
{
  AdwApplicationWindow parent_instance;
};

G_DEFINE_FINAL_TYPE (RcWindow, rc_window, ADW_TYPE_APPLICATION_WINDOW)

static gboolean
rc_window_close_request (GtkWindow *window,
                         gpointer   user_data)
{
  GSettings *settings = G_SETTINGS (user_data);

  if (!gtk_window_is_maximized (window) &&
      !gtk_window_is_fullscreen (window))
    {
      int width = gtk_widget_get_width (GTK_WIDGET (window));
      int height = gtk_widget_get_height (GTK_WIDGET (window));

      if (width > 0 && height > 0)
        {
          g_settings_set_int (settings, "window-width", width);
          g_settings_set_int (settings, "window-height", height);
        }
    }

  return FALSE;
}

static void
rc_window_class_init (RcWindowClass *klass)
{
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  gtk_widget_class_set_template_from_resource (
    widget_class,
    "/io/github/truebigsand/RefinedConnections/ui/rc-window.ui");
}

static void
rc_window_init (RcWindow *self)
{
  g_autoptr (GSettings) settings = g_settings_new (APP_ID);

  gtk_widget_init_template (GTK_WIDGET (self));

  g_settings_bind (settings, "window-width", self, "default-width",
                   G_SETTINGS_BIND_DEFAULT);
  g_settings_bind (settings, "window-height", self, "default-height",
                   G_SETTINGS_BIND_DEFAULT);
  g_signal_connect_object (self, "close-request",
                           G_CALLBACK (rc_window_close_request), settings, 0);
}

RcWindow *
rc_window_new (GtkApplication *application)
{
  return g_object_new (RC_TYPE_WINDOW,
                       "application", application,
                       NULL);
}
