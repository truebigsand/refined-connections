/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>

#include "rc-connect-dialog.h"

struct _RcConnectDialog
{
  AdwDialog parent_instance;

  AdwEntryRow *name_row;
  AdwEntryRow *host_row;
  AdwEntryRow *port_row;
  AdwEntryRow *username_row;
  AdwPasswordEntryRow *password_row;
  AdwEntryRow *domain_row;
  AdwSwitchRow *remember_switch;
  AdwSwitchRow *audio_output_switch;
  AdwSwitchRow *audio_input_switch;
  AdwSwitchRow *all_monitors_switch;
  AdwSwitchRow *local_ime_switch;
  AdwComboRow *scaling_row;
  AdwEntryRow *drive_row;
  GtkButton *connect_button;
  GtkButton *cancel_button;

  gboolean is_edit;
};

G_DEFINE_FINAL_TYPE (RcConnectDialog, rc_connect_dialog, ADW_TYPE_DIALOG)

enum
{
  SIGNAL_ACCEPTED,
  N_SIGNALS,
};

static guint signals[N_SIGNALS];

static const gchar *
rc_connect_dialog_text (GtkEditable *editable)
{
  const gchar *text = gtk_editable_get_text (editable);

  return text != NULL ? text : "";
}

static void
rc_connect_dialog_accept (RcConnectDialog *self)
{
  const gchar *host = rc_connect_dialog_text (GTK_EDITABLE (self->host_row));
  const gchar *port_text = rc_connect_dialog_text (GTK_EDITABLE (self->port_row));
  g_autofree gchar *host_trimmed = g_strstrip (g_strdup (host));
  gboolean valid = TRUE;

  gtk_widget_remove_css_class (GTK_WIDGET (self->host_row), "error");
  gtk_widget_remove_css_class (GTK_WIDGET (self->port_row), "error");

  if (host_trimmed[0] == '\0')
    {
      gtk_widget_add_css_class (GTK_WIDGET (self->host_row), "error");
      valid = FALSE;
    }

  if (port_text[0] != '\0')
    {
      gchar *end = NULL;
      guint64 port = g_ascii_strtoull (port_text, &end, 10);

      if (end == port_text || *end != '\0' || port == 0 || port > 65535)
        {
          gtk_widget_add_css_class (GTK_WIDGET (self->port_row), "error");
          valid = FALSE;
        }
    }

  if (!valid)
    return;

  g_signal_emit (self, signals[SIGNAL_ACCEPTED], 0);
}

static void
rc_connect_dialog_connect_clicked (GtkButton *button,
                                   gpointer   user_data)
{
  (void) button;

  rc_connect_dialog_accept (RC_CONNECT_DIALOG (user_data));
}

static void
rc_connect_dialog_cancel_clicked (GtkButton *button,
                                  gpointer   user_data)
{
  (void) button;

  adw_dialog_close (ADW_DIALOG (user_data));
}

static void
rc_connect_dialog_entry_activated (AdwEntryRow *row,
                                   gpointer     user_data)
{
  (void) row;

  rc_connect_dialog_accept (RC_CONNECT_DIALOG (user_data));
}

static void
rc_connect_dialog_class_init (RcConnectDialogClass *klass)
{
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  gtk_widget_class_set_template_from_resource (
    widget_class,
    "/io/github/truebigsand/RefinedConnections/ui/rc-connect-dialog.ui");

  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, name_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, host_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, port_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, username_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, password_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, domain_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, remember_switch);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, audio_output_switch);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, audio_input_switch);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, all_monitors_switch);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, local_ime_switch);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, scaling_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, drive_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, connect_button);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, cancel_button);

  signals[SIGNAL_ACCEPTED] =
    g_signal_new ("accepted",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 0);
}

