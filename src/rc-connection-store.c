/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gstdio.h>

#include "rc-connection-store.h"

struct _RcConnectionStore
{
  gchar *path;
  GPtrArray *connections; /* RcConnection* */
};

static void
rc_connection_store_load (RcConnectionStore *store)
{
  g_autoptr (GKeyFile) key_file = g_key_file_new ();
  g_autoptr (GError) error = NULL;
  g_auto (GStrv) groups = NULL;

  if (!g_key_file_load_from_file (key_file, store->path, G_KEY_FILE_KEEP_COMMENTS, &error))
    {
      if (!g_error_matches (error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
        g_warning ("Failed to load connections from %s: %s", store->path, error->message);
      return;
    }

  groups = g_key_file_get_groups (key_file, NULL);
  for (gchar **iter = groups; iter != NULL && *iter != NULL; iter++)
    {
      const gchar *group = *iter;
      g_autoptr (RcConnection) conn = rc_connection_new ();
      g_autofree gchar *host = g_key_file_get_string (key_file, group, "host", NULL);

      if (host == NULL || host[0] == '\0')
        continue;

      g_free (conn->id);
      g_free (conn->host);
      conn->id = g_strdup (group);
      conn->host = g_steal_pointer (&host);
      conn->name = g_key_file_get_string (key_file, group, "name", NULL);
      conn->username = g_key_file_get_string (key_file, group, "username", NULL);
      conn->domain = g_key_file_get_string (key_file, group, "domain", NULL);
      conn->drive_path = g_key_file_get_string (key_file, group, "drive-path", NULL);

      g_free (conn->input_mode);
      conn->input_mode = g_key_file_get_string (key_file, group, "input-mode", NULL);
      if (conn->input_mode == NULL)
        conn->input_mode = g_strdup ("remote");

      g_free (conn->scale_mode);
      conn->scale_mode = g_key_file_get_string (key_file, group, "scale-mode", NULL);
      if (conn->scale_mode == NULL)
        conn->scale_mode = g_strdup ("follow");

      g_free (conn->fixed_resolution);
      conn->fixed_resolution = g_key_file_get_string (key_file, group, "fixed-resolution", NULL);
      if (conn->fixed_resolution == NULL)
        conn->fixed_resolution = g_strdup ("1920x1080");

      conn->port = (guint16) g_key_file_get_integer (key_file, group, "port", NULL);
      if (conn->port == 0)
        conn->port = 3389;

      conn->remember_password = g_key_file_get_boolean (key_file, group, "remember-password", NULL);
      conn->use_all_monitors = g_key_file_get_boolean (key_file, group, "use-all-monitors", NULL);
      conn->audio_output = g_key_file_has_key (key_file, group, "audio-output", NULL)
                             ? g_key_file_get_boolean (key_file, group, "audio-output", NULL)
                             : TRUE;
      conn->audio_input = g_key_file_get_boolean (key_file, group, "audio-input", NULL);

      g_ptr_array_add (store->connections, g_steal_pointer (&conn));
    }
}

static gboolean
rc_connection_store_write (RcConnectionStore *store,
                           GError           **error)
{
  g_autoptr (GKeyFile) key_file = g_key_file_new ();
  g_autofree gchar *dir = g_path_get_dirname (store->path);
  g_autofree gchar *data = NULL;

  for (guint i = 0; i < store->connections->len; i++)
    {
      const RcConnection *conn = g_ptr_array_index (store->connections, i);
      const gchar *group = conn->id;

      g_key_file_set_string (key_file, group, "name", conn->name != NULL ? conn->name : "");
      g_key_file_set_string (key_file, group, "host", conn->host != NULL ? conn->host : "");
      g_key_file_set_integer (key_file, group, "port", conn->port != 0 ? conn->port : 3389);
      g_key_file_set_string (key_file, group, "username", conn->username != NULL ? conn->username : "");
      g_key_file_set_string (key_file, group, "domain", conn->domain != NULL ? conn->domain : "");
      g_key_file_set_boolean (key_file, group, "remember-password", conn->remember_password);
      g_key_file_set_boolean (key_file, group, "use-all-monitors", conn->use_all_monitors);
      g_key_file_set_boolean (key_file, group, "audio-output", conn->audio_output);
      g_key_file_set_boolean (key_file, group, "audio-input", conn->audio_input);
      g_key_file_set_string (key_file, group, "drive-path", conn->drive_path != NULL ? conn->drive_path : "");
      g_key_file_set_string (key_file, group, "input-mode",
                             conn->input_mode != NULL ? conn->input_mode : "remote");
      g_key_file_set_string (key_file, group, "scale-mode",
                             conn->scale_mode != NULL ? conn->scale_mode : "follow");
      g_key_file_set_string (key_file, group, "fixed-resolution",
                             conn->fixed_resolution != NULL ? conn->fixed_resolution : "1920x1080");
    }

  if (g_mkdir_with_parents (dir, 0700) != 0)
    {
      g_set_error (error, G_FILE_ERROR, G_FILE_ERROR_FAILED,
                   "Failed to create config directory %s", dir);
      return FALSE;
    }

  data = g_key_file_to_data (key_file, NULL, NULL);
  return g_file_set_contents (store->path, data, -1, error);
}

RcConnectionStore *
rc_connection_store_new (void)
{
  g_autofree gchar *dir = g_build_filename (g_get_user_config_dir (),
                                            "refined-connections", NULL);
  g_autofree gchar *path = g_build_filename (dir, RC_CONNECTION_STORE_FILE, NULL);

  return rc_connection_store_new_for_path (path);
}

RcConnectionStore *
rc_connection_store_new_for_path (const gchar *path)
{
  RcConnectionStore *store = g_new0 (RcConnectionStore, 1);

  store->path = g_strdup (path);
  store->connections = g_ptr_array_new_with_free_func ((GDestroyNotify) rc_connection_free);
  rc_connection_store_load (store);

  return store;
}

void
rc_connection_store_free (RcConnectionStore *store)
{
  if (store == NULL)
    return;

  g_ptr_array_unref (store->connections);
  g_free (store->path);
  g_free (store);
}

guint
rc_connection_store_get_count (RcConnectionStore *store)
{
  g_return_val_if_fail (store != NULL, 0);

  return store->connections->len;
}

RcConnection *
rc_connection_store_get (RcConnectionStore *store,
                         guint              index)
{
  g_return_val_if_fail (store != NULL, NULL);

  if (index >= store->connections->len)
    return NULL;

  return g_ptr_array_index (store->connections, index);
}

RcConnection *
rc_connection_store_find (RcConnectionStore *store,
                          const gchar       *id)
{
  g_return_val_if_fail (store != NULL, NULL);
  g_return_val_if_fail (id != NULL, NULL);

  for (guint i = 0; i < store->connections->len; i++)
    {
      RcConnection *conn = g_ptr_array_index (store->connections, i);

      if (g_strcmp0 (conn->id, id) == 0)
        return conn;
    }

  return NULL;
}

gboolean
rc_connection_store_save (RcConnectionStore *store,
                          const RcConnection *conn,
                          GError           **error)
{
  RcConnection *copy;
  gboolean replaced = FALSE;

  g_return_val_if_fail (store != NULL, FALSE);
  g_return_val_if_fail (conn != NULL && conn->host != NULL, FALSE);

  copy = rc_connection_copy (conn);
  if (copy->id == NULL || copy->id[0] == '\0')
    {
      g_free (copy->id);
      copy->id = g_uuid_string_random ();
    }

  for (guint i = 0; i < store->connections->len; i++)
    {
      RcConnection *existing = g_ptr_array_index (store->connections, i);

      if (g_strcmp0 (existing->id, copy->id) == 0)
        {
          g_ptr_array_index (store->connections, i) = copy;
          rc_connection_free (existing);
          replaced = TRUE;
          break;
        }
    }
  if (!replaced)
    g_ptr_array_add (store->connections, copy);

  return rc_connection_store_write (store, error);
}

gboolean
rc_connection_store_remove (RcConnectionStore *store,
                            const gchar       *id,
                            GError           **error)
{
  gboolean found = FALSE;

  g_return_val_if_fail (store != NULL, FALSE);
  g_return_val_if_fail (id != NULL, FALSE);

  for (guint i = 0; i < store->connections->len; i++)
    {
      RcConnection *existing = g_ptr_array_index (store->connections, i);

      if (g_strcmp0 (existing->id, id) == 0)
        {
          g_ptr_array_remove_index (store->connections, i);
          found = TRUE;
          break;
        }
    }

  if (!found)
    return TRUE;

  return rc_connection_store_write (store, error);
}
