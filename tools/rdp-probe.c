/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Headless development probe for the RDP engine.
 *
 * Environment variables:
 *   RC_RDP_HOST           server host (required)
 *   RC_RDP_PORT           server port (default 3389)
 *   RC_RDP_USER           username
 *   RC_RDP_PASS           password
 *   RC_RDP_DOMAIN         domain (optional)
 *   RC_RDP_WIDTH          initial width (default 1280)
 *   RC_RDP_HEIGHT         initial height (default 720)
 *   RC_RDP_SECONDS        how long to stay connected (default 8)
 *   RC_RDP_CERT           certificate decision: once (default), store, reject
 *   RC_RDP_RESIZE_TEST    if set, exercise odd-width and real resize requests
 *
 * Passwords are never printed. Frame data is only counted.
 */

#include <glib.h>
#include <gio/gio.h>

#include "rdp/rdp-engine.h"

typedef struct
{
  GMainLoop *loop;
  RcRdpEngine *engine;
  guint frame_count;
  guint width;
  guint height;
  guint size_events;
  guint max_send_seen;
  gboolean connected;
  gboolean resize_test;
  gboolean resize_stage1_sent;
  gboolean resize_stage2_sent;
  guint odd_repeat_id;
  GBytes *last_pixels;
  guint last_width;
  guint last_height;
  guint last_stride;
} Probe;

static gboolean
probe_dump_cb (gpointer data)
{
  Probe *probe = data;
  const char *dump = g_getenv ("RC_RDP_DUMP_FRAME");

  if (dump != NULL && probe->last_pixels != NULL)
    {
      gsize size = 0;
      const guint8 *data8 = g_bytes_get_data (probe->last_pixels, &size);
      g_autofree gchar *meta = g_strdup_printf ("%s.meta", dump);

      if (g_file_set_contents (dump, (const gchar *) data8, (gssize) size, NULL))
        {
          g_autofree gchar *m = g_strdup_printf ("%u %u %u\n", probe->last_width,
                                                 probe->last_height, probe->last_stride);

          g_file_set_contents (meta, m, -1, NULL);
          g_print ("PROBE: dumped settled frame %ux%u (frames=%u)\n",
                   probe->last_width, probe->last_height, probe->frame_count);
        }
    }

  return G_SOURCE_REMOVE;
}

static guint env_uint (const char *name, guint fallback);

static gboolean
probe_mouse_move_cb (gpointer data)
{
  Probe *probe = data;

  g_print ("PROBE: mouse move -> (355,695) frames_so_far=%u\n", probe->frame_count);
  rc_rdp_engine_send_mouse_move (probe->engine,
                                 (guint16) env_uint ("RC_RDP_MOUSE_X", 355),
                                 (guint16) env_uint ("RC_RDP_MOUSE_Y", 695));
  return G_SOURCE_REMOVE;
}

static gboolean
probe_mouse_down_cb (gpointer data)
{
  Probe *probe = data;

  g_print ("PROBE: mouse button 1 down frames_so_far=%u\n", probe->frame_count);
  rc_rdp_engine_send_mouse_button (probe->engine,
                                   (guint16) env_uint ("RC_RDP_MOUSE_X", 355),
                                   (guint16) env_uint ("RC_RDP_MOUSE_Y", 695), 1, TRUE);
  return G_SOURCE_REMOVE;
}

static gboolean
probe_mouse_up_cb (gpointer data)
{
  Probe *probe = data;

  g_print ("PROBE: mouse button 1 up frames_so_far=%u\n", probe->frame_count);
  rc_rdp_engine_send_mouse_button (probe->engine,
                                   (guint16) env_uint ("RC_RDP_MOUSE_X", 355),
                                   (guint16) env_uint ("RC_RDP_MOUSE_Y", 695), 1, FALSE);
  return G_SOURCE_REMOVE;
}

static gboolean
probe_mouse_report_cb (gpointer data)
{
  Probe *probe = data;

  g_print ("PROBE: after click frames=%u\n", probe->frame_count);
  return G_SOURCE_REMOVE;
}

static gboolean
probe_key_down_cb (gpointer data)
{
  Probe *probe = data;

  g_print ("PROBE: key Win down\n");
  rc_rdp_engine_send_key (probe->engine, 0x5b | 0x100, TRUE, FALSE);
  return G_SOURCE_REMOVE;
}

