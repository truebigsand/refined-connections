/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>

#include "rc-connect-dialog.h"

struct _RcConnectDialog
{
  AdwDialog parent_instance;

  AdwEntryRow *host_row;
  AdwEntryRow *port_row;
  AdwEntryRow *username_row;
  AdwPasswordEntryRow *password_row;
  AdwEntryRow *domain_row;
  GtkButton *connect_button;
  GtkButton *cancel_button;
};

G_DEFINE_FINAL_TYPE (RcConnectDialog, rc_connect_dialog, ADW_TYPE_DIALOG)

enum
{
  SIGNAL_CONNECT_REQUESTED,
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
rc_connect_dialog_connect_clicked (GtkButton *button,
                                   gpointer   user_data)
{
  RcConnectDialog *self = RC_CONNECT_DIALOG (user_data);
  const gchar *host = rc_connect_dialog_text (GTK_EDITABLE (self->host_row));
  const gchar *port_text = rc_connect_dialog_text (GTK_EDITABLE (self->port_row));
  g_autofree gchar *host_trimmed = g_strstrip (g_strdup (host));
  guint64 port = 3389;
  gboolean valid = TRUE;

  (void) button;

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

      port = g_ascii_strtoull (port_text, &end, 10);
      if (end == port_text || *end != '\0' || port == 0 || port > 65535)
        {
          gtk_widget_add_css_class (GTK_WIDGET (self->port_row), "error");
          valid = FALSE;
        }
    }

  if (!valid)
    return;

  g_signal_emit (self, signals[SIGNAL_CONNECT_REQUESTED], 0);
}

static void
rc_connect_dialog_cancel_clicked (GtkButton *button,
                                  gpointer   user_data)
{
  RcConnectDialog *self = RC_CONNECT_DIALOG (user_data);

  (void) button;

  adw_dialog_close (ADW_DIALOG (self));
}

static void
rc_connect_dialog_entry_activated (AdwEntryRow *row,
                                   gpointer     user_data)
{
  RcConnectDialog *self = RC_CONNECT_DIALOG (user_data);

  (void) row;

  rc_connect_dialog_connect_clicked (self->connect_button, self);
}

static void
rc_connect_dialog_class_init (RcConnectDialogClass *klass)
{
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  gtk_widget_class_set_template_from_resource (
    widget_class,
    "/io/github/truebigsand/RefinedConnections/ui/rc-connect-dialog.ui");

  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, host_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, port_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, username_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, password_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, domain_row);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, connect_button);
  gtk_widget_class_bind_template_child (widget_class, RcConnectDialog, cancel_button);

  signals[SIGNAL_CONNECT_REQUESTED] =
    g_signal_new ("connect-requested",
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
}

RcConnectDialog *
rc_connect_dialog_new (void)
{
  return g_object_new (RC_TYPE_CONNECT_DIALOG, NULL);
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
