/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <string.h>

#include <freerdp/client.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/channels/channels.h>
#include <freerdp/channels/disp.h>
#include <freerdp/client/disp.h>
#include <freerdp/codec/color.h>
#include <freerdp/constants.h>
#include <freerdp/error.h>
#include <freerdp/event.h>
#include <freerdp/freerdp.h>
#include <freerdp/gdi/gdi.h>
#include <freerdp/input.h>
#include <freerdp/log.h>
#include <freerdp/settings.h>
#include <freerdp/utils/helpers.h>
#include <winpr/synch.h>

#include "rc-cert-store.h"
#include "rdp-clipboard.h"
#include "rdp-engine.h"
#include "rdp-input.h"

#define FREERDP_APP_VENDOR "truebigsand"
#define FREERDP_APP_PRODUCT "RefinedConnections"

enum
{
  SIGNAL_STATE_CHANGED,
  SIGNAL_CERTIFICATE_VERIFY,
  SIGNAL_FRAME_READY,
  SIGNAL_DESKTOP_SIZE_CHANGED,
  SIGNAL_DISCONNECTED,
  SIGNAL_REMOTE_TEXT,
  SIGNAL_REMOTE_FILES,
  N_SIGNALS,
};

static guint signals[N_SIGNALS];

typedef struct _RcRdpEngine RcRdpEngine;

typedef struct
{
  rdpClientContext common;
  RcRdpEngine *engine;
  DispClientContext *disp;
  gboolean disp_ready;
  guint32 disp_max_monitors;
} RcRdpContext;

typedef enum
{
  CMD_KEY,
  CMD_UNICODE,
  CMD_MOUSE_MOVE,
  CMD_MOUSE_BUTTON,
  CMD_MOUSE_WHEEL,
  CMD_CTRL_ALT_DEL,
  CMD_RESIZE,
  CMD_CLIPBOARD_LOCAL,
} RdpCmdType;

typedef struct
{
  RdpCmdType type;
  union
  {
    struct
    {
      guint16 scancode;
      gboolean down;
      gboolean repeat;
    } key;
    struct
    {
      guint16 code;
      gboolean down;
    } unicode;
    struct
    {
      guint16 x;
      guint16 y;
    } move;
    struct
    {
      guint16 x;
      guint16 y;
      guint button;
      gboolean down;
    } button;
    struct
    {
      guint16 x;
      guint16 y;
      gint delta;
      gboolean horizontal;
    } wheel;
    struct
    {
      RcRdpLayout layout;
    } resize;
    struct
    {
      gchar *text;
      gchar **files;
    } clipboard;
  } u;
} RdpCmd;

struct _RcRdpEngine
{
  GObject parent_instance;

  RcRdpOptions options;
  RcCertStore *cert_store;
  RcRdpClipboard *clipboard;

  GThread *thread;
  gboolean started;
  GMainContext *main_ctx;
  GAsyncQueue *queue;
  HANDLE wake_event;

  /* Shared with the worker thread, protected by lock. */
  GMutex lock;
  rdpContext *context;

  gint stop_flag; /* atomic */
  gint state;     /* atomic RcRdpEngineState */

  /* Certificate prompt: worker waits, main thread answers. */
  GMutex prompt_lock;
  GCond prompt_cond;
  RcRdpCertInfo *prompt_info;
  gboolean prompt_answered;
  RcRdpCertDecision prompt_decision;

  /* Frame buffer shared with the main thread. */
  GMutex frame_lock;
  guint8 *frame_buf;
  gsize frame_cap;
  guint frame_width;
  guint frame_height;
  guint frame_stride;
  gint frame_pending; /* atomic */

  /* Layout state, owned by the worker thread. */
  RcRdpLayout last_sent;
  gboolean has_last_sent;
  RcRdpLayout pending_layout;
  gboolean has_pending_layout;
};

G_DEFINE_FINAL_TYPE (RcRdpEngine, rc_rdp_engine, G_TYPE_OBJECT)

/* ------------------------------------------------------------------------- */
/* Boxed types                                                               */
/* ------------------------------------------------------------------------- */

static void
rc_rdp_cert_info_clear_fields (RcRdpCertInfo *info)
{
  g_clear_pointer (&info->host, g_free);
  g_clear_pointer (&info->common_name, g_free);
  g_clear_pointer (&info->subject, g_free);
  g_clear_pointer (&info->issuer, g_free);
  g_clear_pointer (&info->fingerprint, g_free);
  g_clear_pointer (&info->old_subject, g_free);
  g_clear_pointer (&info->old_issuer, g_free);
  g_clear_pointer (&info->old_fingerprint, g_free);
}

RcRdpCertInfo *
rc_rdp_cert_info_copy (const RcRdpCertInfo *info)
{
  RcRdpCertInfo *copy;

  if (info == NULL)
    return NULL;

  copy = g_new0 (RcRdpCertInfo, 1);
  copy->host = g_strdup (info->host);
  copy->port = info->port;
  copy->common_name = g_strdup (info->common_name);
  copy->subject = g_strdup (info->subject);
  copy->issuer = g_strdup (info->issuer);
  copy->fingerprint = g_strdup (info->fingerprint);
  copy->changed = info->changed;
  copy->old_subject = g_strdup (info->old_subject);
  copy->old_issuer = g_strdup (info->old_issuer);
  copy->old_fingerprint = g_strdup (info->old_fingerprint);
  copy->flags = info->flags;

  return copy;
}

void
rc_rdp_cert_info_free (RcRdpCertInfo *info)
{
  if (info == NULL)
    return;

  rc_rdp_cert_info_clear_fields (info);
  g_free (info);
}

GType
rc_rdp_cert_info_get_type (void)
{
  static gsize type_id = 0;

  if (g_once_init_enter (&type_id))
    {
      GType type = g_boxed_type_register_static ("RcRdpCertInfo",
                                                 (GBoxedCopyFunc) rc_rdp_cert_info_copy,
                                                 (GBoxedFreeFunc) rc_rdp_cert_info_free);
      g_once_init_leave (&type_id, type);
    }

  return (GType) type_id;
}

static RcRdpFrame *
rc_rdp_frame_copy (const RcRdpFrame *frame)
{
  RcRdpFrame *copy;

  if (frame == NULL)
    return NULL;

  copy = g_new0 (RcRdpFrame, 1);
  copy->width = frame->width;
  copy->height = frame->height;
  copy->stride = frame->stride;
  copy->pixels = frame->pixels != NULL ? g_bytes_ref (frame->pixels) : NULL;

  return copy;
}

static void
rc_rdp_frame_free (RcRdpFrame *frame)
{
  if (frame == NULL)
    return;

  g_clear_pointer (&frame->pixels, g_bytes_unref);
  g_free (frame);
}

GType
rc_rdp_frame_get_type (void)
{
  static gsize type_id = 0;

  if (g_once_init_enter (&type_id))
    {
      GType type = g_boxed_type_register_static ("RcRdpFrame",
                                                 (GBoxedCopyFunc) rc_rdp_frame_copy,
                                                 (GBoxedFreeFunc) rc_rdp_frame_free);
      g_once_init_leave (&type_id, type);
    }

  return (GType) type_id;
}

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

static void
rc_engine_apply_app_details (void)
{
  static gsize once = 0;

  if (g_once_init_enter (&once))
    {
      /* FreeRDP logs certificate prompts at ERROR level; keep the terminal
       * quiet unless the user explicitly asks for logs. */
      if (g_getenv ("WLOG_LEVEL") == NULL)
        g_setenv ("WLOG_LEVEL", "OFF", TRUE);

      /* Isolate FreeRDP's own certificate store / config paths from other
       * FreeRDP clients so our trust-on-first-use store is authoritative. */
      if (!freerdp_setApplicationDetails (FREERDP_APP_VENDOR, FREERDP_APP_PRODUCT, -1))
        g_warning ("Failed to set FreeRDP application details");
      g_once_init_leave (&once, 1);
    }
}

typedef struct
{
  RcRdpEngine *self;
  guint state;
} StateEvent;

