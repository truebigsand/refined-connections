/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <adwaita.h>

#include "rdp/rdp-engine.h"

G_BEGIN_DECLS

#define RC_TYPE_SESSION_VIEW (rc_session_view_get_type ())
G_DECLARE_FINAL_TYPE (RcSessionView, rc_session_view, RC, SESSION_VIEW, GtkWidget)

RcSessionView *rc_session_view_new (const RcRdpOptions *options);

void rc_session_view_disconnect (RcSessionView *self);
void rc_session_view_reconnect (RcSessionView *self);
void rc_session_view_send_ctrl_alt_del (RcSessionView *self);

G_END_DECLS
