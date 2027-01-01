/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <adwaita.h>

#include "rc-connection.h"

G_BEGIN_DECLS

#define RC_TYPE_CONNECT_DIALOG (rc_connect_dialog_get_type ())
G_DECLARE_FINAL_TYPE (RcConnectDialog, rc_connect_dialog, RC, CONNECT_DIALOG, AdwDialog)

/* New connection: primary button is "Connect" and "accepted" means
 * save-and-connect. Edit: primary button is "Save"; the password row starts
 * empty and means "keep the stored password" when left blank. */
RcConnectDialog *rc_connect_dialog_new (void);
RcConnectDialog *rc_connect_dialog_new_for_edit (const RcConnection *connection);
gboolean rc_connect_dialog_is_edit (RcConnectDialog *self);

const gchar *rc_connect_dialog_get_name (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_host (RcConnectDialog *self);
guint16      rc_connect_dialog_get_port (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_username (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_password (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_domain (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_drive_path (RcConnectDialog *self);
gboolean     rc_connect_dialog_get_remember_password (RcConnectDialog *self);
gboolean     rc_connect_dialog_get_audio_output (RcConnectDialog *self);
gboolean     rc_connect_dialog_get_audio_input (RcConnectDialog *self);
gboolean     rc_connect_dialog_get_use_all_monitors (RcConnectDialog *self);
gboolean     rc_connect_dialog_get_local_ime (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_scale_mode (RcConnectDialog *self);
const gchar *rc_connect_dialog_get_fixed_resolution (RcConnectDialog *self);

/* Copies the dialog's edited fields into conn (host, name, port, username,
 * domain, remember/audio flags). Password is handled by the caller. */
void rc_connect_dialog_fill_connection (RcConnectDialog *self,
                                        RcConnection    *conn);

G_END_DECLS