static gboolean
rc_state_idle (gpointer data)
{
  StateEvent *event = data;

  g_signal_emit (event->self, signals[SIGNAL_STATE_CHANGED], 0, event->state);
  g_object_unref (event->self);
  g_free (event);

  return G_SOURCE_REMOVE;
}

static void
rc_emit_state (RcRdpEngine *self,
               RcRdpEngineState state)
{
  StateEvent *event;

  g_atomic_int_set (&self->state, (gint) state);
  event = g_new0 (StateEvent, 1);
  event->self = g_object_ref (self);
  event->state = (guint) state;
  g_main_context_invoke_full (self->main_ctx, G_PRIORITY_DEFAULT,
                              rc_state_idle, event, NULL);
}

typedef struct
{
  RcRdpEngine *self;
  guint width;
  guint height;
} SizeEvent;

static gboolean
rc_size_idle (gpointer data)
{
  SizeEvent *event = data;

  g_signal_emit (event->self, signals[SIGNAL_DESKTOP_SIZE_CHANGED], 0,
                 event->width, event->height);
  g_object_unref (event->self);
  g_free (event);

  return G_SOURCE_REMOVE;
}

static void
rc_emit_desktop_size (RcRdpEngine *self,
                      guint        width,
                      guint        height)
{
  SizeEvent *event = g_new0 (SizeEvent, 1);

  event->self = g_object_ref (self);
  event->width = width;
  event->height = height;
  g_main_context_invoke_full (self->main_ctx, G_PRIORITY_DEFAULT,
                              rc_size_idle, event, NULL);
}

typedef struct
{
  RcRdpEngine *self;
  guint error;
  gchar *detail;
} DisconnectEvent;

static gboolean
rc_disconnected_idle (gpointer data)
{
  DisconnectEvent *event = data;

  g_signal_emit (event->self, signals[SIGNAL_DISCONNECTED], 0,
                 event->error, event->detail != NULL ? event->detail : "");
  g_object_unref (event->self);
  g_free (event->detail);
  g_free (event);

  return G_SOURCE_REMOVE;
}

static void
rc_emit_disconnected (RcRdpEngine *self,
                      RcRdpError   error,
                      const gchar *detail)
{
  DisconnectEvent *event = g_new0 (DisconnectEvent, 1);

  event->self = g_object_ref (self);
  event->error = (guint) error;
  event->detail = g_strdup (detail);
  rc_emit_state (self, RC_RDP_ENGINE_STATE_DISCONNECTED);
  g_main_context_invoke_full (self->main_ctx, G_PRIORITY_DEFAULT,
                              rc_disconnected_idle, event, NULL);
}

static gboolean
rc_frame_idle (gpointer data)
{
  RcRdpEngine *self = data;
  GBytes *bytes = NULL;
  guint width, height, stride;
  static gint64 stat_start = 0;
  static guint stat_frames = 0;

  g_atomic_int_set (&self->frame_pending, 0);

  if (g_getenv ("RC_RDP_FRAME_STATS") != NULL)
    {
      gint64 now = g_get_monotonic_time ();

      if (stat_start == 0)
        stat_start = now;
      stat_frames++;
      if (now - stat_start >= G_USEC_PER_SEC)
        {
          g_debug ("Frames emitted in last %.2fs: %u", (now - stat_start) / 1e6, stat_frames);
          stat_start = now;
          stat_frames = 0;
        }
    }

  g_mutex_lock (&self->frame_lock);
  width = self->frame_width;
  height = self->frame_height;
  stride = self->frame_stride;
  if (width > 0 && height > 0 && self->frame_buf != NULL)
    bytes = g_bytes_new (self->frame_buf, (gsize) stride * height);
  g_mutex_unlock (&self->frame_lock);

  if (bytes != NULL)
    {
      RcRdpFrame frame = { width, height, stride, bytes };

      g_signal_emit (self, signals[SIGNAL_FRAME_READY], 0, &frame);
      g_bytes_unref (bytes);
    }

  return G_SOURCE_REMOVE;
}

static gboolean
rc_cert_prompt_idle (gpointer data)
{
  RcRdpEngine *self = data;
  RcRdpCertInfo *info = NULL;

  g_mutex_lock (&self->prompt_lock);
  if (self->prompt_info != NULL)
    info = rc_rdp_cert_info_copy (self->prompt_info);
  g_mutex_unlock (&self->prompt_lock);

  if (info != NULL)
    {
      g_signal_emit (self, signals[SIGNAL_CERTIFICATE_VERIFY], 0, info);
      rc_rdp_cert_info_free (info);
    }

  return G_SOURCE_REMOVE;
}

typedef struct
{
  RcRdpEngine *engine;
  gchar *text;
} RemoteTextEvent;

static gboolean
rc_remote_text_idle (gpointer data)
{
  RemoteTextEvent *event = data;

  g_signal_emit (event->engine, signals[SIGNAL_REMOTE_TEXT], 0, event->text);
  g_object_unref (event->engine);
  g_free (event->text);
  g_free (event);

  return G_SOURCE_REMOVE;
}

static void
rc_engine_clipboard_text (const gchar *text,
                          gpointer     user_data)
{
  RcRdpEngine *self = user_data;
  RemoteTextEvent *event;

  if (text == NULL || text[0] == '\0')
    return;

  event = g_new0 (RemoteTextEvent, 1);
  event->engine = g_object_ref (self);
  event->text = g_strdup (text);
  g_main_context_invoke_full (self->main_ctx, G_PRIORITY_DEFAULT,
                              rc_remote_text_idle, event, NULL);
}

typedef struct
{
  RcRdpEngine *engine;
  gchar **files;
} RemoteFilesEvent;

static gboolean
rc_remote_files_idle (gpointer data)
{
  RemoteFilesEvent *event = data;

  g_signal_emit (event->engine, signals[SIGNAL_REMOTE_FILES], 0, event->files);
  g_object_unref (event->engine);
  g_strfreev (event->files);
  g_free (event);

  return G_SOURCE_REMOVE;
}

static void
rc_engine_clipboard_files (gchar   **paths,
                           gpointer  user_data)
{
  RcRdpEngine *self = user_data;
  RemoteFilesEvent *event;

  if (paths == NULL || paths[0] == NULL)
    return;

  event = g_new0 (RemoteFilesEvent, 1);
  event->engine = g_object_ref (self);
  event->files = g_strdupv (paths);
  g_main_context_invoke_full (self->main_ctx, G_PRIORITY_DEFAULT,
                              rc_remote_files_idle, event, NULL);
}

static void
rc_cmd_free (RdpCmd *cmd)
{
  if (cmd == NULL)
    return;

  if (cmd->type == CMD_CLIPBOARD_LOCAL)
    {
      g_free (cmd->u.clipboard.text);
      g_strfreev (cmd->u.clipboard.files);
    }
  g_free (cmd);
}

static void
rc_post_command (RcRdpEngine *self,
                 RdpCmd      *cmd)
{
  g_async_queue_push (self->queue, cmd);
  if (self->wake_event != NULL)
    SetEvent (self->wake_event);
}

/* ------------------------------------------------------------------------- */
/* Certificate prompt (worker thread side)                                   */
/* ------------------------------------------------------------------------- */

static RcRdpCertDecision
rc_prompt_certificate (RcRdpEngine        *self,
                       const RcRdpCertInfo *info)
{
  RcRdpCertDecision decision;

  g_mutex_lock (&self->prompt_lock);
  if (g_atomic_int_get (&self->stop_flag))
    {
      g_mutex_unlock (&self->prompt_lock);
      return RC_RDP_CERT_REJECT;
    }

  g_clear_pointer (&self->prompt_info, rc_rdp_cert_info_free);
  self->prompt_info = rc_rdp_cert_info_copy (info);
  self->prompt_answered = FALSE;

  g_main_context_invoke_full (self->main_ctx, G_PRIORITY_DEFAULT,
                              rc_cert_prompt_idle, g_object_ref (self), g_object_unref);

  while (!self->prompt_answered && !g_atomic_int_get (&self->stop_flag))
    g_cond_wait (&self->prompt_cond, &self->prompt_lock);

  decision = self->prompt_answered ? self->prompt_decision : RC_RDP_CERT_REJECT;
  g_clear_pointer (&self->prompt_info, rc_rdp_cert_info_free);
  g_mutex_unlock (&self->prompt_lock);

  return decision;
}

