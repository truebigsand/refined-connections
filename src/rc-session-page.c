/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "config.h"

#include <glib/gi18n.h>

#include "rc-monitor-layout.h"
#include "rc-session-page.h"
#include "rc-session-view.h"

typedef struct
{
  GtkWidget *overlay;
  RcSessionView *view;
  GtkWidget *status_box;
  GtkWidget *status_page;
  GtkWidget *spinner;
  GtkWidget *button_row;
  GtkWidget *toolbar;
  GtkWidget *fullscreen_button;
  gchar *title;
  gchar *connection_id;

  gboolean use_all_monitors;
  gboolean multi_active;
  gboolean root_connected;
  GPtrArray *monitor_entries; /* RcMonitorEntry* */
  GPtrArray *extra_windows;   /* GtkWindow* */

  RcSessionPageCloseFunc close_func;
  gpointer close_data;
  GDestroyNotify close_destroy;
} RcSessionPage;

static void rc_session_page_teardown_multi (RcSessionPage *page);
static void rc_session_page_update_fullscreen_button (RcSessionPage *page);

static void
rc_session_page_free (gpointer data)
{
  RcSessionPage *page = data;

  rc_session_page_teardown_multi (page);
  if (page->close_destroy != NULL)
    page->close_destroy (page->close_data);
  g_free (page->title);
  g_free (page->connection_id);
  g_free (page);
}

static RcSessionPage *
rc_session_page_from_widget (gpointer widget)
{
  return g_object_get_data (G_OBJECT (widget), "rc-session-page");
}

static void
rc_session_page_teardown_multi (RcSessionPage *page)
{
  if (page->extra_windows != NULL)
    {
      for (guint i = 0; i < page->extra_windows->len; i++)
        gtk_window_destroy (GTK_WINDOW (g_ptr_array_index (page->extra_windows, i)));
      g_clear_pointer (&page->extra_windows, g_ptr_array_unref);
    }
  g_clear_pointer (&page->monitor_entries, g_ptr_array_unref);

  if (page->multi_active)
    {
      page->multi_active = FALSE;
      rc_session_view_set_multi_mode (page->view, FALSE);
      rc_session_view_set_region (page->view, 0, 0, 0, 0);
      rc_session_view_request_single_layout (page->view);
    }
}

static gboolean
rc_session_page_secondary_close_request (GtkWindow *window,
                                         gpointer   user_data)
{
  (void) window;
  (void) user_data;

  return TRUE;
}

static void
rc_session_page_update_multi (RcSessionPage *page)
{
  GtkRoot *root;
  GtkWindow *window;
  GdkDisplay *display;
  GdkSurface *surface = NULL;
  GdkMonitor *primary_monitor = NULL;
  RcRdpLayout layout;
  GPtrArray *entries;
  RcRdpEngine *engine;

  if (!page->use_all_monitors)
    {
      rc_session_page_teardown_multi (page);
      return;
    }

  root = gtk_widget_get_root (page->overlay);
  if (root == NULL || !GTK_IS_WINDOW (root))
    return;
  window = GTK_WINDOW (root);
  if (!gtk_window_is_fullscreen (window))
    {
      rc_session_page_teardown_multi (page);
      return;
    }

  display = gtk_widget_get_display (page->overlay);
  if (GTK_IS_NATIVE (root))
    surface = gtk_native_get_surface (GTK_NATIVE (root));
  if (surface != NULL)
    primary_monitor = gdk_display_get_monitor_at_surface (display, surface);

  entries = rc_monitor_layout_all (display, primary_monitor, &layout);
  if (entries == NULL || entries->len <= 1)
    {
      g_clear_pointer (&entries, g_ptr_array_unref);
      rc_session_page_teardown_multi (page);
      return;
    }

  rc_session_page_teardown_multi (page);

  engine = rc_session_view_get_engine (page->view);
  if (engine == NULL)
    {
      g_ptr_array_unref (entries);
      return;
    }

  page->monitor_entries = entries;
  page->extra_windows = g_ptr_array_new_with_free_func (g_object_unref);
  page->multi_active = TRUE;
  rc_session_view_set_multi_mode (page->view, TRUE);

  for (guint i = 0; i < entries->len; i++)
    {
      RcMonitorEntry *entry = g_ptr_array_index (entries, i);

      if (entry->primary)
        {
          rc_session_view_set_region (page->view, entry->x, entry->y,
                                      entry->width, entry->height);
        }
      else
        {
          RcSessionView *secondary = rc_session_view_new_secondary (engine,
                                                                    entry->x, entry->y,
                                                                    entry->width, entry->height);
          GtkWindow *extra = GTK_WINDOW (gtk_window_new ());

          gtk_window_set_application (extra, gtk_window_get_application (window));
          gtk_window_set_title (extra, page->title);
          gtk_window_set_resizable (extra, FALSE);
          gtk_window_set_child (extra, GTK_WIDGET (secondary));
          g_signal_connect (extra, "close-request",
                            G_CALLBACK (rc_session_page_secondary_close_request), page);
          gtk_window_fullscreen_on_monitor (extra, entry->monitor);
          gtk_window_present (extra);
          g_ptr_array_add (page->extra_windows, extra);
        }
    }

  rc_rdp_engine_request_layout (engine, &layout);
}

