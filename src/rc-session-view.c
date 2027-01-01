/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>
#include <math.h>

#include "rc-session-view.h"
#include "rdp/rdp-input.h"

#ifdef GDK_WINDOWING_X11
#include <gdk/x11/gdkx.h>
#endif

struct _RcSessionView
{
  GtkWidget parent_instance;

  RcRdpOptions options;
  RcRdpEngine *engine;
  gboolean owns_engine;
  gboolean engine_started;
  gboolean start_pending;
  gboolean secondary;
  gboolean use_all_monitors;
  gboolean multi_mode;
  gint32 region_x;
  gint32 region_y;
  guint32 region_w;
  guint32 region_h;

  gboolean shortcuts_inhibited;
  gboolean ctrl_l, ctrl_r, alt_l, alt_r;
  gboolean chord_active;
  gboolean chord_other;

  GdkTexture *texture;
  guint remote_width;
  guint remote_height;

  GHashTable *pressed_keys; /* set of pressed scancodes */

  guint layout_timeout_id;

  gdouble last_pointer_x;
  gdouble last_pointer_y;
  gboolean pointer_valid;

  gdouble scroll_acc_x;
  gdouble scroll_acc_y;

  gchar *last_remote_text;
  gchar **last_remote_files;

  GtkIMContext *im_context;
  gboolean local_ime;
};

G_DEFINE_FINAL_TYPE (RcSessionView, rc_session_view, GTK_TYPE_WIDGET)

static gdouble rc_session_view_monitor_scale (RcSessionView *self);

enum
{
  SIGNAL_STATE_CHANGED,
  SIGNAL_DISCONNECTED,
  N_SIGNALS,
};

static guint signals[N_SIGNALS];

/* ------------------------------------------------------------------------- */
/* Options helper                                                            */
/* ------------------------------------------------------------------------- */

static void
rc_session_view_copy_options (RcSessionView      *self,
                              const RcRdpOptions *src)
{
  memset (&self->options, 0, sizeof (self->options));
  self->options.port = src->port;
  self->options.width = src->width;
  self->options.height = src->height;
  self->options.scale_percent = src->scale_percent;
  self->options.redirect_clipboard = src->redirect_clipboard;
  self->options.audio_output = src->audio_output;
  self->options.audio_input = src->audio_input;
  self->options.use_all_monitors = src->use_all_monitors;
  self->options.local_ime = src->local_ime;
  self->options.display_scale_percent = src->display_scale_percent;

  self->options.host = g_strdup (src->host);
  self->options.username = g_strdup (src->username);
  self->options.domain = g_strdup (src->domain);
  self->options.password = g_strdup (src->password);
  self->options.drive_path = g_strdup (src->drive_path);
}

/* ------------------------------------------------------------------------- */
/* Certificate dialog                                                        */
/* ------------------------------------------------------------------------- */

static void
rc_session_view_cert_answer (GObject           *dialog,
                             RcRdpCertDecision  decision)
{
  RcRdpEngine *engine;

  if (GPOINTER_TO_INT (g_object_get_data (dialog, "rc-answered")))
    return;

  g_object_set_data (dialog, "rc-answered", GINT_TO_POINTER (1));
  engine = g_object_get_data (dialog, "rc-engine");
  if (engine != NULL)
    rc_rdp_engine_answer_certificate (engine, decision);
}

static void
rc_session_view_cert_response (AdwAlertDialog *dialog,
                               const gchar    *response,
                               gpointer        user_data)
{
  (void) user_data;

  if (g_strcmp0 (response, "store") == 0)
    rc_session_view_cert_answer (G_OBJECT (dialog), RC_RDP_CERT_ACCEPT_STORE);
  else if (g_strcmp0 (response, "once") == 0)
    rc_session_view_cert_answer (G_OBJECT (dialog), RC_RDP_CERT_ACCEPT_ONCE);
  else
    rc_session_view_cert_answer (G_OBJECT (dialog), RC_RDP_CERT_REJECT);
}

static void
rc_session_view_cert_closed (AdwDialog *dialog,
                             gpointer   user_data)
{
  (void) user_data;

  rc_session_view_cert_answer (G_OBJECT (dialog), RC_RDP_CERT_REJECT);
}

static void
rc_session_view_on_certificate_verify (RcRdpEngine  *engine,
                                       RcRdpCertInfo *info,
                                       RcSessionView *self)
{
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (self));
  g_autofree gchar *host_esc = NULL;
  g_autofree gchar *subject_esc = NULL;
  g_autofree gchar *issuer_esc = NULL;
  g_autofree gchar *fp_esc = NULL;
  g_autofree gchar *old_fp_esc = NULL;
  g_autofree gchar *body = NULL;
  const gchar *heading;
  AdwDialog *dialog;

  if (root == NULL)
    {
      rc_rdp_engine_answer_certificate (engine, RC_RDP_CERT_REJECT);
      return;
    }

  host_esc = g_markup_escape_text (info->host != NULL ? info->host : "", -1);
  subject_esc = g_markup_escape_text (info->subject != NULL ? info->subject : "", -1);
  issuer_esc = g_markup_escape_text (info->issuer != NULL ? info->issuer : "", -1);
  fp_esc = g_markup_escape_text (info->fingerprint != NULL ? info->fingerprint : "", -1);

  if (info->changed)
    {
      heading = _("Server Certificate Changed");
      old_fp_esc = g_markup_escape_text (info->old_fingerprint != NULL ? info->old_fingerprint : "", -1);
      body = g_strdup_printf (
        _("The certificate presented by <b>%s</b> has changed.\n\n"
          "This may indicate a machine-in-the-middle attack. Only continue if you trust the new certificate.\n\n"
          "Old fingerprint:\n<tt>%s</tt>\n\n"
          "New fingerprint:\n<tt>%s</tt>"),
        host_esc, old_fp_esc, fp_esc);
    }
  else
    {
      heading = _("New Server Certificate");
      body = g_strdup_printf (
        _("<b>%s</b> presented a certificate that is not trusted yet.\n\n"
          "Subject: %s\nIssuer: %s\n\n"
          "SHA-256 fingerprint:\n<tt>%s</tt>\n\n"
          "Verify this fingerprint with the server administrator before trusting it."),
        host_esc, subject_esc, issuer_esc, fp_esc);
    }

  dialog = adw_alert_dialog_new (heading, body);
  adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog),
                                  "reject", _("Reject"),
                                  "once", _("Accept Once"),
                                  "store", _("Trust and Remember"),
                                  NULL);
  adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "store",
                                            info->changed ? ADW_RESPONSE_DESTRUCTIVE
                                                          : ADW_RESPONSE_SUGGESTED);
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog),
                                         info->changed ? "reject" : "store");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "reject");

  g_object_set_data_full (G_OBJECT (dialog), "rc-engine",
                          g_object_ref (engine), g_object_unref);
  g_signal_connect (dialog, "response",
                    G_CALLBACK (rc_session_view_cert_response), NULL);
  g_signal_connect (dialog, "closed",
                    G_CALLBACK (rc_session_view_cert_closed), NULL);

  adw_dialog_present (dialog, GTK_WIDGET (root));
}

