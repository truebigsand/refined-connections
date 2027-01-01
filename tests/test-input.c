/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <glib.h>

#include "rdp/rdp-input.h"

static void
test_gdk_keycodes (void)
{
  /* GDK keycodes are evdev + 8 on both Wayland and X11. */
  g_assert_cmpuint (rc_rdp_scancode_from_gdk_keycode (30 + 8), ==, 0x1e);  /* A */
  g_assert_cmpuint (rc_rdp_scancode_from_gdk_keycode (16 + 8), ==, 0x10);  /* Q */
  g_assert_cmpuint (rc_rdp_scancode_from_gdk_keycode (57 + 8), ==, 0x39);  /* Space */
  g_assert_cmpuint (rc_rdp_scancode_from_gdk_keycode (97 + 8), ==, 0x1d | RC_RDP_SCANCODE_EXTENDED); /* RightCtrl */
  g_assert_cmpuint (rc_rdp_scancode_from_gdk_keycode (111 + 8), ==, 0x53 | RC_RDP_SCANCODE_EXTENDED); /* Delete */
  g_assert_cmpuint (rc_rdp_scancode_from_gdk_keycode (8), ==, 0);
  g_assert_cmpuint (rc_rdp_scancode_from_gdk_keycode (0), ==, 0);
}

static void
test_basic_keys (void)
{
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (1), ==, 0x01);   /* Esc */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (16), ==, 0x10);  /* Q */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (30), ==, 0x1e);  /* A */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (57), ==, 0x39);  /* Space */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (59), ==, 0x3b);  /* F1 */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (68), ==, 0x44);  /* F10 */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (86), ==, 0x57);  /* F11 */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (87), ==, 0x58);  /* F12 */
}

static void
test_extended_keys (void)
{
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (97), ==, 0x1d | RC_RDP_SCANCODE_EXTENDED);  /* RightCtrl */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (100), ==, 0x38 | RC_RDP_SCANCODE_EXTENDED); /* RightAlt */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (103), ==, 0x48 | RC_RDP_SCANCODE_EXTENDED); /* Up */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (105), ==, 0x4b | RC_RDP_SCANCODE_EXTENDED); /* Left */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (106), ==, 0x4d | RC_RDP_SCANCODE_EXTENDED); /* Right */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (108), ==, 0x50 | RC_RDP_SCANCODE_EXTENDED); /* Down */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (111), ==, 0x53 | RC_RDP_SCANCODE_EXTENDED); /* Delete */
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (125), ==, 0x5b | RC_RDP_SCANCODE_EXTENDED); /* LeftMeta */
}

static void
test_unmapped_keys (void)
{
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (0), ==, 0);
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (250), ==, 0);
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (0x300), ==, 0);
  g_assert_cmpuint (rc_rdp_scancode_from_evdev (G_MAXUINT), ==, 0);
}

static void
test_no_duplicate_mappings (void)
{
  GHashTable *seen = g_hash_table_new (g_direct_hash, g_direct_equal);

  for (guint code = 0; code < 0x300; code++)
    {
      guint16 scancode = rc_rdp_scancode_from_evdev (code);

      if (scancode == 0)
        continue;

      if (g_hash_table_contains (seen, GUINT_TO_POINTER (scancode)))
        g_error ("duplicate scancode 0x%x at evdev %u", scancode, code);
      g_hash_table_add (seen, GUINT_TO_POINTER (scancode));
    }

  g_hash_table_unref (seen);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);

  g_test_add_func ("/input/gdk-keycodes", test_gdk_keycodes);
  g_test_add_func ("/input/basic", test_basic_keys);
  g_test_add_func ("/input/extended", test_extended_keys);
  g_test_add_func ("/input/unmapped", test_unmapped_keys);
  g_test_add_func ("/input/unique", test_no_duplicate_mappings);

  return g_test_run ();
}
