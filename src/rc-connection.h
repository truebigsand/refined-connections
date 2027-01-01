/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

typedef struct
{
  gchar *id;
  gchar *name;
  gchar *host;
  guint16 port;
  gchar *username;
  gchar *domain;
  gboolean remember_password;
  gboolean use_all_monitors;
  gboolean audio_output;
  gboolean audio_input;
  gchar *drive_path;
  gchar *input_mode; /* "remote" (default) or "local" */
  gchar *scale_mode; /* "follow" (default) or "fixed" */
  gchar *fixed_resolution; /* "WIDTHxHEIGHT" when scale_mode is fixed */
} RcConnection;

RcConnection *rc_connection_new (void);
RcConnection *rc_connection_copy (const RcConnection *conn);
void rc_connection_free (RcConnection *conn);

const gchar *rc_connection_get_display_name (const RcConnection *conn);

G_DEFINE_AUTOPTR_CLEANUP_FUNC (RcConnection, rc_connection_free)

G_END_DECLS
