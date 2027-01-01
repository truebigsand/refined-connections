/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "rdp-input.h"

#define EXT RC_RDP_SCANCODE_EXTENDED

/* Linux evdev keycodes (linux/input-event-codes.h) to PC/AT set 1 scancodes.
 * Extended keys carry RC_RDP_SCANCODE_EXTENDED; positions are layout
 * independent, the remote system applies its own keyboard layout. */
static const guint16 evdev_to_scancode[0x300] = {
  [1] = 0x01,          /* Esc */
  [2] = 0x02,          /* 1 */
  [3] = 0x03,          /* 2 */
  [4] = 0x04,          /* 3 */
  [5] = 0x05,          /* 4 */
  [6] = 0x06,          /* 5 */
  [7] = 0x07,          /* 6 */
  [8] = 0x08,          /* 7 */
  [9] = 0x09,          /* 8 */
  [10] = 0x0a,         /* 9 */
  [11] = 0x0b,         /* 0 */
  [12] = 0x0c,         /* minus */
  [13] = 0x0d,         /* equal */
  [14] = 0x0e,         /* Backspace */
  [15] = 0x0f,         /* Tab */
  [16] = 0x10,         /* Q */
  [17] = 0x11,         /* W */
  [18] = 0x12,         /* E */
  [19] = 0x13,         /* R */
  [20] = 0x14,         /* T */
  [21] = 0x15,         /* Y */
  [22] = 0x16,         /* U */
  [23] = 0x17,         /* I */
  [24] = 0x18,         /* O */
  [25] = 0x19,         /* P */
  [26] = 0x1a,         /* leftbrace */
  [27] = 0x1b,         /* rightbrace */
  [28] = 0x1c,         /* Enter */
  [29] = 0x1d,         /* LeftCtrl */
  [30] = 0x1e,         /* A */
  [31] = 0x1f,         /* S */
  [32] = 0x20,         /* D */
  [33] = 0x21,         /* F */
  [34] = 0x22,         /* G */
  [35] = 0x23,         /* H */
  [36] = 0x24,         /* J */
  [37] = 0x25,         /* K */
  [38] = 0x26,         /* L */
  [39] = 0x27,         /* semicolon */
  [40] = 0x28,         /* apostrophe */
  [41] = 0x29,         /* grave */
  [42] = 0x2a,         /* LeftShift */
  [43] = 0x2b,         /* backslash */
  [44] = 0x2c,         /* Z */
  [45] = 0x2d,         /* X */
  [46] = 0x2e,         /* C */
  [47] = 0x2f,         /* V */
  [48] = 0x30,         /* B */
  [49] = 0x31,         /* N */
  [50] = 0x32,         /* M */
  [51] = 0x33,         /* comma */
  [52] = 0x34,         /* dot */
  [53] = 0x35,         /* slash */
  [54] = 0x36,         /* RightShift */
  [55] = 0x37,         /* KPasterisk */
  [56] = 0x38,         /* LeftAlt */
  [57] = 0x39,         /* Space */
  [58] = 0x3a,         /* CapsLock */
  [59] = 0x3b,         /* F1 */
  [60] = 0x3c,         /* F2 */
  [61] = 0x3d,         /* F3 */
  [62] = 0x3e,         /* F4 */
  [63] = 0x3f,         /* F5 */
  [64] = 0x40,         /* F6 */
  [65] = 0x41,         /* F7 */
  [66] = 0x42,         /* F8 */
  [67] = 0x43,         /* F9 */
  [68] = 0x44,         /* F10 */
  [69] = 0x45,         /* NumLock */
  [70] = 0x46,         /* ScrollLock */
  [71] = 0x47,         /* KP7 */
  [72] = 0x48,         /* KP8 */
  [73] = 0x49,         /* KP9 */
  [74] = 0x4a,         /* KPminus */
  [75] = 0x4b,         /* KP4 */
  [76] = 0x4c,         /* KP5 */
  [77] = 0x4d,         /* KP6 */
  [78] = 0x4e,         /* KPplus */
  [79] = 0x4f,         /* KP1 */
  [80] = 0x50,         /* KP2 */
  [81] = 0x51,         /* KP3 */
  [82] = 0x52,         /* KP0 */
  [83] = 0x53,         /* KPdot */
  [85] = 0x56,         /* 102nd (ISO) */
  [86] = 0x57,         /* F11 */
  [87] = 0x58,         /* F12 */
  [96] = 0x1c | EXT,   /* KPenter */
  [97] = 0x1d | EXT,   /* RightCtrl */
  [98] = 0x35 | EXT,   /* KPslash */
  [99] = 0x37 | EXT,   /* SysRq / PrintScreen */
  [100] = 0x38 | EXT,  /* RightAlt */
  [102] = 0x47 | EXT,  /* Home */
  [103] = 0x48 | EXT,  /* Up */
  [104] = 0x49 | EXT,  /* PageUp */
  [105] = 0x4b | EXT,  /* Left */
  [106] = 0x4d | EXT,  /* Right */
  [107] = 0x4f | EXT,  /* End */
  [108] = 0x50 | EXT,  /* Down */
  [109] = 0x51 | EXT,  /* PageDown */
  [110] = 0x52 | EXT,  /* Insert */
  [111] = 0x53 | EXT,  /* Delete */
  [113] = 0x20 | EXT,  /* Mute */
  [114] = 0x2e | EXT,  /* VolumeDown */
  [115] = 0x30 | EXT,  /* VolumeUp */
  [119] = 0x45 | EXT,  /* Pause (best effort, E1-prefixed key) */
  [125] = 0x5b | EXT,  /* LeftMeta */
  [126] = 0x5c | EXT,  /* RightMeta */
  [127] = 0x5d | EXT,  /* Compose / Menu */
};

guint16
rc_rdp_scancode_from_evdev (guint evdev_keycode)
{
  if (evdev_keycode >= G_N_ELEMENTS (evdev_to_scancode))
    return 0;

  return evdev_to_scancode[evdev_keycode];
}

guint16
rc_rdp_scancode_from_gdk_keycode (guint gdk_keycode)
{
  if (gdk_keycode <= 8)
    return 0;

  return rc_rdp_scancode_from_evdev (gdk_keycode - 8);
}