static DWORD
rc_handle_certificate (RcRdpEngine  *self,
                       RcRdpCertInfo *info)
{
  RcCertRecord record;
  RcRdpCertDecision decision;

  if (rc_cert_store_lookup (self->cert_store, info->host, info->port, &record))
    {
      if (record.fingerprint != NULL &&
          info->fingerprint != NULL &&
          strcmp (record.fingerprint, info->fingerprint) == 0)
        {
          rc_cert_record_clear (&record);
          return 2; /* known and matching: accept for this session */
        }

      info->changed = TRUE;
      if (info->old_fingerprint == NULL)
        info->old_fingerprint = g_strdup (record.fingerprint);
      if (info->old_subject == NULL)
        info->old_subject = g_strdup (record.subject);
      if (info->old_issuer == NULL)
        info->old_issuer = g_strdup (record.issuer);
      rc_cert_record_clear (&record);
    }

  decision = rc_prompt_certificate (self, info);
  if (decision == RC_RDP_CERT_REJECT)
    return 0;

  if (decision == RC_RDP_CERT_ACCEPT_STORE)
    rc_cert_store_save (self->cert_store, info->host, info->port,
                        info->fingerprint, info->subject, info->issuer);

  /* Always accept per-session so FreeRDP keeps its own known_hosts empty
   * and our store remains the single source of truth. */
  return 2;
}

/* ------------------------------------------------------------------------- */
/* FreeRDP callbacks                                                         */
/* ------------------------------------------------------------------------- */

static BOOL
rc_client_global_init (void)
{
  return TRUE;
}

static void
rc_client_global_uninit (void)
{
}

static BOOL rc_pre_connect (freerdp *instance);
static BOOL rc_post_connect (freerdp *instance);
static void rc_post_disconnect (freerdp *instance);
static BOOL rc_authenticate_ex (freerdp *instance, char **username, char **password,
                                char **domain, rdp_auth_reason reason);
static DWORD rc_verify_certificate_ex (freerdp *instance, const char *host, UINT16 port,
                                       const char *common_name, const char *subject,
                                       const char *issuer, const char *fingerprint, DWORD flags);
static DWORD rc_verify_changed_certificate_ex (freerdp *instance, const char *host, UINT16 port,
                                               const char *common_name, const char *subject,
                                               const char *issuer, const char *new_fingerprint,
                                               const char *old_subject, const char *old_issuer,
                                               const char *old_fingerprint, DWORD flags);
static int rc_logon_error_info (freerdp *instance, UINT32 data, UINT32 type);

static BOOL
rc_client_new_impl (freerdp    *instance,
                    rdpContext *context)
{
  (void) context;

  instance->PreConnect = rc_pre_connect;
  instance->PostConnect = rc_post_connect;
  instance->PostDisconnect = rc_post_disconnect;
  instance->AuthenticateEx = rc_authenticate_ex;
  instance->VerifyCertificateEx = rc_verify_certificate_ex;
  instance->VerifyChangedCertificateEx = rc_verify_changed_certificate_ex;
  instance->LogonErrorInfo = rc_logon_error_info;

  return TRUE;
}

static void
rc_client_free (freerdp    *instance,
                rdpContext *context)
{
  (void) instance;
  (void) context;
}

static int
rc_client_start (rdpContext *context)
{
  (void) context;

  return CHANNEL_RC_OK;
}

static int
rc_client_stop (rdpContext *context)
{
  (void) context;

  return CHANNEL_RC_OK;
}

/* ------------------------------------------------------------------------- */
/* Layout handling (worker thread)                                           */
/* ------------------------------------------------------------------------- */

static void
rc_try_send_pending_layout (RcRdpContext *rctx)
{
  RcRdpEngine *self = rctx->engine;
  DispClientContext *disp = rctx->disp;
  DISPLAY_CONTROL_MONITOR_LAYOUT monitors[RC_RDP_MAX_MONITORS];
  const RcRdpLayout *layout;
  g_autofree gchar *layout_str = NULL;
  UINT ret;

  if (self == NULL || !self->has_pending_layout)
    return;
  if (disp == NULL || disp->SendMonitorLayout == NULL || !rctx->disp_ready)
    return;

  layout = &self->pending_layout;
  if (rctx->disp_max_monitors > 0 && layout->n_monitors > rctx->disp_max_monitors)
    {
      g_warning ("Layout has %u monitors but server supports at most %u",
                 layout->n_monitors, rctx->disp_max_monitors);
      return;
    }
  if (!rc_rdp_layout_should_send (&self->last_sent, self->has_last_sent, layout))
    return;

  memset (monitors, 0, sizeof (monitors));
  for (guint i = 0; i < layout->n_monitors; i++)
    {
      const RcRdpMonitorLayout *m = &layout->monitors[i];

      monitors[i].Flags = m->primary ? DISPLAY_CONTROL_MONITOR_PRIMARY : 0;
      monitors[i].Left = m->x;
      monitors[i].Top = m->y;
      monitors[i].Width = m->width;
      monitors[i].Height = m->height;
      monitors[i].PhysicalWidth = m->width;
      monitors[i].PhysicalHeight = m->height;
      monitors[i].Orientation = ORIENTATION_LANDSCAPE;
      monitors[i].DesktopScaleFactor = m->scale_percent;
      monitors[i].DeviceScaleFactor = 100;
    }

  layout_str = rc_rdp_layout_to_string (layout);
  ret = IFCALLRESULT (CHANNEL_RC_OK, disp->SendMonitorLayout,
                      disp, (UINT32) layout->n_monitors, monitors);
  if (ret != CHANNEL_RC_OK)
    {
      g_warning ("SendMonitorLayout(%s) failed: %u", layout_str, (guint) ret);
      return;
    }

  g_debug ("SendMonitorLayout(%s) sent", layout_str);
  self->last_sent = *layout;
  self->has_last_sent = TRUE;
}

static UINT
rc_display_control_caps (DispClientContext *disp,
                         UINT32             max_num_monitors,
                         UINT32             max_monitor_area_factor_a,
                         UINT32             max_monitor_area_factor_b)
{
  RcRdpContext *rctx = disp->custom;

  (void) max_monitor_area_factor_a;
  (void) max_monitor_area_factor_b;

  if (rctx == NULL)
    return CHANNEL_RC_OK;

  rctx->disp_max_monitors = max_num_monitors;
  rctx->disp_ready = TRUE;
  g_debug ("DisplayControl caps: max monitors %u", max_num_monitors);
  rc_try_send_pending_layout (rctx);

  return CHANNEL_RC_OK;
}

static void
rc_channel_connected (void                         *context,
                      const ChannelConnectedEventArgs *e)
{
  RcRdpContext *rctx = context;

  if (e == NULL)
    return;

  if (strcmp (e->name, CLIPRDR_SVC_CHANNEL_NAME) == 0)
    {
      RcRdpEngine *self = rctx->engine;

      if (self != NULL)
        rc_rdp_clipboard_channel_connected (self->clipboard,
                                            (CliprdrClientContext *) e->pInterface);
    }

  if (strcmp (e->name, DISP_DVC_CHANNEL_NAME) == 0)
    {
      rctx->disp = (DispClientContext *) e->pInterface;
      rctx->disp_ready = FALSE;
      rctx->disp->custom = rctx;
      rctx->disp->DisplayControlCaps = rc_display_control_caps;
      g_debug ("DisplayControl channel connected");
    }

  freerdp_client_OnChannelConnectedEventHandler (context, e);
}

