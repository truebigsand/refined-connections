/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>

#include "rc-connect-dialog.h"
#include "rc-connection-store.h"
#include "rc-credential-store.h"
#include "rc-gnome-import.h"
#include "rc-session-page.h"
#include "rc-window.h"

struct _RcWindow
{
  AdwApplicationWindow parent_instance;

  GtkStack *stack;
  AdwHeaderBar *header_bar;
  AdwTabBar *tab_bar;
  AdwTabView *tab_view;
  GtkListBox *connection_list;
  GtkMenuButton *menu_button;

  RcConnectionStore *store;
};

G_DEFINE_FINAL_TYPE (RcWindow, rc_window, ADW_TYPE_APPLICATION_WINDOW)

void rc_window_rebuild_connection_list (RcWindow *self);

/* ------------------------------------------------------------------------- */
/* Session management                                                        */
/* ------------------------------------------------------------------------- */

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
rc_window_update_main_page (RcWindow *self)
{
  if (adw_tab_view_get_n_pages (self->tab_view) > 0)
    gtk_stack_set_visible_child_name (self->stack, "sessions");
  else if (rc_connection_store_get_count (self->store) > 0)
    gtk_stack_set_visible_child_name (self->stack, "list");
  else
    gtk_stack_set_visible_child_name (self->stack, "empty");
}

static void rc_window_update_menu (RcWindow *self);

static void
rc_window_open_session (RcWindow           *self,
                        const RcRdpOptions *options,
                        const gchar        *title,
                        const gchar        *connection_id)
{
  GtkWidget *page_widget;
  AdwTabPage *page;

  page_widget = rc_session_page_new (options, title);
  if (page_widget == NULL)
    return;
  rc_session_page_set_connection_id (page_widget, connection_id);

  page = adw_tab_view_append (self->tab_view, page_widget);
  adw_tab_page_set_title (page, rc_session_page_get_title (page_widget));
  rc_session_page_set_close_handler (page_widget,
                                     rc_window_session_page_close_requested,
                                     self, NULL);

  rc_window_update_main_page (self);
  adw_tab_view_set_selected_page (self->tab_view, page);
  rc_window_update_menu (self);
}

static void
rc_window_connect_connection (RcWindow     *self,
                              RcConnection *conn,
                              const gchar  *password_override)
{
  RcRdpOptions options;
  g_autofree gchar *password = NULL;

  rc_rdp_options_init (&options);
  options.host = g_strdup (conn->host);
  options.port = conn->port != 0 ? conn->port : 3389;
  options.username = g_strdup (conn->username);
  options.domain = g_strdup (conn->domain);
  options.audio_output = conn->audio_output;
  options.audio_input = conn->audio_input;
  options.redirect_clipboard = TRUE;
  options.use_all_monitors = conn->use_all_monitors;
  options.local_ime = g_strcmp0 (conn->input_mode, "local") == 0;
  options.drive_path = g_strdup (conn->drive_path);
  options.scale_percent = 100;
  options.width = 1920;
  options.height = 1080;
  options.display_scale_percent = conn->scale_percent;

  if (password_override != NULL && password_override[0] != '\0')
    password = g_strdup (password_override);
  else if (conn->remember_password && conn->id != NULL)
    password = rc_credential_store_lookup (conn->id);
  if (password == NULL)
    password = g_strdup ("");
  options.password = g_steal_pointer (&password);

  rc_window_open_session (self, &options, rc_connection_get_display_name (conn), conn->id);

  rc_rdp_options_clear (&options);
}

/* ------------------------------------------------------------------------- */
/* Connection list                                                           */
/* ------------------------------------------------------------------------- */

static void
rc_window_row_activated (GtkListBox    *list_box,
                         GtkListBoxRow *row,
                         gpointer       user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  RcConnection *conn;
  const gchar *id;

  (void) list_box;

  if (row == NULL)
    return;

  id = g_object_get_data (G_OBJECT (row), "rc-connection-id");
  if (id == NULL)
    return;

  conn = rc_connection_store_find (self->store, id);
  if (conn != NULL)
    rc_window_connect_connection (self, conn, NULL);
}