/* ------------------------------------------------------------------------- */
/* Engine wiring                                                             */
/* ------------------------------------------------------------------------- */

static void
rc_session_view_on_frame (RcRdpEngine  *engine,
                          RcRdpFrame   *frame,
                          RcSessionView *self)
{
  GdkTexture *texture;

  (void) engine;

  if (frame->pixels == NULL || frame->width == 0 || frame->height == 0)
    return;

  /* bytes is transfer-none: gdk_memory_texture_new takes its own reference,
   * so pass our borrowed reference directly (an extra ref leaks a whole
   * frame buffer per frame). */
  texture = gdk_memory_texture_new (frame->width, frame->height,
                                    GDK_MEMORY_B8G8R8A8,
                                    frame->pixels,
                                    frame->stride);
  if (self->texture == NULL ||
      (guint) gdk_texture_get_width (self->texture) != frame->width ||
      (guint) gdk_texture_get_height (self->texture) != frame->height)
    g_debug ("Frame texture %ux%u stride %u (widget %dx%d region %ux%u+%d+%d)",
             frame->width, frame->height, frame->stride,
             gtk_widget_get_width (GTK_WIDGET (self)),
             gtk_widget_get_height (GTK_WIDGET (self)),
             self->region_w, self->region_h, (gint) self->region_x, (gint) self->region_y);

  g_clear_object (&self->texture);
  self->texture = texture;
  self->remote_width = frame->width;
  self->remote_height = frame->height;
  gtk_widget_queue_draw (GTK_WIDGET (self));
}

static void
rc_session_view_on_desktop_size (RcRdpEngine  *engine,
                                 guint         width,
                                 guint         height,
                                 RcSessionView *self)
{
  (void) engine;

  self->remote_width = width;
  self->remote_height = height;
}

static void
rc_session_view_on_state_changed (RcRdpEngine  *engine,
                                  guint         state,
                                  RcSessionView *self)
{
  (void) engine;

  g_signal_emit (self, signals[SIGNAL_STATE_CHANGED], 0, state);
}

static void
rc_session_view_on_disconnected (RcRdpEngine  *engine,
                                 guint         error,
                                 const gchar  *detail,
                                 RcSessionView *self)
{
  (void) engine;

  g_signal_emit (self, signals[SIGNAL_DISCONNECTED], 0, error,
                 detail != NULL ? detail : "");
}

/* ------------------------------------------------------------------------- */
/* Clipboard                                                                 */
/* ------------------------------------------------------------------------- */

static void
rc_session_view_on_remote_text (RcRdpEngine  *engine,
                                const gchar  *text,
                                RcSessionView *self)
{
  GdkClipboard *clipboard;

  (void) engine;

  if (text == NULL || text[0] == '\0')
    return;

  g_free (self->last_remote_text);
  self->last_remote_text = g_strdup (text);
  g_strfreev (self->last_remote_files);
  self->last_remote_files = NULL;

  clipboard = gtk_widget_get_clipboard (GTK_WIDGET (self));
  gdk_clipboard_set_text (clipboard, text);
}

static void
rc_session_view_on_remote_files (RcRdpEngine  *engine,
                                 gchar       **paths,
                                 RcSessionView *self)
{
  GdkClipboard *clipboard;
  GdkFileList *file_list;
  GdkContentProvider *provider;
  GFile **files;
  guint n;

  (void) engine;

  if (paths == NULL || paths[0] == NULL)
    return;

  n = g_strv_length (paths);
  g_strfreev (self->last_remote_files);
  self->last_remote_files = g_strdupv (paths);
  g_free (self->last_remote_text);
  self->last_remote_text = NULL;

  files = g_new0 (GFile *, n + 1);
  for (guint i = 0; i < n; i++)
    files[i] = g_file_new_for_path (paths[i]);

  file_list = gdk_file_list_new_from_array (files, n);
  provider = gdk_content_provider_new_typed (GDK_TYPE_FILE_LIST, file_list);
  clipboard = gtk_widget_get_clipboard (GTK_WIDGET (self));
  gdk_clipboard_set_content (clipboard, provider);

  g_object_unref (provider);
  g_object_unref (file_list);
  for (guint i = 0; i < n; i++)
    g_object_unref (files[i]);
  g_free (files);
}

static void
rc_session_view_clipboard_text_ready (GObject      *source,
                                      GAsyncResult *result,
                                      gpointer      user_data)
{
  RcSessionView *self = user_data;
  g_autoptr (GError) error = NULL;
  g_autofree gchar *text = gdk_clipboard_read_text_finish (GDK_CLIPBOARD (source),
                                                           result, &error);

  if (self->engine != NULL &&
      !(text != NULL && self->last_remote_text != NULL &&
        g_strcmp0 (text, self->last_remote_text) == 0))
    rc_rdp_engine_set_local_clipboard (self->engine, text != NULL ? text : "", NULL);

  g_object_unref (self);
}

