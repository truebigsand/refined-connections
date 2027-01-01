/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <string.h>
#include <glib/gstdio.h>

#include "rc-cert-store.h"

struct _RcCertStore
{
  gchar *path;
  GMutex mutex;
};

void
rc_cert_record_clear (RcCertRecord *record)
{
  if (record == NULL)
    return;

  g_clear_pointer (&record->fingerprint, g_free);
  g_clear_pointer (&record->subject, g_free);
  g_clear_pointer (&record->issuer, g_free);
  g_clear_pointer (&record->added, g_free);
}

static gchar *
cert_group_name (const gchar *host,
                 guint16      port)
{
  return g_strdup_printf ("%s:%u", host, (guint) port);
}

RcCertStore *
rc_cert_store_new (void)
{
  g_autofree gchar *dir = g_build_filename (g_get_user_config_dir (),
                                            "refined-connections", NULL);
  g_autofree gchar *path = g_build_filename (dir, "known-hosts", NULL);

  return rc_cert_store_new_for_path (path);
}

RcCertStore *
rc_cert_store_new_for_path (const gchar *path)
{
  RcCertStore *store = g_new0 (RcCertStore, 1);

  store->path = g_strdup (path);
  g_mutex_init (&store->mutex);

  return store;
}

void
rc_cert_store_free (RcCertStore *store)
{
  if (store == NULL)
    return;

  g_mutex_clear (&store->mutex);
  g_free (store->path);
  g_free (store);
}

static GKeyFile *
cert_store_load (RcCertStore *store)
{
  g_autoptr (GKeyFile) key_file = g_key_file_new ();
  g_autoptr (GError) error = NULL;

  if (!g_key_file_load_from_file (key_file, store->path, G_KEY_FILE_KEEP_COMMENTS, &error) &&
      !g_error_matches (error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
    g_warning ("Failed to load certificate store %s: %s", store->path, error->message);

  return g_steal_pointer (&key_file);
}

static gboolean
cert_store_write (RcCertStore *store,
                  GKeyFile    *key_file)
{
  g_autofree gchar *dir = g_path_get_dirname (store->path);
  g_autoptr (GError) error = NULL;

  if (g_mkdir_with_parents (dir, 0700) != 0)
    {
      g_warning ("Failed to create certificate store directory %s", dir);
      return FALSE;
    }

  if (!g_key_file_save_to_file (key_file, store->path, &error))
    {
      g_warning ("Failed to save certificate store %s: %s", store->path, error->message);
      return FALSE;
    }

  return TRUE;
}

gboolean
rc_cert_store_lookup (RcCertStore  *store,
                      const gchar  *host,
                      guint16       port,
                      RcCertRecord *record)
{
  g_autoptr (GKeyFile) key_file = NULL;
  g_autofree gchar *group = NULL;
  g_autofree gchar *fingerprint = NULL;
  gboolean found;

  g_return_val_if_fail (store != NULL, FALSE);
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (record != NULL, FALSE);

  memset (record, 0, sizeof (*record));
  group = cert_group_name (host, port);

  g_mutex_lock (&store->mutex);
  key_file = cert_store_load (store);
  fingerprint = g_key_file_get_string (key_file, group, "fingerprint", NULL);
  if (fingerprint == NULL)
    {
      g_mutex_unlock (&store->mutex);
      return FALSE;
    }

  record->fingerprint = g_key_file_get_string (key_file, group, "fingerprint", NULL);
  record->subject = g_key_file_get_string (key_file, group, "subject", NULL);
  record->issuer = g_key_file_get_string (key_file, group, "issuer", NULL);
  record->added = g_key_file_get_string (key_file, group, "added", NULL);
  found = TRUE;
  g_mutex_unlock (&store->mutex);

  return found;
}

gboolean
rc_cert_store_save (RcCertStore *store,
                    const gchar *host,
                    guint16      port,
                    const gchar *fingerprint,
                    const gchar *subject,
                    const gchar *issuer)
{
  g_autoptr (GKeyFile) key_file = NULL;
  g_autofree gchar *group = NULL;
  g_autofree gchar *added = NULL;
  g_autoptr (GDateTime) now = NULL;
  gboolean ok;

  g_return_val_if_fail (store != NULL, FALSE);
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (fingerprint != NULL, FALSE);

  group = cert_group_name (host, port);
  now = g_date_time_new_now_utc ();
  added = g_date_time_format_iso8601 (now);

  g_mutex_lock (&store->mutex);
  key_file = cert_store_load (store);
  g_key_file_set_string (key_file, group, "fingerprint", fingerprint);
  g_key_file_set_string (key_file, group, "subject", subject != NULL ? subject : "");
  g_key_file_set_string (key_file, group, "issuer", issuer != NULL ? issuer : "");
  g_key_file_set_string (key_file, group, "added", added);
  ok = cert_store_write (store, key_file);
  g_mutex_unlock (&store->mutex);

  return ok;
}

gboolean
rc_cert_store_remove (RcCertStore *store,
                      const gchar *host,
                      guint16      port)
{
  g_autoptr (GKeyFile) key_file = NULL;
  g_autofree gchar *group = NULL;
  gboolean removed;
  gboolean ok = TRUE;

  g_return_val_if_fail (store != NULL, FALSE);
  g_return_val_if_fail (host != NULL, FALSE);

  group = cert_group_name (host, port);

  g_mutex_lock (&store->mutex);
  key_file = cert_store_load (store);
  removed = g_key_file_remove_group (key_file, group, NULL);
  if (removed)
    ok = cert_store_write (store, key_file);
  g_mutex_unlock (&store->mutex);

  return ok;
}