static void
rc_window_delete_confirmed (AdwAlertDialog *dialog,
                            const gchar    *response,
                            gpointer        user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  g_autofree gchar *id = NULL;
  g_autoptr (GError) error = NULL;

  (void) dialog;

  if (g_strcmp0 (response, "delete") != 0)
    return;

  id = g_strdup (g_object_get_data (G_OBJECT (dialog), "rc-connection-id"));
  if (id == NULL)
    return;

  if (!rc_connection_store_remove (self->store, id, &error))
    g_warning ("Failed to remove connection: %s", error->message);
  rc_credential_store_clear (id);
  rc_window_rebuild_connection_list (self);
}

static void
rc_window_delete_clicked (GtkButton *button,
                          gpointer   user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  RcConnection *conn;
  const gchar *id = g_object_get_data (G_OBJECT (button), "rc-connection-id");
  g_autofree gchar *name_esc = NULL;
  g_autofree gchar *body = NULL;
  AdwDialog *dialog;

  (void) button;

  if (id == NULL)
    return;
  conn = rc_connection_store_find (self->store, id);
  if (conn == NULL)
    return;

  name_esc = g_markup_escape_text (rc_connection_get_display_name (conn), -1);
  body = g_strdup_printf (_("<b>%s</b> will be removed from the list and its saved password will be deleted."),
                          name_esc);

  dialog = adw_alert_dialog_new (_("Delete Connection?"), body);
  adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog),
                                  "cancel", _("Cancel"),
                                  "delete", _("Delete"),
                                  NULL);
  adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "delete",
                                            ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "cancel");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "cancel");
  g_object_set_data_full (G_OBJECT (dialog), "rc-connection-id", g_strdup (id), g_free);
  g_signal_connect (dialog, "response",
                    G_CALLBACK (rc_window_delete_confirmed), self);
  adw_dialog_present (dialog, GTK_WIDGET (self));
}

static void
rc_window_edit_accepted (RcConnectDialog *dialog,
                         gpointer         user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  const gchar *id = g_object_get_data (G_OBJECT (dialog), "rc-connection-id");
  RcConnection *existing;
  g_autoptr (RcConnection) updated = NULL;
  g_autoptr (GError) error = NULL;
  const gchar *password = rc_connect_dialog_get_password (dialog);

  if (id == NULL)
    return;
  existing = rc_connection_store_find (self->store, id);
  if (existing == NULL)
    return;

  updated = rc_connection_copy (existing);
  rc_connect_dialog_fill_connection (dialog, updated);

  if (updated->remember_password)
    {
      if (password != NULL && password[0] != '\0')
        {
          if (!rc_credential_store_save (updated->id, password, &error))
            g_warning ("Failed to store password: %s", error->message);
        }
    }
  else
    {
      rc_credential_store_clear (updated->id);
    }

  if (!rc_connection_store_save (self->store, updated, &error))
    g_warning ("Failed to save connection: %s", error->message);

  rc_window_rebuild_connection_list (self);
  rc_window_update_menu (self);
  adw_dialog_close (ADW_DIALOG (dialog));
}

static void
rc_window_edit_connection (RcWindow    *self,
                           const gchar *id)
{
  RcConnection *conn;
  RcConnectDialog *dialog;

  if (id == NULL)
    return;
  conn = rc_connection_store_find (self->store, id);
  if (conn == NULL)
    return;

  dialog = rc_connect_dialog_new_for_edit (conn);
  g_object_set_data_full (G_OBJECT (dialog), "rc-connection-id", g_strdup (id), g_free);
  g_signal_connect (dialog, "accepted",
                    G_CALLBACK (rc_window_edit_accepted), self);
  adw_dialog_present (ADW_DIALOG (dialog), GTK_WIDGET (self));
}

static void
rc_window_edit_clicked (GtkButton *button,
                        gpointer   user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  const gchar *id = g_object_get_data (G_OBJECT (button), "rc-connection-id");

  rc_window_edit_connection (self, id);
}

static GtkWidget *
rc_window_row_button (const gchar *icon_name,
                      const gchar *tooltip,
                      const gchar *connection_id)
{
  GtkWidget *button = gtk_button_new_from_icon_name (icon_name);

  gtk_widget_add_css_class (button, "flat");
  gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
  gtk_widget_set_tooltip_text (button, tooltip);
  g_object_set_data_full (G_OBJECT (button), "rc-connection-id",
                          g_strdup (connection_id), g_free);

  return button;
}