static void
rc_session_view_clipboard_files_ready (GObject      *source,
                                       GAsyncResult *result,
                                       gpointer      user_data)
{
  RcSessionView *self = user_data;
  g_autoptr (GError) error = NULL;
  const GValue *value = gdk_clipboard_read_value_finish (GDK_CLIPBOARD (source),
                                                         result, &error);

  if (value != NULL && G_VALUE_HOLDS (value, GDK_TYPE_FILE_LIST))
    {
      GdkFileList *file_list = g_value_get_boxed (value);
      GSList *files = file_list != NULL ? gdk_file_list_get_files (file_list) : NULL;
      guint n = g_slist_length (files);

      if (n > 0)
        {
          g_auto (GStrv) paths = g_new0 (gchar *, n + 1);
          guint i = 0;

          for (GSList *l = files; l != NULL && i < n; l = l->next)
            {
              gchar *path = g_file_get_path (G_FILE (l->data));

              if (path != NULL)
                paths[i++] = path;
            }
          paths[i] = NULL;

          if (i > 0)
            {
              if (self->engine != NULL &&
                  !(self->last_remote_files != NULL &&
                    g_strv_equal ((const gchar * const *) paths,
                                  (const gchar * const *) self->last_remote_files)))
                rc_rdp_engine_set_local_clipboard (self->engine, NULL,
                                                   (gchar * const *) paths);
              g_object_unref (self);
              return;
            }
        }
    }

  gdk_clipboard_read_text_async (GDK_CLIPBOARD (source), NULL,
                                 rc_session_view_clipboard_text_ready, self);
}

static void
rc_session_view_clipboard_changed (GdkClipboard  *clipboard,
                                   RcSessionView *self)
{
  if (self->engine == NULL || self->secondary)
    return;

  gdk_clipboard_read_value_async (clipboard, GDK_TYPE_FILE_LIST, G_PRIORITY_DEFAULT,
                                  NULL, rc_session_view_clipboard_files_ready,
                                  g_object_ref (self));
}

static void
rc_session_view_stop_engine (RcSessionView *self)
{
  RcRdpEngine *engine = self->engine;

  if (engine == NULL)
    return;

  self->engine = NULL;
  g_signal_handlers_disconnect_by_data (engine, self);
  if (self->owns_engine)
    {
      rc_rdp_engine_stop (engine);
      self->engine_started = FALSE;
    }
  g_object_unref (engine);
}

/* Computes the remote desktop layout for the given widget size.
 * Auto mode renders at window physical pixels with the monitor's fractional
 * scale as remote DPI (crisp). A custom display scale S behaves like DPI
 * scaling: remote resolution = physical pixels * 100 / S (fewer transmitted
 * pixels, more bandwidth saved for larger S) and the view scales it up by
 * S / 100 locally while the remote runs at 100% DPI. */
static void
rc_session_view_compute_layout (RcSessionView *self,
                                int            width,
                                int            height,
                                RcRdpLayout   *layout)
{
  gdouble monitor_scale = rc_session_view_monitor_scale (self);
  guint custom = self->options.display_scale_percent;
  gdouble pixels_per_logical;
  guint remote_dpi;

  if (custom >= 100 && custom <= 500)
    {
      pixels_per_logical = monitor_scale * 100.0 / (gdouble) custom;
      remote_dpi = 100;
    }
  else
    {
      pixels_per_logical = monitor_scale;
      remote_dpi = (guint) lround (monitor_scale * 100.0);
    }

  rc_rdp_layout_single (layout, (gint) lround (width * pixels_per_logical),
                        (gint) lround (height * pixels_per_logical),
                        (gint) remote_dpi);
}

static void
rc_session_view_update_initial_options (RcSessionView *self)
{
  int width = gtk_widget_get_width (GTK_WIDGET (self));
  int height = gtk_widget_get_height (GTK_WIDGET (self));
  RcRdpLayout layout;

  if (width <= 0 || height <= 0)
    return;

  rc_session_view_compute_layout (self, width, height, &layout);
  self->options.width = layout.monitors[0].width;
  self->options.height = layout.monitors[0].height;
  self->options.scale_percent = layout.monitors[0].scale_percent;
}

static void
rc_session_view_start_engine (RcSessionView *self)
{
  if (self->engine != NULL)
    return;
  self->engine_started = TRUE;
  RcRdpEngine *engine;

  engine = rc_rdp_engine_new (&self->options);
  if (engine == NULL)
    return;

  self->owns_engine = TRUE;
  self->engine_started = TRUE;
  self->engine = engine;
  g_signal_connect (engine, "frame-ready",
                    G_CALLBACK (rc_session_view_on_frame), self);
  g_signal_connect (engine, "desktop-size-changed",
                    G_CALLBACK (rc_session_view_on_desktop_size), self);
  g_signal_connect (engine, "certificate-verify",
                    G_CALLBACK (rc_session_view_on_certificate_verify), self);
  g_signal_connect (engine, "state-changed",
                    G_CALLBACK (rc_session_view_on_state_changed), self);
  g_signal_connect (engine, "disconnected",
                    G_CALLBACK (rc_session_view_on_disconnected), self);
  g_signal_connect (engine, "remote-text",
                    G_CALLBACK (rc_session_view_on_remote_text), self);
  g_signal_connect (engine, "remote-files",
                    G_CALLBACK (rc_session_view_on_remote_files), self);

  rc_rdp_engine_start (engine);
}

/* ------------------------------------------------------------------------- */
/* Layout requests                                                           */
/* ------------------------------------------------------------------------- */

