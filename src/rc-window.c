/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>

#include "rc-connect-dialog.h"
#include "rc-session-page.h"
#include "rc-window.h"

struct _RcWindow
{
  AdwApplicationWindow parent_instance;

  GtkStack *stack;
  AdwTabBar *tab_bar;
  AdwTabView *tab_view;
};

G_DEFINE_FINAL_TYPE (RcWindow, rc_window, ADW_TYPE_APPLICATION_WINDOW)

static void
rc_window_session_page_close_requested (GtkWidget *page_widget,
                                        gpointer   user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  int n_pages = adw_tab_view_get_n_pages (self->tab_view);

  for (int i = 0; i < n_pages; i++)
    {
      AdwTabPage *tab_page = adw_tab_view_get_nth_page (self->tab_view, i);

      if (tab_page != NULL && adw_tab_page_get_child (tab_page) == page_widget)
        {
          adw_tab_view_close_page (self->tab_view, tab_page);
          return;
        }
    }
}

static void
rc_window_open_session (RcWindow           *self,
                        const RcRdpOptions *options)
{
  GtkWidget *page_widget;
  AdwTabPage *page;

  page_widget = rc_session_page_new (options);
  if (page_widget == NULL)
    return;

  page = adw_tab_view_append (self->tab_view, page_widget);
  adw_tab_page_set_title (page, rc_session_page_get_title (page_widget));
  rc_session_page_set_close_handler (page_widget,
                                     rc_window_session_page_close_requested,
                                     self, NULL);

  gtk_stack_set_visible_child_name (self->stack, "sessions");
  adw_tab_view_set_selected_page (self->tab_view, page);
}

static void
rc_window_connect_requested (RcConnectDialog *dialog,
                             gpointer         user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  RcRdpOptions options;

  rc_rdp_options_init (&options);
  options.host = g_strdup (rc_connect_dialog_get_host (dialog));
  g_strstrip (options.host);
  options.port = rc_connect_dialog_get_port (dialog);
  options.username = g_strdup (rc_connect_dialog_get_username (dialog));
  options.password = g_strdup (rc_connect_dialog_get_password (dialog));
  options.domain = g_strdup (rc_connect_dialog_get_domain (dialog));

  rc_window_open_session (self, &options);

  rc_rdp_options_clear (&options);
  adw_dialog_close (ADW_DIALOG (dialog));
}

static void
rc_window_show_connect_dialog (RcWindow *self)
{
  RcConnectDialog *dialog;

  dialog = rc_connect_dialog_new ();
  g_signal_connect (dialog, "connect-requested",
                    G_CALLBACK (rc_window_connect_requested), self);
  adw_dialog_present (ADW_DIALOG (dialog), GTK_WIDGET (self));
}

static void
rc_window_new_connection_action (GtkWidget  *widget,
                                 const char *action_name,
                                 GVariant   *parameter)
{
  (void) action_name;
  (void) parameter;

  rc_window_show_connect_dialog (RC_WINDOW (widget));
}

static gboolean
rc_window_close_page (AdwTabView *tab_view,
                      AdwTabPage *page,
                      gpointer    user_data)
{
  GtkWidget *child;

  (void) tab_view;
  (void) user_data;

  child = adw_tab_page_get_child (page);
  if (child != NULL)
    rc_session_page_close (child);

  return GDK_EVENT_PROPAGATE;
}

static void
rc_window_page_detached (AdwTabView *tab_view,
                         AdwTabPage *page,
                         gpointer    user_data)
{
  RcWindow *self = RC_WINDOW (user_data);

  (void) page;

  if (adw_tab_view_get_n_pages (tab_view) == 0)
    gtk_stack_set_visible_child_name (self->stack, "empty");
}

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

  gtk_widget_class_bind_template_child (widget_class, RcWindow, stack);
  gtk_widget_class_bind_template_child (widget_class, RcWindow, tab_bar);
  gtk_widget_class_bind_template_child (widget_class, RcWindow, tab_view);

  gtk_widget_class_install_action (widget_class, "new-connection", NULL,
                                   rc_window_new_connection_action);
}

static void
rc_window_init (RcWindow *self)
{
  g_autoptr (GSettings) settings = g_settings_new (APP_ID);

  gtk_widget_init_template (GTK_WIDGET (self));

  adw_tab_bar_set_view (self->tab_bar, self->tab_view);
  g_signal_connect (self->tab_view, "close-page",
                    G_CALLBACK (rc_window_close_page), self);
  g_signal_connect (self->tab_view, "page-detached",
                    G_CALLBACK (rc_window_page_detached), self);

  g_settings_bind (settings, "window-width", self, "default-width",
                   G_SETTINGS_BIND_DEFAULT);
  g_settings_bind (settings, "window-height", self, "default-height",
                   G_SETTINGS_BIND_DEFAULT);
  g_signal_connect_object (self, "close-request",
                           G_CALLBACK (rc_window_close_request), settings, 0);

  gtk_stack_set_visible_child_name (self->stack, "empty");
}

RcWindow *
rc_window_new (GtkApplication *application)
{
  return g_object_new (RC_TYPE_WINDOW,
                       "application", application,
                       NULL);
}
