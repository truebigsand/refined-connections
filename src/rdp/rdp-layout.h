/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

#define RC_RDP_MAX_MONITORS 8
#define RC_RDP_MIN_DIMENSION 200
#define RC_RDP_MAX_DIMENSION 8192
#define RC_RDP_MIN_SCALE 100
#define RC_RDP_MAX_SCALE 500

typedef struct
{
  gint32 x;
  gint32 y;
  guint32 width;
  guint32 height;
  guint32 scale_percent;
  gboolean primary;
} RcRdpMonitorLayout;

typedef struct
{
  guint n_monitors;
  RcRdpMonitorLayout monitors[RC_RDP_MAX_MONITORS];
} RcRdpLayout;

guint32 rc_rdp_round_even (gint dimension, guint32 min_value, guint32 max_value);
guint32 rc_rdp_clamp_scale (gint scale_percent);

void rc_rdp_layout_single (RcRdpLayout *layout,
                           gint         width,
                           gint         height,
                           gint         scale_percent);
void rc_rdp_layout_normalize (RcRdpLayout *layout);
gboolean rc_rdp_layout_equal (const RcRdpLayout *a, const RcRdpLayout *b);
gboolean rc_rdp_layout_should_send (const RcRdpLayout *last_sent,
                                    gboolean           has_last_sent,
                                    const RcRdpLayout *requested);
gchar *rc_rdp_layout_to_string (const RcRdpLayout *layout);

G_END_DECLS
