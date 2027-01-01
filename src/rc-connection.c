/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "rc-connection.h"

RcConnection *
rc_connection_new (void)
{
  RcConnection *conn = g_new0 (RcConnection, 1);

  conn->port = 3389;
  conn->remember_password = FALSE;
  conn->use_all_monitors = FALSE;
  conn->audio_output = TRUE;
  conn->audio_input = FALSE;
  conn->input_mode = g_strdup ("remote");
  conn->scale_mode = g_strdup ("follow");
  conn->fixed_resolution = g_strdup ("1920x1080");

  return conn;
}

RcConnection *
rc_connection_copy (const RcConnection *src)
{
  RcConnection *conn;

  if (src == NULL)
    return NULL;

  conn = rc_connection_new ();
  g_free (conn->id);
  g_free (conn->name);
  g_free (conn->host);
  g_free (conn->username);
  g_free (conn->domain);
  g_free (conn->drive_path);
  g_free (conn->input_mode);
  g_free (conn->scale_mode);
  g_free (conn->fixed_resolution);

  conn->id = g_strdup (src->id);
  conn->name = g_strdup (src->name);
  conn->host = g_strdup (src->host);
  conn->port = src->port != 0 ? src->port : 3389;
  conn->username = g_strdup (src->username);
  conn->domain = g_strdup (src->domain);
  conn->remember_password = src->remember_password;
  conn->use_all_monitors = src->use_all_monitors;
  conn->audio_output = src->audio_output;
  conn->audio_input = src->audio_input;
  conn->drive_path = g_strdup (src->drive_path);
  conn->input_mode = g_strdup (src->input_mode != NULL ? src->input_mode : "remote");
  conn->scale_mode = g_strdup (src->scale_mode != NULL ? src->scale_mode : "follow");
  conn->fixed_resolution = g_strdup (src->fixed_resolution != NULL ? src->fixed_resolution : "1920x1080");

  return conn;
}

void
rc_connection_free (RcConnection *conn)
{
  if (conn == NULL)
    return;

  g_free (conn->id);
  g_free (conn->name);
  g_free (conn->host);
  g_free (conn->username);
  g_free (conn->domain);
  g_free (conn->drive_path);
  g_free (conn->input_mode);
  g_free (conn->scale_mode);
  g_free (conn->fixed_resolution);
  g_free (conn);
}

const gchar *
rc_connection_get_display_name (const RcConnection *conn)
{
  g_return_val_if_fail (conn != NULL, "");

  if (conn->name != NULL && conn->name[0] != '\0')
    return conn->name;
  if (conn->host != NULL && conn->host[0] != '\0')
    return conn->host;

  return "";
}
