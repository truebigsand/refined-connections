/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

#include "rc-connection-store.h"

G_BEGIN_DECLS

typedef struct
{
  guint imported;
  guint credentials;
} RcImportResult;

/* Imports RDP connections from gnome-connections' ~/.config/connections.db.
 * Existing connections with the same id, host and port are skipped. Saved
 * passwords are copied from the gnome-connections keyring entry into this
 * app's keyring schema (the original entries are left untouched). */
gboolean rc_import_from_gnome_connections (RcConnectionStore *store,
                                           RcImportResult    *result,
                                           GError           **error);

G_END_DECLS