static void
rc_connect_dialog_init (RcConnectDialog *self)
{
  gtk_widget_init_template (GTK_WIDGET (self));

  g_signal_connect (self->cancel_button, "clicked",
                    G_CALLBACK (rc_connect_dialog_cancel_clicked), self);
  g_signal_connect (self->connect_button, "clicked",
                    G_CALLBACK (rc_connect_dialog_connect_clicked), self);
  g_signal_connect (self->host_row, "entry-activated",
                    G_CALLBACK (rc_connect_dialog_entry_activated), self);
  g_signal_connect (self->port_row, "entry-activated",
                    G_CALLBACK (rc_connect_dialog_entry_activated), self);
  g_signal_connect (self->username_row, "entry-activated",
                    G_CALLBACK (rc_connect_dialog_entry_activated), self);
  g_signal_connect (self->password_row, "entry-activated",
                    G_CALLBACK (rc_connect_dialog_entry_activated), self);
  g_signal_connect (self->domain_row, "entry-activated",
                    G_CALLBACK (rc_connect_dialog_entry_activated), self);

  {
    g_autoptr (GtkStringList) model = gtk_string_list_new (NULL);

    gtk_string_list_append (model, _("Follow Window (Auto Adjust Resolution)"));
    gtk_string_list_append (model, _("Scale to Fit · 1280×720 (Less Bandwidth)"));
    gtk_string_list_append (model, _("Scale to Fit · 1600×900"));
    gtk_string_list_append (model, _("Scale to Fit · 1920×1080"));
    gtk_string_list_append (model, _("Scale to Fit · 2560×1440"));
    adw_combo_row_set_model (self->scaling_row, G_LIST_MODEL (model));
    adw_combo_row_set_selected (self->scaling_row, 0);
  }
}

RcConnectDialog *
rc_connect_dialog_new (void)
{
  RcConnectDialog *self = g_object_new (RC_TYPE_CONNECT_DIALOG, NULL);

  self->is_edit = FALSE;
  adw_dialog_set_title (ADW_DIALOG (self), _("New Connection"));
  gtk_button_set_label (self->connect_button, _("Connect"));

  return self;
}

RcConnectDialog *
rc_connect_dialog_new_for_edit (const RcConnection *connection)
{
  RcConnectDialog *self = g_object_new (RC_TYPE_CONNECT_DIALOG, NULL);
  g_autofree gchar *port_text = NULL;

  g_return_val_if_fail (connection != NULL, self);

  self->is_edit = TRUE;
  adw_dialog_set_title (ADW_DIALOG (self), _("Edit Connection"));
  gtk_button_set_label (self->connect_button, _("Save"));
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->password_row),
                               _("Leave blank to keep the stored password"));

  gtk_editable_set_text (GTK_EDITABLE (self->name_row),
                         connection->name != NULL ? connection->name : "");
  gtk_editable_set_text (GTK_EDITABLE (self->host_row),
                         connection->host != NULL ? connection->host : "");
  port_text = g_strdup_printf ("%u", (guint) (connection->port != 0 ? connection->port : 3389));
  gtk_editable_set_text (GTK_EDITABLE (self->port_row), port_text);
  gtk_editable_set_text (GTK_EDITABLE (self->username_row),
                         connection->username != NULL ? connection->username : "");
  gtk_editable_set_text (GTK_EDITABLE (self->domain_row),
                         connection->domain != NULL ? connection->domain : "");
  adw_switch_row_set_active (self->remember_switch, connection->remember_password);
  adw_switch_row_set_active (self->audio_output_switch, connection->audio_output);
  adw_switch_row_set_active (self->audio_input_switch, connection->audio_input);
  adw_switch_row_set_active (self->all_monitors_switch, connection->use_all_monitors);
  adw_switch_row_set_active (self->local_ime_switch,
                             g_strcmp0 (connection->input_mode, "local") == 0);
  {
    guint selected = 0;

    if (g_strcmp0 (connection->scale_mode, "fixed") == 0)
      {
        if (g_strcmp0 (connection->fixed_resolution, "1280x720") == 0)
          selected = 1;
        else if (g_strcmp0 (connection->fixed_resolution, "1600x900") == 0)
          selected = 2;
        else if (g_strcmp0 (connection->fixed_resolution, "2560x1440") == 0)
          selected = 4;
        else
          selected = 3;
      }
    adw_combo_row_set_selected (self->scaling_row, selected);
  }
  gtk_editable_set_text (GTK_EDITABLE (self->drive_row),
                         connection->drive_path != NULL ? connection->drive_path : "");

  return self;
}

gboolean
rc_connect_dialog_is_edit (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), FALSE);

  return self->is_edit;
}

const gchar *
rc_connect_dialog_get_name (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "");

  return rc_connect_dialog_text (GTK_EDITABLE (self->name_row));
}

const gchar *
rc_connect_dialog_get_host (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "");

  return rc_connect_dialog_text (GTK_EDITABLE (self->host_row));
}

guint16
rc_connect_dialog_get_port (RcConnectDialog *self)
{
  const gchar *text;
  guint64 port;

  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), 3389);

  text = rc_connect_dialog_text (GTK_EDITABLE (self->port_row));
  if (text[0] == '\0')
    return 3389;

  port = g_ascii_strtoull (text, NULL, 10);
  if (port == 0 || port > 65535)
    return 3389;

  return (guint16) port;
}