static gdouble
rc_session_view_monitor_scale (RcSessionView *self)
{
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (self));
  GdkDisplay *display = gtk_widget_get_display (GTK_WIDGET (self));
  GdkMonitor *monitor = NULL;
  gdouble result = 1.0;

  if (display == NULL)
    return 1.0;

  if (root != NULL && GTK_IS_NATIVE (root))
    {
      GdkSurface *surface = gtk_native_get_surface (GTK_NATIVE (root));

      if (surface != NULL)
        monitor = gdk_display_get_monitor_at_surface (display, surface);
    }
  if (monitor == NULL)
    {
      g_autoptr (GListModel) monitors = gdk_display_get_monitors (display);

      if (monitors != NULL && g_list_model_get_n_items (monitors) > 0)
        monitor = g_list_model_get_item (monitors, 0);
      if (monitor != NULL)
        {
          result = gdk_monitor_get_scale (monitor);
          g_object_unref (monitor);
          return MAX (1.0, result);
        }
      return 1.0;
    }

  if (!gdk_monitor_is_valid (monitor))
    return 1.0;

  result = gdk_monitor_get_scale (monitor);
  return MAX (1.0, result);
}

static gboolean
rc_session_view_layout_timeout (gpointer user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);
  int width = gtk_widget_get_width (GTK_WIDGET (self));
  int height = gtk_widget_get_height (GTK_WIDGET (self));
  RcRdpLayout layout;

  self->layout_timeout_id = 0;

  if (self->multi_mode || self->secondary || self->engine == NULL)
    return G_SOURCE_REMOVE;
  if (width <= 0 || height <= 0)
    return G_SOURCE_REMOVE;

  rc_session_view_compute_layout (self, width, height, &layout);
  g_debug ("Request layout %ux%u@%u%% (widget %dx%d, monitor scale %.3f, display scale %u)",
           layout.monitors[0].width, layout.monitors[0].height,
           layout.monitors[0].scale_percent, width, height,
           rc_session_view_monitor_scale (self), self->options.display_scale_percent);
  self->options.width = layout.monitors[0].width;
  self->options.height = layout.monitors[0].height;
  self->options.scale_percent = layout.monitors[0].scale_percent;
  rc_rdp_engine_request_layout (self->engine, &layout);

  return G_SOURCE_REMOVE;
}

static void
rc_session_view_schedule_layout (RcSessionView *self)
{
  if (self->multi_mode || self->secondary)
    return;

  g_clear_handle_id (&self->layout_timeout_id, g_source_remove);
  self->layout_timeout_id = g_timeout_add (250, rc_session_view_layout_timeout, self);
}

/* ------------------------------------------------------------------------- */
/* GtkWidget vfuncs                                                          */
/* ------------------------------------------------------------------------- */

static void
rc_session_view_size_allocate (GtkWidget *widget,
                               int        width,
                               int        height,
                               int        baseline)
{
  RcSessionView *self = RC_SESSION_VIEW (widget);

  GTK_WIDGET_CLASS (rc_session_view_parent_class)->size_allocate (widget, width, height, baseline);

  if (width <= 0 || height <= 0)
    return;

  if (self->start_pending)
    {
      self->start_pending = FALSE;
      rc_session_view_update_initial_options (self);
      if (!self->multi_mode && !self->secondary)
        {
          RcRdpLayout layout;

          rc_rdp_layout_single (&layout, self->options.width, self->options.height,
                                self->options.scale_percent);
          rc_session_view_start_engine (self);
          if (self->engine != NULL)
            rc_rdp_engine_request_layout (self->engine, &layout);
        }
      return;
    }

  rc_session_view_schedule_layout (self);
}

static void
rc_session_view_frame_bounds (RcSessionView *self,
                              int            aw,
                              int            ah,
                              gdouble       *dx,
                              gdouble       *dy,
                              gdouble       *dw,
                              gdouble       *dh)
{
  gdouble tw, th, sx, sy, scale;

  *dx = 0.0;
  *dy = 0.0;
  *dw = aw;
  *dh = ah;

  if (self->region_w > 0 && self->region_h > 0)
    return;
  if (self->texture == NULL)
    return;

  tw = (gdouble) gdk_texture_get_width (self->texture);
  th = (gdouble) gdk_texture_get_height (self->texture);
  if (tw <= 0.0 || th <= 0.0)
    return;

  sx = (gdouble) aw / tw;
  sy = (gdouble) ah / th;
  scale = MIN (sx, sy);
  *dw = tw * scale;
  *dh = th * scale;
  *dx = ((gdouble) aw - *dw) / 2.0;
  *dy = ((gdouble) ah - *dh) / 2.0;
}

