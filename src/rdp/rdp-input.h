/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* Bit set in an RDP scancode for extended (E0-prefixed) keys. */
#define RC_RDP_SCANCODE_EXTENDED 0x0100

/* Scancodes used for synthesized control sequences (set 1). */
#define RC_RDP_SCANCODE_LCTRL 0x001d
#define RC_RDP_SCANCODE_LALT 0x0038
#define RC_RDP_SCANCODE_DELETE (0x0053 | RC_RDP_SCANCODE_EXTENDED)

guint16 rc_rdp_scancode_from_evdev (guint evdev_keycode);
/* GDK reports X11-style keycodes (evdev + 8) on both Wayland and X11. */
guint16 rc_rdp_scancode_from_gdk_keycode (guint gdk_keycode);

G_END_DECLS
