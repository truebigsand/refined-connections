/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

#include "rc-connection.h"

G_BEGIN_DECLS

#define RC_CONNECTION_STORE_FILE "connections.ini"

typedef struct _RcConnectionStore RcConnectionStore;

RcConnectionStore *rc_connection_store_new (void);
RcConnectionStore *rc_connection_store_new_for_path (const gchar *path);
void rc_connection_store_free (RcConnectionStore *store);

guint rc_connection_store_get_count (RcConnectionStore *store);
RcConnection *rc_connection_store_get (RcConnectionStore *store, guint index);
RcConnection *rc_connection_store_find (RcConnectionStore *store, const gchar *id);

gboolean rc_connection_store_save (RcConnectionStore *store,
                                   const RcConnection *conn,
                                   GError **error);
gboolean rc_connection_store_remove (RcConnectionStore *store,
                                     const gchar *id,
                                     GError **error);

G_DEFINE_AUTOPTR_CLEANUP_FUNC (RcConnectionStore, rc_connection_store_free)

G_END_DECLS