const gchar *
rc_connect_dialog_get_username (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "");

  return rc_connect_dialog_text (GTK_EDITABLE (self->username_row));
}

const gchar *
rc_connect_dialog_get_password (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "");

  return rc_connect_dialog_text (GTK_EDITABLE (self->password_row));
}

const gchar *
rc_connect_dialog_get_domain (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "");

  return rc_connect_dialog_text (GTK_EDITABLE (self->domain_row));
}

const gchar *
rc_connect_dialog_get_drive_path (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "");

  return rc_connect_dialog_text (GTK_EDITABLE (self->drive_row));
}

gboolean
rc_connect_dialog_get_remember_password (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), FALSE);

  return adw_switch_row_get_active (self->remember_switch);
}

gboolean
rc_connect_dialog_get_audio_output (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), TRUE);

  return adw_switch_row_get_active (self->audio_output_switch);
}

gboolean
rc_connect_dialog_get_audio_input (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), FALSE);

  return adw_switch_row_get_active (self->audio_input_switch);
}

gboolean
rc_connect_dialog_get_use_all_monitors (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), FALSE);

  return adw_switch_row_get_active (self->all_monitors_switch);
}

gboolean
rc_connect_dialog_get_local_ime (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), FALSE);

  return adw_switch_row_get_active (self->local_ime_switch);
}

static guint
rc_connect_dialog_scaling_index (RcConnectDialog *self)
{
  guint selected = adw_combo_row_get_selected (self->scaling_row);

  return selected <= 4 ? selected : 0;
}

const gchar *
rc_connect_dialog_get_scale_mode (RcConnectDialog *self)
{
  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "follow");

  return rc_connect_dialog_scaling_index (self) == 0 ? "follow" : "fixed";
}

const gchar *
rc_connect_dialog_get_fixed_resolution (RcConnectDialog *self)
{
  static const gchar *const resolutions[] = {
    "1920x1080", "1280x720", "1600x900", "1920x1080", "2560x1440",
  };

  g_return_val_if_fail (RC_IS_CONNECT_DIALOG (self), "1920x1080");

  return resolutions[rc_connect_dialog_scaling_index (self)];
}

void
rc_connect_dialog_fill_connection (RcConnectDialog *self,
                                   RcConnection    *conn)
{
  g_autofree gchar *host = NULL;
  g_autofree gchar *name = NULL;
  g_autofree gchar *username = NULL;
  g_autofree gchar *domain = NULL;
  g_autofree gchar *drive = NULL;

  g_return_if_fail (RC_IS_CONNECT_DIALOG (self));
  g_return_if_fail (conn != NULL);

  host = g_strstrip (g_strdup (rc_connect_dialog_get_host (self)));
  drive = g_strstrip (g_strdup (rc_connect_dialog_get_drive_path (self)));
  name = g_strstrip (g_strdup (rc_connect_dialog_get_name (self)));
  username = g_strstrip (g_strdup (rc_connect_dialog_get_username (self)));
  domain = g_strstrip (g_strdup (rc_connect_dialog_get_domain (self)));

  g_free (conn->host);
  conn->host = g_steal_pointer (&host);
  g_free (conn->name);
  conn->name = g_steal_pointer (&name);
  g_free (conn->username);
  conn->username = g_steal_pointer (&username);
  g_free (conn->domain);
  conn->domain = g_steal_pointer (&domain);
  g_free (conn->drive_path);
  conn->drive_path = drive[0] != '\0' ? g_steal_pointer (&drive) : NULL;
  conn->port = rc_connect_dialog_get_port (self);
  conn->remember_password = rc_connect_dialog_get_remember_password (self);
  conn->audio_output = rc_connect_dialog_get_audio_output (self);
  conn->audio_input = rc_connect_dialog_get_audio_input (self);
  conn->use_all_monitors = rc_connect_dialog_get_use_all_monitors (self);
  g_free (conn->input_mode);
  conn->input_mode = g_strdup (rc_connect_dialog_get_local_ime (self) ? "local" : "remote");
  g_free (conn->scale_mode);
  conn->scale_mode = g_strdup (rc_connect_dialog_get_scale_mode (self));
  g_free (conn->fixed_resolution);
  conn->fixed_resolution = g_strdup (rc_connect_dialog_get_fixed_resolution (self));
}