static void
rc_session_page_on_fullscreen_changed (GObject    *object,
                                       GParamSpec *pspec,
                                       gpointer    user_data)
{
  RcSessionPage *page = rc_session_page_from_widget (user_data);

  (void) object;
  (void) pspec;

  if (page == NULL)
    return;

  rc_session_page_update_multi (page);
  rc_session_page_update_fullscreen_button (page);
  if (gtk_window_is_fullscreen (GTK_WINDOW (object)))
    gtk_widget_grab_focus (GTK_WIDGET (page->view));
}

static void
rc_session_page_on_monitors_changed (GListModel *monitors,
                                     guint       position,
                                     guint       removed,
                                     guint       added,
                                     gpointer    user_data)
{
  RcSessionPage *page = rc_session_page_from_widget (user_data);

  (void) monitors;
  (void) position;
  (void) removed;
  (void) added;

  if (page != NULL)
    rc_session_page_update_multi (page);
}

static void
rc_session_page_on_map (GtkWidget *widget,
                        gpointer   user_data)
{
  RcSessionPage *page = user_data;
  GtkRoot *root;

  (void) widget;

  if (page->root_connected)
    return;

  root = gtk_widget_get_root (page->overlay);
  if (root == NULL)
    return;

  page->root_connected = TRUE;
  g_signal_connect_object (root, "notify::fullscreened",
                           G_CALLBACK (rc_session_page_on_fullscreen_changed),
                           page->overlay, 0);
  {
    GdkDisplay *display = gtk_widget_get_display (page->overlay);
    GListModel *monitors = display != NULL ? gdk_display_get_monitors (display) : NULL;

    if (monitors != NULL)
      g_signal_connect_object (monitors, "items-changed",
                               G_CALLBACK (rc_session_page_on_monitors_changed),
                               page->overlay, 0);
  }
}

static void
rc_session_page_on_destroy (GtkWidget *widget,
                            gpointer   user_data)
{
  RcSessionPage *page = user_data;

  (void) widget;

  rc_session_page_teardown_multi (page);
}

static void
rc_session_page_request_close (RcSessionPage *page)
{
  if (page->close_func != NULL)
    page->close_func (page->overlay, page->close_data);
  else
    rc_session_view_disconnect (page->view);
}

static void
rc_session_page_set_connecting (RcSessionPage *page)
{
  adw_status_page_set_icon_name (ADW_STATUS_PAGE (page->status_page),
                                 "network-wired-symbolic");
  adw_status_page_set_title (ADW_STATUS_PAGE (page->status_page), _("Connecting…"));
  adw_status_page_set_description (ADW_STATUS_PAGE (page->status_page), page->title);
  gtk_widget_set_visible (page->spinner, TRUE);
  gtk_spinner_start (GTK_SPINNER (page->spinner));
  gtk_widget_set_visible (page->button_row, FALSE);
  gtk_widget_set_visible (page->status_box, TRUE);
}

static void
rc_session_page_update_fullscreen_button (RcSessionPage *page)
{
  GtkRoot *root = gtk_widget_get_root (page->overlay);
  gboolean fullscreen = root != NULL && GTK_IS_WINDOW (root) &&
                        gtk_window_is_fullscreen (GTK_WINDOW (root));

  if (page->fullscreen_button == NULL)
    return;

  gtk_button_set_icon_name (GTK_BUTTON (page->fullscreen_button),
                            fullscreen ? "view-restore-symbolic"
                                       : "view-fullscreen-symbolic");
  gtk_widget_set_tooltip_text (page->fullscreen_button,
                               fullscreen ? _("Exit Fullscreen") : _("Fullscreen"));
}