static void
rc_session_view_snapshot (GtkWidget   *widget,
                          GtkSnapshot *snapshot)
{
  RcSessionView *self = RC_SESSION_VIEW (widget);
  int width = gtk_widget_get_width (widget);
  int height = gtk_widget_get_height (widget);
  const GdkRGBA black = { 0.0f, 0.0f, 0.0f, 1.0f };

  if (width <= 0 || height <= 0)
    return;

  gtk_snapshot_append_color (snapshot, &black, &GRAPHENE_RECT_INIT (0, 0, width, height));

  if (self->texture != NULL &&
      gdk_texture_get_width (self->texture) > 0 &&
      gdk_texture_get_height (self->texture) > 0)
    {
      if (self->region_w > 0 && self->region_h > 0)
        {
          gdouble sx = (gdouble) width / (gdouble) self->region_w;
          gdouble sy = (gdouble) height / (gdouble) self->region_h;
          gdouble tw = (gdouble) gdk_texture_get_width (self->texture);
          gdouble th = (gdouble) gdk_texture_get_height (self->texture);

          gtk_snapshot_push_clip (snapshot, &GRAPHENE_RECT_INIT (0, 0, width, height));
          gtk_snapshot_translate (snapshot,
                                  &GRAPHENE_POINT_INIT (-self->region_x * sx,
                                                        -self->region_y * sy));
          gtk_snapshot_append_texture (snapshot, self->texture,
                                       &GRAPHENE_RECT_INIT (0, 0, tw * sx, th * sy));
          gtk_snapshot_pop (snapshot);
        }
      else
        {
          gdouble dx, dy, dw, dh;

          rc_session_view_frame_bounds (self, width, height, &dx, &dy, &dw, &dh);
          gtk_snapshot_append_texture (snapshot, self->texture,
                                       &GRAPHENE_RECT_INIT (dx, dy, dw, dh));
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Input                                                                     */
/* ------------------------------------------------------------------------- */

static guint
rc_session_view_normalize_keycode (guint keycode)
{
  /* GDK uses X11-style keycodes (evdev + 8) on both Wayland and X11. */
  return keycode >= 8 ? keycode - 8 : keycode;
}

static void
rc_session_view_im_commit (GtkIMContext *context,
                           const gchar  *str,
                           gpointer      user_data)
{
  RcSessionView *self = user_data;

  (void) context;

  if (self->engine == NULL || str == NULL)
    return;

  for (const gchar *p = str; *p != '\0'; p = g_utf8_next_char (p))
    {
      gunichar wc = g_utf8_get_char (p);

      if (wc != 0)
        rc_rdp_engine_send_unicode (self->engine, wc);
    }
}

static void
rc_session_view_im_update_cursor (RcSessionView *self)
{
  GdkRectangle rect;
  int width, height;

  if (self->im_context == NULL)
    return;

  width = gtk_widget_get_width (GTK_WIDGET (self));
  height = gtk_widget_get_height (GTK_WIDGET (self));
  if (self->pointer_valid)
    {
      rect.x = (int) CLAMP (self->last_pointer_x, 0, MAX (0, width - 1));
      rect.y = (int) CLAMP (self->last_pointer_y, 0, MAX (0, height - 1));
    }
  else
    {
      rect.x = width / 2;
      rect.y = MIN (24, MAX (0, height - 1));
    }
  rect.width = 1;
  rect.height = 20;

  gtk_im_context_set_cursor_location (self->im_context, &rect);
}

static gboolean
rc_session_view_im_filter (RcSessionView *self,
                           GdkEvent      *event)
{
  if (!self->local_ime || self->im_context == NULL || event == NULL)
    return FALSE;

  rc_session_view_im_update_cursor (self);
  return gtk_im_context_filter_keypress (self->im_context, event);
}

static void
rc_session_view_inhibit_shortcuts (RcSessionView *self)
{
  GtkRoot *root;
  GdkSurface *surface;

  if (self->shortcuts_inhibited)
    return;

  root = gtk_widget_get_root (GTK_WIDGET (self));
  if (root == NULL || !GTK_IS_NATIVE (root))
    return;
  surface = gtk_native_get_surface (GTK_NATIVE (root));
  if (surface == NULL || !GDK_IS_TOPLEVEL (surface))
    return;

  gdk_toplevel_inhibit_system_shortcuts (GDK_TOPLEVEL (surface), NULL);
  self->shortcuts_inhibited = TRUE;
}

static void
rc_session_view_restore_shortcuts (RcSessionView *self)
{
  GtkRoot *root;
  GdkSurface *surface;

  if (!self->shortcuts_inhibited)
    return;

  root = gtk_widget_get_root (GTK_WIDGET (self));
  if (root != NULL && GTK_IS_NATIVE (root))
    {
      surface = gtk_native_get_surface (GTK_NATIVE (root));
      if (surface != NULL && GDK_IS_TOPLEVEL (surface))
        gdk_toplevel_restore_system_shortcuts (GDK_TOPLEVEL (surface));
    }
  self->shortcuts_inhibited = FALSE;
}

static gboolean
rc_session_view_key_pressed (GtkEventControllerKey *controller,
                             guint                  keyval,
                             guint                  keycode,
                             GdkModifierType        state,
                             gpointer               user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);
  GdkEvent *event = gtk_event_controller_get_current_event (GTK_EVENT_CONTROLLER (controller));
  guint hardware = event != NULL ? gdk_key_event_get_keycode (event) : keycode;
  guint evdev = rc_session_view_normalize_keycode (hardware);
  guint16 scancode;
  gboolean repeat;
  gboolean is_ctrl, is_alt;

  (void) keyval;
  (void) state;

  if (rc_session_view_im_filter (self, event))
    {
      rc_session_view_inhibit_shortcuts (self);

      return TRUE;
    }

  scancode = rc_rdp_scancode_from_evdev (evdev);
  if (scancode == 0)
    return FALSE;

  rc_session_view_inhibit_shortcuts (self);

  /* Track a Ctrl+Alt tap so the user can hand keyboard shortcuts back to
   * the local compositor without disconnecting. */
  is_ctrl = evdev == 29 || evdev == 97;
  is_alt = evdev == 56 || evdev == 100;
  if (evdev == 29)
    self->ctrl_l = TRUE;
  else if (evdev == 97)
    self->ctrl_r = TRUE;
  else if (evdev == 56)
    self->alt_l = TRUE;
  else if (evdev == 100)
    self->alt_r = TRUE;

  if ((self->ctrl_l || self->ctrl_r) && (self->alt_l || self->alt_r))
    {
      if (!self->chord_active)
        {
          self->chord_active = TRUE;
          self->chord_other = FALSE;
        }
    }
  else if (self->chord_active && !is_ctrl && !is_alt)
    {
      self->chord_other = TRUE;
    }

  repeat = g_hash_table_contains (self->pressed_keys, GUINT_TO_POINTER (scancode));
  if (!repeat)
    g_hash_table_add (self->pressed_keys, GUINT_TO_POINTER (scancode));

  if (self->engine != NULL)
    rc_rdp_engine_send_key (self->engine, scancode, TRUE, repeat);

  return TRUE;
}

static gboolean
rc_session_view_key_released (GtkEventControllerKey *controller,
                              guint                  keyval,
                              guint                  keycode,
                              GdkModifierType        state,
                              gpointer               user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);
  GdkEvent *event = gtk_event_controller_get_current_event (GTK_EVENT_CONTROLLER (controller));
  guint hardware = event != NULL ? gdk_key_event_get_keycode (event) : keycode;
  guint evdev;
  guint16 scancode;
  gboolean is_ctrl, is_alt;

  (void) keyval;
  (void) state;

  if (rc_session_view_im_filter (self, event))
    return TRUE;

  evdev = rc_session_view_normalize_keycode (hardware);
  scancode = rc_rdp_scancode_from_evdev (evdev);
  if (scancode == 0)
    return FALSE;

  if (evdev == 29)
    self->ctrl_l = FALSE;
  else if (evdev == 97)
    self->ctrl_r = FALSE;
  else if (evdev == 56)
    self->alt_l = FALSE;
  else if (evdev == 100)
    self->alt_r = FALSE;

  is_ctrl = evdev == 29 || evdev == 97;
  is_alt = evdev == 56 || evdev == 100;
  if (self->chord_active && !(self->ctrl_l || self->ctrl_r) &&
      !(self->alt_l || self->alt_r))
    {
      if (!self->chord_other)
        rc_session_view_restore_shortcuts (self);
      self->chord_active = FALSE;
      self->chord_other = FALSE;
    }
  (void) is_ctrl;
  (void) is_alt;

  g_hash_table_remove (self->pressed_keys, GUINT_TO_POINTER (scancode));

  if (self->engine != NULL)
    rc_rdp_engine_send_key (self->engine, scancode, FALSE, FALSE);

  return TRUE;
}

static void
rc_session_view_release_all_keys (RcSessionView *self)
{
  GHashTableIter iter;
  gpointer key;

  if (self->engine != NULL)
    {
      g_hash_table_iter_init (&iter, self->pressed_keys);
      while (g_hash_table_iter_next (&iter, &key, NULL))
        rc_rdp_engine_send_key (self->engine, (guint16) GPOINTER_TO_UINT (key), FALSE, FALSE);
    }

  g_hash_table_remove_all (self->pressed_keys);
}

static void
rc_session_view_focus_enter (GtkEventControllerFocus *controller,
                             gpointer                 user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);

  (void) controller;

  rc_session_view_inhibit_shortcuts (self);
  if (self->local_ime && self->im_context != NULL)
    gtk_im_context_focus_in (self->im_context);
}

