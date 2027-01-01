/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <glib.h>

#include "rdp/rdp-layout.h"

static void
test_even_rounding (void)
{
  g_assert_cmpuint (rc_rdp_round_even (1281, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION), ==, 1280);
  g_assert_cmpuint (rc_rdp_round_even (1280, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION), ==, 1280);
  g_assert_cmpuint (rc_rdp_round_even (1279, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION), ==, 1278);
  g_assert_cmpuint (rc_rdp_round_even (0, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION), ==, 200);
  g_assert_cmpuint (rc_rdp_round_even (-5, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION), ==, 200);
  g_assert_cmpuint (rc_rdp_round_even (199, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION), ==, 200);
  g_assert_cmpuint (rc_rdp_round_even (9000, RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION), ==, 8192);

  g_assert_cmpuint (rc_rdp_clamp_scale (50), ==, 100);
  g_assert_cmpuint (rc_rdp_clamp_scale (200), ==, 200);
  g_assert_cmpuint (rc_rdp_clamp_scale (900), ==, 500);
}

static void
test_single_layout (void)
{
  RcRdpLayout layout;

  rc_rdp_layout_single (&layout, 1281, 721, 200);
  g_assert_cmpuint (layout.n_monitors, ==, 1);
  g_assert_cmpuint (layout.monitors[0].width, ==, 1280);
  g_assert_cmpuint (layout.monitors[0].height, ==, 720);
  g_assert_cmpuint (layout.monitors[0].scale_percent, ==, 200);
  g_assert_cmpint (layout.monitors[0].x, ==, 0);
  g_assert_cmpint (layout.monitors[0].y, ==, 0);
  g_assert_true (layout.monitors[0].primary);
}

static void
test_should_send (void)
{
  RcRdpLayout a, b;

  rc_rdp_layout_single (&a, 1280, 720, 100);
  rc_rdp_layout_single (&b, 1281, 721, 100);

  g_assert_true (rc_rdp_layout_should_send (NULL, FALSE, &a));
  g_assert_false (rc_rdp_layout_should_send (&a, TRUE, &a));

  /* An odd window width normalizes to the same layout as its even neighbour. */
  g_assert_true (rc_rdp_layout_equal (&a, &b));
  g_assert_false (rc_rdp_layout_should_send (&a, TRUE, &b));

  /* Scale is part of the layout identity. */
  rc_rdp_layout_single (&b, 1280, 720, 200);
  g_assert_true (rc_rdp_layout_should_send (&a, TRUE, &b));
}

static void
test_resize_sequence_collapses (void)
{
  const int sequence[] = { 1281, 1280, 1281, 1282, 1281, 1280, 1281, 1279, 1281 };
  RcRdpLayout last, requested;
  gboolean has_last = FALSE;
  guint sends = 0;

  for (gsize i = 0; i < G_N_ELEMENTS (sequence); i++)
    {
      rc_rdp_layout_single (&requested, sequence[i], 720, 100);
      if (rc_rdp_layout_should_send (&last, has_last, &requested))
        {
          last = requested;
          has_last = TRUE;
          sends++;
        }
    }

  /* 1280, 1282, 1280, 1278, 1280 => 5 transitions. */
  g_assert_cmpuint (sends, ==, 5);
}

static void
test_steady_odd_width_never_resends (void)
{
  RcRdpLayout last, requested;

  rc_rdp_layout_single (&last, 1281, 721, 100);
  for (int i = 0; i < 100; i++)
    {
      rc_rdp_layout_single (&requested, 1281, 721, 100);
      g_assert_false (rc_rdp_layout_should_send (&last, TRUE, &requested));
    }
}

static void
test_normalize (void)
{
  RcRdpLayout layout = { 0 };

  rc_rdp_layout_normalize (&layout);
  g_assert_cmpuint (layout.n_monitors, ==, 1);
  g_assert_cmpuint (layout.monitors[0].width, ==, RC_RDP_MIN_DIMENSION);

  layout.n_monitors = 2;
  layout.monitors[0].x = 1921;
  layout.monitors[0].y = 3;
  layout.monitors[0].width = 1729;
  layout.monitors[0].height = 1081;
  layout.monitors[0].scale_percent = 50;
  layout.monitors[1].x = 0;
  layout.monitors[1].y = 0;
  layout.monitors[1].width = 1919;
  layout.monitors[1].height = 1079;
  layout.monitors[1].scale_percent = 200;

  rc_rdp_layout_normalize (&layout);
  g_assert_cmpint (layout.monitors[0].x, ==, 1920);
  g_assert_cmpint (layout.monitors[0].y, ==, 2);
  g_assert_cmpuint (layout.monitors[0].width, ==, 1728);
  g_assert_cmpuint (layout.monitors[0].height, ==, 1080);
  g_assert_cmpuint (layout.monitors[0].scale_percent, ==, 100);
  g_assert_cmpuint (layout.monitors[1].width, ==, 1918);
  g_assert_cmpuint (layout.monitors[1].height, ==, 1078);
  g_assert_cmpuint (layout.monitors[1].scale_percent, ==, 200);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/layout/even-rounding", test_even_rounding);
  g_test_add_func ("/layout/single", test_single_layout);
  g_test_add_func ("/layout/should-send", test_should_send);
  g_test_add_func ("/layout/resize-sequence", test_resize_sequence_collapses);
  g_test_add_func ("/layout/steady-odd-width", test_steady_odd_width_never_resends);
  g_test_add_func ("/layout/normalize", test_normalize);

  return g_test_run ();
}
