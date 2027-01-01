/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <string.h>

#include <libsecret/secret.h>

#include "rc-credential-store.h"
#include "rc-gnome-import.h"

static const SecretSchema *
gnome_connections_schema (void)
{
  static const SecretSchema schema = {
    .name = "org.gnome.Connections",
    .flags = SECRET_SCHEMA_NONE,
    .attributes = {
      { "gnome-connections-connection-uuid", SECRET_SCHEMA_ATTRIBUTE_STRING },
      { NULL, 0 },
    },
  };

  return &schema;
}

static gboolean
store_has_duplicate (RcConnectionStore *store,
                     const gchar       *id,
                     const gchar       *host,
                     guint16            port)
{
  guint n = rc_connection_store_get_count (store);

  for (guint i = 0; i < n; i++)
    {
      RcConnection *existing = rc_connection_store_get (store, i);

      if (g_strcmp0 (existing->id, id) == 0)
        return TRUE;
      if (existing->host != NULL && host != NULL &&
          g_ascii_strcasecmp (existing->host, host) == 0 &&
          (existing->port != 0 ? existing->port : 3389) == port)
        return TRUE;
    }

  return FALSE;
}

static void
parse_host_and_port (const gchar *input,
                     gchar      **host_out,
                     gchar      **user_out,
                     guint16     *port_out)
{
  g_autofree gchar *work = NULL;
  gchar *at;
  gchar *host_start;

  *host_out = NULL;
  *user_out = NULL;
  *port_out = 0;

  if (input == NULL || input[0] == '\0')
    return;

  work = g_strdup (input);
  g_strstrip (work);
  if (g_str_has_prefix (work, "rdp://"))
    memmove (work, work + 6, strlen (work + 6) + 1);

  /* Drop any path component after the authority. */
  {
    gchar *slash = strchr (work, '/');

    if (slash != NULL)
      *slash = '\0';
  }

  at = g_strrstr (work, "@");
  if (at != NULL)
    {
      *at = '\0';
      if (at != work)
        *user_out = g_strdup (work);
      host_start = at + 1;
    }
  else
    {
      host_start = work;
    }

  if (host_start[0] == '\0')
    return;

  if (host_start[0] == '[')
    {
      gchar *close = strchr (host_start, ']');

      if (close != NULL)
        {
          *host_out = g_strndup (host_start + 1, (gsize) (close - host_start - 1));
          if (close[1] == ':')
            {
              guint64 port = g_ascii_strtoull (close + 2, NULL, 10);

              if (port > 0 && port <= 65535)
                *port_out = (guint16) port;
            }
          return;
        }
    }

  {
    gchar *colon = strrchr (host_start, ':');

    if (colon != NULL)
      {
        gboolean digits = colon[1] != '\0';
        guint64 port = 0;

        for (const gchar *p = colon + 1; *p != '\0'; p++)
          {
            if (!g_ascii_isdigit (*p))
              {
                digits = FALSE;
                break;
              }
          }
        if (digits)
          port = g_ascii_strtoull (colon + 1, NULL, 10);
        if (digits && port > 0 && port <= 65535)
          {
            *colon = '\0';
            *port_out = (guint16) port;
          }
      }
  }

  *host_out = g_strdup (host_start);
}

