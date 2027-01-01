/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <adwaita.h>

#include "rc-connect-dialog.h"
#include "rc-window.h"
#include "rc-connection.h"

static void
test_connect_dialog_template (void)
{
  g_autoptr (RcConnectDialog) dialog = NULL;

  dialog = RC_CONNECT_DIALOG (g_object_ref_sink (rc_connect_dialog_new ()));
  g_assert_true (RC_IS_CONNECT_DIALOG (dialog));
  g_assert_cmpstr (rc_connect_dialog_get_host (dialog), ==, "");
  g_assert_cmpuint (rc_connect_dialog_get_port (dialog), ==, 3389);
}

static void
test_scaling_selection_roundtrip (void)
{
  static const guint values[] = { 0, 100, 125, 150, 175, 200, 250, 300 };
  g_autoptr (RcConnection) conn = rc_connection_new ();

  conn->id = g_uuid_string_random ();
  conn->host = g_strdup ("example.invalid");

  for (gsize i = 0; i < G_N_ELEMENTS (values); i++)
    {
      g_autoptr (RcConnectDialog) dialog = NULL;

      conn->scale_percent = values[i];
      dialog = RC_CONNECT_DIALOG (g_object_ref_sink (rc_connect_dialog_new_for_edit (conn)));
      g_assert_cmpuint (rc_connect_dialog_get_scale_percent (dialog), ==, values[i]);
    }
}

static void
test_main_window_template (void)
{
  g_autoptr (AdwApplication) app = NULL;
  GtkWindow *window;

  app = adw_application_new ("io.github.truebigsand.RefinedConnections.Test",
                             G_APPLICATION_NON_UNIQUE);
  g_assert_true (g_application_register (G_APPLICATION (app), NULL, NULL));

  window = GTK_WINDOW (rc_window_new (GTK_APPLICATION (app)));
  g_assert_true (RC_IS_WINDOW (window));
  g_assert_cmpstr (gtk_window_get_title (window), ==, "Refined Connections");

  /* Regression: the window action must be reachable under the same name the
   * .ui buttons use as action-name (plain widget-class action name). */
  g_assert_true (gtk_widget_activate_action (GTK_WIDGET (window), "new-connection", NULL));

  gtk_window_destroy (window);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  adw_init ();

  g_test_add_func ("/ui/connect-dialog", test_connect_dialog_template);
  g_test_add_func ("/ui/scaling-selection", test_scaling_selection_roundtrip);
  g_test_add_func ("/ui/main-window", test_main_window_template);

  return g_test_run ();
}
