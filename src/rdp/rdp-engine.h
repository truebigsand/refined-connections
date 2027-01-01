/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <gio/gio.h>
#include <glib-object.h>

#include "rdp-layout.h"
#include "rdp-session-options.h"

G_BEGIN_DECLS

#define RC_TYPE_RDP_ENGINE (rc_rdp_engine_get_type ())
G_DECLARE_FINAL_TYPE (RcRdpEngine, rc_rdp_engine, RC, RDP_ENGINE, GObject)

typedef enum
{
  RC_RDP_ENGINE_STATE_DISCONNECTED = 0,
  RC_RDP_ENGINE_STATE_CONNECTING,
  RC_RDP_ENGINE_STATE_CONNECTED,
} RcRdpEngineState;

typedef enum
{
  RC_RDP_CERT_REJECT = 0,
  RC_RDP_CERT_ACCEPT_STORE = 1,
  RC_RDP_CERT_ACCEPT_ONCE = 2,
} RcRdpCertDecision;

typedef enum
{
  RC_RDP_ERROR_NONE = 0,
  RC_RDP_ERROR_CONNECT_FAILED,
  RC_RDP_ERROR_AUTH_FAILED,
  RC_RDP_ERROR_CERTIFICATE,
  RC_RDP_ERROR_DISCONNECTED,
  RC_RDP_ERROR_CANCELLED,
  RC_RDP_ERROR_OTHER,
} RcRdpError;

typedef struct
{
  gchar *host;
  guint16 port;
  gchar *common_name;
  gchar *subject;
  gchar *issuer;
  gchar *fingerprint;
  gboolean changed;
  gchar *old_subject;
  gchar *old_issuer;
  gchar *old_fingerprint;
  guint flags;
} RcRdpCertInfo;

#define RC_TYPE_RDP_CERT_INFO (rc_rdp_cert_info_get_type ())
GType rc_rdp_cert_info_get_type (void);
RcRdpCertInfo *rc_rdp_cert_info_copy (const RcRdpCertInfo *info);
void rc_rdp_cert_info_free (RcRdpCertInfo *info);

typedef struct
{
  guint width;
  guint height;
  guint stride;
  GBytes *pixels; /* GDK_MEMORY_B8G8R8A8 */
} RcRdpFrame;

#define RC_TYPE_RDP_FRAME (rc_rdp_frame_get_type ())
GType rc_rdp_frame_get_type (void);

/* options is copied; the caller keeps ownership of its own copy. */
RcRdpEngine *rc_rdp_engine_new (const RcRdpOptions *options);

/* Starts the worker thread. Emits "state-changed" CONNECTING synchronously. */
void rc_rdp_engine_start (RcRdpEngine *self);

/* Requests disconnect and wakes any pending prompt. Safe to call repeatedly.
 * The thread reference is released asynchronously when the worker exits. */
void rc_rdp_engine_stop (RcRdpEngine *self);

/* Answer to "certificate-verify" (call on the main thread). */
void rc_rdp_engine_answer_certificate (RcRdpEngine     *self,
                                       RcRdpCertDecision decision);

/* Input (thread-safe, queued to the worker thread, dropped when not connected). */
void rc_rdp_engine_send_key (RcRdpEngine *self,
                             guint16      scancode,
                             gboolean     down,
                             gboolean     repeat);
void rc_rdp_engine_send_unicode (RcRdpEngine *self,
                                 gunichar     wc);
void rc_rdp_engine_send_mouse_move (RcRdpEngine *self,
                                    guint16      x,
                                    guint16      y);
void rc_rdp_engine_send_mouse_button (RcRdpEngine *self,
                                      guint16      x,
                                      guint16      y,
                                      guint        button,
                                      gboolean     down);
void rc_rdp_engine_send_mouse_wheel (RcRdpEngine *self,
                                     guint16      x,
                                     guint16      y,
                                     gint         delta,
                                     gboolean     horizontal);
void rc_rdp_engine_send_ctrl_alt_del (RcRdpEngine *self);

/* Requests a new desktop layout. The engine normalizes it and only sends
 * SendMonitorLayout when it differs from the last layout actually sent. */
void rc_rdp_engine_request_layout (RcRdpEngine       *self,
                                   const RcRdpLayout *layout);

/* Local clipboard content changed (call on the main thread). text may be
 * NULL; files is a NULL-terminated array of absolute paths or NULL. */
void rc_rdp_engine_set_local_clipboard (RcRdpEngine    *self,
                                        const gchar    *text,
                                        gchar * const  *files);

G_END_DECLS