static void
rc_session_page_set_connected (RcSessionPage *page)
{
  gtk_spinner_stop (GTK_SPINNER (page->spinner));
  gtk_widget_set_visible (page->status_box, FALSE);
  rc_session_page_update_fullscreen_button (page);
  gtk_widget_grab_focus (GTK_WIDGET (page->view));
}

static void
rc_session_page_set_disconnected (RcSessionPage *page,
                                  guint          error,
                                  const gchar   *detail)
{
  const gchar *icon_name = "network-error-symbolic";
  const gchar *title = _("Connection Error");
  const gchar *hint = _("The connection could not be established.");
  g_autofree gchar *description = NULL;

  switch ((RcRdpError) error)
    {
    case RC_RDP_ERROR_AUTH_FAILED:
      icon_name = "dialog-password-symbolic";
      title = _("Authentication Failed");
      hint = _("Check the username, password and domain, then try again.");
      break;
    case RC_RDP_ERROR_CERTIFICATE:
      icon_name = "security-high-symbolic";
      title = _("Certificate Verification Failed");
      hint = _("The server certificate could not be verified.");
      break;
    case RC_RDP_ERROR_CONNECT_FAILED:
      icon_name = "network-offline-symbolic";
      title = _("Connection Failed");
      hint = _("Could not reach the remote computer.");
      break;
    case RC_RDP_ERROR_CANCELLED:
      icon_name = "network-offline-symbolic";
      title = _("Disconnected");
      hint = _("The connection was closed.");
      break;
    case RC_RDP_ERROR_DISCONNECTED:
      icon_name = "network-offline-symbolic";
      title = _("Disconnected");
      hint = _("The remote session has ended.");
      break;
    case RC_RDP_ERROR_NONE:
    case RC_RDP_ERROR_OTHER:
    default:
      break;
    }

  if (detail != NULL && detail[0] != '\0')
    description = g_strdup_printf ("%s\n%s", hint, detail);
  else
    description = g_strdup (hint);

  gtk_spinner_stop (GTK_SPINNER (page->spinner));
  gtk_widget_set_visible (page->spinner, FALSE);
  adw_status_page_set_icon_name (ADW_STATUS_PAGE (page->status_page), icon_name);
  adw_status_page_set_title (ADW_STATUS_PAGE (page->status_page), title);
  adw_status_page_set_description (ADW_STATUS_PAGE (page->status_page), description);
  gtk_widget_set_visible (page->button_row, TRUE);
  gtk_widget_set_visible (page->status_box, TRUE);
}

static void
rc_session_page_on_state_changed (RcSessionView *view,
                                  guint          state,
                                  gpointer       user_data)
{
  RcSessionPage *page = user_data;

  (void) view;

  if (state == RC_RDP_ENGINE_STATE_CONNECTING)
    rc_session_page_set_connecting (page);
  else if (state == RC_RDP_ENGINE_STATE_CONNECTED)
    rc_session_page_set_connected (page);
  else if (state == RC_RDP_ENGINE_STATE_DISCONNECTED)
    rc_session_page_teardown_multi (page);
}

static void
rc_session_page_on_disconnected (RcSessionView *view,
                                 guint          error,
                                 const gchar   *detail,
                                 gpointer       user_data)
{
  RcSessionPage *page = user_data;

  (void) view;

  rc_session_page_set_disconnected (page, error, detail);
}

static void
rc_session_page_retry_clicked (GtkButton *button,
                               gpointer   user_data)
{
  RcSessionPage *page = user_data;

  (void) button;

  rc_session_view_reconnect (page->view);
}

static void
rc_session_page_fullscreen_clicked (GtkButton *button,
                                    gpointer   user_data)
{
  RcSessionPage *page = user_data;
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (page->overlay));

  (void) button;

  if (root == NULL || !GTK_IS_WINDOW (root))
    return;

  if (gtk_window_is_fullscreen (GTK_WINDOW (root)))
    gtk_window_unfullscreen (GTK_WINDOW (root));
  else
    gtk_window_fullscreen (GTK_WINDOW (root));

  rc_session_page_update_fullscreen_button (page);
  gtk_widget_grab_focus (GTK_WIDGET (page->view));
}

static void
rc_session_page_ctrl_alt_del_clicked (GtkButton *button,
                                      gpointer   user_data)
{
  RcSessionPage *page = user_data;

  (void) button;

  rc_session_view_send_ctrl_alt_del (page->view);
}

static void
rc_session_page_local_ime_toggled (GtkToggleButton *button,
                                   gpointer         user_data)
{
  RcSessionPage *page = user_data;

  rc_session_view_set_local_ime (page->view,
                                 gtk_toggle_button_get_active (button));
}