static void
rc_channel_disconnected (void                            *context,
                         const ChannelDisconnectedEventArgs *e)
{
  RcRdpContext *rctx = context;

  if (e == NULL)
    return;

  if (strcmp (e->name, DISP_DVC_CHANNEL_NAME) == 0)
    {
      rctx->disp = NULL;
      rctx->disp_ready = FALSE;
    }

  if (strcmp (e->name, CLIPRDR_SVC_CHANNEL_NAME) == 0)
    {
      RcRdpEngine *self = rctx->engine;

      if (self != NULL)
        rc_rdp_clipboard_channel_disconnected (self->clipboard);
    }

  freerdp_client_OnChannelDisconnectedEventHandler (context, e);
}

static BOOL
rc_pre_connect (freerdp *instance)
{
  rdpContext *context = instance->context;
  rdpSettings *settings = context->settings;

  freerdp_settings_set_uint32 (settings, FreeRDP_OsMajorType, OSMAJORTYPE_UNIX);
  freerdp_settings_set_uint32 (settings, FreeRDP_OsMinorType, OSMINORTYPE_NATIVE_WAYLAND);

  if (context->pubSub != NULL)
    {
      PubSub_SubscribeChannelConnected (context->pubSub, rc_channel_connected);
      PubSub_SubscribeChannelDisconnected (context->pubSub, rc_channel_disconnected);
    }

  return TRUE;
}

static BOOL
rc_begin_paint (rdpContext *context)
{
  rdpGdi *gdi = context->gdi;

  if (gdi != NULL && gdi->primary != NULL && gdi->primary->hdc != NULL &&
      gdi->primary->hdc->hwnd != NULL && gdi->primary->hdc->hwnd->invalid != NULL)
    gdi->primary->hdc->hwnd->invalid->null = TRUE;

  return TRUE;
}

static BOOL
rc_end_paint (rdpContext *context)
{
  RcRdpContext *rctx = (RcRdpContext *) context;
  RcRdpEngine *self = rctx->engine;
  rdpGdi *gdi = context->gdi;
  guint32 width, height, stride;
  gsize size;
  gboolean resized;
  gboolean invalid_null = TRUE;
  gboolean dirty = FALSE;
  gint rx = 0, ry = 0, rw = 0, rh = 0;

  if (self == NULL || gdi == NULL || gdi->primary_buffer == NULL ||
      gdi->width <= 0 || gdi->height <= 0)
    return TRUE;

  width = (guint32) gdi->width;
  height = (guint32) gdi->height;
  stride = gdi->stride;
  size = (gsize) stride * height;

  if (gdi->primary != NULL && gdi->primary->hdc != NULL &&
      gdi->primary->hdc->hwnd != NULL && gdi->primary->hdc->hwnd->invalid != NULL)
    {
      HGDI_RGN invalid = gdi->primary->hdc->hwnd->invalid;

      invalid_null = invalid->null;
      if (!invalid_null)
        {
          rx = MAX (0, invalid->x);
          ry = MAX (0, invalid->y);
          rw = MIN (invalid->w, (gint) width - rx);
          rh = MIN (invalid->h, (gint) height - ry);
        }
    }

  g_mutex_lock (&self->frame_lock);
  resized = self->frame_width != width || self->frame_height != height ||
            self->frame_stride != stride;
  if (resized || self->frame_cap < size)
    {
      if (self->frame_cap < size)
        {
          self->frame_buf = g_realloc (self->frame_buf, size);
          self->frame_cap = size;
        }
      memset (self->frame_buf, 0, size);
      self->frame_width = width;
      self->frame_height = height;
      self->frame_stride = stride;
    }

  if (!invalid_null && self->frame_buf != NULL)
    {
      if (rw > 0 && rh > 0)
        {
          for (gint row = 0; row < rh; row++)
            {
              const gsize off = (gsize) (ry + row) * stride + (gsize) rx * 4u;

              memcpy (self->frame_buf + off, gdi->primary_buffer + off, (gsize) rw * 4u);
            }
          dirty = TRUE;
        }
      else
        {
          memcpy (self->frame_buf, gdi->primary_buffer, size);
          dirty = TRUE;
        }
    }
  g_mutex_unlock (&self->frame_lock);

  if ((resized || dirty) &&
      g_atomic_int_compare_and_exchange (&self->frame_pending, 0, 1))
    g_main_context_invoke_full (self->main_ctx, G_PRIORITY_HIGH,
                                rc_frame_idle, g_object_ref (self), g_object_unref);

  return TRUE;
}

static BOOL
rc_desktop_resize (rdpContext *context)
{
  RcRdpContext *rctx = (RcRdpContext *) context;
  RcRdpEngine *self = rctx->engine;
  rdpGdi *gdi = context->gdi;
  rdpSettings *settings = context->settings;
  guint32 width = freerdp_settings_get_uint32 (settings, FreeRDP_DesktopWidth);
  guint32 height = freerdp_settings_get_uint32 (settings, FreeRDP_DesktopHeight);

  if (gdi == NULL || !gdi_resize (gdi, width, height))
    return FALSE;

  if (self != NULL)
    {
      /* Never write last_sent from a server echo: queued/echoed DesktopResize
       * PDUs can arrive out of order with respect to SendMonitorLayout and
       * resetting the dedup state here would reintroduce a resize loop. */
      g_debug ("DesktopResize: %ux%u", width, height);
    }

  rc_emit_desktop_size (self, width, height);

  return TRUE;
}

static BOOL
rc_set_keyboard_indicators (rdpContext *context,
                            UINT16      led_flags)
{
  (void) context;
  (void) led_flags;

  return TRUE;
}

static BOOL
rc_set_keyboard_ime_status (rdpContext *context,
                            UINT16      ime_id,
                            UINT32      ime_state,
                            UINT32      ime_conv_mode)
{
  (void) context;
  (void) ime_id;
  (void) ime_state;
  (void) ime_conv_mode;

  return TRUE;
}

static BOOL
rc_post_connect (freerdp *instance)
{
  rdpContext *context = instance->context;
  RcRdpContext *rctx = (RcRdpContext *) context;
  RcRdpEngine *self = rctx->engine;
  rdpGdi *gdi;

  if (!gdi_init (instance, PIXEL_FORMAT_BGRA32))
    return FALSE;

  gdi = context->gdi;
  if (gdi == NULL || gdi->primary_buffer == NULL)
    return FALSE;

  context->update->BeginPaint = rc_begin_paint;
  context->update->EndPaint = rc_end_paint;
  context->update->DesktopResize = rc_desktop_resize;
  context->update->SetKeyboardIndicators = rc_set_keyboard_indicators;
  context->update->SetKeyboardImeStatus = rc_set_keyboard_ime_status;

  g_debug ("Connected: desktop %dx%d stride %u", gdi->width, gdi->height, gdi->stride);

  rc_emit_state (self, RC_RDP_ENGINE_STATE_CONNECTED);
  rc_emit_desktop_size (self, (guint) gdi->width, (guint) gdi->height);

  return TRUE;
}

static void
rc_post_disconnect (freerdp *instance)
{
  rdpContext *context = instance != NULL ? instance->context : NULL;

  if (context == NULL)
    return;

  if (context->pubSub != NULL)
    {
      PubSub_UnsubscribeChannelConnected (context->pubSub, rc_channel_connected);
      PubSub_UnsubscribeChannelDisconnected (context->pubSub, rc_channel_disconnected);
    }

  if (context->gdi != NULL)
    gdi_free (instance);
}

static BOOL
rc_authenticate_ex (freerdp        *instance,
                    char          **username,
                    char          **password,
                    char          **domain,
                    rdp_auth_reason  reason)
{
  RcRdpContext *rctx = (RcRdpContext *) instance->context;
  RcRdpEngine *self = rctx != NULL ? rctx->engine : NULL;
  const RcRdpOptions *options = self != NULL ? &self->options : NULL;

  (void) reason;

  if (options == NULL)
    return FALSE;

  if (username != NULL)
    {
      free (*username);
      *username = g_strdup (options->username != NULL ? options->username : "");
    }
  if (password != NULL)
    {
      free (*password);
      *password = g_strdup (options->password != NULL ? options->password : "");
    }
  if (domain != NULL)
    {
      free (*domain);
      *domain = g_strdup (options->domain != NULL ? options->domain : "");
    }

  return TRUE;
}