static gboolean
probe_key_up_cb (gpointer data)
{
  Probe *probe = data;

  g_print ("PROBE: key Win up\n");
  rc_rdp_engine_send_key (probe->engine, 0x5b | 0x100, FALSE, FALSE);
  return G_SOURCE_REMOVE;
}

static gboolean
probe_clipboard_stage (gpointer data)
{
  Probe *probe = data;
  const char *text = g_getenv ("RC_RDP_LOCAL_TEXT");
  const char *file = g_getenv ("RC_RDP_LOCAL_FILE");

  if (text != NULL && text[0] != '\0')
    {
      g_print ("PROBE: set local text clipboard (len=%zu)\n", strlen (text));
      rc_rdp_engine_set_local_clipboard (probe->engine, text, NULL);
    }
  if (file != NULL && file[0] != '\0')
    {
      gchar *files[] = { (gchar *) file, NULL };

      g_print ("PROBE: set local file clipboard (%s)\n", file);
      rc_rdp_engine_set_local_clipboard (probe->engine, NULL, files);
    }

  return G_SOURCE_REMOVE;
}

static void
probe_on_remote_text (RcRdpEngine *engine,
                      const gchar *text,
                      gpointer     user_data)
{
  (void) engine;
  (void) user_data;
  g_print ("PROBE: REMOTE_TEXT len=%zu\n", text != NULL ? strlen (text) : 0);
}

static void
probe_on_remote_files (RcRdpEngine *engine,
                       gchar      **paths,
                       gpointer     user_data)
{
  (void) engine;
  (void) user_data;
  g_print ("PROBE: REMOTE_FILES count=%u\n", paths != NULL ? g_strv_length (paths) : 0);
}

static guint
env_uint (const char *name,
          guint       fallback)
{
  const char *value = g_getenv (name);
  guint64 parsed;

  if (value == NULL || value[0] == '\0')
    return fallback;
  parsed = g_ascii_strtoull (value, NULL, 10);
  if (parsed == 0)
    return fallback;
  return (guint) parsed;
}

static void
probe_request (Probe *probe,
               gint   width,
               gint   height,
               gint   scale)
{
  RcRdpLayout layout;

  rc_rdp_layout_single (&layout, width, height, scale);
  rc_rdp_engine_request_layout (probe->engine, &layout);
}

static gboolean
probe_resize_stage1 (gpointer data)
{
  Probe *probe = data;

  probe->resize_stage1_sent = TRUE;
  if (g_getenv ("RC_RDP_MULTI_TEST") != NULL)
    {
      RcRdpLayout multi = { 0 };

      multi.n_monitors = 2;
      multi.monitors[0].x = 0;
      multi.monitors[0].y = 0;
      multi.monitors[0].width = 1280;
      multi.monitors[0].height = 720;
      multi.monitors[0].scale_percent = 100;
      multi.monitors[0].primary = TRUE;
      multi.monitors[1].x = 1280;
      multi.monitors[1].y = 0;
      multi.monitors[1].width = 1024;
      multi.monitors[1].height = 768;
      multi.monitors[1].scale_percent = 100;
      g_print ("PROBE: request multi layout 1280x720@0,0 + 1024x768@1280,0\n");
      rc_rdp_engine_request_layout (probe->engine, &multi);
    }
  else
    {
      g_print ("PROBE: request 1600x900@100\n");
      probe_request (probe, 1600, 900, 100);
    }
  return G_SOURCE_REMOVE;
}

static gboolean
probe_resize_stage2 (gpointer data)
{
  Probe *probe = data;

  probe->resize_stage2_sent = TRUE;
  g_print ("PROBE: request odd 1281x721@100 (normalizes to 1280x720)\n");
  probe_request (probe, 1281, 721, 100);
  return G_SOURCE_REMOVE;
}

static gboolean
probe_odd_repeat (gpointer data)
{
  Probe *probe = data;

  /* Simulates a UI repeatedly reporting a one-pixel-different odd width.
   * Engine-side normalization must collapse all of these into no new sends. */
  probe_request (probe, 1281, 721, 100);
  return G_SOURCE_CONTINUE;
}

static gboolean
probe_finish_timeout (gpointer data)
{
  Probe *probe = data;

  g_main_loop_quit (probe->loop);
  return G_SOURCE_REMOVE;
}

