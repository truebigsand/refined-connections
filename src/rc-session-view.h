/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <adwaita.h>

#include "rdp/rdp-engine.h"

G_BEGIN_DECLS

#define RC_TYPE_SESSION_VIEW (rc_session_view_get_type ())
G_DECLARE_FINAL_TYPE (RcSessionView, rc_session_view, RC, SESSION_VIEW, GtkWidget)

RcSessionView *rc_session_view_new (const RcRdpOptions *options);
/* Secondary view for another local monitor: shares the engine, does not own
 * it and only renders the given region (remote pixels). */
RcSessionView *rc_session_view_new_secondary (RcRdpEngine *engine,
                                              gint32       x,
                                              gint32       y,
                                              guint32      width,
                                              guint32      height);

void rc_session_view_disconnect (RcSessionView *self);
void rc_session_view_reconnect (RcSessionView *self);
void rc_session_view_send_ctrl_alt_del (RcSessionView *self);

void rc_session_view_set_multi_mode (RcSessionView *self, gboolean multi);
void rc_session_view_set_region (RcSessionView *self,
                                 gint32         x,
                                 gint32         y,
                                 guint32        width,
                                 guint32        height);
void rc_session_view_request_single_layout (RcSessionView *self);
RcRdpEngine *rc_session_view_get_engine (RcSessionView *self);
gboolean rc_session_view_get_resize_remote (RcSessionView *self);

void rc_session_view_set_local_ime (RcSessionView *self, gboolean enabled);
gboolean rc_session_view_get_local_ime (RcSessionView *self);

G_END_DECLS