static DWORD
rc_verify_certificate_ex (freerdp     *instance,
                          const char  *host,
                          UINT16       port,
                          const char  *common_name,
                          const char  *subject,
                          const char  *issuer,
                          const char  *fingerprint,
                          DWORD        flags)
{
  RcRdpContext *rctx = (RcRdpContext *) instance->context;
  RcRdpEngine *self = rctx != NULL ? rctx->engine : NULL;
  RcRdpCertInfo info;
  DWORD ret;

  if (self == NULL)
    return 0;

  memset (&info, 0, sizeof (info));
  info.host = g_strdup (host != NULL ? host : "");
  info.port = port;
  info.common_name = g_strdup (common_name != NULL ? common_name : "");
  info.subject = g_strdup (subject != NULL ? subject : "");
  info.issuer = g_strdup (issuer != NULL ? issuer : "");
  info.fingerprint = g_strdup (fingerprint != NULL ? fingerprint : "");
  info.flags = flags;

  ret = rc_handle_certificate (self, &info);
  rc_rdp_cert_info_clear_fields (&info);

  return ret;
}

static DWORD
rc_verify_changed_certificate_ex (freerdp    *instance,
                                  const char *host,
                                  UINT16      port,
                                  const char *common_name,
                                  const char *subject,
                                  const char *issuer,
                                  const char *new_fingerprint,
                                  const char *old_subject,
                                  const char *old_issuer,
                                  const char *old_fingerprint,
                                  DWORD       flags)
{
  RcRdpContext *rctx = (RcRdpContext *) instance->context;
  RcRdpEngine *self = rctx != NULL ? rctx->engine : NULL;
  RcRdpCertInfo info;
  DWORD ret;

  if (self == NULL)
    return 0;

  memset (&info, 0, sizeof (info));
  info.host = g_strdup (host != NULL ? host : "");
  info.port = port;
  info.common_name = g_strdup (common_name != NULL ? common_name : "");
  info.subject = g_strdup (subject != NULL ? subject : "");
  info.issuer = g_strdup (issuer != NULL ? issuer : "");
  info.fingerprint = g_strdup (new_fingerprint != NULL ? new_fingerprint : "");
  info.changed = TRUE;
  info.old_subject = g_strdup (old_subject);
  info.old_issuer = g_strdup (old_issuer);
  info.old_fingerprint = g_strdup (old_fingerprint);
  info.flags = flags | VERIFY_CERT_FLAG_CHANGED;

  ret = rc_handle_certificate (self, &info);
  rc_rdp_cert_info_clear_fields (&info);

  return ret;
}

static int
rc_logon_error_info (freerdp *instance,
                     UINT32   data,
                     UINT32   type)
{
  (void) instance;

  g_debug ("Logon error info: %s [%s]",
           freerdp_get_logon_error_info_data (data),
           freerdp_get_logon_error_info_type (type));

  return 1;
}

/* ------------------------------------------------------------------------- */
/* Worker thread                                                             */
/* ------------------------------------------------------------------------- */

static guint16
rc_wheel_flags (gint     delta,
                gboolean horizontal)
{
  guint16 flags = horizontal ? PTR_FLAGS_HWHEEL : PTR_FLAGS_WHEEL;
  guint32 value;
  gboolean negative = delta < 0;

  value = (guint32) ABS (delta);
  if (value == 0)
    return 0;
  if (value > 0xff)
    value = 0xff;

  if (negative)
    return (flags & 0xff00) | PTR_FLAGS_WHEEL_NEGATIVE | (guint16) (0x100 - value);
  return flags | (guint16) value;
}

static void
rc_handle_command (RcRdpContext *rctx,
                   RdpCmd       *cmd)
{
  RcRdpEngine *self = rctx->engine;
  rdpInput *input = rctx->common.context.input;

  switch (cmd->type)
    {
    case CMD_KEY:
      if (input != NULL)
        freerdp_input_send_keyboard_event_ex (input, cmd->u.key.down, cmd->u.key.repeat,
                                              cmd->u.key.scancode);
      break;

    case CMD_UNICODE:
      if (input != NULL)
        freerdp_input_send_unicode_keyboard_event (input,
                                                   cmd->u.unicode.down ? 0 : KBD_FLAGS_RELEASE,
                                                   cmd->u.unicode.code);
      break;

    case CMD_MOUSE_MOVE:
      if (input != NULL)
        freerdp_input_send_mouse_event (input, PTR_FLAGS_MOVE, cmd->u.move.x, cmd->u.move.y);
      break;

    case CMD_MOUSE_BUTTON:
      if (input != NULL)
        {
          guint16 flags = 0;
          guint16 button_flags;

          switch (cmd->u.button.button)
            {
            case 0:
            case 1:
              button_flags = PTR_FLAGS_BUTTON1;
              break;
            case 2:
            case 3:
              button_flags = PTR_FLAGS_BUTTON2;
              break;
            case 4:
            case 5:
              button_flags = PTR_FLAGS_BUTTON3;
              break;
            default:
              button_flags = 0;
              break;
            }

          if (button_flags == 0)
            break;

          flags |= button_flags;
          if (cmd->u.button.down)
            flags |= PTR_FLAGS_DOWN;
          /* Do not set PTR_FLAGS_MOVE on button events: the server ignores
           * button transitions that also carry the move flag. Position is
           * tracked by the preceding mouse-move events (same as wlfreerdp). */
          freerdp_input_send_mouse_event (input, flags, cmd->u.button.x, cmd->u.button.y);
        }
      break;

    case CMD_MOUSE_WHEEL:
      if (input != NULL)
        {
          guint16 flags = rc_wheel_flags (cmd->u.wheel.delta, cmd->u.wheel.horizontal);

          if (flags != 0)
            freerdp_input_send_mouse_event (input, flags, cmd->u.wheel.x, cmd->u.wheel.y);
        }
      break;

    case CMD_CTRL_ALT_DEL:
      if (input != NULL)
        {
          freerdp_input_send_keyboard_event_ex (input, TRUE, FALSE, RC_RDP_SCANCODE_LCTRL);
          freerdp_input_send_keyboard_event_ex (input, TRUE, FALSE, RC_RDP_SCANCODE_LALT);
          freerdp_input_send_keyboard_event_ex (input, TRUE, FALSE, RC_RDP_SCANCODE_DELETE);
          freerdp_input_send_keyboard_event_ex (input, FALSE, FALSE, RC_RDP_SCANCODE_DELETE);
          freerdp_input_send_keyboard_event_ex (input, FALSE, FALSE, RC_RDP_SCANCODE_LALT);
          freerdp_input_send_keyboard_event_ex (input, FALSE, FALSE, RC_RDP_SCANCODE_LCTRL);
        }
      break;

    case CMD_RESIZE:
      {
        RcRdpLayout layout = cmd->u.resize.layout;

        rc_rdp_layout_normalize (&layout);
        self->pending_layout = layout;
        self->has_pending_layout = TRUE;
        rc_try_send_pending_layout (rctx);
      }
      break;

    case CMD_CLIPBOARD_LOCAL:
      rc_rdp_clipboard_set_local (self->clipboard, cmd->u.clipboard.text,
                                  cmd->u.clipboard.files);
      break;
    }
}

static void
rc_drain_commands (RcRdpContext *rctx)
{
  RcRdpEngine *self = rctx->engine;
  RdpCmd *cmd;

  while ((cmd = g_async_queue_try_pop (self->queue)) != NULL)
    {
      rc_handle_command (rctx, cmd);
      rc_cmd_free (cmd);
    }
}