static void
rc_session_view_focus_leave (GtkEventControllerFocus *controller,
                             gpointer                 user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);

  (void) controller;

  rc_session_view_release_all_keys (self);
  rc_session_view_restore_shortcuts (self);
  if (self->im_context != NULL)
    {
      gtk_im_context_focus_out (self->im_context);
      gtk_im_context_reset (self->im_context);
    }
  self->ctrl_l = self->ctrl_r = self->alt_l = self->alt_r = FALSE;
  self->chord_active = FALSE;
  self->chord_other = FALSE;
}

static gboolean
rc_session_view_map_coords (RcSessionView *self,
                            gdouble        x,
                            gdouble        y,
                            guint16       *rx,
                            guint16       *ry)
{
  int aw = gtk_widget_get_width (GTK_WIDGET (self));
  int ah = gtk_widget_get_height (GTK_WIDGET (self));
  gdouble px, py;

  if (aw <= 0 || ah <= 0)
    return FALSE;

  if (self->region_w > 0 && self->region_h > 0)
    {
      px = self->region_x + CLAMP (x * (gdouble) self->region_w / aw, 0.0,
                                   (gdouble) self->region_w - 1.0);
      py = self->region_y + CLAMP (y * (gdouble) self->region_h / ah, 0.0,
                                   (gdouble) self->region_h - 1.0);
    }
  else
    {
      gdouble dx, dy, dw, dh;

      if (self->remote_width == 0 || self->remote_height == 0)
        return FALSE;

      rc_session_view_frame_bounds (self, aw, ah, &dx, &dy, &dw, &dh);
      if (dw <= 0.0 || dh <= 0.0)
        return FALSE;

      px = CLAMP ((x - dx) * (gdouble) self->remote_width / dw, 0.0,
                  (gdouble) self->remote_width - 1.0);
      py = CLAMP ((y - dy) * (gdouble) self->remote_height / dh, 0.0,
                  (gdouble) self->remote_height - 1.0);
    }

  *rx = (guint16) (px + 0.5);
  *ry = (guint16) (py + 0.5);

  return TRUE;
}

static guint
rc_session_view_rdp_button (guint gdk_button)
{
  switch (gdk_button)
    {
    case GDK_BUTTON_PRIMARY:
      return 1; /* left */
    case GDK_BUTTON_SECONDARY:
      return 2; /* right */
    case GDK_BUTTON_MIDDLE:
      return 4; /* middle */
    default:
      return 0;
    }
}

static void
rc_session_view_click_pressed (GtkGestureClick *gesture,
                               gint             n_press,
                               gdouble          x,
                               gdouble          y,
                               gpointer         user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);
  guint button = rc_session_view_rdp_button (gtk_gesture_single_get_current_button (GTK_GESTURE_SINGLE (gesture)));
  guint16 rx, ry;

  (void) n_press;

  gtk_widget_grab_focus (GTK_WIDGET (self));
  self->last_pointer_x = x;
  self->last_pointer_y = y;
  self->pointer_valid = TRUE;

  if (button == 0 || self->engine == NULL)
    return;
  if (!rc_session_view_map_coords (self, x, y, &rx, &ry))
    return;

  rc_rdp_engine_send_mouse_button (self->engine, rx, ry, button, TRUE);
}

