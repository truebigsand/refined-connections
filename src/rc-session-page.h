/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <adwaita.h>

#include "rdp/rdp-session-options.h"

G_BEGIN_DECLS

typedef void (*RcSessionPageCloseFunc) (GtkWidget *page, gpointer user_data);

/* Returns a GtkOverlay containing the session view, toolbar and status page. */
GtkWidget *rc_session_page_new (const RcRdpOptions *options, const gchar *title);
const gchar *rc_session_page_get_title (GtkWidget *page);

/* Invoked when the user clicks Disconnect/Close inside the page. Without a
 * handler the session is merely disconnected. */
void rc_session_page_set_close_handler (GtkWidget              *page,
                                        RcSessionPageCloseFunc  func,
                                        gpointer                user_data,
                                        GDestroyNotify          destroy);

/* Stops the RDP session; called by the window before destroying the tab. */
void rc_session_page_close (GtkWidget *page);
void rc_session_page_set_connection_id (GtkWidget *page, const gchar *connection_id);
const gchar *rc_session_page_get_connection_id (GtkWidget *page);

G_END_DECLS
