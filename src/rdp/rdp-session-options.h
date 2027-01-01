/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

typedef struct
{
  /* Connection */
  gchar *host;
  guint16 port;
  gchar *username;
  gchar *domain;
  gchar *password;

  /* Initial desktop size; must be even. Updated by layout requests later. */
  guint32 width;
  guint32 height;
  guint32 scale_percent;
  gboolean use_all_monitors;
  gboolean local_ime;
  gboolean resize_remote; /* TRUE: follow window; FALSE: fixed remote resolution */
  guint32 fixed_width;
  guint32 fixed_height;

  /* Channel options (used from milestone 4 on) */
  gboolean redirect_clipboard;
  gboolean audio_output;
  gboolean audio_input;
  gchar *drive_path;
} RcRdpOptions;

void rc_rdp_options_init (RcRdpOptions *options);
void rc_rdp_options_clear (RcRdpOptions *options);

G_END_DECLS