static void
rc_session_view_click_released (GtkGestureClick *gesture,
                                gint             n_press,
                                gdouble          x,
                                gdouble          y,
                                gpointer         user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);
  guint button = rc_session_view_rdp_button (gtk_gesture_single_get_current_button (GTK_GESTURE_SINGLE (gesture)));
  guint16 rx, ry;

  (void) n_press;

  self->last_pointer_x = x;
  self->last_pointer_y = y;
  self->pointer_valid = TRUE;

  if (button == 0 || self->engine == NULL)
    return;
  if (!rc_session_view_map_coords (self, x, y, &rx, &ry))
    return;

  rc_rdp_engine_send_mouse_button (self->engine, rx, ry, button, FALSE);
}

static void
rc_session_view_motion (GtkEventControllerMotion *controller,
                        gdouble                   x,
                        gdouble                   y,
                        gpointer                  user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);
  guint16 rx, ry;

  (void) controller;

  self->last_pointer_x = x;
  self->last_pointer_y = y;
  self->pointer_valid = TRUE;

  if (self->engine == NULL)
    return;
  if (!rc_session_view_map_coords (self, x, y, &rx, &ry))
    return;

  rc_rdp_engine_send_mouse_move (self->engine, rx, ry);
}

static gboolean
rc_session_view_scroll (GtkEventControllerScroll *controller,
                        gdouble                   dx,
                        gdouble                   dy,
                        gpointer                  user_data)
{
  RcSessionView *self = RC_SESSION_VIEW (user_data);
  guint16 rx, ry;
  gint steps;

  (void) controller;

  if (self->engine == NULL || !self->pointer_valid)
    return FALSE;
  if (!rc_session_view_map_coords (self, self->last_pointer_x, self->last_pointer_y, &rx, &ry))
    return FALSE;

  self->scroll_acc_y += dy;
  self->scroll_acc_x += dx;

  if (ABS (self->scroll_acc_y) >= 1.0)
    {
      steps = (gint) self->scroll_acc_y;
      self->scroll_acc_y -= steps;
      /* GTK: positive dy scrolls down; RDP: negative rotation scrolls down. */
      rc_rdp_engine_send_mouse_wheel (self->engine, rx, ry, -steps * 120, FALSE);
    }

  if (ABS (self->scroll_acc_x) >= 1.0)
    {
      steps = (gint) self->scroll_acc_x;
      self->scroll_acc_x -= steps;
      rc_rdp_engine_send_mouse_wheel (self->engine, rx, ry, steps * 120, TRUE);
    }

  return TRUE;
}

/* ------------------------------------------------------------------------- */
/* GObject                                                                   */
/* ------------------------------------------------------------------------- */

static void
rc_session_view_dispose (GObject *object)
{
  RcSessionView *self = RC_SESSION_VIEW (object);

  g_clear_handle_id (&self->layout_timeout_id, g_source_remove);
  rc_session_view_restore_shortcuts (self);
  rc_session_view_stop_engine (self);

  G_OBJECT_CLASS (rc_session_view_parent_class)->dispose (object);
}

static void
rc_session_view_finalize (GObject *object)
{
  RcSessionView *self = RC_SESSION_VIEW (object);

  g_clear_object (&self->texture);
  g_clear_pointer (&self->pressed_keys, g_hash_table_unref);
  g_clear_pointer (&self->last_remote_text, g_free);
  g_clear_pointer (&self->last_remote_files, g_strfreev);
  g_clear_object (&self->im_context);
  rc_rdp_options_clear (&self->options);

  G_OBJECT_CLASS (rc_session_view_parent_class)->finalize (object);
}

static void
rc_session_view_class_init (RcSessionViewClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->dispose = rc_session_view_dispose;
  object_class->finalize = rc_session_view_finalize;

  widget_class->size_allocate = rc_session_view_size_allocate;
  widget_class->snapshot = rc_session_view_snapshot;

  signals[SIGNAL_STATE_CHANGED] =
    g_signal_new ("state-changed",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 1, G_TYPE_UINT);

  signals[SIGNAL_DISCONNECTED] =
    g_signal_new ("disconnected",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, g_cclosure_marshal_generic,
                  G_TYPE_NONE, 2, G_TYPE_UINT, G_TYPE_STRING);
}

