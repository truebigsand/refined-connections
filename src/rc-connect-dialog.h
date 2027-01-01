/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

#define RC_TYPE_CONNECT_DIALOG (rc_connect_dialog_get_type ())
G_DECLARE_FINAL_TYPE (RcConnectDialog, rc_connect_dialog, RC, CONNECT_DIALOG, AdwDialog)

RcConnectDialog *rc_connect_dialog_new (void);

const gchar *rc_connect_dialog_get_host (RcConnectDialog *self);
guint16      rc_connect_dialog_get_port (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_username (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_password (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_domain (RcConnectDialog *self);

G_END_DECLS