static void
rc_session_page_disconnect_clicked (GtkButton *button,
                                    gpointer   user_data)
{
  RcSessionPage *page = user_data;

  (void) button;

  rc_session_page_request_close (page);
}

static GtkWidget *
rc_session_page_icon_button (const gchar *icon_name,
                             const gchar *tooltip)
{
  GtkWidget *button = gtk_button_new_from_icon_name (icon_name);

  gtk_widget_add_css_class (button, "flat");
  gtk_widget_set_tooltip_text (button, tooltip);

  return button;
}

GtkWidget *
rc_session_page_new (const RcRdpOptions *options,
                      const gchar        *title)
{
  RcSessionPage *page;
  GtkWidget *overlay;
  GtkWidget *status_page;
  GtkWidget *child_box;
  GtkWidget *toolbar;
  GtkWidget *fullscreen_button;
  GtkWidget *local_ime_button;
  GtkWidget *ctrl_alt_del_button;
  GtkWidget *disconnect_button;
  GtkWidget *retry_button;
  GtkWidget *close_button;

  g_return_val_if_fail (options != NULL, NULL);
  g_return_val_if_fail (options->host != NULL, NULL);

  page = g_new0 (RcSessionPage, 1);
  page->title = g_strdup (title != NULL && title[0] != '\0' ? title : options->host);
  page->use_all_monitors = options->use_all_monitors;

  overlay = gtk_overlay_new ();
  gtk_widget_set_hexpand (overlay, TRUE);
  gtk_widget_set_vexpand (overlay, TRUE);
  page->overlay = overlay;
  g_object_set_data_full (G_OBJECT (overlay), "rc-session-page", page,
                          rc_session_page_free);
  g_signal_connect (overlay, "map", G_CALLBACK (rc_session_page_on_map), page);
  g_signal_connect (overlay, "destroy", G_CALLBACK (rc_session_page_on_destroy), page);

  page->view = RC_SESSION_VIEW (rc_session_view_new (options));
  rc_session_view_set_local_ime (page->view, options->local_ime);
  gtk_overlay_set_child (GTK_OVERLAY (overlay), GTK_WIDGET (page->view));

  g_signal_connect (page->view, "state-changed",
                    G_CALLBACK (rc_session_page_on_state_changed), page);
  g_signal_connect (page->view, "disconnected",
                    G_CALLBACK (rc_session_page_on_disconnected), page);

  /* Status overlay */
  page->status_box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand (page->status_box, TRUE);
  gtk_widget_set_vexpand (page->status_box, TRUE);
  gtk_widget_add_css_class (page->status_box, "background");

  status_page = adw_status_page_new ();
  gtk_widget_set_hexpand (status_page, TRUE);
  gtk_widget_set_vexpand (status_page, TRUE);
  page->status_page = status_page;

  child_box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 18);
  gtk_widget_set_halign (child_box, GTK_ALIGN_CENTER);

  page->spinner = gtk_spinner_new ();
  gtk_widget_set_size_request (page->spinner, 32, 32);
  gtk_widget_set_halign (page->spinner, GTK_ALIGN_CENTER);
  gtk_box_append (GTK_BOX (child_box), page->spinner);

  page->button_row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_set_halign (page->button_row, GTK_ALIGN_CENTER);

  retry_button = gtk_button_new_with_label (_("Reconnect"));
  gtk_widget_add_css_class (retry_button, "pill");
  gtk_widget_add_css_class (retry_button, "suggested-action");
  g_signal_connect (retry_button, "clicked",
                    G_CALLBACK (rc_session_page_retry_clicked), page);
  gtk_box_append (GTK_BOX (page->button_row), retry_button);

  close_button = gtk_button_new_with_label (_("Close"));
  gtk_widget_add_css_class (close_button, "pill");
  g_signal_connect_swapped (close_button, "clicked",
                            G_CALLBACK (rc_session_page_request_close), page);
  gtk_box_append (GTK_BOX (page->button_row), close_button);

  gtk_box_append (GTK_BOX (child_box), page->button_row);
  adw_status_page_set_child (ADW_STATUS_PAGE (status_page), child_box);
  gtk_box_append (GTK_BOX (page->status_box), status_page);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), page->status_box);

  /* Floating toolbar */
  toolbar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_widget_set_halign (toolbar, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (toolbar, GTK_ALIGN_START);
  gtk_widget_set_margin_top (toolbar, 6);
  gtk_widget_add_css_class (toolbar, "osd");
  gtk_widget_add_css_class (toolbar, "toolbar");
  page->toolbar = toolbar;

  fullscreen_button = rc_session_page_icon_button ("view-fullscreen-symbolic",
                                                   _("Fullscreen"));
  gtk_widget_set_focus_on_click (fullscreen_button, FALSE);
  page->fullscreen_button = fullscreen_button;
  g_signal_connect (fullscreen_button, "clicked",
                    G_CALLBACK (rc_session_page_fullscreen_clicked), page);
  gtk_box_append (GTK_BOX (toolbar), fullscreen_button);

  local_ime_button = gtk_toggle_button_new ();
  gtk_button_set_icon_name (GTK_BUTTON (local_ime_button), "input-keyboard-symbolic");
  gtk_widget_add_css_class (local_ime_button, "flat");
  gtk_widget_set_focus_on_click (local_ime_button, FALSE);
  gtk_widget_set_tooltip_text (local_ime_button,
                               _("Inject text from the local input method"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (local_ime_button),
                                options->local_ime);
  g_signal_connect (local_ime_button, "toggled",
                    G_CALLBACK (rc_session_page_local_ime_toggled), page);
  gtk_box_append (GTK_BOX (toolbar), local_ime_button);

  ctrl_alt_del_button = gtk_button_new_with_label ("Ctrl+Alt+Del");
  gtk_widget_add_css_class (ctrl_alt_del_button, "flat");
  gtk_widget_set_focus_on_click (ctrl_alt_del_button, FALSE);
  gtk_widget_set_tooltip_text (ctrl_alt_del_button, _("Send Ctrl+Alt+Del"));
  g_signal_connect (ctrl_alt_del_button, "clicked",
                    G_CALLBACK (rc_session_page_ctrl_alt_del_clicked), page);
  gtk_box_append (GTK_BOX (toolbar), ctrl_alt_del_button);

  disconnect_button = rc_session_page_icon_button ("window-close-symbolic",
                                                   _("Disconnect"));
  gtk_widget_set_focus_on_click (disconnect_button, FALSE);
  g_signal_connect (disconnect_button, "clicked",
                    G_CALLBACK (rc_session_page_disconnect_clicked), page);
  gtk_box_append (GTK_BOX (toolbar), disconnect_button);

  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), toolbar);

  rc_session_page_set_connecting (page);

  return overlay;
}