static RcRdpError
rc_map_connect_error (UINT32 code)
{
  switch (code)
    {
    case FREERDP_ERROR_SUCCESS:
    case FREERDP_ERROR_NONE:
      return RC_RDP_ERROR_CONNECT_FAILED;
    case FREERDP_ERROR_AUTHENTICATION_FAILED:
    case FREERDP_ERROR_CONNECT_LOGON_FAILURE:
    case FREERDP_ERROR_CONNECT_WRONG_PASSWORD:
    case FREERDP_ERROR_CONNECT_NO_OR_MISSING_CREDENTIALS:
    case FREERDP_ERROR_CONNECT_PASSWORD_EXPIRED:
    case FREERDP_ERROR_CONNECT_PASSWORD_MUST_CHANGE:
    case FREERDP_ERROR_CONNECT_PASSWORD_CERTAINLY_EXPIRED:
    case FREERDP_ERROR_CONNECT_ACCOUNT_DISABLED:
    case FREERDP_ERROR_CONNECT_ACCOUNT_LOCKED_OUT:
    case FREERDP_ERROR_CONNECT_ACCOUNT_EXPIRED:
    case FREERDP_ERROR_CONNECT_ACCOUNT_RESTRICTION:
    case FREERDP_ERROR_CONNECT_LOGON_TYPE_NOT_GRANTED:
    case FREERDP_ERROR_CONNECT_ACCESS_DENIED:
      return RC_RDP_ERROR_AUTH_FAILED;
    case FREERDP_ERROR_TLS_CONNECT_FAILED:
      return RC_RDP_ERROR_CERTIFICATE;
    case FREERDP_ERROR_CONNECT_CANCELLED:
      return RC_RDP_ERROR_CANCELLED;
    default:
      return RC_RDP_ERROR_CONNECT_FAILED;
    }
}

static gboolean
rc_apply_settings (RcRdpEngine *self,
                   rdpSettings *settings)
{
  const RcRdpOptions *options = &self->options;

  if (!freerdp_settings_set_string (settings, FreeRDP_ServerHostname, options->host))
    return FALSE;
  if (!freerdp_settings_set_uint32 (settings, FreeRDP_ServerPort, options->port))
    return FALSE;
  if (options->username != NULL &&
      !freerdp_settings_set_string (settings, FreeRDP_Username, options->username))
    return FALSE;
  if (options->domain != NULL && options->domain[0] != '\0' &&
      !freerdp_settings_set_string (settings, FreeRDP_Domain, options->domain))
    return FALSE;
  if (options->password != NULL &&
      !freerdp_settings_set_string (settings, FreeRDP_Password, options->password))
    return FALSE;

  if (!freerdp_settings_set_uint32 (settings, FreeRDP_DesktopWidth, options->width))
    return FALSE;
  if (!freerdp_settings_set_uint32 (settings, FreeRDP_DesktopHeight, options->height))
    return FALSE;
  if (!freerdp_settings_set_uint32 (settings, FreeRDP_DesktopScaleFactor,
                                    rc_rdp_clamp_scale ((gint) options->scale_percent)))
    return FALSE;
  if (!freerdp_settings_set_uint32 (settings, FreeRDP_DeviceScaleFactor, 100))
    return FALSE;

  if (!freerdp_settings_set_bool (settings, FreeRDP_AutoAcceptCertificate, FALSE))
    return FALSE;
  if (!freerdp_settings_set_bool (settings, FreeRDP_AutoDenyCertificate, FALSE))
    return FALSE;
  if (!freerdp_settings_set_bool (settings, FreeRDP_IgnoreCertificate, FALSE))
    return FALSE;

  /* Keep FreeRDP's own certificate cache inside our config directory. It is
   * never populated (we accept per-session only), so every connection goes
   * through our own TOFU store instead of another client's remembered cert. */
  {
    g_autofree gchar *freerdp_cfg = g_build_filename (g_get_user_config_dir (),
                                                      "refined-connections", "freerdp", NULL);

    if (g_mkdir_with_parents (freerdp_cfg, 0700) != 0)
      {
        g_warning ("Failed to create FreeRDP config directory %s", freerdp_cfg);
        return FALSE;
      }
    if (!freerdp_settings_set_string (settings, FreeRDP_ConfigPath, freerdp_cfg))
      return FALSE;
  }

  /* v1 has no proxy support; do not let http(s)_proxy environment variables
   * silently reroute RDP sessions (e.g. a local desktop proxy). */
  if (!freerdp_settings_set_uint32 (settings, FreeRDP_ProxyType, PROXY_TYPE_IGNORE))
    return FALSE;

  if (!freerdp_settings_set_bool (settings, FreeRDP_SupportDisplayControl, TRUE))
    return FALSE;
  if (!freerdp_settings_set_bool (settings, FreeRDP_DynamicResolutionUpdate, TRUE))
    return FALSE;

  /* RDPGFX (RemoteFX Progressive / H.264) instead of legacy bitmap orders:
   * dramatically faster and lighter over high-latency links. */
  {
    const gchar *no_gfx = g_getenv ("RC_RDP_NO_GFX");
    gboolean use_gfx = !(no_gfx != NULL && g_strcmp0 (no_gfx, "1") == 0);
    gboolean progressive = TRUE;
    gboolean h264 = TRUE;
    const gchar *v;

    if ((v = g_getenv ("RC_RDP_GFX_PROGRESSIVE")) != NULL)
      progressive = g_strcmp0 (v, "0") != 0;
    if ((v = g_getenv ("RC_RDP_GFX_H264")) != NULL)
      h264 = g_strcmp0 (v, "0") != 0;

    if (use_gfx)
      {
        if (!freerdp_settings_set_bool (settings, FreeRDP_SupportGraphicsPipeline, TRUE))
          return FALSE;
        if (!freerdp_settings_set_bool (settings, FreeRDP_RemoteFxCodec, TRUE))
          return FALSE;
        if (!freerdp_settings_set_bool (settings, FreeRDP_GfxProgressive, progressive))
          return FALSE;
        if (!freerdp_settings_set_bool (settings, FreeRDP_GfxH264, h264))
          return FALSE;
        if (!freerdp_settings_set_bool (settings, FreeRDP_GfxSendQoeAck, TRUE))
          return FALSE;
      }
    /* FreeRDP's multithreaded codec pool spawns dozens of threads that burn
     * far more CPU than single-threaded decoding for screen content, causing
     * visible stalls on large (HiDPI) desktops. Default to single-threaded. */
    v = g_getenv ("RC_RDP_ENABLE_THREADS");
    if (!(v != NULL && g_strcmp0 (v, "1") == 0))
      {
        if (!freerdp_settings_set_uint32 (settings, FreeRDP_ThreadingFlags,
                                          THREADING_FLAGS_DISABLE_THREADS))
          return FALSE;
      }
  }
  if (!freerdp_settings_set_bool (settings, FreeRDP_RedirectClipboard,
                                  options->redirect_clipboard))
    return FALSE;
  if (!freerdp_settings_set_bool (settings, FreeRDP_AudioPlayback, options->audio_output))
    return FALSE;
  if (!freerdp_settings_set_bool (settings, FreeRDP_AudioCapture, options->audio_input))
    return FALSE;
  if (!freerdp_settings_set_uint32 (settings, FreeRDP_ClipboardFeatureMask,
                                    CLIPRDR_FLAG_DEFAULT_MASK))
    return FALSE;

  if (options->drive_path != NULL && options->drive_path[0] != '\0')
    {
      if (g_file_test (options->drive_path, G_FILE_TEST_IS_DIR))
        {
          const char *params[] = { "drive", "share", options->drive_path };

          if (!freerdp_client_add_device_channel (settings, G_N_ELEMENTS (params), params))
            {
              g_warning ("Failed to add drive redirection for %s", options->drive_path);
              return FALSE;
            }
        }
      else
        {
          g_warning ("Drive path %s is not a directory, ignoring", options->drive_path);
        }
    }

  return TRUE;
}

