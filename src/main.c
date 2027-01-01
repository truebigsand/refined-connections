/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>
#include <locale.h>

#include "rc-application.h"

int
main (int argc, char **argv)
{
  const char *localedir;
  g_autoptr (RcApplication) app = NULL;

  setlocale (LC_ALL, "");

  /* RC_LOCALEDIR lets uninstalled builds find compiled translations. */
  localedir = g_getenv ("RC_LOCALEDIR");
  if (localedir == NULL)
    localedir = LOCALEDIR;

  bindtextdomain (GETTEXT_PACKAGE, localedir);
  bind_textdomain_codeset (GETTEXT_PACKAGE, "UTF-8");
  textdomain (GETTEXT_PACKAGE);

  app = rc_application_new ();

  return g_application_run (G_APPLICATION (app), argc, argv);
}
