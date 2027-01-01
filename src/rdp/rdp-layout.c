/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <string.h>

#include "rdp-layout.h"

guint32
rc_rdp_round_even (gint     dimension,
                   guint32  min_value,
                   guint32  max_value)
{
  guint32 value;

  if (dimension <= 0)
    return min_value;

  value = (guint32) dimension;
  if (value < min_value)
    value = min_value;
  if (value > max_value)
    value = max_value;

  /* Remote desktop widths/heights must be even. Round down so a window that
   * is one pixel wider than its normalized layout (e.g. 1281) maps to the
   * same value (1280) as its even neighbour and never triggers a resize loop. */
  value &= ~1u;
  if (value < min_value)
    value = min_value;

  return value;
}

guint32
rc_rdp_clamp_scale (gint scale_percent)
{
  gint value = scale_percent;

  if (value < RC_RDP_MIN_SCALE)
    value = RC_RDP_MIN_SCALE;
  if (value > RC_RDP_MAX_SCALE)
    value = RC_RDP_MAX_SCALE;

  return (guint32) value;
}

void
rc_rdp_layout_single (RcRdpLayout *layout,
                      gint         width,
                      gint         height,
                      gint         scale_percent)
{
  g_return_if_fail (layout != NULL);

  memset (layout, 0, sizeof (*layout));
  layout->n_monitors = 1;
  layout->monitors[0].x = 0;
  layout->monitors[0].y = 0;
  layout->monitors[0].width = rc_rdp_round_even (width, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
  layout->monitors[0].height = rc_rdp_round_even (height, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
  layout->monitors[0].scale_percent = rc_rdp_clamp_scale (scale_percent);
  layout->monitors[0].primary = TRUE;
}

void
rc_rdp_layout_normalize (RcRdpLayout *layout)
{
  g_return_if_fail (layout != NULL);

  if (layout->n_monitors > RC_RDP_MAX_MONITORS)
    layout->n_monitors = RC_RDP_MAX_MONITORS;

  for (guint i = 0; i < layout->n_monitors; i++)
    {
      RcRdpMonitorLayout *m = &layout->monitors[i];

      m->width = rc_rdp_round_even ((gint) m->width, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
      m->height = rc_rdp_round_even ((gint) m->height, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
      m->scale_percent = rc_rdp_clamp_scale ((gint) m->scale_percent);
      /* Positions are rounded down to even values as well so that a
       * one-pixel jitter in a multi-monitor layout cannot bounce. */
      m->x &= ~1;
      m->y &= ~1;
    }

  if (layout->n_monitors == 0)
    rc_rdp_layout_single (layout, RC_RDP_MIN_DIMENSION, RC_RDP_MIN_DIMENSION, 100);
}

gboolean
rc_rdp_layout_equal (const RcRdpLayout *a,
                     const RcRdpLayout *b)
{
  g_return_val_if_fail (a != NULL, FALSE);
  g_return_val_if_fail (b != NULL, FALSE);

  if (a->n_monitors != b->n_monitors)
    return FALSE;

  for (guint i = 0; i < a->n_monitors; i++)
    {
      const RcRdpMonitorLayout *ma = &a->monitors[i];
      const RcRdpMonitorLayout *mb = &b->monitors[i];

      if (ma->x != mb->x || ma->y != mb->y ||
          ma->width != mb->width || ma->height != mb->height ||
          ma->scale_percent != mb->scale_percent ||
          (!!ma->primary) != (!!mb->primary))
        return FALSE;
    }

  return TRUE;
}

gboolean
rc_rdp_layout_should_send (const RcRdpLayout *last_sent,
                           gboolean           has_last_sent,
                           const RcRdpLayout *requested)
{
  g_return_val_if_fail (requested != NULL, FALSE);

  if (requested->n_monitors == 0)
    return FALSE;
  if (!has_last_sent || last_sent == NULL)
    return TRUE;

  return !rc_rdp_layout_equal (last_sent, requested);
}

gchar *
rc_rdp_layout_to_string (const RcRdpLayout *layout)
{
  GString *str;

  g_return_val_if_fail (layout != NULL, NULL);

  str = g_string_new (NULL);
  for (guint i = 0; i < layout->n_monitors; i++)
    {
      const RcRdpMonitorLayout *m = &layout->monitors[i];

      if (i > 0)
        g_string_append (str, ", ");
      g_string_append_printf (str, "%dx%d@%u%%%s+%d+%d",
                              m->width, m->height, m->scale_percent,
                              m->primary ? "!" : "", m->x, m->y);
    }
  if (str->len == 0)
    g_string_append (str, "(empty)");

  return g_string_free (str, FALSE);
}
