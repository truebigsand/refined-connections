/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <gdk/gdk.h>
#include <glib.h>

#include "rdp/rdp-layout.h"

G_BEGIN_DECLS

typedef struct
{
  GdkMonitor *monitor; /* ref owned by the array */
  gint32 x;
  gint32 y;
  guint32 width; /* remote pixels, even */
  guint32 height;
  guint32 scale_percent;
  gboolean primary;
} RcMonitorEntry;

/* Builds a layout containing every active local monitor, arranged in a
 * horizontal row when their logical origins share a Y coordinate, a vertical
 * column when they share an X coordinate, and row-major otherwise.
 * primary_monitor marks the primary remote monitor (falling back to the
 * first monitor). Returns a GPtrArray of RcMonitorEntry (free with
 * g_ptr_array_unref) or NULL when the display has no monitors. */
GPtrArray *rc_monitor_layout_all (GdkDisplay *display,
                                  GdkMonitor *primary_monitor,
                                  RcRdpLayout *layout_out);

G_END_DECLS