static GtkWidget *
rc_window_build_row (RcWindow     *self,
                     RcConnection *conn)
{
  GtkWidget *row;
  GtkWidget *action_row;
  GtkWidget *suffix_box;
  GtkWidget *edit_button;
  GtkWidget *delete_button;
  g_autofree gchar *subtitle = NULL;

  if (conn->username != NULL && conn->username[0] != '\0')
    subtitle = g_strdup_printf ("%s@%s:%u", conn->username, conn->host, (guint) conn->port);
  else
    subtitle = g_strdup_printf ("%s:%u", conn->host, (guint) conn->port);

  action_row = adw_action_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (action_row),
                                 rc_connection_get_display_name (conn));
  adw_action_row_set_subtitle (ADW_ACTION_ROW (action_row), subtitle);
  adw_action_row_set_subtitle_lines (ADW_ACTION_ROW (action_row), 1);

  suffix_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_set_valign (suffix_box, GTK_ALIGN_CENTER);
  gtk_widget_add_css_class (suffix_box, "linked");

  edit_button = rc_window_row_button ("document-edit-symbolic", _("Edit"), conn->id);
  g_signal_connect (edit_button, "clicked", G_CALLBACK (rc_window_edit_clicked), self);
  gtk_box_append (GTK_BOX (suffix_box), edit_button);

  delete_button = rc_window_row_button ("user-trash-symbolic", _("Delete"), conn->id);
  g_signal_connect (delete_button, "clicked", G_CALLBACK (rc_window_delete_clicked), self);
  gtk_box_append (GTK_BOX (suffix_box), delete_button);

  adw_action_row_add_suffix (ADW_ACTION_ROW (action_row), suffix_box);

  row = gtk_list_box_row_new ();
  gtk_list_box_row_set_child (GTK_LIST_BOX_ROW (row), action_row);
  gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (row), TRUE);
  g_object_set_data_full (G_OBJECT (row), "rc-connection-id",
                          g_strdup (conn->id), g_free);

  gtk_accessible_update_property (GTK_ACCESSIBLE (action_row),
                                  GTK_ACCESSIBLE_PROPERTY_LABEL,
                                  rc_connection_get_display_name (conn),
                                  -1);

  return row;
}

void
rc_window_rebuild_connection_list (RcWindow *self)
{
  GtkWidget *child;
  guint n;

  g_return_if_fail (RC_IS_WINDOW (self));

  while ((child = gtk_widget_get_first_child (GTK_WIDGET (self->connection_list))) != NULL)
    gtk_list_box_remove (self->connection_list, child);

  n = rc_connection_store_get_count (self->store);
  for (guint i = 0; i < n; i++)
    {
      RcConnection *conn = rc_connection_store_get (self->store, i);

      gtk_list_box_append (self->connection_list, rc_window_build_row (self, conn));
    }

  rc_window_update_main_page (self);
}

/* ------------------------------------------------------------------------- */
/* New connection                                                            */
/* ------------------------------------------------------------------------- */

static void
rc_window_new_accepted (RcConnectDialog *dialog,
                        gpointer         user_data)
{
  RcWindow *self = RC_WINDOW (user_data);
  g_autoptr (RcConnection) conn = rc_connection_new ();
  g_autoptr (GError) error = NULL;
  const gchar *password = rc_connect_dialog_get_password (dialog);
  g_autofree gchar *password_copy = NULL;

  rc_connect_dialog_fill_connection (dialog, conn);
  g_free (conn->id);
  conn->id = g_uuid_string_random ();
  password_copy = g_strdup (password != NULL ? password : "");

  if (conn->remember_password && password_copy[0] != '\0')
    {
      if (!rc_credential_store_save (conn->id, password_copy, &error))
        g_warning ("Failed to store password: %s", error->message);
    }
  else
    {
      conn->remember_password = conn->remember_password && password_copy[0] != '\0';
    }

  if (!rc_connection_store_save (self->store, conn, &error))
    g_warning ("Failed to save connection: %s", error->message);

  rc_window_rebuild_connection_list (self);
  rc_window_connect_connection (self, conn, password_copy);
  adw_dialog_close (ADW_DIALOG (dialog));
}