static void
rc_session_view_init (RcSessionView *self)
{
  GtkEventController *key_controller;
  GtkEventController *focus_controller;
  GtkGesture *click;
  GtkEventController *motion;
  GtkEventController *scroll;

  gtk_widget_set_hexpand (GTK_WIDGET (self), TRUE);
  gtk_widget_set_vexpand (GTK_WIDGET (self), TRUE);
  gtk_widget_set_focusable (GTK_WIDGET (self), TRUE);
  gtk_widget_set_overflow (GTK_WIDGET (self), GTK_OVERFLOW_HIDDEN);

  self->pressed_keys = g_hash_table_new (g_direct_hash, g_direct_equal);

  key_controller = gtk_event_controller_key_new ();
  gtk_event_controller_set_propagation_phase (key_controller, GTK_PHASE_CAPTURE);
  g_signal_connect (key_controller, "key-pressed",
                    G_CALLBACK (rc_session_view_key_pressed), self);
  g_signal_connect (key_controller, "key-released",
                    G_CALLBACK (rc_session_view_key_released), self);
  gtk_widget_add_controller (GTK_WIDGET (self), key_controller);

  focus_controller = gtk_event_controller_focus_new ();
  g_signal_connect (focus_controller, "enter",
                    G_CALLBACK (rc_session_view_focus_enter), self);
  g_signal_connect (focus_controller, "leave",
                    G_CALLBACK (rc_session_view_focus_leave), self);
  gtk_widget_add_controller (GTK_WIDGET (self), focus_controller);

  click = gtk_gesture_click_new ();
  gtk_gesture_single_set_button (GTK_GESTURE_SINGLE (click), 0);
  g_signal_connect (click, "pressed",
                    G_CALLBACK (rc_session_view_click_pressed), self);
  g_signal_connect (click, "released",
                    G_CALLBACK (rc_session_view_click_released), self);
  gtk_widget_add_controller (GTK_WIDGET (self), GTK_EVENT_CONTROLLER (click));

  motion = gtk_event_controller_motion_new ();
  g_signal_connect (motion, "motion",
                    G_CALLBACK (rc_session_view_motion), self);
  gtk_widget_add_controller (GTK_WIDGET (self), motion);

  scroll = gtk_event_controller_scroll_new (GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
  g_signal_connect (scroll, "scroll",
                    G_CALLBACK (rc_session_view_scroll), self);
  gtk_widget_add_controller (GTK_WIDGET (self), scroll);

  g_signal_connect_object (gtk_widget_get_clipboard (GTK_WIDGET (self)), "changed",
                           G_CALLBACK (rc_session_view_clipboard_changed), self, 0);
}

RcSessionView *
rc_session_view_new (const RcRdpOptions *options)
{
  RcSessionView *self;

  g_return_val_if_fail (options != NULL, NULL);

  self = g_object_new (RC_TYPE_SESSION_VIEW, NULL);
  rc_session_view_copy_options (self, options);
  /* Defer connecting until the first allocation so the initial remote
   * desktop matches the widget size and aspect ratio exactly. */
  self->start_pending = TRUE;

  return self;
}

void
rc_session_view_disconnect (RcSessionView *self)
{
  g_return_if_fail (RC_IS_SESSION_VIEW (self));

  self->start_pending = FALSE;
  rc_session_view_stop_engine (self);
}

void
rc_session_view_reconnect (RcSessionView *self)
{
  g_return_if_fail (RC_IS_SESSION_VIEW (self));

  rc_session_view_stop_engine (self);
  g_clear_object (&self->texture);
  self->remote_width = 0;
  self->remote_height = 0;
  g_hash_table_remove_all (self->pressed_keys);
  gtk_widget_queue_draw (GTK_WIDGET (self));
  rc_session_view_update_initial_options (self);
  rc_session_view_start_engine (self);
  if (self->engine != NULL)
    {
      RcRdpLayout layout;

      rc_rdp_layout_single (&layout, self->options.width, self->options.height,
                            self->options.scale_percent);
      rc_rdp_engine_request_layout (self->engine, &layout);
    }
}

void
rc_session_view_set_multi_mode (RcSessionView *self,
                                gboolean       multi)
{
  g_return_if_fail (RC_IS_SESSION_VIEW (self));

  self->multi_mode = multi;
  if (multi)
    g_clear_handle_id (&self->layout_timeout_id, g_source_remove);
}

void
rc_session_view_set_region (RcSessionView *self,
                            gint32         x,
                            gint32         y,
                            guint32        width,
                            guint32        height)
{
  g_return_if_fail (RC_IS_SESSION_VIEW (self));

  self->region_x = width > 0 ? x : 0;
  self->region_y = height > 0 ? y : 0;
  self->region_w = width;
  self->region_h = height;
  gtk_widget_queue_draw (GTK_WIDGET (self));
}

void
rc_session_view_request_single_layout (RcSessionView *self)
{
  g_return_if_fail (RC_IS_SESSION_VIEW (self));

  rc_session_view_schedule_layout (self);
}

RcRdpEngine *
rc_session_view_get_engine (RcSessionView *self)
{
  g_return_val_if_fail (RC_IS_SESSION_VIEW (self), NULL);

  return self->engine;
}


RcSessionView *
rc_session_view_new_secondary (RcRdpEngine *engine,
                               gint32       x,
                               gint32       y,
                               guint32      width,
                               guint32      height)
{
  RcSessionView *self;

  g_return_val_if_fail (RC_IS_RDP_ENGINE (engine), NULL);

  self = g_object_new (RC_TYPE_SESSION_VIEW, NULL);
  self->secondary = TRUE;
  self->owns_engine = FALSE;
  self->region_x = x;
  self->region_y = y;
  self->region_w = width;
  self->region_h = height;
  self->engine = g_object_ref (engine);

  g_signal_connect (engine, "frame-ready",
                    G_CALLBACK (rc_session_view_on_frame), self);
  g_signal_connect (engine, "desktop-size-changed",
                    G_CALLBACK (rc_session_view_on_desktop_size), self);

  return self;
}

void
rc_session_view_set_local_ime (RcSessionView *self,
                               gboolean       enabled)
{
  g_return_if_fail (RC_IS_SESSION_VIEW (self));

  if (enabled == self->local_ime &&
      (!enabled || self->im_context != NULL))
    return;

  if (enabled && self->im_context == NULL)
    {
      self->im_context = gtk_im_multicontext_new ();
      gtk_im_context_set_client_widget (self->im_context, GTK_WIDGET (self));
      g_signal_connect (self->im_context, "commit",
                        G_CALLBACK (rc_session_view_im_commit), self);
    }

  self->local_ime = enabled;
  if (self->im_context != NULL)
    {
      if (enabled)
        {
          gtk_im_context_reset (self->im_context);
          if (gtk_widget_has_focus (GTK_WIDGET (self)))
            gtk_im_context_focus_in (self->im_context);
        }
      else
        {
          gtk_im_context_focus_out (self->im_context);
          gtk_im_context_reset (self->im_context);
        }
    }
}

gboolean
rc_session_view_get_local_ime (RcSessionView *self)
{
  g_return_val_if_fail (RC_IS_SESSION_VIEW (self), FALSE);

  return self->local_ime;
}

void
rc_session_view_send_ctrl_alt_del (RcSessionView *self)
{
  g_return_if_fail (RC_IS_SESSION_VIEW (self));

  if (self->engine != NULL)
    rc_rdp_engine_send_ctrl_alt_del (self->engine);
}
