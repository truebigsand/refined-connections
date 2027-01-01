/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <adwaita.h>

#include "rc-connect-dialog.h"
#include "rc-window.h"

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
  g_test_add_func ("/ui/main-window", test_main_window_template);

  return g_test_run ();
}