static gpointer
rc_engine_thread (gpointer data)
{
  RcRdpEngine *self = data;
  rdpContext *context = NULL;
  RcRdpContext *rctx = NULL;
  RcRdpError error = RC_RDP_ERROR_NONE;
  g_autofree gchar *detail = NULL;
  guint32 last_error = 0;
  BOOL connected = FALSE;

  rc_engine_apply_app_details ();

  {
    RDP_CLIENT_ENTRY_POINTS entry_points;

    memset (&entry_points, 0, sizeof (entry_points));
    entry_points.Size = sizeof (RDP_CLIENT_ENTRY_POINTS_V1);
    entry_points.Version = RDP_CLIENT_INTERFACE_VERSION;
    entry_points.GlobalInit = rc_client_global_init;
    entry_points.GlobalUninit = rc_client_global_uninit;
    entry_points.ContextSize = sizeof (RcRdpContext);
    entry_points.ClientNew = rc_client_new_impl;
    entry_points.ClientFree = rc_client_free;
    entry_points.ClientStart = rc_client_start;
    entry_points.ClientStop = rc_client_stop;

    context = freerdp_client_context_new (&entry_points);
  }

  if (context == NULL)
    {
      error = RC_RDP_ERROR_OTHER;
      detail = g_strdup ("freerdp_client_context_new failed");
      goto out;
    }

  rctx = (RcRdpContext *) context;
  rctx->engine = self;
  if (self->clipboard != NULL)
    rc_rdp_clipboard_reset (self->clipboard);

  g_mutex_lock (&self->lock);
  self->context = context;
  g_mutex_unlock (&self->lock);

  if (g_atomic_int_get (&self->stop_flag))
    {
      error = RC_RDP_ERROR_CANCELLED;
      goto cleanup_context;
    }

  if (!rc_apply_settings (self, context->settings))
    {
      error = RC_RDP_ERROR_OTHER;
      detail = g_strdup ("invalid session settings");
      goto cleanup_context;
    }

  if (freerdp_client_start (context) != 0)
    {
      error = RC_RDP_ERROR_OTHER;
      detail = g_strdup ("freerdp_client_start failed");
      goto cleanup_context;
    }

  connected = freerdp_connect (context->instance);
  if (!connected)
    {
      if (g_atomic_int_get (&self->stop_flag))
        {
          error = RC_RDP_ERROR_CANCELLED;
          detail = g_strdup ("connection aborted");
        }
      else
        {
          last_error = freerdp_get_last_error (context);
          error = rc_map_connect_error (last_error);
          detail = g_strdup (freerdp_get_last_error_string (last_error));
        }
      g_debug ("Connect failed: 0x%08x (%s)", last_error, detail != NULL ? detail : "");
      goto disconnect;
    }

  g_debug ("Session established");

  while (!freerdp_shall_disconnect_context (context) &&
         !g_atomic_int_get (&self->stop_flag))
    {
      HANDLE handles[MAXIMUM_WAIT_OBJECTS];
      DWORD count;
      DWORD status;
      BOOL ok;

      count = freerdp_get_event_handles (context, handles, MAXIMUM_WAIT_OBJECTS - 1);
      if (count == 0)
        {
          error = RC_RDP_ERROR_OTHER;
          detail = g_strdup ("freerdp_get_event_handles failed");
          break;
        }
      handles[count++] = self->wake_event;

      status = WaitForMultipleObjects (count, handles, FALSE, 100);
      if (status == WAIT_FAILED)
        {
          error = RC_RDP_ERROR_OTHER;
          detail = g_strdup ("WaitForMultipleObjects failed");
          break;
        }

      if (status == WAIT_OBJECT_0 + (count - 1) && self->wake_event != NULL)
        ResetEvent (self->wake_event);

      rc_drain_commands (rctx);

      ok = freerdp_check_event_handles (context);
      rc_drain_commands (rctx);
      if (!ok)
        {
          UINT32 code;

          if (g_atomic_int_get (&self->stop_flag))
            break;
          code = freerdp_get_last_error (context);

          if (code != FREERDP_ERROR_SUCCESS && code != FREERDP_ERROR_NONE)
            {
              error = rc_map_connect_error (code);
              detail = g_strdup (freerdp_get_last_error_string (code));
              g_debug ("Session error: 0x%08x (%s)", code, detail);
            }
          else
            {
              error = RC_RDP_ERROR_DISCONNECTED;
            }
          break;
        }
    }

  if (g_atomic_int_get (&self->stop_flag))
    {
      error = RC_RDP_ERROR_CANCELLED;
      g_clear_pointer (&detail, g_free);
    }
  else if (error == RC_RDP_ERROR_NONE)
    {
      error = RC_RDP_ERROR_DISCONNECTED;
    }

disconnect:
  freerdp_disconnect (context->instance);
  freerdp_client_stop (context);

cleanup_context:
  g_mutex_lock (&self->lock);
  if (self->context == context)
    self->context = NULL;
  g_mutex_unlock (&self->lock);

  if (self->clipboard != NULL)
    rc_rdp_clipboard_reset (self->clipboard);

  if (rctx != NULL)
    rctx->engine = NULL;
  rctx = NULL;
  freerdp_client_context_free (context);
  context = NULL;

out:
  rc_emit_disconnected (self, error, detail);
  g_object_unref (self);

  return NULL;
}

/* ------------------------------------------------------------------------- */
/* GObject                                                                   */
/* ------------------------------------------------------------------------- */

static void
rc_rdp_engine_dispose (GObject *object)
{
  RcRdpEngine *self = RC_RDP_ENGINE (object);

  rc_rdp_engine_stop (self);

  G_OBJECT_CLASS (rc_rdp_engine_parent_class)->dispose (object);
}

static void
rc_rdp_engine_finalize (GObject *object)
{
  RcRdpEngine *self = RC_RDP_ENGINE (object);

  if (self->thread != NULL && self->thread != g_thread_self ())
    {
      g_thread_join (self->thread);
      self->thread = NULL;
    }

  g_clear_pointer (&self->cert_store, rc_cert_store_free);
  g_clear_pointer (&self->clipboard, rc_rdp_clipboard_free);
  g_clear_pointer (&self->frame_buf, g_free);
  if (self->queue != NULL)
    {
      g_async_queue_unref (self->queue);
      self->queue = NULL;
    }
  if (self->wake_event != NULL)
    {
      CloseHandle (self->wake_event);
      self->wake_event = NULL;
    }
  g_clear_pointer (&self->main_ctx, g_main_context_unref);
  rc_rdp_options_clear (&self->options);

  g_mutex_clear (&self->lock);
  g_mutex_clear (&self->prompt_lock);
  g_cond_clear (&self->prompt_cond);
  g_mutex_clear (&self->frame_lock);

  G_OBJECT_CLASS (rc_rdp_engine_parent_class)->finalize (object);
}

static void
rc_rdp_engine_class_init (RcRdpEngineClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->dispose = rc_rdp_engine_dispose;
  object_class->finalize = rc_rdp_engine_finalize;

  signals[SIGNAL_STATE_CHANGED] =
    g_signal_new ("state-changed",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 1, G_TYPE_UINT);

  signals[SIGNAL_CERTIFICATE_VERIFY] =
    g_signal_new ("certificate-verify",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 1, RC_TYPE_RDP_CERT_INFO);

  signals[SIGNAL_FRAME_READY] =
    g_signal_new ("frame-ready",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 1, RC_TYPE_RDP_FRAME);

  signals[SIGNAL_DESKTOP_SIZE_CHANGED] =
    g_signal_new ("desktop-size-changed",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 2, G_TYPE_UINT, G_TYPE_UINT);

  signals[SIGNAL_DISCONNECTED] =
    g_signal_new ("disconnected",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 2, G_TYPE_UINT, G_TYPE_STRING);

  signals[SIGNAL_REMOTE_TEXT] =
    g_signal_new ("remote-text",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 1, G_TYPE_STRING);

  signals[SIGNAL_REMOTE_FILES] =
    g_signal_new ("remote-files",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 1, G_TYPE_STRV);
}

