/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <libsecret/secret.h>

#include "rc-credential-store.h"

static const SecretSchema *
rc_credential_schema (void)
{
  static const SecretSchema schema = {
    .name = "io.github.truebigsand.RefinedConnections.Password",
    .flags = SECRET_SCHEMA_NONE,
    .attributes = {
      { "connection-id", SECRET_SCHEMA_ATTRIBUTE_STRING },
      { NULL, 0 },
    },
  };

  return &schema;
}

gboolean
rc_credential_store_save (const gchar *connection_id,
                          const gchar *password,
                          GError     **error)
{
  g_autofree gchar *label = NULL;

  g_return_val_if_fail (connection_id != NULL, FALSE);
  g_return_val_if_fail (password != NULL, FALSE);

  label = g_strdup_printf ("Refined Connections: %s", connection_id);

  return secret_password_store_sync (rc_credential_schema (),
                                     SECRET_COLLECTION_DEFAULT,
                                     label, password, NULL, error,
                                     "connection-id", connection_id,
                                     NULL);
}

gchar *
rc_credential_store_lookup (const gchar *connection_id)
{
  g_return_val_if_fail (connection_id != NULL, NULL);

  return secret_password_lookup_sync (rc_credential_schema (), NULL, NULL,
                                      "connection-id", connection_id,
                                      NULL);
}

gboolean
rc_credential_store_clear (const gchar *connection_id)
{
  g_return_val_if_fail (connection_id != NULL, FALSE);

  return secret_password_clear_sync (rc_credential_schema (), NULL, NULL,
                                     "connection-id", connection_id,
                                     NULL);
}
