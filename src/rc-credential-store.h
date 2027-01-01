/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* Passwords are stored in the Secret Service (gnome-keyring) under schema
 * io.github.truebigsand.RefinedConnections.Password with the connection id. */

gboolean rc_credential_store_save (const gchar *connection_id,
                                   const gchar *password,
                                   GError     **error);
gchar *rc_credential_store_lookup (const gchar *connection_id);
gboolean rc_credential_store_clear (const gchar *connection_id);

G_END_DECLS