static void
probe_on_certificate (RcRdpEngine  *engine,
                      RcRdpCertInfo *info,
                      gpointer      user_data)
{
  const char *policy = g_getenv ("RC_RDP_CERT");
  RcRdpCertDecision decision = RC_RDP_CERT_ACCEPT_ONCE;

  (void) user_data;

  g_print ("PROBE: CERT host=%s port=%u changed=%s subject=\"%s\" issuer=\"%s\" fp=%s old_fp=%s\n",
           info->host, (guint) info->port, info->changed ? "yes" : "no",
           info->subject != NULL ? info->subject : "",
           info->issuer != NULL ? info->issuer : "",
           info->fingerprint != NULL ? info->fingerprint : "",
           info->old_fingerprint != NULL ? info->old_fingerprint : "");

  if (g_strcmp0 (policy, "reject") == 0)
    decision = RC_RDP_CERT_REJECT;
  else if (g_strcmp0 (policy, "store") == 0)
    decision = RC_RDP_CERT_ACCEPT_STORE;

  rc_rdp_engine_answer_certificate (engine, decision);
}

static void
probe_on_state (RcRdpEngine *engine,
                guint        state,
                gpointer     user_data)
{
  Probe *probe = user_data;

  (void) engine;

  g_print ("PROBE: STATE %s\n",
           state == RC_RDP_ENGINE_STATE_CONNECTING ? "connecting" :
           state == RC_RDP_ENGINE_STATE_CONNECTED ? "connected" : "disconnected");

  if (state == RC_RDP_ENGINE_STATE_CONNECTED && !probe->connected)
    {
      probe->connected = TRUE;
      if (g_getenv ("RC_RDP_MOUSE_TEST") != NULL)
        {
          g_timeout_add (2000, probe_mouse_move_cb, probe);
          g_timeout_add (2200, probe_mouse_down_cb, probe);
          g_timeout_add (2400, probe_mouse_up_cb, probe);
          g_timeout_add (4000, probe_mouse_report_cb, probe);
        }
      if (g_getenv ("RC_RDP_WINKEY_TEST") != NULL)
        {
          g_timeout_add (2600, probe_key_down_cb, probe);
          g_timeout_add (2800, probe_key_up_cb, probe);
        }
      if (g_getenv ("RC_RDP_DUMP_FRAME") != NULL)
        g_timeout_add_seconds (env_uint ("RC_RDP_DUMP_AT_SECONDS", 5), probe_dump_cb, probe);
      g_timeout_add (800, probe_clipboard_stage, probe);
      g_timeout_add_seconds (env_uint ("RC_RDP_SECONDS", 8), probe_finish_timeout, probe);
      if (probe->resize_test)
        {
          g_timeout_add (1200, probe_resize_stage1, probe);
          g_timeout_add (2600, probe_resize_stage2, probe);
          probe->odd_repeat_id = g_timeout_add (3200, probe_odd_repeat, probe);
          g_timeout_add (6200, probe_finish_timeout, probe);
        }
    }
}

static void
probe_on_frame (RcRdpEngine *engine,
                RcRdpFrame  *frame,
                gpointer     user_data)
{
  Probe *probe = user_data;
  gsize size;
  const guint8 *data;

  (void) engine;

  probe->frame_count++;
  probe->width = frame->width;
  probe->height = frame->height;

  if (frame->pixels != NULL)
    {
      g_clear_pointer (&probe->last_pixels, g_bytes_unref);
      probe->last_pixels = g_bytes_ref (frame->pixels);
      probe->last_width = frame->width;
      probe->last_height = frame->height;
      probe->last_stride = frame->stride;
    }

  {
    const char *dump = g_getenv ("RC_RDP_DUMP_FRAME");
    guint at = env_uint ("RC_RDP_DUMP_AT", 25);

    if (dump != NULL && probe->frame_count == at && frame->pixels != NULL)
      {
        gsize size = 0;
        const guint8 *data = g_bytes_get_data (frame->pixels, &size);
        g_autofree gchar *meta = g_strdup_printf ("%s.meta", dump);

        if (g_file_set_contents (dump, (const gchar *) data, (gssize) size, NULL))
          {
            g_autofree gchar *m = g_strdup_printf ("%u %u %u\n", frame->width, frame->height, frame->stride);

            g_file_set_contents (meta, m, -1, NULL);
            g_print ("PROBE: dumped frame %u %ux%u to %s\n", probe->frame_count,
                     frame->width, frame->height, dump);
          }
      }
  }

  if (probe->frame_count == 1 && frame->pixels != NULL)
    {
      data = g_bytes_get_data (frame->pixels, &size);
      g_print ("PROBE: FRAME %ux%u stride=%u bytes=%" G_GSIZE_FORMAT " first_pixel=%02x%02x%02x%02x\n",
               frame->width, frame->height, frame->stride, size,
               data[0], data[1], data[2], data[3]);
    }
}

