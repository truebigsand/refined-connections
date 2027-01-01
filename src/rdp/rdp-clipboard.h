/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <glib.h>
#include <freerdp/client/cliprdr.h>

G_BEGIN_DECLS

typedef struct _RcRdpClipboard RcRdpClipboard;

/* All callbacks and functions in this module run on the RDP worker thread. */

typedef void (*RcRdpClipboardTextFunc) (const gchar *text, gpointer user_data);
typedef void (*RcRdpClipboardFilesFunc) (gchar **paths, gpointer user_data);

RcRdpClipboard *rc_rdp_clipboard_new (RcRdpClipboardTextFunc   text_func,
                                      RcRdpClipboardFilesFunc  files_func,
                                      gpointer                 user_data);
void rc_rdp_clipboard_free (RcRdpClipboard *cb);

void rc_rdp_clipboard_channel_connected (RcRdpClipboard      *cb,
                                         CliprdrClientContext *cliprdr);
void rc_rdp_clipboard_channel_disconnected (RcRdpClipboard *cb);
void rc_rdp_clipboard_reset (RcRdpClipboard *cb);

/* Local clipboard content changed. text may be NULL/empty; files is a
 * NULL-terminated array of absolute paths (only regular files are kept). */
void rc_rdp_clipboard_set_local (RcRdpClipboard *cb,
                                 const gchar    *text,
                                 gchar * const  *files);

G_END_DECLS