static gboolean
migrate_credentials (const gchar  *uuid,
                     RcConnection *conn)
{
  g_autofree gchar *secret_text = NULL;
  g_autoptr (GVariant) creds = NULL;
  const gchar *username = NULL;
  const gchar *password = NULL;
  const gchar *domain = NULL;
  g_autoptr (GError) error = NULL;

  secret_text = secret_password_lookup_sync (gnome_connections_schema (), NULL, NULL,
                                             "gnome-connections-connection-uuid", uuid,
                                             NULL);
  if (secret_text == NULL || secret_text[0] == '\0')
    return FALSE;

  creds = g_variant_parse (G_VARIANT_TYPE ("a{sv}"), secret_text, NULL, NULL, NULL);
  if (creds == NULL || !g_variant_is_of_type (creds, G_VARIANT_TYPE ("a{sv}")))
    return FALSE;

  g_variant_lookup (creds, "username", "&s", &username);
  g_variant_lookup (creds, "password", "&s", &password);
  g_variant_lookup (creds, "domain", "&s", &domain);

  if (username != NULL && username[0] != '\0' &&
      (conn->username == NULL || conn->username[0] == '\0'))
    {
      g_free (conn->username);
      conn->username = g_strdup (username);
    }
  if (domain != NULL && domain[0] != '\0')
    {
      g_free (conn->domain);
      conn->domain = g_strdup (domain);
    }

  if (password == NULL || password[0] == '\0')
    return FALSE;

  if (!rc_credential_store_save (conn->id, password, &error))
    {
      g_debug ("Could not migrate password for connection %s: %s", uuid,
               error != NULL ? error->message : "unknown error");
      return FALSE;
    }

  conn->remember_password = TRUE;

  return TRUE;
}

gboolean
rc_import_from_gnome_connections (RcConnectionStore *store,
                                  RcImportResult    *result,
                                  GError           **error)
{
  g_autofree gchar *path = g_build_filename (g_get_user_config_dir (),
                                             "connections.db", NULL);
  g_autoptr (GKeyFile) key_file = g_key_file_new ();
  g_auto (GStrv) groups = NULL;
  RcImportResult local_result = { 0, 0 };

  g_return_val_if_fail (store != NULL, FALSE);

  if (!g_file_test (path, G_FILE_TEST_IS_REGULAR))
    {
      if (result != NULL)
        *result = local_result;
      return TRUE;
    }

  if (!g_key_file_load_from_file (key_file, path, G_KEY_FILE_NONE, error))
    return FALSE;

  groups = g_key_file_get_groups (key_file, NULL);
  for (gchar **iter = groups; iter != NULL && *iter != NULL; iter++)
    {
      const gchar *group = *iter;
      g_autofree gchar *protocol = g_key_file_get_string (key_file, group, "protocol", NULL);
      g_autofree gchar *host_raw = g_key_file_get_string (key_file, group, "host", NULL);
      g_autofree gchar *uri = g_key_file_get_string (key_file, group, "uri", NULL);
      g_autofree gchar *display = g_key_file_get_string (key_file, group, "display-name", NULL);
      g_autofree gchar *uri_host = NULL;
      g_autofree gchar *uri_user = NULL;
      g_autofree gchar *raw_host = NULL;
      g_autofree gchar *raw_user = NULL;
      guint16 uri_port = 0;
      guint16 raw_port = 0;
      g_autoptr (RcConnection) conn = NULL;

      if (g_strcmp0 (protocol, "rdp") != 0)
        continue;

      parse_host_and_port (uri, &uri_host, &uri_user, &uri_port);
      parse_host_and_port (host_raw, &raw_host, &raw_user, &raw_port);

      conn = rc_connection_new ();
      g_free (conn->id);
      conn->id = g_strdup (group);
      conn->host = g_strdup (uri_host != NULL ? uri_host : raw_host);
      if (conn->host == NULL || conn->host[0] == '\0')
        continue;
      conn->port = uri_port != 0 ? uri_port : (raw_port != 0 ? raw_port : 3389);
      conn->name = g_strdup (display);
      if (uri_user != NULL)
        conn->username = g_strdup (uri_user);
      else if (raw_user != NULL)
        conn->username = g_strdup (raw_user);

      if (conn->id == NULL || conn->id[0] == '\0')
        {
          g_free (conn->id);
          conn->id = g_uuid_string_random ();
        }

      if (store_has_duplicate (store, conn->id, conn->host, conn->port))
        continue;

      if (migrate_credentials (conn->id, conn))
        local_result.credentials++;

      if (!rc_connection_store_save (store, conn, error))
        {
          if (result != NULL)
            *result = local_result;
          return FALSE;
        }
      local_result.imported++;
    }

  if (result != NULL)
    *result = local_result;

  return TRUE;
}