static void
rc_rdp_engine_init (RcRdpEngine *self)
{
  g_mutex_init (&self->lock);
  g_mutex_init (&self->prompt_lock);
  g_cond_init (&self->prompt_cond);
  g_mutex_init (&self->frame_lock);

  rc_rdp_options_init (&self->options);
  self->cert_store = rc_cert_store_new ();
  self->clipboard = rc_rdp_clipboard_new (rc_engine_clipboard_text,
                                          rc_engine_clipboard_files, self);
  self->main_ctx = g_main_context_ref_thread_default ();
  self->queue = g_async_queue_new_full ((GDestroyNotify) rc_cmd_free);
  /* WinPR only implements manual-reset events. */
  self->wake_event = CreateEvent (NULL, TRUE, FALSE, NULL);
  self->state = RC_RDP_ENGINE_STATE_DISCONNECTED;
}

RcRdpEngine *
rc_rdp_engine_new (const RcRdpOptions *options)
{
  RcRdpEngine *self;

  g_return_val_if_fail (options != NULL, NULL);
  g_return_val_if_fail (options->host != NULL && options->host[0] != '\0', NULL);

  self = g_object_new (RC_TYPE_RDP_ENGINE, NULL);

  self->options.host = g_strdup (options->host);
  self->options.port = options->port != 0 ? options->port : 3389;
  self->options.username = g_strdup (options->username);
  self->options.domain = g_strdup (options->domain);
  self->options.password = g_strdup (options->password);
  self->options.width = rc_rdp_round_even ((gint) options->width,
                                           RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
  self->options.height = rc_rdp_round_even ((gint) options->height,
                                            RC_RDP_MIN_DIMENSION, RC_RDP_MAX_DIMENSION);
  self->options.scale_percent = rc_rdp_clamp_scale ((gint) options->scale_percent);
  self->options.redirect_clipboard = options->redirect_clipboard;
  self->options.audio_output = options->audio_output;
  self->options.audio_input = options->audio_input;
  self->options.drive_path = g_strdup (options->drive_path);

  return self;
}

void
rc_rdp_engine_start (RcRdpEngine *self)
{
  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  if (self->started)
    return;

  self->started = TRUE;
  g_atomic_int_set (&self->stop_flag, 0);
  g_atomic_int_set (&self->state, RC_RDP_ENGINE_STATE_CONNECTING);
  g_signal_emit (self, signals[SIGNAL_STATE_CHANGED], 0,
                 (guint) RC_RDP_ENGINE_STATE_CONNECTING);

  self->thread = g_thread_new ("rc-rdp-engine", rc_engine_thread, g_object_ref (self));
}

void
rc_rdp_engine_stop (RcRdpEngine *self)
{
  rdpContext *context;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  if (!self->started)
    return;

  g_atomic_int_set (&self->stop_flag, 1);

  g_mutex_lock (&self->prompt_lock);
  g_cond_broadcast (&self->prompt_cond);
  g_mutex_unlock (&self->prompt_lock);

  g_mutex_lock (&self->lock);
  context = self->context;
  if (context != NULL)
    freerdp_abort_connect_context (context);
  g_mutex_unlock (&self->lock);

  if (self->wake_event != NULL)
    SetEvent (self->wake_event);

  /* Join so the worker is gone before the caller drops its reference.
   * The worker never blocks on the main loop (signals are posted
   * asynchronously and certificate prompts wait on prompt_cond). */
  if (self->thread != NULL && self->thread != g_thread_self ())
    {
      g_thread_join (self->thread);
      self->thread = NULL;
    }
}

void
rc_rdp_engine_answer_certificate (RcRdpEngine     *self,
                                  RcRdpCertDecision decision)
{
  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  g_mutex_lock (&self->prompt_lock);
  if (self->prompt_info != NULL && !self->prompt_answered)
    {
      self->prompt_decision = decision;
      self->prompt_answered = TRUE;
      g_cond_broadcast (&self->prompt_cond);
    }
  g_mutex_unlock (&self->prompt_lock);
}

void
rc_rdp_engine_send_key (RcRdpEngine *self,
                        guint16      scancode,
                        gboolean     down,
                        gboolean     repeat)
{
  RdpCmd *cmd;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  if (scancode == 0)
    return;

  cmd = g_new0 (RdpCmd, 1);
  cmd->type = CMD_KEY;
  cmd->u.key.scancode = scancode;
  cmd->u.key.down = down;
  cmd->u.key.repeat = repeat;
  rc_post_command (self, cmd);
}

void
rc_rdp_engine_send_unicode (RcRdpEngine *self,
                            gunichar     wc)
{
  gunichar2 utf16[2];
  gint len;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  if (wc < 0x10000)
    {
      utf16[0] = (gunichar2) wc;
      len = 1;
    }
  else if (wc <= 0x10ffff)
    {
      gunichar v = wc - 0x10000;

      utf16[0] = (gunichar2) (0xd800 + (v >> 10));
      utf16[1] = (gunichar2) (0xdc00 + (v & 0x3ff));
      len = 2;
    }
  else
    {
      len = 0;
    }

  for (gint i = 0; i < len; i++)
    {
      RdpCmd *down = g_new0 (RdpCmd, 1);
      RdpCmd *up = g_new0 (RdpCmd, 1);

      down->type = CMD_UNICODE;
      down->u.unicode.code = utf16[i];
      down->u.unicode.down = TRUE;
      up->type = CMD_UNICODE;
      up->u.unicode.code = utf16[i];
      up->u.unicode.down = FALSE;
      rc_post_command (self, down);
      rc_post_command (self, up);
    }
}

void
rc_rdp_engine_send_mouse_move (RcRdpEngine *self,
                               guint16      x,
                               guint16      y)
{
  RdpCmd *cmd;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  cmd = g_new0 (RdpCmd, 1);
  cmd->type = CMD_MOUSE_MOVE;
  cmd->u.move.x = x;
  cmd->u.move.y = y;
  rc_post_command (self, cmd);
}

void
rc_rdp_engine_send_mouse_button (RcRdpEngine *self,
                                 guint16      x,
                                 guint16      y,
                                 guint        button,
                                 gboolean     down)
{
  RdpCmd *cmd;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  cmd = g_new0 (RdpCmd, 1);
  cmd->type = CMD_MOUSE_BUTTON;
  cmd->u.button.x = x;
  cmd->u.button.y = y;
  cmd->u.button.button = button;
  cmd->u.button.down = down;
  rc_post_command (self, cmd);
}

void
rc_rdp_engine_send_mouse_wheel (RcRdpEngine *self,
                                guint16      x,
                                guint16      y,
                                gint         delta,
                                gboolean     horizontal)
{
  RdpCmd *cmd;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  cmd = g_new0 (RdpCmd, 1);
  cmd->type = CMD_MOUSE_WHEEL;
  cmd->u.wheel.x = x;
  cmd->u.wheel.y = y;
  cmd->u.wheel.delta = delta;
  cmd->u.wheel.horizontal = horizontal;
  rc_post_command (self, cmd);
}

void
rc_rdp_engine_send_ctrl_alt_del (RcRdpEngine *self)
{
  RdpCmd *cmd;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  cmd = g_new0 (RdpCmd, 1);
  cmd->type = CMD_CTRL_ALT_DEL;
  rc_post_command (self, cmd);
}

void
rc_rdp_engine_request_layout (RcRdpEngine       *self,
                              const RcRdpLayout *layout)
{
  RdpCmd *cmd;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));
  g_return_if_fail (layout != NULL);

  cmd = g_new0 (RdpCmd, 1);
  cmd->type = CMD_RESIZE;
  cmd->u.resize.layout = *layout;
  rc_post_command (self, cmd);
}

void
rc_rdp_engine_set_local_clipboard (RcRdpEngine    *self,
                                   const gchar    *text,
                                   gchar * const  *files)
{
  RdpCmd *cmd;

  g_return_if_fail (RC_IS_RDP_ENGINE (self));

  cmd = g_new0 (RdpCmd, 1);
  cmd->type = CMD_CLIPBOARD_LOCAL;
  cmd->u.clipboard.text = g_strdup (text);
  cmd->u.clipboard.files = files != NULL ? g_strdupv ((gchar **) files) : NULL;
  rc_post_command (self, cmd);
}