static void
rc_window_show_connect_dialog (RcWindow *self)
{
  RcConnectDialog *dialog;

  dialog = rc_connect_dialog_new ();
  g_signal_connect (dialog, "accepted",
                    G_CALLBACK (rc_window_new_accepted), self);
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

static void
rc_window_edit_current_connection_action (GtkWidget  *widget,
                                          const char *action_name,
                                          GVariant   *parameter)
{
  RcWindow *self = RC_WINDOW (widget);
  AdwTabPage *selected = adw_tab_view_get_selected_page (self->tab_view);
  GtkWidget *child = selected != NULL ? adw_tab_page_get_child (selected) : NULL;
  const gchar *id = child != NULL ? rc_session_page_get_connection_id (child) : NULL;

  (void) action_name;
  (void) parameter;

  if (id != NULL)
    rc_window_edit_connection (self, id);
}

static void
rc_window_menu_button_clicked (GtkButton *button,
                               gpointer   user_data)
{
  GtkWidget *popover = gtk_widget_get_ancestor (GTK_WIDGET (button), GTK_TYPE_POPOVER);

  (void) user_data;

  if (popover != NULL)
    gtk_popover_popdown (GTK_POPOVER (popover));
}

static gboolean
rc_window_current_connection_id (RcWindow     *self,
                                 const gchar **out_id)
{
  AdwTabPage *selected = adw_tab_view_get_selected_page (self->tab_view);
  GtkWidget *child = selected != NULL ? adw_tab_page_get_child (selected) : NULL;
  const gchar *id = NULL;
  const gchar *page_name = gtk_stack_get_visible_child_name (self->stack);

  if (child != NULL && g_strcmp0 (page_name, "sessions") == 0)
    id = rc_session_page_get_connection_id (child);

  if (id == NULL || id[0] == '\0')
    return FALSE;

  *out_id = id;
  return TRUE;
}

static void
rc_window_menu_sync (RcWindow  *self,
                     GObject   *object,
                     GParamSpec *pspec)
{
  (void) object;
  (void) pspec;

  rc_window_update_menu (self);
}

static void
rc_window_update_menu (RcWindow *self)
{
  GtkWidget *popover;
  GtkWidget *box;
  GtkWidget *button;
  const gchar *connection_id = NULL;
  gboolean in_session = rc_window_current_connection_id (self, &connection_id);

  if (self->menu_button == NULL || self->store == NULL)
    return;

  popover = gtk_popover_new ();
  box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);

  if (in_session)
    {
      button = gtk_button_new_with_label (_("Connection Settings"));
      gtk_actionable_set_action_name (GTK_ACTIONABLE (button), "edit-current-connection");
      gtk_widget_set_tooltip_text (GTK_WIDGET (self->menu_button), _("Connection Settings"));
    }
  else
    {
      button = gtk_button_new_with_label (_("Import from gnome-connections"));
      gtk_actionable_set_action_name (GTK_ACTIONABLE (button), "import-connections");
      gtk_widget_set_tooltip_text (GTK_WIDGET (self->menu_button), _("Main Menu"));
    }

  gtk_widget_add_css_class (button, "flat");
  g_signal_connect (button, "clicked",
                    G_CALLBACK (rc_window_menu_button_clicked), NULL);
  gtk_box_append (GTK_BOX (box), button);
  gtk_popover_set_child (GTK_POPOVER (popover), box);
  gtk_menu_button_set_popover (self->menu_button, popover);
}

static void
rc_window_run_import (RcWindow *self,
                      gboolean  interactive)
{
  RcImportResult result = { 0, 0 };
  g_autoptr (GError) error = NULL;
  gboolean ok;

  ok = rc_import_from_gnome_connections (self->store, &result, &error);
  g_debug ("gnome-connections import: ok=%d imported=%u credentials=%u",
           ok, result.imported, result.credentials);
  rc_window_rebuild_connection_list (self);

  if (!interactive)
    return;

  if (!ok)
    {
      AdwDialog *dialog = adw_alert_dialog_new (_("Import Failed"),
                                                error != NULL ? error->message : _("Unknown error"));

      adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog), "ok", _("OK"), NULL);
      adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "ok");
      adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "ok");
      adw_dialog_present (dialog, GTK_WIDGET (self));
    }
  else if (result.imported == 0)
    {
      AdwDialog *dialog = adw_alert_dialog_new (_("Nothing to Import"),
                                                _("No new RDP connections were found in gnome-connections."));

      adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog), "ok", _("OK"), NULL);
      adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "ok");
      adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "ok");
      adw_dialog_present (dialog, GTK_WIDGET (self));
    }
  else
    {
      g_autofree gchar *body = g_strdup_printf (
        _("Imported %u connection(s); migrated %u saved password(s)."),
        result.imported, result.credentials);
      AdwDialog *dialog = adw_alert_dialog_new (_("Import Complete"), body);

      adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog), "ok", _("OK"), NULL);
      adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "ok");
      adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "ok");
      adw_dialog_present (dialog, GTK_WIDGET (self));
    }
}