void
rc_session_page_set_close_handler (GtkWidget              *page_widget,
                                   RcSessionPageCloseFunc  func,
                                   gpointer                user_data,
                                   GDestroyNotify          destroy)
{
  RcSessionPage *page;

  g_return_if_fail (GTK_IS_WIDGET (page_widget));

  page = g_object_get_data (G_OBJECT (page_widget), "rc-session-page");
  g_return_if_fail (page != NULL);

  if (page->close_destroy != NULL)
    page->close_destroy (page->close_data);

  page->close_func = func;
  page->close_data = user_data;
  page->close_destroy = destroy;
}

const gchar *
rc_session_page_get_title (GtkWidget *page_widget)
{
  RcSessionPage *page;

  g_return_val_if_fail (GTK_IS_WIDGET (page_widget), "");

  page = g_object_get_data (G_OBJECT (page_widget), "rc-session-page");
  g_return_val_if_fail (page != NULL, "");

  return page->title;
}

void
rc_session_page_set_connection_id (GtkWidget *page_widget,
                                   const gchar *connection_id)
{
  RcSessionPage *page;

  g_return_if_fail (GTK_IS_WIDGET (page_widget));

  page = g_object_get_data (G_OBJECT (page_widget), "rc-session-page");
  g_return_if_fail (page != NULL);

  g_free (page->connection_id);
  page->connection_id = g_strdup (connection_id);
}

const gchar *
rc_session_page_get_connection_id (GtkWidget *page_widget)
{
  RcSessionPage *page;

  g_return_val_if_fail (GTK_IS_WIDGET (page_widget), NULL);

  page = g_object_get_data (G_OBJECT (page_widget), "rc-session-page");
  g_return_val_if_fail (page != NULL, NULL);

  return page->connection_id;
}

void
rc_session_page_close (GtkWidget *page_widget)
{
  RcSessionPage *page;

  g_return_if_fail (GTK_IS_WIDGET (page_widget));

  page = g_object_get_data (G_OBJECT (page_widget), "rc-session-page");
  if (page == NULL)
    return;

  rc_session_page_teardown_multi (page);
  rc_session_view_disconnect (page->view);
}