static void
probe_on_size (RcRdpEngine *engine,
               guint        width,
               guint        height,
               gpointer     user_data)
{
  Probe *probe = user_data;

  (void) engine;

  probe->size_events++;
  probe->max_send_seen = probe->size_events;
  g_print ("PROBE: SIZE %ux%u (event %u)\n", width, height, probe->size_events);
}

static void
probe_on_disconnected (RcRdpEngine *engine,
                       guint        error,
                       const gchar *detail,
                       gpointer     user_data)
{
  Probe *probe = user_data;

  (void) engine;

  g_print ("PROBE: DISCONNECTED error=%u detail=%s\n", error,
           detail != NULL ? detail : "");
  g_main_loop_quit (probe->loop);
}

int
main (int   argc,
      char **argv)
{
  Probe probe = { 0 };
  RcRdpOptions options;
  const char *host = g_getenv ("RC_RDP_HOST");
  g_autoptr (RcRdpEngine) engine = NULL;

  (void) argc;
  (void) argv;

  if (host == NULL || host[0] == '\0')
    {
      g_printerr ("RC_RDP_HOST is required\n");
      return 2;
    }

  rc_rdp_options_init (&options);
  options.host = g_strdup (host);
  options.port = (guint16) env_uint ("RC_RDP_PORT", 3389);
  options.username = g_strdup (g_getenv ("RC_RDP_USER"));
  options.password = g_strdup (g_getenv ("RC_RDP_PASS"));
  options.domain = g_strdup (g_getenv ("RC_RDP_DOMAIN"));
  options.width = env_uint ("RC_RDP_WIDTH", 1280);
  options.height = env_uint ("RC_RDP_HEIGHT", 720);
  options.scale_percent = 100;
  options.redirect_clipboard = TRUE;
  options.audio_output = g_getenv ("RC_RDP_AUDIO") != NULL;
  options.audio_input = g_getenv ("RC_RDP_MIC") != NULL;
  options.drive_path = g_strdup (g_getenv ("RC_RDP_DRIVE"));

  probe.loop = g_main_loop_new (NULL, FALSE);
  probe.resize_test = g_getenv ("RC_RDP_RESIZE_TEST") != NULL;
  engine = rc_rdp_engine_new (&options);
  rc_rdp_options_clear (&options);
  if (engine == NULL)
    return 2;

  probe.engine = engine;

  g_signal_connect (engine, "certificate-verify",
                    G_CALLBACK (probe_on_certificate), &probe);
  g_signal_connect (engine, "state-changed",
                    G_CALLBACK (probe_on_state), &probe);
  g_signal_connect (engine, "frame-ready",
                    G_CALLBACK (probe_on_frame), &probe);
  g_signal_connect (engine, "desktop-size-changed",
                    G_CALLBACK (probe_on_size), &probe);
  g_signal_connect (engine, "disconnected",
                    G_CALLBACK (probe_on_disconnected), &probe);
  g_signal_connect (engine, "remote-text",
                    G_CALLBACK (probe_on_remote_text), &probe);
  g_signal_connect (engine, "remote-files",
                    G_CALLBACK (probe_on_remote_files), &probe);

  rc_rdp_engine_start (engine);
  g_timeout_add_seconds (env_uint ("RC_RDP_SECONDS", 8) + 20,
                         probe_finish_timeout, &probe);

  g_main_loop_run (probe.loop);

  if (probe.odd_repeat_id != 0)
    g_source_remove (probe.odd_repeat_id);

  rc_rdp_engine_stop (engine);
  g_clear_object (&engine);

  g_print ("PROBE: SUMMARY frames=%u last=%ux%u size_events=%u connected=%s\n",
           probe.frame_count, probe.width, probe.height, probe.size_events,
           probe.connected ? "yes" : "no");

  g_clear_pointer (&probe.last_pixels, g_bytes_unref);
  g_main_loop_unref (probe.loop);

  return (probe.connected && probe.frame_count > 0) ? 0 : 1;
}
