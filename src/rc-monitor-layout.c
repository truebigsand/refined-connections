/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <math.h>

#include <string.h>

#include "rc-monitor-layout.h"

typedef struct
{
  GdkMonitor *monitor;
  gint lx, ly, lw, lh;
  guint32 width, height;
  guint32 scale_percent;
} MonitorTemp;

static gint
monitor_temp_compare (gconstpointer a,
                      gconstpointer b)
{
  const MonitorTemp *ma = a;
  const MonitorTemp *mb = b;

  if (ma->ly != mb->ly)
    return ma->ly < mb->ly ? -1 : 1;
  if (ma->lx != mb->lx)
    return ma->lx < mb->lx ? -1 : 1;

  return 0;
}

GPtrArray *
rc_monitor_layout_all (GdkDisplay  *display,
                       GdkMonitor  *primary_monitor,
                       RcRdpLayout *layout_out)
{
  g_autoptr (GListModel) monitors = NULL;
  GPtrArray *entries;
  MonitorTemp *temps;
  guint n;
  gboolean horizontal = TRUE;
  gboolean vertical = TRUE;
  gint32 cursor = 0;
  gboolean primary_found = FALSE;

  g_return_val_if_fail (display != NULL, NULL);
  g_return_val_if_fail (layout_out != NULL, NULL);

  monitors = gdk_display_get_monitors (display);
  n = monitors != NULL ? g_list_model_get_n_items (monitors) : 0;
  if (n == 0)
    return NULL;
  if (n > RC_RDP_MAX_MONITORS)
    n = RC_RDP_MAX_MONITORS;

  temps = g_new0 (MonitorTemp, n);
  for (guint i = 0; i < n; i++)
    {
      GdkRectangle rect;
      gdouble scale;

      temps[i].monitor = g_list_model_get_item (monitors, i);
      gdk_monitor_get_geometry (temps[i].monitor, &rect);
      scale = gdk_monitor_get_scale (temps[i].monitor);
      if (scale < 1.0)
        scale = 1.0;

      temps[i].lx = rect.x;
      temps[i].ly = rect.y;
      temps[i].lw = rect.width;
      temps[i].lh = rect.height;
      temps[i].width = rc_rdp_round_even ((gint) lround (rect.width * scale),
                                           RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
      temps[i].height = rc_rdp_round_even ((gint) lround (rect.height * scale),
                                            RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
      temps[i].scale_percent = rc_rdp_clamp_scale ((gint) lround (scale * 100.0));
    }

  for (guint i = 1; i < n; i++)
    {
      if (temps[i].ly != temps[0].ly)
        horizontal = FALSE;
      if (temps[i].lx != temps[0].lx)
        vertical = FALSE;
    }

  qsort (temps, n, sizeof (MonitorTemp), monitor_temp_compare);

  layout_out->n_monitors = n;
  memset (layout_out->monitors, 0, sizeof (layout_out->monitors));

  entries = g_ptr_array_new_with_free_func (g_object_unref);
  for (guint i = 0; i < n; i++)
    {
      RcMonitorEntry *entry = g_new0 (RcMonitorEntry, 1);
      RcRdpMonitorLayout *m = &layout_out->monitors[i];

      entry->monitor = g_object_ref (temps[i].monitor);
      entry->width = temps[i].width;
      entry->height = temps[i].height;
      entry->scale_percent = temps[i].scale_percent;
      entry->primary = (primary_monitor != NULL && temps[i].monitor == primary_monitor) ||
                       (primary_monitor == NULL && i == 0);
      if (entry->primary)
        primary_found = TRUE;

      if (horizontal)
        {
          entry->x = cursor;
          entry->y = 0;
          cursor += (gint32) entry->width;
        }
      else if (vertical)
        {
          entry->x = 0;
          entry->y = cursor;
          cursor += (gint32) entry->height;
        }
      else
        {
          entry->x = cursor;
          entry->y = 0;
          cursor += (gint32) entry->width;
        }

      m->x = entry->x;
      m->y = entry->y;
      m->width = entry->width;
      m->height = entry->height;
      m->scale_percent = entry->scale_percent;
      m->primary = entry->primary;

      g_ptr_array_add (entries, entry);
    }

  if (!primary_found)
    {
      RcMonitorEntry *first = g_ptr_array_index (entries, 0);

      first->primary = TRUE;
      layout_out->monitors[0].primary = TRUE;
    }

  for (guint i = 0; i < n; i++)
    g_object_unref (temps[i].monitor);
  g_free (temps);

  return entries;
}