static void
rc_window_import_connections_action (GtkWidget  *widget,
                                     const char *action_name,
                                     GVariant   *parameter)
{
  (void) action_name;
  (void) parameter;

  rc_window_run_import (RC_WINDOW (widget), TRUE);
}

/* ------------------------------------------------------------------------- */
/* Window callbacks                                                          */
/* ------------------------------------------------------------------------- */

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
                         gint        position,
                         gpointer    user_data)
{
  RcWindow *self = RC_WINDOW (user_data);

  (void) page;
  (void) position;

  if (adw_tab_view_get_n_pages (tab_view) == 0 &&
      gtk_window_is_fullscreen (GTK_WINDOW (self)))
    gtk_window_unfullscreen (GTK_WINDOW (self));

  rc_window_update_main_page (self);
  rc_window_update_menu (self);
}

static void
rc_window_fullscreen_changed (GObject    *object,
                              GParamSpec *pspec,
                              gpointer    user_data)
{
  RcWindow *self = RC_WINDOW (object);
  gboolean fullscreen = gtk_window_is_fullscreen (GTK_WINDOW (self));

  (void) pspec;
  (void) user_data;

  gtk_widget_set_visible (GTK_WIDGET (self->header_bar), !fullscreen);
  gtk_widget_set_visible (GTK_WIDGET (self->tab_bar), !fullscreen);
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
rc_window_dispose (GObject *object)
{
  RcWindow *self = RC_WINDOW (object);

  g_clear_pointer (&self->store, rc_connection_store_free);

  G_OBJECT_CLASS (rc_window_parent_class)->dispose (object);
}

static void
rc_window_class_init (RcWindowClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->dispose = rc_window_dispose;

  gtk_widget_class_set_template_from_resource (
    widget_class,
    "/io/github/truebigsand/RefinedConnections/ui/rc-window.ui");

  gtk_widget_class_bind_template_child (widget_class, RcWindow, stack);
  gtk_widget_class_bind_template_child (widget_class, RcWindow, header_bar);
  gtk_widget_class_bind_template_child (widget_class, RcWindow, tab_bar);
  gtk_widget_class_bind_template_child (widget_class, RcWindow, tab_view);
  gtk_widget_class_bind_template_child (widget_class, RcWindow, connection_list);
  gtk_widget_class_bind_template_child (widget_class, RcWindow, menu_button);

  gtk_widget_class_install_action (widget_class, "new-connection", NULL,
                                   rc_window_new_connection_action);
  gtk_widget_class_install_action (widget_class, "import-connections", NULL,
                                   rc_window_import_connections_action);
  gtk_widget_class_install_action (widget_class, "edit-current-connection", NULL,
                                   rc_window_edit_current_connection_action);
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
  g_signal_connect (self->connection_list, "row-activated",
                    G_CALLBACK (rc_window_row_activated), self);
  g_signal_connect (self, "notify::fullscreened",
                    G_CALLBACK (rc_window_fullscreen_changed), NULL);

  g_settings_bind (settings, "window-width", self, "default-width",
                   G_SETTINGS_BIND_DEFAULT);
  g_settings_bind (settings, "window-height", self, "default-height",
                   G_SETTINGS_BIND_DEFAULT);
  g_signal_connect_object (self, "close-request",
                           G_CALLBACK (rc_window_close_request), settings, 0);

  self->store = rc_connection_store_new ();
  if (!g_settings_get_boolean (settings, "imported-from-gnome-connections"))
    {
      rc_window_run_import (self, FALSE);
      g_settings_set_boolean (settings, "imported-from-gnome-connections", TRUE);
    }
  rc_window_rebuild_connection_list (self);

  g_signal_connect_object (self->stack, "notify::visible-child-name",
                           G_CALLBACK (rc_window_menu_sync), self, G_CONNECT_SWAPPED);
  g_signal_connect_object (self->tab_view, "notify::selected-page",
                           G_CALLBACK (rc_window_menu_sync), self, G_CONNECT_SWAPPED);
  rc_window_update_menu (self);
}

RcWindow *
rc_window_new (GtkApplication *application)
{
  return g_object_new (RC_TYPE_WINDOW,
                       "application", application,
                       NULL);
}
