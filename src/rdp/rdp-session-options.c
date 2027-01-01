/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <string.h>

#include "rdp-session-options.h"

void
rc_rdp_options_init (RcRdpOptions *options)
{
  memset (options, 0, sizeof (*options));
  options->port = 3389;
  options->width = 1920;
  options->height = 1080;
  options->scale_percent = 100;
  options->redirect_clipboard = TRUE;
  options->audio_output = TRUE;
  options->audio_input = FALSE;
  options->use_all_monitors = FALSE;
  options->local_ime = FALSE;
  options->resize_remote = TRUE;
  options->fixed_width = 1920;
  options->fixed_height = 1080;
}

void
rc_rdp_options_clear (RcRdpOptions *options)
{
  if (options == NULL)
    return;

  g_clear_pointer (&options->host, g_free);
  g_clear_pointer (&options->username, g_free);
  g_clear_pointer (&options->domain, g_free);
  g_clear_pointer (&options->password, g_free);
  g_clear_pointer (&options->drive_path, g_free);
}
