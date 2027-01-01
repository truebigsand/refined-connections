/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>

#include "rc-application.h"
#include "rc-window.h"

struct _RcApplication
{
  AdwApplication parent_instance;
};

G_DEFINE_FINAL_TYPE (RcApplication, rc_application, ADW_TYPE_APPLICATION)

static void
rc_application_quit (GSimpleAction *action,
                     GVariant      *parameter,
                     gpointer       user_data)
{
  (void) action;
  (void) parameter;

  g_application_quit (G_APPLICATION (user_data));
}

static void
rc_application_startup (GApplication *application)
{
  GtkIconTheme *icon_theme;
  const char *quit_accels[] = { "<Control>q", NULL };
  g_autoptr (GSimpleAction) quit_action = NULL;

  G_APPLICATION_CLASS (rc_application_parent_class)->startup (application);

  icon_theme = gtk_icon_theme_get_for_display (gdk_display_get_default ());
  gtk_icon_theme_add_resource_path (icon_theme,
                                    "/io/github/truebigsand/RefinedConnections/icons");
  gtk_window_set_default_icon_name (APP_ID);

  quit_action = g_simple_action_new ("quit", NULL);
  g_signal_connect (quit_action, "activate",
                    G_CALLBACK (rc_application_quit), application);
  g_action_map_add_action (G_ACTION_MAP (application), G_ACTION (quit_action));
  gtk_application_set_accels_for_action (GTK_APPLICATION (application),
                                         "app.quit", quit_accels);
}

static void
rc_application_activate (GApplication *application)
{
  GtkWindow *window;

  window = gtk_application_get_active_window (GTK_APPLICATION (application));
  if (window == NULL)
    window = GTK_WINDOW (rc_window_new (GTK_APPLICATION (application)));

  gtk_window_present (window);
}

static void
rc_application_class_init (RcApplicationClass *klass)
{
  GApplicationClass *application_class = G_APPLICATION_CLASS (klass);

  application_class->startup = rc_application_startup;
  application_class->activate = rc_application_activate;
}

static void
rc_application_init (RcApplication *self)
{
  (void) self;
}

RcApplication *
rc_application_new (void)
{
  return g_object_new (RC_TYPE_APPLICATION,
                       "application-id", APP_ID,
                       "flags", G_APPLICATION_DEFAULT_FLAGS,
                       NULL);
}
