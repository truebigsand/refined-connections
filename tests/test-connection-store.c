/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <glib.h>
#include <glib/gstdio.h>

#include "rc-connection-store.h"

static void
test_roundtrip (void)
{
  g_autofree gchar *dir = g_dir_make_tmp ("rc-store-XXXXXX", NULL);
  g_autofree gchar *path = g_build_filename (dir, "connections.ini", NULL);
  g_autoptr (RcConnectionStore) store = NULL;
  g_autoptr (RcConnection) conn = NULL;
  g_autoptr (GError) error = NULL;

  store = rc_connection_store_new_for_path (path);
  g_assert_cmpuint (rc_connection_store_get_count (store), ==, 0);

  conn = rc_connection_new ();
  conn->id = g_uuid_string_random ();
  conn->name = g_strdup ("测试连接");
  conn->host = g_strdup ("example.invalid");
  conn->port = 3390;
  conn->username = g_strdup ("user");
  conn->domain = g_strdup ("DOMAIN");
  conn->remember_password = TRUE;
  conn->use_all_monitors = TRUE;
  conn->audio_output = FALSE;
  conn->audio_input = TRUE;
  conn->drive_path = g_strdup ("/tmp/share");
  g_free (conn->input_mode);
  conn->input_mode = g_strdup ("local");
  g_free (conn->scale_mode);
  conn->scale_mode = g_strdup ("fixed");
  g_free (conn->fixed_resolution);
  conn->fixed_resolution = g_strdup ("1600x900");

  g_assert_true (rc_connection_store_save (store, conn, &error));
  g_assert_no_error (error);

  {
    g_autoptr (RcConnectionStore) reloaded = rc_connection_store_new_for_path (path);
    RcConnection *loaded;

    g_assert_cmpuint (rc_connection_store_get_count (reloaded), ==, 1);
    loaded = rc_connection_store_find (reloaded, conn->id);
    g_assert_nonnull (loaded);
    g_assert_cmpstr (loaded->name, ==, "测试连接");
    g_assert_cmpstr (loaded->host, ==, "example.invalid");
    g_assert_cmpuint (loaded->port, ==, 3390);
    g_assert_cmpstr (loaded->username, ==, "user");
    g_assert_cmpstr (loaded->domain, ==, "DOMAIN");
    g_assert_true (loaded->remember_password);
    g_assert_true (loaded->use_all_monitors);
    g_assert_false (loaded->audio_output);
    g_assert_true (loaded->audio_input);
    g_assert_cmpstr (loaded->drive_path, ==, "/tmp/share");
    g_assert_cmpstr (loaded->input_mode, ==, "local");
    g_assert_cmpstr (loaded->scale_mode, ==, "fixed");
    g_assert_cmpstr (loaded->fixed_resolution, ==, "1600x900");

    /* Update existing entry */
    g_free (loaded->name);
    loaded->name = g_strdup ("改名");
    g_assert_true (rc_connection_store_save (reloaded, loaded, &error));
    g_assert_cmpuint (rc_connection_store_get_count (reloaded), ==, 1);

    /* Remove */
    g_assert_true (rc_connection_store_remove (reloaded, conn->id, &error));
    g_assert_cmpuint (rc_connection_store_get_count (reloaded), ==, 0);
  }

  {
    g_autoptr (RcConnectionStore) reloaded = rc_connection_store_new_for_path (path);

    g_assert_cmpuint (rc_connection_store_get_count (reloaded), ==, 0);
  }

  g_unlink (path);
  g_rmdir (dir);
}

static void
test_defaults_and_display_name (void)
{
  g_autoptr (RcConnection) conn = rc_connection_new ();

  g_assert_cmpuint (conn->port, ==, 3389);
  g_assert_true (conn->audio_output);
  g_assert_false (conn->audio_input);
  g_assert_false (conn->remember_password);
  g_assert_cmpstr (conn->input_mode, ==, "remote");

  conn->host = g_strdup ("host.example");
  g_assert_cmpstr (rc_connection_get_display_name (conn), ==, "host.example");
  conn->name = g_strdup ("我的电脑");
  g_assert_cmpstr (rc_connection_get_display_name (conn), ==, "我的电脑");
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/store/roundtrip", test_roundtrip);
  g_test_add_func ("/store/defaults", test_defaults_and_display_name);

  return g_test_run ();
}
